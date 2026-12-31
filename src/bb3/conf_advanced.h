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

/** @file conf_advanced.h
@brief Advanced compile time configuration.
*/

#pragma once

#define Q(x) #x
#define QUOTE(x) Q(x)

/// BB3+ firmware version.
#define FIRMWARE_VERSION_STRING (QUOTE(FIRMWARE_VERSION_MAJOR) "." QUOTE(FIRMWARE_VERSION_MINOR))

/// Manufacturer description text used for *IDN?
#define IDN_MANUFACTURER "Envox"

/// Model description text used for *IDN?, and the name of the CPU
#if defined(EEZ_PLATFORM_SIMULATOR)
#define IDN_MODEL "EEZ BB3+ (Simulator)"
#define CPU_NAME "Simulator"
#else
#define IDN_MODEL "EEZ BB3+"
#define CPU_NAME "CM5"
#endif

/// SCPI TCP server port.
#define TCP_PORT 5025

/// Password minimum length in number characters.
#define PASSWORD_MIN_LENGTH 4

/// Password maximum length in number of characters.
#define PASSWORD_MAX_LENGTH 16

/// Temperature reading interval.
#define TEMP_SENSOR_READ_EVERY_MS 1000

/// The range of the OTP delay and level of the BB3+ temperature sensors
#define OTP_MIN_DELAY 0.0f
#define OTP_MAX_DELAY 300.0f
#define OTP_MIN_LEVEL 0.0f
#define OTP_MAX_LEVEL 100.0f

/// Number of profile storage locations
#define NUM_PROFILE_LOCATIONS 11

/// Profile name maximum length in number of characters.
#define PROFILE_NAME_MAX_LENGTH 32

/// Size in number characters of SCPI parser input buffer.
#define SCPI_PARSER_INPUT_BUFFER_LENGTH 5000

/// Size of SCPI parser error queue.
#define SCPI_PARSER_ERROR_QUEUE_SIZE 20

/// Text returned by the SYStem:CAPability command
#define STR_SYST_CAP "DCPSUPPLY WITH (MEASURE|MULTIPLE|TRIGGER)"

/// Minimal temperature (in oC) for sensor to be declared as valid.
#define TEMP_SENSOR_MIN_VALID_TEMPERATURE 1
#define TEMP_SENSOR_MAX_VALID_TEMPERATURE 125

/// Max. allowed temperature (in oC) of a power channel: if it stays above for
/// more than CH_OTP_POWER_DOWN_DELAY seconds, the power is turned off
/// (power_channels.cpp).
#define CH_OTP_POWER_DOWN_TEMP 75

/// See CH_OTP_POWER_DOWN_TEMP.
#define CH_OTP_POWER_DOWN_DELAY 30

/// The fan in the Auto mode (fan.cpp): a temperature curve per source. Below
/// START the source doesn't need the fan, from START to FULL its level goes
/// from FAN_MIN_LEVEL to 100 %. The fan level is the highest of the sources.
#define FAN_CH_TEMP_START 45     // the power channels (the modules measure them)
#define FAN_CH_TEMP_FULL 70
#define FAN_SYSMCU_TEMP_START 50 // the mainboard
#define FAN_SYSMCU_TEMP_FULL 70
#define FAN_CM5_TEMP_START 65    // the CPU
#define FAN_CM5_TEMP_FULL 80
/// The fan stops when all sources are this much below their START.
#define FAN_TEMP_HYSTERESIS 3
/// The lowest level (in %) at which the fan runs in the Auto mode.
#define FAN_MIN_LEVEL 20
/// How fast the level changes in the Auto mode (in % per second).
#define FAN_LEVEL_RAMP_UP 10
#define FAN_LEVEL_RAMP_DOWN 2
/// The default level of the Manual mode (in %).
#define FAN_DEFAULT_MANUAL_LEVEL 50
/// While a current range of a power channel that goes up to this current (in A) or
/// more is calibrated, the fan runs at FAN_CALIBRATION_LEVEL (in %) in both modes:
/// the 5 A range of the DCP405+, not its 50 mA range.
#define FAN_CALIBRATION_CURRENT 1.0f
#define FAN_CALIBRATION_LEVEL 100
/// The fan test at boot: the fan runs at this level for this long, it fails
/// if it doesn't turn (SYSMCU waits 4 s for the spin up).
#define FAN_TEST_LEVEL 30
#define FAN_TEST_DURATION_MS 6000
/// A stalled fan is reported after this time.
#define FAN_FAILED_DELAY_MS 3000

/// Interval (in minutes) at which the on-time counters are saved (persist_conf,
/// /config.txt). They are also saved at shutdown.
#define WRITE_ONTIME_INTERVAL 10

/// Enable transition to the Main page after period of inactivity.
#define GUI_BACK_TO_MAIN_ENABLED 0

/// Inactivity period duration in seconds before transition to the Main page.
#define GUI_BACK_TO_MAIN_DELAY 10

#define DEFAULT_ETHERNET_HOST_NAME "EEZ-BB3"
#define ETHERNET_HOST_NAME_SIZE 63

#define MAX_LIST_LENGTH 256

#define MAX_LIST_COUNT 65535

#define LISTS_DIR (PATH_SEPARATOR "Lists")
#define PROFILES_DIR (PATH_SEPARATOR "Profiles")
#define RECORDINGS_DIR (PATH_SEPARATOR "Recordings")
#define SCREENSHOTS_DIR (PATH_SEPARATOR "Screenshots")
#define SCRIPTS_DIR (PATH_SEPARATOR "Scripts")
#define UPDATES_DIR (PATH_SEPARATOR "Updates")
#define LOGS_DIR (PATH_SEPARATOR "Logs")
#define DEBUG_LOGS_DIR (PATH_SEPARATOR "Debug")
#define MAX_PATH_LENGTH 255
#define CSV_SEPARATOR ','
#define LIST_CSV_FILE_NO_VALUE_CHAR '='

/// Changed but not confirmed value will be reset to current one
/// after this timeout in seconds.
/// See https://github.com/eez-open/psu-firmware/issues/84
#define ENCODER_CHANGE_TIMEOUT 15

// percent, SYSMCU keeps a minimum backlight at 0 (backlight.h of
// eez-bb3plus-sysmcu-firmware/src)
#define DISPLAY_BRIGHTNESS_MIN 0
#define DISPLAY_BRIGHTNESS_MAX 100
#define DISPLAY_BRIGHTNESS_DEFAULT 80

/// Width of the trigger output pulse, in milliseconds.
#define CONF_TOUTPUT_PULSE_WIDTH_MS 100

// Default duration of all animations in seconds
#define CONF_DEFAULT_ANIMATIONS_DURATION 0.15f

