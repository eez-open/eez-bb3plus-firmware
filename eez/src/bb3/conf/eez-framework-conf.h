/*
 * EEZ Modular Firmware
 * Copyright (C) 2021-present, Envox d.o.o.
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

#pragma once

#include <stdint.h>

#if defined(EEZ_PLATFORM_STM32)
static const uint32_t DISPLAY_WIDTH = 800;
static const uint32_t DISPLAY_HEIGHT = 480;

// RGB888
#define DISPLAY_BPP 16

#define CONF_MEMORY_BEGIN (0x90000000 + 4 * 1024*1024) // 4 MB is for the EXTRAM variables
#define CONF_MEMORY_SIZE ((32 - 4) * 1024 * 1024)
#define EEZ_PLATFORM_STM32H7R7xx

#define CONF_MAX_DECOMPRESSED_ASSETS_SIZE 8 * 1024 * 1024

#endif

#if defined(EEZ_PLATFORM_SIMULATOR)
static const uint32_t DISPLAY_WIDTH = 1840;
static const uint32_t DISPLAY_HEIGHT = 862;

// RGBA8888
#define DISPLAY_BPP 32

#define CONF_MEMORY_SIZE 128 * 1024 * 1024
#define CONF_MAX_DECOMPRESSED_ASSETS_SIZE  16 * 1024 * 1024

static const char *TITLE = "BB3+ Simulator";
static const char *ICON = "eez.png";
#endif

#if defined(EEZ_PLATFORM_CM5_RASPI)
static const uint32_t DISPLAY_WIDTH = 800;
static const uint32_t DISPLAY_HEIGHT = 480;

// RGB888
#define DISPLAY_BPP 32

#define CONF_MEMORY_SIZE 128 * 1024 * 1024
#define CONF_MAX_DECOMPRESSED_ASSETS_SIZE  16 * 1024 * 1024

static const char *TITLE = "BB3+";
static const char *ICON = "eez.png";
#endif

#define MAX_NUM_OF_Y_AXES 18
#define MAX_NUM_OF_Y_VALUES MAX_NUM_OF_Y_AXES

#define OPTION_KEYBOARD 1
#define OPTION_MOUSE 1

#define CUSTOM_VALUE_TYPES \
    VALUE_TYPE(PASSWORD) \
    VALUE_TYPE(PERCENTAGE) \
    VALUE_TYPE(SIZE) \
    VALUE_TYPE(LESS_THEN_MIN_FLOAT) \
    VALUE_TYPE(GREATER_THEN_MAX_FLOAT) \
    VALUE_TYPE(LESS_THEN_MIN_INT) \
    VALUE_TYPE(LESS_THEN_MIN_TIME_ZONE) \
    VALUE_TYPE(GREATER_THEN_MAX_INT) \
    VALUE_TYPE(GREATER_THEN_MAX_TIME_ZONE) \
    VALUE_TYPE(LOG_EVENT) \
    VALUE_TYPE(LOG_EVENT_MESSAGE) \
    VALUE_TYPE(ON_TIME_COUNTER) \
    VALUE_TYPE(DATE_DMY) \
    VALUE_TYPE(DATE_MDY) \
    VALUE_TYPE(YEAR) \
    VALUE_TYPE(MONTH) \
    VALUE_TYPE(DAY) \
    VALUE_TYPE(TIME) \
    VALUE_TYPE(TIME12) \
    VALUE_TYPE(HOUR) \
    VALUE_TYPE(MINUTE) \
    VALUE_TYPE(SECOND) \
    VALUE_TYPE(USER_PROFILE_LABEL) \
    VALUE_TYPE(USER_PROFILE_REMARK) \
    VALUE_TYPE(EDIT_INFO) \
    VALUE_TYPE(MAC_ADDRESS) \
    VALUE_TYPE(PORT) \
    VALUE_TYPE(TEXT_MESSAGE) \
    VALUE_TYPE(STEP_VALUES) \
    VALUE_TYPE(FLOAT_LIST) \
    VALUE_TYPE(CHANNEL_SHORT_TITLE_WITHOUT_TRACKING_ICON) \
    VALUE_TYPE(CHANNEL_ID) \
    VALUE_TYPE(DLOG_VALUE_LABEL) \
    VALUE_TYPE(DLOG_CURRENT_TIME) \
    VALUE_TYPE(FILE_LENGTH) \
    VALUE_TYPE(FILE_DATE_TIME) \
    VALUE_TYPE(FIRMWARE_VERSION) \
    VALUE_TYPE(SLOT_INDEX) \
    VALUE_TYPE(SLOT_INFO) \
    VALUE_TYPE(SLOT_INFO_WITH_FW_VER) \
    VALUE_TYPE(SLOT_TITLE_DEF) \
    VALUE_TYPE(SLOT_TITLE_MAX) \
    VALUE_TYPE(SLOT_TITLE_SETTINGS) \
    VALUE_TYPE(SLOT_SHORT_TITLE) \
    VALUE_TYPE(MASTER_INFO) \
    VALUE_TYPE(MASTER_INFO_WITH_FW_VER) \
    VALUE_TYPE(TEST_RESULT) \
    VALUE_TYPE(SCPI_ERROR) \
    VALUE_TYPE(STORAGE_INFO) \
    VALUE_TYPE(FOLDER_INFO) \
    VALUE_TYPE(MODULE_SERIAL_INFO) \
    VALUE_TYPE(NUM_SELECTED) \
	VALUE_TYPE(CURRENT_DIRECTORY_TITLE) \
	VALUE_TYPE(AUTO_START_SCRIPT_CONFIRMATION_MESSAGE) \

#define DISPLAY_BACKGROUND_LUMINOSITY_STEP_MIN 0
#define DISPLAY_BACKGROUND_LUMINOSITY_STEP_MAX 20
#define DISPLAY_BACKGROUND_LUMINOSITY_STEP_DEFAULT 10

#define UTF8_SUPPORT 1

#if defined(EEZ_PLATFORM_STM32)
static const uint32_t GUI_STATE_BUFFER_SIZE = 64 * 1024;
#endif
#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)
static const uint32_t GUI_STATE_BUFFER_SIZE = 128 * 1024;
#endif

#define OPTION_KEYPAD 1

#define OPTION_TOUCH_CALIBRATION 0
#define SKIP_TOUCH_CALIBRATION

#define EEZ_CUSTOM_TOUCH_MEASURE_CALLBACK
//#define CONF_FAST_ROUND_RECT

#define SHADOW_GLYPH_TOP_PX 15
#define SHADOW_GLYPH_RIGHT_PX 25
#define SHADOW_GLYPH_BOTTOM_PX 25
#define SHADOW_GLYPH_LEFT_PX 15

#define SHADOW_GLYPH_WIDTH_PX 40
#define SHADOW_GLYPH_HEIGHT_PX 40

#define EEZ_OPTION_GUI 1
#define OPTION_SCPI 1
// #define HAVE_STRTOLL
// #define HAVE_STDBOOL
#ifndef SCPI_USER_CONFIG
#define SCPI_USER_CONFIG 1
#endif

#define OPTION_DISPLAY 1
#define OPTION_FAN 1
#define OPTION_AUX_TEMP_SENSOR 0
#define OPTION_EXT_RTC 1
#define OPTION_ENCODER 1
#define OPTION_EXT_EEPROM 1
#define OPTION_SDRAM 1
#ifdef EEZ_PLATFORM_STM32
#define OPTION_ETHERNET 0
#else
#define OPTION_ETHERNET 1
#endif
#define EEZ_BP3C_REVISION_R3B1 1

#define OPTION_SD_CARD 1

#if EEZ_PLATFORM_STM32
#define EEPROM_I2C_HANDLE hi2c2
#define EXTRAM_DATA __attribute__((section(".extram_data")))
#else
#define EXTRAM_DATA
#endif

// #define GUI_CALC_FPS
// #define NUM_FPS_VALUES 100
#define EEZ_STYLE_ID_FPS_GRAPH 52

#if EEZ_PLATFORM_STM32
#define EEZ_NEMA_GFX
#endif

#define MIN_TOUCH_DETECTION_SIZE 60