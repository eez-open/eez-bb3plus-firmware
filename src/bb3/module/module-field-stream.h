/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include <stdint.h>

#include <memory>
#include <mutex>
#include <vector>

#include <eez/flow/yt_history.h>

#include <bb3-protocol.h>

#include <bb3/history/multiplier.h>

namespace eez {
namespace modules {

struct Metadata;

// A follower of a field stream (FieldStreams::addFollower): gets its samples,
// also after the stream is restarted, e.g. for another period. Called in the
// control thread while it handles a frame of the module, with the FieldStreams
// mutex locked: it must not call the FieldStreams.
struct FieldStreamSink {
    // count samples from the sequence number seq (from 0 at the stream
    // start), period is the stream period as produced by the module
    virtual void onFieldSamples(uint32_t seq, const float *values, uint32_t count, float period) = 0;

    // position of the stream at the sync pulse with the sequence number
    // syncSeq: the sample in progress and the part of its period before
    // the pulse
    virtual void onFieldSync(uint32_t syncSeq, uint32_t seq, float fraction) = 0;

    // No more samples come to the sink: the module was reloaded
    // (Module::reload), called in its thread; the follower is already removed.
    virtual void onFieldStreamLost() = 0;

    // The stream is restarted. The next samples and sync
    // positions are of the new stream, numbered from 0 at its start, and the
    // samples between the two streams are missing. The new stream can come
    // much later (no link to the module) or be restarted before it sends
    // anything.
    virtual void onFieldStreamRestarted() {
    }
};

// Gets the samples of the streams with a push port subscription
// (bb3/push/push.h): every chunk as received, in the control thread with the
// FieldStreams mutex locked. seq is the number of the first sample (from 0 at
// the start of the generation), period the stream period as produced, bits
// true for a bit field (the values are the pin states). rangeMin and rangeMax
// are the full range of the values the chunk can have: the limits of its raw
// sample format through its transform (the range and the calibration the
// module took the samples with), 0 - 255 for a bit field.
typedef void (*PushSamplesHandler)(int slotIndex, uint16_t fieldIndex, uint8_t generation, uint32_t seq, float period,
                                   const float *values, uint32_t count, bool bits, float rangeMin, float rangeMax);
void setPushSamplesHandler(PushSamplesHandler handler);

// Gets the position of a stream with a push port subscription at the sync
// pulse syncSeq (FieldStreamSink::onFieldSync), in the control thread with
// the FieldStreams mutex locked.
typedef void (*PushSyncHandler)(int slotIndex, uint16_t fieldIndex, uint8_t generation, uint32_t syncSeq, uint32_t seq,
                                float fraction);
void setPushSyncHandler(PushSyncHandler handler);

// The YT history of a field: for each YT period (FieldStreams::ytPeriod) the min,
// the max and the average of the readings in it, the lost (NAN) ones left out. Of
// a bit field the AND of the readings in min and the OR in max: a bit that changed
// in the period is 0 in the AND and 1 in the OR.
struct YtHistory {
    static const uint32_t SIZE = 1024;

    // The number of values since the history was cleared, the newest one is at
    // (position - 1) % SIZE.
    uint64_t position;
    flow::YtHistoryValue values[SIZE];

    void clear();
    // Drops the value being made.
    void resetValue();
    // Adds count readings of the value, each covering the period: averaged with
    // the next ones if the YT period is longer, repeated if it is shorter.
    void add(float value, double period, float ytPeriod, bool bits, uint32_t count = 1);
    // The seconds of the readings since the history was cleared.
    double getTime(float ytPeriod) const {
        return position * (double)ytPeriod + m_time;
    }
    // See flow::getModuleFieldYtHistoryHook.
    void get(uint32_t endPosition, flow::YtHistoryValue *result, uint32_t count) const;

private:
    // the value being made: of the valid readings the sum of value * seconds,
    // the min and the max (bits: the AND and the OR), and the seconds of them and
    // of all
    double m_sum;
    float m_min;
    float m_max;
    uint8_t m_bitsAnd;
    uint8_t m_bitsOr;
    double m_validTime;
    double m_time;
};

// Sample stream of one sampled module field (BB3_FIELD_FLAG_SAMPLED, see
// "Field sample streams" in docs/module_protocol.md) and the YT history built
// from it.
struct FieldStream {
    // labels are at most 10 characters (with the bit number of a bit field)
    static const size_t LABEL_SIZE = 16;

    uint16_t fieldIndex;
    // the module channel index and the eez Unit of the values
    uint8_t channelIndex;
    uint16_t unit;
    float maxSampleRate;
    // the name of the field in BB3+ and in its views ("U", "AIN1", "DIN"),
    // unique among the sampled fields of the module channel (a bit field
    // takes "DIN1" .. "DIN<numBits>")
    char label[LABEL_SIZE];
    // the color index of the field in the module assets (see
    // display::getThemeColorRGBA)
    uint16_t color;
    // integer field: the bit pattern of e.g. the digital inputs (bit 0 is the
    // first pin) with this many bits (1 - 8), streamed at its max sample
    // rate; 0 for the other fields
    uint8_t numBits;

    // The full range of the values: the limits of the raw format of the last
    // chunk through its transform (the range and the calibration the module
    // took the samples with), 0 - 255 for a bit field. NAN until a chunk is
    // received. Written under the mutex.
    float rangeMin;
    float rangeMax;

    // The last stream asked for (FieldStreamsOwner::requestFieldStream): its
    // generation (1 to 255, the next after 255 is 1) and period, 0 if the
    // stream is stopped. requestedPeriod NAN: not asked for yet or to be
    // asked for again, queueFields does it (resetSentState).
    uint8_t generation;
    float requestedPeriod;

    // a chunk of the current generation was received, period and the
    // sequence number of the next sample are known
    bool receiving;
    float period;
    uint32_t nextSeq;

    YtHistory ytHistory;

    // the longest period the push port subscriptions accept, 0 if there is
    // no subscription (FieldStreams::setPushPeriod, under the mutex)
    float pushPeriod;

    // the followers (FieldStreams::addFollower, under the mutex) and the
    // longest period each accepts
    // (the history, the analysis page and its SCPI commands)
    static const unsigned MAX_FOLLOWERS = 3;
    struct Follower {
        FieldStreamSink *sink;
        float period;
        // 0: not locked
        float lockedPeriod;
    };
    Follower followers[MAX_FOLLOWERS];
    unsigned numFollowers;
};

// The YT history of a product field (ModuleFieldMetadata::productFields, e.g. the
// power), computed from the readings of the streams of its two fields.
struct FieldProduct {
    uint16_t fieldIndex;
    const FieldStream *streams[2];
    history::Multiplier multiplier;
    YtHistory ytHistory;

    void clear();
    // the readings of the stream from the time (YtHistory::getTime)
    void addReadings(const FieldStream *stream, double time, const float *values, uint32_t count, float ytPeriod);
};

// What the field streams are of: a module (Module, the streams of its
// sampled fields over the module link) or BB3+ itself (bb3_fields.h, its
// readings are taken in the process).
struct FieldStreamsOwner {
    // The value of the field of the owner as a float (the YT rate field), NAN
    // if it is not a number.
    virtual float getFieldStreamsFieldValue(int fieldIndex) = 0;

    // Starts the stream of the field again with the generation, the period
    // (seconds), the period 0 stops it (only a stream without the YT history,
    // FieldStreams::hasYtHistory). A module gets FIELD_STREAM.
    virtual void requestFieldStream(uint16_t fieldIndex, uint8_t generation, float period) = 0;
};

// Field sample streams of a module (or of BB3+ itself): requests the samples
// of all the sampled fields at the period the module YT history, the push port
// and the followers need, and keeps the YT history of each field.
struct FieldStreams {
    // seconds per YT history value: from the module YT rate field
    // (Metadata::ytRateField), clamped to these limits
    static constexpr float YT_PERIOD_MIN = 0.001f;
    static constexpr float YT_PERIOD_MAX = 300.0f;

    FieldStreamsOwner *owner = nullptr;
    // of the reports and the push port: the slot of the module (0 ..
    // NUM_SLOTS - 1), -1 for BB3+ itself (the push port slot 0)
    int slotIndex = -1;

    // The streams make the YT histories (a module): every stream runs, at
    // least at the YT period, a bit field at its max sample rate. False (BB3+
    // itself): a stream runs only for the push port and the followers, at
    // the period they ask for, and is stopped when nothing needs it.
    bool hasYtHistory = true;

    FieldStream *streams = nullptr;
    unsigned numStreams = 0;

    // the product fields of the module, with the YT history (under the mutex)
    std::vector<std::unique_ptr<FieldProduct>> products;

    // module field with the YT period, -1 if none (YT_PERIOD_MIN is used)
    int ytRateFieldIndex = -1;
    // period of the YT histories, 0 - not known yet
    float ytPeriod = 0;

    // protects the YT histories, written in the control thread and read by the
    // GUI and SCPI threads
    std::mutex mutex;

    // The streams of the sampled fields of the metadata, with empty YT
    // histories and no push subscriptions or followers (the ones
    // of the streams it replaces get onFieldStreamLost). Returns the streams
    // it replaced (a reload, Module::reload), nullptr the first time: the
    // caller frees them once no thread can use them any more.
    FieldStream *init(FieldStreamsOwner *owner_, int slotIndex_, const Metadata *metadata);

    // Without streams from now on (Module::retire), as with init the followers
    // get onFieldStreamLost and the streams are returned.
    FieldStream *release();

    // The streams of BB3+ itself (bb3_fields.h), without the YT history, once
    // at boot: the fieldIndex, channelIndex, unit, maxSampleRate, label,
    // color and numBits of each are set, the rest is set here.
    void initStreams(FieldStreamsOwner *owner_, FieldStream *streams_, unsigned numStreams_);

    // Sends the FIELD_STREAMs again (with a new generation), after resync.
    void resetSentState();

    // Control thread, every frame: clears the YT histories when the YT period
    // changes and queues FIELD_STREAM for each stream whose period changed
    // (the YT period, or shorter if a push port subscription or a follower
    // needs it).
    void queueFields();

    // FIELD_SAMPLES received from the module (control thread). Returns the number
    // of samples, adds the number of lost samples to lostSamples.
    uint32_t onSamplesReceived(const uint8_t *value, uint32_t valueLength, uint32_t &lostSamples);

    // Readings of a stream as FIELD_SAMPLES has them, already decoded
    // (control thread): count values from the sequence number seq of the
    // generation, taken at the period. bits: the values are the pin states (a
    // bit field). rangeMin and rangeMax: see FieldStream::rangeMin. Returns
    // the number of samples taken (0 if not of the current generation), adds
    // the number of lost samples (the gap before seq) to lostSamples.
    uint32_t addSamples(uint16_t fieldIndex, uint8_t generation, uint32_t seq, float period, const float *values,
                        uint32_t count, bool bits, float rangeMin, float rangeMax, uint32_t &lostSamples);

    // FIELD_SYNC received from the module (control thread).
    void onSyncReceived(const uint8_t *value, uint32_t valueLength);

    // The position of a stream at the sync pulse syncSeq as FIELD_SYNC has it
    // (control thread): the sample seq of the generation in progress at the
    // pulse, the part of its period before the pulse. To the followers and the
    // push port.
    void addSync(uint16_t fieldIndex, uint8_t generation, uint32_t syncSeq, uint32_t seq, float fraction);

    // Push port subscriptions of the field (any thread): the stream runs at
    // least this fast (0: no subscription) and its samples go to the
    // PushSamplesHandler. False if the field is not sampled.
    bool setPushPeriod(int fieldIndex, float period);

    // Adds a follower of the stream of the field, or changes its period (any
    // thread): the stream runs at least this fast. A sink follows only one
    // stream. It can start in the middle of the stream: its first sample has
    // any number. False if the field is not sampled or has
    // FieldStream::MAX_FOLLOWERS already.
    // lockedPeriod: once the stream is fast enough for this one (0: none) its period
    // doesn't change, whatever is asked for, so that no samples are missing.
    bool addFollower(int fieldIndex, FieldStreamSink *sink, float period, float lockedPeriod = 0);
    // Any thread. After it nothing is called in the sink, except if it was not a
    // follower any more (false): the thread that reloads the module can still be in
    // onFieldStreamLost.
    bool removeFollower(int fieldIndex, FieldStreamSink *sink);

    // The period of a stream that is fast enough for a follower that asks for the
    // period: it is longer if the field can't be sampled that fast. 0 if the field is
    // not sampled.
    float getFollowerPeriod(int fieldIndex, float period);
    // The same for the present settings of the module: longer also if it samples the
    // field slower than its max sample rate, e.g. when its inputs share an ADC. Any
    // thread.
    float getPresentFollowerPeriod(int fieldIndex, float period);

    // stream of the module field, nullptr if the field is not sampled
    FieldStream *findStream(int fieldIndex);
    // The full range of the field (FieldStream::rangeMin and rangeMax), false
    // if the field is not sampled or no chunk has been received yet.
    bool getFullRange(int fieldIndex, float &rangeMin, float &rangeMax);
    // highest max sample rate of the streams that are not bit fields, 0 if
    // none
    float getMaxSampleRate();

private:
    FieldStream *replaceStreams(FieldStream *newStreams, unsigned count, std::vector<std::unique_ptr<FieldProduct>> newProducts,
                                int newYtRateFieldIndex);
    float limitPeriod(const FieldStream &stream, float period);
    float getFollowersPeriod(const FieldStream &stream, float period);
    bool isPeriodLocked(const FieldStream &stream);
    void restart(FieldStream &stream, float period);
    void continueYtHistory(FieldStream &stream, double duration);

public:

    // Copies the count YT values of the field that end before endPosition
    // (flow::YT_HISTORY_NEWEST: up to the newest value), the oldest first, min NAN
    // where there is no value. Returns the YT position and period (see
    // flow::getModuleFieldYtHistoryHook), false if the field is not a sampled or a
    // product field.
    bool getYtHistory(int fieldIndex, uint32_t endPosition, flow::YtHistoryValue *values, uint32_t count, uint32_t &position, float &period);
};

} // namespace modules
} // namespace eez
