/*
* EEZ Generic Firmware
* Copyright (C) 2018-present, Envox d.o.o.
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
* along with this program.  If not, see http://www.gnu.org/licenses.
*/

#pragma once

#include <eez/gui/data.h>
#include <eez/gui/widget.h>

namespace eez {
namespace gui {

#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)

enum DataEnum {
    DATA_ID_NONE = 0,
    DATA_ID_SLOT_TITLE_DEF = 1,
    DATA_ID_SLOT_TITLE_SETTINGS = 2,
    DATA_ID_CHANNELS = 3,
    DATA_ID_CHANNEL_STATUS = 4,
    DATA_ID_CHANNEL_OUTPUT_STATE = 5,
    DATA_ID_CHANNEL_IS_CC = 6,
    DATA_ID_CHANNEL_IS_CV = 7,
    DATA_ID_CHANNEL_U_SET = 8,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_SET = 9,
    DATA_ID_CHANNEL_U_MON = 10,
    DATA_ID_CHANNEL_U_MON_DAC = 11,
    DATA_ID_CHANNEL_U_LIMIT = 12,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_LIMIT = 13,
    DATA_ID_CHANNEL_U_EDIT = 14,
    DATA_ID_CHANNEL_I_SET = 15,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_SET = 16,
    DATA_ID_CHANNEL_I_MON = 17,
    DATA_ID_CHANNEL_I_MON_DAC = 18,
    DATA_ID_CHANNEL_I_LIMIT = 19,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_LIMIT = 20,
    DATA_ID_CHANNEL_I_EDIT = 21,
    DATA_ID_CHANNEL_P_MON = 22,
    DATA_ID_CHANNEL_OTHER_VALUE_MON = 23,
    DATA_ID_CHANNELS_VIEW_MODE = 24,
    DATA_ID_CHANNELS_VIEW_MODE_IN_DEFAULT = 25,
    DATA_ID_CHANNELS_VIEW_MODE_IN_MAX = 26,
    DATA_ID_SLOT_VIEW_TYPE = 27,
    DATA_ID_SLOT_MAX_CHANNEL_INDEX = 28,
    DATA_ID_SLOT_MAX_VIEW = 29,
    DATA_ID_CHANNEL_DISPLAY_VALUE1 = 30,
    DATA_ID_CHANNEL_DISPLAY_VALUE2 = 31,
    DATA_ID_CHANNEL_DISPLAY_VALUE3 = 32,
    DATA_ID_OVP = 33,
    DATA_ID_OCP = 34,
    DATA_ID_OPP = 35,
    DATA_ID_OTP_CH = 36,
    DATA_ID_OTP_AUX = 37,
    DATA_ID_ALERT_MESSAGE = 38,
    DATA_ID_ALERT_MESSAGE_2 = 39,
    DATA_ID_ALERT_MESSAGE_3 = 40,
    DATA_ID_EDIT_VALUE = 41,
    DATA_ID_KEYPAD_EDIT_UNIT = 42,
    DATA_ID_EDIT_INFO = 43,
    DATA_ID_EDIT_STEPS = 44,
    DATA_ID_MASTER_INFO = 45,
    DATA_ID_MASTER_TEST_RESULT = 46,
    DATA_ID_FIRMWARE_INFO = 47,
    DATA_ID_KEYPAD_TEXT = 48,
    DATA_ID_KEYPAD_MODE = 49,
    DATA_ID_KEYPAD_OPTION1_TEXT = 50,
    DATA_ID_KEYPAD_OPTION1_ENABLED = 51,
    DATA_ID_KEYPAD_OPTION2_TEXT = 52,
    DATA_ID_KEYPAD_OPTION2_ENABLED = 53,
    DATA_ID_KEYPAD_OPTION3_TEXT = 54,
    DATA_ID_KEYPAD_OPTION3_ENABLED = 55,
    DATA_ID_KEYPAD_SIGN_ENABLED = 56,
    DATA_ID_KEYPAD_DOT_ENABLED = 57,
    DATA_ID_KEYPAD_UNIT_ENABLED = 58,
    DATA_ID_CHANNEL_LABEL = 59,
    DATA_ID_CHANNEL_SHORT_LABEL = 60,
    DATA_ID_CHANNEL_TEMP_STATUS = 61,
    DATA_ID_CHANNEL_TEMP = 62,
    DATA_ID_CHANNEL_ON_TIME_TOTAL = 63,
    DATA_ID_CHANNEL_ON_TIME_LAST = 64,
    DATA_ID_CHANNEL_CALIBRATION_STATUS = 65,
    DATA_ID_CHANNEL_CALIBRATION_STATE = 66,
    DATA_ID_CHANNEL_CALIBRATION_DATE = 67,
    DATA_ID_CHANNEL_CALIBRATION_REMARK = 68,
    DATA_ID_CHANNEL_PROTECTION_STATUS = 69,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OVP = 70,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OCP = 71,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OPP = 72,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OTP = 73,
    DATA_ID_CHANNEL_PROTECTION_OVP_STATE = 74,
    DATA_ID_CHANNEL_PROTECTION_OVP_TYPE = 75,
    DATA_ID_CHANNEL_PROTECTION_OVP_LEVEL = 76,
    DATA_ID_CHANNEL_PROTECTION_OVP_DELAY = 77,
    DATA_ID_CHANNEL_PROTECTION_OVP_LIMIT = 78,
    DATA_ID_CHANNEL_PROTECTION_OCP_STATE = 79,
    DATA_ID_CHANNEL_PROTECTION_OCP_DELAY = 80,
    DATA_ID_CHANNEL_PROTECTION_OCP_LIMIT = 81,
    DATA_ID_CHANNEL_PROTECTION_OCP_MAX_CURRENT_LIMIT_CAUSE = 82,
    DATA_ID_CHANNEL_PROTECTION_OPP_STATE = 83,
    DATA_ID_CHANNEL_PROTECTION_OPP_LEVEL = 84,
    DATA_ID_CHANNEL_PROTECTION_OPP_DELAY = 85,
    DATA_ID_CHANNEL_PROTECTION_OPP_LIMIT = 86,
    DATA_ID_CHANNEL_PROTECTION_OTP_INSTALLED = 87,
    DATA_ID_CHANNEL_PROTECTION_OTP_STATE = 88,
    DATA_ID_CHANNEL_PROTECTION_OTP_LEVEL = 89,
    DATA_ID_CHANNEL_PROTECTION_OTP_DELAY = 90,
    DATA_ID_EVENT_QUEUE_LAST_EVENT_TYPE = 91,
    DATA_ID_EVENT_QUEUE_EVENTS = 92,
    DATA_ID_EVENT_QUEUE_EVENT_TYPE = 93,
    DATA_ID_EVENT_QUEUE_EVENT_MESSAGE = 94,
    DATA_ID_EVENT_QUEUE_SELECTED_EVENT_MESSAGE = 95,
    DATA_ID_CHANNEL_RSENSE_STATUS = 96,
    DATA_ID_CHANNEL_RPROG_INSTALLED = 97,
    DATA_ID_CHANNEL_RPROG_STATUS = 98,
    DATA_ID_CHANNEL_TRACKING_IS_ENABLED = 99,
    DATA_ID_CHANNEL_TRACKING_IS_ALLOWED = 100,
    DATA_ID_CHANNEL_IS_PAR_SER_COUPLED_OR_TRACKED = 101,
    DATA_ID_COUPLING_TYPE = 102,
    DATA_ID_CHANNEL_COUPLING_IS_SERIES = 103,
    DATA_ID_SYS_ON_TIME_TOTAL = 104,
    DATA_ID_SYS_ON_TIME_LAST = 105,
    DATA_ID_SYS_TEMP_AUX_STATUS = 106,
    DATA_ID_SYS_TEMP_AUX_OTP_STATE = 107,
    DATA_ID_SYS_TEMP_AUX_OTP_LEVEL = 108,
    DATA_ID_SYS_TEMP_AUX_OTP_DELAY = 109,
    DATA_ID_SYS_TEMP_AUX_OTP_IS_TRIPPED = 110,
    DATA_ID_SYS_TEMP_AUX = 111,
    DATA_ID_SYS_INFO_FIRMWARE_VER = 112,
    DATA_ID_SYS_INFO_SERIAL_NO = 113,
    DATA_ID_SYS_INFO_SCPI_VER = 114,
    DATA_ID_SYS_INFO_CPU = 115,
    DATA_ID_SYS_INFO_FAN_STATUS = 116,
    DATA_ID_SYS_INFO_FAN_SPEED = 117,
    DATA_ID_CHANNEL_BOARD_INFO_LABEL = 118,
    DATA_ID_CHANNEL_BOARD_INFO_REVISION = 119,
    DATA_ID_DATE_TIME_DATE = 120,
    DATA_ID_DATE_TIME_YEAR = 121,
    DATA_ID_DATE_TIME_MONTH = 122,
    DATA_ID_DATE_TIME_DAY = 123,
    DATA_ID_DATE_TIME_TIME = 124,
    DATA_ID_DATE_TIME_HOUR = 125,
    DATA_ID_DATE_TIME_MINUTE = 126,
    DATA_ID_DATE_TIME_SECOND = 127,
    DATA_ID_DATE_TIME_TIME_ZONE = 128,
    DATA_ID_DATE_TIME_DST = 129,
    DATA_ID_SET_PAGE_DIRTY = 130,
    DATA_ID_PROFILES_LIST = 131,
    DATA_ID_PROFILES_AUTO_RECALL_STATUS = 132,
    DATA_ID_PROFILES_AUTO_RECALL_LOCATION = 133,
    DATA_ID_PROFILE_STATUS = 134,
    DATA_ID_PROFILE_LABEL = 135,
    DATA_ID_PROFILE_REMARK = 136,
    DATA_ID_PROFILE_IS_AUTO_RECALL_LOCATION = 137,
    DATA_ID_PROFILE_CHANNEL_U_SET = 138,
    DATA_ID_PROFILE_CHANNEL_I_SET = 139,
    DATA_ID_PROFILE_CHANNEL_OUTPUT_STATE = 140,
    DATA_ID_ETHERNET_INSTALLED = 141,
    DATA_ID_ETHERNET_ENABLED = 142,
    DATA_ID_MQTT_ENABLED = 143,
    DATA_ID_ETHERNET_STATUS = 144,
    DATA_ID_ETHERNET_AND_MQTT_STATUS = 145,
    DATA_ID_MQTT_CONNECTION_STATE = 146,
    DATA_ID_ETHERNET_IP_ADDRESS = 147,
    DATA_ID_ETHERNET_DNS = 148,
    DATA_ID_ETHERNET_GATEWAY = 149,
    DATA_ID_ETHERNET_SUBNET_MASK = 150,
    DATA_ID_ETHERNET_SCPI_PORT = 151,
    DATA_ID_ETHERNET_IS_CONNECTED = 152,
    DATA_ID_ETHERNET_DHCP = 153,
    DATA_ID_ETHERNET_MAC = 154,
    DATA_ID_SYS_OUTPUT_PROTECTION_COUPLED = 155,
    DATA_ID_SYS_SHUTDOWN_WHEN_PROTECTION_TRIPPED = 156,
    DATA_ID_SYS_FORCE_DISABLING_ALL_OUTPUTS_ON_POWER_UP = 157,
    DATA_ID_SYS_PASSWORD_IS_SET = 158,
    DATA_ID_SYS_RL_STATE = 159,
    DATA_ID_SYS_SOUND_IS_ENABLED = 160,
    DATA_ID_SYS_SOUND_IS_CLICK_ENABLED = 161,
    DATA_ID_SYS_SOUND_ENABLED = 162,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_DISPLAY_VALUES = 163,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_DISPLAY_VALUE_LABEL = 164,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_DISPLAY_VALUE = 165,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_SCALE = 166,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_IS_CUSTOM_SCALE = 167,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_RANGE = 168,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_YT_VIEW_RATE = 169,
    DATA_ID_SYS_ENCODER_CONFIRMATION_MODE = 170,
    DATA_ID_SYS_ENCODER_MOVING_UP_SPEED = 171,
    DATA_ID_SYS_ENCODER_MOVING_DOWN_SPEED = 172,
    DATA_ID_SYS_ENCODER_INSTALLED = 173,
    DATA_ID_SYS_DISPLAY_STATE = 174,
    DATA_ID_SYS_DISPLAY_BRIGHTNESS = 175,
    DATA_ID_CHANNEL_TRIGGER_MODE = 176,
    DATA_ID_CHANNEL_TRIGGER_ON_LIST_STOP = 177,
    DATA_ID_CHANNEL_U_TRIGGER_VALUE = 178,
    DATA_ID_CHANNEL_I_TRIGGER_VALUE = 179,
    DATA_ID_CHANNEL_LIST_COUNT = 180,
    DATA_ID_CHANNEL_LISTS = 181,
    DATA_ID_RAMP_AND_DELAY_LIST = 182,
    DATA_ID_CHANNEL_LIST_INDEX = 183,
    DATA_ID_CHANNEL_LIST_DWELL = 184,
    DATA_ID_CHANNEL_LIST_DWELL_ENABLED = 185,
    DATA_ID_CHANNEL_LIST_VOLTAGE = 186,
    DATA_ID_CHANNEL_LIST_VOLTAGE_ENABLED = 187,
    DATA_ID_CHANNEL_LIST_CURRENT = 188,
    DATA_ID_CHANNEL_LIST_CURRENT_ENABLED = 189,
    DATA_ID_CHANNEL_LISTS_PREVIOUS_PAGE_ENABLED = 190,
    DATA_ID_CHANNEL_LISTS_NEXT_PAGE_ENABLED = 191,
    DATA_ID_CHANNEL_LISTS_CURSOR = 192,
    DATA_ID_CHANNEL_LISTS_INSERT_MENU_ENABLED = 193,
    DATA_ID_CHANNEL_LISTS_DELETE_MENU_ENABLED = 194,
    DATA_ID_CHANNEL_LISTS_DELETE_ROW_ENABLED = 195,
    DATA_ID_CHANNEL_LISTS_CLEAR_COLUMN_ENABLED = 196,
    DATA_ID_CHANNEL_LISTS_DELETE_ROWS_ENABLED = 197,
    DATA_ID_CHANNEL_COUPLING_STATE = 198,
    DATA_ID_TRIGGER_SOURCE = 199,
    DATA_ID_DLOG_TRIGGER_SOURCE = 200,
    DATA_ID_TRIGGER_DELAY = 201,
    DATA_ID_TRIGGER_INITIATE_CONTINUOUSLY = 202,
    DATA_ID_TRIGGER_IS_INITIATED = 203,
    DATA_ID_TRIGGER_STATE = 204,
    DATA_ID_TRIGGER_IS_MANUAL = 205,
    DATA_ID_CHANNEL_HAS_SUPPORT_FOR_CURRENT_DUAL_RANGE = 206,
    DATA_ID_CHANNEL_RANGES_SUPPORTED = 207,
    DATA_ID_CHANNEL_RANGES_MODE = 208,
    DATA_ID_CHANNEL_RANGES_AUTO_RANGING = 209,
    DATA_ID_CHANNEL_RANGES_CURRENTLY_SELECTED = 210,
    DATA_ID_TEXT_MESSAGE = 211,
    DATA_ID_SERIAL_STATUS = 212,
    DATA_ID_SERIAL_IS_CONNECTED = 213,
    DATA_ID_CHANNEL_LIST_COUNTDOWN = 214,
    DATA_ID_CHANNEL_RAMP_COUNTDOWN = 215,
    DATA_ID_IO_PINS = 216,
    DATA_ID_IO_PINS_INHIBIT_STATE = 217,
    DATA_ID_IO_PIN_LABEL = 218,
    DATA_ID_IO_PIN_POLARITY = 219,
    DATA_ID_IO_PIN_FUNCTION_NAME = 220,
    DATA_ID_IO_PIN_UART_MODE = 221,
    DATA_ID_IO_PIN_UART_BAUD = 222,
    DATA_ID_IO_PIN_UART_PARITY = 223,
    DATA_ID_IO_PIN_UART_DATA_BITS = 224,
    DATA_ID_IO_PIN_UART_STOP_BITS = 225,
    DATA_ID_NTP_ENABLED = 226,
    DATA_ID_NTP_SERVER = 227,
    DATA_ID_SYS_DISPLAY_BACKGROUND_LUMINOSITY_STEP = 228,
    DATA_ID_PROGRESS = 229,
    DATA_ID_SELECTED_THEME = 230,
    DATA_ID_CHANNEL_TITLE = 231,
    DATA_ID_CHANNEL_SHORT_TITLE = 232,
    DATA_ID_CHANNEL_SHORT_TITLE_WITHOUT_TRACKING_ICON = 233,
    DATA_ID_CHANNEL_LONG_TITLE = 234,
    DATA_ID_ANIMATIONS_DURATION = 235,
    DATA_ID_SLOT_INFO = 236,
    DATA_ID_SLOT_TEST_RESULT = 237,
    DATA_ID_SLOT_DEFAULT_VIEW = 238,
    DATA_ID_SLOT1_CHANNEL_INDEX = 239,
    DATA_ID_SLOT2_CHANNEL_INDEX = 240,
    DATA_ID_SLOT3_CHANNEL_INDEX = 241,
    DATA_ID_SLOT1_NON_MAPPED_CHANNEL_INDEX = 242,
    DATA_ID_SLOT2_NON_MAPPED_CHANNEL_INDEX = 243,
    DATA_ID_SLOT3_NON_MAPPED_CHANNEL_INDEX = 244,
    DATA_ID_BATTERY = 245,
    DATA_ID_IO_PIN_STATE = 246,
    DATA_ID_SYS_INFO_SDCARD_STATUS = 247,
    DATA_ID_SYS_INFO_HAS_ERROR = 248,
    DATA_ID_SYS_SETTINGS_HAS_ERROR = 249,
    DATA_ID_SYS_INFO_BATTERY_STATUS = 250,
    DATA_ID_SYS_FAN_MODE = 251,
    DATA_ID_SYS_FAN_SPEED = 252,
    DATA_ID_IS_COUPLING_TYPE_UNCOUPLED = 253,
    DATA_ID_IS_COUPLING_TYPE_PARALLEL = 254,
    DATA_ID_IS_COUPLING_TYPE_COMMON_GND = 255,
    DATA_ID_IS_COUPLING_TYPE_SPLIT_RAILS = 256,
    DATA_ID_IS_TRACKING_ALLOWED = 257,
    DATA_ID_IS_COUPLING_PARALLEL_ALLOWED = 258,
    DATA_ID_IS_COUPLING_SERIES_ALLOWED = 259,
    DATA_ID_CHANNEL_COUPLING_ENABLE_TRACKING_MODE = 260,
    DATA_ID_CHANNEL_ACTIVE_COUPLED_LED = 261,
    DATA_ID_IS_COUPLING_TYPE_SERIES = 262,
    DATA_ID_IS_COUPLED_OR_TRACKED = 263,
    DATA_ID_OVERLAY = 264,
    DATA_ID_CHANNELS_WITH_LIST_COUNTER_VISIBLE = 265,
    DATA_ID_CHANNELS_WITH_RAMP_COUNTER_VISIBLE = 266,
    DATA_ID_DLOG_STATE = 267,
    DATA_ID_DLOG_TOGGLE_STATE = 268,
    DATA_ID_RECORDING = 269,
    DATA_ID_CHANNEL_HISTORY_VALUES = 270,
    DATA_ID_RECORDING_READY = 271,
    DATA_ID_NONDRAG_OVERLAY = 272,
    DATA_ID_DLOG_SINGLE_VALUE_OVERLAY = 273,
    DATA_ID_DLOG_MULTIPLE_VALUES_OVERLAY = 274,
    DATA_ID_DLOG_VISIBLE_VALUES = 275,
    DATA_ID_DLOG_VISIBLE_VALUE_LABEL = 276,
    DATA_ID_DLOG_VISIBLE_VALUE_DIV = 277,
    DATA_ID_DLOG_VISIBLE_VALUE_OFFSET = 278,
    DATA_ID_DLOG_VISIBLE_VALUE_CURSOR = 279,
    DATA_ID_DLOG_CURRENT_TIME = 280,
    DATA_ID_DLOG_FILE_LENGTH = 281,
    DATA_ID_DLOG_X_AXIS_OFFSET = 282,
    DATA_ID_DLOG_X_AXIS_DIV = 283,
    DATA_ID_DLOG_X_AXIS_MAX_VALUE = 284,
    DATA_ID_DLOG_X_AXIS_MAX_VALUE_LABEL = 285,
    DATA_ID_IS_SINGLE_PAGE_ON_STACK = 286,
    DATA_ID_IS_SHOW_LIVE_RECORDING = 287,
    DATA_ID_DLOG_VIEW_STATE = 288,
    DATA_ID_DLOG_PERIOD = 289,
    DATA_ID_DLOG_PERIOD_SPEC = 290,
    DATA_ID_DLOG_DURATION = 291,
    DATA_ID_DLOG_FILE_NAME = 292,
    DATA_ID_CHANNEL_OFF_LABEL = 293,
    DATA_ID_FILE_MANAGER_FILES = 294,
    DATA_ID_FILE_MANAGER_FILE_NAME = 295,
    DATA_ID_FILE_MANAGER_FILE_DATE_TIME = 296,
    DATA_ID_FILE_MANAGER_FILE_SIZE = 297,
    DATA_ID_FILE_MANAGER_FILE_SELECTED = 298,
    DATA_ID_FILE_MANAGER_STATE = 299,
    DATA_ID_FILE_MANAGER_HAS_PARENT = 300,
    DATA_ID_FILE_MANAGER_CURRENT_DIRECTORY = 301,
    DATA_ID_FILE_MANAGER_FILE_TYPE = 302,
    DATA_ID_FILE_MANAGER_OPEN_FILE_ENABLED = 303,
    DATA_ID_FILE_MANAGER_UPLOAD_FILE_ENABLED = 304,
    DATA_ID_FILE_MANAGER_RENAME_FILE_ENABLED = 305,
    DATA_ID_FILE_MANAGER_DELETE_FILE_ENABLED = 306,
    DATA_ID_FILE_MANAGER_OPENED_IMAGE = 307,
    DATA_ID_SCRIPT_INFO = 308,
    DATA_ID_SCRIPT_IS_STARTED = 309,
    DATA_ID_KEYPAD_OK_ENABLED = 310,
    DATA_ID_ETHERNET_HOST_NAME = 311,
    DATA_ID_MQTT_HOST = 312,
    DATA_ID_MQTT_PORT = 313,
    DATA_ID_MQTT_USERNAME = 314,
    DATA_ID_MQTT_PASSWORD = 315,
    DATA_ID_MQTT_PERIOD = 316,
    DATA_ID_DLOG_VIEW_SHOW_LABELS = 317,
    DATA_ID_IS_ANY_COUPLING_ALLOWED = 318,
    DATA_ID_IS_COUPLING_SPLIT_RAILS_ALLOWED = 319,
    DATA_ID_LIST_COUNTER_LABEL = 320,
    DATA_ID_RAMP_COUNTER_LABEL = 321,
    DATA_ID_CHANNEL_FIRMWARE_VERSION = 322,
    DATA_ID_FILE_MANAGER_BROWSER_TITLE = 323,
    DATA_ID_CHANNEL_HAS_ERROR_SETTINGS = 324,
    DATA_ID_IS_RESET_BY_IWDG = 325,
    DATA_ID_FILE_MANAGER_BROWSER_IS_SAVE_DIALOG = 326,
    DATA_ID_FILE_MANAGER_STORAGE_INFO = 327,
    DATA_ID_FILE_MANAGER_STORAGE_ALARM = 328,
    DATA_ID_EVENT_QUEUE_IS_LONG_MESSAGE_TEXT = 329,
    DATA_ID_EVENT_QUEUE_EVENT_LONG_MESSAGE_OVERLAY = 330,
    DATA_ID_EVENT_QUEUE_EVENT_IS_SELECTED = 331,
    DATA_ID_DATE_TIME_FORMAT = 332,
    DATA_ID_DATE_TIME_FORMAT_IS_DMY = 333,
    DATA_ID_DATE_TIME_FORMAT_IS_24H = 334,
    DATA_ID_DATE_TIME_AM_PM = 335,
    DATA_ID_IS_MULTI_TRACKING = 336,
    DATA_ID_CHANNEL_COPY_AVAILABLE = 337,
    DATA_ID_CHANNEL_RSENSE_INSTALLED = 338,
    DATA_ID_FILE_MANAGER_SORT_FILES_OPTION = 339,
    DATA_ID_CHANNEL_INFO_BRAND = 340,
    DATA_ID_CHANNEL_INFO_SERIAL = 341,
    DATA_ID_FILE_MANAGER_LIST_VIEW = 342,
    DATA_ID_FILE_MANAGER_IS_LIST_VIEW_OPTION_AVAILABLE = 343,
    DATA_ID_FILE_MANAGER_FILE_ICON = 344,
    DATA_ID_FILE_MANAGER_LAYOUT = 345,
    DATA_ID_FILE_MANAGER_FILE_DESCRIPTION = 346,
    DATA_ID_CAN_SHOW_PREVIOUS_PAGE = 347,
    DATA_ID_FILE_MANAGER_FILE_HAS_DESCRIPTION = 348,
    DATA_ID_FILE_MANAGER_IMAGE_OPEN_STATE = 349,
    DATA_ID_FILE_MANAGER_IMAGE_OPEN_PROGRESS = 350,
    DATA_ID_ALERT_MESSAGE_IS_SET = 351,
    DATA_ID_ASYNC_PROGRESS = 352,
    DATA_ID_IO_PIN_FUNCTION = 353,
    DATA_ID_IO_PIN_PWM_FREQUENCY = 354,
    DATA_ID_IO_PIN_PWM_DUTY = 355,
    DATA_ID_IO_PIN_IS_UART_ENABLED = 356,
    DATA_ID_CHANNEL_VOLTAGE_RAMP_DURATION = 357,
    DATA_ID_CHANNEL_CURRENT_RAMP_DURATION = 358,
    DATA_ID_CHANNEL_OUTPUT_DELAY = 359,
    DATA_ID_CHANNEL_RAMP_STATE = 360,
    DATA_ID_RAMP_AND_DELAY_LIST_SCROLLBAR_ENABLED = 361,
    DATA_ID_MQTT_IN_ERROR = 362,
    DATA_ID_DLOG_VIEW_LEGEND_VIEW_OPTION = 363,
    DATA_ID_CALIBRATION_POINT_MEASURED_VALUE = 364,
    DATA_ID_CALIBRATION_POINT_SET_VALUE = 365,
    DATA_ID_CHANNEL_CALIBRATION_VALUE_TYPE = 366,
    DATA_ID_CHANNEL_CALIBRATION_VALUE_IS_VOLTAGE = 367,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_MOVE_TO_PREVIOUS = 368,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_MOVE_TO_NEXT = 369,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_DELETE = 370,
    DATA_ID_CHANNEL_CALIBRATION_POINT_INFO = 371,
    DATA_ID_CHANNEL_CALIBRATION_CHART = 372,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_SAVE = 373,
    DATA_ID_CHANNEL_CALIBRATION_CHART_ZOOM = 374,
    DATA_ID_SLOTS = 375,
    DATA_ID_SLOT_INDEX = 376,
    DATA_ID_SLOT_TITLE_MAX = 377,
    DATA_ID_SLOT_SHORT_TITLE = 378,
    DATA_ID_SLOT_ERROR_MESSAGE = 379,
    DATA_ID_USB_MODE = 380,
    DATA_ID_USB_CURRENT_MODE = 381,
    DATA_ID_USB_DEVICE_CLASS = 382,
    DATA_ID_USB_KEYBOARD_STATE = 383,
    DATA_ID_CHANNELS_IS_2COL_VIEW = 384,
    DATA_ID_DISPLAY_TEST_COLOR_INDEX = 385,
    DATA_ID_CHANNEL_HAS_ADVANCED_OPTIONS = 386,
    DATA_ID_CHANNEL_HAS_FIRMWARE_UPDATE = 387,
    DATA_ID_CHANNEL_CALIBRATION_VALUE_TYPE_IS_SELECTABLE = 388,
    DATA_ID_SLOT_SERIAL_INFO = 389,
    DATA_ID_SLOT_IS_ENABLED = 390,
    DATA_ID_SLOT_IS_DCPSUPPLY_MODULE = 391,
    DATA_ID_USER_SWITCH_ACTION = 392,
    DATA_ID_NTP_REFRESH_FREQUENCY = 393,
    DATA_ID_CHANNEL_CALIBRATION_IS_POWER_CHANNEL = 394,
    DATA_ID_HAS_CUSTOM_BITMAP = 395,
    DATA_ID_CUSTOM_BITMAP = 396,
    DATA_ID_SLOT_INFO_WITH_FW_VER = 397,
    DATA_ID_MASTER_INFO_WITH_FW_VER = 398,
    DATA_ID_SLOT1_LABELS_AND_COLORS_VIEW = 399,
    DATA_ID_SLOT2_LABELS_AND_COLORS_VIEW = 400,
    DATA_ID_SLOT3_LABELS_AND_COLORS_VIEW = 401,
    DATA_ID_COLORS = 402,
    DATA_ID_KEYPAD_CAN_SET_DEFAULT = 403,
    DATA_ID_LABELS_AND_COLORS_PAGE_SLOT_TITLE = 404,
    DATA_ID_LABELS_AND_COLORS_PAGE_CHANNEL_TITLE = 405,
    DATA_ID_LABELS_AND_COLORS_IS_COLOR_MODIFIED = 406,
    DATA_ID_DLOG_ITEMS = 407,
    DATA_ID_DLOG_ITEMS_NUM_SELECTED = 408,
    DATA_ID_DLOG_ITEM_IS_CHECKED = 409,
    DATA_ID_DLOG_ITEM_CHANNEL = 410,
    DATA_ID_DLOG_ITEM_LABEL = 411,
    DATA_ID_DLOG_ITEMS_SCROLLBAR_ENABLED = 412,
    DATA_ID_DLOG_START_ENABLED = 413,
    DATA_ID_HAS_MULTIPLE_DISK_DRIVES = 414,
    DATA_ID_SELECTED_MASS_STORAGE_DEVICE = 415,
    DATA_ID_FILE_MANAGER_IS_SORT_FILES_OPTION_AVAILABLE = 416,
    DATA_ID_DLOG_PREVIEW_OVERLAY = 417,
    DATA_ID_DLOG_ITEM_IS_AVAILABLE = 418,
    DATA_ID_MODULE_IS_RESYNC_SUPPORTED = 419,
    DATA_ID_CHANNEL_IS_CALIBRATION_VALUE_SOURCE = 420,
    DATA_ID_CALIBRATION_POINT_CAN_EDIT_SET_VALUE = 421,
    DATA_ID_CALIBRATION_POINT_LIVE_MEASURED_VALUE = 422,
    DATA_ID_AC_MAINS = 423,
    DATA_ID_SLOT_IS_2CH_VIEW = 424,
    DATA_ID_COLOR_IS_SELECTED = 425,
    DATA_ID_MASTER_ERROR_MESSAGE = 426,
    DATA_ID_DLOG_PERIOD_HAS_PREDEFINED_VALUES = 427,
    DATA_ID_DLOG_VIEW_SELECTED_TAB = 428,
    DATA_ID_DLOG_BOOKMARKS = 429,
    DATA_ID_DLOG_BOOKMARK_X_VALUE = 430,
    DATA_ID_DLOG_BOOKMARK_TEXT = 431,
    DATA_ID_DLOG_BOOKMARK_IS_SELECTED = 432,
    DATA_ID_DLOG_VIEW_IS_DRAWER_OPEN = 433,
    DATA_ID_DLOG_VIEW_IS_ZOOM_IN_ENABLED = 434,
    DATA_ID_DLOG_VIEW_IS_ZOOM_OUT_ENABLED = 435,
    DATA_ID_DLOG_BOOKMARKS_IS_SCROLLBAR_VISIBLE = 436,
    DATA_ID_DLOG_Y_VALUES_IS_SCROLLBAR_VISIBLE = 437,
    DATA_ID_DLOG_Y_VALUES = 438,
    DATA_ID_DLOG_Y_VALUE_LABEL = 439,
    DATA_ID_DLOG_Y_VALUE_IS_CHECKED = 440,
    DATA_ID_DLOG_Y_VALUE_IS_SELECTED = 441,
    DATA_ID_DLOG_Y_VALUE_IS_ENABLED = 442,
    DATA_ID_DLOG_Y_VALUE_OFFSET = 443,
    DATA_ID_DLOG_Y_VALUE_DIV = 444,
    DATA_ID_DLOG_Y_VALUE_CURSOR = 445,
    DATA_ID_FUNCTION_GENERATOR_CHANNELS = 446,
    DATA_ID_FUNCTION_GENERATOR_ANY_CHANNEL_SELECTED = 447,
    DATA_ID_FUNCTION_GENERATOR_CHANNEL = 448,
    DATA_ID_FUNCTION_GENERATOR_ITEM_LABEL = 449,
    DATA_ID_FUNCTION_GENERATOR_SELECTED_ITEM_LABEL = 450,
    DATA_ID_FUNCTION_GENERATOR_ITEM_IS_CHECKED = 451,
    DATA_ID_FUNCTION_GENERATOR_IS_MAX_SELECTED = 452,
    DATA_ID_FUNCTION_GENERATOR_NUM_SELECTED = 453,
    DATA_ID_FUNCTION_GENERATOR_ITEM_IS_SELECTED = 454,
    DATA_ID_FUNCTION_GENERATOR_WAVEFORM = 455,
    DATA_ID_FUNCTION_GENERATOR_WAVEFORM_LABEL = 456,
    DATA_ID_FUNCTION_GENERATOR_FREQUENCY = 457,
    DATA_ID_FUNCTION_GENERATOR_MODE = 458,
    DATA_ID_FUNCTION_GENERATOR_PHASE_SHIFT = 459,
    DATA_ID_FUNCTION_GENERATOR_AMPLITUDE = 460,
    DATA_ID_FUNCTION_GENERATOR_OFFSET = 461,
    DATA_ID_FUNCTION_GENERATOR_DUTY_CYCLE = 462,
    DATA_ID_FUNCTION_GENERATOR_CANVAS = 463,
    DATA_ID_FUNCTION_GENERATOR_HAS_MODE_SELECT = 464,
    DATA_ID_FUNCTION_GENERATOR_HAS_AMPLITUDE_AND_OFFSET = 465,
    DATA_ID_FUNCTION_GENERATOR_HAS_DUTY_CYCLE = 466,
    DATA_ID_FUNCTION_GENERATOR_IS_FREQ = 467,
    DATA_ID_FUNCTION_GENERATOR_IS_AMPL = 468,
    DATA_ID_FUNCTION_GENERATOR_IS_DC = 469,
    DATA_ID_FUNCTION_GENERATOR_ANY_SELECTED = 470,
    DATA_ID_OVERLAY_MINIMIZED = 471,
    DATA_ID_OVERLAY_HIDDEN = 472,
    DATA_ID_NEXT_CHANNEL_IN_MAX_VIEW_BUTTON_ENABLED = 473,
    DATA_ID_PREV_CHANNEL_IN_MAX_VIEW_BUTTON_ENABLED = 474,
    DATA_ID_IS_TOGGLE_CHANNELS_VIEW_MODE_ENABLED = 475,
    DATA_ID_DLOG_HAS_BOOKMARK = 476,
    DATA_ID_FUNCTION_GENERATOR_IS_ANY_CHANNEL_ACTIVE = 477,
    DATA_ID_TRIGGER_INITIATE_ALL = 478,
    DATA_ID_CHANNEL_OCP_TRIP_LEVEL_INFO = 479,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD = 480,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_OVERLAY = 481,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_OUT_ENABLED = 482,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_IN_ENABLED = 483,
    DATA_ID_SYS_SETTINGS_SCRIPTING_AUTO_START_SCRIPT = 484,
    DATA_ID_SYS_SETTINGS_SCRIPTING_AUTO_START_CONFIRMATION = 485,
    DATA_ID_SYS_SETTINGS_SCRIPTING_AUTO_START_SCRIPT_ENABLED = 486,
    DATA_ID_SYS_PROHIBIT_OUTPUT_ENABLE_IF_EXTERNAL_VOLTAGE_DETECTED = 487,
    DATA_ID_TEST_AGG_CANVAS = 488,
    DATA_ID_TEST_TOUCH_CANVAS = 489,
    DATA_ID_TEST_NEMA_GFX_CANVAS = 490,
    DATA_ID_DEBUG_INFO = 491,
    DATA_ID_POWER_CHANNEL_OFF_STATUS = 492,
    DATA_ID_CHANNEL_REFRESH_RATE = 493,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_MIN = 494,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_MAX = 495,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_MIN = 496,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_MAX = 497,
    DATA_ID_DIB_DCM220_SLOT_DEF_2CH_VIEW = 498,
    DATA_ID_DIB_DCM220_SLOT_2CH_CH1_INDEX = 499,
    DATA_ID_DIB_DCM220_SLOT_2CH_CH2_INDEX = 500,
    DATA_ID_DIB_DCM224_PWM_FREQUENCY = 501,
    DATA_ID_DIB_DCM224_PWM_DUTY = 502,
    DATA_ID_DIB_DCM224_COUNTERPHASE_FREQUENCY = 503,
    DATA_ID_DIB_DCM224_COUNTERPHASE_DITHERING = 504,
    DATA_ID_DIB_DCM224_PWM_ENABLED = 505,
    DATA_ID_DIB_DCM224_SLOT_DEF_2CH_VIEW = 506,
    DATA_ID_DIB_DCM224_SLOT_2CH_CH1_INDEX = 507,
    DATA_ID_DIB_DCM224_SLOT_2CH_CH2_INDEX = 508,
    DATA_ID_DIB_MIO168_DIN_PINS = 509,
    DATA_ID_DIB_MIO168_DIN_PINS_1_4 = 510,
    DATA_ID_DIB_MIO168_DIN_PINS_5_8 = 511,
    DATA_ID_DIB_MIO168_DIN_NO = 512,
    DATA_ID_DIB_MIO168_DIN_STATE = 513,
    DATA_ID_DIB_MIO168_DIN_RANGE = 514,
    DATA_ID_DIB_MIO168_DIN_LABEL = 515,
    DATA_ID_DIB_MIO168_DIN_LABEL_LABEL = 516,
    DATA_ID_DIB_MIO168_DIN_SPEED = 517,
    DATA_ID_DIB_MIO168_DOUT_PINS = 518,
    DATA_ID_DIB_MIO168_DOUT_PINS_1_4 = 519,
    DATA_ID_DIB_MIO168_DOUT_PINS_5_8 = 520,
    DATA_ID_DIB_MIO168_DOUT_NO = 521,
    DATA_ID_DIB_MIO168_DOUT_STATE = 522,
    DATA_ID_DIB_MIO168_DOUT_LABEL = 523,
    DATA_ID_DIB_MIO168_DOUT_LABEL_LABEL = 524,
    DATA_ID_DIB_MIO168_DOUT_TRIGGER_MODE = 525,
    DATA_ID_DIB_MIO168_DOUT_TRIGGER_IS_INITIATED = 526,
    DATA_ID_DIB_MIO168_DOUT_FUNCTION_LABEL = 527,
    DATA_ID_DIB_MIO168_AIN_CHANNELS = 528,
    DATA_ID_DIB_MIO168_AIN_LABEL = 529,
    DATA_ID_DIB_MIO168_AIN_LABEL_SHORT = 530,
    DATA_ID_DIB_MIO168_AIN_LABEL_LABEL = 531,
    DATA_ID_DIB_MIO168_AIN_VALUE = 532,
    DATA_ID_DIB_MIO168_AIN_MODE = 533,
    DATA_ID_DIB_MIO168_AIN_RANGE = 534,
    DATA_ID_DIB_MIO168_AIN_IS_DLOG_ACTIVE = 535,
    DATA_ID_DIB_MIO168_AIN_MODE_AND_RANGE = 536,
    DATA_ID_DIB_MIO168_AIN_MODE_IS_MULTIPLE_SELECTION_AVAILABLE = 537,
    DATA_ID_DIB_MIO168_AIN_RANGE_IS_MULTIPLE_SELECTION_AVAILABLE = 538,
    DATA_ID_DIB_MIO168_AIN_IS_OVERFLOW = 539,
    DATA_ID_DIB_MIO168_AIN_HAS_POWER_COLUMN = 540,
    DATA_ID_DIB_MIO168_AIN_HAS_P1 = 541,
    DATA_ID_DIB_MIO168_AIN_P1 = 542,
    DATA_ID_DIB_MIO168_AIN_HAS_P2 = 543,
    DATA_ID_DIB_MIO168_AIN_P2 = 544,
    DATA_ID_DIB_MIO168_AIN_HAS_EFFICIENCY = 545,
    DATA_ID_DIB_MIO168_AIN_CALC_EFFICIENCY = 546,
    DATA_ID_DIB_MIO168_AIN_EFFICIENCY = 547,
    DATA_ID_DIB_MIO168_AIN_ACTIVE_POWER = 548,
    DATA_ID_DIB_MIO168_AIN_REACTIVE_POWER = 549,
    DATA_ID_DIB_MIO168_AIN_VOLT_RMS = 550,
    DATA_ID_DIB_MIO168_AIN_CURR_RMS = 551,
    DATA_ID_DIB_MIO168_AIN_WH = 552,
    DATA_ID_DIB_MIO168_AIN_AH = 553,
    DATA_ID_DIB_MIO168_AIN_APPARENT_POWER = 554,
    DATA_ID_DIB_MIO168_AIN_POWER_FACTOR = 555,
    DATA_ID_DIB_MIO168_AIN_NPLC = 556,
    DATA_ID_DIB_MIO168_AIN_APERTURE = 557,
    DATA_ID_DIB_MIO168_AIN_EFFICIENCY_FORMULA = 558,
    DATA_ID_DIB_MIO168_AIN_IS_AUTO_RANGE = 559,
    DATA_ID_DIB_MIO168_AIN_IS_ERROR = 560,
    DATA_ID_DIB_MIO168_IS_NO_AFE = 561,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_ENABLED = 562,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_CHANNEL = 563,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_RUNNINGTIME_H = 564,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_RUNNINGTIME_M = 565,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_RUNNINGTIME_S = 566,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_EFFICIENCY = 567,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_CALC_EFFICIENCY = 568,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_EFFICIENCY_FORMULA = 569,
    DATA_ID_DIB_MIO168_AOUT_CHANNELS = 570,
    DATA_ID_DIB_MIO168_AOUT_LABEL = 571,
    DATA_ID_DIB_MIO168_AOUT_LABEL_SHORT = 572,
    DATA_ID_DIB_MIO168_AOUT_LABEL_LABEL = 573,
    DATA_ID_DIB_MIO168_AOUT_VALUE = 574,
    DATA_ID_DIB_MIO168_AOUT_VALUE_IS_OFF = 575,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_ALLOWED = 576,
    DATA_ID_DIB_MIO168_AOUT_OUTPUT_ENABLED = 577,
    DATA_ID_DIB_MIO168_AOUT_OUTPUT_MODE = 578,
    DATA_ID_DIB_MIO168_AOUT_VOLTAGE_RANGE = 579,
    DATA_ID_DIB_MIO168_AOUT_CURRENT_RANGE = 580,
    DATA_ID_DIB_MIO168_AOUT_CHANNEL_HAS_SETTINGS = 581,
    DATA_ID_DIB_MIO168_AOUT_MODE_AND_RANGE = 582,
    DATA_ID_DIB_MIO168_AOUT_TRIGGER_MODE = 583,
    DATA_ID_DIB_MIO168_AOUT_TRIGGER_IS_INITIATED = 584,
    DATA_ID_DIB_MIO168_AOUT_FUNCTION_LABEL = 585,
    DATA_ID_DIB_MIO168_PWM_CHANNELS = 586,
    DATA_ID_DIB_MIO168_PWM_LABEL = 587,
    DATA_ID_DIB_MIO168_PWM_LABEL_SHORT = 588,
    DATA_ID_DIB_MIO168_PWM_LABEL_LABEL = 589,
    DATA_ID_DIB_MIO168_PWM_FREQ = 590,
    DATA_ID_DIB_MIO168_PWM_DUTY = 591,
    DATA_ID_DIB_MIO168_DIN_HAS_SPEED = 592,
    DATA_ID_DIB_MIO168_AFE_VERSION = 593,
    DATA_ID_DIB_MIO168_PAGER_LIST = 594,
    DATA_ID_DIB_MIO168_PAGER_IS_SELECTED = 595,
    DATA_ID_DIB_MIO168_PAGER_SELECTED_PAGE = 596,
    DATA_ID_DIB_MIO168_SELECTED_PAGE_IN_DEFAULT_VIEW = 597,
    DATA_ID_DIB_MIO168_IS_SETTINGS_PAGE_SELECTED = 598,
    DATA_ID_DIB_SMX46_ROUTES = 599,
    DATA_ID_DIB_SMX46_ROUTE_OPEN = 600,
    DATA_ID_DIB_SMX46_X_LABELS = 601,
    DATA_ID_DIB_SMX46_X_LABEL = 602,
    DATA_ID_DIB_SMX46_Y_LABELS = 603,
    DATA_ID_DIB_SMX46_Y_LABEL = 604,
    DATA_ID_DIB_SMX46_AOUT_CHANNELS = 605,
    DATA_ID_DIB_SMX46_AOUT_VALUE = 606,
    DATA_ID_DIB_SMX46_AOUT_LABEL = 607,
    DATA_ID_DIB_SMX46_AOUT_TRIGGER_MODE = 608,
    DATA_ID_DIB_SMX46_AOUT_TRIGGER_IS_INITIATED = 609,
    DATA_ID_DIB_SMX46_AOUT_FUNCTION_LABEL = 610,
    DATA_ID_DIB_SMX46_RELAY_ON = 611,
    DATA_ID_DIB_SMX46_SIGNAL_RELAY_CYCLES = 612,
    DATA_ID_DIB_SMX46_POWER_RELAY_CYCLES = 613,
    DATA_ID_DIB_PREL6_RELAYS = 614,
    DATA_ID_DIB_PREL6_RELAY_IS_ON = 615,
    DATA_ID_DIB_PREL6_RELAY_LABEL = 616,
    DATA_ID_DIB_PREL6_RELAY_CYCLES = 617,
    DATA_ID_DIB_PREL6_RELAY_LABEL_LABEL = 618,
    DATA_ID_DIB_PREL6_IS_RELAY_1_OR_6 = 619,
    DATA_ID_DIB_MUX14D_P1_RELAYS = 620,
    DATA_ID_DIB_MUX14D_P1_RELAY_LABEL = 621,
    DATA_ID_DIB_MUX14D_P1_RELAY_IS_FIRST = 622,
    DATA_ID_DIB_MUX14D_P1_RELAY_IS_ON = 623,
    DATA_ID_DIB_MUX14D_P1_RELAY_CYCLES = 624,
    DATA_ID_DIB_MUX14D_P1_RELAY_LABEL_LABEL = 625,
    DATA_ID_DIB_MUX14D_P2_RELAYS = 626,
    DATA_ID_DIB_MUX14D_P2_RELAY_LABEL = 627,
    DATA_ID_DIB_MUX14D_P2_RELAY_IS_FIRST = 628,
    DATA_ID_DIB_MUX14D_P2_RELAY_IS_ON = 629,
    DATA_ID_DIB_MUX14D_P2_RELAY_CYCLES = 630,
    DATA_ID_DIB_MUX14D_P2_RELAY_LABEL_LABEL = 631,
    DATA_ID_DIB_MUX14D_EXT_RELAY_IS_ON = 632,
    DATA_ID_DIB_MUX14D_EXT_RELAY_CYCLES = 633,
    DATA_ID_DIB_MUX14D_ADIB1_RELAY_IS_ON = 634,
    DATA_ID_DIB_MUX14D_ADIB1_RELAY_CYCLES = 635,
    DATA_ID_DIB_MUX14D_ADIB2_RELAY_IS_ON = 636,
    DATA_ID_DIB_MUX14D_ADIB2_RELAY_CYCLES = 637,
    DATA_ID_DIB_MUX14D_CJ_TEMP = 638,
    DATA_ID_DIB_MUX14D_MULTIPLE_CONNECTIONS = 639
};

void data_none(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_title_def(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_title_settings(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_output_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_is_cc(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_is_cv(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_u_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value1_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_u_mon(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_u_mon_dac(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_u_limit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value1_limit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_u_edit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_i_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value2_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_i_mon(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_i_mon_dac(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_i_limit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value2_limit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_i_edit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_p_mon(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_other_value_mon(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channels_view_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channels_view_mode_in_default(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channels_view_mode_in_max(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_view_type(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_max_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_max_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value1(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value2(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value3(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ovp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ocp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_opp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_otp_ch(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_otp_aux(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_alert_message(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_alert_message_2(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_alert_message_3(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_edit_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_edit_unit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_edit_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_edit_steps(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_master_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_master_test_result(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_firmware_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_text(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_option1_text(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_option1_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_option2_text(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_option2_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_option3_text(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_option3_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_sign_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_dot_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_unit_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_short_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_temp_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_temp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_on_time_total(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_on_time_last(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_date(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_remark(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_status_ovp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_status_ocp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_status_opp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_status_otp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ovp_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ovp_type(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ovp_level(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ovp_delay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ovp_limit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ocp_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ocp_delay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ocp_limit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ocp_max_current_limit_cause(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_opp_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_opp_level(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_opp_delay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_opp_limit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_otp_installed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_otp_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_otp_level(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_otp_delay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_last_event_type(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_events(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_event_type(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_event_message(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_selected_event_message(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_rsense_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_rprog_installed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_rprog_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_tracking_is_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_tracking_is_allowed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_is_par_ser_coupled_or_tracked(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_coupling_type(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_coupling_is_series(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_on_time_total(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_on_time_last(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_temp_aux_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_temp_aux_otp_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_temp_aux_otp_level(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_temp_aux_otp_delay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_temp_aux_otp_is_tripped(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_temp_aux(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_firmware_ver(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_serial_no(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_scpi_ver(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_cpu(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_fan_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_fan_speed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_board_info_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_board_info_revision(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_date(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_year(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_month(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_day(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_time(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_hour(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_minute(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_second(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_time_zone(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_dst(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_set_page_dirty(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profiles_list(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profiles_auto_recall_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profiles_auto_recall_location(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profile_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profile_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profile_remark(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profile_is_auto_recall_location(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profile_channel_u_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profile_channel_i_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profile_channel_output_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_installed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_and_mqtt_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_connection_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_ip_address(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_dns(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_gateway(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_subnet_mask(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_scpi_port(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_is_connected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_dhcp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_mac(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_output_protection_coupled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_shutdown_when_protection_tripped(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_force_disabling_all_outputs_on_power_up(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_password_is_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_rl_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_sound_is_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_sound_is_click_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_sound_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_view_settings_display_values(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_view_settings_display_value_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_view_settings_display_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_view_settings_scale(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_view_settings_is_custom_scale(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_view_settings_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_view_settings_yt_view_rate(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_encoder_confirmation_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_encoder_moving_up_speed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_encoder_moving_down_speed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_encoder_installed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_display_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_display_brightness(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_trigger_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_trigger_on_list_stop(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_u_trigger_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_i_trigger_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_count(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ramp_and_delay_list(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_dwell(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_dwell_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_voltage(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_voltage_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_current(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_current_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_previous_page_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_next_page_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_cursor(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_insert_menu_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_delete_menu_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_delete_row_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_clear_column_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_delete_rows_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_coupling_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_source(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_trigger_source(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_delay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_initiate_continuously(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_is_initiated(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_is_manual(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_has_support_for_current_dual_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_ranges_supported(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_ranges_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_ranges_auto_ranging(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_ranges_currently_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_text_message(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_serial_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_serial_is_connected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_countdown(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_ramp_countdown(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pins(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pins_inhibit_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_polarity(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_function_name(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_uart_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_uart_baud(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_uart_parity(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_uart_data_bits(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_uart_stop_bits(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ntp_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ntp_server(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_display_background_luminosity_step(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_progress(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_selected_theme(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_short_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_short_title_without_tracking_icon(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_long_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_animations_duration(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_test_result(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_default_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot1_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot2_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot3_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot1_non_mapped_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot2_non_mapped_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot3_non_mapped_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_battery(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_sdcard_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_has_error(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_settings_has_error(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_battery_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_fan_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_fan_speed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_type_uncoupled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_type_parallel(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_type_common_gnd(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_type_split_rails(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_tracking_allowed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_parallel_allowed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_series_allowed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_coupling_enable_tracking_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_active_coupled_led(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_type_series(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupled_or_tracked(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_overlay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channels_with_list_counter_visible(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channels_with_ramp_counter_visible(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_toggle_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_recording(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_history_values(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_recording_ready(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_nondrag_overlay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_single_value_overlay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_multiple_values_overlay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_visible_values(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_visible_value_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_visible_value_div(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_visible_value_offset(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_visible_value_cursor(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_current_time(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_file_length(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_x_axis_offset(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_x_axis_div(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_x_axis_max_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_x_axis_max_value_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_single_page_on_stack(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_show_live_recording(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_view_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_period(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_period_spec(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_duration(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_file_name(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_off_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_files(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_name(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_date_time(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_size(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_has_parent(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_current_directory(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_type(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_open_file_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_upload_file_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_rename_file_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_delete_file_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_opened_image(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_script_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_script_is_started(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_ok_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_host_name(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_host(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_port(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_username(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_password(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_period(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_view_show_labels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_any_coupling_allowed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_split_rails_allowed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_list_counter_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ramp_counter_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_firmware_version(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_browser_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_has_error_settings(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_reset_by_iwdg(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_browser_is_save_dialog(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_storage_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_storage_alarm(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_is_long_message_text(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_event_long_message_overlay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_event_is_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_format(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_format_is_dmy(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_format_is_24h(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_am_pm(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_multi_tracking(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_copy_available(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_rsense_installed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_sort_files_option(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_info_brand(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_info_serial(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_list_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_is_list_view_option_available(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_icon(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_layout(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_description(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_can_show_previous_page(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_has_description(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_image_open_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_image_open_progress(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_alert_message_is_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_async_progress(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_function(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_pwm_frequency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_pwm_duty(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_is_uart_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_voltage_ramp_duration(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_current_ramp_duration(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_output_delay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_ramp_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ramp_and_delay_list_scrollbar_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_in_error(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_view_legend_view_option(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_calibration_point_measured_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_calibration_point_set_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_value_type(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_value_is_voltage(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_point_can_move_to_previous(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_point_can_move_to_next(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_point_can_delete(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_point_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_chart(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_point_can_save(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_chart_zoom(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slots(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_title_max(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_short_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_error_message(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_current_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_device_class(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_keyboard_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channels_is_2col_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_display_test_color_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_has_advanced_options(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_has_firmware_update(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_value_type_is_selectable(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_serial_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_is_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_is_dcpsupply_module(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_user_switch_action(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ntp_refresh_frequency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_is_power_channel(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_has_custom_bitmap(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_custom_bitmap(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_info_with_fw_ver(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_master_info_with_fw_ver(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot1_labels_and_colors_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot2_labels_and_colors_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot3_labels_and_colors_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_colors(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_can_set_default(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_labels_and_colors_page_slot_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_labels_and_colors_page_channel_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_labels_and_colors_is_color_modified(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_items(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_items_num_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_item_is_checked(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_item_channel(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_item_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_items_scrollbar_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_start_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_has_multiple_disk_drives(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_selected_mass_storage_device(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_is_sort_files_option_available(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_preview_overlay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_item_is_available(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_module_is_resync_supported(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_is_calibration_value_source(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_calibration_point_can_edit_set_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_calibration_point_live_measured_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ac_mains(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_is_2ch_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_color_is_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_master_error_message(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_period_has_predefined_values(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_view_selected_tab(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_bookmarks(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_bookmark_x_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_bookmark_text(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_bookmark_is_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_view_is_drawer_open(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_view_is_zoom_in_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_view_is_zoom_out_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_bookmarks_is_scrollbar_visible(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_values_is_scrollbar_visible(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_values(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_value_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_value_is_checked(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_value_is_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_value_is_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_value_offset(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_value_div(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_value_cursor(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_channels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_any_channel_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_channel(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_item_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_selected_item_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_item_is_checked(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_is_max_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_num_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_item_is_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_waveform(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_waveform_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_frequency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_phase_shift(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_amplitude(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_offset(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_duty_cycle(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_canvas(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_has_mode_select(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_has_amplitude_and_offset(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_has_duty_cycle(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_is_freq(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_is_ampl(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_is_dc(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_any_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_overlay_minimized(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_overlay_hidden(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_next_channel_in_max_view_button_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_prev_channel_in_max_view_button_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_toggle_channels_view_mode_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_has_bookmark(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_is_any_channel_active(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_initiate_all(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_ocp_trip_level_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_preview_period(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_preview_overlay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_preview_period_zoom_out_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_preview_period_zoom_in_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_settings_scripting_auto_start_script(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_settings_scripting_auto_start_confirmation(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_settings_scripting_auto_start_script_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_prohibit_output_enable_if_external_voltage_detected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_test_agg_canvas(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_test_touch_canvas(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_test_nema_gfx_canvas(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_debug_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_power_channel_off_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_refresh_rate(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value1_min(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value1_max(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value2_min(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value2_max(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm220_slot_def_2ch_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm220_slot_2ch_ch1_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm220_slot_2ch_ch2_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_pwm_frequency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_pwm_duty(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_counterphase_frequency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_counterphase_dithering(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_pwm_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_slot_def_2ch_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_slot_2ch_ch1_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_slot_2ch_ch2_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_pins(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_pins_1_4(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_pins_5_8(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_no(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_speed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_pins(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_pins_1_4(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_pins_5_8(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_no(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_trigger_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_trigger_is_initiated(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_function_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_channels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_label_short(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_is_dlog_active(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_mode_and_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_mode_is_multiple_selection_available(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_range_is_multiple_selection_available(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_is_overflow(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_has_power_column(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_has_p1(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_p1(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_has_p2(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_p2(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_has_efficiency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_calc_efficiency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_efficiency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_active_power(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_reactive_power(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_volt_rms(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_curr_rms(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_wh(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_ah(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_apparent_power(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_power_factor(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_nplc(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_aperture(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_efficiency_formula(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_is_auto_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_is_error(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_is_no_afe(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_channel(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_runningtime_h(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_runningtime_m(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_runningtime_s(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_efficiency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_calc_efficiency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_efficiency_formula(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_channels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_label_short(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_value_is_off(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_allowed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_output_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_output_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_voltage_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_current_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_channel_has_settings(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_mode_and_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_trigger_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_trigger_is_initiated(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_function_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pwm_channels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pwm_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pwm_label_short(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pwm_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pwm_freq(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pwm_duty(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_has_speed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_afe_version(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pager_list(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pager_is_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pager_selected_page(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_selected_page_in_default_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_is_settings_page_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_routes(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_route_open(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_x_labels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_x_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_y_labels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_y_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_aout_channels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_aout_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_aout_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_aout_trigger_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_aout_trigger_is_initiated(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_aout_function_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_relay_on(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_signal_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_power_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_prel6_relays(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_prel6_relay_is_on(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_prel6_relay_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_prel6_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_prel6_relay_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_prel6_is_relay_1_or_6(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p1_relays(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p1_relay_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p1_relay_is_first(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p1_relay_is_on(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p1_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p1_relay_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p2_relays(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p2_relay_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p2_relay_is_first(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p2_relay_is_on(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p2_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p2_relay_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_ext_relay_is_on(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_ext_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_adib1_relay_is_on(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_adib1_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_adib2_relay_is_on(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_adib2_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_cj_temp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_multiple_connections(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);

typedef void (*DataOperationsFunction)(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value);

extern DataOperationsFunction g_dataOperationsFunctions[];

enum ActionsEnum {
    ACTION_ID_NONE = 0,
    ACTION_ID_SHOW_SLOT_SETTINGS = 1,
    ACTION_ID_TOGGLE_SLOT_MAX_VIEW = 2,
    ACTION_ID_SHOW_MAIN_PAGE = 3,
    ACTION_ID_CHANNEL_TOGGLE_OUTPUT = 4,
    ACTION_ID_EDIT = 5,
    ACTION_ID_EXIT_EDIT_MODE = 6,
    ACTION_ID_KEYPAD_KEY = 7,
    ACTION_ID_KEYPAD_SPACE = 8,
    ACTION_ID_KEYPAD_BACK = 9,
    ACTION_ID_KEYPAD_CLEAR = 10,
    ACTION_ID_TOGGLE_KEYPAD_MODE = 11,
    ACTION_ID_KEYPAD_OK = 12,
    ACTION_ID_KEYPAD_CANCEL = 13,
    ACTION_ID_KEYPAD_SIGN = 14,
    ACTION_ID_KEYPAD_UNIT = 15,
    ACTION_ID_KEYPAD_OPTION1 = 16,
    ACTION_ID_KEYPAD_OPTION2 = 17,
    ACTION_ID_YES = 18,
    ACTION_ID_NO = 19,
    ACTION_ID_OK = 20,
    ACTION_ID_CANCEL = 21,
    ACTION_ID_LATER = 22,
    ACTION_ID_STAND_BY = 23,
    ACTION_ID_SHOW_PREVIOUS_PAGE = 24,
    ACTION_ID_SHOW_EVENT_QUEUE = 25,
    ACTION_ID_SHOW_SYS_SETTINGS = 26,
    ACTION_ID_SHOW_SYS_SETTINGS_TRIGGER = 27,
    ACTION_ID_SHOW_SYS_SETTINGS_IO = 28,
    ACTION_ID_SHOW_SYS_SETTINGS_DATE_TIME = 29,
    ACTION_ID_SHOW_SYS_SETTINGS_DISPLAY = 30,
    ACTION_ID_SHOW_SYS_SETTINGS_SERIAL = 31,
    ACTION_ID_SHOW_SYS_SETTINGS_ETHERNET = 32,
    ACTION_ID_SHOW_SYS_SETTINGS_PROTECTIONS = 33,
    ACTION_ID_SHOW_SYS_SETTINGS_AUX_OTP = 34,
    ACTION_ID_SHOW_SYS_SETTINGS_SOUND = 35,
    ACTION_ID_SHOW_SYS_SETTINGS_ENCODER = 36,
    ACTION_ID_SHOW_SYS_INFO = 37,
    ACTION_ID_SHOW_CH_SETTINGS = 38,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OCP = 39,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OVP = 40,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OPP = 41,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OTP = 42,
    ACTION_ID_SHOW_CH_SETTINGS_TRIGGER = 43,
    ACTION_ID_SHOW_CH_SETTINGS_LISTS = 44,
    ACTION_ID_SHOW_CH_SETTINGS_ADV_OPTIONS = 45,
    ACTION_ID_SHOW_CH_SETTINGS_ADV_RANGES = 46,
    ACTION_ID_SHOW_CH_SETTINGS_ADV_VIEW = 47,
    ACTION_ID_SHOW_CH_SETTINGS_INFO = 48,
    ACTION_ID_SHOW_CH_SETTINGS_CAL = 49,
    ACTION_ID_EDIT_CALIBRATION_PASSWORD = 50,
    ACTION_ID_CH_SETTINGS_CALIBRATION_START_CALIBRATION = 51,
    ACTION_ID_CH_SETTINGS_CALIBRATION_TOGGLE_ENABLE = 52,
    ACTION_ID_CH_SETTINGS_PROT_CLEAR = 53,
    ACTION_ID_CH_SETTINGS_PROT_TOGGLE_STATE = 54,
    ACTION_ID_CH_SETTINGS_PROT_TOGGLE_TYPE = 55,
    ACTION_ID_CH_SETTINGS_PROT_EDIT_LIMIT = 56,
    ACTION_ID_CH_SETTINGS_PROT_EDIT_LEVEL = 57,
    ACTION_ID_CH_SETTINGS_PROT_EDIT_DELAY = 58,
    ACTION_ID_SET = 59,
    ACTION_ID_DISCARD = 60,
    ACTION_ID_EDIT_FIELD = 61,
    ACTION_ID_CH_SETTINGS_ADV_REMOTE_TOGGLE_SENSE = 62,
    ACTION_ID_CH_SETTINGS_ADV_REMOTE_TOGGLE_PROGRAMMING = 63,
    ACTION_ID_DATE_TIME_SELECT_DST_RULE = 64,
    ACTION_ID_SHOW_USER_PROFILES = 65,
    ACTION_ID_SHOW_USER_PROFILE_SETTINGS = 66,
    ACTION_ID_PROFILES_TOGGLE_AUTO_RECALL = 67,
    ACTION_ID_PROFILE_TOGGLE_IS_AUTO_RECALL_LOCATION = 68,
    ACTION_ID_PROFILE_RECALL = 69,
    ACTION_ID_PROFILE_SAVE = 70,
    ACTION_ID_PROFILE_DELETE = 71,
    ACTION_ID_PROFILE_EDIT_REMARK = 72,
    ACTION_ID_TOGGLE_CHANNELS_VIEW_MODE = 73,
    ACTION_ID_ETHERNET_TOGGLE = 74,
    ACTION_ID_MQTT_TOGGLE = 75,
    ACTION_ID_ETHERNET_TOGGLE_DHCP = 76,
    ACTION_ID_ETHERNET_EDIT_MAC_ADDRESS = 77,
    ACTION_ID_ETHERNET_EDIT_STATIC_ADDRESS = 78,
    ACTION_ID_ETHERNET_EDIT_IP_ADDRESS = 79,
    ACTION_ID_ETHERNET_EDIT_DNS = 80,
    ACTION_ID_ETHERNET_EDIT_GATEWAY = 81,
    ACTION_ID_ETHERNET_EDIT_SUBNET_MASK = 82,
    ACTION_ID_ETHERNET_EDIT_SCPI_PORT = 83,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_TOGGLE_OUTPUT_PROTECTION_COUPLE = 84,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_TOGGLE_SHUTDOWN_WHEN_PROTECTION_TRIPPED = 85,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_TOGGLE_FORCE_DISABLING_ALL_OUTPUTS_ON_POWER_UP = 86,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_TOGGLE_STATE = 87,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_EDIT_LEVEL = 88,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_EDIT_DELAY = 89,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_CLEAR = 90,
    ACTION_ID_EDIT_SYSTEM_PASSWORD = 91,
    ACTION_ID_SYS_FRONT_PANEL_LOCK = 92,
    ACTION_ID_SYS_FRONT_PANEL_UNLOCK = 93,
    ACTION_ID_SYS_SETTINGS_SOUND_TOGGLE = 94,
    ACTION_ID_SYS_SETTINGS_SOUND_TOGGLE_CLICK = 95,
    ACTION_ID_CH_SETTINGS_ADV_VIEW_EDIT = 96,
    ACTION_ID_SYS_SETTINGS_ENCODER_TOGGLE_CONFIRMATION_MODE = 97,
    ACTION_ID_TURN_DISPLAY_OFF = 98,
    ACTION_ID_CH_SETTINGS_TRIGGER_EDIT_TRIGGER_MODE = 99,
    ACTION_ID_CH_SETTINGS_LISTS_EDIT_LIST_COUNT = 100,
    ACTION_ID_CH_SETTINGS_LISTS_EDIT_ON_LIST_STOP = 101,
    ACTION_ID_CHANNEL_LISTS_PREVIOUS_PAGE = 102,
    ACTION_ID_CHANNEL_LISTS_NEXT_PAGE = 103,
    ACTION_ID_CHANNEL_LISTS_EDIT = 104,
    ACTION_ID_SHOW_CHANNEL_LISTS_INSERT_MENU = 105,
    ACTION_ID_SHOW_CHANNEL_LISTS_DELETE_MENU = 106,
    ACTION_ID_CHANNEL_LISTS_INSERT_ROW_ABOVE = 107,
    ACTION_ID_CHANNEL_LISTS_INSERT_ROW_BELOW = 108,
    ACTION_ID_CHANNEL_LISTS_DELETE_ROW = 109,
    ACTION_ID_CHANNEL_LISTS_CLEAR_COLUMN = 110,
    ACTION_ID_CHANNEL_LISTS_DELETE_ROWS = 111,
    ACTION_ID_CHANNEL_LISTS_DELETE_ALL = 112,
    ACTION_ID_TRIGGER_SELECT_SOURCE = 113,
    ACTION_ID_TRIGGER_EDIT_DELAY = 114,
    ACTION_ID_TRIGGER_TOGGLE_INITIATE_CONTINUOUSLY = 115,
    ACTION_ID_TRIGGER_GENERATE_MANUAL = 116,
    ACTION_ID_TRIGGER_SHOW_GENERAL_SETTINGS = 117,
    ACTION_ID_SHOW_STAND_BY_MENU = 118,
    ACTION_ID_RESET = 119,
    ACTION_ID_CH_SETTINGS_ADV_RANGES_SELECT_MODE = 120,
    ACTION_ID_CH_SETTINGS_ADV_RANGES_TOGGLE_AUTO_RANGING = 121,
    ACTION_ID_IO_PIN_TOGGLE_POLARITY = 122,
    ACTION_ID_IO_PIN_SELECT_FUNCTION = 123,
    ACTION_ID_IO_PIN_SELECT_UART_MODE = 124,
    ACTION_ID_IO_PIN_SELECT_UART_BAUD = 125,
    ACTION_ID_IO_PIN_SELECT_UART_PARITY = 126,
    ACTION_ID_IO_PIN_SELECT_UART_DATA_BITS = 127,
    ACTION_ID_IO_PIN_SELECT_UART_STOP_BITS = 128,
    ACTION_ID_NTP_TOGGLE = 129,
    ACTION_ID_NTP_EDIT_SERVER = 130,
    ACTION_ID_SELECT_THEME = 131,
    ACTION_ID_TOGGLE_CHANNELS_MAX_VIEW = 132,
    ACTION_ID_EDIT_ANIMATIONS_DURATION = 133,
    ACTION_ID_RESTART = 134,
    ACTION_ID_USER_SWITCH_CLICKED = 135,
    ACTION_ID_IO_PIN_TOGGLE_STATE = 136,
    ACTION_ID_SYS_SETTINGS_FAN_TOGGLE_MODE = 137,
    ACTION_ID_SYS_SETTINGS_FAN_EDIT_SPEED = 138,
    ACTION_ID_SHOW_SYS_SETTINGS_TRACKING = 139,
    ACTION_ID_SHOW_SYS_SETTINGS_COUPLING = 140,
    ACTION_ID_SET_COUPLING_UNCOUPLED = 141,
    ACTION_ID_SET_COUPLING_PARALLEL = 142,
    ACTION_ID_SET_COUPLING_SERIES = 143,
    ACTION_ID_SET_COUPLING_COMMON_GND = 144,
    ACTION_ID_SET_COUPLING_SPLIT_RAILS = 145,
    ACTION_ID_TOGGLE_CHANNEL_TRACKING = 146,
    ACTION_ID_TOGGLE_ENABLE_TRACKING_MODE_IN_COUPLING = 147,
    ACTION_ID_DRAG_OVERLAY = 148,
    ACTION_ID_DLOG_TOGGLE = 149,
    ACTION_ID_SHOW_DLOG_VIEW = 150,
    ACTION_ID_SELECT_USER_SWITCH_ACTION = 151,
    ACTION_ID_SHOW_FILE_MANAGER = 152,
    ACTION_ID_FILE_MANAGER_SELECT_FILE = 153,
    ACTION_ID_FILE_MANAGER_GO_TO_PARENT = 154,
    ACTION_ID_FILE_MANAGER_OPEN_FILE = 155,
    ACTION_ID_FILE_MANAGER_UPLOAD_FILE = 156,
    ACTION_ID_FILE_MANAGER_RENAME_FILE = 157,
    ACTION_ID_FILE_MANAGER_DELETE_FILE = 158,
    ACTION_ID_SHOW_DLOG_PARAMS = 159,
    ACTION_ID_DLOG_EDIT_PERIOD = 160,
    ACTION_ID_DLOG_EDIT_DURATION = 161,
    ACTION_ID_DLOG_EDIT_FILE_NAME = 162,
    ACTION_ID_DLOG_VIEW_TOGGLE_DRAWER = 163,
    ACTION_ID_FILE_MANAGER_SORT_BY = 164,
    ACTION_ID_DLOG_AUTO_SCALE = 165,
    ACTION_ID_DLOG_UPLOAD = 166,
    ACTION_ID_ETHERNET_EDIT_HOST_NAME = 167,
    ACTION_ID_MQTT_EDIT_HOST = 168,
    ACTION_ID_MQTT_EDIT_PORT = 169,
    ACTION_ID_MQTT_EDIT_USERNAME = 170,
    ACTION_ID_MQTT_EDIT_PASSWORD = 171,
    ACTION_ID_MQTT_EDIT_PERIOD = 172,
    ACTION_ID_SHOW_SYS_SETTINGS_MQTT = 173,
    ACTION_ID_DLOG_SCALE_TO_FIT = 174,
    ACTION_ID_DLOG_VIEW_TOGGLE_LABELS = 175,
    ACTION_ID_DLOG_VIEW_SELECT_VISIBLE_VALUE = 176,
    ACTION_ID_CHANNEL_UPDATE_FIRMWARE = 177,
    ACTION_ID_SHUTDOWN = 178,
    ACTION_ID_SHOW_CHANNEL_LISTS_FILE_MENU = 179,
    ACTION_ID_CHANNEL_LISTS_FILE_IMPORT = 180,
    ACTION_ID_CHANNEL_LISTS_FILE_EXPORT = 181,
    ACTION_ID_FILE_MANAGER_NEW_FILE = 182,
    ACTION_ID_PROFILE_IMPORT = 183,
    ACTION_ID_PROFILE_EXPORT = 184,
    ACTION_ID_EVENT_QUEUE_FILTER = 185,
    ACTION_ID_EVENT_QUEUE_SELECT_EVENT = 186,
    ACTION_ID_DATE_TIME_SELECT_FORMAT = 187,
    ACTION_ID_DATE_TIME_TOGGLE_AM_PM = 188,
    ACTION_ID_EDIT_NO_FOCUS = 189,
    ACTION_ID_UNTRACK_ALL = 190,
    ACTION_ID_CH_SETTINGS_COPY = 191,
    ACTION_ID_SHOW_SYS_SETTINGS_ETHERNET_ERROR = 192,
    ACTION_ID_FILE_MANAGER_SELECT_LIST_VIEW = 193,
    ACTION_ID_SHOW_SYS_SETTINGS_RAMP_AND_DELAY = 194,
    ACTION_ID_CHANNEL_TOGGLE_RAMP_STATE = 195,
    ACTION_ID_DLOG_VIEW_SELECT_LEGEND_VIEW_OPTION = 196,
    ACTION_ID_SELECT_CHANNEL_CALIBRATION_VALUE_TYPE = 197,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_NEXT = 198,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_PREVIOUS = 199,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_DELETE = 200,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_SAVE = 201,
    ACTION_ID_CHANNEL_CALIBRATION_CHART_ZOOM = 202,
    ACTION_ID_CH_SETTINGS_CALIBRATION_VIEW_POINTS = 203,
    ACTION_ID_SELECT_USB_MODE = 204,
    ACTION_ID_SELECT_USB_DEVICE_CLASS = 205,
    ACTION_ID_TOGGLE_DISPLAY_TEST_COLOR_INDEX = 206,
    ACTION_ID_SHOW_DISPLAY_TEST_PAGE = 207,
    ACTION_ID_EDIT_NTP_REFRESH_FREQUENCY = 208,
    ACTION_ID_KEYPAD_OPTION3 = 209,
    ACTION_ID_SHOW_LABELS_AND_COLORS = 210,
    ACTION_ID_CHANGE_SLOT_LABEL = 211,
    ACTION_ID_CHANGE_CHANNEL_LABEL = 212,
    ACTION_ID_SHOW_CHANNEL_COLOR_PICKER = 213,
    ACTION_ID_PICK_COLOR = 214,
    ACTION_ID_KEYPAD_SET_DEFAULT = 215,
    ACTION_ID_SHOW_SLOT_COLOR_PICKER = 216,
    ACTION_ID_PICK_DEFAULT_COLOR = 217,
    ACTION_ID_DLOG_ITEM_TOGGLE = 218,
    ACTION_ID_DLOG_TRIGGER_SELECT_SOURCE = 219,
    ACTION_ID_SELECT_MASS_STORAGE_DEVICE = 220,
    ACTION_ID_MODULE_RESYNC = 221,
    ACTION_ID_SELECT_AC_MAINS = 222,
    ACTION_ID_CH_SETTINGS_OVP_PROT_CLEAR = 223,
    ACTION_ID_CH_SETTINGS_OCP_PROT_CLEAR = 224,
    ACTION_ID_CH_SETTINGS_OPP_PROT_CLEAR = 225,
    ACTION_ID_CH_SETTINGS_OTP_PROT_CLEAR = 226,
    ACTION_ID_DLOG_PERIOD_SELECT_PREDEFINED_VALUE = 227,
    ACTION_ID_DLOG_VIEW_SELECT_BOOKMARKS_TAB = 228,
    ACTION_ID_DLOG_VIEW_SELECT_OPTIONS_TAB = 229,
    ACTION_ID_DLOG_VIEW_SELECT_BOOKMARK = 230,
    ACTION_ID_DLOG_VIEW_ZOOM_IN = 231,
    ACTION_ID_DLOG_VIEW_ZOOM_OUT = 232,
    ACTION_ID_DLOG_VIEW_SELECT_Y_VALUES_TAB = 233,
    ACTION_ID_DLOG_VIEW_SELECT_Y_VALUE = 234,
    ACTION_ID_DLOG_VIEW_TOGGLE_Y_VALUE_VISIBLE = 235,
    ACTION_ID_SCROLL = 236,
    ACTION_ID_SHOW_PINOUT = 237,
    ACTION_ID_SHOW_SYS_SETTINGS_FUNCTION_GENERATOR = 238,
    ACTION_ID_FUNCTION_GENERATOR_SELECT_WAVEFORM = 239,
    ACTION_ID_FUNCTION_GENERATOR_ITEM_TOGGLE_SELECTED = 240,
    ACTION_ID_FUNCTION_GENERATOR_ITEM_TOGGLE_CHECKED = 241,
    ACTION_ID_FUNCTION_GENERATOR_SELECT_CHANNELS = 242,
    ACTION_ID_FUNCTION_GENERATOR_MODE_SELECT_MODE = 243,
    ACTION_ID_SHOW_SYS_SETTINGS_FUNCTION_GENERATOR_SELECT_CHANNEL = 244,
    ACTION_ID_TRIGGER_MANUALLY = 245,
    ACTION_ID_FUNCTION_GENERATOR_TRIGGER = 246,
    ACTION_ID_FUNCTION_GENERATOR_TOGGLE_FREQ = 247,
    ACTION_ID_FUNCTION_GENERATOR_TOGGLE_AMPL = 248,
    ACTION_ID_FUNCTION_GENERATOR_DESELECT_ALL = 249,
    ACTION_ID_TOGGLE_OVERLAY_MINIMIZED = 250,
    ACTION_ID_HIDE_OVERLAY = 251,
    ACTION_ID_SHOW_OVERLAY = 252,
    ACTION_ID_HIDE_OVERLAY_LONG_TOUCH = 253,
    ACTION_ID_SHOW_NEXT_CHANNEL_IN_MAX_VIEW = 254,
    ACTION_ID_SHOW_PREV_CHANNEL_IN_MAX_VIEW = 255,
    ACTION_ID_FUNCTION_GENERATOR_SHOW_PREVIOUS_PAGE = 256,
    ACTION_ID_TRIGGER_TOGGLE_INITIATE_ALL = 257,
    ACTION_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_IN = 258,
    ACTION_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_OUT = 259,
    ACTION_ID_FUNCTION_GENERATOR_TOGGLE_SELECTED_ITEM = 260,
    ACTION_ID_SHOW_SYS_SETTINGS_SCRIPTING = 261,
    ACTION_ID_SYS_SETTINGS_SCRIPTING_SELECT_AUTO_START_SCRIPT = 262,
    ACTION_ID_SYS_SETTINGS_SCRIPTING_TOGGLE_AUTO_START_CONFIRMATION = 263,
    ACTION_ID_SYS_SETTINGS_SCRIPTING_CLEAR_AUTO_START_SCRIPT = 264,
    ACTION_ID_TOGGLE_SYS_PROHIBIT_OUTPUT_ENABLE_IF_EXTERNAL_VOLTAGE_DETECTED = 265,
    ACTION_ID_DIB_DCM224_CH_SETTINGS_ADV_TOGGLE_COUNTERPHASE_DITHERING = 266,
    ACTION_ID_DIB_DCM224_CH_SETTINGS_ADV_TOGGLE_PWM_ENABLED = 267,
    ACTION_ID_DIB_MIO168_DIN_SHOW_CONFIGURATION = 268,
    ACTION_ID_DIB_MIO168_DIN_SELECT_RANGE = 269,
    ACTION_ID_DIB_MIO168_DIN_SELECT_SPEED = 270,
    ACTION_ID_DIB_MIO168_DOUT_TOGGLE_STATE = 271,
    ACTION_ID_DIB_MIO168_DOUT_SELECT_TRIGGER_MODE = 272,
    ACTION_ID_DIB_MIO168_DOUT_SHOW_CONFIGURATION = 273,
    ACTION_ID_DIB_MIO168_DOUT_SHOW_FUNCTION = 274,
    ACTION_ID_DIB_MIO168_AIN_SHOW_CONFIGURATION = 275,
    ACTION_ID_DIB_MIO168_AIN_SELECT_MODE = 276,
    ACTION_ID_DIB_MIO168_AIN_SELECT_RANGE = 277,
    ACTION_ID_DIB_MIO168_AIN_CHANGE_LABEL = 278,
    ACTION_ID_DIB_MIO168_AIN_SELECT_MODE_AND_RANGE = 279,
    ACTION_ID_DIB_MIO168_AIN_TOGGLE_EFFICIENCY_FORMULA = 280,
    ACTION_ID_DIB_MIO168_AOUT_TOGGLE_OUTPUT_ENABLED = 281,
    ACTION_ID_DIB_MIO168_AOUT_SELECT_OUTPUT_MODE = 282,
    ACTION_ID_DIB_MIO168_AOUT_SELECT_VOLTAGE_RANGE = 283,
    ACTION_ID_DIB_MIO168_AOUT_SELECT_CURRENT_RANGE = 284,
    ACTION_ID_DIB_MIO168_AOUT_SELECT_MODE_AND_RANGE = 285,
    ACTION_ID_DIB_MIO168_AOUT_SHOW_CONFIGURATION = 286,
    ACTION_ID_DIB_MIO168_AOUT_CHANGE_LABEL = 287,
    ACTION_ID_DIB_MIO168_AOUT_SELECT_TRIGGER_MODE = 288,
    ACTION_ID_DIB_MIO168_AOUT_SHOW_FUNCTION = 289,
    ACTION_ID_DIB_MIO168_SHOW_INFO = 290,
    ACTION_ID_DIB_MIO168_SHOW_CALIBRATION = 291,
    ACTION_ID_DIB_MIO168_SHOW_CHANNEL_LABELS = 292,
    ACTION_ID_DIB_MIO168_SHOW_DIN_CHANNEL_LABELS = 293,
    ACTION_ID_DIB_MIO168_SHOW_DOUT_CHANNEL_LABELS = 294,
    ACTION_ID_DIB_MIO168_CHANGE_DIN_LABEL = 295,
    ACTION_ID_DIB_MIO168_CHANGE_DOUT_LABEL = 296,
    ACTION_ID_DIB_MIO168_PWM_CHANGE_LABEL = 297,
    ACTION_ID_DIB_MIO168_PAGER_SELECT_PAGE = 298,
    ACTION_ID_DIB_MIO168_SHOW_SLOT_SETTINGS_IN_MAX_VIEW = 299,
    ACTION_ID_DIB_MIO168_SELECT_PAGE_IN_DEFAULT_VIEW = 300,
    ACTION_ID_DIB_MIO168_AIN_TOGGLE_AC_ANALYSIS = 301,
    ACTION_ID_DIB_MIO168_AIN_AC_ANALYSIS_TOGGLE_CHANNEL = 302,
    ACTION_ID_DIB_MIO168_AIN_AC_ANALYSIS_TOGGLE_EFFICIENCY = 303,
    ACTION_ID_DIB_SMX46_TOGGLE_ROUTE = 304,
    ACTION_ID_DIB_SMX46_TOGGLE_RELAY = 305,
    ACTION_ID_DIB_SMX46_SHOW_CONFIGURE_ROUTES = 306,
    ACTION_ID_DIB_SMX46_CLEAR_ALL_ROUTES = 307,
    ACTION_ID_DIB_SMX46_CLEAR_ALL_LABELS = 308,
    ACTION_ID_DIB_SMX46_SHOW_INFO = 309,
    ACTION_ID_DIB_SMX46_SHOW_RELAY_CYCLES = 310,
    ACTION_ID_DIB_SMX46_EDIT_Y_LABEL = 311,
    ACTION_ID_DIB_SMX46_EDIT_X_LABEL = 312,
    ACTION_ID_DIB_SMX46_CHANGE_SUBCHANNEL_LABEL = 313,
    ACTION_ID_DIB_SMX46_AOUT_SHOW_CONFIGURATION = 314,
    ACTION_ID_DIB_SMX46_AOUT_SELECT_TRIGGER_MODE = 315,
    ACTION_ID_DIB_SMX46_AOUT_SHOW_FUNCTION = 316,
    ACTION_ID_DIB_SMX46_AOUT_SHOW_CALIBRATION = 317,
    ACTION_ID_DIB_PREL6_TOGGLE_RELAY = 318,
    ACTION_ID_DIB_PREL6_SHOW_RELAY_LABELS = 319,
    ACTION_ID_DIB_PREL6_CHANGE_RELAY_LABEL = 320,
    ACTION_ID_DIB_PREL6_SHOW_INFO = 321,
    ACTION_ID_DIB_MUX14D_TOGGLE_P1_RELAY = 322,
    ACTION_ID_DIB_MUX14D_CHANGE_P1_RELAY_LABEL = 323,
    ACTION_ID_DIB_MUX14D_TOGGLE_P2_RELAY = 324,
    ACTION_ID_DIB_MUX14D_CHANGE_P2_RELAY_LABEL = 325,
    ACTION_ID_DIB_MUX14D_TOGGLE_EXT_RELAY = 326,
    ACTION_ID_DIB_MUX14D_TOGGLE_ADIB1_RELAY = 327,
    ACTION_ID_DIB_MUX14D_TOGGLE_ADIB2_RELAY = 328,
    ACTION_ID_DIB_MUX14D_SHOW_RELAY_LABELS = 329,
    ACTION_ID_DIB_MUX14D_SHOW_INFO = 330,
    ACTION_ID_DIB_MUX14D_SHOW_RELAY_CYCLES = 331,
    ACTION_ID_DIB_MUX14D_TOGGLE_MULTIPLE_CONNECTIONS = 332
};

void action_show_slot_settings();
void action_toggle_slot_max_view();
void action_show_main_page();
void action_channel_toggle_output();
void action_edit();
void action_exit_edit_mode();
void action_keypad_key();
void action_keypad_space();
void action_keypad_back();
void action_keypad_clear();
void action_toggle_keypad_mode();
void action_keypad_ok();
void action_keypad_cancel();
void action_keypad_sign();
void action_keypad_unit();
void action_keypad_option1();
void action_keypad_option2();
void action_yes();
void action_no();
void action_ok();
void action_cancel();
void action_later();
void action_stand_by();
void action_show_previous_page();
void action_show_event_queue();
void action_show_sys_settings();
void action_show_sys_settings_trigger();
void action_show_sys_settings_io();
void action_show_sys_settings_date_time();
void action_show_sys_settings_display();
void action_show_sys_settings_serial();
void action_show_sys_settings_ethernet();
void action_show_sys_settings_protections();
void action_show_sys_settings_aux_otp();
void action_show_sys_settings_sound();
void action_show_sys_settings_encoder();
void action_show_sys_info();
void action_show_ch_settings();
void action_show_ch_settings_prot_ocp();
void action_show_ch_settings_prot_ovp();
void action_show_ch_settings_prot_opp();
void action_show_ch_settings_prot_otp();
void action_show_ch_settings_trigger();
void action_show_ch_settings_lists();
void action_show_ch_settings_adv_options();
void action_show_ch_settings_adv_ranges();
void action_show_ch_settings_adv_view();
void action_show_ch_settings_info();
void action_show_ch_settings_cal();
void action_edit_calibration_password();
void action_ch_settings_calibration_start_calibration();
void action_ch_settings_calibration_toggle_enable();
void action_ch_settings_prot_clear();
void action_ch_settings_prot_toggle_state();
void action_ch_settings_prot_toggle_type();
void action_ch_settings_prot_edit_limit();
void action_ch_settings_prot_edit_level();
void action_ch_settings_prot_edit_delay();
void action_set();
void action_discard();
void action_edit_field();
void action_ch_settings_adv_remote_toggle_sense();
void action_ch_settings_adv_remote_toggle_programming();
void action_date_time_select_dst_rule();
void action_show_user_profiles();
void action_show_user_profile_settings();
void action_profiles_toggle_auto_recall();
void action_profile_toggle_is_auto_recall_location();
void action_profile_recall();
void action_profile_save();
void action_profile_delete();
void action_profile_edit_remark();
void action_toggle_channels_view_mode();
void action_ethernet_toggle();
void action_mqtt_toggle();
void action_ethernet_toggle_dhcp();
void action_ethernet_edit_mac_address();
void action_ethernet_edit_static_address();
void action_ethernet_edit_ip_address();
void action_ethernet_edit_dns();
void action_ethernet_edit_gateway();
void action_ethernet_edit_subnet_mask();
void action_ethernet_edit_scpi_port();
void action_sys_settings_protections_toggle_output_protection_couple();
void action_sys_settings_protections_toggle_shutdown_when_protection_tripped();
void action_sys_settings_protections_toggle_force_disabling_all_outputs_on_power_up();
void action_sys_settings_protections_aux_otp_toggle_state();
void action_sys_settings_protections_aux_otp_edit_level();
void action_sys_settings_protections_aux_otp_edit_delay();
void action_sys_settings_protections_aux_otp_clear();
void action_edit_system_password();
void action_sys_front_panel_lock();
void action_sys_front_panel_unlock();
void action_sys_settings_sound_toggle();
void action_sys_settings_sound_toggle_click();
void action_ch_settings_adv_view_edit();
void action_sys_settings_encoder_toggle_confirmation_mode();
void action_turn_display_off();
void action_ch_settings_trigger_edit_trigger_mode();
void action_ch_settings_lists_edit_list_count();
void action_ch_settings_lists_edit_on_list_stop();
void action_channel_lists_previous_page();
void action_channel_lists_next_page();
void action_channel_lists_edit();
void action_show_channel_lists_insert_menu();
void action_show_channel_lists_delete_menu();
void action_channel_lists_insert_row_above();
void action_channel_lists_insert_row_below();
void action_channel_lists_delete_row();
void action_channel_lists_clear_column();
void action_channel_lists_delete_rows();
void action_channel_lists_delete_all();
void action_trigger_select_source();
void action_trigger_edit_delay();
void action_trigger_toggle_initiate_continuously();
void action_trigger_generate_manual();
void action_trigger_show_general_settings();
void action_show_stand_by_menu();
void action_reset();
void action_ch_settings_adv_ranges_select_mode();
void action_ch_settings_adv_ranges_toggle_auto_ranging();
void action_io_pin_toggle_polarity();
void action_io_pin_select_function();
void action_io_pin_select_uart_mode();
void action_io_pin_select_uart_baud();
void action_io_pin_select_uart_parity();
void action_io_pin_select_uart_data_bits();
void action_io_pin_select_uart_stop_bits();
void action_ntp_toggle();
void action_ntp_edit_server();
void action_select_theme();
void action_toggle_channels_max_view();
void action_edit_animations_duration();
void action_restart();
void action_user_switch_clicked();
void action_io_pin_toggle_state();
void action_sys_settings_fan_toggle_mode();
void action_sys_settings_fan_edit_speed();
void action_show_sys_settings_tracking();
void action_show_sys_settings_coupling();
void action_set_coupling_uncoupled();
void action_set_coupling_parallel();
void action_set_coupling_series();
void action_set_coupling_common_gnd();
void action_set_coupling_split_rails();
void action_toggle_channel_tracking();
void action_toggle_enable_tracking_mode_in_coupling();
void action_drag_overlay();
void action_dlog_toggle();
void action_show_dlog_view();
void action_select_user_switch_action();
void action_show_file_manager();
void action_file_manager_select_file();
void action_file_manager_go_to_parent();
void action_file_manager_open_file();
void action_file_manager_upload_file();
void action_file_manager_rename_file();
void action_file_manager_delete_file();
void action_show_dlog_params();
void action_dlog_edit_period();
void action_dlog_edit_duration();
void action_dlog_edit_file_name();
void action_dlog_view_toggle_drawer();
void action_file_manager_sort_by();
void action_dlog_auto_scale();
void action_dlog_upload();
void action_ethernet_edit_host_name();
void action_mqtt_edit_host();
void action_mqtt_edit_port();
void action_mqtt_edit_username();
void action_mqtt_edit_password();
void action_mqtt_edit_period();
void action_show_sys_settings_mqtt();
void action_dlog_scale_to_fit();
void action_dlog_view_toggle_labels();
void action_dlog_view_select_visible_value();
void action_channel_update_firmware();
void action_shutdown();
void action_show_channel_lists_file_menu();
void action_channel_lists_file_import();
void action_channel_lists_file_export();
void action_file_manager_new_file();
void action_profile_import();
void action_profile_export();
void action_event_queue_filter();
void action_event_queue_select_event();
void action_date_time_select_format();
void action_date_time_toggle_am_pm();
void action_edit_no_focus();
void action_untrack_all();
void action_ch_settings_copy();
void action_show_sys_settings_ethernet_error();
void action_file_manager_select_list_view();
void action_show_sys_settings_ramp_and_delay();
void action_channel_toggle_ramp_state();
void action_dlog_view_select_legend_view_option();
void action_select_channel_calibration_value_type();
void action_channel_calibration_point_next();
void action_channel_calibration_point_previous();
void action_channel_calibration_point_delete();
void action_channel_calibration_point_save();
void action_channel_calibration_chart_zoom();
void action_ch_settings_calibration_view_points();
void action_select_usb_mode();
void action_select_usb_device_class();
void action_toggle_display_test_color_index();
void action_show_display_test_page();
void action_edit_ntp_refresh_frequency();
void action_keypad_option3();
void action_show_labels_and_colors();
void action_change_slot_label();
void action_change_channel_label();
void action_show_channel_color_picker();
void action_pick_color();
void action_keypad_set_default();
void action_show_slot_color_picker();
void action_pick_default_color();
void action_dlog_item_toggle();
void action_dlog_trigger_select_source();
void action_select_mass_storage_device();
void action_module_resync();
void action_select_ac_mains();
void action_ch_settings_ovp_prot_clear();
void action_ch_settings_ocp_prot_clear();
void action_ch_settings_opp_prot_clear();
void action_ch_settings_otp_prot_clear();
void action_dlog_period_select_predefined_value();
void action_dlog_view_select_bookmarks_tab();
void action_dlog_view_select_options_tab();
void action_dlog_view_select_bookmark();
void action_dlog_view_zoom_in();
void action_dlog_view_zoom_out();
void action_dlog_view_select_y_values_tab();
void action_dlog_view_select_y_value();
void action_dlog_view_toggle_y_value_visible();
void action_scroll();
void action_show_pinout();
void action_show_sys_settings_function_generator();
void action_function_generator_select_waveform();
void action_function_generator_item_toggle_selected();
void action_function_generator_item_toggle_checked();
void action_function_generator_select_channels();
void action_function_generator_mode_select_mode();
void action_show_sys_settings_function_generator_select_channel();
void action_trigger_manually();
void action_function_generator_trigger();
void action_function_generator_toggle_freq();
void action_function_generator_toggle_ampl();
void action_function_generator_deselect_all();
void action_toggle_overlay_minimized();
void action_hide_overlay();
void action_show_overlay();
void action_hide_overlay_long_touch();
void action_show_next_channel_in_max_view();
void action_show_prev_channel_in_max_view();
void action_function_generator_show_previous_page();
void action_trigger_toggle_initiate_all();
void action_function_generator_preview_period_zoom_in();
void action_function_generator_preview_period_zoom_out();
void action_function_generator_toggle_selected_item();
void action_show_sys_settings_scripting();
void action_sys_settings_scripting_select_auto_start_script();
void action_sys_settings_scripting_toggle_auto_start_confirmation();
void action_sys_settings_scripting_clear_auto_start_script();
void action_toggle_sys_prohibit_output_enable_if_external_voltage_detected();
void action_dib_dcm224_ch_settings_adv_toggle_counterphase_dithering();
void action_dib_dcm224_ch_settings_adv_toggle_pwm_enabled();
void action_dib_mio168_din_show_configuration();
void action_dib_mio168_din_select_range();
void action_dib_mio168_din_select_speed();
void action_dib_mio168_dout_toggle_state();
void action_dib_mio168_dout_select_trigger_mode();
void action_dib_mio168_dout_show_configuration();
void action_dib_mio168_dout_show_function();
void action_dib_mio168_ain_show_configuration();
void action_dib_mio168_ain_select_mode();
void action_dib_mio168_ain_select_range();
void action_dib_mio168_ain_change_label();
void action_dib_mio168_ain_select_mode_and_range();
void action_dib_mio168_ain_toggle_efficiency_formula();
void action_dib_mio168_aout_toggle_output_enabled();
void action_dib_mio168_aout_select_output_mode();
void action_dib_mio168_aout_select_voltage_range();
void action_dib_mio168_aout_select_current_range();
void action_dib_mio168_aout_select_mode_and_range();
void action_dib_mio168_aout_show_configuration();
void action_dib_mio168_aout_change_label();
void action_dib_mio168_aout_select_trigger_mode();
void action_dib_mio168_aout_show_function();
void action_dib_mio168_show_info();
void action_dib_mio168_show_calibration();
void action_dib_mio168_show_channel_labels();
void action_dib_mio168_show_din_channel_labels();
void action_dib_mio168_show_dout_channel_labels();
void action_dib_mio168_change_din_label();
void action_dib_mio168_change_dout_label();
void action_dib_mio168_pwm_change_label();
void action_dib_mio168_pager_select_page();
void action_dib_mio168_show_slot_settings_in_max_view();
void action_dib_mio168_select_page_in_default_view();
void action_dib_mio168_ain_toggle_ac_analysis();
void action_dib_mio168_ain_ac_analysis_toggle_channel();
void action_dib_mio168_ain_ac_analysis_toggle_efficiency();
void action_dib_smx46_toggle_route();
void action_dib_smx46_toggle_relay();
void action_dib_smx46_show_configure_routes();
void action_dib_smx46_clear_all_routes();
void action_dib_smx46_clear_all_labels();
void action_dib_smx46_show_info();
void action_dib_smx46_show_relay_cycles();
void action_dib_smx46_edit_y_label();
void action_dib_smx46_edit_x_label();
void action_dib_smx46_change_subchannel_label();
void action_dib_smx46_aout_show_configuration();
void action_dib_smx46_aout_select_trigger_mode();
void action_dib_smx46_aout_show_function();
void action_dib_smx46_aout_show_calibration();
void action_dib_prel6_toggle_relay();
void action_dib_prel6_show_relay_labels();
void action_dib_prel6_change_relay_label();
void action_dib_prel6_show_info();
void action_dib_mux14d_toggle_p1_relay();
void action_dib_mux14d_change_p1_relay_label();
void action_dib_mux14d_toggle_p2_relay();
void action_dib_mux14d_change_p2_relay_label();
void action_dib_mux14d_toggle_ext_relay();
void action_dib_mux14d_toggle_adib1_relay();
void action_dib_mux14d_toggle_adib2_relay();
void action_dib_mux14d_show_relay_labels();
void action_dib_mux14d_show_info();
void action_dib_mux14d_show_relay_cycles();
void action_dib_mux14d_toggle_multiple_connections();

extern ActionExecFunc g_actionExecFunctions[];

enum FontsEnum {
    FONT_ID_NONE = 0,
    FONT_ID_ROBOTO_CONDENSED_REGULAR = 1,
    FONT_ID_OSWALD12 = 2,
    FONT_ID_OSWALD14 = 3,
    FONT_ID_OSWALD17 = 4,
    FONT_ID_OSWALD20 = 5,
    FONT_ID_OSWALD24 = 6,
    FONT_ID_OSWALD38 = 7,
    FONT_ID_OSWALD48 = 8,
    FONT_ID_HEYDINGS14 = 9,
    FONT_ID_WEB_HOSTING_HUB24 = 10,
    FONT_ID_SHADOW = 11,
    FONT_ID_DIB_MUX14D_IMAGES = 12
};

enum BitmapsEnum {
    BITMAP_ID_NONE = 0,
    BITMAP_ID_MOUSE_CURSOR = 1,
    BITMAP_ID_LOGO = 2,
    BITMAP_ID_PROTECTION_CURVE = 3,
    BITMAP_ID_VOUT = 4,
    BITMAP_ID_PROTECTION_HW_TRIP_LEVEL = 5,
    BITMAP_ID_VSET = 6,
    BITMAP_ID_PROTECTION_TRIP_LEVEL = 7,
    BITMAP_ID_PROTECTION_DELAY = 8,
    BITMAP_ID_IOUT = 9,
    BITMAP_ID_POUT = 10,
    BITMAP_ID_COUPLED_PARALLEL = 11,
    BITMAP_ID_COUPLED_SERIES = 12,
    BITMAP_ID_COUPLED_CGND = 13,
    BITMAP_ID_COUPLED_SPLIT_RAILS = 14,
    BITMAP_ID_POWER_CHANNEL_COUPLED_SERIES_DEF_VIEW = 15,
    BITMAP_ID_POWER_CHANNEL_COUPLED_PARALLEL_DEF_VIEW = 16
};

enum StylesEnum {
    STYLE_ID_NONE = 0,
    STYLE_ID_DEFAULT = 1,
    STYLE_ID_DEFAULT_M_LEFT = 2,
    STYLE_ID_EDIT_VALUE_ACTIVE_M_CENTER = 3,
    STYLE_ID_EDIT_VALUE_ACTIVE_M_LEFT = 4,
    STYLE_ID_EDIT_VALUE_ACTIVE_S_LEFT = 5,
    STYLE_ID_EDIT_VALUE_ACTIVE_S_CENTER = 6,
    STYLE_ID_DEFAULT_S = 7,
    STYLE_ID_DEFAULT_S_LEFT = 8,
    STYLE_ID_STATUS_ICON_ENABLED = 9,
    STYLE_ID_STATUS_TITLE = 10,
    STYLE_ID_STATUS_BGND = 11,
    STYLE_ID_BUTTON_M = 12,
    STYLE_ID_BUTTON_M_DISABLED = 13,
    STYLE_ID_STATUS_ACTION = 14,
    STYLE_ID_DEFAULT_S_LEFT_WARNING = 15,
    STYLE_ID_DEFAULT_S_LEFT_OK = 16,
    STYLE_ID_DEFAULT_S_WARNING = 17,
    STYLE_ID_EDIT_VALUE_ACTIVE_S_CENTER_ICON = 18,
    STYLE_ID_DEFAULT_S_RIGHT_CONDENSED = 19,
    STYLE_ID_DEFAULT_S_LEFT_CONDENSED = 20,
    STYLE_ID_DEFAULT_INVERSE = 21,
    STYLE_ID_YT_GRAPH_Y1 = 22,
    STYLE_ID_YT_GRAPH_Y2 = 23,
    STYLE_ID_YT_GRAPH_Y3 = 24,
    STYLE_ID_YT_GRAPH_Y4 = 25,
    STYLE_ID_YT_GRAPH_Y5 = 26,
    STYLE_ID_INFO_ALERT = 27,
    STYLE_ID_ERROR_ALERT = 28,
    STYLE_ID_ERROR_ALERT_BUTTON = 29,
    STYLE_ID_SELECT_ENUM_ITEM_POPUP_CONTAINER = 30,
    STYLE_ID_SELECT_ENUM_ITEM_POPUP_CONTAINER_S = 31,
    STYLE_ID_SELECT_ENUM_ITEM_POPUP_ITEM = 32,
    STYLE_ID_SELECT_ENUM_ITEM_POPUP_ITEM_S = 33,
    STYLE_ID_SELECT_ENUM_ITEM_POPUP_DISABLED_ITEM = 34,
    STYLE_ID_SELECT_ENUM_ITEM_POPUP_DISABLED_ITEM_S = 35,
    STYLE_ID_MENU_WITH_BUTTONS_MESSAGE = 36,
    STYLE_ID_MENU_WITH_BUTTONS_CONTAINER = 37,
    STYLE_ID_MENU_WITH_BUTTONS_BUTTON = 38,
    STYLE_ID_YT_GRAPH_U_DEFAULT = 39,
    STYLE_ID_YT_GRAPH_I_DEFAULT = 40,
    STYLE_ID_YT_GRAPH_P_DEFAULT = 41,
    STYLE_ID_BAR_GRAPH_U_DEFAULT = 42,
    STYLE_ID_BAR_GRAPH_I_DEFAULT = 43,
    STYLE_ID_BAR_GRAPH_P_DEFAULT = 44,
    STYLE_ID_ENCODER_CURSOR_14_ENABLED = 45,
    STYLE_ID_ENCODER_CURSOR_14_DISABLED = 46,
    STYLE_ID_ENCODER_CURSOR_14_RIGHT_ENABLED = 47,
    STYLE_ID_ENCODER_CURSOR_14_RIGHT_DISABLED = 48,
    STYLE_ID_CHANNEL_OFF_BUTTON_20_NOT_PROHIBIT = 49,
    STYLE_ID_CHANNEL_OFF_BUTTON_20_PROHIBIT = 50,
    STYLE_ID_CHANNEL1 = 51,
    STYLE_ID_FPS_GRAPH = 52,
    STYLE_ID_EDIT_VALUE_S_LEFT = 53,
    STYLE_ID_OPTION_TOGGLE_L_CENTER = 54
};

enum ThemesEnum {
    THEME_ID_LEGACY = 0,
    THEME_ID_LIGHT = 1,
    THEME_ID_DARK = 2
};

enum ColorsEnum {
    COLOR_ID_TRANSPARENT = 65535,
    COLOR_ID_BACKGROUND = 0,
    COLOR_ID_TEXT_REGULAR = 1,
    COLOR_ID_ACTION_COLOR = 2,
    COLOR_ID_TEXT_SELECTED = 3,
    COLOR_ID_TEXT_ENABLE_BACKGROUND = 4,
    COLOR_ID_STATUS_LINE_TEXT = 5,
    COLOR_ID_STATUS_LINE_TEXT_DISABLED = 6,
    COLOR_ID_TEXT_DISABLED_BACKGROUND = 7,
    COLOR_ID_STATUS_LINE_BACKGROUND = 8,
    COLOR_ID_STATUS_OK = 9,
    COLOR_ID_STATUS_WARNING = 10,
    COLOR_ID_TEXT_SELECTABLE_BACKGROUND = 11,
    COLOR_ID_PROTECTION_TEXT = 12,
    COLOR_ID_TEXT_DISABLED = 13,
    COLOR_ID_BAR_GRAPH_VOLTAGE = 14,
    COLOR_ID_BAR_GRAPH_CURRENT = 15,
    COLOR_ID_BAR_GRAPH_POWER = 16,
    COLOR_ID_BAR_GRAPH_BACKGROUND = 17,
    COLOR_ID_BAR_GRAPH_TEXT = 18,
    COLOR_ID_BAR_GRAPH_TEXT_INSIDE = 19,
    COLOR_ID_BAR_GRAPH_SET_LINE = 20,
    COLOR_ID_POPUP_BACKGROUND_REGULAR = 21,
    COLOR_ID_POPUP_TEXT_SELECTED = 22,
    COLOR_ID_POPUP_BACKGROUND_WARNING = 23,
    COLOR_ID_POPUP_BACKGROUND_INFO = 24,
    COLOR_ID_TEXT_EDITED = 25,
    COLOR_ID_TEXT_VALUE = 26,
    COLOR_ID_DATA_LOGGING = 27,
    COLOR_ID_OVERLAY_BACKGROUND = 28,
    COLOR_ID_OVERLAY_DRAG_BACKGROUND = 29,
    COLOR_ID_OVERLAY_TEXT = 30,
    COLOR_ID_CHANNEL1 = 31,
    COLOR_ID_CHANNEL2 = 32,
    COLOR_ID_CHANNEL3 = 33,
    COLOR_ID_CHANNEL4 = 34,
    COLOR_ID_CHANNEL5 = 35,
    COLOR_ID_CHANNEL6 = 36,
    COLOR_ID_CHANNEL7 = 37,
    COLOR_ID_CHANNEL8 = 38,
    COLOR_ID_CHANNEL9 = 39,
    COLOR_ID_CHANNEL10 = 40,
    COLOR_ID_CHANNEL11 = 41,
    COLOR_ID_CHANNEL12 = 42,
    COLOR_ID_CHANNEL13 = 43,
    COLOR_ID_CHANNEL14 = 44,
    COLOR_ID_CHANNEL15 = 45,
    COLOR_ID_CHANNEL16 = 46,
    COLOR_ID_CHANNEL17 = 47,
    COLOR_ID_CHANNEL18 = 48,
    COLOR_ID_CHANNEL19 = 49,
    COLOR_ID_CHANNEL20 = 50,
    COLOR_ID_CHANNEL21 = 51,
    COLOR_ID_CHANNEL22 = 52,
    COLOR_ID_CHANNEL23 = 53,
    COLOR_ID_CHANNEL24 = 54,
    COLOR_ID_CHANNEL1_TEXT = 55,
    COLOR_ID_CHANNEL2_TEXT = 56,
    COLOR_ID_CHANNEL3_TEXT = 57,
    COLOR_ID_CHANNEL4_TEXT = 58,
    COLOR_ID_CHANNEL5_TEXT = 59,
    COLOR_ID_CHANNEL6_TEXT = 60,
    COLOR_ID_CHANNEL7_TEXT = 61,
    COLOR_ID_CHANNEL8_TEXT = 62,
    COLOR_ID_CHANNEL9_TEXT = 63,
    COLOR_ID_CHANNEL10_TEXT = 64,
    COLOR_ID_CHANNEL11_TEXT = 65,
    COLOR_ID_CHANNEL12_TEXT = 66,
    COLOR_ID_CHANNEL13_TEXT = 67,
    COLOR_ID_CHANNEL14_TEXT = 68,
    COLOR_ID_CHANNEL15_TEXT = 69,
    COLOR_ID_CHANNEL16_TEXT = 70,
    COLOR_ID_CHANNEL17_TEXT = 71,
    COLOR_ID_CHANNEL18_TEXT = 72,
    COLOR_ID_CHANNEL19_TEXT = 73,
    COLOR_ID_CHANNEL20_TEXT = 74,
    COLOR_ID_CHANNEL21_TEXT = 75,
    COLOR_ID_CHANNEL22_TEXT = 76,
    COLOR_ID_CHANNEL23_TEXT = 77,
    COLOR_ID_CHANNEL24_TEXT = 78,
    COLOR_ID_SCROLLBAR_TRACK = 79,
    COLOR_ID_SCROLLBAR_THUMB = 80,
    COLOR_ID_SCROLLBAR_BUTTON = 81,
    COLOR_ID_YT_GRAPH_GRID = 82,
    COLOR_ID_YT_GRAPH_BACKGROUND = 83,
    COLOR_ID_YT_GRAPH_CURSOR = 84,
    COLOR_ID_YT_GRAPH_Y1 = 85,
    COLOR_ID_YT_GRAPH_Y2 = 86,
    COLOR_ID_YT_GRAPH_Y3 = 87,
    COLOR_ID_YT_GRAPH_Y4 = 88,
    COLOR_ID_YT_GRAPH_Y5 = 89,
    COLOR_ID_LOADING = 90,
    COLOR_ID_PROGRESS = 91,
    COLOR_ID_PROGRESS_BACKGROUND = 92,
    COLOR_ID_BACKDROP = 93,
    COLOR_ID_PICK_COLOR = 94,
    COLOR_ID_LABELS_AND_COLORS_PAGE_SLOT_COLOR = 95,
    COLOR_ID_LABELS_AND_COLORS_PAGE_SLOT_COLOR_TEXT = 96,
    COLOR_ID_LABELS_AND_COLORS_PAGE_CHANNEL_COLOR = 97,
    COLOR_ID_LABELS_AND_COLORS_PAGE_CHANNEL_COLOR_TEXT = 98,
    COLOR_ID_BOOKMARK = 99,
    COLOR_ID_SELECTED_BOOKMARK = 100,
    COLOR_ID_CONFIRM = 101,
    COLOR_ID_DISCARD = 102,
	COLOR_ID_CUSTOM_000000 = 103,
	COLOR_ID_CUSTOM_FFFFFF = 104,
	COLOR_ID_CUSTOM_D3D3D3 = 105,
	COLOR_ID_CUSTOM_00FF1E = 106,
	COLOR_ID_CUSTOM_FF0000 = 107,
	COLOR_ID_CUSTOM_404040 = 108,
	COLOR_ID_CUSTOM_C0C0C0 = 109,
	COLOR_ID_CUSTOM_00FF00 = 110,
	COLOR_ID_CUSTOM_0000FF = 111
};

enum PagesEnum {
    PAGE_ID_NONE = 0,
    PAGE_ID_WELCOME = 1,
    PAGE_ID_MAIN = 2,
    PAGE_ID_EDIT_MODE_KEYPAD = 3,
    PAGE_ID_YES_NO = 4,
    PAGE_ID_YES_NO_L = 5,
    PAGE_ID_ARE_YOU_SURE_WITH_MESSAGE = 6,
    PAGE_ID_YES_NO_LATER = 7,
    PAGE_ID_YES_NO_FLASH_SLAVE = 8,
    PAGE_ID_YES_NO_AUTO_START = 9,
    PAGE_ID_YES_NO_AUTO_START_SKIPPED = 10,
    PAGE_ID_INFO_RESTART = 11,
    PAGE_ID_TEXT_MESSAGE = 12,
    PAGE_ID_ASYNC_OPERATION_IN_PROGRESS = 13,
    PAGE_ID_PROGRESS = 14,
    PAGE_ID_PROGRESS_WITHOUT_ABORT = 15,
    PAGE_ID_EVENT_QUEUE = 16,
    PAGE_ID_KEYPAD = 17,
    PAGE_ID_NUMERIC_KEYPAD = 18,
    PAGE_ID_SLOT_SETTINGS = 19,
    PAGE_ID_CH_SETTINGS = 20,
    PAGE_ID_CH_SETTINGS_PROT_OVP = 21,
    PAGE_ID_CH_SETTINGS_PROT_OCP = 22,
    PAGE_ID_CH_SETTINGS_PROT_OPP = 23,
    PAGE_ID_CH_SETTINGS_PROT_OTP = 24,
    PAGE_ID_CH_SETTINGS_TRIGGER = 25,
    PAGE_ID_CH_SETTINGS_LISTS = 26,
    PAGE_ID_CH_SETTINGS_LISTS_INSERT_MENU = 27,
    PAGE_ID_CH_SETTINGS_LISTS_FILE_MENU = 28,
    PAGE_ID_CH_SETTINGS_LISTS_DELETE_MENU = 29,
    PAGE_ID_CH_SETTINGS_CALIBRATION = 30,
    PAGE_ID_CH_SETTINGS_CALIBRATION_EDIT = 31,
    PAGE_ID_CH_SETTINGS_CALIBRATION_VIEW = 32,
    PAGE_ID_CH_SETTINGS_ADV_OPTIONS = 33,
    PAGE_ID_CH_SETTINGS_ADV_RANGES = 34,
    PAGE_ID_CH_SETTINGS_ADV_VIEW = 35,
    PAGE_ID_CH_SETTINGS_INFO = 36,
    PAGE_ID_SYS_SETTINGS = 37,
    PAGE_ID_SYS_SETTINGS_TEMPERATURE = 38,
    PAGE_ID_SYS_SETTINGS_PROTECTIONS = 39,
    PAGE_ID_SYS_SETTINGS_TRIGGER = 40,
    PAGE_ID_SYS_SETTINGS_IO = 41,
    PAGE_ID_SYS_SETTINGS_DATE_TIME = 42,
    PAGE_ID_SYS_SETTINGS_ENCODER = 43,
    PAGE_ID_SYS_SETTINGS_USB = 44,
    PAGE_ID_SYS_SETTINGS_ETHERNET = 45,
    PAGE_ID_SYS_SETTINGS_MQTT = 46,
    PAGE_ID_SYS_SETTINGS_ETHERNET_STATIC = 47,
    PAGE_ID_SYS_SETTINGS_DISPLAY = 48,
    PAGE_ID_SYS_SETTINGS_DISPLAY_TEST = 49,
    PAGE_ID_SYS_SETTINGS_SOUND = 50,
    PAGE_ID_SYS_SETTINGS_TRACKING = 51,
    PAGE_ID_SYS_SETTINGS_COUPLING = 52,
    PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY = 53,
    PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR = 54,
    PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR_SELECT_CHANNELS = 55,
    PAGE_ID_SYS_INFO = 56,
    PAGE_ID_SYS_SETTINGS_LABELS_AND_COLORS = 57,
    PAGE_ID_SYS_SETTINGS_SCRIPTING = 58,
    PAGE_ID_USER_PROFILES = 59,
    PAGE_ID_USER_PROFILE_SETTINGS = 60,
    PAGE_ID_USER_PROFILE_0_SETTINGS = 61,
    PAGE_ID_STAND_BY_MENU = 62,
    PAGE_ID_ENTERING_STANDBY = 63,
    PAGE_ID_STANDBY = 64,
    PAGE_ID_SAVING = 65,
    PAGE_ID_SHUTDOWN = 66,
    PAGE_ID_DISPLAY_OFF = 67,
    PAGE_ID_DLOG_VIEW = 68,
    PAGE_ID_DLOG_PARAMS = 69,
    PAGE_ID_IMAGE_VIEW = 70,
    PAGE_ID_PINOUT = 71,
    PAGE_ID_FILE_MANAGER = 72,
    PAGE_ID_FILE_BROWSER = 73,
    PAGE_ID_FILE_MENU = 74,
    PAGE_ID_FOCUS_VALUE_OVERLAY = 75,
    PAGE_ID_COLOR_PICKER = 76,
    PAGE_ID_TEST_TOUCH = 77,
    PAGE_ID_TEST_AGG = 78,
    PAGE_ID_TEST_NEMA_GFX = 79,
    PAGE_ID_DEBUG_INFO = 80,
    PAGE_ID_SLOT_DEF_VERT = 81,
    PAGE_ID_SLOT_DEF_VERT_VIEW_WITH_BORDER = 82,
    PAGE_ID_SLOT_DEF_VERT_TITLE = 83,
    PAGE_ID_SLOT_DEF_HORZ = 84,
    PAGE_ID_SLOT_DEF_HORZ_VIEW_WITH_BORDER = 85,
    PAGE_ID_SLOT_DEF_HORZ_TITLE = 86,
    PAGE_ID_SLOT_ERROR = 87,
    PAGE_ID_SLOT_NOT_INSTALLED = 88,
    PAGE_ID_SLOT_LABELS_AND_COLORS = 89,
    PAGE_ID_OVP_TYPE = 90,
    PAGE_ID_PROFILE_BASIC_INFO = 91,
    PAGE_ID_DLOG_VIEW_DRAWER = 92,
    PAGE_ID_FILE_MANAGER_DETAILS_VIEW = 93,
    PAGE_ID_FILE_MANAGER_SCRIPTS_VIEW = 94,
    PAGE_ID_FILE_MANAGER_SCRIPTS_ALTER_VIEW = 95,
    PAGE_ID_FILE_MANAGER_LARGE_ICONS_VIEW = 96,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_NUM_ON = 97,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VBAR_ON = 98,
    PAGE_ID_POWER_CHANNEL_LABELS_AND_COLORS = 99,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_OFF = 100,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_COUPLED_SERIES = 101,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_COUPLED_PARALLEL = 102,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HBAR_ON = 103,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_YT_ON = 104,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_OFF = 105,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_COUPLED_SERIES = 106,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_COUPLED_PARALLEL = 107,
    PAGE_ID_POWER_CHANNEL_SLOT_MAX = 108,
    PAGE_ID_POWER_CHANNEL_VOLTAGE_MONITOR = 109,
    PAGE_ID_POWER_CHANNEL_CURRENT_MONITOR = 110,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_VERT = 111,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_VERT_WITH_BORDER = 112,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_VERT_ON = 113,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_VERT_OFF = 114,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_HORZ = 115,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_HORZ_WITH_BORDER = 116,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_HORZ_ON = 117,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_HORZ_OFF = 118,
    PAGE_ID_DIB_DCM220_SLOT_MAX = 119,
    PAGE_ID_DIB_DCM220_VOLTAGE_MONITOR = 120,
    PAGE_ID_DIB_DCM220_CURRENT_MONITOR = 121,
    PAGE_ID_DIB_DCM220_LABELS_AND_COLORS = 122,
    PAGE_ID_DIB_DCM220_LABELS_AND_COLORS_CH = 123,
    PAGE_ID_DIB_DCM224_CH_SETTINGS_ADV_OPTIONS = 124,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_VERT = 125,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_VERT_WITH_BORDER = 126,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_VERT_ON = 127,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_VERT_OFF = 128,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_HORZ = 129,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_HORZ_WITH_BORDER = 130,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_HORZ_ON = 131,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_HORZ_OFF = 132,
    PAGE_ID_DIB_DCM224_SLOT_MAX = 133,
    PAGE_ID_DIB_DCM224_VOLTAGE_MONITOR = 134,
    PAGE_ID_DIB_DCM224_CURRENT_MONITOR = 135,
    PAGE_ID_DIB_DCM224_LABELS_AND_COLORS = 136,
    PAGE_ID_DIB_DCM224_LABELS_AND_COLORS_CH = 137,
    PAGE_ID_DIB_MIO168_SETTINGS = 138,
    PAGE_ID_DIB_MIO168_CHANNEL_LABELS = 139,
    PAGE_ID_DIB_MIO168_DIN_CHANNEL_LABELS = 140,
    PAGE_ID_DIB_MIO168_DOUT_CHANNEL_LABELS = 141,
    PAGE_ID_DIB_MIO168_DIN_CONFIGURATION = 142,
    PAGE_ID_DIB_MIO168_DOUT_CONFIGURATION = 143,
    PAGE_ID_DIB_MIO168_AIN_CONFIGURATION = 144,
    PAGE_ID_DIB_MIO168_AOUT_DAC7760_CONFIGURATION = 145,
    PAGE_ID_DIB_MIO168_AOUT_DAC7563_CONFIGURATION = 146,
    PAGE_ID_DIB_MIO168_INFO = 147,
    PAGE_ID_DIB_MIO168_SLOT_VIEW_DEF_VERT = 148,
    PAGE_ID_DIB_MIO168_SLOT_VIEW_DEF_HORZ = 149,
    PAGE_ID_DIB_MIO168_SLOT_VIEW_MAX = 150,
    PAGE_ID_DIB_MIO168_LABELS_AND_COLORS = 151,
    PAGE_ID_DIB_SMX46_SETTINGS = 152,
    PAGE_ID_DIB_SMX46_AOUT_CONFIGURATION = 153,
    PAGE_ID_DIB_SMX46_CONFIGURE_ROUTES = 154,
    PAGE_ID_DIB_SMX46_INFO = 155,
    PAGE_ID_DIB_SMX46_RELAY_CYCLES = 156,
    PAGE_ID_DIB_SMX46_SLOT_VIEW_DEF_VERT = 157,
    PAGE_ID_DIB_SMX46_SLOT_VIEW_DEF_HORZ = 158,
    PAGE_ID_DIB_SMX46_SLOT_VIEW_MAX = 159,
    PAGE_ID_DIB_SMX46_LABELS_AND_COLORS = 160,
    PAGE_ID_DIB_PREL6_SETTINGS = 161,
    PAGE_ID_DIB_PREL6_CHANNEL_LABELS = 162,
    PAGE_ID_DIB_PREL6_INFO = 163,
    PAGE_ID_DIB_PREL6_SLOT_VIEW_DEF_VERT = 164,
    PAGE_ID_DIB_PREL6_SLOT_VIEW_DEF_HORZ = 165,
    PAGE_ID_DIB_PREL6_SLOT_VIEW_MAX = 166,
    PAGE_ID_DIB_PREL6_LABELS_AND_COLORS = 167,
    PAGE_ID_DIB_MUX14D_SETTINGS = 168,
    PAGE_ID_DIB_MUX14D_CHANNEL_LABELS = 169,
    PAGE_ID_DIB_MUX14D_INFO = 170,
    PAGE_ID_DIB_MUX14D_RELAY_CYCLES = 171,
    PAGE_ID_DIB_MUX14D_SLOT_VIEW_DEF_VERT = 172,
    PAGE_ID_DIB_MUX14D_SLOT_VIEW_DEF_HORZ = 173,
    PAGE_ID_DIB_MUX14D_SLOT_VIEW_MAX = 174,
    PAGE_ID_DIB_MUX14D_LABELS_AND_COLORS = 175
};

enum FlowStructures {
    FLOW_STRUCTURE_SLOT = 16384,
    FLOW_STRUCTURE_CHANNEL = 16385,
    FLOW_STRUCTURE_POWER_CHANNEL = 16386,
    FLOW_STRUCTURE_DEBUG_INFO = 16387,
    FLOW_STRUCTURE_TOUCH_DEBUG_INFO = 16388,
    FLOW_STRUCTURE_USER_SW_DEBUG_INFO = 16389,
    FLOW_STRUCTURE_ENCODER_DEBUG_INFO = 16390,
    FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO = 16391,
    FLOW_STRUCTURE_DIB_DEBUG_INFO = 16392,
    FLOW_STRUCTURE_GUI_DEBUG_INFO = 16393
};

enum FlowArrayOfStructures {
    FLOW_ARRAY_OF_STRUCTURE_SLOT = 81920,
    FLOW_ARRAY_OF_STRUCTURE_CHANNEL = 81921,
    FLOW_ARRAY_OF_STRUCTURE_POWER_CHANNEL = 81922,
    FLOW_ARRAY_OF_STRUCTURE_DEBUG_INFO = 81923,
    FLOW_ARRAY_OF_STRUCTURE_TOUCH_DEBUG_INFO = 81924,
    FLOW_ARRAY_OF_STRUCTURE_USER_SW_DEBUG_INFO = 81925,
    FLOW_ARRAY_OF_STRUCTURE_ENCODER_DEBUG_INFO = 81926,
    FLOW_ARRAY_OF_STRUCTURE_SYS_MCU_DEBUG_INFO = 81927,
    FLOW_ARRAY_OF_STRUCTURE_DIB_DEBUG_INFO = 81928,
    FLOW_ARRAY_OF_STRUCTURE_GUI_DEBUG_INFO = 81929
};

enum SlotFlowStructureFields {
    FLOW_STRUCTURE_SLOT_NUM_FIELDS
};

enum ChannelFlowStructureFields {
    FLOW_STRUCTURE_CHANNEL_FIELD_CHANNEL_TYPE = 0,
    FLOW_STRUCTURE_CHANNEL_NUM_FIELDS
};

enum PowerChannelFlowStructureFields {
    FLOW_STRUCTURE_POWER_CHANNEL_FIELD_CHANNEL_TYPE = 0,
    FLOW_STRUCTURE_POWER_CHANNEL_FIELD_OUTPUT_STATE = 1,
    FLOW_STRUCTURE_POWER_CHANNEL_FIELD_U_SET = 2,
    FLOW_STRUCTURE_POWER_CHANNEL_FIELD_I_SET = 3,
    FLOW_STRUCTURE_POWER_CHANNEL_FIELD_U_MON = 4,
    FLOW_STRUCTURE_POWER_CHANNEL_FIELD_I_MON = 5,
    FLOW_STRUCTURE_POWER_CHANNEL_NUM_FIELDS
};

enum DebugInfoFlowStructureFields {
    FLOW_STRUCTURE_DEBUG_INFO_FIELD_TOUCH = 0,
    FLOW_STRUCTURE_DEBUG_INFO_FIELD_USER_SW = 1,
    FLOW_STRUCTURE_DEBUG_INFO_FIELD_ENCODER = 2,
    FLOW_STRUCTURE_DEBUG_INFO_FIELD_SYSMCU = 3,
    FLOW_STRUCTURE_DEBUG_INFO_FIELD_DIB = 4,
    FLOW_STRUCTURE_DEBUG_INFO_FIELD_GUI = 5,
    FLOW_STRUCTURE_DEBUG_INFO_NUM_FIELDS
};

enum TouchDebugInfoFlowStructureFields {
    FLOW_STRUCTURE_TOUCH_DEBUG_INFO_FIELD_X = 0,
    FLOW_STRUCTURE_TOUCH_DEBUG_INFO_FIELD_Y = 1,
    FLOW_STRUCTURE_TOUCH_DEBUG_INFO_FIELD_PRESSED = 2,
    FLOW_STRUCTURE_TOUCH_DEBUG_INFO_FIELD_RATE = 3,
    FLOW_STRUCTURE_TOUCH_DEBUG_INFO_NUM_FIELDS
};

enum UserSwDebugInfoFlowStructureFields {
    FLOW_STRUCTURE_USER_SW_DEBUG_INFO_FIELD_SW1 = 0,
    FLOW_STRUCTURE_USER_SW_DEBUG_INFO_FIELD_SW2 = 1,
    FLOW_STRUCTURE_USER_SW_DEBUG_INFO_FIELD_SW3 = 2,
    FLOW_STRUCTURE_USER_SW_DEBUG_INFO_FIELD_SW4 = 3,
    FLOW_STRUCTURE_USER_SW_DEBUG_INFO_NUM_FIELDS
};

enum EncoderDebugInfoFlowStructureFields {
    FLOW_STRUCTURE_ENCODER_DEBUG_INFO_FIELD_VALUE = 0,
    FLOW_STRUCTURE_ENCODER_DEBUG_INFO_FIELD_SW = 1,
    FLOW_STRUCTURE_ENCODER_DEBUG_INFO_NUM_FIELDS
};

enum SysMcuDebugInfoFlowStructureFields {
    FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO_FIELD_SPI_SUCCESS = 0,
    FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO_FIELD_SPI_SUCCESS_RATE = 1,
    FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO_FIELD_SPI_ERROR = 2,
    FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO_NUM_FIELDS
};

enum DibDebugInfoFlowStructureFields {
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_SPI_SUCCESS = 0,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_SPI_SUCCESS_RATE = 1,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_SPI_ERROR = 2,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_TICK_RATE = 3,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_WAIT_FOR_IRQ_RATE = 4,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_ADC_SPS_RATE = 5,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_ADC_SPS_RX_RATE = 6,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_TRANSFER_RATE = 7,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_DIB_ADC_SAMPLES_SKIPPED_RATE = 8,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_DIB_ADC_SAMPLES_SKIPPED = 9,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_NUM_FIELDS
};

enum GuiDebugInfoFlowStructureFields {
    FLOW_STRUCTURE_GUI_DEBUG_INFO_FIELD_STATE_SIZE = 0,
    FLOW_STRUCTURE_GUI_DEBUG_INFO_NUM_FIELDS
};

extern const uint8_t assets[635830];

#elif defined(EEZ_PLATFORM_SIMULATOR)

enum DataEnum {
    DATA_ID_NONE = 0,
    DATA_ID_SLOT_TITLE_DEF = 1,
    DATA_ID_SLOT_TITLE_SETTINGS = 2,
    DATA_ID_CHANNELS = 3,
    DATA_ID_CHANNEL_STATUS = 4,
    DATA_ID_CHANNEL_OUTPUT_STATE = 5,
    DATA_ID_CHANNEL_IS_CC = 6,
    DATA_ID_CHANNEL_IS_CV = 7,
    DATA_ID_CHANNEL_U_SET = 8,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_SET = 9,
    DATA_ID_CHANNEL_U_MON = 10,
    DATA_ID_CHANNEL_U_MON_DAC = 11,
    DATA_ID_CHANNEL_U_LIMIT = 12,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_LIMIT = 13,
    DATA_ID_CHANNEL_U_EDIT = 14,
    DATA_ID_CHANNEL_I_SET = 15,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_SET = 16,
    DATA_ID_CHANNEL_I_MON = 17,
    DATA_ID_CHANNEL_I_MON_DAC = 18,
    DATA_ID_CHANNEL_I_LIMIT = 19,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_LIMIT = 20,
    DATA_ID_CHANNEL_I_EDIT = 21,
    DATA_ID_CHANNEL_P_MON = 22,
    DATA_ID_CHANNEL_OTHER_VALUE_MON = 23,
    DATA_ID_CHANNELS_VIEW_MODE = 24,
    DATA_ID_CHANNELS_VIEW_MODE_IN_DEFAULT = 25,
    DATA_ID_CHANNELS_VIEW_MODE_IN_MAX = 26,
    DATA_ID_SLOT_VIEW_TYPE = 27,
    DATA_ID_SLOT_MAX_CHANNEL_INDEX = 28,
    DATA_ID_SLOT_MAX_VIEW = 29,
    DATA_ID_CHANNEL_DISPLAY_VALUE1 = 30,
    DATA_ID_CHANNEL_DISPLAY_VALUE2 = 31,
    DATA_ID_CHANNEL_DISPLAY_VALUE3 = 32,
    DATA_ID_OVP = 33,
    DATA_ID_OCP = 34,
    DATA_ID_OPP = 35,
    DATA_ID_OTP_CH = 36,
    DATA_ID_OTP_AUX = 37,
    DATA_ID_ALERT_MESSAGE = 38,
    DATA_ID_ALERT_MESSAGE_2 = 39,
    DATA_ID_ALERT_MESSAGE_3 = 40,
    DATA_ID_EDIT_VALUE = 41,
    DATA_ID_KEYPAD_EDIT_UNIT = 42,
    DATA_ID_EDIT_INFO = 43,
    DATA_ID_EDIT_STEPS = 44,
    DATA_ID_MASTER_INFO = 45,
    DATA_ID_MASTER_TEST_RESULT = 46,
    DATA_ID_FIRMWARE_INFO = 47,
    DATA_ID_KEYPAD_TEXT = 48,
    DATA_ID_KEYPAD_MODE = 49,
    DATA_ID_KEYPAD_OPTION1_TEXT = 50,
    DATA_ID_KEYPAD_OPTION1_ENABLED = 51,
    DATA_ID_KEYPAD_OPTION2_TEXT = 52,
    DATA_ID_KEYPAD_OPTION2_ENABLED = 53,
    DATA_ID_KEYPAD_OPTION3_TEXT = 54,
    DATA_ID_KEYPAD_OPTION3_ENABLED = 55,
    DATA_ID_KEYPAD_SIGN_ENABLED = 56,
    DATA_ID_KEYPAD_DOT_ENABLED = 57,
    DATA_ID_KEYPAD_UNIT_ENABLED = 58,
    DATA_ID_CHANNEL_LABEL = 59,
    DATA_ID_CHANNEL_SHORT_LABEL = 60,
    DATA_ID_CHANNEL_TEMP_STATUS = 61,
    DATA_ID_CHANNEL_TEMP = 62,
    DATA_ID_CHANNEL_ON_TIME_TOTAL = 63,
    DATA_ID_CHANNEL_ON_TIME_LAST = 64,
    DATA_ID_CHANNEL_CALIBRATION_STATUS = 65,
    DATA_ID_CHANNEL_CALIBRATION_STATE = 66,
    DATA_ID_CHANNEL_CALIBRATION_DATE = 67,
    DATA_ID_CHANNEL_CALIBRATION_REMARK = 68,
    DATA_ID_CHANNEL_PROTECTION_STATUS = 69,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OVP = 70,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OCP = 71,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OPP = 72,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OTP = 73,
    DATA_ID_CHANNEL_PROTECTION_OVP_STATE = 74,
    DATA_ID_CHANNEL_PROTECTION_OVP_TYPE = 75,
    DATA_ID_CHANNEL_PROTECTION_OVP_LEVEL = 76,
    DATA_ID_CHANNEL_PROTECTION_OVP_DELAY = 77,
    DATA_ID_CHANNEL_PROTECTION_OVP_LIMIT = 78,
    DATA_ID_CHANNEL_PROTECTION_OCP_STATE = 79,
    DATA_ID_CHANNEL_PROTECTION_OCP_DELAY = 80,
    DATA_ID_CHANNEL_PROTECTION_OCP_LIMIT = 81,
    DATA_ID_CHANNEL_PROTECTION_OCP_MAX_CURRENT_LIMIT_CAUSE = 82,
    DATA_ID_CHANNEL_PROTECTION_OPP_STATE = 83,
    DATA_ID_CHANNEL_PROTECTION_OPP_LEVEL = 84,
    DATA_ID_CHANNEL_PROTECTION_OPP_DELAY = 85,
    DATA_ID_CHANNEL_PROTECTION_OPP_LIMIT = 86,
    DATA_ID_CHANNEL_PROTECTION_OTP_INSTALLED = 87,
    DATA_ID_CHANNEL_PROTECTION_OTP_STATE = 88,
    DATA_ID_CHANNEL_PROTECTION_OTP_LEVEL = 89,
    DATA_ID_CHANNEL_PROTECTION_OTP_DELAY = 90,
    DATA_ID_EVENT_QUEUE_LAST_EVENT_TYPE = 91,
    DATA_ID_EVENT_QUEUE_EVENTS = 92,
    DATA_ID_EVENT_QUEUE_EVENT_TYPE = 93,
    DATA_ID_EVENT_QUEUE_EVENT_MESSAGE = 94,
    DATA_ID_EVENT_QUEUE_SELECTED_EVENT_MESSAGE = 95,
    DATA_ID_CHANNEL_RSENSE_STATUS = 96,
    DATA_ID_CHANNEL_RPROG_INSTALLED = 97,
    DATA_ID_CHANNEL_RPROG_STATUS = 98,
    DATA_ID_CHANNEL_TRACKING_IS_ENABLED = 99,
    DATA_ID_CHANNEL_TRACKING_IS_ALLOWED = 100,
    DATA_ID_CHANNEL_IS_PAR_SER_COUPLED_OR_TRACKED = 101,
    DATA_ID_COUPLING_TYPE = 102,
    DATA_ID_CHANNEL_COUPLING_IS_SERIES = 103,
    DATA_ID_SYS_ON_TIME_TOTAL = 104,
    DATA_ID_SYS_ON_TIME_LAST = 105,
    DATA_ID_SYS_TEMP_AUX_STATUS = 106,
    DATA_ID_SYS_TEMP_AUX_OTP_STATE = 107,
    DATA_ID_SYS_TEMP_AUX_OTP_LEVEL = 108,
    DATA_ID_SYS_TEMP_AUX_OTP_DELAY = 109,
    DATA_ID_SYS_TEMP_AUX_OTP_IS_TRIPPED = 110,
    DATA_ID_SYS_TEMP_AUX = 111,
    DATA_ID_SYS_INFO_FIRMWARE_VER = 112,
    DATA_ID_SYS_INFO_SERIAL_NO = 113,
    DATA_ID_SYS_INFO_SCPI_VER = 114,
    DATA_ID_SYS_INFO_CPU = 115,
    DATA_ID_SYS_INFO_FAN_STATUS = 116,
    DATA_ID_SYS_INFO_FAN_SPEED = 117,
    DATA_ID_CHANNEL_BOARD_INFO_LABEL = 118,
    DATA_ID_CHANNEL_BOARD_INFO_REVISION = 119,
    DATA_ID_DATE_TIME_DATE = 120,
    DATA_ID_DATE_TIME_YEAR = 121,
    DATA_ID_DATE_TIME_MONTH = 122,
    DATA_ID_DATE_TIME_DAY = 123,
    DATA_ID_DATE_TIME_TIME = 124,
    DATA_ID_DATE_TIME_HOUR = 125,
    DATA_ID_DATE_TIME_MINUTE = 126,
    DATA_ID_DATE_TIME_SECOND = 127,
    DATA_ID_DATE_TIME_TIME_ZONE = 128,
    DATA_ID_DATE_TIME_DST = 129,
    DATA_ID_SET_PAGE_DIRTY = 130,
    DATA_ID_PROFILES_LIST = 131,
    DATA_ID_PROFILES_AUTO_RECALL_STATUS = 132,
    DATA_ID_PROFILES_AUTO_RECALL_LOCATION = 133,
    DATA_ID_PROFILE_STATUS = 134,
    DATA_ID_PROFILE_LABEL = 135,
    DATA_ID_PROFILE_REMARK = 136,
    DATA_ID_PROFILE_IS_AUTO_RECALL_LOCATION = 137,
    DATA_ID_PROFILE_CHANNEL_U_SET = 138,
    DATA_ID_PROFILE_CHANNEL_I_SET = 139,
    DATA_ID_PROFILE_CHANNEL_OUTPUT_STATE = 140,
    DATA_ID_ETHERNET_INSTALLED = 141,
    DATA_ID_ETHERNET_ENABLED = 142,
    DATA_ID_MQTT_ENABLED = 143,
    DATA_ID_ETHERNET_STATUS = 144,
    DATA_ID_ETHERNET_AND_MQTT_STATUS = 145,
    DATA_ID_MQTT_CONNECTION_STATE = 146,
    DATA_ID_ETHERNET_IP_ADDRESS = 147,
    DATA_ID_ETHERNET_DNS = 148,
    DATA_ID_ETHERNET_GATEWAY = 149,
    DATA_ID_ETHERNET_SUBNET_MASK = 150,
    DATA_ID_ETHERNET_SCPI_PORT = 151,
    DATA_ID_ETHERNET_IS_CONNECTED = 152,
    DATA_ID_ETHERNET_DHCP = 153,
    DATA_ID_ETHERNET_MAC = 154,
    DATA_ID_SYS_OUTPUT_PROTECTION_COUPLED = 155,
    DATA_ID_SYS_SHUTDOWN_WHEN_PROTECTION_TRIPPED = 156,
    DATA_ID_SYS_FORCE_DISABLING_ALL_OUTPUTS_ON_POWER_UP = 157,
    DATA_ID_SYS_PASSWORD_IS_SET = 158,
    DATA_ID_SYS_RL_STATE = 159,
    DATA_ID_SYS_SOUND_IS_ENABLED = 160,
    DATA_ID_SYS_SOUND_IS_CLICK_ENABLED = 161,
    DATA_ID_SYS_SOUND_ENABLED = 162,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_DISPLAY_VALUES = 163,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_DISPLAY_VALUE_LABEL = 164,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_DISPLAY_VALUE = 165,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_SCALE = 166,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_IS_CUSTOM_SCALE = 167,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_RANGE = 168,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_YT_VIEW_RATE = 169,
    DATA_ID_SYS_ENCODER_CONFIRMATION_MODE = 170,
    DATA_ID_SYS_ENCODER_MOVING_UP_SPEED = 171,
    DATA_ID_SYS_ENCODER_MOVING_DOWN_SPEED = 172,
    DATA_ID_SYS_ENCODER_INSTALLED = 173,
    DATA_ID_SYS_DISPLAY_STATE = 174,
    DATA_ID_SYS_DISPLAY_BRIGHTNESS = 175,
    DATA_ID_CHANNEL_TRIGGER_MODE = 176,
    DATA_ID_CHANNEL_TRIGGER_ON_LIST_STOP = 177,
    DATA_ID_CHANNEL_U_TRIGGER_VALUE = 178,
    DATA_ID_CHANNEL_I_TRIGGER_VALUE = 179,
    DATA_ID_CHANNEL_LIST_COUNT = 180,
    DATA_ID_CHANNEL_LISTS = 181,
    DATA_ID_RAMP_AND_DELAY_LIST = 182,
    DATA_ID_CHANNEL_LIST_INDEX = 183,
    DATA_ID_CHANNEL_LIST_DWELL = 184,
    DATA_ID_CHANNEL_LIST_DWELL_ENABLED = 185,
    DATA_ID_CHANNEL_LIST_VOLTAGE = 186,
    DATA_ID_CHANNEL_LIST_VOLTAGE_ENABLED = 187,
    DATA_ID_CHANNEL_LIST_CURRENT = 188,
    DATA_ID_CHANNEL_LIST_CURRENT_ENABLED = 189,
    DATA_ID_CHANNEL_LISTS_PREVIOUS_PAGE_ENABLED = 190,
    DATA_ID_CHANNEL_LISTS_NEXT_PAGE_ENABLED = 191,
    DATA_ID_CHANNEL_LISTS_CURSOR = 192,
    DATA_ID_CHANNEL_LISTS_INSERT_MENU_ENABLED = 193,
    DATA_ID_CHANNEL_LISTS_DELETE_MENU_ENABLED = 194,
    DATA_ID_CHANNEL_LISTS_DELETE_ROW_ENABLED = 195,
    DATA_ID_CHANNEL_LISTS_CLEAR_COLUMN_ENABLED = 196,
    DATA_ID_CHANNEL_LISTS_DELETE_ROWS_ENABLED = 197,
    DATA_ID_CHANNEL_COUPLING_STATE = 198,
    DATA_ID_TRIGGER_SOURCE = 199,
    DATA_ID_DLOG_TRIGGER_SOURCE = 200,
    DATA_ID_TRIGGER_DELAY = 201,
    DATA_ID_TRIGGER_INITIATE_CONTINUOUSLY = 202,
    DATA_ID_TRIGGER_IS_INITIATED = 203,
    DATA_ID_TRIGGER_STATE = 204,
    DATA_ID_TRIGGER_IS_MANUAL = 205,
    DATA_ID_CHANNEL_HAS_SUPPORT_FOR_CURRENT_DUAL_RANGE = 206,
    DATA_ID_CHANNEL_RANGES_SUPPORTED = 207,
    DATA_ID_CHANNEL_RANGES_MODE = 208,
    DATA_ID_CHANNEL_RANGES_AUTO_RANGING = 209,
    DATA_ID_CHANNEL_RANGES_CURRENTLY_SELECTED = 210,
    DATA_ID_TEXT_MESSAGE = 211,
    DATA_ID_SERIAL_STATUS = 212,
    DATA_ID_SERIAL_IS_CONNECTED = 213,
    DATA_ID_CHANNEL_LIST_COUNTDOWN = 214,
    DATA_ID_CHANNEL_RAMP_COUNTDOWN = 215,
    DATA_ID_IO_PINS = 216,
    DATA_ID_IO_PINS_INHIBIT_STATE = 217,
    DATA_ID_IO_PIN_LABEL = 218,
    DATA_ID_IO_PIN_POLARITY = 219,
    DATA_ID_IO_PIN_FUNCTION_NAME = 220,
    DATA_ID_IO_PIN_UART_MODE = 221,
    DATA_ID_IO_PIN_UART_BAUD = 222,
    DATA_ID_IO_PIN_UART_PARITY = 223,
    DATA_ID_IO_PIN_UART_DATA_BITS = 224,
    DATA_ID_IO_PIN_UART_STOP_BITS = 225,
    DATA_ID_NTP_ENABLED = 226,
    DATA_ID_NTP_SERVER = 227,
    DATA_ID_SYS_DISPLAY_BACKGROUND_LUMINOSITY_STEP = 228,
    DATA_ID_PROGRESS = 229,
    DATA_ID_SELECTED_THEME = 230,
    DATA_ID_CHANNEL_TITLE = 231,
    DATA_ID_CHANNEL_SHORT_TITLE = 232,
    DATA_ID_CHANNEL_SHORT_TITLE_WITHOUT_TRACKING_ICON = 233,
    DATA_ID_CHANNEL_LONG_TITLE = 234,
    DATA_ID_ANIMATIONS_DURATION = 235,
    DATA_ID_SLOT_INFO = 236,
    DATA_ID_SLOT_TEST_RESULT = 237,
    DATA_ID_SLOT_DEFAULT_VIEW = 238,
    DATA_ID_SLOT1_CHANNEL_INDEX = 239,
    DATA_ID_SLOT2_CHANNEL_INDEX = 240,
    DATA_ID_SLOT3_CHANNEL_INDEX = 241,
    DATA_ID_SLOT1_NON_MAPPED_CHANNEL_INDEX = 242,
    DATA_ID_SLOT2_NON_MAPPED_CHANNEL_INDEX = 243,
    DATA_ID_SLOT3_NON_MAPPED_CHANNEL_INDEX = 244,
    DATA_ID_BATTERY = 245,
    DATA_ID_IO_PIN_STATE = 246,
    DATA_ID_SYS_INFO_SDCARD_STATUS = 247,
    DATA_ID_SYS_INFO_HAS_ERROR = 248,
    DATA_ID_SYS_SETTINGS_HAS_ERROR = 249,
    DATA_ID_SYS_INFO_BATTERY_STATUS = 250,
    DATA_ID_SYS_FAN_MODE = 251,
    DATA_ID_SYS_FAN_SPEED = 252,
    DATA_ID_IS_COUPLING_TYPE_UNCOUPLED = 253,
    DATA_ID_IS_COUPLING_TYPE_PARALLEL = 254,
    DATA_ID_IS_COUPLING_TYPE_COMMON_GND = 255,
    DATA_ID_IS_COUPLING_TYPE_SPLIT_RAILS = 256,
    DATA_ID_IS_TRACKING_ALLOWED = 257,
    DATA_ID_IS_COUPLING_PARALLEL_ALLOWED = 258,
    DATA_ID_IS_COUPLING_SERIES_ALLOWED = 259,
    DATA_ID_CHANNEL_COUPLING_ENABLE_TRACKING_MODE = 260,
    DATA_ID_CHANNEL_ACTIVE_COUPLED_LED = 261,
    DATA_ID_IS_COUPLING_TYPE_SERIES = 262,
    DATA_ID_IS_COUPLED_OR_TRACKED = 263,
    DATA_ID_OVERLAY = 264,
    DATA_ID_CHANNELS_WITH_LIST_COUNTER_VISIBLE = 265,
    DATA_ID_CHANNELS_WITH_RAMP_COUNTER_VISIBLE = 266,
    DATA_ID_DLOG_STATE = 267,
    DATA_ID_DLOG_TOGGLE_STATE = 268,
    DATA_ID_RECORDING = 269,
    DATA_ID_CHANNEL_HISTORY_VALUES = 270,
    DATA_ID_RECORDING_READY = 271,
    DATA_ID_NONDRAG_OVERLAY = 272,
    DATA_ID_DLOG_SINGLE_VALUE_OVERLAY = 273,
    DATA_ID_DLOG_MULTIPLE_VALUES_OVERLAY = 274,
    DATA_ID_DLOG_VISIBLE_VALUES = 275,
    DATA_ID_DLOG_VISIBLE_VALUE_LABEL = 276,
    DATA_ID_DLOG_VISIBLE_VALUE_DIV = 277,
    DATA_ID_DLOG_VISIBLE_VALUE_OFFSET = 278,
    DATA_ID_DLOG_VISIBLE_VALUE_CURSOR = 279,
    DATA_ID_DLOG_CURRENT_TIME = 280,
    DATA_ID_DLOG_FILE_LENGTH = 281,
    DATA_ID_DLOG_X_AXIS_OFFSET = 282,
    DATA_ID_DLOG_X_AXIS_DIV = 283,
    DATA_ID_DLOG_X_AXIS_MAX_VALUE = 284,
    DATA_ID_DLOG_X_AXIS_MAX_VALUE_LABEL = 285,
    DATA_ID_IS_SINGLE_PAGE_ON_STACK = 286,
    DATA_ID_IS_SHOW_LIVE_RECORDING = 287,
    DATA_ID_DLOG_VIEW_STATE = 288,
    DATA_ID_DLOG_PERIOD = 289,
    DATA_ID_DLOG_PERIOD_SPEC = 290,
    DATA_ID_DLOG_DURATION = 291,
    DATA_ID_DLOG_FILE_NAME = 292,
    DATA_ID_CHANNEL_OFF_LABEL = 293,
    DATA_ID_FILE_MANAGER_FILES = 294,
    DATA_ID_FILE_MANAGER_FILE_NAME = 295,
    DATA_ID_FILE_MANAGER_FILE_DATE_TIME = 296,
    DATA_ID_FILE_MANAGER_FILE_SIZE = 297,
    DATA_ID_FILE_MANAGER_FILE_SELECTED = 298,
    DATA_ID_FILE_MANAGER_STATE = 299,
    DATA_ID_FILE_MANAGER_HAS_PARENT = 300,
    DATA_ID_FILE_MANAGER_CURRENT_DIRECTORY = 301,
    DATA_ID_FILE_MANAGER_FILE_TYPE = 302,
    DATA_ID_FILE_MANAGER_OPEN_FILE_ENABLED = 303,
    DATA_ID_FILE_MANAGER_UPLOAD_FILE_ENABLED = 304,
    DATA_ID_FILE_MANAGER_RENAME_FILE_ENABLED = 305,
    DATA_ID_FILE_MANAGER_DELETE_FILE_ENABLED = 306,
    DATA_ID_FILE_MANAGER_OPENED_IMAGE = 307,
    DATA_ID_SCRIPT_INFO = 308,
    DATA_ID_SCRIPT_IS_STARTED = 309,
    DATA_ID_KEYPAD_OK_ENABLED = 310,
    DATA_ID_ETHERNET_HOST_NAME = 311,
    DATA_ID_MQTT_HOST = 312,
    DATA_ID_MQTT_PORT = 313,
    DATA_ID_MQTT_USERNAME = 314,
    DATA_ID_MQTT_PASSWORD = 315,
    DATA_ID_MQTT_PERIOD = 316,
    DATA_ID_DLOG_VIEW_SHOW_LABELS = 317,
    DATA_ID_IS_ANY_COUPLING_ALLOWED = 318,
    DATA_ID_IS_COUPLING_SPLIT_RAILS_ALLOWED = 319,
    DATA_ID_LIST_COUNTER_LABEL = 320,
    DATA_ID_RAMP_COUNTER_LABEL = 321,
    DATA_ID_CHANNEL_FIRMWARE_VERSION = 322,
    DATA_ID_FILE_MANAGER_BROWSER_TITLE = 323,
    DATA_ID_CHANNEL_HAS_ERROR_SETTINGS = 324,
    DATA_ID_IS_RESET_BY_IWDG = 325,
    DATA_ID_FILE_MANAGER_BROWSER_IS_SAVE_DIALOG = 326,
    DATA_ID_FILE_MANAGER_STORAGE_INFO = 327,
    DATA_ID_FILE_MANAGER_STORAGE_ALARM = 328,
    DATA_ID_EVENT_QUEUE_IS_LONG_MESSAGE_TEXT = 329,
    DATA_ID_EVENT_QUEUE_EVENT_LONG_MESSAGE_OVERLAY = 330,
    DATA_ID_EVENT_QUEUE_EVENT_IS_SELECTED = 331,
    DATA_ID_DATE_TIME_FORMAT = 332,
    DATA_ID_DATE_TIME_FORMAT_IS_DMY = 333,
    DATA_ID_DATE_TIME_FORMAT_IS_24H = 334,
    DATA_ID_DATE_TIME_AM_PM = 335,
    DATA_ID_IS_MULTI_TRACKING = 336,
    DATA_ID_CHANNEL_COPY_AVAILABLE = 337,
    DATA_ID_CHANNEL_RSENSE_INSTALLED = 338,
    DATA_ID_FILE_MANAGER_SORT_FILES_OPTION = 339,
    DATA_ID_CHANNEL_INFO_BRAND = 340,
    DATA_ID_CHANNEL_INFO_SERIAL = 341,
    DATA_ID_FILE_MANAGER_LIST_VIEW = 342,
    DATA_ID_FILE_MANAGER_IS_LIST_VIEW_OPTION_AVAILABLE = 343,
    DATA_ID_FILE_MANAGER_FILE_ICON = 344,
    DATA_ID_FILE_MANAGER_LAYOUT = 345,
    DATA_ID_FILE_MANAGER_FILE_DESCRIPTION = 346,
    DATA_ID_CAN_SHOW_PREVIOUS_PAGE = 347,
    DATA_ID_FILE_MANAGER_FILE_HAS_DESCRIPTION = 348,
    DATA_ID_FILE_MANAGER_IMAGE_OPEN_STATE = 349,
    DATA_ID_FILE_MANAGER_IMAGE_OPEN_PROGRESS = 350,
    DATA_ID_ALERT_MESSAGE_IS_SET = 351,
    DATA_ID_ASYNC_PROGRESS = 352,
    DATA_ID_IO_PIN_FUNCTION = 353,
    DATA_ID_IO_PIN_PWM_FREQUENCY = 354,
    DATA_ID_IO_PIN_PWM_DUTY = 355,
    DATA_ID_IO_PIN_IS_UART_ENABLED = 356,
    DATA_ID_CHANNEL_VOLTAGE_RAMP_DURATION = 357,
    DATA_ID_CHANNEL_CURRENT_RAMP_DURATION = 358,
    DATA_ID_CHANNEL_OUTPUT_DELAY = 359,
    DATA_ID_CHANNEL_RAMP_STATE = 360,
    DATA_ID_RAMP_AND_DELAY_LIST_SCROLLBAR_ENABLED = 361,
    DATA_ID_MQTT_IN_ERROR = 362,
    DATA_ID_DLOG_VIEW_LEGEND_VIEW_OPTION = 363,
    DATA_ID_CALIBRATION_POINT_MEASURED_VALUE = 364,
    DATA_ID_CALIBRATION_POINT_SET_VALUE = 365,
    DATA_ID_CHANNEL_CALIBRATION_VALUE_TYPE = 366,
    DATA_ID_CHANNEL_CALIBRATION_VALUE_IS_VOLTAGE = 367,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_MOVE_TO_PREVIOUS = 368,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_MOVE_TO_NEXT = 369,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_DELETE = 370,
    DATA_ID_CHANNEL_CALIBRATION_POINT_INFO = 371,
    DATA_ID_CHANNEL_CALIBRATION_CHART = 372,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_SAVE = 373,
    DATA_ID_CHANNEL_CALIBRATION_CHART_ZOOM = 374,
    DATA_ID_SLOTS = 375,
    DATA_ID_SLOT_INDEX = 376,
    DATA_ID_SLOT_TITLE_MAX = 377,
    DATA_ID_SLOT_SHORT_TITLE = 378,
    DATA_ID_SLOT_ERROR_MESSAGE = 379,
    DATA_ID_USB_MODE = 380,
    DATA_ID_USB_CURRENT_MODE = 381,
    DATA_ID_USB_DEVICE_CLASS = 382,
    DATA_ID_USB_KEYBOARD_STATE = 383,
    DATA_ID_CHANNELS_IS_2COL_VIEW = 384,
    DATA_ID_DISPLAY_TEST_COLOR_INDEX = 385,
    DATA_ID_CHANNEL_HAS_ADVANCED_OPTIONS = 386,
    DATA_ID_CHANNEL_HAS_FIRMWARE_UPDATE = 387,
    DATA_ID_CHANNEL_CALIBRATION_VALUE_TYPE_IS_SELECTABLE = 388,
    DATA_ID_SLOT_SERIAL_INFO = 389,
    DATA_ID_SLOT_IS_ENABLED = 390,
    DATA_ID_SLOT_IS_DCPSUPPLY_MODULE = 391,
    DATA_ID_USER_SWITCH_ACTION = 392,
    DATA_ID_NTP_REFRESH_FREQUENCY = 393,
    DATA_ID_CHANNEL_CALIBRATION_IS_POWER_CHANNEL = 394,
    DATA_ID_HAS_CUSTOM_BITMAP = 395,
    DATA_ID_CUSTOM_BITMAP = 396,
    DATA_ID_SLOT_INFO_WITH_FW_VER = 397,
    DATA_ID_MASTER_INFO_WITH_FW_VER = 398,
    DATA_ID_SLOT1_LABELS_AND_COLORS_VIEW = 399,
    DATA_ID_SLOT2_LABELS_AND_COLORS_VIEW = 400,
    DATA_ID_SLOT3_LABELS_AND_COLORS_VIEW = 401,
    DATA_ID_COLORS = 402,
    DATA_ID_KEYPAD_CAN_SET_DEFAULT = 403,
    DATA_ID_LABELS_AND_COLORS_PAGE_SLOT_TITLE = 404,
    DATA_ID_LABELS_AND_COLORS_PAGE_CHANNEL_TITLE = 405,
    DATA_ID_LABELS_AND_COLORS_IS_COLOR_MODIFIED = 406,
    DATA_ID_DLOG_ITEMS = 407,
    DATA_ID_DLOG_ITEMS_NUM_SELECTED = 408,
    DATA_ID_DLOG_ITEM_IS_CHECKED = 409,
    DATA_ID_DLOG_ITEM_CHANNEL = 410,
    DATA_ID_DLOG_ITEM_LABEL = 411,
    DATA_ID_DLOG_ITEMS_SCROLLBAR_ENABLED = 412,
    DATA_ID_DLOG_START_ENABLED = 413,
    DATA_ID_HAS_MULTIPLE_DISK_DRIVES = 414,
    DATA_ID_SELECTED_MASS_STORAGE_DEVICE = 415,
    DATA_ID_FILE_MANAGER_IS_SORT_FILES_OPTION_AVAILABLE = 416,
    DATA_ID_DLOG_PREVIEW_OVERLAY = 417,
    DATA_ID_DLOG_ITEM_IS_AVAILABLE = 418,
    DATA_ID_MODULE_IS_RESYNC_SUPPORTED = 419,
    DATA_ID_CHANNEL_IS_CALIBRATION_VALUE_SOURCE = 420,
    DATA_ID_CALIBRATION_POINT_CAN_EDIT_SET_VALUE = 421,
    DATA_ID_CALIBRATION_POINT_LIVE_MEASURED_VALUE = 422,
    DATA_ID_AC_MAINS = 423,
    DATA_ID_SLOT_IS_2CH_VIEW = 424,
    DATA_ID_COLOR_IS_SELECTED = 425,
    DATA_ID_MASTER_ERROR_MESSAGE = 426,
    DATA_ID_DLOG_PERIOD_HAS_PREDEFINED_VALUES = 427,
    DATA_ID_DLOG_VIEW_SELECTED_TAB = 428,
    DATA_ID_DLOG_BOOKMARKS = 429,
    DATA_ID_DLOG_BOOKMARK_X_VALUE = 430,
    DATA_ID_DLOG_BOOKMARK_TEXT = 431,
    DATA_ID_DLOG_BOOKMARK_IS_SELECTED = 432,
    DATA_ID_DLOG_VIEW_IS_DRAWER_OPEN = 433,
    DATA_ID_DLOG_VIEW_IS_ZOOM_IN_ENABLED = 434,
    DATA_ID_DLOG_VIEW_IS_ZOOM_OUT_ENABLED = 435,
    DATA_ID_DLOG_BOOKMARKS_IS_SCROLLBAR_VISIBLE = 436,
    DATA_ID_DLOG_Y_VALUES_IS_SCROLLBAR_VISIBLE = 437,
    DATA_ID_DLOG_Y_VALUES = 438,
    DATA_ID_DLOG_Y_VALUE_LABEL = 439,
    DATA_ID_DLOG_Y_VALUE_IS_CHECKED = 440,
    DATA_ID_DLOG_Y_VALUE_IS_SELECTED = 441,
    DATA_ID_DLOG_Y_VALUE_IS_ENABLED = 442,
    DATA_ID_DLOG_Y_VALUE_OFFSET = 443,
    DATA_ID_DLOG_Y_VALUE_DIV = 444,
    DATA_ID_DLOG_Y_VALUE_CURSOR = 445,
    DATA_ID_FUNCTION_GENERATOR_CHANNELS = 446,
    DATA_ID_FUNCTION_GENERATOR_ANY_CHANNEL_SELECTED = 447,
    DATA_ID_FUNCTION_GENERATOR_CHANNEL = 448,
    DATA_ID_FUNCTION_GENERATOR_ITEM_LABEL = 449,
    DATA_ID_FUNCTION_GENERATOR_SELECTED_ITEM_LABEL = 450,
    DATA_ID_FUNCTION_GENERATOR_ITEM_IS_CHECKED = 451,
    DATA_ID_FUNCTION_GENERATOR_IS_MAX_SELECTED = 452,
    DATA_ID_FUNCTION_GENERATOR_NUM_SELECTED = 453,
    DATA_ID_FUNCTION_GENERATOR_ITEM_IS_SELECTED = 454,
    DATA_ID_FUNCTION_GENERATOR_WAVEFORM = 455,
    DATA_ID_FUNCTION_GENERATOR_WAVEFORM_LABEL = 456,
    DATA_ID_FUNCTION_GENERATOR_FREQUENCY = 457,
    DATA_ID_FUNCTION_GENERATOR_MODE = 458,
    DATA_ID_FUNCTION_GENERATOR_PHASE_SHIFT = 459,
    DATA_ID_FUNCTION_GENERATOR_AMPLITUDE = 460,
    DATA_ID_FUNCTION_GENERATOR_OFFSET = 461,
    DATA_ID_FUNCTION_GENERATOR_DUTY_CYCLE = 462,
    DATA_ID_FUNCTION_GENERATOR_CANVAS = 463,
    DATA_ID_FUNCTION_GENERATOR_HAS_MODE_SELECT = 464,
    DATA_ID_FUNCTION_GENERATOR_HAS_AMPLITUDE_AND_OFFSET = 465,
    DATA_ID_FUNCTION_GENERATOR_HAS_DUTY_CYCLE = 466,
    DATA_ID_FUNCTION_GENERATOR_IS_FREQ = 467,
    DATA_ID_FUNCTION_GENERATOR_IS_AMPL = 468,
    DATA_ID_FUNCTION_GENERATOR_IS_DC = 469,
    DATA_ID_FUNCTION_GENERATOR_ANY_SELECTED = 470,
    DATA_ID_OVERLAY_MINIMIZED = 471,
    DATA_ID_OVERLAY_HIDDEN = 472,
    DATA_ID_NEXT_CHANNEL_IN_MAX_VIEW_BUTTON_ENABLED = 473,
    DATA_ID_PREV_CHANNEL_IN_MAX_VIEW_BUTTON_ENABLED = 474,
    DATA_ID_IS_TOGGLE_CHANNELS_VIEW_MODE_ENABLED = 475,
    DATA_ID_DLOG_HAS_BOOKMARK = 476,
    DATA_ID_FUNCTION_GENERATOR_IS_ANY_CHANNEL_ACTIVE = 477,
    DATA_ID_TRIGGER_INITIATE_ALL = 478,
    DATA_ID_CHANNEL_OCP_TRIP_LEVEL_INFO = 479,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD = 480,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_OVERLAY = 481,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_OUT_ENABLED = 482,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_IN_ENABLED = 483,
    DATA_ID_SYS_SETTINGS_SCRIPTING_AUTO_START_SCRIPT = 484,
    DATA_ID_SYS_SETTINGS_SCRIPTING_AUTO_START_CONFIRMATION = 485,
    DATA_ID_SYS_SETTINGS_SCRIPTING_AUTO_START_SCRIPT_ENABLED = 486,
    DATA_ID_SYS_PROHIBIT_OUTPUT_ENABLE_IF_EXTERNAL_VOLTAGE_DETECTED = 487,
    DATA_ID_TEST_AGG_CANVAS = 488,
    DATA_ID_TEST_TOUCH_CANVAS = 489,
    DATA_ID_TEST_NEMA_GFX_CANVAS = 490,
    DATA_ID_DEBUG_INFO = 491,
    DATA_ID_POWER_CHANNEL_OFF_STATUS = 492,
    DATA_ID_CHANNEL_REFRESH_RATE = 493,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_MIN = 494,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_MAX = 495,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_MIN = 496,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_MAX = 497,
    DATA_ID_FRONT_PANEL_SLOT1_VIEW = 498,
    DATA_ID_SIMULATOR_LOAD_STATE = 499,
    DATA_ID_SIMULATOR_LOAD_STATE2 = 500,
    DATA_ID_SIMULATOR_LOAD = 501,
    DATA_ID_SIMULATOR_LOAD2 = 502,
    DATA_ID_MAIN_APP_VIEW = 503,
    DATA_ID_FRONT_PANEL_SLOT2_VIEW = 504,
    DATA_ID_FRONT_PANEL_SLOT3_VIEW = 505,
    DATA_ID_FRONT_PANEL_SLOT1_SIZE = 506,
    DATA_ID_FRONT_PANEL_SLOT2_SIZE = 507,
    DATA_ID_FRONT_PANEL_SLOT4_SIZE = 508,
    DATA_ID_FRONT_PANEL_SLOT4_VIEW = 509,
    DATA_ID_FRONT_PANEL_SLOT5_VIEW = 510,
    DATA_ID_DIB_DCM220_SLOT_DEF_2CH_VIEW = 511,
    DATA_ID_DIB_DCM220_SLOT_2CH_CH1_INDEX = 512,
    DATA_ID_DIB_DCM220_SLOT_2CH_CH2_INDEX = 513,
    DATA_ID_DIB_DCM224_PWM_FREQUENCY = 514,
    DATA_ID_DIB_DCM224_PWM_DUTY = 515,
    DATA_ID_DIB_DCM224_COUNTERPHASE_FREQUENCY = 516,
    DATA_ID_DIB_DCM224_COUNTERPHASE_DITHERING = 517,
    DATA_ID_DIB_DCM224_PWM_ENABLED = 518,
    DATA_ID_DIB_DCM224_SLOT_DEF_2CH_VIEW = 519,
    DATA_ID_DIB_DCM224_SLOT_2CH_CH1_INDEX = 520,
    DATA_ID_DIB_DCM224_SLOT_2CH_CH2_INDEX = 521,
    DATA_ID_DIB_MIO168_DIN_PINS = 522,
    DATA_ID_DIB_MIO168_DIN_PINS_1_4 = 523,
    DATA_ID_DIB_MIO168_DIN_PINS_5_8 = 524,
    DATA_ID_DIB_MIO168_DIN_NO = 525,
    DATA_ID_DIB_MIO168_DIN_STATE = 526,
    DATA_ID_DIB_MIO168_DIN_RANGE = 527,
    DATA_ID_DIB_MIO168_DIN_LABEL = 528,
    DATA_ID_DIB_MIO168_DIN_LABEL_LABEL = 529,
    DATA_ID_DIB_MIO168_DIN_SPEED = 530,
    DATA_ID_DIB_MIO168_DOUT_PINS = 531,
    DATA_ID_DIB_MIO168_DOUT_PINS_1_4 = 532,
    DATA_ID_DIB_MIO168_DOUT_PINS_5_8 = 533,
    DATA_ID_DIB_MIO168_DOUT_NO = 534,
    DATA_ID_DIB_MIO168_DOUT_STATE = 535,
    DATA_ID_DIB_MIO168_DOUT_LABEL = 536,
    DATA_ID_DIB_MIO168_DOUT_LABEL_LABEL = 537,
    DATA_ID_DIB_MIO168_DOUT_TRIGGER_MODE = 538,
    DATA_ID_DIB_MIO168_DOUT_TRIGGER_IS_INITIATED = 539,
    DATA_ID_DIB_MIO168_DOUT_FUNCTION_LABEL = 540,
    DATA_ID_DIB_MIO168_AIN_CHANNELS = 541,
    DATA_ID_DIB_MIO168_AIN_LABEL = 542,
    DATA_ID_DIB_MIO168_AIN_LABEL_SHORT = 543,
    DATA_ID_DIB_MIO168_AIN_LABEL_LABEL = 544,
    DATA_ID_DIB_MIO168_AIN_VALUE = 545,
    DATA_ID_DIB_MIO168_AIN_MODE = 546,
    DATA_ID_DIB_MIO168_AIN_RANGE = 547,
    DATA_ID_DIB_MIO168_AIN_IS_DLOG_ACTIVE = 548,
    DATA_ID_DIB_MIO168_AIN_MODE_AND_RANGE = 549,
    DATA_ID_DIB_MIO168_AIN_MODE_IS_MULTIPLE_SELECTION_AVAILABLE = 550,
    DATA_ID_DIB_MIO168_AIN_RANGE_IS_MULTIPLE_SELECTION_AVAILABLE = 551,
    DATA_ID_DIB_MIO168_AIN_IS_OVERFLOW = 552,
    DATA_ID_DIB_MIO168_AIN_HAS_POWER_COLUMN = 553,
    DATA_ID_DIB_MIO168_AIN_HAS_P1 = 554,
    DATA_ID_DIB_MIO168_AIN_P1 = 555,
    DATA_ID_DIB_MIO168_AIN_HAS_P2 = 556,
    DATA_ID_DIB_MIO168_AIN_P2 = 557,
    DATA_ID_DIB_MIO168_AIN_HAS_EFFICIENCY = 558,
    DATA_ID_DIB_MIO168_AIN_CALC_EFFICIENCY = 559,
    DATA_ID_DIB_MIO168_AIN_EFFICIENCY = 560,
    DATA_ID_DIB_MIO168_AIN_ACTIVE_POWER = 561,
    DATA_ID_DIB_MIO168_AIN_REACTIVE_POWER = 562,
    DATA_ID_DIB_MIO168_AIN_VOLT_RMS = 563,
    DATA_ID_DIB_MIO168_AIN_CURR_RMS = 564,
    DATA_ID_DIB_MIO168_AIN_WH = 565,
    DATA_ID_DIB_MIO168_AIN_AH = 566,
    DATA_ID_DIB_MIO168_AIN_APPARENT_POWER = 567,
    DATA_ID_DIB_MIO168_AIN_POWER_FACTOR = 568,
    DATA_ID_DIB_MIO168_AIN_NPLC = 569,
    DATA_ID_DIB_MIO168_AIN_APERTURE = 570,
    DATA_ID_DIB_MIO168_AIN_EFFICIENCY_FORMULA = 571,
    DATA_ID_DIB_MIO168_AIN_IS_AUTO_RANGE = 572,
    DATA_ID_DIB_MIO168_AIN_IS_ERROR = 573,
    DATA_ID_DIB_MIO168_IS_NO_AFE = 574,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_ENABLED = 575,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_CHANNEL = 576,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_RUNNINGTIME_H = 577,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_RUNNINGTIME_M = 578,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_RUNNINGTIME_S = 579,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_EFFICIENCY = 580,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_CALC_EFFICIENCY = 581,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_EFFICIENCY_FORMULA = 582,
    DATA_ID_DIB_MIO168_AOUT_CHANNELS = 583,
    DATA_ID_DIB_MIO168_AOUT_LABEL = 584,
    DATA_ID_DIB_MIO168_AOUT_LABEL_SHORT = 585,
    DATA_ID_DIB_MIO168_AOUT_LABEL_LABEL = 586,
    DATA_ID_DIB_MIO168_AOUT_VALUE = 587,
    DATA_ID_DIB_MIO168_AOUT_VALUE_IS_OFF = 588,
    DATA_ID_DIB_MIO168_AC_ANALYSIS_ALLOWED = 589,
    DATA_ID_DIB_MIO168_AOUT_OUTPUT_ENABLED = 590,
    DATA_ID_DIB_MIO168_AOUT_OUTPUT_MODE = 591,
    DATA_ID_DIB_MIO168_AOUT_VOLTAGE_RANGE = 592,
    DATA_ID_DIB_MIO168_AOUT_CURRENT_RANGE = 593,
    DATA_ID_DIB_MIO168_AOUT_CHANNEL_HAS_SETTINGS = 594,
    DATA_ID_DIB_MIO168_AOUT_MODE_AND_RANGE = 595,
    DATA_ID_DIB_MIO168_AOUT_TRIGGER_MODE = 596,
    DATA_ID_DIB_MIO168_AOUT_TRIGGER_IS_INITIATED = 597,
    DATA_ID_DIB_MIO168_AOUT_FUNCTION_LABEL = 598,
    DATA_ID_DIB_MIO168_PWM_CHANNELS = 599,
    DATA_ID_DIB_MIO168_PWM_LABEL = 600,
    DATA_ID_DIB_MIO168_PWM_LABEL_SHORT = 601,
    DATA_ID_DIB_MIO168_PWM_LABEL_LABEL = 602,
    DATA_ID_DIB_MIO168_PWM_FREQ = 603,
    DATA_ID_DIB_MIO168_PWM_DUTY = 604,
    DATA_ID_DIB_MIO168_DIN_HAS_SPEED = 605,
    DATA_ID_DIB_MIO168_AFE_VERSION = 606,
    DATA_ID_DIB_MIO168_PAGER_LIST = 607,
    DATA_ID_DIB_MIO168_PAGER_IS_SELECTED = 608,
    DATA_ID_DIB_MIO168_PAGER_SELECTED_PAGE = 609,
    DATA_ID_DIB_MIO168_SELECTED_PAGE_IN_DEFAULT_VIEW = 610,
    DATA_ID_DIB_MIO168_SIMULATOR_AFE_VERSION = 611,
    DATA_ID_DIB_MIO168_IS_SETTINGS_PAGE_SELECTED = 612,
    DATA_ID_DIB_SMX46_ROUTES = 613,
    DATA_ID_DIB_SMX46_ROUTE_OPEN = 614,
    DATA_ID_DIB_SMX46_X_LABELS = 615,
    DATA_ID_DIB_SMX46_X_LABEL = 616,
    DATA_ID_DIB_SMX46_Y_LABELS = 617,
    DATA_ID_DIB_SMX46_Y_LABEL = 618,
    DATA_ID_DIB_SMX46_AOUT_CHANNELS = 619,
    DATA_ID_DIB_SMX46_AOUT_VALUE = 620,
    DATA_ID_DIB_SMX46_AOUT_LABEL = 621,
    DATA_ID_DIB_SMX46_AOUT_TRIGGER_MODE = 622,
    DATA_ID_DIB_SMX46_AOUT_TRIGGER_IS_INITIATED = 623,
    DATA_ID_DIB_SMX46_AOUT_FUNCTION_LABEL = 624,
    DATA_ID_DIB_SMX46_RELAY_ON = 625,
    DATA_ID_DIB_SMX46_SIGNAL_RELAY_CYCLES = 626,
    DATA_ID_DIB_SMX46_POWER_RELAY_CYCLES = 627,
    DATA_ID_DIB_PREL6_RELAYS = 628,
    DATA_ID_DIB_PREL6_RELAY_IS_ON = 629,
    DATA_ID_DIB_PREL6_RELAY_LABEL = 630,
    DATA_ID_DIB_PREL6_RELAY_CYCLES = 631,
    DATA_ID_DIB_PREL6_RELAY_LABEL_LABEL = 632,
    DATA_ID_DIB_PREL6_IS_RELAY_1_OR_6 = 633,
    DATA_ID_DIB_MUX14D_P1_RELAYS = 634,
    DATA_ID_DIB_MUX14D_P1_RELAY_LABEL = 635,
    DATA_ID_DIB_MUX14D_P1_RELAY_IS_FIRST = 636,
    DATA_ID_DIB_MUX14D_P1_RELAY_IS_ON = 637,
    DATA_ID_DIB_MUX14D_P1_RELAY_CYCLES = 638,
    DATA_ID_DIB_MUX14D_P1_RELAY_LABEL_LABEL = 639,
    DATA_ID_DIB_MUX14D_P2_RELAYS = 640,
    DATA_ID_DIB_MUX14D_P2_RELAY_LABEL = 641,
    DATA_ID_DIB_MUX14D_P2_RELAY_IS_FIRST = 642,
    DATA_ID_DIB_MUX14D_P2_RELAY_IS_ON = 643,
    DATA_ID_DIB_MUX14D_P2_RELAY_CYCLES = 644,
    DATA_ID_DIB_MUX14D_P2_RELAY_LABEL_LABEL = 645,
    DATA_ID_DIB_MUX14D_EXT_RELAY_IS_ON = 646,
    DATA_ID_DIB_MUX14D_EXT_RELAY_CYCLES = 647,
    DATA_ID_DIB_MUX14D_ADIB1_RELAY_IS_ON = 648,
    DATA_ID_DIB_MUX14D_ADIB1_RELAY_CYCLES = 649,
    DATA_ID_DIB_MUX14D_ADIB2_RELAY_IS_ON = 650,
    DATA_ID_DIB_MUX14D_ADIB2_RELAY_CYCLES = 651,
    DATA_ID_DIB_MUX14D_CJ_TEMP = 652,
    DATA_ID_DIB_MUX14D_MULTIPLE_CONNECTIONS = 653
};

void data_none(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_title_def(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_title_settings(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_output_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_is_cc(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_is_cv(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_u_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value1_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_u_mon(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_u_mon_dac(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_u_limit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value1_limit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_u_edit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_i_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value2_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_i_mon(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_i_mon_dac(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_i_limit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value2_limit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_i_edit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_p_mon(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_other_value_mon(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channels_view_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channels_view_mode_in_default(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channels_view_mode_in_max(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_view_type(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_max_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_max_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value1(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value2(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value3(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ovp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ocp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_opp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_otp_ch(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_otp_aux(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_alert_message(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_alert_message_2(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_alert_message_3(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_edit_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_edit_unit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_edit_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_edit_steps(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_master_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_master_test_result(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_firmware_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_text(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_option1_text(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_option1_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_option2_text(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_option2_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_option3_text(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_option3_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_sign_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_dot_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_unit_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_short_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_temp_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_temp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_on_time_total(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_on_time_last(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_date(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_remark(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_status_ovp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_status_ocp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_status_opp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_status_otp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ovp_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ovp_type(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ovp_level(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ovp_delay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ovp_limit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ocp_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ocp_delay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ocp_limit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_ocp_max_current_limit_cause(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_opp_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_opp_level(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_opp_delay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_opp_limit(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_otp_installed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_otp_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_otp_level(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_protection_otp_delay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_last_event_type(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_events(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_event_type(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_event_message(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_selected_event_message(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_rsense_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_rprog_installed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_rprog_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_tracking_is_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_tracking_is_allowed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_is_par_ser_coupled_or_tracked(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_coupling_type(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_coupling_is_series(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_on_time_total(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_on_time_last(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_temp_aux_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_temp_aux_otp_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_temp_aux_otp_level(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_temp_aux_otp_delay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_temp_aux_otp_is_tripped(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_temp_aux(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_firmware_ver(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_serial_no(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_scpi_ver(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_cpu(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_fan_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_fan_speed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_board_info_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_board_info_revision(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_date(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_year(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_month(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_day(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_time(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_hour(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_minute(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_second(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_time_zone(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_dst(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_set_page_dirty(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profiles_list(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profiles_auto_recall_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profiles_auto_recall_location(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profile_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profile_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profile_remark(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profile_is_auto_recall_location(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profile_channel_u_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profile_channel_i_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_profile_channel_output_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_installed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_and_mqtt_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_connection_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_ip_address(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_dns(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_gateway(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_subnet_mask(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_scpi_port(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_is_connected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_dhcp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_mac(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_output_protection_coupled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_shutdown_when_protection_tripped(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_force_disabling_all_outputs_on_power_up(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_password_is_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_rl_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_sound_is_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_sound_is_click_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_sound_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_view_settings_display_values(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_view_settings_display_value_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_view_settings_display_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_view_settings_scale(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_view_settings_is_custom_scale(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_view_settings_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_view_settings_yt_view_rate(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_encoder_confirmation_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_encoder_moving_up_speed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_encoder_moving_down_speed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_encoder_installed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_display_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_display_brightness(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_trigger_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_trigger_on_list_stop(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_u_trigger_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_i_trigger_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_count(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ramp_and_delay_list(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_dwell(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_dwell_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_voltage(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_voltage_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_current(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_current_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_previous_page_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_next_page_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_cursor(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_insert_menu_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_delete_menu_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_delete_row_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_clear_column_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_lists_delete_rows_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_coupling_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_source(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_trigger_source(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_delay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_initiate_continuously(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_is_initiated(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_is_manual(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_has_support_for_current_dual_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_ranges_supported(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_ranges_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_ranges_auto_ranging(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_ranges_currently_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_text_message(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_serial_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_serial_is_connected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_list_countdown(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_ramp_countdown(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pins(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pins_inhibit_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_polarity(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_function_name(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_uart_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_uart_baud(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_uart_parity(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_uart_data_bits(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_uart_stop_bits(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ntp_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ntp_server(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_display_background_luminosity_step(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_progress(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_selected_theme(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_short_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_short_title_without_tracking_icon(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_long_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_animations_duration(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_test_result(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_default_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot1_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot2_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot3_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot1_non_mapped_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot2_non_mapped_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot3_non_mapped_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_battery(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_sdcard_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_has_error(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_settings_has_error(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_info_battery_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_fan_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_fan_speed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_type_uncoupled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_type_parallel(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_type_common_gnd(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_type_split_rails(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_tracking_allowed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_parallel_allowed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_series_allowed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_coupling_enable_tracking_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_active_coupled_led(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_type_series(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupled_or_tracked(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_overlay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channels_with_list_counter_visible(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channels_with_ramp_counter_visible(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_toggle_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_recording(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_history_values(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_recording_ready(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_nondrag_overlay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_single_value_overlay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_multiple_values_overlay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_visible_values(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_visible_value_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_visible_value_div(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_visible_value_offset(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_visible_value_cursor(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_current_time(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_file_length(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_x_axis_offset(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_x_axis_div(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_x_axis_max_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_x_axis_max_value_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_single_page_on_stack(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_show_live_recording(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_view_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_period(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_period_spec(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_duration(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_file_name(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_off_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_files(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_name(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_date_time(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_size(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_has_parent(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_current_directory(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_type(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_open_file_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_upload_file_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_rename_file_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_delete_file_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_opened_image(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_script_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_script_is_started(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_ok_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ethernet_host_name(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_host(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_port(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_username(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_password(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_period(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_view_show_labels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_any_coupling_allowed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_coupling_split_rails_allowed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_list_counter_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ramp_counter_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_firmware_version(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_browser_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_has_error_settings(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_reset_by_iwdg(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_browser_is_save_dialog(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_storage_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_storage_alarm(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_is_long_message_text(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_event_long_message_overlay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_event_queue_event_is_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_format(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_format_is_dmy(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_format_is_24h(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_date_time_am_pm(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_multi_tracking(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_copy_available(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_rsense_installed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_sort_files_option(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_info_brand(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_info_serial(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_list_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_is_list_view_option_available(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_icon(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_layout(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_description(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_can_show_previous_page(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_file_has_description(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_image_open_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_image_open_progress(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_alert_message_is_set(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_async_progress(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_function(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_pwm_frequency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_pwm_duty(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_io_pin_is_uart_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_voltage_ramp_duration(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_current_ramp_duration(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_output_delay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_ramp_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ramp_and_delay_list_scrollbar_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_mqtt_in_error(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_view_legend_view_option(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_calibration_point_measured_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_calibration_point_set_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_value_type(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_value_is_voltage(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_point_can_move_to_previous(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_point_can_move_to_next(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_point_can_delete(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_point_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_chart(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_point_can_save(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_chart_zoom(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slots(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_title_max(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_short_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_error_message(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_current_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_device_class(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_keyboard_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channels_is_2col_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_display_test_color_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_has_advanced_options(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_has_firmware_update(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_value_type_is_selectable(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_serial_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_is_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_is_dcpsupply_module(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_user_switch_action(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ntp_refresh_frequency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_is_power_channel(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_has_custom_bitmap(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_custom_bitmap(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_info_with_fw_ver(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_master_info_with_fw_ver(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot1_labels_and_colors_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot2_labels_and_colors_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot3_labels_and_colors_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_colors(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_keypad_can_set_default(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_labels_and_colors_page_slot_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_labels_and_colors_page_channel_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_labels_and_colors_is_color_modified(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_items(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_items_num_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_item_is_checked(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_item_channel(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_item_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_items_scrollbar_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_start_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_has_multiple_disk_drives(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_selected_mass_storage_device(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_file_manager_is_sort_files_option_available(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_preview_overlay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_item_is_available(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_module_is_resync_supported(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_is_calibration_value_source(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_calibration_point_can_edit_set_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_calibration_point_live_measured_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_ac_mains(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_is_2ch_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_color_is_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_master_error_message(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_period_has_predefined_values(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_view_selected_tab(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_bookmarks(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_bookmark_x_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_bookmark_text(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_bookmark_is_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_view_is_drawer_open(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_view_is_zoom_in_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_view_is_zoom_out_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_bookmarks_is_scrollbar_visible(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_values_is_scrollbar_visible(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_values(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_value_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_value_is_checked(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_value_is_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_value_is_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_value_offset(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_value_div(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_y_value_cursor(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_channels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_any_channel_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_channel(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_item_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_selected_item_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_item_is_checked(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_is_max_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_num_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_item_is_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_waveform(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_waveform_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_frequency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_phase_shift(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_amplitude(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_offset(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_duty_cycle(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_canvas(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_has_mode_select(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_has_amplitude_and_offset(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_has_duty_cycle(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_is_freq(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_is_ampl(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_is_dc(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_any_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_overlay_minimized(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_overlay_hidden(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_next_channel_in_max_view_button_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_prev_channel_in_max_view_button_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_is_toggle_channels_view_mode_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_has_bookmark(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_is_any_channel_active(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_initiate_all(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_ocp_trip_level_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_preview_period(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_preview_overlay(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_preview_period_zoom_out_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_function_generator_preview_period_zoom_in_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_settings_scripting_auto_start_script(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_settings_scripting_auto_start_confirmation(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_settings_scripting_auto_start_script_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_sys_prohibit_output_enable_if_external_voltage_detected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_test_agg_canvas(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_test_touch_canvas(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_test_nema_gfx_canvas(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_debug_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_power_channel_off_status(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_refresh_rate(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value1_min(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value1_max(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value2_min(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_display_value2_max(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_front_panel_slot1_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_simulator_load_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_simulator_load_state2(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_simulator_load(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_simulator_load2(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_main_app_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_front_panel_slot2_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_front_panel_slot3_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_front_panel_slot1_size(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_front_panel_slot2_size(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_front_panel_slot4_size(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_front_panel_slot4_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_front_panel_slot5_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm220_slot_def_2ch_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm220_slot_2ch_ch1_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm220_slot_2ch_ch2_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_pwm_frequency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_pwm_duty(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_counterphase_frequency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_counterphase_dithering(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_pwm_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_slot_def_2ch_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_slot_2ch_ch1_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_dcm224_slot_2ch_ch2_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_pins(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_pins_1_4(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_pins_5_8(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_no(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_speed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_pins(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_pins_1_4(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_pins_5_8(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_no(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_trigger_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_trigger_is_initiated(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_dout_function_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_channels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_label_short(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_is_dlog_active(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_mode_and_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_mode_is_multiple_selection_available(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_range_is_multiple_selection_available(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_is_overflow(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_has_power_column(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_has_p1(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_p1(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_has_p2(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_p2(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_has_efficiency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_calc_efficiency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_efficiency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_active_power(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_reactive_power(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_volt_rms(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_curr_rms(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_wh(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_ah(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_apparent_power(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_power_factor(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_nplc(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_aperture(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_efficiency_formula(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_is_auto_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ain_is_error(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_is_no_afe(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_channel(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_runningtime_h(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_runningtime_m(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_runningtime_s(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_efficiency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_calc_efficiency(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_efficiency_formula(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_channels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_label_short(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_value_is_off(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_ac_analysis_allowed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_output_enabled(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_output_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_voltage_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_current_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_channel_has_settings(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_mode_and_range(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_trigger_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_trigger_is_initiated(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_aout_function_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pwm_channels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pwm_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pwm_label_short(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pwm_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pwm_freq(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pwm_duty(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_din_has_speed(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_afe_version(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pager_list(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pager_is_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_pager_selected_page(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_selected_page_in_default_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_simulator_afe_version(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mio168_is_settings_page_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_routes(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_route_open(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_x_labels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_x_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_y_labels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_y_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_aout_channels(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_aout_value(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_aout_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_aout_trigger_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_aout_trigger_is_initiated(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_aout_function_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_relay_on(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_signal_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_smx46_power_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_prel6_relays(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_prel6_relay_is_on(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_prel6_relay_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_prel6_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_prel6_relay_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_prel6_is_relay_1_or_6(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p1_relays(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p1_relay_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p1_relay_is_first(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p1_relay_is_on(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p1_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p1_relay_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p2_relays(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p2_relay_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p2_relay_is_first(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p2_relay_is_on(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p2_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_p2_relay_label_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_ext_relay_is_on(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_ext_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_adib1_relay_is_on(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_adib1_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_adib2_relay_is_on(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_adib2_relay_cycles(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_cj_temp(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dib_mux14d_multiple_connections(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);

typedef void (*DataOperationsFunction)(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value);

extern DataOperationsFunction g_dataOperationsFunctions[];

enum ActionsEnum {
    ACTION_ID_NONE = 0,
    ACTION_ID_SHOW_SLOT_SETTINGS = 1,
    ACTION_ID_TOGGLE_SLOT_MAX_VIEW = 2,
    ACTION_ID_SHOW_MAIN_PAGE = 3,
    ACTION_ID_CHANNEL_TOGGLE_OUTPUT = 4,
    ACTION_ID_EDIT = 5,
    ACTION_ID_EXIT_EDIT_MODE = 6,
    ACTION_ID_KEYPAD_KEY = 7,
    ACTION_ID_KEYPAD_SPACE = 8,
    ACTION_ID_KEYPAD_BACK = 9,
    ACTION_ID_KEYPAD_CLEAR = 10,
    ACTION_ID_TOGGLE_KEYPAD_MODE = 11,
    ACTION_ID_KEYPAD_OK = 12,
    ACTION_ID_KEYPAD_CANCEL = 13,
    ACTION_ID_KEYPAD_SIGN = 14,
    ACTION_ID_KEYPAD_UNIT = 15,
    ACTION_ID_KEYPAD_OPTION1 = 16,
    ACTION_ID_KEYPAD_OPTION2 = 17,
    ACTION_ID_YES = 18,
    ACTION_ID_NO = 19,
    ACTION_ID_OK = 20,
    ACTION_ID_CANCEL = 21,
    ACTION_ID_LATER = 22,
    ACTION_ID_STAND_BY = 23,
    ACTION_ID_SHOW_PREVIOUS_PAGE = 24,
    ACTION_ID_SHOW_EVENT_QUEUE = 25,
    ACTION_ID_SHOW_SYS_SETTINGS = 26,
    ACTION_ID_SHOW_SYS_SETTINGS_TRIGGER = 27,
    ACTION_ID_SHOW_SYS_SETTINGS_IO = 28,
    ACTION_ID_SHOW_SYS_SETTINGS_DATE_TIME = 29,
    ACTION_ID_SHOW_SYS_SETTINGS_DISPLAY = 30,
    ACTION_ID_SHOW_SYS_SETTINGS_SERIAL = 31,
    ACTION_ID_SHOW_SYS_SETTINGS_ETHERNET = 32,
    ACTION_ID_SHOW_SYS_SETTINGS_PROTECTIONS = 33,
    ACTION_ID_SHOW_SYS_SETTINGS_AUX_OTP = 34,
    ACTION_ID_SHOW_SYS_SETTINGS_SOUND = 35,
    ACTION_ID_SHOW_SYS_SETTINGS_ENCODER = 36,
    ACTION_ID_SHOW_SYS_INFO = 37,
    ACTION_ID_SHOW_CH_SETTINGS = 38,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OCP = 39,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OVP = 40,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OPP = 41,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OTP = 42,
    ACTION_ID_SHOW_CH_SETTINGS_TRIGGER = 43,
    ACTION_ID_SHOW_CH_SETTINGS_LISTS = 44,
    ACTION_ID_SHOW_CH_SETTINGS_ADV_OPTIONS = 45,
    ACTION_ID_SHOW_CH_SETTINGS_ADV_RANGES = 46,
    ACTION_ID_SHOW_CH_SETTINGS_ADV_VIEW = 47,
    ACTION_ID_SHOW_CH_SETTINGS_INFO = 48,
    ACTION_ID_SHOW_CH_SETTINGS_CAL = 49,
    ACTION_ID_EDIT_CALIBRATION_PASSWORD = 50,
    ACTION_ID_CH_SETTINGS_CALIBRATION_START_CALIBRATION = 51,
    ACTION_ID_CH_SETTINGS_CALIBRATION_TOGGLE_ENABLE = 52,
    ACTION_ID_CH_SETTINGS_PROT_CLEAR = 53,
    ACTION_ID_CH_SETTINGS_PROT_TOGGLE_STATE = 54,
    ACTION_ID_CH_SETTINGS_PROT_TOGGLE_TYPE = 55,
    ACTION_ID_CH_SETTINGS_PROT_EDIT_LIMIT = 56,
    ACTION_ID_CH_SETTINGS_PROT_EDIT_LEVEL = 57,
    ACTION_ID_CH_SETTINGS_PROT_EDIT_DELAY = 58,
    ACTION_ID_SET = 59,
    ACTION_ID_DISCARD = 60,
    ACTION_ID_EDIT_FIELD = 61,
    ACTION_ID_CH_SETTINGS_ADV_REMOTE_TOGGLE_SENSE = 62,
    ACTION_ID_CH_SETTINGS_ADV_REMOTE_TOGGLE_PROGRAMMING = 63,
    ACTION_ID_DATE_TIME_SELECT_DST_RULE = 64,
    ACTION_ID_SHOW_USER_PROFILES = 65,
    ACTION_ID_SHOW_USER_PROFILE_SETTINGS = 66,
    ACTION_ID_PROFILES_TOGGLE_AUTO_RECALL = 67,
    ACTION_ID_PROFILE_TOGGLE_IS_AUTO_RECALL_LOCATION = 68,
    ACTION_ID_PROFILE_RECALL = 69,
    ACTION_ID_PROFILE_SAVE = 70,
    ACTION_ID_PROFILE_DELETE = 71,
    ACTION_ID_PROFILE_EDIT_REMARK = 72,
    ACTION_ID_TOGGLE_CHANNELS_VIEW_MODE = 73,
    ACTION_ID_ETHERNET_TOGGLE = 74,
    ACTION_ID_MQTT_TOGGLE = 75,
    ACTION_ID_ETHERNET_TOGGLE_DHCP = 76,
    ACTION_ID_ETHERNET_EDIT_MAC_ADDRESS = 77,
    ACTION_ID_ETHERNET_EDIT_STATIC_ADDRESS = 78,
    ACTION_ID_ETHERNET_EDIT_IP_ADDRESS = 79,
    ACTION_ID_ETHERNET_EDIT_DNS = 80,
    ACTION_ID_ETHERNET_EDIT_GATEWAY = 81,
    ACTION_ID_ETHERNET_EDIT_SUBNET_MASK = 82,
    ACTION_ID_ETHERNET_EDIT_SCPI_PORT = 83,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_TOGGLE_OUTPUT_PROTECTION_COUPLE = 84,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_TOGGLE_SHUTDOWN_WHEN_PROTECTION_TRIPPED = 85,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_TOGGLE_FORCE_DISABLING_ALL_OUTPUTS_ON_POWER_UP = 86,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_TOGGLE_STATE = 87,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_EDIT_LEVEL = 88,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_EDIT_DELAY = 89,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_CLEAR = 90,
    ACTION_ID_EDIT_SYSTEM_PASSWORD = 91,
    ACTION_ID_SYS_FRONT_PANEL_LOCK = 92,
    ACTION_ID_SYS_FRONT_PANEL_UNLOCK = 93,
    ACTION_ID_SYS_SETTINGS_SOUND_TOGGLE = 94,
    ACTION_ID_SYS_SETTINGS_SOUND_TOGGLE_CLICK = 95,
    ACTION_ID_CH_SETTINGS_ADV_VIEW_EDIT = 96,
    ACTION_ID_SYS_SETTINGS_ENCODER_TOGGLE_CONFIRMATION_MODE = 97,
    ACTION_ID_TURN_DISPLAY_OFF = 98,
    ACTION_ID_CH_SETTINGS_TRIGGER_EDIT_TRIGGER_MODE = 99,
    ACTION_ID_CH_SETTINGS_LISTS_EDIT_LIST_COUNT = 100,
    ACTION_ID_CH_SETTINGS_LISTS_EDIT_ON_LIST_STOP = 101,
    ACTION_ID_CHANNEL_LISTS_PREVIOUS_PAGE = 102,
    ACTION_ID_CHANNEL_LISTS_NEXT_PAGE = 103,
    ACTION_ID_CHANNEL_LISTS_EDIT = 104,
    ACTION_ID_SHOW_CHANNEL_LISTS_INSERT_MENU = 105,
    ACTION_ID_SHOW_CHANNEL_LISTS_DELETE_MENU = 106,
    ACTION_ID_CHANNEL_LISTS_INSERT_ROW_ABOVE = 107,
    ACTION_ID_CHANNEL_LISTS_INSERT_ROW_BELOW = 108,
    ACTION_ID_CHANNEL_LISTS_DELETE_ROW = 109,
    ACTION_ID_CHANNEL_LISTS_CLEAR_COLUMN = 110,
    ACTION_ID_CHANNEL_LISTS_DELETE_ROWS = 111,
    ACTION_ID_CHANNEL_LISTS_DELETE_ALL = 112,
    ACTION_ID_TRIGGER_SELECT_SOURCE = 113,
    ACTION_ID_TRIGGER_EDIT_DELAY = 114,
    ACTION_ID_TRIGGER_TOGGLE_INITIATE_CONTINUOUSLY = 115,
    ACTION_ID_TRIGGER_GENERATE_MANUAL = 116,
    ACTION_ID_TRIGGER_SHOW_GENERAL_SETTINGS = 117,
    ACTION_ID_SHOW_STAND_BY_MENU = 118,
    ACTION_ID_RESET = 119,
    ACTION_ID_CH_SETTINGS_ADV_RANGES_SELECT_MODE = 120,
    ACTION_ID_CH_SETTINGS_ADV_RANGES_TOGGLE_AUTO_RANGING = 121,
    ACTION_ID_IO_PIN_TOGGLE_POLARITY = 122,
    ACTION_ID_IO_PIN_SELECT_FUNCTION = 123,
    ACTION_ID_IO_PIN_SELECT_UART_MODE = 124,
    ACTION_ID_IO_PIN_SELECT_UART_BAUD = 125,
    ACTION_ID_IO_PIN_SELECT_UART_PARITY = 126,
    ACTION_ID_IO_PIN_SELECT_UART_DATA_BITS = 127,
    ACTION_ID_IO_PIN_SELECT_UART_STOP_BITS = 128,
    ACTION_ID_NTP_TOGGLE = 129,
    ACTION_ID_NTP_EDIT_SERVER = 130,
    ACTION_ID_SELECT_THEME = 131,
    ACTION_ID_TOGGLE_CHANNELS_MAX_VIEW = 132,
    ACTION_ID_EDIT_ANIMATIONS_DURATION = 133,
    ACTION_ID_RESTART = 134,
    ACTION_ID_USER_SWITCH_CLICKED = 135,
    ACTION_ID_IO_PIN_TOGGLE_STATE = 136,
    ACTION_ID_SYS_SETTINGS_FAN_TOGGLE_MODE = 137,
    ACTION_ID_SYS_SETTINGS_FAN_EDIT_SPEED = 138,
    ACTION_ID_SHOW_SYS_SETTINGS_TRACKING = 139,
    ACTION_ID_SHOW_SYS_SETTINGS_COUPLING = 140,
    ACTION_ID_SET_COUPLING_UNCOUPLED = 141,
    ACTION_ID_SET_COUPLING_PARALLEL = 142,
    ACTION_ID_SET_COUPLING_SERIES = 143,
    ACTION_ID_SET_COUPLING_COMMON_GND = 144,
    ACTION_ID_SET_COUPLING_SPLIT_RAILS = 145,
    ACTION_ID_TOGGLE_CHANNEL_TRACKING = 146,
    ACTION_ID_TOGGLE_ENABLE_TRACKING_MODE_IN_COUPLING = 147,
    ACTION_ID_DRAG_OVERLAY = 148,
    ACTION_ID_DLOG_TOGGLE = 149,
    ACTION_ID_SHOW_DLOG_VIEW = 150,
    ACTION_ID_SELECT_USER_SWITCH_ACTION = 151,
    ACTION_ID_SHOW_FILE_MANAGER = 152,
    ACTION_ID_FILE_MANAGER_SELECT_FILE = 153,
    ACTION_ID_FILE_MANAGER_GO_TO_PARENT = 154,
    ACTION_ID_FILE_MANAGER_OPEN_FILE = 155,
    ACTION_ID_FILE_MANAGER_UPLOAD_FILE = 156,
    ACTION_ID_FILE_MANAGER_RENAME_FILE = 157,
    ACTION_ID_FILE_MANAGER_DELETE_FILE = 158,
    ACTION_ID_SHOW_DLOG_PARAMS = 159,
    ACTION_ID_DLOG_EDIT_PERIOD = 160,
    ACTION_ID_DLOG_EDIT_DURATION = 161,
    ACTION_ID_DLOG_EDIT_FILE_NAME = 162,
    ACTION_ID_DLOG_VIEW_TOGGLE_DRAWER = 163,
    ACTION_ID_FILE_MANAGER_SORT_BY = 164,
    ACTION_ID_DLOG_AUTO_SCALE = 165,
    ACTION_ID_DLOG_UPLOAD = 166,
    ACTION_ID_ETHERNET_EDIT_HOST_NAME = 167,
    ACTION_ID_MQTT_EDIT_HOST = 168,
    ACTION_ID_MQTT_EDIT_PORT = 169,
    ACTION_ID_MQTT_EDIT_USERNAME = 170,
    ACTION_ID_MQTT_EDIT_PASSWORD = 171,
    ACTION_ID_MQTT_EDIT_PERIOD = 172,
    ACTION_ID_SHOW_SYS_SETTINGS_MQTT = 173,
    ACTION_ID_DLOG_SCALE_TO_FIT = 174,
    ACTION_ID_DLOG_VIEW_TOGGLE_LABELS = 175,
    ACTION_ID_DLOG_VIEW_SELECT_VISIBLE_VALUE = 176,
    ACTION_ID_CHANNEL_UPDATE_FIRMWARE = 177,
    ACTION_ID_SHUTDOWN = 178,
    ACTION_ID_SHOW_CHANNEL_LISTS_FILE_MENU = 179,
    ACTION_ID_CHANNEL_LISTS_FILE_IMPORT = 180,
    ACTION_ID_CHANNEL_LISTS_FILE_EXPORT = 181,
    ACTION_ID_FILE_MANAGER_NEW_FILE = 182,
    ACTION_ID_PROFILE_IMPORT = 183,
    ACTION_ID_PROFILE_EXPORT = 184,
    ACTION_ID_EVENT_QUEUE_FILTER = 185,
    ACTION_ID_EVENT_QUEUE_SELECT_EVENT = 186,
    ACTION_ID_DATE_TIME_SELECT_FORMAT = 187,
    ACTION_ID_DATE_TIME_TOGGLE_AM_PM = 188,
    ACTION_ID_EDIT_NO_FOCUS = 189,
    ACTION_ID_UNTRACK_ALL = 190,
    ACTION_ID_CH_SETTINGS_COPY = 191,
    ACTION_ID_SHOW_SYS_SETTINGS_ETHERNET_ERROR = 192,
    ACTION_ID_FILE_MANAGER_SELECT_LIST_VIEW = 193,
    ACTION_ID_SHOW_SYS_SETTINGS_RAMP_AND_DELAY = 194,
    ACTION_ID_CHANNEL_TOGGLE_RAMP_STATE = 195,
    ACTION_ID_DLOG_VIEW_SELECT_LEGEND_VIEW_OPTION = 196,
    ACTION_ID_SELECT_CHANNEL_CALIBRATION_VALUE_TYPE = 197,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_NEXT = 198,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_PREVIOUS = 199,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_DELETE = 200,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_SAVE = 201,
    ACTION_ID_CHANNEL_CALIBRATION_CHART_ZOOM = 202,
    ACTION_ID_CH_SETTINGS_CALIBRATION_VIEW_POINTS = 203,
    ACTION_ID_SELECT_USB_MODE = 204,
    ACTION_ID_SELECT_USB_DEVICE_CLASS = 205,
    ACTION_ID_TOGGLE_DISPLAY_TEST_COLOR_INDEX = 206,
    ACTION_ID_SHOW_DISPLAY_TEST_PAGE = 207,
    ACTION_ID_EDIT_NTP_REFRESH_FREQUENCY = 208,
    ACTION_ID_KEYPAD_OPTION3 = 209,
    ACTION_ID_SHOW_LABELS_AND_COLORS = 210,
    ACTION_ID_CHANGE_SLOT_LABEL = 211,
    ACTION_ID_CHANGE_CHANNEL_LABEL = 212,
    ACTION_ID_SHOW_CHANNEL_COLOR_PICKER = 213,
    ACTION_ID_PICK_COLOR = 214,
    ACTION_ID_KEYPAD_SET_DEFAULT = 215,
    ACTION_ID_SHOW_SLOT_COLOR_PICKER = 216,
    ACTION_ID_PICK_DEFAULT_COLOR = 217,
    ACTION_ID_DLOG_ITEM_TOGGLE = 218,
    ACTION_ID_DLOG_TRIGGER_SELECT_SOURCE = 219,
    ACTION_ID_SELECT_MASS_STORAGE_DEVICE = 220,
    ACTION_ID_MODULE_RESYNC = 221,
    ACTION_ID_SELECT_AC_MAINS = 222,
    ACTION_ID_CH_SETTINGS_OVP_PROT_CLEAR = 223,
    ACTION_ID_CH_SETTINGS_OCP_PROT_CLEAR = 224,
    ACTION_ID_CH_SETTINGS_OPP_PROT_CLEAR = 225,
    ACTION_ID_CH_SETTINGS_OTP_PROT_CLEAR = 226,
    ACTION_ID_DLOG_PERIOD_SELECT_PREDEFINED_VALUE = 227,
    ACTION_ID_DLOG_VIEW_SELECT_BOOKMARKS_TAB = 228,
    ACTION_ID_DLOG_VIEW_SELECT_OPTIONS_TAB = 229,
    ACTION_ID_DLOG_VIEW_SELECT_BOOKMARK = 230,
    ACTION_ID_DLOG_VIEW_ZOOM_IN = 231,
    ACTION_ID_DLOG_VIEW_ZOOM_OUT = 232,
    ACTION_ID_DLOG_VIEW_SELECT_Y_VALUES_TAB = 233,
    ACTION_ID_DLOG_VIEW_SELECT_Y_VALUE = 234,
    ACTION_ID_DLOG_VIEW_TOGGLE_Y_VALUE_VISIBLE = 235,
    ACTION_ID_SCROLL = 236,
    ACTION_ID_SHOW_PINOUT = 237,
    ACTION_ID_SHOW_SYS_SETTINGS_FUNCTION_GENERATOR = 238,
    ACTION_ID_FUNCTION_GENERATOR_SELECT_WAVEFORM = 239,
    ACTION_ID_FUNCTION_GENERATOR_ITEM_TOGGLE_SELECTED = 240,
    ACTION_ID_FUNCTION_GENERATOR_ITEM_TOGGLE_CHECKED = 241,
    ACTION_ID_FUNCTION_GENERATOR_SELECT_CHANNELS = 242,
    ACTION_ID_FUNCTION_GENERATOR_MODE_SELECT_MODE = 243,
    ACTION_ID_SHOW_SYS_SETTINGS_FUNCTION_GENERATOR_SELECT_CHANNEL = 244,
    ACTION_ID_TRIGGER_MANUALLY = 245,
    ACTION_ID_FUNCTION_GENERATOR_TRIGGER = 246,
    ACTION_ID_FUNCTION_GENERATOR_TOGGLE_FREQ = 247,
    ACTION_ID_FUNCTION_GENERATOR_TOGGLE_AMPL = 248,
    ACTION_ID_FUNCTION_GENERATOR_DESELECT_ALL = 249,
    ACTION_ID_TOGGLE_OVERLAY_MINIMIZED = 250,
    ACTION_ID_HIDE_OVERLAY = 251,
    ACTION_ID_SHOW_OVERLAY = 252,
    ACTION_ID_HIDE_OVERLAY_LONG_TOUCH = 253,
    ACTION_ID_SHOW_NEXT_CHANNEL_IN_MAX_VIEW = 254,
    ACTION_ID_SHOW_PREV_CHANNEL_IN_MAX_VIEW = 255,
    ACTION_ID_FUNCTION_GENERATOR_SHOW_PREVIOUS_PAGE = 256,
    ACTION_ID_TRIGGER_TOGGLE_INITIATE_ALL = 257,
    ACTION_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_IN = 258,
    ACTION_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_OUT = 259,
    ACTION_ID_FUNCTION_GENERATOR_TOGGLE_SELECTED_ITEM = 260,
    ACTION_ID_SHOW_SYS_SETTINGS_SCRIPTING = 261,
    ACTION_ID_SYS_SETTINGS_SCRIPTING_SELECT_AUTO_START_SCRIPT = 262,
    ACTION_ID_SYS_SETTINGS_SCRIPTING_TOGGLE_AUTO_START_CONFIRMATION = 263,
    ACTION_ID_SYS_SETTINGS_SCRIPTING_CLEAR_AUTO_START_SCRIPT = 264,
    ACTION_ID_TOGGLE_SYS_PROHIBIT_OUTPUT_ENABLE_IF_EXTERNAL_VOLTAGE_DETECTED = 265,
    ACTION_ID_FRONT_PANEL_SELECT_SLOT1 = 266,
    ACTION_ID_FRONT_PANEL_SELECT_SLOT2 = 267,
    ACTION_ID_FRONT_PANEL_SELECT_SLOT3 = 268,
    ACTION_ID_SIMULATOR_LOAD = 269,
    ACTION_ID_FRONT_PANEL_SELECT_SLOT4 = 270,
    ACTION_ID_FRONT_PANEL_SELECT_SLOT5 = 271,
    ACTION_ID_DIB_DCM224_CH_SETTINGS_ADV_TOGGLE_COUNTERPHASE_DITHERING = 272,
    ACTION_ID_DIB_DCM224_CH_SETTINGS_ADV_TOGGLE_PWM_ENABLED = 273,
    ACTION_ID_DIB_MIO168_DIN_SHOW_CONFIGURATION = 274,
    ACTION_ID_DIB_MIO168_DIN_SELECT_RANGE = 275,
    ACTION_ID_DIB_MIO168_DIN_SELECT_SPEED = 276,
    ACTION_ID_DIB_MIO168_DOUT_TOGGLE_STATE = 277,
    ACTION_ID_DIB_MIO168_DOUT_SELECT_TRIGGER_MODE = 278,
    ACTION_ID_DIB_MIO168_DOUT_SHOW_CONFIGURATION = 279,
    ACTION_ID_DIB_MIO168_DOUT_SHOW_FUNCTION = 280,
    ACTION_ID_DIB_MIO168_AIN_SHOW_CONFIGURATION = 281,
    ACTION_ID_DIB_MIO168_AIN_SELECT_MODE = 282,
    ACTION_ID_DIB_MIO168_AIN_SELECT_RANGE = 283,
    ACTION_ID_DIB_MIO168_AIN_CHANGE_LABEL = 284,
    ACTION_ID_DIB_MIO168_AIN_SELECT_MODE_AND_RANGE = 285,
    ACTION_ID_DIB_MIO168_AIN_TOGGLE_EFFICIENCY_FORMULA = 286,
    ACTION_ID_DIB_MIO168_AOUT_TOGGLE_OUTPUT_ENABLED = 287,
    ACTION_ID_DIB_MIO168_AOUT_SELECT_OUTPUT_MODE = 288,
    ACTION_ID_DIB_MIO168_AOUT_SELECT_VOLTAGE_RANGE = 289,
    ACTION_ID_DIB_MIO168_AOUT_SELECT_CURRENT_RANGE = 290,
    ACTION_ID_DIB_MIO168_AOUT_SELECT_MODE_AND_RANGE = 291,
    ACTION_ID_DIB_MIO168_AOUT_SHOW_CONFIGURATION = 292,
    ACTION_ID_DIB_MIO168_AOUT_CHANGE_LABEL = 293,
    ACTION_ID_DIB_MIO168_AOUT_SELECT_TRIGGER_MODE = 294,
    ACTION_ID_DIB_MIO168_AOUT_SHOW_FUNCTION = 295,
    ACTION_ID_DIB_MIO168_SHOW_INFO = 296,
    ACTION_ID_DIB_MIO168_SHOW_CALIBRATION = 297,
    ACTION_ID_DIB_MIO168_SHOW_CHANNEL_LABELS = 298,
    ACTION_ID_DIB_MIO168_SHOW_DIN_CHANNEL_LABELS = 299,
    ACTION_ID_DIB_MIO168_SHOW_DOUT_CHANNEL_LABELS = 300,
    ACTION_ID_DIB_MIO168_CHANGE_DIN_LABEL = 301,
    ACTION_ID_DIB_MIO168_CHANGE_DOUT_LABEL = 302,
    ACTION_ID_DIB_MIO168_PWM_CHANGE_LABEL = 303,
    ACTION_ID_DIB_MIO168_PAGER_SELECT_PAGE = 304,
    ACTION_ID_DIB_MIO168_SELECT_SIMULATOR_AFE_VERSION = 305,
    ACTION_ID_DIB_MIO168_SHOW_SLOT_SETTINGS_IN_MAX_VIEW = 306,
    ACTION_ID_DIB_MIO168_SELECT_PAGE_IN_DEFAULT_VIEW = 307,
    ACTION_ID_DIB_MIO168_AIN_TOGGLE_AC_ANALYSIS = 308,
    ACTION_ID_DIB_MIO168_AIN_AC_ANALYSIS_TOGGLE_CHANNEL = 309,
    ACTION_ID_DIB_MIO168_AIN_AC_ANALYSIS_TOGGLE_EFFICIENCY = 310,
    ACTION_ID_DIB_SMX46_TOGGLE_ROUTE = 311,
    ACTION_ID_DIB_SMX46_TOGGLE_RELAY = 312,
    ACTION_ID_DIB_SMX46_SHOW_CONFIGURE_ROUTES = 313,
    ACTION_ID_DIB_SMX46_CLEAR_ALL_ROUTES = 314,
    ACTION_ID_DIB_SMX46_CLEAR_ALL_LABELS = 315,
    ACTION_ID_DIB_SMX46_SHOW_INFO = 316,
    ACTION_ID_DIB_SMX46_SHOW_RELAY_CYCLES = 317,
    ACTION_ID_DIB_SMX46_EDIT_Y_LABEL = 318,
    ACTION_ID_DIB_SMX46_EDIT_X_LABEL = 319,
    ACTION_ID_DIB_SMX46_CHANGE_SUBCHANNEL_LABEL = 320,
    ACTION_ID_DIB_SMX46_AOUT_SHOW_CONFIGURATION = 321,
    ACTION_ID_DIB_SMX46_AOUT_SELECT_TRIGGER_MODE = 322,
    ACTION_ID_DIB_SMX46_AOUT_SHOW_FUNCTION = 323,
    ACTION_ID_DIB_SMX46_AOUT_SHOW_CALIBRATION = 324,
    ACTION_ID_DIB_PREL6_TOGGLE_RELAY = 325,
    ACTION_ID_DIB_PREL6_SHOW_RELAY_LABELS = 326,
    ACTION_ID_DIB_PREL6_CHANGE_RELAY_LABEL = 327,
    ACTION_ID_DIB_PREL6_SHOW_INFO = 328,
    ACTION_ID_DIB_MUX14D_TOGGLE_P1_RELAY = 329,
    ACTION_ID_DIB_MUX14D_CHANGE_P1_RELAY_LABEL = 330,
    ACTION_ID_DIB_MUX14D_TOGGLE_P2_RELAY = 331,
    ACTION_ID_DIB_MUX14D_CHANGE_P2_RELAY_LABEL = 332,
    ACTION_ID_DIB_MUX14D_TOGGLE_EXT_RELAY = 333,
    ACTION_ID_DIB_MUX14D_TOGGLE_ADIB1_RELAY = 334,
    ACTION_ID_DIB_MUX14D_TOGGLE_ADIB2_RELAY = 335,
    ACTION_ID_DIB_MUX14D_SHOW_RELAY_LABELS = 336,
    ACTION_ID_DIB_MUX14D_SHOW_INFO = 337,
    ACTION_ID_DIB_MUX14D_SHOW_RELAY_CYCLES = 338,
    ACTION_ID_DIB_MUX14D_TOGGLE_MULTIPLE_CONNECTIONS = 339
};

void action_show_slot_settings();
void action_toggle_slot_max_view();
void action_show_main_page();
void action_channel_toggle_output();
void action_edit();
void action_exit_edit_mode();
void action_keypad_key();
void action_keypad_space();
void action_keypad_back();
void action_keypad_clear();
void action_toggle_keypad_mode();
void action_keypad_ok();
void action_keypad_cancel();
void action_keypad_sign();
void action_keypad_unit();
void action_keypad_option1();
void action_keypad_option2();
void action_yes();
void action_no();
void action_ok();
void action_cancel();
void action_later();
void action_stand_by();
void action_show_previous_page();
void action_show_event_queue();
void action_show_sys_settings();
void action_show_sys_settings_trigger();
void action_show_sys_settings_io();
void action_show_sys_settings_date_time();
void action_show_sys_settings_display();
void action_show_sys_settings_serial();
void action_show_sys_settings_ethernet();
void action_show_sys_settings_protections();
void action_show_sys_settings_aux_otp();
void action_show_sys_settings_sound();
void action_show_sys_settings_encoder();
void action_show_sys_info();
void action_show_ch_settings();
void action_show_ch_settings_prot_ocp();
void action_show_ch_settings_prot_ovp();
void action_show_ch_settings_prot_opp();
void action_show_ch_settings_prot_otp();
void action_show_ch_settings_trigger();
void action_show_ch_settings_lists();
void action_show_ch_settings_adv_options();
void action_show_ch_settings_adv_ranges();
void action_show_ch_settings_adv_view();
void action_show_ch_settings_info();
void action_show_ch_settings_cal();
void action_edit_calibration_password();
void action_ch_settings_calibration_start_calibration();
void action_ch_settings_calibration_toggle_enable();
void action_ch_settings_prot_clear();
void action_ch_settings_prot_toggle_state();
void action_ch_settings_prot_toggle_type();
void action_ch_settings_prot_edit_limit();
void action_ch_settings_prot_edit_level();
void action_ch_settings_prot_edit_delay();
void action_set();
void action_discard();
void action_edit_field();
void action_ch_settings_adv_remote_toggle_sense();
void action_ch_settings_adv_remote_toggle_programming();
void action_date_time_select_dst_rule();
void action_show_user_profiles();
void action_show_user_profile_settings();
void action_profiles_toggle_auto_recall();
void action_profile_toggle_is_auto_recall_location();
void action_profile_recall();
void action_profile_save();
void action_profile_delete();
void action_profile_edit_remark();
void action_toggle_channels_view_mode();
void action_ethernet_toggle();
void action_mqtt_toggle();
void action_ethernet_toggle_dhcp();
void action_ethernet_edit_mac_address();
void action_ethernet_edit_static_address();
void action_ethernet_edit_ip_address();
void action_ethernet_edit_dns();
void action_ethernet_edit_gateway();
void action_ethernet_edit_subnet_mask();
void action_ethernet_edit_scpi_port();
void action_sys_settings_protections_toggle_output_protection_couple();
void action_sys_settings_protections_toggle_shutdown_when_protection_tripped();
void action_sys_settings_protections_toggle_force_disabling_all_outputs_on_power_up();
void action_sys_settings_protections_aux_otp_toggle_state();
void action_sys_settings_protections_aux_otp_edit_level();
void action_sys_settings_protections_aux_otp_edit_delay();
void action_sys_settings_protections_aux_otp_clear();
void action_edit_system_password();
void action_sys_front_panel_lock();
void action_sys_front_panel_unlock();
void action_sys_settings_sound_toggle();
void action_sys_settings_sound_toggle_click();
void action_ch_settings_adv_view_edit();
void action_sys_settings_encoder_toggle_confirmation_mode();
void action_turn_display_off();
void action_ch_settings_trigger_edit_trigger_mode();
void action_ch_settings_lists_edit_list_count();
void action_ch_settings_lists_edit_on_list_stop();
void action_channel_lists_previous_page();
void action_channel_lists_next_page();
void action_channel_lists_edit();
void action_show_channel_lists_insert_menu();
void action_show_channel_lists_delete_menu();
void action_channel_lists_insert_row_above();
void action_channel_lists_insert_row_below();
void action_channel_lists_delete_row();
void action_channel_lists_clear_column();
void action_channel_lists_delete_rows();
void action_channel_lists_delete_all();
void action_trigger_select_source();
void action_trigger_edit_delay();
void action_trigger_toggle_initiate_continuously();
void action_trigger_generate_manual();
void action_trigger_show_general_settings();
void action_show_stand_by_menu();
void action_reset();
void action_ch_settings_adv_ranges_select_mode();
void action_ch_settings_adv_ranges_toggle_auto_ranging();
void action_io_pin_toggle_polarity();
void action_io_pin_select_function();
void action_io_pin_select_uart_mode();
void action_io_pin_select_uart_baud();
void action_io_pin_select_uart_parity();
void action_io_pin_select_uart_data_bits();
void action_io_pin_select_uart_stop_bits();
void action_ntp_toggle();
void action_ntp_edit_server();
void action_select_theme();
void action_toggle_channels_max_view();
void action_edit_animations_duration();
void action_restart();
void action_user_switch_clicked();
void action_io_pin_toggle_state();
void action_sys_settings_fan_toggle_mode();
void action_sys_settings_fan_edit_speed();
void action_show_sys_settings_tracking();
void action_show_sys_settings_coupling();
void action_set_coupling_uncoupled();
void action_set_coupling_parallel();
void action_set_coupling_series();
void action_set_coupling_common_gnd();
void action_set_coupling_split_rails();
void action_toggle_channel_tracking();
void action_toggle_enable_tracking_mode_in_coupling();
void action_drag_overlay();
void action_dlog_toggle();
void action_show_dlog_view();
void action_select_user_switch_action();
void action_show_file_manager();
void action_file_manager_select_file();
void action_file_manager_go_to_parent();
void action_file_manager_open_file();
void action_file_manager_upload_file();
void action_file_manager_rename_file();
void action_file_manager_delete_file();
void action_show_dlog_params();
void action_dlog_edit_period();
void action_dlog_edit_duration();
void action_dlog_edit_file_name();
void action_dlog_view_toggle_drawer();
void action_file_manager_sort_by();
void action_dlog_auto_scale();
void action_dlog_upload();
void action_ethernet_edit_host_name();
void action_mqtt_edit_host();
void action_mqtt_edit_port();
void action_mqtt_edit_username();
void action_mqtt_edit_password();
void action_mqtt_edit_period();
void action_show_sys_settings_mqtt();
void action_dlog_scale_to_fit();
void action_dlog_view_toggle_labels();
void action_dlog_view_select_visible_value();
void action_channel_update_firmware();
void action_shutdown();
void action_show_channel_lists_file_menu();
void action_channel_lists_file_import();
void action_channel_lists_file_export();
void action_file_manager_new_file();
void action_profile_import();
void action_profile_export();
void action_event_queue_filter();
void action_event_queue_select_event();
void action_date_time_select_format();
void action_date_time_toggle_am_pm();
void action_edit_no_focus();
void action_untrack_all();
void action_ch_settings_copy();
void action_show_sys_settings_ethernet_error();
void action_file_manager_select_list_view();
void action_show_sys_settings_ramp_and_delay();
void action_channel_toggle_ramp_state();
void action_dlog_view_select_legend_view_option();
void action_select_channel_calibration_value_type();
void action_channel_calibration_point_next();
void action_channel_calibration_point_previous();
void action_channel_calibration_point_delete();
void action_channel_calibration_point_save();
void action_channel_calibration_chart_zoom();
void action_ch_settings_calibration_view_points();
void action_select_usb_mode();
void action_select_usb_device_class();
void action_toggle_display_test_color_index();
void action_show_display_test_page();
void action_edit_ntp_refresh_frequency();
void action_keypad_option3();
void action_show_labels_and_colors();
void action_change_slot_label();
void action_change_channel_label();
void action_show_channel_color_picker();
void action_pick_color();
void action_keypad_set_default();
void action_show_slot_color_picker();
void action_pick_default_color();
void action_dlog_item_toggle();
void action_dlog_trigger_select_source();
void action_select_mass_storage_device();
void action_module_resync();
void action_select_ac_mains();
void action_ch_settings_ovp_prot_clear();
void action_ch_settings_ocp_prot_clear();
void action_ch_settings_opp_prot_clear();
void action_ch_settings_otp_prot_clear();
void action_dlog_period_select_predefined_value();
void action_dlog_view_select_bookmarks_tab();
void action_dlog_view_select_options_tab();
void action_dlog_view_select_bookmark();
void action_dlog_view_zoom_in();
void action_dlog_view_zoom_out();
void action_dlog_view_select_y_values_tab();
void action_dlog_view_select_y_value();
void action_dlog_view_toggle_y_value_visible();
void action_scroll();
void action_show_pinout();
void action_show_sys_settings_function_generator();
void action_function_generator_select_waveform();
void action_function_generator_item_toggle_selected();
void action_function_generator_item_toggle_checked();
void action_function_generator_select_channels();
void action_function_generator_mode_select_mode();
void action_show_sys_settings_function_generator_select_channel();
void action_trigger_manually();
void action_function_generator_trigger();
void action_function_generator_toggle_freq();
void action_function_generator_toggle_ampl();
void action_function_generator_deselect_all();
void action_toggle_overlay_minimized();
void action_hide_overlay();
void action_show_overlay();
void action_hide_overlay_long_touch();
void action_show_next_channel_in_max_view();
void action_show_prev_channel_in_max_view();
void action_function_generator_show_previous_page();
void action_trigger_toggle_initiate_all();
void action_function_generator_preview_period_zoom_in();
void action_function_generator_preview_period_zoom_out();
void action_function_generator_toggle_selected_item();
void action_show_sys_settings_scripting();
void action_sys_settings_scripting_select_auto_start_script();
void action_sys_settings_scripting_toggle_auto_start_confirmation();
void action_sys_settings_scripting_clear_auto_start_script();
void action_toggle_sys_prohibit_output_enable_if_external_voltage_detected();
void action_front_panel_select_slot1();
void action_front_panel_select_slot2();
void action_front_panel_select_slot3();
void action_simulator_load();
void action_front_panel_select_slot4();
void action_front_panel_select_slot5();
void action_dib_dcm224_ch_settings_adv_toggle_counterphase_dithering();
void action_dib_dcm224_ch_settings_adv_toggle_pwm_enabled();
void action_dib_mio168_din_show_configuration();
void action_dib_mio168_din_select_range();
void action_dib_mio168_din_select_speed();
void action_dib_mio168_dout_toggle_state();
void action_dib_mio168_dout_select_trigger_mode();
void action_dib_mio168_dout_show_configuration();
void action_dib_mio168_dout_show_function();
void action_dib_mio168_ain_show_configuration();
void action_dib_mio168_ain_select_mode();
void action_dib_mio168_ain_select_range();
void action_dib_mio168_ain_change_label();
void action_dib_mio168_ain_select_mode_and_range();
void action_dib_mio168_ain_toggle_efficiency_formula();
void action_dib_mio168_aout_toggle_output_enabled();
void action_dib_mio168_aout_select_output_mode();
void action_dib_mio168_aout_select_voltage_range();
void action_dib_mio168_aout_select_current_range();
void action_dib_mio168_aout_select_mode_and_range();
void action_dib_mio168_aout_show_configuration();
void action_dib_mio168_aout_change_label();
void action_dib_mio168_aout_select_trigger_mode();
void action_dib_mio168_aout_show_function();
void action_dib_mio168_show_info();
void action_dib_mio168_show_calibration();
void action_dib_mio168_show_channel_labels();
void action_dib_mio168_show_din_channel_labels();
void action_dib_mio168_show_dout_channel_labels();
void action_dib_mio168_change_din_label();
void action_dib_mio168_change_dout_label();
void action_dib_mio168_pwm_change_label();
void action_dib_mio168_pager_select_page();
void action_dib_mio168_select_simulator_afe_version();
void action_dib_mio168_show_slot_settings_in_max_view();
void action_dib_mio168_select_page_in_default_view();
void action_dib_mio168_ain_toggle_ac_analysis();
void action_dib_mio168_ain_ac_analysis_toggle_channel();
void action_dib_mio168_ain_ac_analysis_toggle_efficiency();
void action_dib_smx46_toggle_route();
void action_dib_smx46_toggle_relay();
void action_dib_smx46_show_configure_routes();
void action_dib_smx46_clear_all_routes();
void action_dib_smx46_clear_all_labels();
void action_dib_smx46_show_info();
void action_dib_smx46_show_relay_cycles();
void action_dib_smx46_edit_y_label();
void action_dib_smx46_edit_x_label();
void action_dib_smx46_change_subchannel_label();
void action_dib_smx46_aout_show_configuration();
void action_dib_smx46_aout_select_trigger_mode();
void action_dib_smx46_aout_show_function();
void action_dib_smx46_aout_show_calibration();
void action_dib_prel6_toggle_relay();
void action_dib_prel6_show_relay_labels();
void action_dib_prel6_change_relay_label();
void action_dib_prel6_show_info();
void action_dib_mux14d_toggle_p1_relay();
void action_dib_mux14d_change_p1_relay_label();
void action_dib_mux14d_toggle_p2_relay();
void action_dib_mux14d_change_p2_relay_label();
void action_dib_mux14d_toggle_ext_relay();
void action_dib_mux14d_toggle_adib1_relay();
void action_dib_mux14d_toggle_adib2_relay();
void action_dib_mux14d_show_relay_labels();
void action_dib_mux14d_show_info();
void action_dib_mux14d_show_relay_cycles();
void action_dib_mux14d_toggle_multiple_connections();

extern ActionExecFunc g_actionExecFunctions[];

enum FontsEnum {
    FONT_ID_NONE = 0,
    FONT_ID_ROBOTO_CONDENSED_REGULAR = 1,
    FONT_ID_OSWALD12 = 2,
    FONT_ID_OSWALD14 = 3,
    FONT_ID_OSWALD17 = 4,
    FONT_ID_OSWALD20 = 5,
    FONT_ID_OSWALD24 = 6,
    FONT_ID_OSWALD38 = 7,
    FONT_ID_OSWALD48 = 8,
    FONT_ID_HEYDINGS14 = 9,
    FONT_ID_WEB_HOSTING_HUB24 = 10,
    FONT_ID_SHADOW = 11,
    FONT_ID_DIB_MUX14D_IMAGES = 12
};

enum BitmapsEnum {
    BITMAP_ID_NONE = 0,
    BITMAP_ID_MOUSE_CURSOR = 1,
    BITMAP_ID_LOGO = 2,
    BITMAP_ID_PROTECTION_CURVE = 3,
    BITMAP_ID_VOUT = 4,
    BITMAP_ID_PROTECTION_HW_TRIP_LEVEL = 5,
    BITMAP_ID_VSET = 6,
    BITMAP_ID_PROTECTION_TRIP_LEVEL = 7,
    BITMAP_ID_PROTECTION_DELAY = 8,
    BITMAP_ID_IOUT = 9,
    BITMAP_ID_POUT = 10,
    BITMAP_ID_COUPLED_PARALLEL = 11,
    BITMAP_ID_COUPLED_SERIES = 12,
    BITMAP_ID_COUPLED_CGND = 13,
    BITMAP_ID_COUPLED_SPLIT_RAILS = 14,
    BITMAP_ID_POWER_CHANNEL_COUPLED_SERIES_DEF_VIEW = 15,
    BITMAP_ID_POWER_CHANNEL_COUPLED_PARALLEL_DEF_VIEW = 16,
    BITMAP_ID_FRONT_PANEL = 17,
    BITMAP_ID_DIB_DCP405_SIMULATOR_FRONT_PANEL_MASK = 18,
    BITMAP_ID_DIB_DCM220_SIMULATOR_FRONT_PANEL_MASK = 19,
    BITMAP_ID_DIB_DCM224_SIMULATOR_FRONT_PANEL_MASK = 20,
    BITMAP_ID_DIB_MIO168_SIMULATOR_FRONT_PANEL_MASK = 21,
    BITMAP_ID_DIB_SMX46_SIMULATOR_FRONT_PANEL_MASK = 22,
    BITMAP_ID_DIB_PREL6_SIMULATOR_FRONT_PANEL_MASK = 23,
    BITMAP_ID_DIB_MUX14D_SIMULATOR_FRONT_PANEL_MASK = 24
};

enum StylesEnum {
    STYLE_ID_NONE = 0,
    STYLE_ID_DEFAULT = 1,
    STYLE_ID_DEFAULT_M_LEFT = 2,
    STYLE_ID_EDIT_VALUE_ACTIVE_M_CENTER = 3,
    STYLE_ID_EDIT_VALUE_ACTIVE_M_LEFT = 4,
    STYLE_ID_EDIT_VALUE_ACTIVE_S_LEFT = 5,
    STYLE_ID_EDIT_VALUE_ACTIVE_S_CENTER = 6,
    STYLE_ID_DEFAULT_S = 7,
    STYLE_ID_DEFAULT_S_LEFT = 8,
    STYLE_ID_STATUS_ICON_ENABLED = 9,
    STYLE_ID_STATUS_TITLE = 10,
    STYLE_ID_STATUS_BGND = 11,
    STYLE_ID_BUTTON_M = 12,
    STYLE_ID_BUTTON_M_DISABLED = 13,
    STYLE_ID_STATUS_ACTION = 14,
    STYLE_ID_DEFAULT_S_LEFT_WARNING = 15,
    STYLE_ID_DEFAULT_S_LEFT_OK = 16,
    STYLE_ID_DEFAULT_S_WARNING = 17,
    STYLE_ID_EDIT_VALUE_ACTIVE_S_CENTER_ICON = 18,
    STYLE_ID_DEFAULT_S_RIGHT_CONDENSED = 19,
    STYLE_ID_DEFAULT_S_LEFT_CONDENSED = 20,
    STYLE_ID_DEFAULT_INVERSE = 21,
    STYLE_ID_YT_GRAPH_Y1 = 22,
    STYLE_ID_YT_GRAPH_Y2 = 23,
    STYLE_ID_YT_GRAPH_Y3 = 24,
    STYLE_ID_YT_GRAPH_Y4 = 25,
    STYLE_ID_YT_GRAPH_Y5 = 26,
    STYLE_ID_INFO_ALERT = 27,
    STYLE_ID_ERROR_ALERT = 28,
    STYLE_ID_ERROR_ALERT_BUTTON = 29,
    STYLE_ID_SELECT_ENUM_ITEM_POPUP_CONTAINER = 30,
    STYLE_ID_SELECT_ENUM_ITEM_POPUP_CONTAINER_S = 31,
    STYLE_ID_SELECT_ENUM_ITEM_POPUP_ITEM = 32,
    STYLE_ID_SELECT_ENUM_ITEM_POPUP_ITEM_S = 33,
    STYLE_ID_SELECT_ENUM_ITEM_POPUP_DISABLED_ITEM = 34,
    STYLE_ID_SELECT_ENUM_ITEM_POPUP_DISABLED_ITEM_S = 35,
    STYLE_ID_MENU_WITH_BUTTONS_MESSAGE = 36,
    STYLE_ID_MENU_WITH_BUTTONS_CONTAINER = 37,
    STYLE_ID_MENU_WITH_BUTTONS_BUTTON = 38,
    STYLE_ID_YT_GRAPH_U_DEFAULT = 39,
    STYLE_ID_YT_GRAPH_I_DEFAULT = 40,
    STYLE_ID_YT_GRAPH_P_DEFAULT = 41,
    STYLE_ID_BAR_GRAPH_U_DEFAULT = 42,
    STYLE_ID_BAR_GRAPH_I_DEFAULT = 43,
    STYLE_ID_BAR_GRAPH_P_DEFAULT = 44,
    STYLE_ID_ENCODER_CURSOR_14_ENABLED = 45,
    STYLE_ID_ENCODER_CURSOR_14_DISABLED = 46,
    STYLE_ID_ENCODER_CURSOR_14_RIGHT_ENABLED = 47,
    STYLE_ID_ENCODER_CURSOR_14_RIGHT_DISABLED = 48,
    STYLE_ID_CHANNEL_OFF_BUTTON_20_NOT_PROHIBIT = 49,
    STYLE_ID_CHANNEL_OFF_BUTTON_20_PROHIBIT = 50,
    STYLE_ID_CHANNEL1 = 51,
    STYLE_ID_FPS_GRAPH = 52,
    STYLE_ID_EDIT_VALUE_S_LEFT = 53,
    STYLE_ID_OPTION_TOGGLE_L_CENTER = 54
};

enum ThemesEnum {
    THEME_ID_LEGACY = 0,
    THEME_ID_LIGHT = 1,
    THEME_ID_DARK = 2
};

enum ColorsEnum {
    COLOR_ID_TRANSPARENT = 65535,
    COLOR_ID_BACKGROUND = 0,
    COLOR_ID_TEXT_REGULAR = 1,
    COLOR_ID_ACTION_COLOR = 2,
    COLOR_ID_TEXT_SELECTED = 3,
    COLOR_ID_TEXT_ENABLE_BACKGROUND = 4,
    COLOR_ID_STATUS_LINE_TEXT = 5,
    COLOR_ID_STATUS_LINE_TEXT_DISABLED = 6,
    COLOR_ID_TEXT_DISABLED_BACKGROUND = 7,
    COLOR_ID_STATUS_LINE_BACKGROUND = 8,
    COLOR_ID_STATUS_OK = 9,
    COLOR_ID_STATUS_WARNING = 10,
    COLOR_ID_TEXT_SELECTABLE_BACKGROUND = 11,
    COLOR_ID_PROTECTION_TEXT = 12,
    COLOR_ID_TEXT_DISABLED = 13,
    COLOR_ID_BAR_GRAPH_VOLTAGE = 14,
    COLOR_ID_BAR_GRAPH_CURRENT = 15,
    COLOR_ID_BAR_GRAPH_POWER = 16,
    COLOR_ID_BAR_GRAPH_BACKGROUND = 17,
    COLOR_ID_BAR_GRAPH_TEXT = 18,
    COLOR_ID_BAR_GRAPH_TEXT_INSIDE = 19,
    COLOR_ID_BAR_GRAPH_SET_LINE = 20,
    COLOR_ID_POPUP_BACKGROUND_REGULAR = 21,
    COLOR_ID_POPUP_TEXT_SELECTED = 22,
    COLOR_ID_POPUP_BACKGROUND_WARNING = 23,
    COLOR_ID_POPUP_BACKGROUND_INFO = 24,
    COLOR_ID_TEXT_EDITED = 25,
    COLOR_ID_TEXT_VALUE = 26,
    COLOR_ID_DATA_LOGGING = 27,
    COLOR_ID_OVERLAY_BACKGROUND = 28,
    COLOR_ID_OVERLAY_DRAG_BACKGROUND = 29,
    COLOR_ID_OVERLAY_TEXT = 30,
    COLOR_ID_CHANNEL1 = 31,
    COLOR_ID_CHANNEL2 = 32,
    COLOR_ID_CHANNEL3 = 33,
    COLOR_ID_CHANNEL4 = 34,
    COLOR_ID_CHANNEL5 = 35,
    COLOR_ID_CHANNEL6 = 36,
    COLOR_ID_CHANNEL7 = 37,
    COLOR_ID_CHANNEL8 = 38,
    COLOR_ID_CHANNEL9 = 39,
    COLOR_ID_CHANNEL10 = 40,
    COLOR_ID_CHANNEL11 = 41,
    COLOR_ID_CHANNEL12 = 42,
    COLOR_ID_CHANNEL13 = 43,
    COLOR_ID_CHANNEL14 = 44,
    COLOR_ID_CHANNEL15 = 45,
    COLOR_ID_CHANNEL16 = 46,
    COLOR_ID_CHANNEL17 = 47,
    COLOR_ID_CHANNEL18 = 48,
    COLOR_ID_CHANNEL19 = 49,
    COLOR_ID_CHANNEL20 = 50,
    COLOR_ID_CHANNEL21 = 51,
    COLOR_ID_CHANNEL22 = 52,
    COLOR_ID_CHANNEL23 = 53,
    COLOR_ID_CHANNEL24 = 54,
    COLOR_ID_CHANNEL1_TEXT = 55,
    COLOR_ID_CHANNEL2_TEXT = 56,
    COLOR_ID_CHANNEL3_TEXT = 57,
    COLOR_ID_CHANNEL4_TEXT = 58,
    COLOR_ID_CHANNEL5_TEXT = 59,
    COLOR_ID_CHANNEL6_TEXT = 60,
    COLOR_ID_CHANNEL7_TEXT = 61,
    COLOR_ID_CHANNEL8_TEXT = 62,
    COLOR_ID_CHANNEL9_TEXT = 63,
    COLOR_ID_CHANNEL10_TEXT = 64,
    COLOR_ID_CHANNEL11_TEXT = 65,
    COLOR_ID_CHANNEL12_TEXT = 66,
    COLOR_ID_CHANNEL13_TEXT = 67,
    COLOR_ID_CHANNEL14_TEXT = 68,
    COLOR_ID_CHANNEL15_TEXT = 69,
    COLOR_ID_CHANNEL16_TEXT = 70,
    COLOR_ID_CHANNEL17_TEXT = 71,
    COLOR_ID_CHANNEL18_TEXT = 72,
    COLOR_ID_CHANNEL19_TEXT = 73,
    COLOR_ID_CHANNEL20_TEXT = 74,
    COLOR_ID_CHANNEL21_TEXT = 75,
    COLOR_ID_CHANNEL22_TEXT = 76,
    COLOR_ID_CHANNEL23_TEXT = 77,
    COLOR_ID_CHANNEL24_TEXT = 78,
    COLOR_ID_SCROLLBAR_TRACK = 79,
    COLOR_ID_SCROLLBAR_THUMB = 80,
    COLOR_ID_SCROLLBAR_BUTTON = 81,
    COLOR_ID_YT_GRAPH_GRID = 82,
    COLOR_ID_YT_GRAPH_BACKGROUND = 83,
    COLOR_ID_YT_GRAPH_CURSOR = 84,
    COLOR_ID_YT_GRAPH_Y1 = 85,
    COLOR_ID_YT_GRAPH_Y2 = 86,
    COLOR_ID_YT_GRAPH_Y3 = 87,
    COLOR_ID_YT_GRAPH_Y4 = 88,
    COLOR_ID_YT_GRAPH_Y5 = 89,
    COLOR_ID_LOADING = 90,
    COLOR_ID_PROGRESS = 91,
    COLOR_ID_PROGRESS_BACKGROUND = 92,
    COLOR_ID_BACKDROP = 93,
    COLOR_ID_PICK_COLOR = 94,
    COLOR_ID_LABELS_AND_COLORS_PAGE_SLOT_COLOR = 95,
    COLOR_ID_LABELS_AND_COLORS_PAGE_SLOT_COLOR_TEXT = 96,
    COLOR_ID_LABELS_AND_COLORS_PAGE_CHANNEL_COLOR = 97,
    COLOR_ID_LABELS_AND_COLORS_PAGE_CHANNEL_COLOR_TEXT = 98,
    COLOR_ID_BOOKMARK = 99,
    COLOR_ID_SELECTED_BOOKMARK = 100,
    COLOR_ID_CONFIRM = 101,
    COLOR_ID_DISCARD = 102,
	COLOR_ID_CUSTOM_000000 = 103,
	COLOR_ID_CUSTOM_FFFFFF = 104,
	COLOR_ID_CUSTOM_D3D3D3 = 105,
	COLOR_ID_CUSTOM_00FF1E = 106,
	COLOR_ID_CUSTOM_FF0000 = 107,
	COLOR_ID_CUSTOM_404040 = 108,
	COLOR_ID_CUSTOM_C0C0C0 = 109,
	COLOR_ID_CUSTOM_00FF00 = 110,
	COLOR_ID_CUSTOM_0000FF = 111,
	COLOR_ID_CUSTOM_9B9B00 = 112,
	COLOR_ID_CUSTOM_808080 = 113,
	COLOR_ID_CUSTOM_62563E = 114,
	COLOR_ID_CUSTOM_555555 = 115,
	COLOR_ID_CUSTOM_D5CDBD = 116,
	COLOR_ID_CUSTOM_A08F6B = 117,
	COLOR_ID_CUSTOM_F2F0EC = 118,
	COLOR_ID_CUSTOM_F2F2F2 = 119,
	COLOR_ID_CUSTOM_252850 = 120,
	COLOR_ID_CUSTOM_FF040B = 121
};

enum PagesEnum {
    PAGE_ID_NONE = 0,
    PAGE_ID_WELCOME = 1,
    PAGE_ID_MAIN = 2,
    PAGE_ID_EDIT_MODE_KEYPAD = 3,
    PAGE_ID_YES_NO = 4,
    PAGE_ID_YES_NO_L = 5,
    PAGE_ID_ARE_YOU_SURE_WITH_MESSAGE = 6,
    PAGE_ID_YES_NO_LATER = 7,
    PAGE_ID_YES_NO_FLASH_SLAVE = 8,
    PAGE_ID_YES_NO_AUTO_START = 9,
    PAGE_ID_YES_NO_AUTO_START_SKIPPED = 10,
    PAGE_ID_INFO_RESTART = 11,
    PAGE_ID_TEXT_MESSAGE = 12,
    PAGE_ID_ASYNC_OPERATION_IN_PROGRESS = 13,
    PAGE_ID_PROGRESS = 14,
    PAGE_ID_PROGRESS_WITHOUT_ABORT = 15,
    PAGE_ID_EVENT_QUEUE = 16,
    PAGE_ID_KEYPAD = 17,
    PAGE_ID_NUMERIC_KEYPAD = 18,
    PAGE_ID_SLOT_SETTINGS = 19,
    PAGE_ID_CH_SETTINGS = 20,
    PAGE_ID_CH_SETTINGS_PROT_OVP = 21,
    PAGE_ID_CH_SETTINGS_PROT_OCP = 22,
    PAGE_ID_CH_SETTINGS_PROT_OPP = 23,
    PAGE_ID_CH_SETTINGS_PROT_OTP = 24,
    PAGE_ID_CH_SETTINGS_TRIGGER = 25,
    PAGE_ID_CH_SETTINGS_LISTS = 26,
    PAGE_ID_CH_SETTINGS_LISTS_INSERT_MENU = 27,
    PAGE_ID_CH_SETTINGS_LISTS_FILE_MENU = 28,
    PAGE_ID_CH_SETTINGS_LISTS_DELETE_MENU = 29,
    PAGE_ID_CH_SETTINGS_CALIBRATION = 30,
    PAGE_ID_CH_SETTINGS_CALIBRATION_EDIT = 31,
    PAGE_ID_CH_SETTINGS_CALIBRATION_VIEW = 32,
    PAGE_ID_CH_SETTINGS_ADV_OPTIONS = 33,
    PAGE_ID_CH_SETTINGS_ADV_RANGES = 34,
    PAGE_ID_CH_SETTINGS_ADV_VIEW = 35,
    PAGE_ID_CH_SETTINGS_INFO = 36,
    PAGE_ID_SYS_SETTINGS = 37,
    PAGE_ID_SYS_SETTINGS_TEMPERATURE = 38,
    PAGE_ID_SYS_SETTINGS_PROTECTIONS = 39,
    PAGE_ID_SYS_SETTINGS_TRIGGER = 40,
    PAGE_ID_SYS_SETTINGS_IO = 41,
    PAGE_ID_SYS_SETTINGS_DATE_TIME = 42,
    PAGE_ID_SYS_SETTINGS_ENCODER = 43,
    PAGE_ID_SYS_SETTINGS_USB = 44,
    PAGE_ID_SYS_SETTINGS_ETHERNET = 45,
    PAGE_ID_SYS_SETTINGS_MQTT = 46,
    PAGE_ID_SYS_SETTINGS_ETHERNET_STATIC = 47,
    PAGE_ID_SYS_SETTINGS_DISPLAY = 48,
    PAGE_ID_SYS_SETTINGS_DISPLAY_TEST = 49,
    PAGE_ID_SYS_SETTINGS_SOUND = 50,
    PAGE_ID_SYS_SETTINGS_TRACKING = 51,
    PAGE_ID_SYS_SETTINGS_COUPLING = 52,
    PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY = 53,
    PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR = 54,
    PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR_SELECT_CHANNELS = 55,
    PAGE_ID_SYS_INFO = 56,
    PAGE_ID_SYS_SETTINGS_LABELS_AND_COLORS = 57,
    PAGE_ID_SYS_SETTINGS_SCRIPTING = 58,
    PAGE_ID_USER_PROFILES = 59,
    PAGE_ID_USER_PROFILE_SETTINGS = 60,
    PAGE_ID_USER_PROFILE_0_SETTINGS = 61,
    PAGE_ID_STAND_BY_MENU = 62,
    PAGE_ID_ENTERING_STANDBY = 63,
    PAGE_ID_STANDBY = 64,
    PAGE_ID_SAVING = 65,
    PAGE_ID_SHUTDOWN = 66,
    PAGE_ID_DISPLAY_OFF = 67,
    PAGE_ID_DLOG_VIEW = 68,
    PAGE_ID_DLOG_PARAMS = 69,
    PAGE_ID_IMAGE_VIEW = 70,
    PAGE_ID_PINOUT = 71,
    PAGE_ID_FILE_MANAGER = 72,
    PAGE_ID_FILE_BROWSER = 73,
    PAGE_ID_FILE_MENU = 74,
    PAGE_ID_FOCUS_VALUE_OVERLAY = 75,
    PAGE_ID_COLOR_PICKER = 76,
    PAGE_ID_TEST_TOUCH = 77,
    PAGE_ID_TEST_AGG = 78,
    PAGE_ID_TEST_NEMA_GFX = 79,
    PAGE_ID_DEBUG_INFO = 80,
    PAGE_ID_SLOT_DEF_VERT = 81,
    PAGE_ID_SLOT_DEF_VERT_VIEW_WITH_BORDER = 82,
    PAGE_ID_SLOT_DEF_VERT_TITLE = 83,
    PAGE_ID_SLOT_DEF_HORZ = 84,
    PAGE_ID_SLOT_DEF_HORZ_VIEW_WITH_BORDER = 85,
    PAGE_ID_SLOT_DEF_HORZ_TITLE = 86,
    PAGE_ID_SLOT_ERROR = 87,
    PAGE_ID_SLOT_NOT_INSTALLED = 88,
    PAGE_ID_SLOT_LABELS_AND_COLORS = 89,
    PAGE_ID_OVP_TYPE = 90,
    PAGE_ID_PROFILE_BASIC_INFO = 91,
    PAGE_ID_DLOG_VIEW_DRAWER = 92,
    PAGE_ID_FILE_MANAGER_DETAILS_VIEW = 93,
    PAGE_ID_FILE_MANAGER_SCRIPTS_VIEW = 94,
    PAGE_ID_FILE_MANAGER_SCRIPTS_ALTER_VIEW = 95,
    PAGE_ID_FILE_MANAGER_LARGE_ICONS_VIEW = 96,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_NUM_ON = 97,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VBAR_ON = 98,
    PAGE_ID_POWER_CHANNEL_LABELS_AND_COLORS = 99,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_OFF = 100,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_COUPLED_SERIES = 101,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_COUPLED_PARALLEL = 102,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HBAR_ON = 103,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_YT_ON = 104,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_OFF = 105,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_COUPLED_SERIES = 106,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_COUPLED_PARALLEL = 107,
    PAGE_ID_POWER_CHANNEL_SLOT_MAX = 108,
    PAGE_ID_POWER_CHANNEL_VOLTAGE_MONITOR = 109,
    PAGE_ID_POWER_CHANNEL_CURRENT_MONITOR = 110,
    PAGE_ID_FRONT_PANEL = 111,
    PAGE_ID_FRONT_PANEL_NUMERIC_KEYPAD = 112,
    PAGE_ID_FRONT_PANEL_EMPTY_SLOT = 113,
    PAGE_ID_DIB_DCP405_SIMULATOR_FRONT_PANEL_MASK = 114,
    PAGE_ID_DIB_DCM220_SIMULATOR_FRONT_PANEL_MASK = 115,
    PAGE_ID_DIB_DCM220_FRONT_PANEL_LED = 116,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_VERT = 117,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_VERT_WITH_BORDER = 118,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_VERT_ON = 119,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_VERT_OFF = 120,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_HORZ = 121,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_HORZ_WITH_BORDER = 122,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_HORZ_ON = 123,
    PAGE_ID_DIB_DCM220_SLOT_DEF_2CH_HORZ_OFF = 124,
    PAGE_ID_DIB_DCM220_SLOT_MAX = 125,
    PAGE_ID_DIB_DCM220_VOLTAGE_MONITOR = 126,
    PAGE_ID_DIB_DCM220_CURRENT_MONITOR = 127,
    PAGE_ID_DIB_DCM220_LABELS_AND_COLORS = 128,
    PAGE_ID_DIB_DCM220_LABELS_AND_COLORS_CH = 129,
    PAGE_ID_DIB_DCM224_CH_SETTINGS_ADV_OPTIONS = 130,
    PAGE_ID_DIB_DCM224_SIMULATOR_FRONT_PANEL_MASK = 131,
    PAGE_ID_DIB_DCM224_FRONT_PANEL_LED = 132,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_VERT = 133,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_VERT_WITH_BORDER = 134,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_VERT_ON = 135,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_VERT_OFF = 136,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_HORZ = 137,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_HORZ_WITH_BORDER = 138,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_HORZ_ON = 139,
    PAGE_ID_DIB_DCM224_SLOT_DEF_2CH_HORZ_OFF = 140,
    PAGE_ID_DIB_DCM224_SLOT_MAX = 141,
    PAGE_ID_DIB_DCM224_VOLTAGE_MONITOR = 142,
    PAGE_ID_DIB_DCM224_CURRENT_MONITOR = 143,
    PAGE_ID_DIB_DCM224_LABELS_AND_COLORS = 144,
    PAGE_ID_DIB_DCM224_LABELS_AND_COLORS_CH = 145,
    PAGE_ID_DIB_MIO168_SETTINGS = 146,
    PAGE_ID_DIB_MIO168_CHANNEL_LABELS = 147,
    PAGE_ID_DIB_MIO168_DIN_CHANNEL_LABELS = 148,
    PAGE_ID_DIB_MIO168_DOUT_CHANNEL_LABELS = 149,
    PAGE_ID_DIB_MIO168_DIN_CONFIGURATION = 150,
    PAGE_ID_DIB_MIO168_DOUT_CONFIGURATION = 151,
    PAGE_ID_DIB_MIO168_AIN_CONFIGURATION = 152,
    PAGE_ID_DIB_MIO168_AOUT_DAC7760_CONFIGURATION = 153,
    PAGE_ID_DIB_MIO168_AOUT_DAC7563_CONFIGURATION = 154,
    PAGE_ID_DIB_MIO168_INFO = 155,
    PAGE_ID_DIB_MIO168_SLOT_VIEW_DEF_VERT = 156,
    PAGE_ID_DIB_MIO168_SLOT_VIEW_DEF_HORZ = 157,
    PAGE_ID_DIB_MIO168_SLOT_VIEW_MAX = 158,
    PAGE_ID_DIB_MIO168_LABELS_AND_COLORS = 159,
    PAGE_ID_DIB_MIO168_SIMULATOR_FRONT_PANEL_MASK = 160,
    PAGE_ID_DIB_SMX46_SETTINGS = 161,
    PAGE_ID_DIB_SMX46_AOUT_CONFIGURATION = 162,
    PAGE_ID_DIB_SMX46_CONFIGURE_ROUTES = 163,
    PAGE_ID_DIB_SMX46_INFO = 164,
    PAGE_ID_DIB_SMX46_RELAY_CYCLES = 165,
    PAGE_ID_DIB_SMX46_SIMULATOR_FRONT_PANEL_MASK = 166,
    PAGE_ID_DIB_SMX46_SLOT_VIEW_DEF_VERT = 167,
    PAGE_ID_DIB_SMX46_SLOT_VIEW_DEF_HORZ = 168,
    PAGE_ID_DIB_SMX46_SLOT_VIEW_MAX = 169,
    PAGE_ID_DIB_SMX46_LABELS_AND_COLORS = 170,
    PAGE_ID_DIB_PREL6_SETTINGS = 171,
    PAGE_ID_DIB_PREL6_CHANNEL_LABELS = 172,
    PAGE_ID_DIB_PREL6_INFO = 173,
    PAGE_ID_DIB_PREL6_SIMULATOR_FRONT_PANEL_MASK = 174,
    PAGE_ID_DIB_PREL6_SLOT_VIEW_DEF_VERT = 175,
    PAGE_ID_DIB_PREL6_SLOT_VIEW_DEF_HORZ = 176,
    PAGE_ID_DIB_PREL6_SLOT_VIEW_MAX = 177,
    PAGE_ID_DIB_PREL6_LABELS_AND_COLORS = 178,
    PAGE_ID_DIB_MUX14D_SETTINGS = 179,
    PAGE_ID_DIB_MUX14D_CHANNEL_LABELS = 180,
    PAGE_ID_DIB_MUX14D_INFO = 181,
    PAGE_ID_DIB_MUX14D_RELAY_CYCLES = 182,
    PAGE_ID_DIB_MUX14D_SIMULATOR_FRONT_PANEL_MASK = 183,
    PAGE_ID_DIB_MUX14D_SLOT_VIEW_DEF_VERT = 184,
    PAGE_ID_DIB_MUX14D_SLOT_VIEW_DEF_HORZ = 185,
    PAGE_ID_DIB_MUX14D_SLOT_VIEW_MAX = 186,
    PAGE_ID_DIB_MUX14D_LABELS_AND_COLORS = 187
};

enum FlowStructures {
    FLOW_STRUCTURE_SLOT = 16384,
    FLOW_STRUCTURE_CHANNEL = 16385,
    FLOW_STRUCTURE_POWER_CHANNEL = 16386,
    FLOW_STRUCTURE_DEBUG_INFO = 16387,
    FLOW_STRUCTURE_TOUCH_DEBUG_INFO = 16388,
    FLOW_STRUCTURE_USER_SW_DEBUG_INFO = 16389,
    FLOW_STRUCTURE_ENCODER_DEBUG_INFO = 16390,
    FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO = 16391,
    FLOW_STRUCTURE_DIB_DEBUG_INFO = 16392,
    FLOW_STRUCTURE_GUI_DEBUG_INFO = 16393
};

enum FlowArrayOfStructures {
    FLOW_ARRAY_OF_STRUCTURE_SLOT = 81920,
    FLOW_ARRAY_OF_STRUCTURE_CHANNEL = 81921,
    FLOW_ARRAY_OF_STRUCTURE_POWER_CHANNEL = 81922,
    FLOW_ARRAY_OF_STRUCTURE_DEBUG_INFO = 81923,
    FLOW_ARRAY_OF_STRUCTURE_TOUCH_DEBUG_INFO = 81924,
    FLOW_ARRAY_OF_STRUCTURE_USER_SW_DEBUG_INFO = 81925,
    FLOW_ARRAY_OF_STRUCTURE_ENCODER_DEBUG_INFO = 81926,
    FLOW_ARRAY_OF_STRUCTURE_SYS_MCU_DEBUG_INFO = 81927,
    FLOW_ARRAY_OF_STRUCTURE_DIB_DEBUG_INFO = 81928,
    FLOW_ARRAY_OF_STRUCTURE_GUI_DEBUG_INFO = 81929
};

enum SlotFlowStructureFields {
    FLOW_STRUCTURE_SLOT_NUM_FIELDS
};

enum ChannelFlowStructureFields {
    FLOW_STRUCTURE_CHANNEL_FIELD_CHANNEL_TYPE = 0,
    FLOW_STRUCTURE_CHANNEL_NUM_FIELDS
};

enum PowerChannelFlowStructureFields {
    FLOW_STRUCTURE_POWER_CHANNEL_FIELD_CHANNEL_TYPE = 0,
    FLOW_STRUCTURE_POWER_CHANNEL_FIELD_OUTPUT_STATE = 1,
    FLOW_STRUCTURE_POWER_CHANNEL_FIELD_U_SET = 2,
    FLOW_STRUCTURE_POWER_CHANNEL_FIELD_I_SET = 3,
    FLOW_STRUCTURE_POWER_CHANNEL_FIELD_U_MON = 4,
    FLOW_STRUCTURE_POWER_CHANNEL_FIELD_I_MON = 5,
    FLOW_STRUCTURE_POWER_CHANNEL_NUM_FIELDS
};

enum DebugInfoFlowStructureFields {
    FLOW_STRUCTURE_DEBUG_INFO_FIELD_TOUCH = 0,
    FLOW_STRUCTURE_DEBUG_INFO_FIELD_USER_SW = 1,
    FLOW_STRUCTURE_DEBUG_INFO_FIELD_ENCODER = 2,
    FLOW_STRUCTURE_DEBUG_INFO_FIELD_SYSMCU = 3,
    FLOW_STRUCTURE_DEBUG_INFO_FIELD_DIB = 4,
    FLOW_STRUCTURE_DEBUG_INFO_FIELD_GUI = 5,
    FLOW_STRUCTURE_DEBUG_INFO_NUM_FIELDS
};

enum TouchDebugInfoFlowStructureFields {
    FLOW_STRUCTURE_TOUCH_DEBUG_INFO_FIELD_X = 0,
    FLOW_STRUCTURE_TOUCH_DEBUG_INFO_FIELD_Y = 1,
    FLOW_STRUCTURE_TOUCH_DEBUG_INFO_FIELD_PRESSED = 2,
    FLOW_STRUCTURE_TOUCH_DEBUG_INFO_FIELD_RATE = 3,
    FLOW_STRUCTURE_TOUCH_DEBUG_INFO_NUM_FIELDS
};

enum UserSwDebugInfoFlowStructureFields {
    FLOW_STRUCTURE_USER_SW_DEBUG_INFO_FIELD_SW1 = 0,
    FLOW_STRUCTURE_USER_SW_DEBUG_INFO_FIELD_SW2 = 1,
    FLOW_STRUCTURE_USER_SW_DEBUG_INFO_FIELD_SW3 = 2,
    FLOW_STRUCTURE_USER_SW_DEBUG_INFO_FIELD_SW4 = 3,
    FLOW_STRUCTURE_USER_SW_DEBUG_INFO_NUM_FIELDS
};

enum EncoderDebugInfoFlowStructureFields {
    FLOW_STRUCTURE_ENCODER_DEBUG_INFO_FIELD_VALUE = 0,
    FLOW_STRUCTURE_ENCODER_DEBUG_INFO_FIELD_SW = 1,
    FLOW_STRUCTURE_ENCODER_DEBUG_INFO_NUM_FIELDS
};

enum SysMcuDebugInfoFlowStructureFields {
    FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO_FIELD_SPI_SUCCESS = 0,
    FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO_FIELD_SPI_SUCCESS_RATE = 1,
    FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO_FIELD_SPI_ERROR = 2,
    FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO_NUM_FIELDS
};

enum DibDebugInfoFlowStructureFields {
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_SPI_SUCCESS = 0,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_SPI_SUCCESS_RATE = 1,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_SPI_ERROR = 2,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_TICK_RATE = 3,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_WAIT_FOR_IRQ_RATE = 4,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_ADC_SPS_RATE = 5,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_ADC_SPS_RX_RATE = 6,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_TRANSFER_RATE = 7,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_DIB_ADC_SAMPLES_SKIPPED_RATE = 8,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_DIB_ADC_SAMPLES_SKIPPED = 9,
    FLOW_STRUCTURE_DIB_DEBUG_INFO_NUM_FIELDS
};

enum GuiDebugInfoFlowStructureFields {
    FLOW_STRUCTURE_GUI_DEBUG_INFO_FIELD_STATE_SIZE = 0,
    FLOW_STRUCTURE_GUI_DEBUG_INFO_NUM_FIELDS
};

extern const uint8_t assets[936900];

#endif

} // namespace gui
} // namespace eez