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

#include <eez/gui/keypad.h>

namespace eez {

namespace profile {
    struct Parameters;
    class WriteContext;
    class ReadContext;
}

namespace gui {

namespace edit_mode {

bool isActive(eez::gui::AppContext *appContext);
void enter(bool setFocus = true);
void exit();

const Value &getEditValue();
Value getCurrentValue();
const Value &getMin();
const Value &getMax();
Unit getUnit();
bool setValue(float value);

void getInfoText(char *infoText, int count);

void onSetInfinityValue();
void editValue(int16_t dataId);

} // namespace edit_mode

////////////////////////////////////////////////////////////////////////////////

namespace edit_mode_keypad {

void enter(int slotIndex, int subchannelIndex, const Value &editValue, bool allowZero, const Value &minValue, Value &maxValue);

} // namespace edit_mode_keypad

////////////////////////////////////////////////////////////////////////////////

namespace edit_mode_step {

void getStepValues(StepValues &stepValues);

// every GUI tick: the encoder mode of a value without its own step values is
// reset to auto when the focus moves
void checkFocus();

static const int NUM_STEPS = 4;

int getStepIndex();

#if OPTION_ENCODER
void onEncoder(int counter);
#endif

extern EncoderMode g_frequencyEncoderMode;
extern EncoderMode g_smallFrequencyEncoderMode;
extern EncoderMode g_dutyEncoderMode;

extern EncoderMode g_protectionDelayEncoderMode;
extern EncoderMode g_rampAndDelayDurationEncoderMode;
extern EncoderMode g_otpLevelEncoderMode;

extern EncoderMode g_listVoltageEncoderMode;
extern EncoderMode g_listCurrentEncoderMode;
extern EncoderMode g_listDwellEncoderMode;

extern EncoderMode g_recordingEncoderMode;
extern EncoderMode g_visibleValueDivEncoderMode;
extern EncoderMode g_visibleValueOffsetEncoderMode;
extern EncoderMode g_xAxisOffsetEncoderMode;
extern EncoderMode g_xAxisDivEncoderMode;

extern EncoderMode g_scrollBarEncoderMode;

extern EncoderMode g_functionGeneratorFrequencyEncoderMode;
extern EncoderMode g_functionGeneratorPhaseShiftEncoderMode;
extern EncoderMode g_functionGeneratorAmplitudeEncoderMode;
extern EncoderMode g_functionGeneratorOffsetEncoderMode;
extern EncoderMode g_functionGeneratorDutyCycleEncoderMode;
extern EncoderMode g_functionGeneratorPreviewPeriodEncoderMode;

#if OPTION_ENCODER
// the value after counter detents in the encoder mode of the focused value
float getEncoderValue(float value, int counter, float min, float max);
#endif
void switchToNextEncoderMode();

void getProfileParameters(profile::Parameters &profileParams);
void setProfileParameters(const profile::Parameters &profileParams);
bool writeProfileProperties(profile::WriteContext &ctx, const profile::Parameters &profileParams);
bool readProfileProperties(profile::ReadContext &ctx, profile::Parameters &profileParams);

} // namespace edit_mode_step

} // namespace gui
} // namespace eez
