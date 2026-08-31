/* / mcu / sound.h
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

#include <eez/conf-internal.h>

#if OPTION_DISPLAY

#include <stdio.h>
#include <string.h>
#include <math.h>

#include <eez/core/sound.h>
#include <eez/gui/widgets/input.h>

#include <eez/gui/keypad.h>

#if OPTION_ENCODER
#include <bb3/mcu/encoder.h>
#endif

#include <bb3/psu/psu.h>
#include <bb3/psu/profile.h>

#include <bb3/psu/gui/psu.h>
#include <bb3/psu/gui/edit_mode.h>
#include <bb3/psu/gui/keypad.h>

#include <bb3/gui/document.h>

namespace eez {
namespace psu {
namespace gui {
namespace edit_mode {

WidgetCursor g_editValueWidgetCursor;
int16_t g_editValueDataId = DATA_ID_NONE;

static Value g_editValue;
static Value g_undoValue;
static Value g_minValue;
static Value g_maxValue;

////////////////////////////////////////////////////////////////////////////////

static void update(WidgetCursor &cursor, int16_t dataId);

////////////////////////////////////////////////////////////////////////////////

bool isActive(AppContext *appContext) {
    return appContext->getActivePageId() == PAGE_ID_NUMERIC_KEYPAD;
}

void initEditValue(WidgetCursor &widgetCursor, int16_t dataId) {
    g_editValue = eez::gui::getEditValue(widgetCursor, dataId);
    g_undoValue = g_editValue;
}

// The value started by editValue has precedence over the focused value until
// this is called.
static void clearEditValue() {
    g_editValueWidgetCursor = WidgetCursor();
    g_editValueDataId = DATA_ID_NONE;
}

void enter(bool setFocus) {
#if OPTION_ENCODER
    if (setFocus && !isActive(&g_psuAppContext)) {
        if (!g_psuAppContext.isFocusWidget(getFoundWidgetAtDown()) || g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
            g_hooks.setFocusCursor(getFoundWidgetAtDown(), getFoundWidgetAtDown().widget->data);
            return;
        }
    }
#endif

    // showPage closes the editValue keypad without calling its callbacks
    clearEditValue();

	WidgetCursor widgetCursor;

    widgetCursor = getFoundWidgetAtDown();
    int16_t newDataId = widgetCursor.widget->data;
    g_hooks.setFocusCursor(widgetCursor, newDataId);
    update(widgetCursor, newDataId);

    if (!isActive(&g_psuAppContext)) {
        pushPage(PAGE_ID_NUMERIC_KEYPAD);
    }

    edit_mode_keypad::enter(-1, -1, g_editValue, getAllowZero(widgetCursor, g_focusDataId), g_minValue, g_maxValue);
}

const Value &getEditValue() {
    return g_editValue;
}

Value getCurrentValue() {
    if (g_editValueDataId != DATA_ID_NONE) {
        return get(g_editValueWidgetCursor, g_editValueDataId);
    }
    return get(g_focusCursor, g_focusDataId);
}

const Value &getMin() {
    return g_minValue;
}

const Value &getMax() {
    return g_maxValue;
}

Unit getUnit() {
    if (g_editValue.getType() == VALUE_TYPE_FLOAT) {
        return g_editValue.getUnit();
    }
    return getMin().getUnit();
}

bool setValue(float floatValue) {
	WidgetCursor widgetCursor;
    int16_t dataId;
    if (g_editValueDataId != DATA_ID_NONE) {
	    widgetCursor = g_editValueWidgetCursor;
        dataId = g_editValueDataId;
    } else {
	    widgetCursor = g_focusCursor;
        dataId = g_focusDataId;
    }

    // the module rounds the values of its channels

    Value value = MakeValue(floatValue, getUnit());
    Value result = set(widgetCursor, dataId, value);
    if (result.getType() == VALUE_TYPE_SCPI_ERROR) {
        psuErrorMessage(widgetCursor.cursor, result);
        return false;
    }
    g_editValue = value;
    return true;
}

void getInfoText(char *infoText, int count) {
	WidgetCursor widgetCursor;
    int16_t dataId;
    if (g_editValueDataId != DATA_ID_NONE) {
	    widgetCursor = g_editValueWidgetCursor;
        dataId = g_editValueDataId;
    } else {
	    widgetCursor = g_focusCursor;
        dataId = g_focusDataId;
    }

    const char *dataName = getName(widgetCursor, dataId);
    if (!dataName) {
        dataName = "Unknown";
    }

    Value minValue = eez::gui::getMin(widgetCursor, dataId);
    Value maxValue = eez::gui::getMax(widgetCursor, dataId);

    if (isChannelData(widgetCursor, dataId)) {
        snprintf(infoText, count, "Set Ch%d ", widgetCursor.cursor + 1);
        
        stringAppendString(infoText, count, dataName);
    } else {
        stringAppendString(infoText, count, dataName);
    }

    stringAppendString(infoText, count, " [");
    minValue.toText(infoText + strlen(infoText), count - (int)strlen(infoText));
    stringAppendString(infoText, count, " - ");
    maxValue.toText(infoText + strlen(infoText), count - (int)strlen(infoText));
    stringAppendString(infoText, count, "]");
}

static void update(WidgetCursor &widgetCursor, int16_t dataId) {
    initEditValue(widgetCursor, dataId);
	g_minValue = eez::gui::getMin(widgetCursor, dataId);
    g_maxValue = eez::gui::getMax(widgetCursor, dataId);
    g_numericKeypad.m_options.editValueUnit = g_editValue.getUnit();
}

////////////////////////////////////////////////////////////////////////////////

static bool isEditValueWidgetTypeInput() {
    return g_editValueWidgetCursor.widget->type == WIDGET_TYPE_INPUT;
}

static Value getEditValueMin() {
    if (isEditValueWidgetTypeInput()) {
        return getInputWidgetMin(g_editValueWidgetCursor);
    }
    return getMin(g_editValueWidgetCursor, g_editValueDataId);
}

static Value getEditValueMax() {
    if (isEditValueWidgetTypeInput()) {
        return getInputWidgetMax(g_editValueWidgetCursor);
    }
    return getMax(g_editValueWidgetCursor, g_editValueDataId);
}

static Value getEditValueDef() {
    if (isEditValueWidgetTypeInput()) {
        return getInputWidgetDefaultValue(g_editValueWidgetCursor);
    }
    return getDef(g_editValueWidgetCursor, g_editValueDataId);
}

static Unit getEditValueUnit() {
    if (isEditValueWidgetTypeInput()) {
        return getInputWidgetUnit(g_editValueWidgetCursor);
    }
    Value value = get(g_editValueWidgetCursor, g_editValueDataId);
    return value.getUnit();
}

static void onSetFloatValue(float value) {
    popPage();
    set(g_editValueWidgetCursor, g_editValueDataId, MakeValue(value, getEditValueUnit()));
    clearEditValue();
}

void onSetInfinityValue() {
    popPage();
	set(g_editValueWidgetCursor, g_editValueDataId, MakeValue(INFINITY, getEditValueUnit()));
    clearEditValue();
}

static void onSetStringValue(char *value) {
	const char *errMessage = isValidValue(g_editValueWidgetCursor, g_editValueDataId, value);
    if (!errMessage) {
        popPage();
        set(g_editValueWidgetCursor, g_editValueDataId, value);
        clearEditValue();
    } else {
		g_psuAppContext.errorMessage(errMessage);
    }
}

static void onCancel() {
    clearEditValue();
    popPage();
}

void editValue(int16_t dataId) {
	g_editValueWidgetCursor = getFoundWidgetAtDown();
    g_editValueDataId = dataId;

    Value value = get(g_editValueWidgetCursor, g_editValueDataId);

    if (value.isString()) {
        bool isPassword = false;
        if (isEditValueWidgetTypeInput()) {
            isPassword = getInputWidgetIsPassword(g_editValueWidgetCursor);
        }

        startTextKeypad(0, value.getString(), getEditValueMin().toInt32(), getEditValueMax().toInt32(), isPassword, onSetStringValue, onCancel);
    } else {
        NumericKeypadOptions options;

        options.editValueUnit = value.getUnit();

        options.min = getEditValueMin().getFloat();
		options.enableMinButton();

        auto max = getEditValueMax();
        if (max.getType() != VALUE_TYPE_UNDEFINED) {
            if (isinf(max.getFloat())) {
				options.option1Action = NUMERIC_KEYPAD_OPTION_ACTION_SET_TO_INFINITY_VALUE;
				options.option1ButtonText = INFINITY_SYMBOL;
            } else {
                options.max = max.getFloat();
                options.enableMaxButton();
            }
        }

        auto def = getEditValueDef();
        if (def.getType() != VALUE_TYPE_UNDEFINED) {
            options.def = def.getFloat();
            options.enableDefButton();
        }

        options.flags.signButtonEnabled = options.min < 0;
        options.flags.dotButtonEnabled = true;

        startNumericKeypad(0, value, options, onSetFloatValue, 0, onCancel);
    }
}

} // namespace edit_mode

namespace edit_mode_keypad {

////////////////////////////////////////////////////////////////////////////////

void onKeypadOk(float value) {
    if (edit_mode::setValue(value)) {
        g_numericKeypad.getAppContext()->popPage();
    }
}

void enter(int slotIndex, int subchannelIndex, const Value &editValue, bool allowZero, const Value &minValue, Value &maxValue) {
    NumericKeypadOptions options;

    options.slotIndex = slotIndex;
	options.subchannelIndex = subchannelIndex;

    if (editValue.getType() == VALUE_TYPE_FLOAT) {
        options.editValueUnit = editValue.getUnit();
    } else {
        options.editValueUnit = minValue.getUnit();
    }

    options.allowZero = allowZero;
    options.min = minValue.getFloat();
    options.max = maxValue.getFloat();
    options.def = options.min;

    options.enableMaxButton();
    options.enableMinButton();
    options.flags.signButtonEnabled = options.min < 0;
    options.flags.dotButtonEnabled = true;

    g_numericKeypad.init(&g_psuAppContext, 0, editValue, options, onKeypadOk, 0, 0);
    g_numericKeypad.m_editMode = true;
}

} // namespace edit_mode_keypad

////////////////////////////////////////////////////////////////////////////////

namespace edit_mode_step {

struct DataIdStepIndex {
    uint16_t dataId;
    uint16_t stepIndex;
};

static int g_stepIndex;

int getStepIndex() {
    return g_stepIndex;
}

void setStepIndex(int value) {
    g_stepIndex = value;
}

#define PAGE_ID_CH_SETTINGS_LISTS 0

void getStepValues(StepValues &stepValues) {
	stepValues.count = 0;

    getEncoderStepValues(g_focusCursor, g_focusDataId, stepValues);
}

void switchToNextStepIndex() {
    setStepIndex(getStepIndex() + 1);
}

void increment(int counter, bool playClick) {
    float min = edit_mode::getMin().getFloat();
    float max = edit_mode::getMax().getFloat();

    StepValues stepValues;
    getStepValues(stepValues);
    float stepValue = stepValues.values[getStepIndex() % stepValues.count];

    float value = edit_mode::getEditValue().getFloat();

    for (int i = 0; i < abs(counter); ++i) {
        if (counter > 0) {
            value += stepValue;
            if (value > max) {
                value = max;
            }
        } else {
            value -= stepValue;
            if (value < min) {
                value = min;
            }
        }
    }

    if (edit_mode::setValue(value)) {
        if (playClick) {
            sound::playClick();
        }
    }
}

#if OPTION_ENCODER

void onEncoder(int counter) {
    increment(counter, false);
}

#endif

////////////////////////////////////////////////////////////////////////////////

EncoderMode g_frequencyEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_smallFrequencyEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_dutyEncoderMode = ENCODER_MODE_AUTO;

EncoderMode g_protectionDelayEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_rampAndDelayDurationEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_otpLevelEncoderMode = ENCODER_MODE_AUTO;

EncoderMode g_listVoltageEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_listCurrentEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_listDwellEncoderMode = ENCODER_MODE_AUTO;

EncoderMode g_recordingEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_visibleValueDivEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_visibleValueOffsetEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_xAxisOffsetEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_xAxisDivEncoderMode = ENCODER_MODE_AUTO;

EncoderMode g_scrollBarEncoderMode = ENCODER_MODE_AUTO;

EncoderMode g_functionGeneratorFrequencyEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_functionGeneratorPhaseShiftEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_functionGeneratorAmplitudeEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_functionGeneratorOffsetEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_functionGeneratorDutyCycleEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_functionGeneratorPreviewPeriodEncoderMode = ENCODER_MODE_AUTO;

static Value getCurrentEncoderStepValue() {
    StepValues stepValues;
    getStepValues(stepValues);

	if (stepValues.count == 0) {
		return Value();
	}

    int stepValueIndex = stepValues.encoderSettings.mode - ENCODER_MODE_STEP1;
	if (stepValueIndex < 0) {
		stepValueIndex = 0;
	} else if (stepValueIndex >= stepValues.count) {
        stepValueIndex = stepValues.count - 1;
    }

	return Value(stepValues.values[stepValueIndex], stepValues.unit);
}

float getEncoderStepValue() {
    StepValues stepValues;

    edit_mode_step::getStepValues(stepValues);

	if (stepValues.encoderSettings.mode == ENCODER_MODE_AUTO) {
		mcu::encoder::enableAcceleration(stepValues.encoderSettings.accelerationEnabled, stepValues.encoderSettings.range, stepValues.encoderSettings.step);
	} else {
		mcu::encoder::enableAcceleration(false);
	}

    if (stepValues.encoderSettings.mode == ENCODER_MODE_AUTO) {
        return stepValues.encoderSettings.step;
    }

	return edit_mode_step::getCurrentEncoderStepValue().getFloat();
}

void switchToNextEncoderMode() {
    if (psu::gui::isEncoderEnabledInActivePage() || getActivePageId() == PAGE_ID_CH_SETTINGS_LISTS) {
		StepValues stepValues;
		getStepValues(stepValues);

		EncoderMode encoderMode = (EncoderMode)(stepValues.encoderSettings.mode + 1);
		if (encoderMode - ENCODER_MODE_STEP1 >= stepValues.count) {
			encoderMode = ENCODER_MODE_AUTO;
		}

        setEncoderMode(g_focusCursor, g_focusDataId, encoderMode);

		if (encoderMode == ENCODER_MODE_AUTO) {
			g_psuAppContext.infoMessage("Auto");
		} else {
			g_psuAppContext.infoMessage(getCurrentEncoderStepValue());
		}
	}
}

void getProfileParameters(profile::Parameters &parameters) {
    parameters.encoderModes.frequency = g_frequencyEncoderMode;
    parameters.encoderModes.smallFrequency = g_smallFrequencyEncoderMode;
    parameters.encoderModes.duty = g_dutyEncoderMode;

    parameters.encoderModes.protectionDelay = g_protectionDelayEncoderMode;
    parameters.encoderModes.rampAndDelayDuration = g_rampAndDelayDurationEncoderMode;
    parameters.encoderModes.otpLevel = g_otpLevelEncoderMode;

    parameters.encoderModes.listVoltage = g_listVoltageEncoderMode;
    parameters.encoderModes.listCurrent = g_listCurrentEncoderMode;
    parameters.encoderModes.listDwell = g_listDwellEncoderMode;

    parameters.encoderModes.recording = g_recordingEncoderMode;
    parameters.encoderModes.visibleValueDiv = g_visibleValueDivEncoderMode;
    parameters.encoderModes.visibleValueOffset = g_visibleValueOffsetEncoderMode;
    parameters.encoderModes.xAxisOffset = g_xAxisOffsetEncoderMode;
    parameters.encoderModes.xAxisDiv = g_xAxisDivEncoderMode;

    parameters.encoderModes.scrollBar = g_scrollBarEncoderMode;

    parameters.encoderModes.functionGeneratorFrequency = g_functionGeneratorFrequencyEncoderMode;
    parameters.encoderModes.functionGeneratorPhaseShift = g_functionGeneratorPhaseShiftEncoderMode;
    parameters.encoderModes.functionGeneratorAmplitude = g_functionGeneratorAmplitudeEncoderMode;
    parameters.encoderModes.functionGeneratorOffset = g_functionGeneratorOffsetEncoderMode;
    parameters.encoderModes.functionGeneratorDutyCycle = g_functionGeneratorDutyCycleEncoderMode;
    parameters.encoderModes.functionGeneratorPreviewPeriod = g_functionGeneratorPreviewPeriodEncoderMode;
}

void setProfileParameters(const profile::Parameters &parameters) {
    g_frequencyEncoderMode = (EncoderMode)parameters.encoderModes.frequency;
    g_smallFrequencyEncoderMode = (EncoderMode)parameters.encoderModes.smallFrequency;
    g_dutyEncoderMode = (EncoderMode)parameters.encoderModes.duty;

    g_protectionDelayEncoderMode = (EncoderMode)parameters.encoderModes.protectionDelay;
    g_rampAndDelayDurationEncoderMode = (EncoderMode)parameters.encoderModes.rampAndDelayDuration;
    g_otpLevelEncoderMode = (EncoderMode)parameters.encoderModes.otpLevel;

    g_listVoltageEncoderMode = (EncoderMode)parameters.encoderModes.listVoltage;
    g_listCurrentEncoderMode = (EncoderMode)parameters.encoderModes.listCurrent;
    g_listDwellEncoderMode = (EncoderMode)parameters.encoderModes.listDwell;

    g_recordingEncoderMode = (EncoderMode)parameters.encoderModes.recording;
    g_visibleValueDivEncoderMode = (EncoderMode)parameters.encoderModes.visibleValueDiv;
    g_visibleValueOffsetEncoderMode = (EncoderMode)parameters.encoderModes.visibleValueOffset;
    g_xAxisOffsetEncoderMode = (EncoderMode)parameters.encoderModes.xAxisOffset;
    g_xAxisDivEncoderMode = (EncoderMode)parameters.encoderModes.xAxisDiv;

    g_scrollBarEncoderMode = (EncoderMode)parameters.encoderModes.scrollBar;

    g_functionGeneratorFrequencyEncoderMode = (EncoderMode)parameters.encoderModes.functionGeneratorFrequency;
    g_functionGeneratorPhaseShiftEncoderMode = (EncoderMode)parameters.encoderModes.functionGeneratorPhaseShift;
    g_functionGeneratorAmplitudeEncoderMode = (EncoderMode)parameters.encoderModes.functionGeneratorAmplitude;
    g_functionGeneratorOffsetEncoderMode = (EncoderMode)parameters.encoderModes.functionGeneratorOffset;
    g_functionGeneratorDutyCycleEncoderMode = (EncoderMode)parameters.encoderModes.functionGeneratorDutyCycle;
    g_functionGeneratorPreviewPeriodEncoderMode = (EncoderMode)parameters.encoderModes.functionGeneratorPreviewPeriod;
}

bool writeProfileProperties(profile::WriteContext &ctx, const profile::Parameters &parameters) {
    ctx.group("encoderModes");

    if (parameters.encoderModes.frequency) WRITE_PROPERTY("frequency", parameters.encoderModes.frequency);
    if (parameters.encoderModes.smallFrequency) WRITE_PROPERTY("smallFrequency", parameters.encoderModes.smallFrequency);
    if (parameters.encoderModes.duty) WRITE_PROPERTY("duty", parameters.encoderModes.duty);

    if (parameters.encoderModes.protectionDelay) WRITE_PROPERTY("protectionDelay", parameters.encoderModes.protectionDelay);
    if (parameters.encoderModes.rampAndDelayDuration) WRITE_PROPERTY("rampAndDelayDuration", parameters.encoderModes.rampAndDelayDuration);
    if (parameters.encoderModes.otpLevel) WRITE_PROPERTY("otpLevel", parameters.encoderModes.otpLevel);

    if (parameters.encoderModes.listVoltage) WRITE_PROPERTY("listVoltage", parameters.encoderModes.listVoltage);
    if (parameters.encoderModes.listCurrent) WRITE_PROPERTY("listCurrent", parameters.encoderModes.listCurrent);
    if (parameters.encoderModes.listDwell) WRITE_PROPERTY("listDwell", parameters.encoderModes.listDwell);

    if (parameters.encoderModes.dcpVoltage) WRITE_PROPERTY("dcpVoltage", parameters.encoderModes.dcpVoltage);
    if (parameters.encoderModes.dcpCurrent) WRITE_PROPERTY("dcpCurrent", parameters.encoderModes.dcpCurrent);
    if (parameters.encoderModes.dcpPower) WRITE_PROPERTY("dcpPower", parameters.encoderModes.dcpPower);

    if (parameters.encoderModes.dcmVoltage) WRITE_PROPERTY("dcmVoltage", parameters.encoderModes.dcmVoltage);
    if (parameters.encoderModes.dcmCurrent) WRITE_PROPERTY("dcmCurrent", parameters.encoderModes.dcmCurrent);
    if (parameters.encoderModes.dcmPower) WRITE_PROPERTY("dcmPower", parameters.encoderModes.dcmPower);

    if (parameters.encoderModes.recording) WRITE_PROPERTY("recording", parameters.encoderModes.recording);
    if (parameters.encoderModes.visibleValueDiv) WRITE_PROPERTY("visibleValueDiv", parameters.encoderModes.visibleValueDiv);
    if (parameters.encoderModes.visibleValueOffset) WRITE_PROPERTY("visibleValueOffset", parameters.encoderModes.visibleValueOffset);
    if (parameters.encoderModes.xAxisOffset) WRITE_PROPERTY("xAxisOffset", parameters.encoderModes.xAxisOffset);
    if (parameters.encoderModes.xAxisDiv) WRITE_PROPERTY("xAxisDiv", parameters.encoderModes.xAxisDiv);

    if (parameters.encoderModes.scrollBar) WRITE_PROPERTY("scrollBar", parameters.encoderModes.scrollBar);

    if (parameters.encoderModes.functionGeneratorFrequency) WRITE_PROPERTY("functionGeneratorFrequency", parameters.encoderModes.functionGeneratorFrequency);
    if (parameters.encoderModes.functionGeneratorPhaseShift) WRITE_PROPERTY("functionGeneratorPhaseShift", parameters.encoderModes.functionGeneratorPhaseShift);
    if (parameters.encoderModes.functionGeneratorAmplitude) WRITE_PROPERTY("functionGeneratorAmplitude", parameters.encoderModes.functionGeneratorAmplitude);
    if (parameters.encoderModes.functionGeneratorOffset) WRITE_PROPERTY("functionGeneratorOffset", parameters.encoderModes.functionGeneratorOffset);
    if (parameters.encoderModes.functionGeneratorDutyCycle) WRITE_PROPERTY("functionGeneratorDutyCycle", parameters.encoderModes.functionGeneratorDutyCycle);
    if (parameters.encoderModes.functionGeneratorPreviewPeriod) WRITE_PROPERTY("functionGeneratorPreviewPeriod", parameters.encoderModes.functionGeneratorPreviewPeriod);

    return true;
}

bool readProfileProperties(profile::ReadContext &ctx, profile::Parameters &parameters) {
    if (!ctx.matchGroup("encoderModes")) {
        return false;
    }

    READ_FLAG("frequency", parameters.encoderModes.frequency);
    READ_FLAG("smallFrequency", parameters.encoderModes.smallFrequency);
    READ_FLAG("duty", parameters.encoderModes.duty);

    READ_FLAG("protectionDelay", parameters.encoderModes.protectionDelay);
    READ_FLAG("rampAndDelayDuration", parameters.encoderModes.rampAndDelayDuration);
    READ_FLAG("otpLevel", parameters.encoderModes.otpLevel);

    READ_FLAG("listVoltage", parameters.encoderModes.listVoltage);
    READ_FLAG("listCurrent", parameters.encoderModes.listCurrent);
    READ_FLAG("listDwell", parameters.encoderModes.listDwell);

    READ_FLAG("dcpVoltage", parameters.encoderModes.dcpVoltage);
    READ_FLAG("dcpCurrent", parameters.encoderModes.dcpCurrent);
    READ_FLAG("dcpPower", parameters.encoderModes.dcpPower);

    READ_FLAG("dcmVoltage", parameters.encoderModes.dcmVoltage);
    READ_FLAG("dcmCurrent", parameters.encoderModes.dcmCurrent);
    READ_FLAG("dcmPower", parameters.encoderModes.dcmPower);

    READ_FLAG("recording", parameters.encoderModes.recording);
    READ_FLAG("visibleValueDiv", parameters.encoderModes.visibleValueDiv);
    READ_FLAG("visibleValueOffset", parameters.encoderModes.visibleValueOffset);
    READ_FLAG("xAxisOffset", parameters.encoderModes.xAxisOffset);
    READ_FLAG("xAxisDiv", parameters.encoderModes.xAxisDiv);

    READ_FLAG("scrollBar", parameters.encoderModes.scrollBar);

    READ_FLAG("functionGeneratorFrequency", parameters.encoderModes.functionGeneratorFrequency);
    READ_FLAG("functionGeneratorPhaseShift", parameters.encoderModes.functionGeneratorPhaseShift);
    READ_FLAG("functionGeneratorAmplitude", parameters.encoderModes.functionGeneratorAmplitude);
    READ_FLAG("functionGeneratorOffset", parameters.encoderModes.functionGeneratorOffset);
    READ_FLAG("functionGeneratorDutyCycle", parameters.encoderModes.functionGeneratorDutyCycle);
    READ_FLAG("functionGeneratorPreviewPeriod", parameters.encoderModes.functionGeneratorPreviewPeriod);

    return false;
}

} // namespace edit_mode_step

} // namespace gui
} // namespace psu
} // namespace eez

#endif
