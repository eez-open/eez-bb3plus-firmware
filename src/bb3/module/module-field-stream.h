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

#include <mutex>

#include <bb3-protocol.h>

namespace eez {
namespace modules {

struct Metadata;

// Gets the samples of a field stream for the data logging
// (dlog_streams.cpp), called in the control thread while it handles a frame
// of the module.
struct FieldStreamSink {
    // count samples from the sequence number seq (from 0 at the stream
    // start), period is the stream period as produced by the module
    virtual void onFieldSamples(uint32_t seq, const float *values, uint32_t count, float period) = 0;

    // position of the stream at the sync pulse with the sequence number
    // syncSeq: the sample in progress and the part of its period before
    // the pulse, started if the stream started at it
    virtual void onFieldSync(uint32_t syncSeq, uint32_t seq, float fraction, bool started) = 0;

    // the stream was restarted by BB3+ (e.g. after the comm error), no more
    // samples come to the sink
    virtual void onFieldStreamLost() = 0;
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

// Sample stream of one sampled module field (BB3_FIELD_FLAG_SAMPLED, see
// "Field sample streams" in docs/module_protocol.md) and the YT history built
// from it.
struct FieldStream {
    static const uint32_t YT_HISTORY_SIZE = 1024;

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
    // asked for again, queueFields does it (resetSentState, stopDlog).
    uint8_t generation;
    float requestedPeriod;

    // a chunk of the current generation was received, period and the
    // sequence number of the next sample are known
    bool receiving;
    float period;
    uint32_t nextSeq;

    // YT history: the samples averaged over the YT period of the module
    // (FieldStreams::ytPeriod), the lost (NAN) ones left out, NAN where there
    // is no valid sample. ytPosition
    // is the number of values written since the history was cleared, the
    // newest value is at (ytPosition - 1) % YT_HISTORY_SIZE. For the bit
    // fields a value has the AND of the samples in bits 0..7 and the OR in
    // bits 8..15 (a bit that changed within the YT period is 0 in the AND and
    // 1 in the OR).
    float ytHistory[YT_HISTORY_SIZE];
    uint32_t ytPosition;

    // the YT value being made: sum of value * seconds (bits: the AND and the
    // OR) of the valid samples, the seconds of the valid samples and of all
    double ytSum;
    uint8_t ytAnd;
    uint8_t ytOr;
    double ytValidTime;
    double ytTime;

    // data logging (FieldStreams::startDlog): the samples of the generation
    // go to the sink as well, the period doesn't change until stopDlog
    FieldStreamSink *dlogSink;
    uint8_t dlogGeneration;

    // the longest period the push port subscriptions accept, 0 if there is
    // no subscription (FieldStreams::setPushPeriod, under the mutex)
    float pushPeriod;

    void clearYtHistory();
    void resetYtValue();
    void addSample(float value, float ytPeriod, uint32_t count = 1);
};

// What the field streams are of: a module (Module, the streams of its
// sampled fields over the module link) or BB3+ itself (bb3_fields.h, its
// readings are taken in the process).
struct FieldStreamsOwner {
    // The value of the field of the owner as a float (the YT rate field), NAN
    // if it is not a number.
    virtual float getFieldStreamsFieldValue(int fieldIndex) = 0;

    // Starts the stream of the field again with the generation, the period
    // (seconds) and the BB3_FIELD_STREAM_FLAG_... flags, the period 0 stops
    // it (only a stream without the YT history, FieldStreams::hasYtHistory).
    // A module gets FIELD_STREAM.
    virtual void requestFieldStream(uint16_t fieldIndex, uint8_t generation, uint8_t flags, float period) = 0;
};

// Field sample streams of a module (or of BB3+ itself): requests the samples
// of all the sampled fields at the period the module YT history needs, or the
// data logging (startDlog), and keeps the YT history of each field.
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
    // itself): a stream runs only for the push port and the data logging, at
    // the period they ask for, and is stopped when nothing needs it.
    bool hasYtHistory = true;

    FieldStream *streams = nullptr;
    unsigned numStreams = 0;

    // module field with the YT period, -1 if none (YT_PERIOD_MIN is used)
    int ytRateFieldIndex = -1;
    // period of the YT histories, 0 - not known yet
    float ytPeriod = 0;

    // protects the YT histories, written in the control thread and read by the
    // GUI and SCPI threads
    std::mutex mutex;

    // The streams of the sampled fields of the metadata, with empty YT
    // histories and no data logging or push subscriptions. Returns the streams
    // it replaced (a reload, Module::reload), nullptr the first time: the
    // caller frees them once no thread can use them any more.
    FieldStream *init(FieldStreamsOwner *owner_, int slotIndex_, const Metadata *metadata);

    // The streams of BB3+ itself (bb3_fields.h), without the YT history, once
    // at boot: the fieldIndex, channelIndex, unit, maxSampleRate, label,
    // color and numBits of each are set, the rest is set here.
    void initStreams(FieldStreamsOwner *owner_, FieldStream *streams_, unsigned numStreams_);

    // Sends the FIELD_STREAMs again (with a new generation), after resync.
    void resetSentState();

    // Control thread, every frame: clears the YT histories when the YT period
    // changes and queues FIELD_STREAM for each stream whose period changed
    // (the YT period, or shorter if a push port subscription needs it).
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
    // pulse, the part of its period before the pulse, started if the stream
    // started at it. To the data logging sink and the push port.
    void addSync(uint16_t fieldIndex, uint8_t generation, uint32_t syncSeq, uint32_t seq, float fraction, bool started);

    // Data logging (control thread): (re)starts the stream of the field at the
    // sync pulse after the next SYNC record
    // (BB3_FIELD_STREAM_FLAG_START_ON_SYNC; BB3+ itself: the next pulse), with
    // the period, or shorter if the YT history needs it, and the samples go
    // to the sink too. Returns the period asked for, 0 if the field is not
    // sampled.
    float startDlog(int fieldIndex, FieldStreamSink *sink, float period);
    // The period startDlog would ask for, 0 if the field is not sampled.
    float getDlogPeriod(int fieldIndex, float period);
    // No more samples go to the sink, the stream goes on at the YT period.
    void stopDlog(int fieldIndex);

    // Push port subscriptions of the field (any thread): the stream runs at
    // least this fast (0: no subscription) and its samples go to the
    // PushSamplesHandler. While the data logging reads the stream its period
    // doesn't change. False if the field is not sampled.
    bool setPushPeriod(int fieldIndex, float period);

    // stream of the module field, nullptr if the field is not sampled
    FieldStream *findStream(int fieldIndex);
    // The full range of the field (FieldStream::rangeMin and rangeMax), false
    // if the field is not sampled or no chunk has been received yet.
    bool getFullRange(int fieldIndex, float &rangeMin, float &rangeMax);
    // highest max sample rate of the streams that are not bit fields, 0 if
    // none
    float getMaxSampleRate();

private:
    float limitPeriod(const FieldStream &stream, float period);
    void restart(FieldStream &stream, float period);
    void requestStream(const FieldStream &stream, uint8_t flags);

public:

    // Copies the count YT values of the field that end before endPosition
    // (flow::YT_HISTORY_NEWEST: up to the newest value), the oldest first, NAN where
    // there is no value. Returns the YT position and period (see
    // flow::getModuleFieldYtHistoryHook), false if the field is not sampled.
    bool getYtHistory(int fieldIndex, uint32_t endPosition, float *values, uint32_t count, uint32_t &position, float &period);
};

} // namespace modules
} // namespace eez
