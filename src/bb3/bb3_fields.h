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

// The fields of BB3+ itself, the slot 0 of the push port (push_protocol.h):
// fields as the module fields are, without a module. One field now, din: the
// digital inputs the platform can sample (platform.h getDinSamplerInputs), a
// sampled bit field as the din of MIO168+. Its stream (FieldStreams without
// the YT history) runs only for the push port subscriptions
// (SUBScribe:SAMPles 0,"din",<period>) and the followers (the field history,
// also of a recording of the items "DIN1",(@0) ...), the platform sampler takes the
// readings and finds the sync pulses in them. BB3+ has no fields without a
// sampler (CM5 for now).

#include <stdint.h>

#include <string>
#include <vector>

#include <bb3/module/module-field-stream.h>

namespace eez {
namespace bb3_fields {

// a field in the catalog, as ModuleFieldMetadata has it
struct Field {
    const char *name;
    uint16_t type; // bb3_field_type_t
    uint8_t flags; // BB3_FIELD_FLAG_...
    // in the values buffer (getValues)
    uint32_t offset;
    uint32_t size;
    uint16_t unit;
    uint8_t channel;
    float maxSampleRate;
    // a sampled field: its label, the number of bits of a bit field (0 for
    // the other fields)
    const char *label;
    uint8_t bits;
};

// at boot, after platform::init
void init();
// control thread: the stream requests and the readings of the sampler, the
// values
void tick();

// the name, the brand and the label of the slot 0
const char *getName();
const char *getBrand();
const char *getLabel();
// the color of the slot 0 and of its fields, per theme (see
// labels_and_colors::getColorPerTheme)
std::string getColorPerTheme();

// the fields (any thread, they don't change after init), 0 if BB3+ has none
uint32_t getNumFields();
const Field &getField(uint32_t fieldIndex);
// -1 if there is no such field
int findField(const char *name);
// the label of a channel and of a pin (1 ..) of a bit field
const char *getChannelLabel(uint8_t channel);
const char *getPinLabel(uint32_t fieldIndex, int pin);
// the number of the input of a bit (0 is the first) of a bit field: 3 for DIN3,
// also if DIN2 is not sampled
int getPinNumber(uint32_t fieldIndex, int bit);
// copy of the values of all the fields (any thread)
void getValues(std::vector<uint8_t> &values);

modules::FieldStreams &getFieldStreams();

} // namespace bb3_fields
} // namespace eez
