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

    void requestFieldStream(uint16_t fieldIndex, uint8_t generation, float period) override;
};

static StreamsOwner g_streamsOwner;
static modules::FieldStream g_streams[1];
static modules::FieldStreams g_fieldStreams;

// The stream of din the sampler takes: its generation and period (0:
// stopped). The sampler is started for each generation and numbers its readings
// from 0.
static uint8_t g_dinGeneration;
static float g_dinPeriod;

void StreamsOwner::requestFieldStream(uint16_t fieldIndex, uint8_t generation, float period) {
    if (fieldIndex != DIN_FIELD_INDEX) {
        return;
    }
    g_dinGeneration = generation;
    g_dinPeriod = platform::startDinSampler(period);
    DebugLog(debug_log::LEVEL_MODULE, "din", "sampler: generation %d, period %g s (asked for %g s)", (int)generation,
        (double)g_dinPeriod, (double)period);
}

// The positions of the sync pulses the sampler found since its start.
static void readSyncPositions() {
    uint32_t syncSeq;
    uint32_t reading;
    float fraction;
    while (platform::readDinSamplerSync(syncSeq, reading, fraction)) {
        g_fieldStreams.addSync(DIN_FIELD_INDEX, g_dinGeneration, syncSeq, reading, fraction);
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
        static float values[CHUNK_SIZE];
        uint32_t count;
        do {
            uint32_t seq;
            count = platform::readDinSampler(readings, CHUNK_SIZE, seq);
            readSyncPositions();
            for (uint32_t i = 0; i < count; i++) {
                values[i] = readings[i];
            }
            uint32_t lostSamples = 0;
            if (count > 0) {
                g_fieldStreams.addSamples(DIN_FIELD_INDEX, g_dinGeneration, seq, g_dinPeriod, values, count, true, 0, 255,
                                          lostSamples);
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

int getPinNumber(uint32_t fieldIndex, int bit) {
    return fieldIndex == DIN_FIELD_INDEX && bit >= 0 && bit < g_numDinPins ? g_dinPins[bit] + 1 : bit + 1;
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
