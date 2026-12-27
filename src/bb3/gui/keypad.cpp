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

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <eez/core/sound.h>

#include <eez/gui/keypad.h>
#include <eez/gui/widgets/display_data.h>

#include <bb3/firmware.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/edit_mode.h>
#include <bb3/gui/keypad.h>

#if defined(EEZ_PLATFORM_SIMULATOR)
#include <bb3/platform/simulator/front_panel.h>
#endif

#include <bb3/gui/document.h>

namespace eez {
namespace gui {

Keypad g_keypad;
DeviceNumericKeypad g_numericKeypad;

#if OPTION_FRONT_PANEL_2D
// The keypad of the simulator window (the load panel). While it is open it is the
// active one, the keypad on the display stays as it is below it.
static DeviceNumericKeypad g_frontPanelNumericKeypad;

static bool isFrontPanelNumericKeypadActive() {
	return g_frontPanelAppContext.getActivePageId() == PAGE_ID_FRONT_PANEL_NUMERIC_KEYPAD;
}
#endif

void startTextKeypad(const char *label, const char *text, int minChars_, int maxChars_, bool isPassword_, void(*ok)(char *), void(*cancel)(), void(*setDefault)()) {
	g_keypad.start(&g_deviceAppContext, label, text, minChars_, maxChars_, isPassword_, ok, cancel, setDefault);
	g_deviceAppContext.pushPage(PAGE_ID_KEYPAD, PAGE_ANIMATION_FADE, &g_keypad);
}

void startTextKeypadWithReplacePage(const char *label, const char *text, int minChars_, int maxChars_, bool isPassword_, void(*ok)(char *), void(*cancel)()) {
	g_keypad.start(&g_deviceAppContext, label, text, minChars_, maxChars_, isPassword_, ok, cancel, nullptr);
	g_deviceAppContext.replacePage(PAGE_ID_KEYPAD, PAGE_ANIMATION_NONE, &g_keypad);
}

////////////////////////////////////////////////////////////////////////////////

bool isNumericKeypadPage(int pageId) {
	return pageId == PAGE_ID_NUMERIC_KEYPAD || pageId == PAGE_ID_NUMERIC_KEYPAD_WITH_RANGES;
}

int getNumericKeypadPageId(int numRanges) {
	return numRanges > 0 ? PAGE_ID_NUMERIC_KEYPAD_WITH_RANGES : PAGE_ID_NUMERIC_KEYPAD;
}

// the keys max, min, def, +/- and the unit key for the limits of the options
static void chooseKeys(NumericKeypadOptions &options) {
	bool hasDefButton =
		options.option2Action == NUMERIC_KEYPAD_OPTION_ACTION_DEF ||
		options.option3Action == NUMERIC_KEYPAD_OPTION_ACTION_DEF;

	options.option1Action = NUMERIC_KEYPAD_OPTION_ACTION_NONE;
	options.option2Action = NUMERIC_KEYPAD_OPTION_ACTION_NONE;
	options.option3Action = NUMERIC_KEYPAD_OPTION_ACTION_NONE;

	if (!isnan(options.max)) {
		options.enableMaxButton();
		if (isinf(options.max)) {
			options.option1ButtonText = INFINITY_SYMBOL;
		}
	}
	if (isfinite(options.min)) {
		options.enableMinButton();
	}
	if (hasDefButton) {
		options.enableDefButton();
	}

	options.flags.signButtonEnabled = options.min < 0;

	// The third key is in the place of +/- if that one has nothing to do, otherwise
	// in the place of the unit key: the value is then entered in its own unit (s),
	// not in the one that fits the start value (ms).
	options.flags.unitChangeEnabled = options.option3Action == NUMERIC_KEYPAD_OPTION_ACTION_NONE || !options.flags.signButtonEnabled;
}

void DeviceNumericKeypad::init(
	AppContext *appContext,
	const char *label,
	const Value &value,
	const NumericKeypadOptions &options,
	void(*okFloat)(float),
	void(*okUint32)(uint32_t),
	void(*cancel)()
) {
	NumericKeypadOptions keypadOptions = options;
	chooseKeys(keypadOptions);
	NumericKeypad::init(appContext, label, value, keypadOptions, okFloat, okUint32, cancel);
}

void DeviceNumericKeypad::onLimitsChanged() {
	chooseKeys(m_options);
}

bool DeviceNumericKeypad::getText(char *text, size_t count) {
	if (m_state == START && m_editMode && !isRangeChanged() && isNumericKeypadPage(m_appContext->getActivePageId())) {
		edit_mode::getCurrentValue().toText(text, (int)count);
		return false;
	}
	return NumericKeypad::getText(text, count);
}

// The info text of the edited value for the keypads of the edit mode and of
// editValue (an edit_value field, started without a label), otherwise the label
// and the range of the keypad (e.g. ShowKeypad in a flow, DISP:INPUT?, a native
// action): never the value with the encoder focus, which this keypad doesn't edit.
void DeviceNumericKeypad::getInfoText(char *text, int count) {
	bool hasRanges = m_options.numRanges > 0;

	if (!hasRanges && (m_editMode || (!*m_label && edit_mode::isEditingValue()))) {
		edit_mode::getInfoText(text, count);
		return;
	}

	const char *name = m_label;
	NumericKeypadRange range;
	if (hasRanges) {
		if (m_options.range >= 0) {
			m_options.getRange(m_options.range, range);
		}
		name = range.info.isString() ? range.info.getString() : "";
	}

	stringCopy(text, count, name);

	if (!isnan(m_options.min) && !isnan(m_options.max)) {
		Value minValue = m_startValue.isFloat() ? Value(m_options.min, m_startValue.getUnit()) : Value((int)m_options.min);
		Value maxValue = m_startValue.isFloat() ? Value(m_options.max, m_startValue.getUnit()) : Value((int)m_options.max);
		edit_mode::appendRangeText(text, count, minValue, maxValue);
		if (!*name) {
			// only the range: without the space before it
			memmove(text, text + 1, strlen(text));
		}
	}
}

// "<message> <limit>", the limit in the type of the edited value
static Value makeRangeErrorMessage(const char *message, float limit, const Value &editedValue, const char *timeZoneLimit) {
	char limitText[64];
	if (editedValue.getType() == VALUE_TYPE_INT32) {
		snprintf(limitText, sizeof(limitText), "%d", int(limit));
	} else if (editedValue.getType() == VALUE_TYPE_TIME_ZONE) {
		stringCopy(limitText, sizeof(limitText), timeZoneLimit);
	} else {
		Value(limit, editedValue.getUnit()).toText(limitText, sizeof(limitText));
	}

	char text[128];
	snprintf(text, sizeof(text), "%s %s", message, limitText);
	return Value::makeStringRef(text, -1, 0x2f6b8d41);
}

static Value MakeLessThanMinMessageValue(float min, const Value &editedValue) {
	return makeRangeErrorMessage("Value is less than", min, editedValue, "-12:00");
}

static Value MakeGreaterThanMaxMessageValue(float max, const Value &editedValue) {
	return makeRangeErrorMessage("Value is greater than", max, editedValue, "+14:00");
}

void DeviceNumericKeypad::showLessThanMinErrorMessage() {
	showErrorMessage(MakeLessThanMinMessageValue(m_options.min, m_startValue));
}

void DeviceNumericKeypad::showGreaterThanMaxErrorMessage() {
	showErrorMessage(MakeGreaterThanMaxMessageValue(m_options.max, m_startValue));
}

void DeviceNumericKeypad::onEncoderClicked() {
	ok();
}

float DeviceNumericKeypad::getPrecision() {
	return m_options.encoderPrecision;
}

void DeviceNumericKeypad::onEncoder(int counter) {
	if (m_state == START) {
		if (isNumericKeypadPage(m_appContext->getActivePageId())) {
			return;
		}

		if (m_startValue.getType() == VALUE_TYPE_FLOAT) {
			float precision = getPrecision();
			float newValue = m_startValue.getFloat() + counter * precision;
			newValue = roundPrec(newValue, precision);
			newValue = clamp(newValue, m_options.min, m_options.max);
			m_startValue = Value(newValue, m_startValue.getUnit());
			return;
		} else if (m_startValue.getType() == VALUE_TYPE_INT32) {
			int newValue = m_startValue.getInt() + counter;

			if (newValue < (int)m_options.min) {
				newValue = (int)m_options.min;
			}

			if (newValue > (int)m_options.max) {
				newValue = (int)m_options.max;
			}

			m_startValue = Value(newValue);
			return;
		}
	}

	sound::playBeep();
}

////////////////////////////////////////////////////////////////////////////////

DeviceNumericKeypad *startNumericKeypad(
	AppContext *appContext,
	const char *label,
	const Value &value,
	NumericKeypadOptions &options,
	void(*okFloat)(float),
	void(*okUint32)(uint32_t),
	void(*cancel)()
) {
	DeviceNumericKeypad *numericKeypad = &g_numericKeypad;
#if OPTION_FRONT_PANEL_2D
	if (appContext == &g_frontPanelAppContext) {
		numericKeypad = &g_frontPanelNumericKeypad;
	}
#endif
	numericKeypad->init(appContext, label, value, options, okFloat, okUint32, cancel);
	numericKeypad->m_editMode = false;
	appContext->pushPage(options.numRanges > 0 ? getNumericKeypadPageId(options.numRanges) : options.pageId, PAGE_ANIMATION_FADE, numericKeypad);
	return numericKeypad;
}

DeviceNumericKeypad *startNumericKeypad(
	const char *label,
	const Value &value,
	NumericKeypadOptions &options,
	void(*okFloat)(float),
	void(*okUint32)(uint32_t),
	void(*cancel)()
) {
	return startNumericKeypad(&g_deviceAppContext, label, value, options, okFloat, okUint32, cancel);
}

void executeNumericKeypadOptionHook(int optionActionIndex) {
	auto numericKeypad = getActiveNumericKeypad();
	if (numericKeypad) {
		int optionAction = 
			optionActionIndex == 1 ? numericKeypad->m_options.option1Action :
			optionActionIndex == 2 ? numericKeypad->m_options.option2Action :
			optionActionIndex == 3 ? numericKeypad->m_options.option3Action :
			NUMERIC_KEYPAD_OPTION_ACTION_NONE;
		
		if (optionAction == NUMERIC_KEYPAD_OPTION_ACTION_MAX) {
			numericKeypad->setMaxValue();
		} else if (optionAction == NUMERIC_KEYPAD_OPTION_ACTION_MIN) {
			numericKeypad->setMinValue();
		} else if (optionAction == NUMERIC_KEYPAD_OPTION_ACTION_DEF) {
			numericKeypad->setDefValue();
		}
	}
}

Keypad *getActiveKeypad() {
#if OPTION_FRONT_PANEL_2D
    if (isFrontPanelNumericKeypadActive()) {
        return &g_frontPanelNumericKeypad;
    }
#endif

    if (getActivePageId() == PAGE_ID_KEYPAD) {
        return &g_keypad;
    }
    
    if (isNumericKeypadPage(getActivePageId())) {
        return &g_numericKeypad;
    }

    return 0;
}

NumericKeypad *getActiveNumericKeypad() {
#if OPTION_FRONT_PANEL_2D
    if (isFrontPanelNumericKeypadActive()) {
        return &g_frontPanelNumericKeypad;
    }
#endif

    if (isNumericKeypadPage(getActivePageId())) {
        // not getActivePage(): the edit mode opens the page without a page object
        return &g_numericKeypad;
    }

    return 0;
}

} // gui
} // eez
