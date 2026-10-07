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

// Font tags for icons in C strings.
//
// The text fonts have no icons, the icons are in the icon fonts. Native strings
// use these icon fonts: Icons_MiscSmall (the event types, the sort orders of
// the file manager, the zoom of the calibration chart), Icons_MiscMedium (the
// warning of the calibration page) and the waveform icons, Icons_WaveformS
// with the small text fonts and Icons_WaveformM with the others (the waveform
// labels of the function generator). The line icons of the pages are in
// Icons_Ui24 and Icons_Ui32.
//
// In the project a text gets an icon with
// <font name='Icons_MiscSmall'>\u00cd</font>. Studio replaces the tag with
// FONT_START_CHAR (U+E000) and the font id as one character, and </font> with
// FONT_END_CHAR (U+E001), back to the font of the style (see FONT_START_CHAR in
// eez-framework display.cpp). A C string uses the same characters:
//
//     FONT_TAG_ICONS_MISC_SMALL "\u00cd" FONT_TAG_END " Scripting"
//
// gui/gui-defs.cpp checks the font ids against FONT_ID_... in document.h.

#define FONT_TAG_END "\uE001"

#define FONT_TAG_ICONS_MISC_SMALL "\uE000\x04"
#define FONT_TAG_ICONS_MISC_MEDIUM "\uE000\x05"
#define FONT_TAG_ICONS_MISC_LARGE "\uE000\x06"
#define FONT_TAG_ICONS_WAVEFORM_S "\uE000\x08"
#define FONT_TAG_ICONS_WAVEFORM_M "\uE000\x09"
