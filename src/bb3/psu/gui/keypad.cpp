/* / mcu / sound.h
 * EEZ Modular Firmware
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

#include <eez/core/sound.h>

#include <eez/gui/keypad.h>
#include <eez/gui/widgets/display_data.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/gui/psu.h>
#include <bb3/psu/gui/edit_mode.h>
#include <bb3/psu/gui/keypad.h>

#if defined(EEZ_PLATFORM_SIMULATOR)
#include <bb3/platform/simulator/front_panel.h>
#endif

#include <bb3/gui/document.h>

namespace eez {
namespace psu {
namespace gui {

Keypad g_keypad;
NumericKeypad g_numericKeypad;

void startTextKeypad(const char *label, const char *text, int minChars_, int maxChars_, bool isPassword_, void(*ok)(char *), void(*cancel)(), void(*setDefault)()) {
	g_keypad.start(&g_psuAppContext, label, text, minChars_, maxChars_, isPassword_, ok, cancel, setDefault);
	g_psuAppContext.pushPage(PAGE_ID_KEYPAD, &g_keypad);
}

void startTextKeypadWithReplacePage(const char *label, const char *text, int minChars_, int maxChars_, bool isPassword_, void(*ok)(char *), void(*cancel)()) {
	g_keypad.start(&g_psuAppContext, label, text, minChars_, maxChars_, isPassword_, ok, cancel, nullptr);
	g_psuAppContext.replacePage(PAGE_ID_KEYPAD, &g_keypad);
}

////////////////////////////////////////////////////////////////////////////////

bool NumericKeypad::getText(char *text, size_t count) {
	if (m_state == START && m_editMode && m_appContext->getActivePageId() == PAGE_ID_NUMERIC_KEYPAD) {
		edit_mode::getCurrentValue().toText(text, (int)count);
		return false;
	}
	return eez::gui::NumericKeypad::getText(text, count);
}

// The label and the range of a keypad started with a label (e.g. ShowKeypad in
// a flow, DISP:INPUT?), otherwise the info text of the edited value.
void NumericKeypad::getInfoText(char *text, int count) {
	if (m_editMode || !*m_label) {
		edit_mode::getInfoText(text, count);
		return;
	}

	stringCopy(text, count, m_label);

	if (!isnan(m_options.min) && !isnan(m_options.max)) {
		Value minValue = m_startValue.isFloat() ? MakeValue(m_options.min, m_startValue.getUnit()) : Value((int)m_options.min);
		Value maxValue = m_startValue.isFloat() ? MakeValue(m_options.max, m_startValue.getUnit()) : Value((int)m_options.max);
		stringAppendString(text, count, " [");
		minValue.toText(text + strlen(text), count - (int)strlen(text));
		stringAppendString(text, count, " - ");
		maxValue.toText(text + strlen(text), count - (int)strlen(text));
		stringAppendString(text, count, "]");
	}
}

void NumericKeypad::showLessThanMinErrorMessage() {
	psuErrorMessage(0, MakeLessThenMinMessageValue(m_options.min, m_startValue));
}

void NumericKeypad::showGreaterThanMaxErrorMessage() {
	psuErrorMessage(0, MakeGreaterThenMaxMessageValue(m_options.max, m_startValue));
}

#if OPTION_ENCODER

void NumericKeypad::onEncoderClicked() {
	ok();
}

float NumericKeypad::getPrecision() {
	return m_options.encoderPrecision;
}

void NumericKeypad::onEncoder(int counter) {
	if (m_state == START) {
		if (m_appContext->getActivePageId() == PAGE_ID_NUMERIC_KEYPAD) {
			return;
		}

		if (m_startValue.getType() == VALUE_TYPE_FLOAT) {
			float precision = getPrecision();
			float newValue = m_startValue.getFloat() + counter * precision;
			newValue = roundPrec(newValue, precision);
			newValue = clamp(newValue, m_options.min, m_options.max);
			m_startValue = MakeValue(newValue, m_startValue.getUnit());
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

#endif

////////////////////////////////////////////////////////////////////////////////

NumericKeypad *startNumericKeypad(
	AppContext *appContext,
	const char *label,
	const Value &value,
	NumericKeypadOptions &options,
	void(*okFloat)(float),
	void(*okUint32)(uint32_t),
	void(*cancel)()
) {
	g_numericKeypad.init(appContext, label, value, options, okFloat, okUint32, cancel);
	g_numericKeypad.m_editMode = false;
	appContext->pushPage(options.pageId, &g_numericKeypad);
	return &g_numericKeypad;
}

NumericKeypad *startNumericKeypad(
	const char *label,
	const Value &value,
	NumericKeypadOptions &options,
	void(*okFloat)(float),
	void(*okUint32)(uint32_t),
	void(*cancel)()
) {
	return startNumericKeypad(&g_psuAppContext, label, value, options, okFloat, okUint32, cancel);
}

} // namespace gui
} // namespace psu
} // namespace eez

namespace eez {
namespace gui {

using namespace eez::psu;
using namespace eez::psu::gui;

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
		} else if (optionAction == NUMERIC_KEYPAD_OPTION_ACTION_SET_TO_INFINITY_VALUE) {
			edit_mode::onSetInfinityValue();
		}
	}
}

Keypad *getActiveKeypad() {
    if (getActivePageId() == PAGE_ID_KEYPAD) {
        return &g_keypad;
    }
    
    if (getActivePageId() == PAGE_ID_NUMERIC_KEYPAD) {
        return &g_numericKeypad;
    }

    return 0;
}

NumericKeypad *getActiveNumericKeypad() {
    if (getActivePageId() == PAGE_ID_NUMERIC_KEYPAD) {
        return (NumericKeypad *)getActivePage();
    }
    
#if defined(EEZ_PLATFORM_SIMULATOR)
    if (g_frontPanelAppContext.getActivePageId() == PAGE_ID_FRONT_PANEL_NUMERIC_KEYPAD) {
        return (NumericKeypad *)g_frontPanelAppContext.getActivePage();
    }
#endif

  
    return 0;
}

} // gui
} // eez

#endif
