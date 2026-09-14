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

#define CPU_NAME "CM5"

/// SCPI TCP server port.
#define TCP_PORT 5025

/// Password minimum length in number characters.
#define PASSWORD_MIN_LENGTH 4

/// Password maximum length in number of characters.
#define PASSWORD_MAX_LENGTH 16

/// Temperature reading interval.
#define TEMP_SENSOR_READ_EVERY_MS 1000

/// Minimum OTP delay
#define OTP_AUX_MIN_DELAY 0.0f

/// Maximum OTP delay
#define OTP_AUX_MAX_DELAY 300.0f

/// Minimum OTP level
#define OTP_AUX_MIN_LEVEL 0.0f

/// Maximum OTP level
#define OTP_AUX_MAX_LEVEL 100.0f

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

/// PWM value for max. fan speed
#define FAN_MAX_PWM 255

/// See CH_OTP_POWER_DOWN_TEMP.
#define CH_OTP_POWER_DOWN_DELAY 30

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

#define DISPLAY_BRIGHTNESS_MIN 1
#define DISPLAY_BRIGHTNESS_MAX 20
#define DISPLAY_BRIGHTNESS_DEFAULT 15

/// Width of the trigger output pulse, in milliseconds.
#define CONF_TOUTPUT_PULSE_WIDTH_MS 100

#define CONF_DEFAULT_NTP_SERVER "europe.pool.ntp.org"

// Default duration of all animations in seconds
#define CONF_DEFAULT_ANIMATIONS_DURATION 0.15f

