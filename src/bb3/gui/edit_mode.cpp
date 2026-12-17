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

#include <eez/conf-internal.h>

#include <stdio.h>
#include <string.h>
#include <math.h>

#include <eez/gui/widgets/input.h>

#include <eez/gui/keypad.h>

#include <bb3/platform/encoder.h>

#include <bb3/firmware.h>
#include <bb3/persist_conf.h>
#include <bb3/profile.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/edit_mode.h>
#include <bb3/gui/keypad.h>

#include <bb3/gui/document.h>

#include <bb3/module/module.h>

namespace eez {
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

// The value the edit mode works on: the one started by editValue, otherwise
// the focused value.
static void getEditTarget(WidgetCursor &widgetCursor, int16_t &dataId) {
    if (g_editValueDataId != DATA_ID_NONE) {
        widgetCursor = g_editValueWidgetCursor;
        dataId = g_editValueDataId;
    } else {
        widgetCursor = g_focusCursor;
        dataId = g_focusDataId;
    }
}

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

bool isEditingValue() {
    return g_editValueDataId != DATA_ID_NONE;
}

void enter(bool setFocus) {
    if (setFocus && !isActive(&g_deviceAppContext)) {
        if (!g_deviceAppContext.isFocusWidget(getFoundWidgetAtDown()) || g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
            g_hooks.setFocusCursor(getFoundWidgetAtDown(), getFoundWidgetAtDown().widget->data);
            return;
        }
    }

    // showPage closes the editValue keypad without calling its callbacks
    clearEditValue();

	WidgetCursor widgetCursor;

    widgetCursor = getFoundWidgetAtDown();
    int16_t newDataId = widgetCursor.widget->data;
    g_hooks.setFocusCursor(widgetCursor, newDataId);
    update(widgetCursor, newDataId);

    if (!isActive(&g_deviceAppContext)) {
        pushPage(PAGE_ID_NUMERIC_KEYPAD);
    }

    edit_mode_keypad::enter(g_editValue, getAllowZero(widgetCursor, g_focusDataId), g_minValue, g_maxValue);
}

const Value &getEditValue() {
    return g_editValue;
}

Value getCurrentValue() {
    WidgetCursor widgetCursor;
    int16_t dataId;
    getEditTarget(widgetCursor, dataId);
    return get(widgetCursor, dataId);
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

void setValue(float floatValue) {
	WidgetCursor widgetCursor;
    int16_t dataId;
    getEditTarget(widgetCursor, dataId);

    Value value = Value(floatValue, getUnit());
    set(widgetCursor, dataId, value);
    g_editValue = value;
}

void appendRangeText(char *text, int count, const Value &minValue, const Value &maxValue) {
    stringAppendString(text, count, " [");
    minValue.toText(text + strlen(text), count - (int)strlen(text));
    stringAppendString(text, count, " - ");
    maxValue.toText(text + strlen(text), count - (int)strlen(text));
    stringAppendString(text, count, "]");
}

void getInfoText(char *infoText, int count) {
	WidgetCursor widgetCursor;
    int16_t dataId;
    getEditTarget(widgetCursor, dataId);

    Value nameValue = getName(widgetCursor, dataId);
    const char *dataName = nameValue.getString();

    Value minValue = eez::gui::getMin(widgetCursor, dataId);
    Value maxValue = eez::gui::getMax(widgetCursor, dataId);

    // an Input widget has its own label, min and max where its data has none
    // (a native data item of an edit_value field)
    Value inputLabel;
    if (widgetCursor.widget && widgetCursor.widget->type == WIDGET_TYPE_INPUT) {
        auto input = (const InputWidget *)widgetCursor.widget;
        if (!dataName && input->label) {
            inputLabel = get(widgetCursor, input->label);
            if (inputLabel.isString()) {
                dataName = inputLabel.getString();
            }
        }
        if (minValue.getType() == VALUE_TYPE_UNDEFINED) {
            minValue = getInputWidgetMin(widgetCursor);
        }
        if (maxValue.getType() == VALUE_TYPE_UNDEFINED) {
            maxValue = getInputWidgetMax(widgetCursor);
        }
    }

    bool noName = !dataName || !*dataName;

    if (isChannelData(widgetCursor, dataId)) {
        snprintf(infoText, count, "Set Ch%d ", widgetCursor.cursor + 1);

        stringAppendString(infoText, count, noName ? "" : dataName);
        noName = false;
    } else {
        // the buffer has the text of the last call (data_edit_info)
        stringCopy(infoText, count, noName ? "" : dataName);
    }

    // the range when both ends are known, without a space before it if it is
    // the whole text
    if (minValue.getType() != VALUE_TYPE_UNDEFINED && maxValue.getType() != VALUE_TYPE_UNDEFINED) {
        appendRangeText(infoText, count, minValue, maxValue);
        if (noName) {
            memmove(infoText, infoText + 1, strlen(infoText));
        }
    }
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
    set(g_editValueWidgetCursor, g_editValueDataId, Value(value, getEditValueUnit()));
    clearEditValue();
}

void onSetInfinityValue() {
    popPage();
	set(g_editValueWidgetCursor, g_editValueDataId, Value(INFINITY, getEditValueUnit()));
    clearEditValue();
}

static void onSetStringValue(char *value) {
	Value errMessage = isValidValue(g_editValueWidgetCursor, g_editValueDataId, value);
    if (errMessage.isUndefinedOrNull()) {
        popPage();
        set(g_editValueWidgetCursor, g_editValueDataId, value);
        clearEditValue();
    } else {
		g_deviceAppContext.errorMessage(errMessage);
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

        // the keypad offers the units (e.g. uA) the precision of the value needs
        auto precision = getPrecision(g_editValueWidgetCursor, g_editValueDataId);
        if (precision.getType() != VALUE_TYPE_UNDEFINED) {
            options.encoderPrecision = precision.getFloat();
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
    edit_mode::setValue(value);
    g_numericKeypad.getAppContext()->popPage();
}

void enter(const Value &editValue, bool allowZero, const Value &minValue, const Value &maxValue) {
    NumericKeypadOptions options;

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

    g_numericKeypad.init(&g_deviceAppContext, 0, editValue, options, onKeypadOk, 0, 0);
    g_numericKeypad.m_editMode = true;
}

} // namespace edit_mode_keypad

////////////////////////////////////////////////////////////////////////////////

namespace edit_mode_step {

// A value without step values of its own (e.g. an Input widget on a module
// page) gets the steps of 1, 10, ... 10000 times the precision, up to half of
// the range. With fewer than five of them a round step between the two
// largest is added (see addMiddleStep): 5 mV, 50 mV, 0.5 V, 1 V, 5 V.
//
// The chosen step is kept as a value (0: auto mode) for each value on its own,
// so the focus can move to another value and back. The steps change with the
// precision and the range of the value, e.g. 5 uA, 50 uA, 0.5 mA, 1 mA, 5 mA in
// the 50 mA current range and 0.5 mA, 5 mA, 50 mA, 100 mA, 0.5 A in the 5 A
// range: the step used is then the largest one not above the chosen one, so a
// change of the steps never makes the step bigger. A step that gets smaller is
// the chosen one from then on: 0.5 A becomes 5 mA in the 50 mA range and stays
// 5 mA back in the 5 A range.
//
// Any value can also have a custom step (entered on the keypad, see
// selectEncoderStep), which is used instead of its step values.
//
// The step of a module field (chosen or custom) is kept in /config.txt for the
// field of all the modules of the type (persist_conf::getEncoderStep), the one
// of another value in the widget memory.
static const int NUM_DEFAULT_STEPS = ENCODER_MODE_MAX - ENCODER_MODE_STEP1 + 1;
static float g_defaultStepValues[NUM_DEFAULT_STEPS];

// The module field of a value: the type of the module and the name of the
// field (copied, the popup and its keypad keep it).
struct ModuleFieldKey {
    uint16_t moduleType = 0; // 0: the value isn't a module field
    char fieldName[persist_conf::ENCODER_STEP_FIELD_NAME_SIZE];
};

static ModuleFieldKey getModuleFieldKey(const WidgetCursor &cursor, int16_t dataId) {
    ModuleFieldKey key;
    const char *fieldName;
    if (cursor && modules::getWidgetModuleField(cursor, dataId, key.moduleType, fieldName)) {
        // a name too long to keep: the step is kept in the widget memory
        if (strlen(fieldName) < sizeof(key.fieldName)) {
            stringCopy(key.fieldName, sizeof(key.fieldName), fieldName);
        } else {
            key.moduleType = 0;
        }
    }
    return key;
}

// What is kept in the widget memory for a value (the widget and the data) for
// the app context until the assets of the widget are unloaded: the step chosen
// from the default steps and the custom step.
static const int WIDGET_MEMORY_ENCODER_STEP = WIDGET_MEMORY_FIRST_APP_KIND;
static const int WIDGET_MEMORY_ENCODER_CUSTOM_STEP = WIDGET_MEMORY_FIRST_APP_KIND + 1;

// The step of the kind kept for the value, 0: none.
static float getKeptStep(int kind, const WidgetCursor &cursor, int16_t dataId, const ModuleFieldKey &key) {
    if (key.moduleType != 0) {
        float step;
        bool custom;
        if (persist_conf::getEncoderStep(key.moduleType, key.fieldName, step, custom) && custom == (kind == WIDGET_MEMORY_ENCODER_CUSTOM_STEP)) {
            return step;
        }
        return 0;
    }

    WidgetMemoryValue value;
    if (cursor && g_deviceAppContext.getWidgetMemory().get(kind, WIDGET_MEMORY_APP, cursor, dataId, value)) {
        return value.floatValue;
    }
    return 0;
}

// 0 removes it. A module field has one step kept: the chosen one or the custom
// one.
static void setKeptStep(int kind, const WidgetCursor &cursor, int16_t dataId, const ModuleFieldKey &key, float step) {
    bool custom = kind == WIDGET_MEMORY_ENCODER_CUSTOM_STEP;

    if (key.moduleType != 0) {
        if (step > 0) {
            persist_conf::setEncoderStep(key.moduleType, key.fieldName, step, custom);
        } else if (getKeptStep(kind, cursor, dataId, key) > 0) {
            persist_conf::setEncoderStep(key.moduleType, key.fieldName, 0, custom);
        }
        return;
    }

    if (!cursor) {
        return;
    }
    if (step > 0) {
        WidgetMemoryValue value;
        value.floatValue = step;
        g_deviceAppContext.getWidgetMemory().set(kind, WIDGET_MEMORY_APP, cursor, dataId, value);
    } else {
        g_deviceAppContext.getWidgetMemory().remove(kind, WIDGET_MEMORY_APP, cursor, dataId);
    }
}

// The round step between the two largest steps a and 10 a: the power of ten
// between them (0.5 V, 1 V, 5 V), or 5 a when a is a power of ten (0.1 s,
// 0.5 s, 1 s). Only a multiple of the precision.
static void addMiddleStep(int &count, float precision) {
    if (count < 2 || count >= NUM_DEFAULT_STEPS) {
        return;
    }

    double a = g_defaultStepValues[count - 2];
    double decade = pow(10.0, floor(log10(a) + 1E-6));
    double middle = a / decade > 1.0 + 1E-6 ? 10.0 * decade : 5.0 * a;

    double n = middle / precision;
    if (fabs(n - round(n)) > 1E-3 * n) {
        return;
    }

    g_defaultStepValues[count] = g_defaultStepValues[count - 1];
    g_defaultStepValues[count - 1] = (float)middle;
    count++;
}

static void getDefaultStepValues(const WidgetCursor &cursor, int16_t dataId, const ModuleFieldKey &key, StepValues &stepValues) {
    float precision = stepValues.encoderSettings.step;
    if (!(precision > 0)) {
        return;
    }

    int count = 0;
    for (int i = 0; i < NUM_DEFAULT_STEPS; i++) {
        float step = precision * powf(10.0f, 1.0f * i);
        if (i > 0 && step > stepValues.encoderSettings.range / 2) {
            break;
        }
        g_defaultStepValues[count++] = step;
    }

    addMiddleStep(count, precision);

    EncoderMode encoderMode = ENCODER_MODE_AUTO;
    float chosenStep = getKeptStep(WIDGET_MEMORY_ENCODER_STEP, cursor, dataId, key);
    if (chosenStep > 0) {
        int index = 0;
        for (int i = 1; i < count; i++) {
            if (g_defaultStepValues[i] <= chosenStep * (1.0f + 1E-4f)) {
                index = i;
            }
        }
        if (g_defaultStepValues[index] < chosenStep * (1.0f - 1E-4f)) {
            setKeptStep(WIDGET_MEMORY_ENCODER_STEP, cursor, dataId, key, g_defaultStepValues[index]);
        }
        encoderMode = (EncoderMode)(ENCODER_MODE_STEP1 + index);
    }

    stepValues.values = g_defaultStepValues;
    stepValues.count = count;
    stepValues.unit = get(cursor, dataId).getUnit();
    stepValues.encoderSettings.mode = encoderMode;
    if (encoderMode != ENCODER_MODE_AUTO) {
        stepValues.encoderSettings.accelerationEnabled = false;
    }
}

// The step values of the value: its own, otherwise the default steps (then it
// returns true).
static bool getStepValues(const WidgetCursor &cursor, int16_t dataId, const ModuleFieldKey &key, StepValues &stepValues) {
    stepValues.count = 0;

    getEncoderStepValues(cursor, dataId, stepValues);
    if (stepValues.count > 0) {
        return false;
    }

    getDefaultStepValues(cursor, dataId, key, stepValues);
    return true;
}

// A step as a multiple of the precision, at least the precision: the value
// changes by it.
static float roundStepToPrecision(float step, float precision) {
    if (!(precision > 0)) {
        return step;
    }
    return (float)(MAX(round(step / precision), 1.0) * precision);
}

// The custom step of the value, 0: none. It is rounded again here, as the
// precision can change (the current range of a power channel): 0.3 mA in the
// 50 mA range is 0.5 mA in the 5 A range, and 0.3 mA again back in 50 mA.
static float getCustomStep(const WidgetCursor &cursor, int16_t dataId, const ModuleFieldKey &key, const StepValues &stepValues) {
    float step = getKeptStep(WIDGET_MEMORY_ENCODER_CUSTOM_STEP, cursor, dataId, key);
    return step > 0 ? roundStepToPrecision(step, stepValues.encoderSettings.step) : 0;
}

////////////////////////////////////////////////////////////////////////////////

EncoderMode g_frequencyEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_dutyEncoderMode = ENCODER_MODE_AUTO;

EncoderMode g_rampAndDelayDurationEncoderMode = ENCODER_MODE_AUTO;

EncoderMode g_recordingEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_visibleValueDivEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_xAxisOffsetEncoderMode = ENCODER_MODE_AUTO;

EncoderMode g_scrollBarEncoderMode = ENCODER_MODE_AUTO;

EncoderMode g_functionGeneratorFrequencyEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_functionGeneratorPhaseShiftEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_functionGeneratorAmplitudeEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_functionGeneratorOffsetEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_functionGeneratorDutyCycleEncoderMode = ENCODER_MODE_AUTO;
EncoderMode g_functionGeneratorPreviewPeriodEncoderMode = ENCODER_MODE_AUTO;

// Auto mode. The step is encoderSettings.step (the precision) up to
// FINE_SPEED detents/s, above it the step grows tenfold for every
// DECADE_SPEED detents/s, rounded down to 1, 2 or 5 times a power of ten of
// the precision. It is at most range / RANGE_DETENTS, so one fast turn (25
// detents) covers the range. In a wide range (min > 0 and max >= 100 * min,
// e.g. frequency or time) it is also at most VALUE_FRACTION of the value, so
// each decade takes about the same number of detents. A coarse step lands on
// its multiple: 1234.5 Hz -> 1300 Hz -> 1400 Hz with the step 100 Hz.
static const float FINE_SPEED = 6.0f;
static const float DECADE_SPEED = 6.0f; // with the moving speed option 6, see getDecadeSpeed
static const float RANGE_DETENTS = 25.0f;
static const float WIDE_RANGE_RATIO = 100.0f;
static const float VALUE_FRACTION = 0.25f;

// The moving speed options (1 - 10, separate for up and down) change the
// speed needed for a tenfold step by 19 % per option: 14.3 detents/s with 1,
// 3 detents/s with 10.
static float getDecadeSpeed(int counter) {
    uint8_t speedOption = counter > 0 ? persist_conf::devConf.encoderMovingSpeedUp : persist_conf::devConf.encoderMovingSpeedDown;
    return DECADE_SPEED * powf(2.0f, (6.0f - speedOption) / 4.0f);
}

static double roundDownTo125(double n) {
    if (n < 2.0) {
        return 1.0;
    }
    double decade = pow(10.0, floor(log10(n)));
    double mantissa = n / decade;
    return (mantissa >= 5.0 ? 5.0 : mantissa >= 2.0 ? 2.0 : 1.0) * decade;
}

static float getAutoModeValue(const StepValues &stepValues, float value, int counter, float min, float max) {
    double precision = stepValues.encoderSettings.step;
    if (!(precision > 0)) {
        return value + counter;
    }

    // the step in precision units
    double step = 1.0;

    float speed = platform::encoder::getSpeed();
    if (stepValues.encoderSettings.accelerationEnabled && speed > FINE_SPEED) {
        step = pow(10.0, (speed - FINE_SPEED) / getDecadeSpeed(counter));

        double maxStep = stepValues.encoderSettings.range / RANGE_DETENTS / precision;
        if ((min > 0 && max >= WIDE_RANGE_RATIO * min) || !isfinite(maxStep)) {
            maxStep = MIN(maxStep, MAX(fabs(value), MAX(min, precision)) * VALUE_FRACTION / precision);
        }

        step = roundDownTo125(MIN(step, maxStep));
    }

    double n = round(value / precision);
    double multiple = counter > 0 ? floor(n / step) * step : ceil(n / step) * step;
    return (float)((multiple + counter * step) * precision);
}

// A step of the list: the value lands on its multiples (1.234 V -> 1.3 V with
// 0.1 V). A custom step is added as it is (1.234 V -> 1.534 V with 0.3 V), on
// the precision of the value.
float getEncoderValue(float value, int counter, float min, float max) {
    ModuleFieldKey key = getModuleFieldKey(g_focusCursor, g_focusDataId);

    StepValues stepValues;
    getStepValues(g_focusCursor, g_focusDataId, key, stepValues);

    float customStep = getCustomStep(g_focusCursor, g_focusDataId, key, stepValues);
    if (customStep > 0) {
        double precision = stepValues.encoderSettings.step;
        if (!(precision > 0)) {
            return value + counter * customStep;
        }
        return (float)((round(value / precision) + counter * round(customStep / precision)) * precision);
    }

    if (stepValues.encoderSettings.mode == ENCODER_MODE_AUTO || stepValues.count == 0) {
        return getAutoModeValue(stepValues, value, counter, min, max);
    }

    int index = stepValues.encoderSettings.mode - ENCODER_MODE_STEP1;
    float step = stepValues.values[index < stepValues.count ? index : stepValues.count - 1];
    return roundPrec(value + counter * step, step);
}

////////////////////////////////////////////////////////////////////////////////
// The step popup of the focused value (the user switch with the action Encoder
// Step): Auto, the steps of the value and Custom, which opens the keypad for a
// step of any size.

static const uint16_t STEP_ITEM_AUTO = 0; // then 1 .. count: the steps
static const uint16_t STEP_ITEM_CUSTOM = 0x100;

// the value of the popup and of its keypad, and its steps when the popup opened
static struct {
    WidgetCursor cursor;
    int16_t dataId;
    ModuleFieldKey moduleField;
    bool defaultSteps;
    float values[NUM_DEFAULT_STEPS];
    int count;
    Unit unit;
    float precision;
    float customStep;
    uint16_t currentItem;
} g_stepSelect;

// A step in the unit that fits it, with the decimals it needs: 5 mV, 500 mV,
// 1 V (not 5.0 mV, 500.0 mV, 1.0 V).
static Value makeStepValue(float step, Unit unit) {
    if (unit == UNIT_NONE || unit == UNIT_UNKNOWN || getBaseUnit(unit) != unit) {
        return getValueInUnit(Value(step, unit), unit, step);
    }
    Unit textUnit = findDerivedUnit(fabsf(step), unit);
    return getValueInUnit(Value(step, unit), textUnit, step / getUnitFactor(textUnit));
}

static void stepItems(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    int i = widgetCursor.cursor;
    int count = g_stepSelect.count;
    if (i < 0 || i > count + 1) {
        return;
    }

    if (operation == DATA_OPERATION_GET_VALUE) {
        value = Value(i <= count ? i : STEP_ITEM_CUSTOM, VALUE_TYPE_INT32);
    } else if (operation == DATA_OPERATION_GET_LABEL) {
        if (i == 0) {
            value = "Auto";
        } else if (i <= count) {
            value = makeStepValue(g_stepSelect.values[i - 1], g_stepSelect.unit);
        } else if (g_stepSelect.customStep > 0) {
            static char text[64];
            stringCopy(text, sizeof(text), "Custom: ");
            makeStepValue(g_stepSelect.customStep, g_stepSelect.unit).toText(text + strlen(text), (int)(sizeof(text) - strlen(text)));
            value = text;
        } else {
            value = "Custom...";
        }
    }
}

bool isEncoderStepSelectActive() {
    return SelectFromEnumPage::getActiveSelectEnumDefinitionFunc() == stepItems;
}

// a step of the list (ENCODER_MODE_AUTO: auto mode) instead of the custom step
static void setListStep(EncoderMode encoderMode) {
    setKeptStep(WIDGET_MEMORY_ENCODER_CUSTOM_STEP, g_stepSelect.cursor, g_stepSelect.dataId, g_stepSelect.moduleField, 0);

    if (g_stepSelect.defaultSteps) {
        float step = encoderMode == ENCODER_MODE_AUTO ? 0 : g_stepSelect.values[encoderMode - ENCODER_MODE_STEP1];
        setKeptStep(WIDGET_MEMORY_ENCODER_STEP, g_stepSelect.cursor, g_stepSelect.dataId, g_stepSelect.moduleField, step);
    } else {
        setEncoderMode(g_stepSelect.cursor, g_stepSelect.dataId, encoderMode);
    }
}

// The range of the value (max - min), NAN if it has no min or max.
static float getValueRange(const WidgetCursor &cursor, int16_t dataId) {
    Value minValue = getMin(cursor, dataId);
    Value maxValue = getMax(cursor, dataId);
    // an Input widget has its own min and max where its data has none
    if (cursor.widget && cursor.widget->type == WIDGET_TYPE_INPUT) {
        if (minValue.getType() == VALUE_TYPE_UNDEFINED) {
            minValue = getInputWidgetMin(cursor);
        }
        if (maxValue.getType() == VALUE_TYPE_UNDEFINED) {
            maxValue = getInputWidgetMax(cursor);
        }
    }
    if (minValue.getType() == VALUE_TYPE_UNDEFINED || maxValue.getType() == VALUE_TYPE_UNDEFINED) {
        return NAN;
    }
    return maxValue.toFloat() - minValue.toFloat();
}

static void onCustomStepSet(float value) {
    // without a min on the keypad (a value without a precision)
    if (!(value > 0)) {
        g_deviceAppContext.errorMessage("The step must be greater than 0");
        return;
    }

    popPage();

    float step = roundStepToPrecision(value, g_stepSelect.precision);

    // a step of the list is that step (its multiples, kept when the steps change)
    for (int i = 0; i < g_stepSelect.count; i++) {
        if (fabsf(g_stepSelect.values[i] - step) <= 1E-4f * step) {
            setListStep((EncoderMode)(ENCODER_MODE_STEP1 + i));
            return;
        }
    }

    setKeptStep(WIDGET_MEMORY_ENCODER_CUSTOM_STEP, g_stepSelect.cursor, g_stepSelect.dataId, g_stepSelect.moduleField, step);

    if (fabsf(step - value) > 1E-4f * value) {
        char text[64];
        stringCopy(text, sizeof(text), "The step is ");
        makeStepValue(step, g_stepSelect.unit).toText(text + strlen(text), (int)(sizeof(text) - strlen(text)));
        stringAppendString(text, sizeof(text), ", a multiple of the resolution");
        g_deviceAppContext.infoMessage(Value::makeStringRef(text, -1, 0x5d3c19a2));
    }
}

static void onCustomStepCancel() {
    popPage();
}

static void enterCustomStep() {
    float precision = g_stepSelect.precision;

    float step = g_stepSelect.customStep;
    if (!(step > 0)) {
        if (g_stepSelect.currentItem != STEP_ITEM_AUTO) {
            step = g_stepSelect.values[g_stepSelect.currentItem - 1];
        } else {
            step = precision > 0 ? precision : 1.0f;
        }
    }

    NumericKeypadOptions options;
    options.editValueUnit = g_stepSelect.unit;

    float range = getValueRange(g_stepSelect.cursor, g_stepSelect.dataId);
    if (isfinite(range) && range > 0) {
        options.max = range;
        options.enableMaxButton();
    }

    if (precision > 0) {
        options.min = precision;
        options.enableMinButton();
        // the keypad offers the units (e.g. uA) the precision needs
        options.encoderPrecision = precision;
    }

    // an integer value (e.g. the lines of a list) has integer steps
    options.flags.dotButtonEnabled = !(precision >= 1.0f && precision == floorf(precision));

    startNumericKeypad("Encoder step", Value(step, g_stepSelect.unit), options, onCustomStepSet, nullptr, onCustomStepCancel);
}

static void onStepItemSelected(uint16_t item) {
    popPage();

    if (item == STEP_ITEM_CUSTOM) {
        enterCustomStep();
    } else {
        setListStep(item == STEP_ITEM_AUTO ? ENCODER_MODE_AUTO : (EncoderMode)(ENCODER_MODE_STEP1 + item - 1));
    }
}

// A toast with the encoder step of the focused value, when the focus moved to
// it: "Encoder step: 50 mV", "Encoder step: Auto", "Encoder step: 300 mV
// (custom)". The next one takes its place. Not over a popup of the framework
// (a question, a list to select from) and not after a toast with a button.
void showEncoderStep() {
    if (g_deviceAppContext.isActivePageInternal() || g_deviceAppContext.getToasts().isButtonShown()) {
        return;
    }

    if (!isEncoderEnabledInActivePage() || isFocusOnList()) {
        return;
    }

    ModuleFieldKey key = getModuleFieldKey(g_focusCursor, g_focusDataId);
    StepValues stepValues;
    getStepValues(g_focusCursor, g_focusDataId, key, stepValues);
    Unit unit = stepValues.count > 0 ? stepValues.unit : get(g_focusCursor, g_focusDataId).getUnit();

    char text[64];
    stringCopy(text, sizeof(text), "Encoder step: ");
    float customStep = getCustomStep(g_focusCursor, g_focusDataId, key, stepValues);
    if (customStep > 0) {
        makeStepValue(customStep, unit).toText(text + strlen(text), (int)(sizeof(text) - strlen(text)));
        stringAppendString(text, sizeof(text), " (custom)");
    } else if (stepValues.count == 0 || stepValues.encoderSettings.mode == ENCODER_MODE_AUTO) {
        stringAppendString(text, sizeof(text), "Auto");
    } else {
        int index = MIN(stepValues.encoderSettings.mode - ENCODER_MODE_STEP1, stepValues.count - 1);
        makeStepValue(stepValues.values[index], unit).toText(text + strlen(text), (int)(sizeof(text) - strlen(text)));
    }

    static const int ENCODER_STEP_TOAST_ID = 1;

    Toast toast;
    toast.message = Value::makeStringRef(text, -1, 0x3a7e52c1);
    toast.id = ENCODER_STEP_TOAST_ID;
    g_deviceAppContext.showToast(toast);
}

void selectEncoderStep() {
    if (isEncoderStepSelectActive()) {
        SelectFromEnumPage::popSelectFromEnumPage();
        return;
    }

    if (!isEncoderEnabledInActivePage() || isFocusOnList()) {
        g_deviceAppContext.infoMessage("No value has the encoder focus");
        return;
    }

    g_stepSelect.cursor = g_focusCursor;
    g_stepSelect.dataId = g_focusDataId;
    g_stepSelect.moduleField = getModuleFieldKey(g_stepSelect.cursor, g_stepSelect.dataId);

    StepValues stepValues;
    g_stepSelect.defaultSteps = getStepValues(g_stepSelect.cursor, g_stepSelect.dataId, g_stepSelect.moduleField, stepValues);

    g_stepSelect.count = MIN(stepValues.count, NUM_DEFAULT_STEPS);
    for (int i = 0; i < g_stepSelect.count; i++) {
        g_stepSelect.values[i] = stepValues.values[i];
    }
    g_stepSelect.unit = g_stepSelect.count > 0 ? stepValues.unit : get(g_stepSelect.cursor, g_stepSelect.dataId).getUnit();
    g_stepSelect.precision = stepValues.encoderSettings.step;
    g_stepSelect.customStep = getCustomStep(g_stepSelect.cursor, g_stepSelect.dataId, g_stepSelect.moduleField, stepValues);

    if (g_stepSelect.count == 0 || stepValues.encoderSettings.mode == ENCODER_MODE_AUTO) {
        g_stepSelect.currentItem = STEP_ITEM_AUTO;
    } else {
        g_stepSelect.currentItem = (uint16_t)MIN(stepValues.encoderSettings.mode - ENCODER_MODE_STEP1 + 1, g_stepSelect.count);
    }

    // in the middle of the display
    clearFoundWidgetAtDown();
    pushSelectFromEnumPage(stepItems, g_stepSelect.customStep > 0 ? STEP_ITEM_CUSTOM : g_stepSelect.currentItem, nullptr, onStepItemSelected);
}

void getProfileParameters(profile::Parameters &parameters) {
    parameters.encoderModes.frequency = g_frequencyEncoderMode;
    parameters.encoderModes.duty = g_dutyEncoderMode;

    parameters.encoderModes.rampAndDelayDuration = g_rampAndDelayDurationEncoderMode;

    parameters.encoderModes.recording = g_recordingEncoderMode;
    parameters.encoderModes.visibleValueDiv = g_visibleValueDivEncoderMode;
    parameters.encoderModes.xAxisOffset = g_xAxisOffsetEncoderMode;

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
    g_dutyEncoderMode = (EncoderMode)parameters.encoderModes.duty;

    g_rampAndDelayDurationEncoderMode = (EncoderMode)parameters.encoderModes.rampAndDelayDuration;

    g_recordingEncoderMode = (EncoderMode)parameters.encoderModes.recording;
    g_visibleValueDivEncoderMode = (EncoderMode)parameters.encoderModes.visibleValueDiv;
    g_xAxisOffsetEncoderMode = (EncoderMode)parameters.encoderModes.xAxisOffset;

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
    if (parameters.encoderModes.duty) WRITE_PROPERTY("duty", parameters.encoderModes.duty);

    if (parameters.encoderModes.rampAndDelayDuration) WRITE_PROPERTY("rampAndDelayDuration", parameters.encoderModes.rampAndDelayDuration);

    if (parameters.encoderModes.recording) WRITE_PROPERTY("recording", parameters.encoderModes.recording);
    if (parameters.encoderModes.visibleValueDiv) WRITE_PROPERTY("visibleValueDiv", parameters.encoderModes.visibleValueDiv);
    if (parameters.encoderModes.xAxisOffset) WRITE_PROPERTY("xAxisOffset", parameters.encoderModes.xAxisOffset);

    if (parameters.encoderModes.scrollBar) WRITE_PROPERTY("scrollBar", parameters.encoderModes.scrollBar);

    if (parameters.encoderModes.functionGeneratorFrequency) WRITE_PROPERTY("functionGeneratorFrequency", parameters.encoderModes.functionGeneratorFrequency);
    if (parameters.encoderModes.functionGeneratorPhaseShift) WRITE_PROPERTY("functionGeneratorPhaseShift", parameters.encoderModes.functionGeneratorPhaseShift);
    if (parameters.encoderModes.functionGeneratorAmplitude) WRITE_PROPERTY("functionGeneratorAmplitude", parameters.encoderModes.functionGeneratorAmplitude);
    if (parameters.encoderModes.functionGeneratorOffset) WRITE_PROPERTY("functionGeneratorOffset", parameters.encoderModes.functionGeneratorOffset);
    if (parameters.encoderModes.functionGeneratorDutyCycle) WRITE_PROPERTY("functionGeneratorDutyCycle", parameters.encoderModes.functionGeneratorDutyCycle);
    if (parameters.encoderModes.functionGeneratorPreviewPeriod) WRITE_PROPERTY("functionGeneratorPreviewPeriod", parameters.encoderModes.functionGeneratorPreviewPeriod);

    return true;
}

// The profiles saved before may have the keys smallFrequency, protectionDelay,
// otpLevel, listVoltage, listCurrent, listDwell, visibleValueOffset and xAxisDiv
// (BB3 encoder modes without a value on BB3+): they don't match here, so the
// profile reader skips them.
bool readProfileProperties(profile::ReadContext &ctx, profile::Parameters &parameters) {
    if (!ctx.matchGroup("encoderModes")) {
        return false;
    }

    READ_FLAG("frequency", parameters.encoderModes.frequency);
    READ_FLAG("duty", parameters.encoderModes.duty);

    READ_FLAG("rampAndDelayDuration", parameters.encoderModes.rampAndDelayDuration);

    READ_FLAG("recording", parameters.encoderModes.recording);
    READ_FLAG("visibleValueDiv", parameters.encoderModes.visibleValueDiv);
    READ_FLAG("xAxisOffset", parameters.encoderModes.xAxisOffset);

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

////////////////////////////////////////////////////////////////////////////////
// The data and action handlers of the edit mode

void data_edit_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = edit_mode::getEditValue();
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = edit_mode::getMin();
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = edit_mode::getMax();
    }
}

void data_edit_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static char text[128];
        g_numericKeypad.getInfoText(text, sizeof(text));
        value = text;
    }
}

void action_edit() {
    edit_mode::enter();
}

void action_edit_no_focus() {
    edit_mode::enter(false);
}

void action_edit_value() {
    auto dataId = getFoundWidgetAtDown().widget->data;
    edit_mode::editValue(dataId);
}

} // namespace gui
} // namespace eez
