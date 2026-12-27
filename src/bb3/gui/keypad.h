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
namespace gui {

////////////////////////////////////////////////////////////////////////////////

void startTextKeypad(const char *label, const char *text, int minChars, int maxChars, bool isPassword, void(*ok)(char *), void(*cancel)(), void(*setDefault)() = nullptr);
void startTextKeypadWithReplacePage(const char *label, const char *text, int minChars, int maxChars, bool isPassword, void(*ok)(char *), void(*cancel)());

////////////////////////////////////////////////////////////////////////////////

class DeviceNumericKeypad : public NumericKeypad {
public:
	// The keys min, max (∞ if the value has no upper limit) and +/- are the same
	// on every keypad: they follow from options.min and options.max, whatever the
	// caller has enabled. The caller chooses only the key def (enableDefButton).
	void init(
		AppContext *appContext,
		const char *label,
		const Value &value,
		const NumericKeypadOptions &options,
		void(*okFloat)(float),
		void(*okUint32)(uint32_t),
		void(*cancel)()
	);

	void onEncoderClicked() override;
	void onEncoder(int counter) override;

	float getPrecision() override;

	// The text above the value: what the value is and its limits. With ranges the
	// label (keypad_label) is the title of the keypad instead of a part of it.
	void getInfoText(char *text, int count);

	// started by the edit mode (edit_mode_keypad::enter): the keypad shows the
	// edit value (it follows the encoder) and its info text
	bool m_editMode = false;

private:
	bool getText(char *text, size_t count) override;
	void onLimitsChanged() override;
	void showLessThanMinErrorMessage() override;
	void showGreaterThanMaxErrorMessage() override;
};

// The numeric keypad has a page without and a page with the keys of the ranges of
// the value (NumericKeypadOptions::numRanges).
bool isNumericKeypadPage(int pageId);
int getNumericKeypadPageId(int numRanges);

// opens options.pageId, or the page with the ranges if the options have them
DeviceNumericKeypad *startNumericKeypad(
	AppContext *appContext,
	const char *label,
	const Value &value,
	NumericKeypadOptions &options,
	void(*okFloat)(float),
	void(*okUint32)(uint32_t),
	void(*cancel)()
);

DeviceNumericKeypad *startNumericKeypad(
	const char *label,
	const Value &value,
	NumericKeypadOptions &options,
	void(*okFloat)(float),
	void(*okUint32)(uint32_t),
	void(*cancel)()
);

extern Keypad g_keypad;
extern DeviceNumericKeypad g_numericKeypad;

} // namespace gui
} // namespace eez
