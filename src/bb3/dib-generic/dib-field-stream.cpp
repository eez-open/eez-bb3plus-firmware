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

#include <bb3p-dib-module.h>

#include "dib-generic.h"
#include "dib-field-stream.h"

namespace eez {
namespace dib_generic {

// periods that should be equal can differ in the last float digits (e.g. the
// period rounded by the module)
static const double PERIOD_TOLERANCE = 1e-4;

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
    ytTime = 0;
}

// Adds a sample that covers the stream period to the YT history: averaged
// with the next samples if the YT period is longer (bits: AND and OR),
// repeated if it is shorter. A NAN sample makes the YT values it is part of
// NAN.
void FieldStream::addSample(float value, float ytPeriod) {
    uint8_t bitsValue = bits && value >= 0 && value <= 255 ? (uint8_t)value : 0;
    double remaining = period;
    uint32_t numValues = 0;
    while (remaining > 0) {
        double time = ytPeriod - ytTime;
        if (time > remaining) {
            time = remaining;
        }
        if (bits) {
            ytAnd &= bitsValue;
            ytOr |= bitsValue;
        } else {
            ytSum += value * time;
        }
        ytTime += time;
        remaining -= time;

        if (ytTime >= ytPeriod * (1 - PERIOD_TOLERANCE)) {
            ytHistory[ytPosition % YT_HISTORY_SIZE] = bits ? (float)(ytAnd | (ytOr << 8)) : (float)(ytSum / ytTime);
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

void FieldStreams::init(GenericModule *module_, const Metadata *metadata) {
    module = module_;

    numStreams = 0;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count; fieldIndex++) {
        if (metadata->customFields[fieldIndex]->flags & DIB_FIELD_FLAG_SAMPLED) {
            numStreams++;
        }
    }

    if (numStreams == 0) {
        return;
    }

    // 4 KB of YT history per field, from the eez allocator as the other
    // module buffers
    streams = (FieldStream *)alloc(numStreams * sizeof(FieldStream), 0x6f1d42b9);
    if (!streams) {
        printf("Memory allocation failed in DIB module for field streams\n");
        numStreams = 0;
        return;
    }

    unsigned i = 0;
    for (uint32_t fieldIndex = 0; fieldIndex < metadata->customFields.count; fieldIndex++) {
        const DibCustomFieldsMetadata *customField = metadata->customFields[fieldIndex];
        if (customField->flags & DIB_FIELD_FLAG_SAMPLED) {
            FieldStream &stream = streams[i++];
            stream.fieldIndex = (uint16_t)fieldIndex;
            stream.measurement = customField->measurement;
            stream.measurementChannel = customField->measurementChannel;
            stream.unit = customField->unit;
            stream.maxSampleRate = customField->maxSampleRate;
            stream.bits = customField->valueType == VALUE_TYPE_INT32;
            stream.generation = 0;
            stream.requestedPeriod = 0;
            stream.receiving = false;
            stream.period = 0;
            stream.nextSeq = 0;
            stream.dlogSink = nullptr;
            stream.dlogGeneration = 0;
            stream.clearYtHistory();
            printf("Sampled field %s, max sample rate %g S/s%s\n", (const char *)customField->name, customField->maxSampleRate, stream.bits ? ", bits" : "");
        }
    }

    const char *ytRateField = (const char *)metadata->ytRateField;
    ytRateFieldIndex = ytRateField && *ytRateField ? module->findDibField(ytRateField) : -1;
    if (ytRateField && *ytRateField && ytRateFieldIndex == -1) {
        printf("YT rate field %s not found\n", ytRateField);
    }
}

void FieldStreams::resetSentState() {
    for (unsigned i = 0; i < numStreams; i++) {
        streams[i].requestedPeriod = 0;
    }
}

void FieldStreams::queueFields() {
    if (numStreams == 0) {
        return;
    }

    float period = YT_PERIOD_MIN;
    if (ytRateFieldIndex != -1) {
        period = module->getDibField(ytRateFieldIndex).toFloat();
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

    for (unsigned i = 0; i < numStreams; i++) {
        FieldStream &stream = streams[i];

        // while the data logging reads the stream, its period doesn't change
        // (the YT history follows it), unless it must be sent again
        if (stream.dlogSink && stream.requestedPeriod != 0) {
            continue;
        }

        float streamPeriod = limitPeriod(stream, ytPeriod);
        if (streamPeriod == stream.requestedPeriod) {
            continue;
        }

        FieldStreamSink *lostSink;
        {
            std::lock_guard<std::mutex> lock(mutex);
            // e.g. after resync, the stream restarts without DIB SYNC
            lostSink = stream.dlogSink;
            stream.dlogSink = nullptr;
            restart(stream, streamPeriod);
        }
        if (lostSink) {
            lostSink->onFieldStreamLost();
        }

        queueStreamField(stream, 0);
    }
}

// not faster than the field can be sampled, the bit fields always at the
// max sample rate (the YT history shows each change)
float FieldStreams::limitPeriod(const FieldStream &stream, float period) {
    if (stream.maxSampleRate > 0 && (stream.bits || period < 1.0f / stream.maxSampleRate)) {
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

void FieldStreams::queueStreamField(const FieldStream &stream, uint8_t flags) {
    // u16 field index, u8 generation, u8 flags, f32 period
    uint8_t value[8];
    memcpy(value, &stream.fieldIndex, sizeof(uint16_t));
    value[2] = stream.generation;
    value[3] = flags;
    memcpy(value + 4, &stream.requestedPeriod, sizeof(float));
    module->comm.queueField(BB3P_FIELD_TAG_FIELD_STREAM, nullptr, value, sizeof(value));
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

    queueStreamField(*stream, BB3P_FIELD_STREAM_FLAG_START_ON_DIB_SYNC);

    return streamPeriod;
}

void FieldStreams::stopDlog(int fieldIndex) {
    FieldStream *stream = findStream(fieldIndex);
    if (stream) {
        std::lock_guard<std::mutex> lock(mutex);
        stream->dlogSink = nullptr;
        if (!stream->receiving) {
            // it didn't start (no DIB SYNC), queueFields starts it again
            stream->requestedPeriod = 0;
        }
    }
}

uint32_t FieldStreams::onSamplesReceived(const uint8_t *value, uint32_t valueLength, uint32_t &lostSamples) {
    if (valueLength < BB3P_FIELD_SAMPLES_HEADER_SIZE) {
        printf("Invalid DIB module field samples length: %u\n", (unsigned)valueLength);
        return 0;
    }

    uint16_t fieldIndex;
    uint16_t count;
    uint32_t seq;
    float period;
    memcpy(&fieldIndex, value, sizeof(fieldIndex));
    uint8_t generation = value[2];
    uint8_t format = value[3];
    memcpy(&count, value + 6, sizeof(count));
    memcpy(&seq, value + 8, sizeof(seq));
    memcpy(&period, value + 12, sizeof(period));

    const uint8_t *samples = value + BB3P_FIELD_SAMPLES_HEADER_SIZE;
    uint32_t samplesLength = valueLength - BB3P_FIELD_SAMPLES_HEADER_SIZE;

    // raw formats: value = offset + scale * raw
    float offset = 0;
    float scale = 1.0f;
    uint32_t sampleSize;
    if (format == BB3P_SAMPLE_FORMAT_FLOAT) {
        sampleSize = sizeof(float);
    } else if (format == BB3P_SAMPLE_FORMAT_UINT8) {
        sampleSize = 1;
    } else if (format == BB3P_SAMPLE_FORMAT_INT16 || format == BB3P_SAMPLE_FORMAT_INT24) {
        if (samplesLength < 2 * sizeof(float)) {
            return 0;
        }
        memcpy(&offset, samples, sizeof(float));
        memcpy(&scale, samples + sizeof(float), sizeof(float));
        samples += 2 * sizeof(float);
        samplesLength -= 2 * sizeof(float);
        sampleSize = format == BB3P_SAMPLE_FORMAT_INT16 ? 2 : 3;
    } else {
        printf("Unknown DIB module field samples format: %d\n", (int)format);
        return 0;
    }

    if ((uint32_t)count * sampleSize > samplesLength) {
        printf("Invalid DIB module field samples length: %u, count %u\n", (unsigned)valueLength, (unsigned)count);
        return 0;
    }

    FieldStream *stream = findStream(fieldIndex);
    if (!stream || generation != stream->generation || !(period > 0) || ytPeriod <= 0) {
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
            // gap in the YT history, at most the whole history
            double ytValues = (double)numLost * period / ytPeriod;
            if (ytValues > FieldStream::YT_HISTORY_SIZE) {
                ytValues = FieldStream::YT_HISTORY_SIZE;
            }
            stream->resetYtValue();
            for (uint32_t i = 0; i < (uint32_t)ytValues; i++) {
                stream->ytHistory[stream->ytPosition % FieldStream::YT_HISTORY_SIZE] = NAN;
                stream->ytPosition++;
            }
        }
        stream->nextSeq = seq;
    }

    // samples for the data logging, a chunk fits in the frame (4 KB)
    static float g_dlogValues[4096 / 2];
    bool dlog = stream->dlogSink && generation == stream->dlogGeneration && count <= sizeof(g_dlogValues) / sizeof(float);

    for (uint32_t i = 0; i < count; i++) {
        float sample;
        if (format == BB3P_SAMPLE_FORMAT_FLOAT) {
            memcpy(&sample, samples, sizeof(float));
        } else if (format == BB3P_SAMPLE_FORMAT_UINT8) {
            sample = samples[0];
        } else if (format == BB3P_SAMPLE_FORMAT_INT16) {
            int16_t raw;
            memcpy(&raw, samples, sizeof(int16_t));
            sample = offset + scale * raw;
        } else {
            // sign extended i24, little endian
            int32_t raw = (int32_t)((uint32_t)samples[0] << 8 | (uint32_t)samples[1] << 16 | (uint32_t)samples[2] << 24) >> 8;
            sample = offset + scale * raw;
        }
        samples += sampleSize;

        stream->addSample(sample, ytPeriod);

        if (dlog) {
            g_dlogValues[i] = sample;
        }
    }

    stream->nextSeq = seq + count;

    if (dlog) {
        stream->dlogSink->onFieldSamples(seq, g_dlogValues, count, period);
    }

    return count;
}

void FieldStreams::onSyncReceived(const uint8_t *value, uint32_t valueLength) {
    // u32 seq, u8 count, u8 reserved[3], count x (u16 field index, u8
    // generation, u8 flags, u32 seq, f32 fraction)
    if (valueLength < BB3P_FIELD_SYNC_HEADER_SIZE || valueLength != BB3P_FIELD_SYNC_HEADER_SIZE + value[4] * BB3P_FIELD_SYNC_ENTRY_SIZE) {
        printf("Invalid DIB module field sync length: %u\n", (unsigned)valueLength);
        return;
    }

    uint32_t dibSyncSeq;
    memcpy(&dibSyncSeq, value, sizeof(dibSyncSeq));
    uint8_t count = value[4];

    std::lock_guard<std::mutex> lock(mutex);

    const uint8_t *entry = value + BB3P_FIELD_SYNC_HEADER_SIZE;
    for (uint8_t i = 0; i < count; i++, entry += BB3P_FIELD_SYNC_ENTRY_SIZE) {
        uint16_t fieldIndex;
        uint32_t seq;
        float fraction;
        memcpy(&fieldIndex, entry, sizeof(fieldIndex));
        uint8_t generation = entry[2];
        uint8_t flags = entry[3];
        memcpy(&seq, entry + 4, sizeof(seq));
        memcpy(&fraction, entry + 8, sizeof(fraction));

        FieldStream *stream = findStream(fieldIndex);
        if (stream && stream->dlogSink && generation == stream->dlogGeneration) {
            stream->dlogSink->onFieldSync(dibSyncSeq, seq, fraction, (flags & BB3P_FIELD_SYNC_FLAG_STARTED) != 0);
        }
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

FieldStream *FieldStreams::findMeasurement(int subchannelIndex, uint8_t measurement) {
    for (unsigned i = 0; i < numStreams; i++) {
        if (streams[i].measurement == measurement && streams[i].measurementChannel == subchannelIndex) {
            return &streams[i];
        }
    }
    return nullptr;
}

float FieldStreams::getMaxSampleRate() {
    float maxSampleRate = 0;
    for (unsigned i = 0; i < numStreams; i++) {
        if (!streams[i].bits && streams[i].maxSampleRate > maxSampleRate) {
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

    if (endPosition == 0xFFFFFFFF) {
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

} // namespace dib_generic
} // namespace eez
