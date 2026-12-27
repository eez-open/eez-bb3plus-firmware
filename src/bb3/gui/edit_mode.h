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

const Value &getEditValue();
Value getCurrentValue();
const Value &getMin();
const Value &getMax();
Unit getUnit();
void setValue(float value);

void getInfoText(char *infoText, int count);
// appends " [min - max]"
void appendRangeText(char *text, int count, const Value &minValue, const Value &maxValue);

void editValue(int16_t dataId);
// true while the keypad of editValue is open (its value is the edit target)
bool isEditingValue();

// The options of the keypad for the ranges of an Input (NumericKeypadOptions::
// numRanges); a widget without ranges doesn't change them. Returns the title of
// the keypad with ranges: the label of the Input.
Value initKeypadRanges(const WidgetCursor &widgetCursor, NumericKeypadOptions &options);

} // namespace edit_mode

////////////////////////////////////////////////////////////////////////////////

namespace edit_mode_keypad {

void enter(const WidgetCursor &widgetCursor, const Value &editValue, bool allowZero, const Value &minValue, const Value &maxValue, const Value &precision);

} // namespace edit_mode_keypad

////////////////////////////////////////////////////////////////////////////////

namespace edit_mode_step {

// the encoder modes of the values with step values of their own, saved in the
// profile
extern EncoderMode g_frequencyEncoderMode;
extern EncoderMode g_dutyEncoderMode;

extern EncoderMode g_rampAndDelayDurationEncoderMode;

extern EncoderMode g_scrollBarEncoderMode;

extern EncoderMode g_functionGeneratorFrequencyEncoderMode;
extern EncoderMode g_functionGeneratorPhaseShiftEncoderMode;
extern EncoderMode g_functionGeneratorAmplitudeEncoderMode;
extern EncoderMode g_functionGeneratorOffsetEncoderMode;
extern EncoderMode g_functionGeneratorDutyCycleEncoderMode;
extern EncoderMode g_functionGeneratorPreviewPeriodEncoderMode;

// the value after counter detents in the encoder mode of the focused value
float getEncoderValue(float value, int counter, float min, float max);

// The popup to select the step of the focused value (Auto, its steps or a
// custom step on the keypad); while it is open it closes it.
void selectEncoderStep();
bool isEncoderStepSelectActive();

void getProfileParameters(profile::Parameters &profileParams);
void setProfileParameters(const profile::Parameters &profileParams);
bool writeProfileProperties(profile::WriteContext &ctx, const profile::Parameters &profileParams);
bool readProfileProperties(profile::ReadContext &ctx, profile::Parameters &profileParams);

} // namespace edit_mode_step

} // namespace gui
} // namespace eez
