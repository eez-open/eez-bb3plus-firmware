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
// The text fonts have no icons, the icons are in the icon fonts. An icon from
// an icon font lines up with the text of its text font: Icons_MiscMedium goes
// with Oswald17 and Icons_MiscLarge with Oswald24, they have the same height,
// ascent and descent as their text font. Icons_MiscSmall goes with Oswald14: it
// has the metrics of the Heydings icons, which are drawn on their own (the
// style font of the icon widgets), and its icons for the Oswald14 texts are
// moved up (glyph y) by the difference of the ascents, so they line up with
// Oswald14. The waveform icons have their own fonts, with the metrics of the
// text font: Icons_WaveformS goes with RobotoCondensed, Icons_WaveformM with
// Oswald14.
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

#define FONT_TAG_ICONS_MISC_SMALL "\uE000\x09"
#define FONT_TAG_ICONS_MISC_MEDIUM "\uE000\x0D"
#define FONT_TAG_ICONS_MISC_LARGE "\uE000\x0E"
#define FONT_TAG_ICONS_WAVEFORM_S "\uE000\x10"
#define FONT_TAG_ICONS_WAVEFORM_M "\uE000\x11"
