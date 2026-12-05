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
#include <string.h>

#include <mutex>

#include <eez/core/os.h>
#include <eez/core/unit.h>
#include <eez/core/util.h>

#include <bb3-protocol.h>

#include <bb3/bb3_fields.h>
#include <bb3/conf_advanced.h>
#include <bb3/debug_log.h>
#include <bb3/io_pins.h>
#include <bb3/gui/document.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/platform/platform.h>

namespace eez {
namespace bb3_fields {

static const uint32_t DIN_FIELD_INDEX = 0;

// the value of din: the input states, read this often
static const uint32_t VALUES_PERIOD_MS = 10;

// readings per FieldStreams::addSamples
static const uint32_t CHUNK_SIZE = 4096;

static const char *const PIN_LABELS[NUM_INPUT_PINS] = { "DIN1", "DIN2", "DIN3" };

static Field g_fields[1];
static uint32_t g_numFields;

// the sampled inputs (io_pins.h DIN1 ..), bit 0 is the first
static uint8_t g_dinPins[platform::NUM_DIN_SAMPLER_INPUTS];
static uint8_t g_numDinPins;

// the values buffer: din (i32)
static std::mutex g_valuesMutex;
static uint8_t g_values[4];
static uint32_t g_valuesTime;

struct StreamsOwner : modules::FieldStreamsOwner {
    float getFieldStreamsFieldValue(int fieldIndex) override {
        (void)fieldIndex;
        return NAN;
    }

    void requestFieldStream(uint16_t fieldIndex, uint8_t generation, uint8_t flags, float period) override;
};

static StreamsOwner g_streamsOwner;
static modules::FieldStream g_streams[1];
static modules::FieldStreams g_fieldStreams;

// The stream of din the sampler takes: its generation and period (0:
// stopped). A stream of the data logging (BB3_FIELD_STREAM_FLAG_START_ON_SYNC)
// starts at the next sync pulse, as the module streams do: until then it is
// armed and its readings are dropped, then its first sample is the reading in
// progress at the pulse (g_dinFirstReading, the number of the sampler).
static uint8_t g_dinGeneration;
static float g_dinPeriod;
static bool g_dinArmed;
static uint32_t g_dinFirstReading;
// The first reading of the stream is read: all the later readings are of the
// stream. Only before it is a reading compared with g_dinFirstReading (the
// reading numbers wrap around, after 71 minutes at 1 MS/s).
static bool g_dinFirstRead;

// the last reading taken from the sampler since its start
static bool g_dinLastReadingValid;
static uint8_t g_dinLastReading;
static uint32_t g_dinLastReadingSeq;

void StreamsOwner::requestFieldStream(uint16_t fieldIndex, uint8_t generation, uint8_t flags, float period) {
    if (fieldIndex != DIN_FIELD_INDEX) {
        return;
    }
    g_dinGeneration = generation;
    g_dinPeriod = platform::startDinSampler(period);
    g_dinArmed = (flags & BB3_FIELD_STREAM_FLAG_START_ON_SYNC) != 0;
    g_dinFirstReading = 0;
    g_dinFirstRead = false;
    g_dinLastReadingValid = false;
    DebugLog(debug_log::LEVEL_MODULE, "din", "sampler: generation %d, period %g s (asked for %g s)%s", (int)generation,
        (double)g_dinPeriod, (double)period, g_dinArmed ? ", starts at the next sync pulse" : "");
}

// The positions of the sync pulses the sampler found: the first one starts an
// armed stream, all go to the data logging (FieldStreams::addSync). The
// sampler finds only the pulses since its start (startDinSampler), so they are
// all at the first reading of the stream or after it.
static void readSyncPositions() {
    uint32_t syncSeq;
    uint32_t reading;
    float fraction;
    while (platform::readDinSamplerSync(syncSeq, reading, fraction)) {
        if (g_dinArmed) {
            g_dinArmed = false;
            g_dinFirstReading = reading;
            g_fieldStreams.addSync(DIN_FIELD_INDEX, g_dinGeneration, syncSeq, 0, fraction, true);
            DebugLog(debug_log::LEVEL_MODULE, "din", "sampler: generation %d started at the sync pulse %u (reading %u)",
                (int)g_dinGeneration, (unsigned)syncSeq, (unsigned)reading);
        } else {
            g_fieldStreams.addSync(DIN_FIELD_INDEX, g_dinGeneration, syncSeq, reading - g_dinFirstReading, fraction, false);
        }
    }
}

void init() {
    g_numDinPins = (uint8_t)platform::getDinSamplerInputs(g_dinPins);
    if (g_numDinPins == 0) {
        return;
    }

    Field &field = g_fields[DIN_FIELD_INDEX];
    field.name = "din";
    field.type = BB3_FIELD_TYPE_INT32;
    field.direction = BB3_FIELD_DIRECTION_OUTPUT;
    field.flags = BB3_FIELD_FLAG_SAMPLED;
    field.offset = 0;
    field.size = sizeof(int32_t);
    field.unit = UNIT_UNKNOWN;
    field.channel = 0;
    field.maxSampleRate = platform::getDinSamplerMaxRate();
    field.label = "DIN";
    field.bits = g_numDinPins;
    g_numFields = 1;

    modules::FieldStream &stream = g_streams[0];
    stream.fieldIndex = DIN_FIELD_INDEX;
    stream.channelIndex = field.channel;
    stream.unit = field.unit;
    stream.maxSampleRate = field.maxSampleRate;
    stringCopy(stream.label, sizeof(stream.label), field.label);
    stream.color = gui::COLOR_ID_CHANNEL24;
    stream.numBits = field.bits;
    g_fieldStreams.initStreams(&g_streamsOwner, g_streams, 1);
}

static void updateValues() {
    int32_t din = 0;
    for (uint8_t i = 0; i < g_numDinPins; i++) {
        if (platform::readPin(g_dinPins[i])) {
            din |= 1 << i;
        }
    }
    std::lock_guard<std::mutex> lock(g_valuesMutex);
    memcpy(g_values, &din, sizeof(din));
}

void tick() {
    if (g_numFields == 0) {
        return;
    }

    g_fieldStreams.queueFields();

    if (g_dinPeriod > 0) {
        static uint8_t readings[CHUNK_SIZE];
        // the readings of a chunk, and the reading before it
        static float values[CHUNK_SIZE + 1];
        uint32_t count;
        do {
            uint32_t seq;
            count = platform::readDinSampler(readings, CHUNK_SIZE, seq);
            // the pulses in these readings, before they are taken: the start
            // of an armed stream can be among them
            bool wasArmed = g_dinArmed;
            readSyncPositions();

            // the readings of the generation: none while it is armed
            uint32_t numValues = 0;
            uint32_t valuesSeq = seq;
            if (!g_dinArmed) {
                // the first sample can be the last reading of the chunk
                // before: the reading in progress at the pulse was taken
                // and read before it (simulator, a reading is taken in the
                // middle of its period)
                if (wasArmed && g_dinLastReadingValid && g_dinLastReadingSeq == g_dinFirstReading && seq == g_dinLastReadingSeq + 1) {
                    values[numValues++] = g_dinLastReading;
                    valuesSeq = g_dinLastReadingSeq;
                }
                // the readings before the first one of the stream, in the
                // chunks up to it
                uint32_t first = 0;
                if (!g_dinFirstRead) {
                    int32_t skip = (int32_t)(g_dinFirstReading - seq);
                    first = skip <= 0 ? 0 : (uint32_t)skip < count ? (uint32_t)skip : count;
                    g_dinFirstRead = first < count;
                }
                if (numValues == 0) {
                    valuesSeq = seq + first;
                }
                for (uint32_t i = first; i < count; i++) {
                    values[numValues++] = readings[i];
                }
            }
            uint32_t lostSamples = 0;
            if (numValues > 0) {
                g_fieldStreams.addSamples(DIN_FIELD_INDEX, g_dinGeneration, valuesSeq - g_dinFirstReading, g_dinPeriod,
                    values, numValues, true, 0, 255, lostSamples);
            }

            if (count > 0) {
                g_dinLastReading = readings[count - 1];
                g_dinLastReadingSeq = seq + count - 1;
                g_dinLastReadingValid = true;
            }
        } while (count == CHUNK_SIZE);
    }

    uint32_t time = millis();
    if (time - g_valuesTime >= VALUES_PERIOD_MS) {
        g_valuesTime = time;
        updateValues();
    }
}

const char *getName() {
    return "BB3+";
}

const char *getBrand() {
    return IDN_MANUFACTURER;
}

const char *getLabel() {
    return "BB3+";
}

std::string getColorPerTheme() {
    return labels_and_colors::getColorPerTheme(nullptr, gui::COLOR_ID_CHANNEL24);
}

uint32_t getNumFields() {
    return g_numFields;
}

const Field &getField(uint32_t fieldIndex) {
    return g_fields[fieldIndex];
}

int findField(const char *name) {
    for (uint32_t i = 0; i < g_numFields; i++) {
        if (strcmp(g_fields[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

const char *getChannelLabel(uint8_t channel) {
    (void)channel;
    return "DIN";
}

const char *getPinLabel(uint32_t fieldIndex, int pin) {
    if (fieldIndex != DIN_FIELD_INDEX || pin < 1 || pin > g_numDinPins) {
        return "";
    }
    return PIN_LABELS[g_dinPins[pin - 1]];
}

void getValues(std::vector<uint8_t> &values) {
    std::lock_guard<std::mutex> lock(g_valuesMutex);
    values.assign(g_values, g_values + (g_numFields > 0 ? sizeof(g_values) : 0));
}

modules::FieldStreams &getFieldStreams() {
    return g_fieldStreams;
}

} // namespace bb3_fields
} // namespace eez
