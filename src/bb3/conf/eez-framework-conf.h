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

#include <stdint.h>

#if defined(EEZ_PLATFORM_SIMULATOR)
static const uint32_t DISPLAY_WIDTH = 1840;
static const uint32_t DISPLAY_HEIGHT = 862;

// RGBA8888
#define DISPLAY_BPP 32

static const char *TITLE = "BB3+ Simulator";
static const char *ICON = "eez.png";
#endif

#if defined(EEZ_PLATFORM_CM5_RASPI)
static const uint32_t DISPLAY_WIDTH = 800;
static const uint32_t DISPLAY_HEIGHT = 480;

// RGBA8888
#define DISPLAY_BPP 32

static const char *TITLE = "BB3+";
static const char *ICON = "eez.png";
#endif

#define MAX_NUM_OF_Y_AXES 18
#define MAX_NUM_OF_Y_VALUES MAX_NUM_OF_Y_AXES

#define OPTION_KEYBOARD 1

#define DISPLAY_BACKGROUND_LUMINOSITY_STEP_MIN 0
#define DISPLAY_BACKGROUND_LUMINOSITY_STEP_MAX 20
#define DISPLAY_BACKGROUND_LUMINOSITY_STEP_DEFAULT 10

#define UTF8_SUPPORT 1

// fonts drawn from font files at runtime (FreeType, HarfBuzz)
#define EEZ_OPTION_GUI_VECTOR_FONTS 1

static const uint32_t GUI_STATE_BUFFER_SIZE = 128 * 1024;

#define OPTION_KEYPAD 1

#define OPTION_TOUCH_CALIBRATION 0
#define SKIP_TOUCH_CALIBRATION

#define EEZ_CUSTOM_TOUCH_MEASURE_CALLBACK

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

#define OPTION_FAN 1
#define OPTION_AUX_TEMP_SENSOR 0
#define OPTION_ENCODER 1

// #define GUI_CALC_FPS
// #define NUM_FPS_VALUES 100
#define EEZ_STYLE_ID_FPS_GRAPH 52

#define MIN_TOUCH_DETECTION_SIZE 60

// values on the expression evaluation stack (eez/flow/expression.h), the
// properties of nested user widgets are evaluated on the same stack
#define EEZ_FLOW_EVAL_STACK_SIZE 64
