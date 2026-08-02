/*
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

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
    ytSum = 0;
    ytTime = 0;
}

// Adds a sample that covers the stream period to the YT history: averaged
// with the next samples if the YT period is longer, repeated if it is
// shorter. A NAN sample makes the YT values it is part of NAN.
void FieldStream::addSample(float value, float ytPeriod) {
    double remaining = period;
    uint32_t numValues = 0;
    while (remaining > 0) {
        double time = ytPeriod - ytTime;
        if (time > remaining) {
            time = remaining;
        }
        ytSum += value * time;
        ytTime += time;
        remaining -= time;

        if (ytTime >= ytPeriod * (1 - PERIOD_TOLERANCE)) {
            ytHistory[ytPosition % YT_HISTORY_SIZE] = (float)(ytSum / ytTime);
            ytPosition++;
            ytSum = 0;
            ytTime = 0;

            // the rest would only overwrite the whole history again
            if (++numValues == YT_HISTORY_SIZE) {
                break;
            }
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

void FieldStreams::init(GenericModule *module, const Metadata *metadata) {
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
    // module buffers (external RAM on STM32)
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
            stream.maxSampleRate = customField->maxSampleRate;
            stream.generation = 0;
            stream.requestedPeriod = 0;
            stream.receiving = false;
            stream.period = 0;
            stream.nextSeq = 0;
            stream.clearYtHistory();
            printf("Sampled field %s, max sample rate %g S/s\n", (const char *)customField->name, customField->maxSampleRate);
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

void FieldStreams::queueFields(GenericModule *module) {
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

        // not faster than the field can be sampled
        float streamPeriod = ytPeriod;
        if (stream.maxSampleRate > 0 && streamPeriod < 1.0f / stream.maxSampleRate) {
            streamPeriod = 1.0f / stream.maxSampleRate;
        }

        if (streamPeriod == stream.requestedPeriod) {
            continue;
        }

        {
            std::lock_guard<std::mutex> lock(mutex);
            stream.generation = stream.generation == 255 ? 1 : stream.generation + 1;
            stream.requestedPeriod = streamPeriod;
            // the chunks of the previous generation are ignored from now on
            stream.receiving = false;
            stream.ytSum = 0;
            stream.ytTime = 0;
        }

        // u16 field index, u8 generation, u8 flags, f32 period
        uint8_t value[8];
        memcpy(value, &stream.fieldIndex, sizeof(uint16_t));
        value[2] = stream.generation;
        value[3] = 0;
        memcpy(value + 4, &streamPeriod, sizeof(float));
        module->comm.queueField(BB3P_FIELD_TAG_FIELD_STREAM, nullptr, value, sizeof(value));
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
        stream->ytSum = 0;
        stream->ytTime = 0;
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
            stream->ytSum = 0;
            stream->ytTime = 0;
            for (uint32_t i = 0; i < (uint32_t)ytValues; i++) {
                stream->ytHistory[stream->ytPosition % FieldStream::YT_HISTORY_SIZE] = NAN;
                stream->ytPosition++;
            }
        }
        stream->nextSeq = seq;
    }

    for (uint32_t i = 0; i < count; i++) {
        float sample;
        if (format == BB3P_SAMPLE_FORMAT_FLOAT) {
            memcpy(&sample, samples, sizeof(float));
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
    }

    stream->nextSeq = seq + count;

    return count;
}

FieldStream *FieldStreams::findStream(int fieldIndex) {
    for (unsigned i = 0; i < numStreams; i++) {
        if (streams[i].fieldIndex == fieldIndex) {
            return &streams[i];
        }
    }
    return nullptr;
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
