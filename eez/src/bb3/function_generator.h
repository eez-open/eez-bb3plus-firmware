/*
* EEZ PSU Firmware
* Copyright (C) 2021-present, Envox d.o.o.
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

#include <eez/gui/gui.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/channel.h>
#include <bb3/psu/profile.h>

namespace eez {
namespace function_generator {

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

struct WaveformParameters {
	int absoluteResourceIndex;
	FunctionGeneratorResourceType resourceType;
	Waveform waveform;
	float frequency;
	float phaseShift;
	float amplitude;
	float offset;
	float dutyCycle;
};

WaveformParameters *getWaveformParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex);

void resetProfileParameters(psu::profile::Parameters &profileParams);
void getProfileParameters(psu::profile::Parameters &profileParams);
void setProfileParameters(const psu::profile::Parameters &profileParams);
bool writeProfileProperties(psu::profile::WriteContext &ctx, const psu::profile::Parameters &profileParams);
bool readProfileProperties(psu::profile::ReadContext &ctx, psu::profile::Parameters &profileParams);

bool addChannelWaveformParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, int *err = nullptr);

void removeChannelWaveformParameters(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex);
void removeAllChannels();
void removePowerChannels();

bool onTriggerModeChanged(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, TriggerMode triggerMode, int *err);

void selectWaveformParametersForChannel(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex);

int getNumChannelsInFunctionGeneratorTriggerMode();

bool getWaveform(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, Waveform &waveform, int *err);
bool setWaveform(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, Waveform waveform, int *err);

bool getFrequency(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, float &frequency, int *err);
bool setFrequency(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, float frequency, int *err);

bool getPhaseShift(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, float &phaseShift, int *err);
bool setPhaseShift(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, float phaseShift, int *err);

bool getAmplitude(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, float &amplitude, int *err);
bool setAmplitude(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, float amplitude, int *err);

bool getOffset(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, float &offset, int *err);
bool setOffset(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, float offset, int *err);

bool getDutyCycle(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, float &dutyCycle, int *err);
bool setDutyCycle(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, float dutyCycle, int *err);

bool getResourceType(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, FunctionGeneratorResourceType &resourceType, int *err);
bool setResourceType(SlotAndSubchannelIndex slotAndSubchannelIndex, int resourceIndex, FunctionGeneratorResourceType resourceType, int *err);

void copyTo(int srcSlotIndex, int srcSubchannelIndex, int dstSlotIndex, int dstSubchannelIndex, int resourceIndex);

void reset();

bool isActive();
int checkLimits(int iChannel);
void executionStart();
void tick();
void abort();

extern eez::gui::SetPage *g_pFunctionGeneratorPage;
extern eez::gui::SetPage *g_pFunctionGeneratorSelectChannelsPage;

extern const char *g_waveformShortLabel[10];

} // namespace function_generator
} // namespace eez
