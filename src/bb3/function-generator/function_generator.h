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

#include <functional>

#include <bb3-protocol.h>

#include <eez/gui/gui.h>

#include <bb3/firmware.h>
#include <bb3/power_channels.h>
#include <bb3/profile.h>

// The function generator. The modules generate the waveforms and own the
// trigger modes and the waveform parameters, BB3+ is a SCPI client of them:
// it finds the resources (the waveform outputs of the channels) with
// SYSTem:CHANnel:FUNCtion?, follows their state and changes it. A resource is
// in the function generator while its trigger mode is FUNCgen. The resources
// in the function generator are the funcgen resources.
//
// function_generator.cpp talks to the modules, function_generator_gui.cpp has
// the pages and uses only what is declared here.

namespace eez {
namespace function_generator {

/// At most this many resources of all the modules.
static const int MAX_NUM_RESOURCES = 64;
/// At most this many funcgen resources.
static const int MAX_NUM_FUNCGEN_RESOURCES = 16;

enum ResourceType {
	RESOURCE_TYPE_U,
	RESOURCE_TYPE_I,
	// voltage or current, by SOURce:FUNCtion
	RESOURCE_TYPE_U_AND_I,
	// a pin
	RESOURCE_TYPE_DIGITAL
};

// "U", "I", "UI" or "DIG", as in SYSTem:CHANnel:FUNCtion?
const char *getResourceTypeName(ResourceType type);

/// A resource, from the catalog of the module, with the state BB3+ last read
/// from the module.
struct Resource {
	uint8_t slotIndex;
	uint8_t channelIndex;
	// in the channel (a digital channel: pin - 1)
	uint8_t resourceIndex;
	ResourceType type;
	// e.g. "U"
	char label[16];

	// the type in effect: U or I for U_AND_I (the source mode of the
	// channel), else the type
	ResourceType activeType;
	bb3_trigger_mode_t triggerMode;

	// the waveform parameters and their limits in the active type
	bb3_waveform_shape_t waveform;
	float frequency;
	float phaseShift;
	float amplitude;
	float offset;
	float dutyCycle;
	float frequencyMin;
	float frequencyMax;
	float amplitudeMin;
	float amplitudeMax;

	ChannelAddress getChannelAddress() const {
		return ChannelAddress(slotIndex, channelIndex);
	}
};

// All the resources, in the order of the slots and the channels, false if
// there is no such resource.
int getNumResources();
bool getResource(int index, Resource &resource);

// The funcgen resources, in the same order, at most
// MAX_NUM_FUNCGEN_RESOURCES.
int getNumFuncgenResources();
bool getFuncgenResource(int index, Resource &resource);
bool isInFunctionGenerator(const Resource &resource);

// Incremented when the resources or their state change.
uint32_t getStateVersion();

// Changes in the module, the resource is read again after them. They wait for
// the module, so not from the control thread. They return 0 or the SCPI error.

// to (or out of) the function generator: trigger mode FUNCgen or FIXed
int setInFunctionGenerator(const Resource &resource, bool inFunctionGenerator);
// the module changes the amplitude and the offset for the new shape
int setWaveform(const Resource &resource, bb3_waveform_shape_t waveform);
// the frequency, the phase shift, the duty cycle, the amplitude and the offset
// that differ from the state of the resource
int setParameters(const Resource &resource);
// SOURce:FUNCtion of a U_AND_I resource
int setActiveType(const Resource &resource, ResourceType activeType);

// At boot: the function generator reads the modules in the threads of their
// module clients (modules::addModuleReader): the catalog after the module
// connected (readCatalog), then the state (readState), with the limits after a
// change.
void init();
// betweenResources is called after each resource, reading all of them takes a
// while.
void readCatalog(int slotIndex);
void readState(int slotIndex, bool withLimits, const std::function<void()> &betweenResources);

void resetProfileParameters(profile::Parameters &profileParams);
void getProfileParameters(profile::Parameters &profileParams);
void setProfileParameters(const profile::Parameters &profileParams);
bool writeProfileProperties(profile::WriteContext &ctx, const profile::Parameters &profileParams);
bool readProfileProperties(profile::ReadContext &ctx, profile::Parameters &profileParams);

void reset();

bool isActive();
void executionStart();
void tick();
void abort();

extern eez::gui::SetPage *g_pFunctionGeneratorPage;
extern eez::gui::SetPage *g_pFunctionGeneratorSelectChannelsPage;

} // namespace function_generator
} // namespace eez
