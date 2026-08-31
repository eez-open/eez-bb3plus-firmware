/*
* EEZ PSU Firmware
* Copyright (C) 2015-present, Envox d.o.o.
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

#pragma once

#include <stdint.h>

#include <functional>

#include <eez/gui/gui.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/power_channels.h>
#include <bb3/psu/profile.h>

// The function generator. The modules generate the waveforms and own the
// trigger modes and the waveform parameters, BB3+ is a SCPI client of them:
// it finds the resources (the waveform outputs of the channels) with
// SYSTem:CHANnel:FUNCtion?, follows their state and changes it. A resource is
// in the function generator while its trigger mode is FUNCgen.
//
// function_generator.cpp talks to the modules, function_generator_gui.cpp has
// the pages and uses only what is declared here.

namespace eez {
namespace function_generator {

/// At most this many resources of all the modules.
static const int MAX_NUM_RESOURCES = 64;
/// At most this many resources in the function generator.
static const int MAX_NUM_WAVEFORMS = 16;

enum Waveform {
	WAVEFORM_NONE,
	WAVEFORM_DC,
	WAVEFORM_SINE,
	WAVEFORM_HALF_RECTIFIED,
	WAVEFORM_FULL_RECTIFIED,
	WAVEFORM_TRIANGLE,
	WAVEFORM_SQUARE,
	WAVEFORM_PULSE,
	WAVEFORM_SAWTOOTH,
	WAVEFORM_ARBITRARY
};

enum ResourceType {
	RESOURCE_TYPE_U,
	RESOURCE_TYPE_I,
	// voltage or current, by SOURce:FUNCtion
	RESOURCE_TYPE_U_AND_I,
	// a pin
	RESOURCE_TYPE_DIGITAL
};

/// A resource, from the catalog of the module, with the state BB3+ last read
/// from the module.
struct Resource {
	uint8_t slotIndex;
	uint8_t subchannelIndex;
	// in the channel (a digital channel: pin - 1)
	uint8_t resourceIndex;
	ResourceType type;
	// e.g. "U"
	char label[16];

	// U or I for U_AND_I: the source mode of the channel, else the type
	ResourceType currentType;
	TriggerMode triggerMode;

	// the waveform parameters and their limits in the current mode
	Waveform waveform;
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
		return ChannelAddress(slotIndex, subchannelIndex);
	}
};

// All the resources, in the order of the slots and the channels, false if
// there is no such resource.
int getNumResources();
bool getResource(int index, Resource &resource);

// The resources in the function generator.
int getNumSelectedResources();
bool getSelectedResource(int index, Resource &resource);

// Incremented when the resources or their state change.
uint32_t getStateVersion();

// Changes in the module, the resource is read again after them. They wait for
// the module, so not from the PSU thread. They return 0 or the SCPI error.

// to (or out of) the function generator: trigger mode FUNCgen or FIXed
int setSelected(const Resource &resource, bool selected);
// the module changes the amplitude and the offset for the new shape
int setWaveform(const Resource &resource, Waveform waveform);
// the frequency, the phase shift, the duty cycle, the amplitude and the offset
// that differ from the state of the resource
int setParameters(const Resource &resource);
// SOURce:FUNCtion of a U_AND_I resource
int setCurrentType(const Resource &resource, ResourceType currentType);

// Called in the thread of the module client (dib-module-client.h): the catalog
// after the module connected, then the state, with the limits if withLimits.
// betweenResources is called after each resource, reading all of them takes a
// while.
void readCatalog(int slotIndex);
void readState(int slotIndex, bool withLimits, const std::function<void()> &betweenResources);

void resetProfileParameters(psu::profile::Parameters &profileParams);
void getProfileParameters(psu::profile::Parameters &profileParams);
void setProfileParameters(const psu::profile::Parameters &profileParams);
bool writeProfileProperties(psu::profile::WriteContext &ctx, const psu::profile::Parameters &profileParams);
bool readProfileProperties(psu::profile::ReadContext &ctx, psu::profile::Parameters &profileParams);

void reset();

bool isActive();
void executionStart();
void tick();
void abort();

extern eez::gui::SetPage *g_pFunctionGeneratorPage;
extern eez::gui::SetPage *g_pFunctionGeneratorSelectChannelsPage;

} // namespace function_generator
} // namespace eez
