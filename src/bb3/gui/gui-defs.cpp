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

#include <eez/gui/gui.h>

#include <bb3/gui/document.h>
#include <bb3/gui/icon_fonts.h>

namespace eez {
namespace gui {

// the font id after FONT_START_CHAR (3 bytes in UTF-8)
static_assert(FONT_TAG_ICONS_MISC_SMALL[3] == FONT_ID_ICONS_MISC_SMALL, "font id in FONT_TAG_ICONS_MISC_SMALL");
static_assert(FONT_TAG_ICONS_MISC_MEDIUM[3] == FONT_ID_ICONS_MISC_MEDIUM, "font id in FONT_TAG_ICONS_MISC_MEDIUM");
static_assert(FONT_TAG_ICONS_MISC_LARGE[3] == FONT_ID_ICONS_MISC_LARGE, "font id in FONT_TAG_ICONS_MISC_LARGE");
static_assert(FONT_TAG_ICONS_WAVEFORM_S[3] == FONT_ID_ICONS_WAVEFORM_S, "font id in FONT_TAG_ICONS_WAVEFORM_S");
static_assert(FONT_TAG_ICONS_WAVEFORM_M[3] == FONT_ID_ICONS_WAVEFORM_M, "font id in FONT_TAG_ICONS_WAVEFORM_M");

const uint8_t *eezAssets = assets;
const uint32_t eezAssetsSize = sizeof(assets);

const int EEZ_DATA_ID_KEYPAD_EDIT_UNIT = DATA_ID_KEYPAD_EDIT_UNIT;
const int EEZ_DATA_ID_KEYPAD_TEXT = DATA_ID_KEYPAD_TEXT;
const int EEZ_DATA_ID_ALERT_MESSAGE = DATA_ID_ALERT_MESSAGE;

const int EEZ_ACTION_ID_DRAG_OVERLAY = ACTION_ID_DRAG_OVERLAY;
const int EEZ_ACTION_ID_EDIT = ACTION_ID_EDIT;
const int EEZ_ACTION_ID_SCROLL = ACTION_ID_SCROLL;

const int EEZ_PAGE_ID_ASYNC_OPERATION_IN_PROGRESS = PAGE_ID_ASYNC_OPERATION_IN_PROGRESS;
const int EEZ_PAGE_ID_NUMERIC_KEYPAD = PAGE_ID_NUMERIC_KEYPAD;

const int EEZ_STYLE_ID_DEFAULT = STYLE_ID_DEFAULT;
const int EEZ_STYLE_ID_INFO_ALERT = STYLE_ID_INFO_ALERT;
const int EEZ_STYLE_ID_INFO_ALERT_BUTTON = STYLE_ID_ERROR_ALERT_BUTTON;
const int EEZ_STYLE_ID_ERROR_ALERT = STYLE_ID_ERROR_ALERT;
const int EEZ_STYLE_ID_ERROR_ALERT_BUTTON = STYLE_ID_ERROR_ALERT_BUTTON;
const int EEZ_STYLE_ID_SELECT_ENUM_ITEM_POPUP_CONTAINER_S = STYLE_ID_SELECT_ENUM_ITEM_POPUP_CONTAINER_S;
const int EEZ_STYLE_ID_SELECT_ENUM_ITEM_POPUP_CONTAINER = STYLE_ID_SELECT_ENUM_ITEM_POPUP_CONTAINER;
const int EEZ_STYLE_ID_SELECT_ENUM_ITEM_POPUP_ITEM_S = STYLE_ID_SELECT_ENUM_ITEM_POPUP_ITEM_S;
const int EEZ_STYLE_ID_SELECT_ENUM_ITEM_POPUP_ITEM = STYLE_ID_SELECT_ENUM_ITEM_POPUP_ITEM;
const int EEZ_STYLE_ID_SELECT_ENUM_ITEM_POPUP_DISABLED_ITEM_S = STYLE_ID_SELECT_ENUM_ITEM_POPUP_DISABLED_ITEM_S;
const int EEZ_STYLE_ID_SELECT_ENUM_ITEM_POPUP_DISABLED_ITEM = STYLE_ID_SELECT_ENUM_ITEM_POPUP_DISABLED_ITEM;
const int EEZ_STYLE_ID_MENU_WITH_BUTTONS_CONTAINER = STYLE_ID_MENU_WITH_BUTTONS_CONTAINER;
const int EEZ_STYLE_ID_MENU_WITH_BUTTONS_MESSAGE = STYLE_ID_MENU_WITH_BUTTONS_MESSAGE;
const int EEZ_STYLE_ID_MENU_WITH_BUTTONS_BUTTON = STYLE_ID_MENU_WITH_BUTTONS_BUTTON;
#if defined(GUI_CALC_FPS)
const int EEZ_STYLE_ID_FPS_GRAPH = STYLE_ID_FPS_GRAPH;
#endif

const int EEZ_THEME_ID_LEGACY = THEME_ID_LEGACY;
const int EEZ_THEME_ID_DEFAULT = THEME_ID_DEFAULT;
const int EEZ_COLOR_ID_BOOKMARK = COLOR_ID_BOOKMARK;
const int EEZ_COLOR_ID_BACKDROP = COLOR_ID_BACKDROP;
const int EEZ_FONT_ID_SHADOW = FONT_ID_NONE;

} // gui
} // eez