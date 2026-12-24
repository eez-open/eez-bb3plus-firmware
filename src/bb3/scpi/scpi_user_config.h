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

#ifdef __cplusplus
extern "C" {
#endif

#define USE_UNITS_PARTICLES 0
#define USE_UNITS_ANGLE 0
#define USE_UNITS_ELECTRIC_CHARGE_CONDUCTANCE 0
#define USE_UNITS_ENERGY_FORCE_MASS 0
#define USE_UNITS_DISTANCE 0
#define USE_UNITS_LIGHT 0
#define USE_UNITS_MAGNETIC 0
#define USE_UNITS_RATIO 0

#define USE_UNITS_ELECTRIC 1
#define USE_UNITS_FREQUENCY 1
#define USE_UNITS_POWER 1
#define USE_UNITS_TEMPERATURE 1
#define USE_UNITS_TIME 1

#define USE_COMMAND_TAGS 1

#ifdef HAVE_STDBOOL
#undef HAVE_STDBOOL
#endif
#define HAVE_STDBOOL 1

#define USE_FULL_ERROR_LIST 0
#define USE_USER_ERROR_LIST 1

// The SCPI errors of BB3+. The modules return some of them as numbers, these
// have to stay even if BB3+ doesn't use them: 100, 101, 104, 107 - 111, 150 -
// 152, 201, 202, 304, 308, 312, -213, -230, -260 and 510 (the BB3 codes in bb3-module.h,
// CH_ERROR_... in DCP405+).
//
// An error of a channel (fault detected, external voltage detected, ...) has
// one code for all the channels. BB3+ adds the channel as device-dependent
// information after a semicolon: -260,"Fault detected;(@101)" (see
// scpi::isChannelError and scpi::pushError).

// clang-format off
#define LIST_OF_USER_ERRORS \
    X(SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE,                  -114, "Header suffix out of range")                   \
    X(SCPI_ERROR_CHARACTER_DATA_TOO_LONG,                   -144, "Character data too long")                      \
    X(SCPI_ERROR_INVALID_BLOCK_DATA,                        -161, "Invalid block data")                           \
    X(SCPI_ERROR_TRIGGER_IGNORED,                           -211, "Trigger ignored")                              \
    X(SCPI_ERROR_INIT_IGNORED,                              -213, "Init ignored")                                 \
    X(SCPI_ERROR_SETTINGS_CONFLICT,                         -221, "Settings conflict")                            \
    X(SCPI_ERROR_DATA_OUT_OF_RANGE,                         -222, "Data out of range")                            \
    X(SCPI_ERROR_TOO_MUCH_DATA,                             -223, "Too much data")                                \
    X(SCPI_ERROR_OUT_OF_MEMORY_FOR_REQ_OP,                  -225, "Out of memory")                                \
    X(SCPI_ERROR_DATA_CORRUPT,                              -230, "Data corrupt or stale")                        \
    X(SCPI_ERROR_HARDWARE_ERROR,                            -240, "Hardware error")                               \
    X(SCPI_ERROR_COMMAND_PROTECTED,                         -203, "Command protected")                            \
    X(SCPI_ERROR_HARDWARE_MISSING,                          -241, "Hardware missing")                             \
    X(SCPI_ERROR_MASS_STORAGE_ERROR,                        -250, "Mass storage error")                           \
    X(SCPI_ERROR_MISSING_MASS_MEDIA,                        -252, "Missing media")                                \
    X(SCPI_ERROR_MEDIA_FULL,                                -254, "Media full")                                   \
    X(SCPI_ERROR_FILE_NAME_NOT_FOUND,                       -256, "File name not found")                          \
    X(SCPI_ERROR_FILE_NAME_ERROR,                           -257, "File name error")                              \
    X(SCPI_ERROR_MEDIA_PROTECTED,                           -258, "Media protected")                              \
    X(SCPI_ERROR_FILE_TRANSFER_ABORTED,                     -259, "File transfer aborted")                        \
    X(SCPI_ERROR_FAULT_DETECTED,                            -260, "Fault detected")                               \
    X(SCPI_ERROR_OUTPUT_FAULT_DETECTED,                     -270, "Output fault detected")                        \
    X(SCPI_ERROR_OUT_OF_DEVICE_MEMORY,                      -321, "Out of memory")                                \
    X(SCPI_ERROR_SELF_TEST_FAILED,                          -330, "Self-test failed")                             \
    X(SCPI_ERROR_TIME_OUT,                                  -365, "Time out error")                               \
    X(SCPI_ERROR_CHANNEL_NOT_FOUND,                          100, "Channel not found")                            \
    X(SCPI_ERROR_CALIBRATION_STATE_IS_OFF,                   101, "Calibration state is off")                     \
    X(SCPI_ERROR_INVALID_PASSWORD,                           102, "Invalid password")                             \
    X(SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS,       104, "Bad sequence of calibration commands")         \
    X(SCPI_ERROR_PASSWORD_TOO_LONG,                          105, "Password too long")                            \
    X(SCPI_ERROR_PASSWORD_TOO_SHORT,                         106, "Password too short")                           \
    X(SCPI_ERROR_CAL_VALUE_OUT_OF_RANGE,                     107, "Cal value out of range")                       \
    X(SCPI_ERROR_CAL_OUTPUT_DISABLED,                        108, "Cal output disabled")                          \
    X(SCPI_ERROR_INVALID_CAL_DATA,                           109, "Invalid cal data")                             \
    X(SCPI_ERROR_CAL_PARAMS_MISSING,                         110, "Cal params missing or corrupted")              \
    X(SCPI_ERROR_TOO_FEW_CAL_POINTS,                         111, "Too few calibration points")                   \
    X(SCPI_ERROR_POWER_LIMIT_EXCEEDED,                       150, "Power limit exceeded")                         \
    X(SCPI_ERROR_VOLTAGE_LIMIT_EXCEEDED,                     151, "Voltage limit exceeded")                       \
    X(SCPI_ERROR_CURRENT_LIMIT_EXCEEDED,                     152, "Current limit exceeded")                       \
    X(SCPI_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION,  201, "Cannot execute before clearing protection")    \
    X(SCPI_ERROR_CANNOT_INIT_TRIGGER_WHILE_RPROG_IS_ENABLED, 202, "Cannot init trigger while Rprog is enabled")   \
    X(SCPI_ERROR_IOEXP_TEST_FAILED,                          210, "IOEXP test failed")                            \
    X(SCPI_ERROR_ADC_TEST_FAILED,                            220, "ADC test failed")                              \
    X(SCPI_ERROR_DAC_TEST_FAILED,                            230, "DAC test failed")                              \
    X(SCPI_ERROR_ETHERNET_TEST_FAILED,                       260, "Ethernet test failed")                         \
    X(SCPI_ERROR_INCOMPATIBLE_TRANSIENT_MODES,               304, "Incompatible transient modes")                 \
    X(SCPI_ERROR_TOO_MANY_LIST_POINTS,                       306, "Too many list points")                         \
    X(SCPI_ERROR_LIST_LENGTHS_NOT_EQUIVALENT,                307, "List lengths are not equivalent")              \
    X(SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER,            308, "Cannot be changed while transient trigger is initiated") \
    X(SCPI_ERROR_CANNOT_INITIATE_WHILE_IN_FIXED_MODE,        309, "Cannot initiate while in fixed mode")          \
    X(SCPI_ERROR_FILE_NOT_FOUND,                             310, "File not found")                               \
    X(SCPI_ERROR_LIST_IS_EMPTY,                              311, "List is empty")                                \
    X(SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED,         312, "Cannot execute when the channels are coupled") \
    X(SCPI_ERROR_EXECUTE_ERROR_IN_TRACKING_MODE,             313, "Cannot execute in tracking mode")              \
    X(SCPI_ERROR_CANNOT_SET_LIST_VALUE,                      314, "Cannot set list value")                        \
    X(SCPI_ERROR_DIGITAL_PIN_FUNCTION_MISMATCH,              315, "Digital pin function mismatch")                \
    X(SCPI_ERROR_RECALL_FROM_PROFILE,                        402, "Recall from profile not possible")             \
    X(SCPI_ERROR_DOWN_PROGRAMMER_SWITCHED_OFF,               500, "Sink power limit exceeded")                    \
    X(SCPI_ERROR_EXTERNAL_VOLTAGE_DETECTED,                  510, "External voltage detected")                    \
    X(SCPI_ERROR_FAN_TEST_FAILED,                            630, "Fan test failed")                              \
    X(SCPI_ERROR_SYSMCU_TEMP_SENSOR_TEST_FAILED,             720, "SYSMCU temperature sensor test failed")        \
    X(SCPI_ERROR_CM5_TEMP_SENSOR_TEST_FAILED,                721, "CM5 temperature sensor test failed")           \
    X(SCPI_ERROR_CHANNEL_TEMP_SENSOR_TEST_FAILED,            722, "Temperature sensor test failed")               \
    X(SCPI_ERROR_BUFFER_OVERFLOW,                            750, "Buffer overflow")                              \
    X(SCPI_ERROR_DLOG_NOT_IDLE,                              752, "Cannot be changed while data logging is active") \
    X(SCPI_ERROR_MODULE_FAULT_DETECTED,                      760, "Module fault detected")                        \
    X(SCPI_ERROR_SCRIPT_ENGINE_ALREADY_RUNNING,              770, "Script engine is already running")             \
    X(SCPI_ERROR_NO_SCRIPT_PLUGIN,                           771, "No plugin for this script type")               \
    X(SCPI_ERROR_NETWORK_SETTINGS_NOT_SUPPORTED,             772, "Network settings are set by the OS")           \
    X(SCPI_ERROR_PUSH_PORT_ONLY,                             773, "Only on the push port")                        \
    X(SCPI_ERROR_SCRIPT_GUI_INVALID,                         774, "Not the GUI of a BB3+ script")                 \
    X(SCPI_ERROR_SCRIPT_GUI_NOT_OPEN,                        775, "The script GUI is not open")                   \
    X(SCPI_ERROR_SCRIPT_GUI_UNKNOWN_NAME,                    776, "Unknown script GUI variable or page")          \
    X(SCPI_ERROR_SCRIPT_GUI_DIALOG_OPEN,                     777, "A dialog of the script is open")

// clang-format on

#ifdef	__cplusplus
}
#endif
