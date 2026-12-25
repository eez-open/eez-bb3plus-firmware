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

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include <eez/core/alloc.h>
#include <eez/core/util.h>

#include <bb3-protocol.h>

#include "module.h"
#include "module-field-stream.h"

#include <bb3/debug_log.h>

namespace eez {
namespace modules {

// periods that should be equal can differ in the last float digits (e.g. the
// period rounded by the module)
static const double PERIOD_TOLERANCE = 1e-4;

// the YT history of a stream that starts again is at most this much behind the
// ones of the other streams (seconds)
static const double MAX_YT_LAG = 0.1;

static PushSamplesHandler g_pushSamplesHandler;
static PushSyncHandler g_pushSyncHandler;

void setPushSamplesHandler(PushSamplesHandler handler) {
    g_pushSamplesHandler = handler;
}

void setPushSyncHandler(PushSyncHandler handler) {
    g_pushSyncHandler = handler;
}

void YtHistory::clear() {
    for (auto &value : values) {
        value = { NAN, NAN, NAN };
    }
    position = 0;
    resetValue();
}

void YtHistory::resetValue() {
    m_sum = 0;
    m_min = INFINITY;
    m_max = -INFINITY;
    m_bitsAnd = 0xFF;
    m_bitsOr = 0;
    m_validTime = 0;
    m_time = 0;
}

void YtHistory::add(float value, double period, float ytPeriod, bool bits, uint32_t count) {
    bool valid = !isnan(value);
    uint8_t bitsValue = bits && value >= 0 && value <= 255 ? (uint8_t)value : 0;
    double remaining = period * count;
    uint32_t numValues = 0;
    while (remaining > 0) {
        double time = ytPeriod - m_time;
        if (time > remaining) {
            time = remaining;
        }
        if (valid) {
            if (bits) {
                m_bitsAnd &= bitsValue;
                m_bitsOr |= bitsValue;
            } else {
                m_sum += value * time;
                m_min = std::min(m_min, value);
                m_max = std::max(m_max, value);
            }
            m_validTime += time;
        }
        m_time += time;
        remaining -= time;

        if (m_time >= ytPeriod * (1 - PERIOD_TOLERANCE)) {
            flow::YtHistoryValue &ytValue = values[position % SIZE];
            if (!(m_validTime > 0)) {
                ytValue = { NAN, NAN, NAN };
            } else if (bits) {
                ytValue = { (float)m_bitsAnd, (float)m_bitsOr, NAN };
            } else {
                ytValue = { m_min, m_max, (float)(m_sum / m_validTime) };
            }
            position++;
            resetValue();

            // the whole history has this value, the next ones only move it
            if (++numValues == SIZE) {
                uint64_t skip = (uint64_t)(remaining / ytPeriod);
                position += skip;
                remaining -= skip * (double)ytPeriod;
            }
        }
    }
}

void YtHistory::get(uint32_t endPosition, flow::YtHistoryValue *result, uint32_t count) const {
    // endPosition has only the low 32 bits of a position
    int64_t end = (int64_t)position;
    if (endPosition != flow::YT_HISTORY_NEWEST) {
        end -= (int32_t)((uint32_t)position - endPosition);
    }
    for (uint32_t i = 0; i < count; i++) {
        // it must be written and not overwritten yet
        int64_t valuePosition = end - count + i;
        if (valuePosition < 0 || valuePosition >= (int64_t)position || (int64_t)position - valuePosition > SIZE) {
            result[i] = { NAN, NAN, NAN };
        } else {
            result[i] = values[valuePosition % SIZE];
        }
    }
}

void FieldProduct::clear() {
    multiplier = {};
    ytHistory.clear();
}

void FieldProduct::addReadings(const FieldStream *stream, double time, const float *values, uint32_t count, float ytPeriod) {
    history::Block readings;
    readings.time = time;
    readings.period = stream->period;
    readings.values.assign(values, values + count);
    for (int i = 0; i < 2; i++) {
        if (streams[i] == stream) {
            multiplier.add(i, readings);
        }
    }

    std::vector<history::Block> blocks;
    multiplier.take(std::max(streams[0]->ytHistory.getTime(ytPeriod), streams[1]->ytHistory.getTime(ytPeriod)), blocks);
    for (const auto &block : blocks) {
        // the history has the same positions as the ones of the two fields
        double missing = block.time - ytHistory.getTime(ytPeriod);
        if (missing > block.period / 2) {
            ytHistory.add(NAN, missing, ytPeriod, false);
        }
        for (float value : block.values) {
            ytHistory.add(value, block.period, ytPeriod, false);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

// the state of a new stream: not asked for yet, no push subscriptions or
// followers, empty YT history
static void resetStream(FieldStream &stream) {
    stream.rangeMin = NAN;
    stream.rangeMax = NAN;
    stream.generation = 0;
    stream.requestedPeriod = NAN;
    stream.receiving = false;
    stream.period = 0;
    stream.nextSeq = 0;
    stream.pushPeriod = 0;
    stream.numFollowers = 0;
    stream.ytHistory.clear();
}

FieldStream *FieldStreams::init(FieldStreamsOwner *owner_, int slotIndex_, const Metadata *metadata) {
    owner = owner_;
    slotIndex = slotIndex_;

    unsigned count = 0;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count; fieldIndex++) {
        if (metadata->moduleFields[fieldIndex]->flags & BB3_FIELD_FLAG_SAMPLED) {
            count++;
        }
    }

    // 12 KB of YT history per field, from the eez allocator as the other
    // module buffers
    FieldStream *newStreams = nullptr;
    if (count > 0) {
        newStreams = (FieldStream *)alloc(count * sizeof(FieldStream), 0x6f1d42b9);
        if (!newStreams) {
            modules::reportModuleError(slotIndex, "memory allocation failed for the field streams");
            count = 0;
        }
    }

    unsigned i = 0;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count && i < count; fieldIndex++) {
        const ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];
        if (moduleField->flags & BB3_FIELD_FLAG_SAMPLED) {
            FieldStream &stream = newStreams[i++];
            stream.fieldIndex = (uint16_t)fieldIndex;
            stream.channelIndex = moduleField->channel;
            stream.unit = moduleField->unit;
            stream.maxSampleRate = moduleField->maxSampleRate;
            const char *label = (const char *)moduleField->label;
            stringCopy(stream.label, sizeof(stream.label), label ? label : "");
            stream.color = moduleField->color;
            stream.numBits = moduleField->valueType != VALUE_TYPE_INT32 ? 0 :
                moduleField->bits >= 1 && moduleField->bits <= 8 ? moduleField->bits : 8;
            resetStream(stream);
            if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
                debug_log::message(debug_log::LEVEL_MODULE, "module", nullptr, slotIndex, "sampled field %s, max sample rate %g S/s, bits %d", (const char *)moduleField->name, moduleField->maxSampleRate, (int)stream.numBits);
            }
        }
    }

    std::vector<std::unique_ptr<FieldProduct>> newProducts;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count; fieldIndex++) {
        const ModuleFieldMetadata *moduleField = metadata->moduleFields[fieldIndex];
        if (!moduleField->isProduct()) {
            continue;
        }
        auto product = std::make_unique<FieldProduct>();
        product->fieldIndex = (uint16_t)fieldIndex;
        for (int j = 0; j < 2; j++) {
            product->streams[j] = nullptr;
            for (unsigned k = 0; k < count; k++) {
                if (newStreams[k].fieldIndex == moduleField->productFields[j] && newStreams[k].numBits == 0) {
                    product->streams[j] = &newStreams[k];
                }
            }
        }
        if (product->streams[0] && product->streams[1]) {
            product->clear();
            newProducts.push_back(std::move(product));
        }
    }

    // from the metadata, Module::findModuleField needs the module assets, they
    // are set after this
    const char *ytRateField = (const char *)metadata->ytRateField;
    int newYtRateFieldIndex = -1;
    if (ytRateField && *ytRateField) {
        for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count; fieldIndex++) {
            const char *fieldName = (const char *)metadata->moduleFields[fieldIndex]->name;
            if (fieldName && strcmp(fieldName, ytRateField) == 0) {
                newYtRateFieldIndex = (int)fieldIndex;
                break;
            }
        }
    }
    if (ytRateField && *ytRateField && newYtRateFieldIndex == -1) {
        modules::reportModuleError(slotIndex, "YT rate field %s not found", ytRateField);
    }

    return replaceStreams(newStreams, count, std::move(newProducts), newYtRateFieldIndex);
}

FieldStream *FieldStreams::release() {
    return replaceStreams(nullptr, 0, {}, -1);
}

FieldStream *FieldStreams::replaceStreams(FieldStream *newStreams, unsigned count,
                                          std::vector<std::unique_ptr<FieldProduct>> newProducts, int newYtRateFieldIndex) {
    // the count is 0 while the array is replaced, for a thread that reads
    // them without the mutex
    std::lock_guard<std::mutex> lock(mutex);
    FieldStream *oldStreams = streams;
    for (unsigned j = 0; j < numStreams; j++) {
        FieldStream &stream = oldStreams[j];
        for (unsigned k = 0; k < stream.numFollowers; k++) {
            stream.followers[k].sink->onFieldStreamLost();
        }
        stream.numFollowers = 0;
    }
    numStreams = 0;
    streams = newStreams;
    numStreams = count;
    products = std::move(newProducts);
    ytRateFieldIndex = newYtRateFieldIndex;
    ytPeriod = 0;
    return oldStreams;
}

void FieldStreams::initStreams(FieldStreamsOwner *owner_, FieldStream *streams_, unsigned numStreams_) {
    owner = owner_;
    slotIndex = -1;
    hasYtHistory = false;
    for (unsigned i = 0; i < numStreams_; i++) {
        resetStream(streams_[i]);
    }
    std::lock_guard<std::mutex> lock(mutex);
    streams = streams_;
    numStreams = numStreams_;
}

void FieldStreams::resetSentState() {
    for (unsigned i = 0; i < numStreams; i++) {
        streams[i].requestedPeriod = NAN;
    }
}

void FieldStreams::queueFields() {
    if (numStreams == 0) {
        return;
    }

    if (hasYtHistory) {
        float period = YT_PERIOD_MIN;
        if (ytRateFieldIndex != -1) {
            period = owner->getFieldStreamsFieldValue(ytRateFieldIndex);
            // also NAN
            if (!(period >= YT_PERIOD_MIN)) {
                period = YT_PERIOD_MIN;
            } else if (period > YT_PERIOD_MAX) {
                period = YT_PERIOD_MAX;
            }
        }

        if (period != ytPeriod) {
            std::lock_guard<std::mutex> lock(mutex);
            ytPeriod = period;
            for (unsigned i = 0; i < numStreams; i++) {
                streams[i].ytHistory.clear();
            }
            for (auto &product : products) {
                product->clear();
            }
        }
    }

    for (unsigned i = 0; i < numStreams; i++) {
        FieldStream &stream = streams[i];

        // a push port subscription or a follower can need it faster than the
        // YT history, without the YT history only they need it (0: stopped)
        float period = hasYtHistory ? ytPeriod : 0;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (isPeriodLocked(stream)) {
                continue;
            }
            if (stream.pushPeriod > 0 && (period == 0 || stream.pushPeriod < period)) {
                period = stream.pushPeriod;
            }
            period = getFollowersPeriod(stream, period);
        }

        float streamPeriod = period > 0 ? limitPeriod(stream, period) : 0;
        if (streamPeriod == stream.requestedPeriod) {
            continue;
        }

        {
            std::lock_guard<std::mutex> lock(mutex);
            restart(stream, streamPeriod);
        }
        owner->requestFieldStream(stream.fieldIndex, stream.generation, stream.requestedPeriod);
    }
}

// not faster than the field can be sampled, the bit fields with the YT
// history always at the max sample rate (the YT history shows each change)
float FieldStreams::limitPeriod(const FieldStream &stream, float period) {
    if (stream.maxSampleRate > 0 && ((hasYtHistory && stream.numBits > 0) || period < 1.0f / stream.maxSampleRate)) {
        return 1.0f / stream.maxSampleRate;
    }
    return period;
}

// The period, or the shortest one of the followers if it is shorter (period
// 0: none yet), called with the mutex locked.
float FieldStreams::getFollowersPeriod(const FieldStream &stream, float period) {
    for (unsigned i = 0; i < stream.numFollowers; i++) {
        if (period == 0 || stream.followers[i].period < period) {
            period = stream.followers[i].period;
        }
    }
    return period;
}

// The stream is as fast as its locked followers need it, called with the mutex locked.
bool FieldStreams::isPeriodLocked(const FieldStream &stream) {
    bool isLocked = false;
    for (unsigned i = 0; i < stream.numFollowers; i++) {
        const FieldStream::Follower &follower = stream.followers[i];
        if (follower.lockedPeriod > 0) {
            // (NAN: it must be asked for again)
            if (!(stream.requestedPeriod > 0 && stream.requestedPeriod <= limitPeriod(stream, follower.lockedPeriod))) {
                return false;
            }
            isLocked = true;
        }
    }
    return isLocked;
}

// New generation with the period, called with the mutex locked.
void FieldStreams::restart(FieldStream &stream, float period) {
    stream.generation = stream.generation == 255 ? 1 : stream.generation + 1;
    stream.requestedPeriod = period;
    // the chunks of the previous generation are ignored from now on
    stream.receiving = false;

    for (unsigned i = 0; i < stream.numFollowers; i++) {
        stream.followers[i].sink->onFieldStreamRestarted();
    }
}

// The stream started again, its first chunk is of this duration: the time it was
// stopped is without a value, the YT histories of all the fields stay at the same
// time. Called with the mutex locked.
void FieldStreams::continueYtHistory(FieldStream &stream, double duration) {
    // a value of a short YT period is always of whole readings
    bool isShort = ytPeriod < MAX_YT_LAG;
    if (isShort) {
        stream.ytHistory.resetValue();
    }

    double newest = 0;
    for (unsigned i = 0; i < numStreams; i++) {
        newest = std::max(newest, streams[i].ytHistory.getTime(ytPeriod));
    }
    double lag = newest - stream.ytHistory.getTime(ytPeriod) - duration;
    if (lag > MAX_YT_LAG) {
        if (isShort) {
            stream.ytHistory.add(NAN, ytPeriod, ytPeriod, stream.numBits > 0, (uint32_t)(lag / ytPeriod));
        } else {
            stream.ytHistory.add(NAN, lag, ytPeriod, stream.numBits > 0);
        }
    }
}

bool FieldStreams::setPushPeriod(int fieldIndex, float period) {
    FieldStream *stream = findStream(fieldIndex);
    if (!stream) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex);
    stream->pushPeriod = period;
    return true;
}

bool FieldStreams::addFollower(int fieldIndex, FieldStreamSink *sink, float period, float lockedPeriod) {
    if (!(period > 0)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex);
    FieldStream *stream = findStream(fieldIndex);
    if (!stream) {
        return false;
    }
    unsigned i = 0;
    while (i < stream->numFollowers && stream->followers[i].sink != sink) {
        i++;
    }
    if (i == FieldStream::MAX_FOLLOWERS) {
        return false;
    }
    stream->followers[i].sink = sink;
    stream->followers[i].period = period;
    stream->followers[i].lockedPeriod = lockedPeriod;
    if (i == stream->numFollowers) {
        stream->numFollowers++;
    }
    return true;
}

bool FieldStreams::removeFollower(int fieldIndex, FieldStreamSink *sink) {
    std::lock_guard<std::mutex> lock(mutex);
    FieldStream *stream = findStream(fieldIndex);
    for (unsigned i = 0; stream && i < stream->numFollowers; i++) {
        if (stream->followers[i].sink == sink) {
            stream->followers[i] = stream->followers[--stream->numFollowers];
            return true;
        }
    }
    return false;
}

float FieldStreams::getFollowerPeriod(int fieldIndex, float period) {
    FieldStream *stream = findStream(fieldIndex);
    return stream ? limitPeriod(*stream, period) : 0;
}

float FieldStreams::getPresentFollowerPeriod(int fieldIndex, float period) {
    std::lock_guard<std::mutex> lock(mutex);
    FieldStream *stream = findStream(fieldIndex);
    if (!stream) {
        return 0;
    }
    float shortest = limitPeriod(*stream, period);
    if (stream->receiving && stream->requestedPeriod > 0 && stream->requestedPeriod <= shortest) {
        // the module was asked for it, and this is what it does
        return std::max(shortest, stream->period);
    }
    return shortest;
}

uint32_t FieldStreams::onSamplesReceived(const uint8_t *value, uint32_t valueLength, uint32_t &lostSamples) {
    bb3_field_samples_header_t header;
    if (valueLength < sizeof(header)) {
        modules::reportModuleError(slotIndex, "invalid field samples length %u", (unsigned)valueLength);
        return 0;
    }
    memcpy(&header, value, sizeof(header));

    uint16_t fieldIndex = header.field_index;
    uint8_t generation = header.generation;
    bb3_sample_format_t format = (bb3_sample_format_t)header.format;
    uint16_t count = header.count;
    uint32_t seq = header.first_sample;
    float period = header.period;

    const uint8_t *samples = value + sizeof(header);
    uint32_t samplesLength = valueLength - (uint32_t)sizeof(header);

    // raw formats: value = offset + scale * raw
    bb3_field_samples_transform_t transform = { 0, 1.0f };
    uint32_t sampleSize;
    if (format == BB3_SAMPLE_FORMAT_UINT8) {
        sampleSize = 1;
    } else if (format == BB3_SAMPLE_FORMAT_INT16 || format == BB3_SAMPLE_FORMAT_INT24) {
        if (samplesLength < sizeof(transform)) {
            return 0;
        }
        memcpy(&transform, samples, sizeof(transform));
        samples += sizeof(transform);
        samplesLength -= (uint32_t)sizeof(transform);
        sampleSize = format == BB3_SAMPLE_FORMAT_INT16 ? 2 : 3;
    } else {
        modules::reportModuleError(slotIndex, "unknown field samples format %d", (int)format);
        return 0;
    }

    // A chunk fits in one frame, so it has at most as many samples as the
    // largest frame has bytes (1 byte per sample of a bits chunk): 4 KB
    // frames of the USB and the local bridge.
    static const uint32_t MAX_CHUNK_SAMPLES = 4096;
    if ((uint32_t)count * sampleSize > samplesLength || count > MAX_CHUNK_SAMPLES) {
        modules::reportModuleError(slotIndex, "invalid field samples length %u, count %u", (unsigned)valueLength, (unsigned)count);
        return 0;
    }

    // control thread only
    static float g_values[MAX_CHUNK_SAMPLES];
    for (uint32_t i = 0; i < count; i++) {
        if (format == BB3_SAMPLE_FORMAT_UINT8) {
            g_values[i] = samples[0];
        } else if (format == BB3_SAMPLE_FORMAT_INT16) {
            int16_t raw;
            memcpy(&raw, samples, sizeof(int16_t));
            g_values[i] = transform.offset + transform.scale * raw;
        } else {
            // sign extended i24, little endian
            int32_t raw = (int32_t)((uint32_t)samples[0] << 8 | (uint32_t)samples[1] << 16 | (uint32_t)samples[2] << 24) >> 8;
            g_values[i] = transform.offset + transform.scale * raw;
        }
        samples += sampleSize;
    }

    // the full range: the limits of the raw format through the transform
    float rangeMin = 0;
    float rangeMax = 255;
    if (format != BB3_SAMPLE_FORMAT_UINT8) {
        float rawMin = format == BB3_SAMPLE_FORMAT_INT16 ? -32768.0f : -8388608.0f;
        float rawMax = format == BB3_SAMPLE_FORMAT_INT16 ? 32767.0f : 8388607.0f;
        float a = transform.offset + transform.scale * rawMin;
        float b = transform.offset + transform.scale * rawMax;
        rangeMin = a < b ? a : b;
        rangeMax = a < b ? b : a;
    }

    return addSamples(fieldIndex, generation, seq, period, g_values, count, format == BB3_SAMPLE_FORMAT_UINT8,
                      rangeMin, rangeMax, lostSamples);
}

uint32_t FieldStreams::addSamples(uint16_t fieldIndex, uint8_t generation, uint32_t seq, float period, const float *values,
                                  uint32_t count, bool bits, float rangeMin, float rangeMax, uint32_t &lostSamples) {
    FieldStream *stream = findStream(fieldIndex);
    if (!stream || generation != stream->generation || !(period > 0) || (hasYtHistory && ytPeriod <= 0)) {
        return 0;
    }

    std::lock_guard<std::mutex> lock(mutex);

    if (!stream->receiving || period != stream->period) {
        stream->receiving = true;
        stream->period = period;
        stream->nextSeq = seq;
        if (hasYtHistory) {
            continueYtHistory(*stream, (double)period * count);
        }
    }

    if (seq != stream->nextSeq) {
        uint32_t numLost = seq - stream->nextSeq;
        if ((int32_t)numLost > 0) {
            lostSamples += numLost;
            // the time of the lost (or invalid) samples, the YT values
            // without a valid sample are NAN
            if (hasYtHistory) {
                stream->ytHistory.add(NAN, period, ytPeriod, stream->numBits > 0, numLost);
            }
        }
        stream->nextSeq = seq;
    }

    if (hasYtHistory) {
        double time = stream->ytHistory.getTime(ytPeriod);
        for (uint32_t i = 0; i < count; i++) {
            stream->ytHistory.add(values[i], period, ytPeriod, stream->numBits > 0);
        }
        for (auto &product : products) {
            if (product->streams[0] == stream || product->streams[1] == stream) {
                product->addReadings(stream, time, values, count, ytPeriod);
            }
        }
    }

    stream->nextSeq = seq + count;

    stream->rangeMin = rangeMin;
    stream->rangeMax = rangeMax;

    for (unsigned i = 0; i < stream->numFollowers; i++) {
        stream->followers[i].sink->onFieldSamples(seq, values, count, period);
    }
    if (stream->pushPeriod > 0 && g_pushSamplesHandler) {
        g_pushSamplesHandler(slotIndex, fieldIndex, generation, seq, period, values, count, bits, rangeMin, rangeMax);
    }

    return count;
}

void FieldStreams::onSyncReceived(const uint8_t *value, uint32_t valueLength) {
    bb3_field_sync_header_t header = {};
    if (valueLength >= sizeof(header)) {
        memcpy(&header, value, sizeof(header));
    }
    if (valueLength < sizeof(header) || valueLength != sizeof(header) + header.count * sizeof(bb3_field_sync_entry_t)) {
        modules::reportModuleError(slotIndex, "invalid field sync length %u", (unsigned)valueLength);
        return;
    }

    const uint8_t *p = value + sizeof(header);
    for (uint8_t i = 0; i < header.count; i++, p += sizeof(bb3_field_sync_entry_t)) {
        bb3_field_sync_entry_t entry;
        memcpy(&entry, p, sizeof(entry));
        addSync(entry.field_index, entry.generation, header.sync_seq, entry.sample, entry.fraction);
    }
}

void FieldStreams::addSync(uint16_t fieldIndex, uint8_t generation, uint32_t syncSeq, uint32_t seq, float fraction) {
    std::lock_guard<std::mutex> lock(mutex);
    FieldStream *stream = findStream(fieldIndex);
    if (!stream) {
        return;
    }
    if (generation == stream->generation) {
        for (unsigned i = 0; i < stream->numFollowers; i++) {
            stream->followers[i].sink->onFieldSync(syncSeq, seq, fraction);
        }
    }
    if (stream->pushPeriod > 0 && generation == stream->generation && g_pushSyncHandler) {
        g_pushSyncHandler(slotIndex, fieldIndex, generation, syncSeq, seq, fraction);
    }
}

FieldStream *FieldStreams::findStream(int fieldIndex) {
    for (unsigned i = 0; i < numStreams; i++) {
        if (streams[i].fieldIndex == fieldIndex) {
            return &streams[i];
        }
    }
    return nullptr;
}

bool FieldStreams::getFullRange(int fieldIndex, float &rangeMin, float &rangeMax) {
    FieldStream *stream = findStream(fieldIndex);
    if (!stream) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex);
    rangeMin = stream->rangeMin;
    rangeMax = stream->rangeMax;
    return !isnan(rangeMin) && !isnan(rangeMax);
}

float FieldStreams::getMaxSampleRate() {
    float maxSampleRate = 0;
    for (unsigned i = 0; i < numStreams; i++) {
        if (streams[i].numBits == 0 && streams[i].maxSampleRate > maxSampleRate) {
            maxSampleRate = streams[i].maxSampleRate;
        }
    }
    return maxSampleRate;
}

bool FieldStreams::getYtHistory(int fieldIndex, uint32_t endPosition, flow::YtHistoryValue *values, uint32_t count, uint32_t &position, float &period) {
    std::lock_guard<std::mutex> lock(mutex);

    const YtHistory *ytHistory = nullptr;
    if (const FieldStream *stream = findStream(fieldIndex)) {
        ytHistory = &stream->ytHistory;
    } else {
        for (const auto &product : products) {
            if (product->fieldIndex == fieldIndex) {
                ytHistory = &product->ytHistory;
            }
        }
    }
    if (!ytHistory) {
        return false;
    }

    position = (uint32_t)ytHistory->position;
    period = ytPeriod;
    ytHistory->get(endPosition, values, count);
    return true;
}

} // namespace modules
} // namespace eez
