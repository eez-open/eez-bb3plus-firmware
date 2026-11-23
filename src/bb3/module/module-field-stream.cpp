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

#include <eez/core/alloc.h>
#include <eez/core/util.h>
#include <eez/flow/hooks.h>

#include <bb3-protocol.h>

#include "module.h"
#include "module-field-stream.h"

#include <bb3/debug_log.h>

namespace eez {
namespace modules {

// periods that should be equal can differ in the last float digits (e.g. the
// period rounded by the module)
static const double PERIOD_TOLERANCE = 1e-4;

static PushSamplesHandler g_pushSamplesHandler;
static PushSyncHandler g_pushSyncHandler;

void setPushSamplesHandler(PushSamplesHandler handler) {
    g_pushSamplesHandler = handler;
}

void setPushSyncHandler(PushSyncHandler handler) {
    g_pushSyncHandler = handler;
}

void FieldStream::clearYtHistory() {
    for (uint32_t i = 0; i < YT_HISTORY_SIZE; i++) {
        ytHistory[i] = NAN;
    }
    ytPosition = 0;
    resetYtValue();
}

void FieldStream::resetYtValue() {
    ytSum = 0;
    ytAnd = 0xFF;
    ytOr = 0;
    ytValidTime = 0;
    ytTime = 0;
}

// Adds count samples of the value, each covering the stream period, to the
// YT history: averaged with the next samples if the YT period is longer
// (bits: AND and OR), repeated if it is shorter. A NAN sample (lost) is left
// out, a YT value without a valid sample is NAN.
void FieldStream::addSample(float value, float ytPeriod, uint32_t count) {
    bool valid = !isnan(value);
    uint8_t bitsValue = numBits > 0 && value >= 0 && value <= 255 ? (uint8_t)value : 0;
    double remaining = (double)period * count;
    uint32_t numValues = 0;
    while (remaining > 0) {
        double time = ytPeriod - ytTime;
        if (time > remaining) {
            time = remaining;
        }
        if (valid) {
            if (numBits > 0) {
                ytAnd &= bitsValue;
                ytOr |= bitsValue;
            } else {
                ytSum += value * time;
            }
            ytValidTime += time;
        }
        ytTime += time;
        remaining -= time;

        if (ytTime >= ytPeriod * (1 - PERIOD_TOLERANCE)) {
            ytHistory[ytPosition % YT_HISTORY_SIZE] = !(ytValidTime > 0) ? NAN : numBits > 0 ? (float)(ytAnd | (ytOr << 8)) : (float)(ytSum / ytValidTime);
            ytPosition++;
            resetYtValue();

            // the rest would only overwrite the whole history again
            if (++numValues == YT_HISTORY_SIZE) {
                break;
            }
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

// the state of a new stream: not asked for yet, no data logging or push
// subscriptions, empty YT history
static void resetStream(FieldStream &stream) {
    stream.rangeMin = NAN;
    stream.rangeMax = NAN;
    stream.generation = 0;
    stream.requestedPeriod = NAN;
    stream.receiving = false;
    stream.period = 0;
    stream.nextSeq = 0;
    stream.dlogSink = nullptr;
    stream.dlogGeneration = 0;
    stream.pushPeriod = 0;
    stream.clearYtHistory();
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

    // 4 KB of YT history per field, from the eez allocator as the other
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

    // the count is 0 while the array is replaced, for a thread that reads
    // them without the mutex
    std::lock_guard<std::mutex> lock(mutex);
    FieldStream *oldStreams = streams;
    numStreams = 0;
    streams = newStreams;
    numStreams = count;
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
                streams[i].clearYtHistory();
            }
        }
    }

    for (unsigned i = 0; i < numStreams; i++) {
        FieldStream &stream = streams[i];

        // while the data logging reads the stream, its period doesn't change
        // (the YT history follows it), unless it must be asked for again
        if (stream.dlogSink && !isnan(stream.requestedPeriod)) {
            continue;
        }

        // a push port subscription can need it faster than the YT history,
        // without the YT history only the subscription (0: stopped)
        float period = hasYtHistory ? ytPeriod : 0;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (stream.pushPeriod > 0 && (period == 0 || stream.pushPeriod < period)) {
                period = stream.pushPeriod;
            }
        }

        float streamPeriod = period > 0 ? limitPeriod(stream, period) : 0;
        if (streamPeriod == stream.requestedPeriod) {
            continue;
        }

        FieldStreamSink *lostSink;
        {
            std::lock_guard<std::mutex> lock(mutex);
            // e.g. after resync, the stream restarts without sync
            lostSink = stream.dlogSink;
            stream.dlogSink = nullptr;
            restart(stream, streamPeriod);
        }
        if (lostSink) {
            lostSink->onFieldStreamLost();
        }

        requestStream(stream, 0);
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

// New generation with the period, called with the mutex locked.
void FieldStreams::restart(FieldStream &stream, float period) {
    stream.generation = stream.generation == 255 ? 1 : stream.generation + 1;
    stream.requestedPeriod = period;
    // the chunks of the previous generation are ignored from now on
    stream.receiving = false;
    stream.resetYtValue();
}

void FieldStreams::requestStream(const FieldStream &stream, uint8_t flags) {
    owner->requestFieldStream(stream.fieldIndex, stream.generation, flags, stream.requestedPeriod);
}

float FieldStreams::getDlogPeriod(int fieldIndex, float period) {
    FieldStream *stream = findStream(fieldIndex);
    if (!stream) {
        return 0;
    }

    // the YT history can need it faster
    float streamPeriod = period;
    if (ytPeriod > 0 && ytPeriod < streamPeriod) {
        streamPeriod = ytPeriod;
    }
    return limitPeriod(*stream, streamPeriod);
}

float FieldStreams::startDlog(int fieldIndex, FieldStreamSink *sink, float period) {
    FieldStream *stream = findStream(fieldIndex);
    if (!stream) {
        return 0;
    }

    float streamPeriod = getDlogPeriod(fieldIndex, period);

    {
        std::lock_guard<std::mutex> lock(mutex);
        restart(*stream, streamPeriod);
        stream->dlogSink = sink;
        stream->dlogGeneration = stream->generation;
    }

    requestStream(*stream, BB3_FIELD_STREAM_FLAG_START_ON_SYNC);

    return streamPeriod;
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

void FieldStreams::stopDlog(int fieldIndex) {
    FieldStream *stream = findStream(fieldIndex);
    if (stream) {
        std::lock_guard<std::mutex> lock(mutex);
        stream->dlogSink = nullptr;
        if (!stream->receiving) {
            // it didn't start (no sync), queueFields starts it again
            stream->requestedPeriod = NAN;
        }
    }
}

uint32_t FieldStreams::onSamplesReceived(const uint8_t *value, uint32_t valueLength, uint32_t &lostSamples) {
    if (valueLength < BB3_FIELD_SAMPLES_HEADER_SIZE) {
        modules::reportModuleError(slotIndex, "invalid field samples length %u", (unsigned)valueLength);
        return 0;
    }

    uint16_t fieldIndex;
    uint16_t count;
    uint32_t seq;
    float period;
    memcpy(&fieldIndex, value, sizeof(fieldIndex));
    uint8_t generation = value[2];
    bb3_sample_format_t format = (bb3_sample_format_t)value[3];
    memcpy(&count, value + 6, sizeof(count));
    memcpy(&seq, value + 8, sizeof(seq));
    memcpy(&period, value + 12, sizeof(period));

    const uint8_t *samples = value + BB3_FIELD_SAMPLES_HEADER_SIZE;
    uint32_t samplesLength = valueLength - BB3_FIELD_SAMPLES_HEADER_SIZE;

    // raw formats: value = offset + scale * raw
    float offset = 0;
    float scale = 1.0f;
    uint32_t sampleSize;
    if (format == BB3_SAMPLE_FORMAT_UINT8) {
        sampleSize = 1;
    } else if (format == BB3_SAMPLE_FORMAT_INT16 || format == BB3_SAMPLE_FORMAT_INT24) {
        // the transform: f32 offset, f32 scale
        if (samplesLength < BB3_FIELD_SAMPLES_TRANSFORM_SIZE) {
            return 0;
        }
        memcpy(&offset, samples, sizeof(float));
        memcpy(&scale, samples + sizeof(float), sizeof(float));
        samples += BB3_FIELD_SAMPLES_TRANSFORM_SIZE;
        samplesLength -= BB3_FIELD_SAMPLES_TRANSFORM_SIZE;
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
            g_values[i] = offset + scale * raw;
        } else {
            // sign extended i24, little endian
            int32_t raw = (int32_t)((uint32_t)samples[0] << 8 | (uint32_t)samples[1] << 16 | (uint32_t)samples[2] << 24) >> 8;
            g_values[i] = offset + scale * raw;
        }
        samples += sampleSize;
    }

    // the full range: the limits of the raw format through the transform
    float rangeMin = 0;
    float rangeMax = 255;
    if (format != BB3_SAMPLE_FORMAT_UINT8) {
        float rawMin = format == BB3_SAMPLE_FORMAT_INT16 ? -32768.0f : -8388608.0f;
        float rawMax = format == BB3_SAMPLE_FORMAT_INT16 ? 32767.0f : 8388607.0f;
        float a = offset + scale * rawMin;
        float b = offset + scale * rawMax;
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
        stream->resetYtValue();
    }

    if (seq != stream->nextSeq) {
        uint32_t numLost = seq - stream->nextSeq;
        if ((int32_t)numLost > 0) {
            lostSamples += numLost;
            // the time of the lost (or invalid) samples, the YT values
            // without a valid sample are NAN
            if (hasYtHistory) {
                stream->addSample(NAN, ytPeriod, numLost);
            }
        }
        stream->nextSeq = seq;
    }

    if (hasYtHistory) {
        for (uint32_t i = 0; i < count; i++) {
            stream->addSample(values[i], ytPeriod);
        }
    }

    stream->nextSeq = seq + count;

    stream->rangeMin = rangeMin;
    stream->rangeMax = rangeMax;

    if (stream->dlogSink && generation == stream->dlogGeneration) {
        stream->dlogSink->onFieldSamples(seq, values, count, period);
    }
    if (stream->pushPeriod > 0 && g_pushSamplesHandler) {
        g_pushSamplesHandler(slotIndex, fieldIndex, generation, seq, period, values, count, bits, rangeMin, rangeMax);
    }

    return count;
}

void FieldStreams::onSyncReceived(const uint8_t *value, uint32_t valueLength) {
    // u32 seq, u8 count, u8 reserved[3], count x (u16 field index, u8
    // generation, u8 flags, u32 seq, f32 fraction)
    if (valueLength < BB3_FIELD_SYNC_HEADER_SIZE || valueLength != BB3_FIELD_SYNC_HEADER_SIZE + value[4] * BB3_FIELD_SYNC_ENTRY_SIZE) {
        modules::reportModuleError(slotIndex, "invalid field sync length %u", (unsigned)valueLength);
        return;
    }

    uint32_t syncSeq;
    memcpy(&syncSeq, value, sizeof(syncSeq));
    uint8_t count = value[4];

    const uint8_t *entry = value + BB3_FIELD_SYNC_HEADER_SIZE;
    for (uint8_t i = 0; i < count; i++, entry += BB3_FIELD_SYNC_ENTRY_SIZE) {
        uint16_t fieldIndex;
        uint32_t seq;
        float fraction;
        memcpy(&fieldIndex, entry, sizeof(fieldIndex));
        uint8_t generation = entry[2];
        uint8_t flags = entry[3];
        memcpy(&seq, entry + 4, sizeof(seq));
        memcpy(&fraction, entry + 8, sizeof(fraction));
        addSync(fieldIndex, generation, syncSeq, seq, fraction, (flags & BB3_FIELD_SYNC_FLAG_STARTED) != 0);
    }
}

void FieldStreams::addSync(uint16_t fieldIndex, uint8_t generation, uint32_t syncSeq, uint32_t seq, float fraction, bool started) {
    std::lock_guard<std::mutex> lock(mutex);
    FieldStream *stream = findStream(fieldIndex);
    if (!stream) {
        return;
    }
    if (stream->dlogSink && generation == stream->dlogGeneration) {
        stream->dlogSink->onFieldSync(syncSeq, seq, fraction, started);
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

bool FieldStreams::getYtHistory(int fieldIndex, uint32_t endPosition, float *values, uint32_t count, uint32_t &position, float &period) {
    FieldStream *stream = findStream(fieldIndex);
    if (!stream) {
        return false;
    }

    std::lock_guard<std::mutex> lock(mutex);

    position = stream->ytPosition;
    period = ytPeriod;

    if (endPosition == flow::YT_HISTORY_NEWEST) {
        endPosition = position;
    }

    for (uint32_t i = 0; i < count; i++) {
        // position of the value, oldest first, it must be written and not
        // overwritten yet
        int64_t valuePosition = (int64_t)endPosition - count + i;
        if (valuePosition < 0 || valuePosition >= position || position - valuePosition > FieldStream::YT_HISTORY_SIZE) {
            values[i] = NAN;
        } else {
            values[i] = stream->ytHistory[valuePosition % FieldStream::YT_HISTORY_SIZE];
        }
    }

    return true;
}

} // namespace modules
} // namespace eez
