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
    DATA_ID_SET_PAGE_DIRTY = 3,
    DATA_ID_TRIGGER_STATE = 4,
    DATA_ID_TRIGGER_IS_MANUAL = 5,
    DATA_ID_LABELS_AND_COLORS_PAGE_SLOT_TITLE = 6,
    DATA_ID_SLOT_INFO = 7,
    DATA_ID_CHANNEL_INFO_BRAND = 8,
    DATA_ID_SLOT_SERIAL_INFO = 9,
    DATA_ID_CHANNEL_ON_TIME_TOTAL = 10,
    DATA_ID_CHANNEL_ON_TIME_LAST = 11,
    DATA_ID_SLOT_SHORT_TITLE = 12,
    DATA_ID_SLOT_TITLE_MAX = 13,
    DATA_ID_CHANNELS = 14,
    DATA_ID_CHANNEL_STATUS = 15,
    DATA_ID_CHANNEL_OUTPUT_STATE = 16,
    DATA_ID_CHANNEL_IS_CC = 17,
    DATA_ID_CHANNEL_IS_CV = 18,
    DATA_ID_CHANNEL_U_SET = 19,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_SET = 20,
    DATA_ID_CHANNEL_U_MON = 21,
    DATA_ID_CHANNEL_U_MON_DAC = 22,
    DATA_ID_CHANNEL_U_LIMIT = 23,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_LIMIT = 24,
    DATA_ID_CHANNEL_U_EDIT = 25,
    DATA_ID_CHANNEL_I_SET = 26,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_SET = 27,
    DATA_ID_CHANNEL_I_MON = 28,
    DATA_ID_CHANNEL_I_MON_DAC = 29,
    DATA_ID_CHANNEL_I_LIMIT = 30,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_LIMIT = 31,
    DATA_ID_CHANNEL_I_EDIT = 32,
    DATA_ID_CHANNEL_P_MON = 33,
    DATA_ID_CHANNEL_OTHER_VALUE_MON = 34,
    DATA_ID_CHANNEL_DISPLAY_VALUE1 = 35,
    DATA_ID_CHANNEL_DISPLAY_VALUE2 = 36,
    DATA_ID_CHANNEL_DISPLAY_VALUE3 = 37,
    DATA_ID_OVP = 38,
    DATA_ID_OCP = 39,
    DATA_ID_OPP = 40,
    DATA_ID_OTP_CH = 41,
    DATA_ID_OTP_AUX = 42,
    DATA_ID_ALERT_MESSAGE = 43,
    DATA_ID_ALERT_MESSAGE_2 = 44,
    DATA_ID_ALERT_MESSAGE_3 = 45,
    DATA_ID_EDIT_VALUE = 46,
    DATA_ID_KEYPAD_EDIT_UNIT = 47,
    DATA_ID_EDIT_INFO = 48,
    DATA_ID_EDIT_STEPS = 49,
    DATA_ID_MASTER_INFO = 50,
    DATA_ID_MASTER_TEST_RESULT = 51,
    DATA_ID_FIRMWARE_INFO = 52,
    DATA_ID_KEYPAD_TEXT = 53,
    DATA_ID_KEYPAD_MODE = 54,
    DATA_ID_KEYPAD_OPTION1_TEXT = 55,
    DATA_ID_KEYPAD_OPTION1_ENABLED = 56,
    DATA_ID_KEYPAD_OPTION2_TEXT = 57,
    DATA_ID_KEYPAD_OPTION2_ENABLED = 58,
    DATA_ID_KEYPAD_OPTION3_TEXT = 59,
    DATA_ID_KEYPAD_OPTION3_ENABLED = 60,
    DATA_ID_KEYPAD_SIGN_ENABLED = 61,
    DATA_ID_KEYPAD_DOT_ENABLED = 62,
    DATA_ID_KEYPAD_UNIT_ENABLED = 63,
    DATA_ID_CHANNEL_LABEL = 64,
    DATA_ID_CHANNEL_SHORT_LABEL = 65,
    DATA_ID_CHANNEL_TEMP_STATUS = 66,
    DATA_ID_CHANNEL_TEMP = 67,
    DATA_ID_CHANNEL_CALIBRATION_STATUS = 68,
    DATA_ID_CHANNEL_CALIBRATION_STATE = 69,
    DATA_ID_CHANNEL_CALIBRATION_DATE = 70,
    DATA_ID_CHANNEL_CALIBRATION_REMARK = 71,
    DATA_ID_CHANNEL_PROTECTION_STATUS = 72,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OVP = 73,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OCP = 74,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OPP = 75,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OTP = 76,
    DATA_ID_CHANNEL_PROTECTION_OVP_STATE = 77,
    DATA_ID_CHANNEL_PROTECTION_OVP_TYPE = 78,
    DATA_ID_CHANNEL_PROTECTION_OVP_LEVEL = 79,
    DATA_ID_CHANNEL_PROTECTION_OVP_DELAY = 80,
    DATA_ID_CHANNEL_PROTECTION_OVP_LIMIT = 81,
    DATA_ID_CHANNEL_PROTECTION_OCP_STATE = 82,
    DATA_ID_CHANNEL_PROTECTION_OCP_DELAY = 83,
    DATA_ID_CHANNEL_PROTECTION_OCP_LIMIT = 84,
    DATA_ID_CHANNEL_PROTECTION_OCP_MAX_CURRENT_LIMIT_CAUSE = 85,
    DATA_ID_CHANNEL_PROTECTION_OPP_STATE = 86,
    DATA_ID_CHANNEL_PROTECTION_OPP_LEVEL = 87,
    DATA_ID_CHANNEL_PROTECTION_OPP_DELAY = 88,
    DATA_ID_CHANNEL_PROTECTION_OPP_LIMIT = 89,
    DATA_ID_CHANNEL_PROTECTION_OTP_INSTALLED = 90,
    DATA_ID_CHANNEL_PROTECTION_OTP_STATE = 91,
    DATA_ID_CHANNEL_PROTECTION_OTP_LEVEL = 92,
    DATA_ID_CHANNEL_PROTECTION_OTP_DELAY = 93,
    DATA_ID_EVENT_QUEUE_LAST_EVENT_TYPE = 94,
    DATA_ID_EVENT_QUEUE_EVENTS = 95,
    DATA_ID_EVENT_QUEUE_EVENT_TYPE = 96,
    DATA_ID_EVENT_QUEUE_EVENT_MESSAGE = 97,
    DATA_ID_EVENT_QUEUE_SELECTED_EVENT_MESSAGE = 98,
    DATA_ID_CHANNEL_RSENSE_STATUS = 99,
    DATA_ID_CHANNEL_RPROG_INSTALLED = 100,
    DATA_ID_CHANNEL_RPROG_STATUS = 101,
    DATA_ID_CHANNEL_TRACKING_IS_ENABLED = 102,
    DATA_ID_CHANNEL_TRACKING_IS_ALLOWED = 103,
    DATA_ID_CHANNEL_IS_PAR_SER_COUPLED_OR_TRACKED = 104,
    DATA_ID_COUPLING_TYPE = 105,
    DATA_ID_CHANNEL_COUPLING_IS_SERIES = 106,
    DATA_ID_SYS_ON_TIME_TOTAL = 107,
    DATA_ID_SYS_ON_TIME_LAST = 108,
    DATA_ID_SYS_TEMP_AUX_STATUS = 109,
    DATA_ID_SYS_TEMP_AUX_OTP_STATE = 110,
    DATA_ID_SYS_TEMP_AUX_OTP_LEVEL = 111,
    DATA_ID_SYS_TEMP_AUX_OTP_DELAY = 112,
    DATA_ID_SYS_TEMP_AUX_OTP_IS_TRIPPED = 113,
    DATA_ID_SYS_TEMP_AUX = 114,
    DATA_ID_SYS_INFO_FIRMWARE_VER = 115,
    DATA_ID_SYS_INFO_SERIAL_NO = 116,
    DATA_ID_SYS_INFO_SCPI_VER = 117,
    DATA_ID_SYS_INFO_CPU = 118,
    DATA_ID_SYS_INFO_FAN_STATUS = 119,
    DATA_ID_SYS_INFO_FAN_SPEED = 120,
    DATA_ID_CHANNEL_BOARD_INFO_LABEL = 121,
    DATA_ID_CHANNEL_BOARD_INFO_REVISION = 122,
    DATA_ID_DATE_TIME_DATE = 123,
    DATA_ID_DATE_TIME_YEAR = 124,
    DATA_ID_DATE_TIME_MONTH = 125,
    DATA_ID_DATE_TIME_DAY = 126,
    DATA_ID_DATE_TIME_TIME = 127,
    DATA_ID_DATE_TIME_HOUR = 128,
    DATA_ID_DATE_TIME_MINUTE = 129,
    DATA_ID_DATE_TIME_SECOND = 130,
    DATA_ID_DATE_TIME_TIME_ZONE = 131,
    DATA_ID_DATE_TIME_DST = 132,
    DATA_ID_PROFILES_LIST = 133,
    DATA_ID_PROFILES_AUTO_RECALL_STATUS = 134,
    DATA_ID_PROFILES_AUTO_RECALL_LOCATION = 135,
    DATA_ID_PROFILE_STATUS = 136,
    DATA_ID_PROFILE_LABEL = 137,
    DATA_ID_PROFILE_REMARK = 138,
    DATA_ID_PROFILE_IS_AUTO_RECALL_LOCATION = 139,
    DATA_ID_PROFILE_CHANNEL_U_SET = 140,
    DATA_ID_PROFILE_CHANNEL_I_SET = 141,
    DATA_ID_PROFILE_CHANNEL_OUTPUT_STATE = 142,
    DATA_ID_ETHERNET_INSTALLED = 143,
    DATA_ID_ETHERNET_ENABLED = 144,
    DATA_ID_MQTT_ENABLED = 145,
    DATA_ID_ETHERNET_STATUS = 146,
    DATA_ID_ETHERNET_AND_MQTT_STATUS = 147,
    DATA_ID_MQTT_CONNECTION_STATE = 148,
    DATA_ID_ETHERNET_IP_ADDRESS = 149,
    DATA_ID_ETHERNET_DNS = 150,
    DATA_ID_ETHERNET_GATEWAY = 151,
    DATA_ID_ETHERNET_SUBNET_MASK = 152,
    DATA_ID_ETHERNET_SCPI_PORT = 153,
    DATA_ID_ETHERNET_IS_CONNECTED = 154,
    DATA_ID_ETHERNET_DHCP = 155,
    DATA_ID_ETHERNET_MAC = 156,
    DATA_ID_SYS_OUTPUT_PROTECTION_COUPLED = 157,
    DATA_ID_SYS_SHUTDOWN_WHEN_PROTECTION_TRIPPED = 158,
    DATA_ID_SYS_FORCE_DISABLING_ALL_OUTPUTS_ON_POWER_UP = 159,
    DATA_ID_SYS_PASSWORD_IS_SET = 160,
    DATA_ID_SYS_RL_STATE = 161,
    DATA_ID_SYS_SOUND_IS_ENABLED = 162,
    DATA_ID_SYS_SOUND_IS_CLICK_ENABLED = 163,
    DATA_ID_SYS_SOUND_ENABLED = 164,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_DISPLAY_VALUES = 165,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_DISPLAY_VALUE_LABEL = 166,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_DISPLAY_VALUE = 167,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_SCALE = 168,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_IS_CUSTOM_SCALE = 169,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_RANGE = 170,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_YT_VIEW_RATE = 171,
    DATA_ID_SYS_ENCODER_CONFIRMATION_MODE = 172,
    DATA_ID_SYS_ENCODER_MOVING_UP_SPEED = 173,
    DATA_ID_SYS_ENCODER_MOVING_DOWN_SPEED = 174,
    DATA_ID_SYS_ENCODER_INSTALLED = 175,
    DATA_ID_SYS_DISPLAY_STATE = 176,
    DATA_ID_SYS_DISPLAY_BRIGHTNESS = 177,
    DATA_ID_CHANNEL_TRIGGER_MODE = 178,
    DATA_ID_CHANNEL_TRIGGER_ON_LIST_STOP = 179,
    DATA_ID_CHANNEL_U_TRIGGER_VALUE = 180,
    DATA_ID_CHANNEL_I_TRIGGER_VALUE = 181,
    DATA_ID_CHANNEL_LIST_COUNT = 182,
    DATA_ID_CHANNEL_LISTS = 183,
    DATA_ID_RAMP_AND_DELAY_LIST = 184,
    DATA_ID_CHANNEL_LIST_INDEX = 185,
    DATA_ID_CHANNEL_LIST_DWELL = 186,
    DATA_ID_CHANNEL_LIST_DWELL_ENABLED = 187,
    DATA_ID_CHANNEL_LIST_VOLTAGE = 188,
    DATA_ID_CHANNEL_LIST_VOLTAGE_ENABLED = 189,
    DATA_ID_CHANNEL_LIST_CURRENT = 190,
    DATA_ID_CHANNEL_LIST_CURRENT_ENABLED = 191,
    DATA_ID_CHANNEL_LISTS_PREVIOUS_PAGE_ENABLED = 192,
    DATA_ID_CHANNEL_LISTS_NEXT_PAGE_ENABLED = 193,
    DATA_ID_CHANNEL_LISTS_CURSOR = 194,
    DATA_ID_CHANNEL_LISTS_INSERT_MENU_ENABLED = 195,
    DATA_ID_CHANNEL_LISTS_DELETE_MENU_ENABLED = 196,
    DATA_ID_CHANNEL_LISTS_DELETE_ROW_ENABLED = 197,
    DATA_ID_CHANNEL_LISTS_CLEAR_COLUMN_ENABLED = 198,
    DATA_ID_CHANNEL_LISTS_DELETE_ROWS_ENABLED = 199,
    DATA_ID_CHANNEL_COUPLING_STATE = 200,
    DATA_ID_TRIGGER_SOURCE = 201,
    DATA_ID_DLOG_TRIGGER_SOURCE = 202,
    DATA_ID_TRIGGER_DELAY = 203,
    DATA_ID_TRIGGER_INITIATE_CONTINUOUSLY = 204,
    DATA_ID_TRIGGER_IS_INITIATED = 205,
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
    DATA_ID_CHANNEL_SHORT_TITLE_WITHOUT_TRACKING_ICON = 231,
    DATA_ID_CHANNEL_LONG_TITLE = 232,
    DATA_ID_ANIMATIONS_DURATION = 233,
    DATA_ID_SLOT_TEST_RESULT = 234,
    DATA_ID_SLOT_DEFAULT_VIEW = 235,
    DATA_ID_SLOT1_NON_MAPPED_CHANNEL_INDEX = 236,
    DATA_ID_SLOT2_NON_MAPPED_CHANNEL_INDEX = 237,
    DATA_ID_SLOT3_NON_MAPPED_CHANNEL_INDEX = 238,
    DATA_ID_BATTERY = 239,
    DATA_ID_IO_PIN_STATE = 240,
    DATA_ID_SYS_INFO_SDCARD_STATUS = 241,
    DATA_ID_SYS_INFO_HAS_ERROR = 242,
    DATA_ID_SYS_SETTINGS_HAS_ERROR = 243,
    DATA_ID_SYS_INFO_BATTERY_STATUS = 244,
    DATA_ID_SYS_FAN_MODE = 245,
    DATA_ID_SYS_FAN_SPEED = 246,
    DATA_ID_IS_COUPLING_TYPE_UNCOUPLED = 247,
    DATA_ID_IS_COUPLING_TYPE_PARALLEL = 248,
    DATA_ID_IS_COUPLING_TYPE_COMMON_GND = 249,
    DATA_ID_IS_COUPLING_TYPE_SPLIT_RAILS = 250,
    DATA_ID_IS_TRACKING_ALLOWED = 251,
    DATA_ID_IS_COUPLING_PARALLEL_ALLOWED = 252,
    DATA_ID_IS_COUPLING_SERIES_ALLOWED = 253,
    DATA_ID_CHANNEL_COUPLING_ENABLE_TRACKING_MODE = 254,
    DATA_ID_CHANNEL_ACTIVE_COUPLED_LED = 255,
    DATA_ID_IS_COUPLING_TYPE_SERIES = 256,
    DATA_ID_IS_COUPLED_OR_TRACKED = 257,
    DATA_ID_OVERLAY = 258,
    DATA_ID_CHANNELS_WITH_LIST_COUNTER_VISIBLE = 259,
    DATA_ID_CHANNELS_WITH_RAMP_COUNTER_VISIBLE = 260,
    DATA_ID_DLOG_STATE = 261,
    DATA_ID_DLOG_TOGGLE_STATE = 262,
    DATA_ID_RECORDING = 263,
    DATA_ID_CHANNEL_HISTORY_VALUES = 264,
    DATA_ID_RECORDING_READY = 265,
    DATA_ID_NONDRAG_OVERLAY = 266,
    DATA_ID_DLOG_SINGLE_VALUE_OVERLAY = 267,
    DATA_ID_DLOG_MULTIPLE_VALUES_OVERLAY = 268,
    DATA_ID_DLOG_VISIBLE_VALUES = 269,
    DATA_ID_DLOG_VISIBLE_VALUE_LABEL = 270,
    DATA_ID_DLOG_VISIBLE_VALUE_DIV = 271,
    DATA_ID_DLOG_VISIBLE_VALUE_OFFSET = 272,
    DATA_ID_DLOG_VISIBLE_VALUE_CURSOR = 273,
    DATA_ID_DLOG_CURRENT_TIME = 274,
    DATA_ID_DLOG_FILE_LENGTH = 275,
    DATA_ID_DLOG_X_AXIS_OFFSET = 276,
    DATA_ID_DLOG_X_AXIS_DIV = 277,
    DATA_ID_DLOG_X_AXIS_MAX_VALUE = 278,
    DATA_ID_DLOG_X_AXIS_MAX_VALUE_LABEL = 279,
    DATA_ID_IS_SINGLE_PAGE_ON_STACK = 280,
    DATA_ID_IS_SHOW_LIVE_RECORDING = 281,
    DATA_ID_DLOG_VIEW_STATE = 282,
    DATA_ID_DLOG_PERIOD = 283,
    DATA_ID_DLOG_PERIOD_SPEC = 284,
    DATA_ID_DLOG_DURATION = 285,
    DATA_ID_DLOG_FILE_NAME = 286,
    DATA_ID_CHANNEL_OFF_LABEL = 287,
    DATA_ID_FILE_MANAGER_FILES = 288,
    DATA_ID_FILE_MANAGER_FILE_NAME = 289,
    DATA_ID_FILE_MANAGER_FILE_DATE_TIME = 290,
    DATA_ID_FILE_MANAGER_FILE_SIZE = 291,
    DATA_ID_FILE_MANAGER_FILE_SELECTED = 292,
    DATA_ID_FILE_MANAGER_STATE = 293,
    DATA_ID_FILE_MANAGER_HAS_PARENT = 294,
    DATA_ID_FILE_MANAGER_CURRENT_DIRECTORY = 295,
    DATA_ID_FILE_MANAGER_FILE_TYPE = 296,
    DATA_ID_FILE_MANAGER_OPEN_FILE_ENABLED = 297,
    DATA_ID_FILE_MANAGER_UPLOAD_FILE_ENABLED = 298,
    DATA_ID_FILE_MANAGER_RENAME_FILE_ENABLED = 299,
    DATA_ID_FILE_MANAGER_DELETE_FILE_ENABLED = 300,
    DATA_ID_FILE_MANAGER_OPENED_IMAGE = 301,
    DATA_ID_SCRIPT_INFO = 302,
    DATA_ID_SCRIPT_IS_STARTED = 303,
    DATA_ID_KEYPAD_OK_ENABLED = 304,
    DATA_ID_ETHERNET_HOST_NAME = 305,
    DATA_ID_MQTT_HOST = 306,
    DATA_ID_MQTT_PORT = 307,
    DATA_ID_MQTT_USERNAME = 308,
    DATA_ID_MQTT_PASSWORD = 309,
    DATA_ID_MQTT_PERIOD = 310,
    DATA_ID_DLOG_VIEW_SHOW_LABELS = 311,
    DATA_ID_IS_ANY_COUPLING_ALLOWED = 312,
    DATA_ID_IS_COUPLING_SPLIT_RAILS_ALLOWED = 313,
    DATA_ID_LIST_COUNTER_LABEL = 314,
    DATA_ID_RAMP_COUNTER_LABEL = 315,
    DATA_ID_CHANNEL_FIRMWARE_VERSION = 316,
    DATA_ID_FILE_MANAGER_BROWSER_TITLE = 317,
    DATA_ID_CHANNEL_HAS_ERROR_SETTINGS = 318,
    DATA_ID_FILE_MANAGER_BROWSER_IS_SAVE_DIALOG = 319,
    DATA_ID_FILE_MANAGER_STORAGE_INFO = 320,
    DATA_ID_FILE_MANAGER_STORAGE_ALARM = 321,
    DATA_ID_EVENT_QUEUE_IS_LONG_MESSAGE_TEXT = 322,
    DATA_ID_EVENT_QUEUE_EVENT_LONG_MESSAGE_OVERLAY = 323,
    DATA_ID_EVENT_QUEUE_EVENT_IS_SELECTED = 324,
    DATA_ID_DATE_TIME_FORMAT = 325,
    DATA_ID_DATE_TIME_FORMAT_IS_DMY = 326,
    DATA_ID_DATE_TIME_FORMAT_IS_24H = 327,
    DATA_ID_DATE_TIME_AM_PM = 328,
    DATA_ID_IS_MULTI_TRACKING = 329,
    DATA_ID_CHANNEL_COPY_AVAILABLE = 330,
    DATA_ID_CHANNEL_RSENSE_INSTALLED = 331,
    DATA_ID_FILE_MANAGER_SORT_FILES_OPTION = 332,
    DATA_ID_CHANNEL_INFO_SERIAL = 333,
    DATA_ID_FILE_MANAGER_LIST_VIEW = 334,
    DATA_ID_FILE_MANAGER_IS_LIST_VIEW_OPTION_AVAILABLE = 335,
    DATA_ID_FILE_MANAGER_FILE_ICON = 336,
    DATA_ID_FILE_MANAGER_LAYOUT = 337,
    DATA_ID_FILE_MANAGER_FILE_DESCRIPTION = 338,
    DATA_ID_CAN_SHOW_PREVIOUS_PAGE = 339,
    DATA_ID_FILE_MANAGER_FILE_HAS_DESCRIPTION = 340,
    DATA_ID_FILE_MANAGER_IMAGE_OPEN_STATE = 341,
    DATA_ID_FILE_MANAGER_IMAGE_OPEN_PROGRESS = 342,
    DATA_ID_ALERT_MESSAGE_IS_SET = 343,
    DATA_ID_ASYNC_PROGRESS = 344,
    DATA_ID_IO_PIN_FUNCTION = 345,
    DATA_ID_IO_PIN_PWM_FREQUENCY = 346,
    DATA_ID_IO_PIN_PWM_DUTY = 347,
    DATA_ID_IO_PIN_IS_UART_ENABLED = 348,
    DATA_ID_CHANNEL_VOLTAGE_RAMP_DURATION = 349,
    DATA_ID_CHANNEL_CURRENT_RAMP_DURATION = 350,
    DATA_ID_CHANNEL_OUTPUT_DELAY = 351,
    DATA_ID_CHANNEL_RAMP_STATE = 352,
    DATA_ID_MQTT_IN_ERROR = 353,
    DATA_ID_DLOG_VIEW_LEGEND_VIEW_OPTION = 354,
    DATA_ID_CALIBRATION_POINT_MEASURED_VALUE = 355,
    DATA_ID_CALIBRATION_POINT_SET_VALUE = 356,
    DATA_ID_CHANNEL_CALIBRATION_VALUE_TYPE = 357,
    DATA_ID_CHANNEL_CALIBRATION_VALUE_IS_VOLTAGE = 358,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_MOVE_TO_PREVIOUS = 359,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_MOVE_TO_NEXT = 360,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_DELETE = 361,
    DATA_ID_CHANNEL_CALIBRATION_POINT_INFO = 362,
    DATA_ID_CHANNEL_CALIBRATION_CHART = 363,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_SAVE = 364,
    DATA_ID_CHANNEL_CALIBRATION_CHART_ZOOM = 365,
    DATA_ID_SLOTS = 366,
    DATA_ID_SLOT_INDEX = 367,
    DATA_ID_SLOT_ERROR_MESSAGE = 368,
    DATA_ID_USB_MODE = 369,
    DATA_ID_USB_CURRENT_MODE = 370,
    DATA_ID_USB_DEVICE_CLASS = 371,
    DATA_ID_USB_KEYBOARD_STATE = 372,
    DATA_ID_DISPLAY_TEST_COLOR_INDEX = 373,
    DATA_ID_CHANNEL_HAS_ADVANCED_OPTIONS = 374,
    DATA_ID_CHANNEL_HAS_FIRMWARE_UPDATE = 375,
    DATA_ID_CHANNEL_CALIBRATION_VALUE_TYPE_IS_SELECTABLE = 376,
    DATA_ID_SLOT_IS_ENABLED = 377,
    DATA_ID_SLOT_IS_DCPSUPPLY_MODULE = 378,
    DATA_ID_USER_SWITCH_ACTION = 379,
    DATA_ID_NTP_REFRESH_FREQUENCY = 380,
    DATA_ID_CHANNEL_CALIBRATION_IS_POWER_CHANNEL = 381,
    DATA_ID_HAS_CUSTOM_BITMAP = 382,
    DATA_ID_CUSTOM_BITMAP = 383,
    DATA_ID_SLOT_INFO_WITH_FW_VER = 384,
    DATA_ID_MASTER_INFO_WITH_FW_VER = 385,
    DATA_ID_SLOT1_LABELS_AND_COLORS_VIEW = 386,
    DATA_ID_SLOT2_LABELS_AND_COLORS_VIEW = 387,
    DATA_ID_SLOT3_LABELS_AND_COLORS_VIEW = 388,
    DATA_ID_COLORS = 389,
    DATA_ID_KEYPAD_CAN_SET_DEFAULT = 390,
    DATA_ID_LABELS_AND_COLORS_PAGE_CHANNEL_TITLE = 391,
    DATA_ID_LABELS_AND_COLORS_IS_COLOR_MODIFIED = 392,
    DATA_ID_DLOG_ITEMS = 393,
    DATA_ID_DLOG_ITEMS_NUM_SELECTED = 394,
    DATA_ID_DLOG_ITEM_IS_CHECKED = 395,
    DATA_ID_DLOG_ITEM_CHANNEL = 396,
    DATA_ID_DLOG_ITEM_LABEL = 397,
    DATA_ID_DLOG_START_ENABLED = 398,
    DATA_ID_HAS_MULTIPLE_DISK_DRIVES = 399,
    DATA_ID_SELECTED_MASS_STORAGE_DEVICE = 400,
    DATA_ID_FILE_MANAGER_IS_SORT_FILES_OPTION_AVAILABLE = 401,
    DATA_ID_DLOG_PREVIEW_OVERLAY = 402,
    DATA_ID_DLOG_ITEM_IS_AVAILABLE = 403,
    DATA_ID_MODULE_IS_RESYNC_SUPPORTED = 404,
    DATA_ID_CHANNEL_IS_CALIBRATION_VALUE_SOURCE = 405,
    DATA_ID_CALIBRATION_POINT_CAN_EDIT_SET_VALUE = 406,
    DATA_ID_CALIBRATION_POINT_LIVE_MEASURED_VALUE = 407,
    DATA_ID_AC_MAINS = 408,
    DATA_ID_SLOT_IS_2CH_VIEW = 409,
    DATA_ID_COLOR_IS_SELECTED = 410,
    DATA_ID_MASTER_ERROR_MESSAGE = 411,
    DATA_ID_DLOG_PERIOD_HAS_PREDEFINED_VALUES = 412,
    DATA_ID_DLOG_VIEW_SELECTED_TAB = 413,
    DATA_ID_DLOG_BOOKMARKS = 414,
    DATA_ID_DLOG_BOOKMARK_X_VALUE = 415,
    DATA_ID_DLOG_BOOKMARK_TEXT = 416,
    DATA_ID_DLOG_BOOKMARK_IS_SELECTED = 417,
    DATA_ID_DLOG_VIEW_IS_DRAWER_OPEN = 418,
    DATA_ID_DLOG_VIEW_IS_ZOOM_IN_ENABLED = 419,
    DATA_ID_DLOG_VIEW_IS_ZOOM_OUT_ENABLED = 420,
    DATA_ID_DLOG_Y_VALUES = 421,
    DATA_ID_DLOG_Y_VALUE_LABEL = 422,
    DATA_ID_DLOG_Y_VALUE_IS_CHECKED = 423,
    DATA_ID_DLOG_Y_VALUE_IS_SELECTED = 424,
    DATA_ID_DLOG_Y_VALUE_IS_ENABLED = 425,
    DATA_ID_DLOG_Y_VALUE_OFFSET = 426,
    DATA_ID_DLOG_Y_VALUE_DIV = 427,
    DATA_ID_DLOG_Y_VALUE_CURSOR = 428,
    DATA_ID_FUNCTION_GENERATOR_CHANNELS = 429,
    DATA_ID_FUNCTION_GENERATOR_ANY_CHANNEL_SELECTED = 430,
    DATA_ID_FUNCTION_GENERATOR_CHANNEL = 431,
    DATA_ID_FUNCTION_GENERATOR_ITEM_LABEL = 432,
    DATA_ID_FUNCTION_GENERATOR_SELECTED_ITEM_LABEL = 433,
    DATA_ID_FUNCTION_GENERATOR_ITEM_IS_CHECKED = 434,
    DATA_ID_FUNCTION_GENERATOR_IS_MAX_SELECTED = 435,
    DATA_ID_FUNCTION_GENERATOR_NUM_SELECTED = 436,
    DATA_ID_FUNCTION_GENERATOR_ITEM_IS_SELECTED = 437,
    DATA_ID_FUNCTION_GENERATOR_WAVEFORM = 438,
    DATA_ID_FUNCTION_GENERATOR_WAVEFORM_LABEL = 439,
    DATA_ID_FUNCTION_GENERATOR_FREQUENCY = 440,
    DATA_ID_FUNCTION_GENERATOR_MODE = 441,
    DATA_ID_FUNCTION_GENERATOR_PHASE_SHIFT = 442,
    DATA_ID_FUNCTION_GENERATOR_AMPLITUDE = 443,
    DATA_ID_FUNCTION_GENERATOR_OFFSET = 444,
    DATA_ID_FUNCTION_GENERATOR_DUTY_CYCLE = 445,
    DATA_ID_FUNCTION_GENERATOR_CANVAS = 446,
    DATA_ID_FUNCTION_GENERATOR_HAS_MODE_SELECT = 447,
    DATA_ID_FUNCTION_GENERATOR_HAS_AMPLITUDE_AND_OFFSET = 448,
    DATA_ID_FUNCTION_GENERATOR_HAS_DUTY_CYCLE = 449,
    DATA_ID_FUNCTION_GENERATOR_IS_FREQ = 450,
    DATA_ID_FUNCTION_GENERATOR_IS_AMPL = 451,
    DATA_ID_FUNCTION_GENERATOR_IS_DC = 452,
    DATA_ID_FUNCTION_GENERATOR_ANY_SELECTED = 453,
    DATA_ID_OVERLAY_MINIMIZED = 454,
    DATA_ID_OVERLAY_HIDDEN = 455,
    DATA_ID_NEXT_CHANNEL_IN_MAX_VIEW_BUTTON_ENABLED = 456,
    DATA_ID_PREV_CHANNEL_IN_MAX_VIEW_BUTTON_ENABLED = 457,
    DATA_ID_IS_TOGGLE_CHANNELS_VIEW_MODE_ENABLED = 458,
    DATA_ID_DLOG_HAS_BOOKMARK = 459,
    DATA_ID_FUNCTION_GENERATOR_IS_ANY_CHANNEL_ACTIVE = 460,
    DATA_ID_TRIGGER_INITIATE_ALL = 461,
    DATA_ID_CHANNEL_OCP_TRIP_LEVEL_INFO = 462,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD = 463,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_OVERLAY = 464,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_OUT_ENABLED = 465,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_IN_ENABLED = 466,
    DATA_ID_SYS_SETTINGS_SCRIPTING_AUTO_START_SCRIPT = 467,
    DATA_ID_SYS_SETTINGS_SCRIPTING_AUTO_START_CONFIRMATION = 468,
    DATA_ID_SYS_SETTINGS_SCRIPTING_AUTO_START_SCRIPT_ENABLED = 469,
    DATA_ID_SYS_PROHIBIT_OUTPUT_ENABLE_IF_EXTERNAL_VOLTAGE_DETECTED = 470,
    DATA_ID_TEST_AGG_CANVAS = 471,
    DATA_ID_TEST_TOUCH_CANVAS = 472,
    DATA_ID_TEST_NEMA_GFX_CANVAS = 473,
    DATA_ID_DEBUG_INFO = 474,
    DATA_ID_POWER_CHANNEL_OFF_STATUS = 475,
    DATA_ID_CHANNEL_REFRESH_RATE = 476,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_MIN = 477,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_MAX = 478,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_MIN = 479,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_MAX = 480,
    DATA_ID_SLOT_VIEW_CONFIGURATION_LAYOUT = 481,
    DATA_ID_SLOT_VIEW_CONFIGURATION_DISPLAY_MODE = 482,
    DATA_ID_SLOT_LIST_CHANNEL_INDEX = 483,
    DATA_ID_SLOTS_SCROLLBAR_STATE = 484,
    DATA_ID_SLOT_VIEW_HIDE_ERROR_SLOTS = 485,
    DATA_ID_SLOT_VIEW_HIDE_NOTIFICATIONS_BAR = 486,
    DATA_ID_SETTINGS_SLOTS_SCROLLBAR_STATE = 487
};

void data_none(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_title_def(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_title_settings(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_set_page_dirty(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_is_manual(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_labels_and_colors_page_slot_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_info_brand(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_serial_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_on_time_total(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_on_time_last(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_short_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_title_max(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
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
void data_channel_short_title_without_tracking_icon(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_long_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_animations_duration(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_test_result(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_default_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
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
void data_slot_error_message(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_current_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_device_class(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_keyboard_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_display_test_color_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_has_advanced_options(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_has_firmware_update(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_value_type_is_selectable(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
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
void data_labels_and_colors_page_channel_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_labels_and_colors_is_color_modified(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_items(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_items_num_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_item_is_checked(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_item_channel(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_item_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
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
void data_slot_view_configuration_layout(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_view_configuration_display_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_list_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slots_scrollbar_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_view_hide_error_slots(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_view_hide_notifications_bar(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_settings_slots_scrollbar_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);

typedef void (*DataOperationsFunction)(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value);

extern DataOperationsFunction g_dataOperationsFunctions[];

enum ActionsEnum {
    ACTION_ID_NONE = 0,
    ACTION_ID_SHOW_MAIN_PAGE = 1,
    ACTION_ID_EDIT = 2,
    ACTION_ID_SET = 3,
    ACTION_ID_SHOW_PREVIOUS_PAGE = 4,
    ACTION_ID_DISCARD = 5,
    ACTION_ID_TRIGGER_SHOW_GENERAL_SETTINGS = 6,
    ACTION_ID_EDIT_NO_FOCUS = 7,
    ACTION_ID_TRIGGER_MANUALLY = 8,
    ACTION_ID_TRIGGER_GENERATE_MANUAL = 9,
    ACTION_ID_SHOW_PINOUT = 10,
    ACTION_ID_CHANGE_SLOT_LABEL = 11,
    ACTION_ID_SHOW_SLOT_COLOR_PICKER = 12,
    ACTION_ID_CHANNEL_TOGGLE_OUTPUT = 13,
    ACTION_ID_EXIT_EDIT_MODE = 14,
    ACTION_ID_KEYPAD_KEY = 15,
    ACTION_ID_KEYPAD_SPACE = 16,
    ACTION_ID_KEYPAD_BACK = 17,
    ACTION_ID_KEYPAD_CLEAR = 18,
    ACTION_ID_TOGGLE_KEYPAD_MODE = 19,
    ACTION_ID_KEYPAD_OK = 20,
    ACTION_ID_KEYPAD_CANCEL = 21,
    ACTION_ID_KEYPAD_SIGN = 22,
    ACTION_ID_KEYPAD_UNIT = 23,
    ACTION_ID_KEYPAD_OPTION1 = 24,
    ACTION_ID_KEYPAD_OPTION2 = 25,
    ACTION_ID_YES = 26,
    ACTION_ID_NO = 27,
    ACTION_ID_OK = 28,
    ACTION_ID_CANCEL = 29,
    ACTION_ID_LATER = 30,
    ACTION_ID_STAND_BY = 31,
    ACTION_ID_SHOW_EVENT_QUEUE = 32,
    ACTION_ID_SHOW_SYS_SETTINGS = 33,
    ACTION_ID_SHOW_SYS_SETTINGS_TRIGGER = 34,
    ACTION_ID_SHOW_SYS_SETTINGS_IO = 35,
    ACTION_ID_SHOW_SYS_SETTINGS_DATE_TIME = 36,
    ACTION_ID_SHOW_SYS_SETTINGS_DISPLAY = 37,
    ACTION_ID_SHOW_SYS_SETTINGS_SERIAL = 38,
    ACTION_ID_SHOW_SYS_SETTINGS_ETHERNET = 39,
    ACTION_ID_SHOW_SYS_SETTINGS_PROTECTIONS = 40,
    ACTION_ID_SHOW_SYS_SETTINGS_AUX_OTP = 41,
    ACTION_ID_SHOW_SYS_SETTINGS_SOUND = 42,
    ACTION_ID_SHOW_SYS_SETTINGS_ENCODER = 43,
    ACTION_ID_SHOW_SYS_INFO = 44,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OCP = 45,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OVP = 46,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OPP = 47,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OTP = 48,
    ACTION_ID_SHOW_CH_SETTINGS_TRIGGER = 49,
    ACTION_ID_SHOW_CH_SETTINGS_LISTS = 50,
    ACTION_ID_SHOW_CH_SETTINGS_ADV_OPTIONS = 51,
    ACTION_ID_SHOW_CH_SETTINGS_ADV_RANGES = 52,
    ACTION_ID_SHOW_CH_SETTINGS_ADV_VIEW = 53,
    ACTION_ID_SHOW_CH_SETTINGS_INFO = 54,
    ACTION_ID_SHOW_CH_SETTINGS_CAL = 55,
    ACTION_ID_EDIT_CALIBRATION_PASSWORD = 56,
    ACTION_ID_CH_SETTINGS_CALIBRATION_START_CALIBRATION = 57,
    ACTION_ID_CH_SETTINGS_CALIBRATION_TOGGLE_ENABLE = 58,
    ACTION_ID_CH_SETTINGS_PROT_CLEAR = 59,
    ACTION_ID_CH_SETTINGS_PROT_TOGGLE_STATE = 60,
    ACTION_ID_CH_SETTINGS_PROT_TOGGLE_TYPE = 61,
    ACTION_ID_CH_SETTINGS_PROT_EDIT_LIMIT = 62,
    ACTION_ID_CH_SETTINGS_PROT_EDIT_LEVEL = 63,
    ACTION_ID_CH_SETTINGS_PROT_EDIT_DELAY = 64,
    ACTION_ID_EDIT_FIELD = 65,
    ACTION_ID_CH_SETTINGS_ADV_REMOTE_TOGGLE_SENSE = 66,
    ACTION_ID_CH_SETTINGS_ADV_REMOTE_TOGGLE_PROGRAMMING = 67,
    ACTION_ID_DATE_TIME_SELECT_DST_RULE = 68,
    ACTION_ID_SHOW_USER_PROFILES = 69,
    ACTION_ID_SHOW_USER_PROFILE_SETTINGS = 70,
    ACTION_ID_PROFILES_TOGGLE_AUTO_RECALL = 71,
    ACTION_ID_PROFILE_TOGGLE_IS_AUTO_RECALL_LOCATION = 72,
    ACTION_ID_PROFILE_RECALL = 73,
    ACTION_ID_PROFILE_SAVE = 74,
    ACTION_ID_PROFILE_DELETE = 75,
    ACTION_ID_PROFILE_EDIT_REMARK = 76,
    ACTION_ID_TOGGLE_CHANNELS_VIEW_MODE = 77,
    ACTION_ID_ETHERNET_TOGGLE = 78,
    ACTION_ID_MQTT_TOGGLE = 79,
    ACTION_ID_ETHERNET_TOGGLE_DHCP = 80,
    ACTION_ID_ETHERNET_EDIT_MAC_ADDRESS = 81,
    ACTION_ID_ETHERNET_EDIT_STATIC_ADDRESS = 82,
    ACTION_ID_ETHERNET_EDIT_IP_ADDRESS = 83,
    ACTION_ID_ETHERNET_EDIT_DNS = 84,
    ACTION_ID_ETHERNET_EDIT_GATEWAY = 85,
    ACTION_ID_ETHERNET_EDIT_SUBNET_MASK = 86,
    ACTION_ID_ETHERNET_EDIT_SCPI_PORT = 87,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_TOGGLE_OUTPUT_PROTECTION_COUPLE = 88,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_TOGGLE_SHUTDOWN_WHEN_PROTECTION_TRIPPED = 89,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_TOGGLE_FORCE_DISABLING_ALL_OUTPUTS_ON_POWER_UP = 90,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_TOGGLE_STATE = 91,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_EDIT_LEVEL = 92,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_EDIT_DELAY = 93,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_CLEAR = 94,
    ACTION_ID_EDIT_SYSTEM_PASSWORD = 95,
    ACTION_ID_SYS_FRONT_PANEL_LOCK = 96,
    ACTION_ID_SYS_FRONT_PANEL_UNLOCK = 97,
    ACTION_ID_SYS_SETTINGS_SOUND_TOGGLE = 98,
    ACTION_ID_SYS_SETTINGS_SOUND_TOGGLE_CLICK = 99,
    ACTION_ID_CH_SETTINGS_ADV_VIEW_EDIT = 100,
    ACTION_ID_SYS_SETTINGS_ENCODER_TOGGLE_CONFIRMATION_MODE = 101,
    ACTION_ID_TURN_DISPLAY_OFF = 102,
    ACTION_ID_CH_SETTINGS_TRIGGER_EDIT_TRIGGER_MODE = 103,
    ACTION_ID_CH_SETTINGS_LISTS_EDIT_LIST_COUNT = 104,
    ACTION_ID_CH_SETTINGS_LISTS_EDIT_ON_LIST_STOP = 105,
    ACTION_ID_CHANNEL_LISTS_PREVIOUS_PAGE = 106,
    ACTION_ID_CHANNEL_LISTS_NEXT_PAGE = 107,
    ACTION_ID_CHANNEL_LISTS_EDIT = 108,
    ACTION_ID_SHOW_CHANNEL_LISTS_INSERT_MENU = 109,
    ACTION_ID_SHOW_CHANNEL_LISTS_DELETE_MENU = 110,
    ACTION_ID_CHANNEL_LISTS_INSERT_ROW_ABOVE = 111,
    ACTION_ID_CHANNEL_LISTS_INSERT_ROW_BELOW = 112,
    ACTION_ID_CHANNEL_LISTS_DELETE_ROW = 113,
    ACTION_ID_CHANNEL_LISTS_CLEAR_COLUMN = 114,
    ACTION_ID_CHANNEL_LISTS_DELETE_ROWS = 115,
    ACTION_ID_CHANNEL_LISTS_DELETE_ALL = 116,
    ACTION_ID_TRIGGER_SELECT_SOURCE = 117,
    ACTION_ID_TRIGGER_EDIT_DELAY = 118,
    ACTION_ID_TRIGGER_TOGGLE_INITIATE_CONTINUOUSLY = 119,
    ACTION_ID_SHOW_STAND_BY_MENU = 120,
    ACTION_ID_RESET = 121,
    ACTION_ID_CH_SETTINGS_ADV_RANGES_SELECT_MODE = 122,
    ACTION_ID_CH_SETTINGS_ADV_RANGES_TOGGLE_AUTO_RANGING = 123,
    ACTION_ID_IO_PIN_TOGGLE_POLARITY = 124,
    ACTION_ID_IO_PIN_SELECT_FUNCTION = 125,
    ACTION_ID_IO_PIN_SELECT_UART_MODE = 126,
    ACTION_ID_IO_PIN_SELECT_UART_BAUD = 127,
    ACTION_ID_IO_PIN_SELECT_UART_PARITY = 128,
    ACTION_ID_IO_PIN_SELECT_UART_DATA_BITS = 129,
    ACTION_ID_IO_PIN_SELECT_UART_STOP_BITS = 130,
    ACTION_ID_NTP_TOGGLE = 131,
    ACTION_ID_NTP_EDIT_SERVER = 132,
    ACTION_ID_SELECT_THEME = 133,
    ACTION_ID_EDIT_ANIMATIONS_DURATION = 134,
    ACTION_ID_RESTART = 135,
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
    ACTION_ID_UNTRACK_ALL = 189,
    ACTION_ID_CH_SETTINGS_COPY = 190,
    ACTION_ID_SHOW_SYS_SETTINGS_ETHERNET_ERROR = 191,
    ACTION_ID_FILE_MANAGER_SELECT_LIST_VIEW = 192,
    ACTION_ID_SHOW_SYS_SETTINGS_RAMP_AND_DELAY = 193,
    ACTION_ID_CHANNEL_TOGGLE_RAMP_STATE = 194,
    ACTION_ID_DLOG_VIEW_SELECT_LEGEND_VIEW_OPTION = 195,
    ACTION_ID_SELECT_CHANNEL_CALIBRATION_VALUE_TYPE = 196,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_NEXT = 197,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_PREVIOUS = 198,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_DELETE = 199,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_SAVE = 200,
    ACTION_ID_CHANNEL_CALIBRATION_CHART_ZOOM = 201,
    ACTION_ID_CH_SETTINGS_CALIBRATION_VIEW_POINTS = 202,
    ACTION_ID_SHOW_SLOT_SETTINGS = 203,
    ACTION_ID_SELECT_USB_MODE = 204,
    ACTION_ID_SELECT_USB_DEVICE_CLASS = 205,
    ACTION_ID_TOGGLE_DISPLAY_TEST_COLOR_INDEX = 206,
    ACTION_ID_SHOW_DISPLAY_TEST_PAGE = 207,
    ACTION_ID_EDIT_NTP_REFRESH_FREQUENCY = 208,
    ACTION_ID_KEYPAD_OPTION3 = 209,
    ACTION_ID_SHOW_LABELS_AND_COLORS = 210,
    ACTION_ID_CHANGE_CHANNEL_LABEL = 211,
    ACTION_ID_SHOW_CHANNEL_COLOR_PICKER = 212,
    ACTION_ID_PICK_COLOR = 213,
    ACTION_ID_KEYPAD_SET_DEFAULT = 214,
    ACTION_ID_PICK_DEFAULT_COLOR = 215,
    ACTION_ID_DLOG_ITEM_TOGGLE = 216,
    ACTION_ID_DLOG_TRIGGER_SELECT_SOURCE = 217,
    ACTION_ID_SELECT_MASS_STORAGE_DEVICE = 218,
    ACTION_ID_MODULE_RESYNC = 219,
    ACTION_ID_SELECT_AC_MAINS = 220,
    ACTION_ID_CH_SETTINGS_OVP_PROT_CLEAR = 221,
    ACTION_ID_CH_SETTINGS_OCP_PROT_CLEAR = 222,
    ACTION_ID_CH_SETTINGS_OPP_PROT_CLEAR = 223,
    ACTION_ID_CH_SETTINGS_OTP_PROT_CLEAR = 224,
    ACTION_ID_DLOG_PERIOD_SELECT_PREDEFINED_VALUE = 225,
    ACTION_ID_DLOG_VIEW_SELECT_BOOKMARKS_TAB = 226,
    ACTION_ID_DLOG_VIEW_SELECT_OPTIONS_TAB = 227,
    ACTION_ID_DLOG_VIEW_SELECT_BOOKMARK = 228,
    ACTION_ID_DLOG_VIEW_ZOOM_IN = 229,
    ACTION_ID_DLOG_VIEW_ZOOM_OUT = 230,
    ACTION_ID_DLOG_VIEW_SELECT_Y_VALUES_TAB = 231,
    ACTION_ID_DLOG_VIEW_SELECT_Y_VALUE = 232,
    ACTION_ID_DLOG_VIEW_TOGGLE_Y_VALUE_VISIBLE = 233,
    ACTION_ID_SCROLL = 234,
    ACTION_ID_SHOW_SYS_SETTINGS_FUNCTION_GENERATOR = 235,
    ACTION_ID_FUNCTION_GENERATOR_SELECT_WAVEFORM = 236,
    ACTION_ID_FUNCTION_GENERATOR_ITEM_TOGGLE_SELECTED = 237,
    ACTION_ID_FUNCTION_GENERATOR_ITEM_TOGGLE_CHECKED = 238,
    ACTION_ID_FUNCTION_GENERATOR_SELECT_CHANNELS = 239,
    ACTION_ID_FUNCTION_GENERATOR_MODE_SELECT_MODE = 240,
    ACTION_ID_SHOW_SYS_SETTINGS_FUNCTION_GENERATOR_SELECT_CHANNEL = 241,
    ACTION_ID_FUNCTION_GENERATOR_TRIGGER = 242,
    ACTION_ID_FUNCTION_GENERATOR_TOGGLE_FREQ = 243,
    ACTION_ID_FUNCTION_GENERATOR_TOGGLE_AMPL = 244,
    ACTION_ID_FUNCTION_GENERATOR_DESELECT_ALL = 245,
    ACTION_ID_TOGGLE_OVERLAY_MINIMIZED = 246,
    ACTION_ID_HIDE_OVERLAY = 247,
    ACTION_ID_SHOW_OVERLAY = 248,
    ACTION_ID_HIDE_OVERLAY_LONG_TOUCH = 249,
    ACTION_ID_FUNCTION_GENERATOR_SHOW_PREVIOUS_PAGE = 250,
    ACTION_ID_TRIGGER_TOGGLE_INITIATE_ALL = 251,
    ACTION_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_IN = 252,
    ACTION_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_OUT = 253,
    ACTION_ID_FUNCTION_GENERATOR_TOGGLE_SELECTED_ITEM = 254,
    ACTION_ID_SHOW_SYS_SETTINGS_SCRIPTING = 255,
    ACTION_ID_SYS_SETTINGS_SCRIPTING_SELECT_AUTO_START_SCRIPT = 256,
    ACTION_ID_SYS_SETTINGS_SCRIPTING_TOGGLE_AUTO_START_CONFIRMATION = 257,
    ACTION_ID_SYS_SETTINGS_SCRIPTING_CLEAR_AUTO_START_SCRIPT = 258,
    ACTION_ID_TOGGLE_SYS_PROHIBIT_OUTPUT_ENABLE_IF_EXTERNAL_VOLTAGE_DETECTED = 259,
    ACTION_ID_SELECT_SLOT_VIEW_LAYOUT = 260,
    ACTION_ID_SELECT_SLOT_VIEW_DISPLAY_MODE = 261,
    ACTION_ID_USER_SWITCH1_CLICKED = 262,
    ACTION_ID_USER_SWITCH2_CLICKED = 263,
    ACTION_ID_USER_SWITCH3_CLICKED = 264,
    ACTION_ID_USER_SWITCH4_CLICKED = 265
};

void action_show_main_page();
void action_edit();
void action_set();
void action_show_previous_page();
void action_discard();
void action_trigger_show_general_settings();
void action_edit_no_focus();
void action_trigger_manually();
void action_trigger_generate_manual();
void action_show_pinout();
void action_change_slot_label();
void action_show_slot_color_picker();
void action_channel_toggle_output();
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
void action_edit_animations_duration();
void action_restart();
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
void action_show_slot_settings();
void action_select_usb_mode();
void action_select_usb_device_class();
void action_toggle_display_test_color_index();
void action_show_display_test_page();
void action_edit_ntp_refresh_frequency();
void action_keypad_option3();
void action_show_labels_and_colors();
void action_change_channel_label();
void action_show_channel_color_picker();
void action_pick_color();
void action_keypad_set_default();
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
void action_show_sys_settings_function_generator();
void action_function_generator_select_waveform();
void action_function_generator_item_toggle_selected();
void action_function_generator_item_toggle_checked();
void action_function_generator_select_channels();
void action_function_generator_mode_select_mode();
void action_show_sys_settings_function_generator_select_channel();
void action_function_generator_trigger();
void action_function_generator_toggle_freq();
void action_function_generator_toggle_ampl();
void action_function_generator_deselect_all();
void action_toggle_overlay_minimized();
void action_hide_overlay();
void action_show_overlay();
void action_hide_overlay_long_touch();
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
void action_select_slot_view_layout();
void action_select_slot_view_display_mode();
void action_user_switch1_clicked();
void action_user_switch2_clicked();
void action_user_switch3_clicked();
void action_user_switch4_clicked();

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
    FONT_ID_IMAGES = 12,
    FONT_ID_MAIN_MENU_IMAGES = 13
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
    STYLE_ID_OPTION_TOGGLE_L_CENTER = 54,
    STYLE_ID_EDIT_VALUE_M_LEFT = 55,
    STYLE_ID_DEFAULT_M = 56,
    STYLE_ID_VALUE_M_LEFT = 57,
    STYLE_ID_BUTTON_S = 58,
    STYLE_ID_MON_VALUE_48_RIGHT = 59,
    STYLE_ID_MON_VALUE_20_LEFT = 60,
    STYLE_ID_TRIGGER_BUTTON_14 = 61,
    STYLE_ID_EDIT_S = 62,
    STYLE_ID_MON_VALUE_14_CENTER = 63,
    STYLE_ID_LABELS_AND_COLORS_SLOT = 64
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
    PAGE_ID_MAIN_MENU = 3,
    PAGE_ID_SLOT_VIEW_CONFIGURATION = 4,
    PAGE_ID_EDIT_MODE_KEYPAD = 5,
    PAGE_ID_YES_NO = 6,
    PAGE_ID_YES_NO_L = 7,
    PAGE_ID_ARE_YOU_SURE_WITH_MESSAGE = 8,
    PAGE_ID_YES_NO_LATER = 9,
    PAGE_ID_YES_NO_FLASH_SLAVE = 10,
    PAGE_ID_YES_NO_AUTO_START = 11,
    PAGE_ID_YES_NO_AUTO_START_SKIPPED = 12,
    PAGE_ID_INFO_RESTART = 13,
    PAGE_ID_TEXT_MESSAGE = 14,
    PAGE_ID_ASYNC_OPERATION_IN_PROGRESS = 15,
    PAGE_ID_PROGRESS = 16,
    PAGE_ID_PROGRESS_WITHOUT_ABORT = 17,
    PAGE_ID_EVENT_QUEUE = 18,
    PAGE_ID_KEYPAD = 19,
    PAGE_ID_NUMERIC_KEYPAD = 20,
    PAGE_ID_SLOT_SETTINGS = 21,
    PAGE_ID_CH_SETTINGS = 22,
    PAGE_ID_CH_SETTINGS_PROT_OVP = 23,
    PAGE_ID_CH_SETTINGS_PROT_OCP = 24,
    PAGE_ID_CH_SETTINGS_PROT_OPP = 25,
    PAGE_ID_CH_SETTINGS_PROT_OTP = 26,
    PAGE_ID_CH_SETTINGS_TRIGGER = 27,
    PAGE_ID_CH_SETTINGS_LISTS = 28,
    PAGE_ID_CH_SETTINGS_LISTS_INSERT_MENU = 29,
    PAGE_ID_CH_SETTINGS_LISTS_FILE_MENU = 30,
    PAGE_ID_CH_SETTINGS_LISTS_DELETE_MENU = 31,
    PAGE_ID_CH_SETTINGS_CALIBRATION = 32,
    PAGE_ID_CH_SETTINGS_CALIBRATION_EDIT = 33,
    PAGE_ID_CH_SETTINGS_CALIBRATION_VIEW = 34,
    PAGE_ID_CH_SETTINGS_ADV_OPTIONS = 35,
    PAGE_ID_CH_SETTINGS_ADV_RANGES = 36,
    PAGE_ID_CH_SETTINGS_ADV_VIEW = 37,
    PAGE_ID_CH_SETTINGS_INFO = 38,
    PAGE_ID_SYS_SETTINGS = 39,
    PAGE_ID_SYS_SETTINGS_TEMPERATURE = 40,
    PAGE_ID_SYS_SETTINGS_PROTECTIONS = 41,
    PAGE_ID_SYS_SETTINGS_TRIGGER = 42,
    PAGE_ID_SYS_SETTINGS_IO = 43,
    PAGE_ID_SYS_SETTINGS_DATE_TIME = 44,
    PAGE_ID_SYS_SETTINGS_ENCODER = 45,
    PAGE_ID_SYS_SETTINGS_USB = 46,
    PAGE_ID_SYS_SETTINGS_ETHERNET = 47,
    PAGE_ID_SYS_SETTINGS_MQTT = 48,
    PAGE_ID_SYS_SETTINGS_ETHERNET_STATIC = 49,
    PAGE_ID_SYS_SETTINGS_DISPLAY = 50,
    PAGE_ID_SYS_SETTINGS_DISPLAY_TEST = 51,
    PAGE_ID_SYS_SETTINGS_SOUND = 52,
    PAGE_ID_SYS_SETTINGS_TRACKING = 53,
    PAGE_ID_SYS_SETTINGS_COUPLING = 54,
    PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY = 55,
    PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR = 56,
    PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR_SELECT_CHANNELS = 57,
    PAGE_ID_SYS_INFO = 58,
    PAGE_ID_SYS_SETTINGS_LABELS_AND_COLORS = 59,
    PAGE_ID_SYS_SETTINGS_SCRIPTING = 60,
    PAGE_ID_USER_PROFILES = 61,
    PAGE_ID_USER_PROFILE_SETTINGS = 62,
    PAGE_ID_USER_PROFILE_0_SETTINGS = 63,
    PAGE_ID_STAND_BY_MENU = 64,
    PAGE_ID_ENTERING_STANDBY = 65,
    PAGE_ID_STANDBY = 66,
    PAGE_ID_SAVING = 67,
    PAGE_ID_SHUTDOWN = 68,
    PAGE_ID_DISPLAY_OFF = 69,
    PAGE_ID_DLOG_VIEW = 70,
    PAGE_ID_DLOG_PARAMS = 71,
    PAGE_ID_IMAGE_VIEW = 72,
    PAGE_ID_PINOUT = 73,
    PAGE_ID_FILE_MANAGER = 74,
    PAGE_ID_FILE_BROWSER = 75,
    PAGE_ID_FILE_MENU = 76,
    PAGE_ID_FOCUS_VALUE_OVERLAY = 77,
    PAGE_ID_COLOR_PICKER = 78,
    PAGE_ID_TEST_TOUCH = 79,
    PAGE_ID_TEST_AGG = 80,
    PAGE_ID_TEST_NEMA_GFX = 81,
    PAGE_ID_DEBUG_INFO = 82,
    PAGE_ID_SLOT_COLUMN_VIEW = 83,
    PAGE_ID_SLOT_ROW_VIEW = 84,
    PAGE_ID_SLOT_MAX_VIEW = 85,
    PAGE_ID_SLOT_ERROR = 86,
    PAGE_ID_SLOT_NOT_INSTALLED = 87,
    PAGE_ID_SLOT_LABELS_AND_COLORS = 88,
    PAGE_ID_SLOT_SETTINGS_MAIN_MENU_COLUMN = 89,
    PAGE_ID_SLOT_SETTINGS_MAIN_MENU_ROW = 90,
    PAGE_ID_OVP_TYPE = 91,
    PAGE_ID_PROFILE_BASIC_INFO = 92,
    PAGE_ID_DLOG_VIEW_DRAWER = 93,
    PAGE_ID_FILE_MANAGER_DETAILS_VIEW = 94,
    PAGE_ID_FILE_MANAGER_SCRIPTS_VIEW = 95,
    PAGE_ID_FILE_MANAGER_SCRIPTS_ALTER_VIEW = 96,
    PAGE_ID_FILE_MANAGER_LARGE_ICONS_VIEW = 97,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_NUM_ON = 98,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VBAR_ON = 99,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_OFF = 100,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_COUPLED_SERIES = 101,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_COUPLED_PARALLEL = 102,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HBAR_ON = 103,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_YT_ON = 104,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_OFF = 105,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_COUPLED_SERIES = 106,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_COUPLED_PARALLEL = 107,
    PAGE_ID_POWER_CHANNEL_SLOT_MAX = 108,
    PAGE_ID_POWER_CHANNEL_SLOT_MAX_BACKUP = 109,
    PAGE_ID_POWER_CHANNEL_VOLTAGE_MONITOR = 110,
    PAGE_ID_POWER_CHANNEL_CURRENT_MONITOR = 111,
    PAGE_ID_POWER_CHANNEL_LABELS_AND_COLORS = 112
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

extern const uint8_t assets[588562];

#elif defined(EEZ_PLATFORM_SIMULATOR)

enum DataEnum {
    DATA_ID_NONE = 0,
    DATA_ID_SLOT_TITLE_DEF = 1,
    DATA_ID_SLOT_TITLE_SETTINGS = 2,
    DATA_ID_SET_PAGE_DIRTY = 3,
    DATA_ID_TRIGGER_STATE = 4,
    DATA_ID_TRIGGER_IS_MANUAL = 5,
    DATA_ID_LABELS_AND_COLORS_PAGE_SLOT_TITLE = 6,
    DATA_ID_SLOT_INFO = 7,
    DATA_ID_CHANNEL_INFO_BRAND = 8,
    DATA_ID_SLOT_SERIAL_INFO = 9,
    DATA_ID_CHANNEL_ON_TIME_TOTAL = 10,
    DATA_ID_CHANNEL_ON_TIME_LAST = 11,
    DATA_ID_SLOT_SHORT_TITLE = 12,
    DATA_ID_SLOT_TITLE_MAX = 13,
    DATA_ID_CHANNELS = 14,
    DATA_ID_CHANNEL_STATUS = 15,
    DATA_ID_CHANNEL_OUTPUT_STATE = 16,
    DATA_ID_CHANNEL_IS_CC = 17,
    DATA_ID_CHANNEL_IS_CV = 18,
    DATA_ID_CHANNEL_U_SET = 19,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_SET = 20,
    DATA_ID_CHANNEL_U_MON = 21,
    DATA_ID_CHANNEL_U_MON_DAC = 22,
    DATA_ID_CHANNEL_U_LIMIT = 23,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_LIMIT = 24,
    DATA_ID_CHANNEL_U_EDIT = 25,
    DATA_ID_CHANNEL_I_SET = 26,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_SET = 27,
    DATA_ID_CHANNEL_I_MON = 28,
    DATA_ID_CHANNEL_I_MON_DAC = 29,
    DATA_ID_CHANNEL_I_LIMIT = 30,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_LIMIT = 31,
    DATA_ID_CHANNEL_I_EDIT = 32,
    DATA_ID_CHANNEL_P_MON = 33,
    DATA_ID_CHANNEL_OTHER_VALUE_MON = 34,
    DATA_ID_CHANNEL_DISPLAY_VALUE1 = 35,
    DATA_ID_CHANNEL_DISPLAY_VALUE2 = 36,
    DATA_ID_CHANNEL_DISPLAY_VALUE3 = 37,
    DATA_ID_OVP = 38,
    DATA_ID_OCP = 39,
    DATA_ID_OPP = 40,
    DATA_ID_OTP_CH = 41,
    DATA_ID_OTP_AUX = 42,
    DATA_ID_ALERT_MESSAGE = 43,
    DATA_ID_ALERT_MESSAGE_2 = 44,
    DATA_ID_ALERT_MESSAGE_3 = 45,
    DATA_ID_EDIT_VALUE = 46,
    DATA_ID_KEYPAD_EDIT_UNIT = 47,
    DATA_ID_EDIT_INFO = 48,
    DATA_ID_EDIT_STEPS = 49,
    DATA_ID_MASTER_INFO = 50,
    DATA_ID_MASTER_TEST_RESULT = 51,
    DATA_ID_FIRMWARE_INFO = 52,
    DATA_ID_KEYPAD_TEXT = 53,
    DATA_ID_KEYPAD_MODE = 54,
    DATA_ID_KEYPAD_OPTION1_TEXT = 55,
    DATA_ID_KEYPAD_OPTION1_ENABLED = 56,
    DATA_ID_KEYPAD_OPTION2_TEXT = 57,
    DATA_ID_KEYPAD_OPTION2_ENABLED = 58,
    DATA_ID_KEYPAD_OPTION3_TEXT = 59,
    DATA_ID_KEYPAD_OPTION3_ENABLED = 60,
    DATA_ID_KEYPAD_SIGN_ENABLED = 61,
    DATA_ID_KEYPAD_DOT_ENABLED = 62,
    DATA_ID_KEYPAD_UNIT_ENABLED = 63,
    DATA_ID_CHANNEL_LABEL = 64,
    DATA_ID_CHANNEL_SHORT_LABEL = 65,
    DATA_ID_CHANNEL_TEMP_STATUS = 66,
    DATA_ID_CHANNEL_TEMP = 67,
    DATA_ID_CHANNEL_CALIBRATION_STATUS = 68,
    DATA_ID_CHANNEL_CALIBRATION_STATE = 69,
    DATA_ID_CHANNEL_CALIBRATION_DATE = 70,
    DATA_ID_CHANNEL_CALIBRATION_REMARK = 71,
    DATA_ID_CHANNEL_PROTECTION_STATUS = 72,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OVP = 73,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OCP = 74,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OPP = 75,
    DATA_ID_CHANNEL_PROTECTION_STATUS_OTP = 76,
    DATA_ID_CHANNEL_PROTECTION_OVP_STATE = 77,
    DATA_ID_CHANNEL_PROTECTION_OVP_TYPE = 78,
    DATA_ID_CHANNEL_PROTECTION_OVP_LEVEL = 79,
    DATA_ID_CHANNEL_PROTECTION_OVP_DELAY = 80,
    DATA_ID_CHANNEL_PROTECTION_OVP_LIMIT = 81,
    DATA_ID_CHANNEL_PROTECTION_OCP_STATE = 82,
    DATA_ID_CHANNEL_PROTECTION_OCP_DELAY = 83,
    DATA_ID_CHANNEL_PROTECTION_OCP_LIMIT = 84,
    DATA_ID_CHANNEL_PROTECTION_OCP_MAX_CURRENT_LIMIT_CAUSE = 85,
    DATA_ID_CHANNEL_PROTECTION_OPP_STATE = 86,
    DATA_ID_CHANNEL_PROTECTION_OPP_LEVEL = 87,
    DATA_ID_CHANNEL_PROTECTION_OPP_DELAY = 88,
    DATA_ID_CHANNEL_PROTECTION_OPP_LIMIT = 89,
    DATA_ID_CHANNEL_PROTECTION_OTP_INSTALLED = 90,
    DATA_ID_CHANNEL_PROTECTION_OTP_STATE = 91,
    DATA_ID_CHANNEL_PROTECTION_OTP_LEVEL = 92,
    DATA_ID_CHANNEL_PROTECTION_OTP_DELAY = 93,
    DATA_ID_EVENT_QUEUE_LAST_EVENT_TYPE = 94,
    DATA_ID_EVENT_QUEUE_EVENTS = 95,
    DATA_ID_EVENT_QUEUE_EVENT_TYPE = 96,
    DATA_ID_EVENT_QUEUE_EVENT_MESSAGE = 97,
    DATA_ID_EVENT_QUEUE_SELECTED_EVENT_MESSAGE = 98,
    DATA_ID_CHANNEL_RSENSE_STATUS = 99,
    DATA_ID_CHANNEL_RPROG_INSTALLED = 100,
    DATA_ID_CHANNEL_RPROG_STATUS = 101,
    DATA_ID_CHANNEL_TRACKING_IS_ENABLED = 102,
    DATA_ID_CHANNEL_TRACKING_IS_ALLOWED = 103,
    DATA_ID_CHANNEL_IS_PAR_SER_COUPLED_OR_TRACKED = 104,
    DATA_ID_COUPLING_TYPE = 105,
    DATA_ID_CHANNEL_COUPLING_IS_SERIES = 106,
    DATA_ID_SYS_ON_TIME_TOTAL = 107,
    DATA_ID_SYS_ON_TIME_LAST = 108,
    DATA_ID_SYS_TEMP_AUX_STATUS = 109,
    DATA_ID_SYS_TEMP_AUX_OTP_STATE = 110,
    DATA_ID_SYS_TEMP_AUX_OTP_LEVEL = 111,
    DATA_ID_SYS_TEMP_AUX_OTP_DELAY = 112,
    DATA_ID_SYS_TEMP_AUX_OTP_IS_TRIPPED = 113,
    DATA_ID_SYS_TEMP_AUX = 114,
    DATA_ID_SYS_INFO_FIRMWARE_VER = 115,
    DATA_ID_SYS_INFO_SERIAL_NO = 116,
    DATA_ID_SYS_INFO_SCPI_VER = 117,
    DATA_ID_SYS_INFO_CPU = 118,
    DATA_ID_SYS_INFO_FAN_STATUS = 119,
    DATA_ID_SYS_INFO_FAN_SPEED = 120,
    DATA_ID_CHANNEL_BOARD_INFO_LABEL = 121,
    DATA_ID_CHANNEL_BOARD_INFO_REVISION = 122,
    DATA_ID_DATE_TIME_DATE = 123,
    DATA_ID_DATE_TIME_YEAR = 124,
    DATA_ID_DATE_TIME_MONTH = 125,
    DATA_ID_DATE_TIME_DAY = 126,
    DATA_ID_DATE_TIME_TIME = 127,
    DATA_ID_DATE_TIME_HOUR = 128,
    DATA_ID_DATE_TIME_MINUTE = 129,
    DATA_ID_DATE_TIME_SECOND = 130,
    DATA_ID_DATE_TIME_TIME_ZONE = 131,
    DATA_ID_DATE_TIME_DST = 132,
    DATA_ID_PROFILES_LIST = 133,
    DATA_ID_PROFILES_AUTO_RECALL_STATUS = 134,
    DATA_ID_PROFILES_AUTO_RECALL_LOCATION = 135,
    DATA_ID_PROFILE_STATUS = 136,
    DATA_ID_PROFILE_LABEL = 137,
    DATA_ID_PROFILE_REMARK = 138,
    DATA_ID_PROFILE_IS_AUTO_RECALL_LOCATION = 139,
    DATA_ID_PROFILE_CHANNEL_U_SET = 140,
    DATA_ID_PROFILE_CHANNEL_I_SET = 141,
    DATA_ID_PROFILE_CHANNEL_OUTPUT_STATE = 142,
    DATA_ID_ETHERNET_INSTALLED = 143,
    DATA_ID_ETHERNET_ENABLED = 144,
    DATA_ID_MQTT_ENABLED = 145,
    DATA_ID_ETHERNET_STATUS = 146,
    DATA_ID_ETHERNET_AND_MQTT_STATUS = 147,
    DATA_ID_MQTT_CONNECTION_STATE = 148,
    DATA_ID_ETHERNET_IP_ADDRESS = 149,
    DATA_ID_ETHERNET_DNS = 150,
    DATA_ID_ETHERNET_GATEWAY = 151,
    DATA_ID_ETHERNET_SUBNET_MASK = 152,
    DATA_ID_ETHERNET_SCPI_PORT = 153,
    DATA_ID_ETHERNET_IS_CONNECTED = 154,
    DATA_ID_ETHERNET_DHCP = 155,
    DATA_ID_ETHERNET_MAC = 156,
    DATA_ID_SYS_OUTPUT_PROTECTION_COUPLED = 157,
    DATA_ID_SYS_SHUTDOWN_WHEN_PROTECTION_TRIPPED = 158,
    DATA_ID_SYS_FORCE_DISABLING_ALL_OUTPUTS_ON_POWER_UP = 159,
    DATA_ID_SYS_PASSWORD_IS_SET = 160,
    DATA_ID_SYS_RL_STATE = 161,
    DATA_ID_SYS_SOUND_IS_ENABLED = 162,
    DATA_ID_SYS_SOUND_IS_CLICK_ENABLED = 163,
    DATA_ID_SYS_SOUND_ENABLED = 164,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_DISPLAY_VALUES = 165,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_DISPLAY_VALUE_LABEL = 166,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_DISPLAY_VALUE = 167,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_SCALE = 168,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_IS_CUSTOM_SCALE = 169,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_RANGE = 170,
    DATA_ID_CHANNEL_DISPLAY_VIEW_SETTINGS_YT_VIEW_RATE = 171,
    DATA_ID_SYS_ENCODER_CONFIRMATION_MODE = 172,
    DATA_ID_SYS_ENCODER_MOVING_UP_SPEED = 173,
    DATA_ID_SYS_ENCODER_MOVING_DOWN_SPEED = 174,
    DATA_ID_SYS_ENCODER_INSTALLED = 175,
    DATA_ID_SYS_DISPLAY_STATE = 176,
    DATA_ID_SYS_DISPLAY_BRIGHTNESS = 177,
    DATA_ID_CHANNEL_TRIGGER_MODE = 178,
    DATA_ID_CHANNEL_TRIGGER_ON_LIST_STOP = 179,
    DATA_ID_CHANNEL_U_TRIGGER_VALUE = 180,
    DATA_ID_CHANNEL_I_TRIGGER_VALUE = 181,
    DATA_ID_CHANNEL_LIST_COUNT = 182,
    DATA_ID_CHANNEL_LISTS = 183,
    DATA_ID_RAMP_AND_DELAY_LIST = 184,
    DATA_ID_CHANNEL_LIST_INDEX = 185,
    DATA_ID_CHANNEL_LIST_DWELL = 186,
    DATA_ID_CHANNEL_LIST_DWELL_ENABLED = 187,
    DATA_ID_CHANNEL_LIST_VOLTAGE = 188,
    DATA_ID_CHANNEL_LIST_VOLTAGE_ENABLED = 189,
    DATA_ID_CHANNEL_LIST_CURRENT = 190,
    DATA_ID_CHANNEL_LIST_CURRENT_ENABLED = 191,
    DATA_ID_CHANNEL_LISTS_PREVIOUS_PAGE_ENABLED = 192,
    DATA_ID_CHANNEL_LISTS_NEXT_PAGE_ENABLED = 193,
    DATA_ID_CHANNEL_LISTS_CURSOR = 194,
    DATA_ID_CHANNEL_LISTS_INSERT_MENU_ENABLED = 195,
    DATA_ID_CHANNEL_LISTS_DELETE_MENU_ENABLED = 196,
    DATA_ID_CHANNEL_LISTS_DELETE_ROW_ENABLED = 197,
    DATA_ID_CHANNEL_LISTS_CLEAR_COLUMN_ENABLED = 198,
    DATA_ID_CHANNEL_LISTS_DELETE_ROWS_ENABLED = 199,
    DATA_ID_CHANNEL_COUPLING_STATE = 200,
    DATA_ID_TRIGGER_SOURCE = 201,
    DATA_ID_DLOG_TRIGGER_SOURCE = 202,
    DATA_ID_TRIGGER_DELAY = 203,
    DATA_ID_TRIGGER_INITIATE_CONTINUOUSLY = 204,
    DATA_ID_TRIGGER_IS_INITIATED = 205,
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
    DATA_ID_CHANNEL_SHORT_TITLE_WITHOUT_TRACKING_ICON = 231,
    DATA_ID_CHANNEL_LONG_TITLE = 232,
    DATA_ID_ANIMATIONS_DURATION = 233,
    DATA_ID_SLOT_TEST_RESULT = 234,
    DATA_ID_SLOT_DEFAULT_VIEW = 235,
    DATA_ID_SLOT1_NON_MAPPED_CHANNEL_INDEX = 236,
    DATA_ID_SLOT2_NON_MAPPED_CHANNEL_INDEX = 237,
    DATA_ID_SLOT3_NON_MAPPED_CHANNEL_INDEX = 238,
    DATA_ID_BATTERY = 239,
    DATA_ID_IO_PIN_STATE = 240,
    DATA_ID_SYS_INFO_SDCARD_STATUS = 241,
    DATA_ID_SYS_INFO_HAS_ERROR = 242,
    DATA_ID_SYS_SETTINGS_HAS_ERROR = 243,
    DATA_ID_SYS_INFO_BATTERY_STATUS = 244,
    DATA_ID_SYS_FAN_MODE = 245,
    DATA_ID_SYS_FAN_SPEED = 246,
    DATA_ID_IS_COUPLING_TYPE_UNCOUPLED = 247,
    DATA_ID_IS_COUPLING_TYPE_PARALLEL = 248,
    DATA_ID_IS_COUPLING_TYPE_COMMON_GND = 249,
    DATA_ID_IS_COUPLING_TYPE_SPLIT_RAILS = 250,
    DATA_ID_IS_TRACKING_ALLOWED = 251,
    DATA_ID_IS_COUPLING_PARALLEL_ALLOWED = 252,
    DATA_ID_IS_COUPLING_SERIES_ALLOWED = 253,
    DATA_ID_CHANNEL_COUPLING_ENABLE_TRACKING_MODE = 254,
    DATA_ID_CHANNEL_ACTIVE_COUPLED_LED = 255,
    DATA_ID_IS_COUPLING_TYPE_SERIES = 256,
    DATA_ID_IS_COUPLED_OR_TRACKED = 257,
    DATA_ID_OVERLAY = 258,
    DATA_ID_CHANNELS_WITH_LIST_COUNTER_VISIBLE = 259,
    DATA_ID_CHANNELS_WITH_RAMP_COUNTER_VISIBLE = 260,
    DATA_ID_DLOG_STATE = 261,
    DATA_ID_DLOG_TOGGLE_STATE = 262,
    DATA_ID_RECORDING = 263,
    DATA_ID_CHANNEL_HISTORY_VALUES = 264,
    DATA_ID_RECORDING_READY = 265,
    DATA_ID_NONDRAG_OVERLAY = 266,
    DATA_ID_DLOG_SINGLE_VALUE_OVERLAY = 267,
    DATA_ID_DLOG_MULTIPLE_VALUES_OVERLAY = 268,
    DATA_ID_DLOG_VISIBLE_VALUES = 269,
    DATA_ID_DLOG_VISIBLE_VALUE_LABEL = 270,
    DATA_ID_DLOG_VISIBLE_VALUE_DIV = 271,
    DATA_ID_DLOG_VISIBLE_VALUE_OFFSET = 272,
    DATA_ID_DLOG_VISIBLE_VALUE_CURSOR = 273,
    DATA_ID_DLOG_CURRENT_TIME = 274,
    DATA_ID_DLOG_FILE_LENGTH = 275,
    DATA_ID_DLOG_X_AXIS_OFFSET = 276,
    DATA_ID_DLOG_X_AXIS_DIV = 277,
    DATA_ID_DLOG_X_AXIS_MAX_VALUE = 278,
    DATA_ID_DLOG_X_AXIS_MAX_VALUE_LABEL = 279,
    DATA_ID_IS_SINGLE_PAGE_ON_STACK = 280,
    DATA_ID_IS_SHOW_LIVE_RECORDING = 281,
    DATA_ID_DLOG_VIEW_STATE = 282,
    DATA_ID_DLOG_PERIOD = 283,
    DATA_ID_DLOG_PERIOD_SPEC = 284,
    DATA_ID_DLOG_DURATION = 285,
    DATA_ID_DLOG_FILE_NAME = 286,
    DATA_ID_CHANNEL_OFF_LABEL = 287,
    DATA_ID_FILE_MANAGER_FILES = 288,
    DATA_ID_FILE_MANAGER_FILE_NAME = 289,
    DATA_ID_FILE_MANAGER_FILE_DATE_TIME = 290,
    DATA_ID_FILE_MANAGER_FILE_SIZE = 291,
    DATA_ID_FILE_MANAGER_FILE_SELECTED = 292,
    DATA_ID_FILE_MANAGER_STATE = 293,
    DATA_ID_FILE_MANAGER_HAS_PARENT = 294,
    DATA_ID_FILE_MANAGER_CURRENT_DIRECTORY = 295,
    DATA_ID_FILE_MANAGER_FILE_TYPE = 296,
    DATA_ID_FILE_MANAGER_OPEN_FILE_ENABLED = 297,
    DATA_ID_FILE_MANAGER_UPLOAD_FILE_ENABLED = 298,
    DATA_ID_FILE_MANAGER_RENAME_FILE_ENABLED = 299,
    DATA_ID_FILE_MANAGER_DELETE_FILE_ENABLED = 300,
    DATA_ID_FILE_MANAGER_OPENED_IMAGE = 301,
    DATA_ID_SCRIPT_INFO = 302,
    DATA_ID_SCRIPT_IS_STARTED = 303,
    DATA_ID_KEYPAD_OK_ENABLED = 304,
    DATA_ID_ETHERNET_HOST_NAME = 305,
    DATA_ID_MQTT_HOST = 306,
    DATA_ID_MQTT_PORT = 307,
    DATA_ID_MQTT_USERNAME = 308,
    DATA_ID_MQTT_PASSWORD = 309,
    DATA_ID_MQTT_PERIOD = 310,
    DATA_ID_DLOG_VIEW_SHOW_LABELS = 311,
    DATA_ID_IS_ANY_COUPLING_ALLOWED = 312,
    DATA_ID_IS_COUPLING_SPLIT_RAILS_ALLOWED = 313,
    DATA_ID_LIST_COUNTER_LABEL = 314,
    DATA_ID_RAMP_COUNTER_LABEL = 315,
    DATA_ID_CHANNEL_FIRMWARE_VERSION = 316,
    DATA_ID_FILE_MANAGER_BROWSER_TITLE = 317,
    DATA_ID_CHANNEL_HAS_ERROR_SETTINGS = 318,
    DATA_ID_FILE_MANAGER_BROWSER_IS_SAVE_DIALOG = 319,
    DATA_ID_FILE_MANAGER_STORAGE_INFO = 320,
    DATA_ID_FILE_MANAGER_STORAGE_ALARM = 321,
    DATA_ID_EVENT_QUEUE_IS_LONG_MESSAGE_TEXT = 322,
    DATA_ID_EVENT_QUEUE_EVENT_LONG_MESSAGE_OVERLAY = 323,
    DATA_ID_EVENT_QUEUE_EVENT_IS_SELECTED = 324,
    DATA_ID_DATE_TIME_FORMAT = 325,
    DATA_ID_DATE_TIME_FORMAT_IS_DMY = 326,
    DATA_ID_DATE_TIME_FORMAT_IS_24H = 327,
    DATA_ID_DATE_TIME_AM_PM = 328,
    DATA_ID_IS_MULTI_TRACKING = 329,
    DATA_ID_CHANNEL_COPY_AVAILABLE = 330,
    DATA_ID_CHANNEL_RSENSE_INSTALLED = 331,
    DATA_ID_FILE_MANAGER_SORT_FILES_OPTION = 332,
    DATA_ID_CHANNEL_INFO_SERIAL = 333,
    DATA_ID_FILE_MANAGER_LIST_VIEW = 334,
    DATA_ID_FILE_MANAGER_IS_LIST_VIEW_OPTION_AVAILABLE = 335,
    DATA_ID_FILE_MANAGER_FILE_ICON = 336,
    DATA_ID_FILE_MANAGER_LAYOUT = 337,
    DATA_ID_FILE_MANAGER_FILE_DESCRIPTION = 338,
    DATA_ID_CAN_SHOW_PREVIOUS_PAGE = 339,
    DATA_ID_FILE_MANAGER_FILE_HAS_DESCRIPTION = 340,
    DATA_ID_FILE_MANAGER_IMAGE_OPEN_STATE = 341,
    DATA_ID_FILE_MANAGER_IMAGE_OPEN_PROGRESS = 342,
    DATA_ID_ALERT_MESSAGE_IS_SET = 343,
    DATA_ID_ASYNC_PROGRESS = 344,
    DATA_ID_IO_PIN_FUNCTION = 345,
    DATA_ID_IO_PIN_PWM_FREQUENCY = 346,
    DATA_ID_IO_PIN_PWM_DUTY = 347,
    DATA_ID_IO_PIN_IS_UART_ENABLED = 348,
    DATA_ID_CHANNEL_VOLTAGE_RAMP_DURATION = 349,
    DATA_ID_CHANNEL_CURRENT_RAMP_DURATION = 350,
    DATA_ID_CHANNEL_OUTPUT_DELAY = 351,
    DATA_ID_CHANNEL_RAMP_STATE = 352,
    DATA_ID_MQTT_IN_ERROR = 353,
    DATA_ID_DLOG_VIEW_LEGEND_VIEW_OPTION = 354,
    DATA_ID_CALIBRATION_POINT_MEASURED_VALUE = 355,
    DATA_ID_CALIBRATION_POINT_SET_VALUE = 356,
    DATA_ID_CHANNEL_CALIBRATION_VALUE_TYPE = 357,
    DATA_ID_CHANNEL_CALIBRATION_VALUE_IS_VOLTAGE = 358,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_MOVE_TO_PREVIOUS = 359,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_MOVE_TO_NEXT = 360,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_DELETE = 361,
    DATA_ID_CHANNEL_CALIBRATION_POINT_INFO = 362,
    DATA_ID_CHANNEL_CALIBRATION_CHART = 363,
    DATA_ID_CHANNEL_CALIBRATION_POINT_CAN_SAVE = 364,
    DATA_ID_CHANNEL_CALIBRATION_CHART_ZOOM = 365,
    DATA_ID_SLOTS = 366,
    DATA_ID_SLOT_INDEX = 367,
    DATA_ID_SLOT_ERROR_MESSAGE = 368,
    DATA_ID_USB_MODE = 369,
    DATA_ID_USB_CURRENT_MODE = 370,
    DATA_ID_USB_DEVICE_CLASS = 371,
    DATA_ID_USB_KEYBOARD_STATE = 372,
    DATA_ID_DISPLAY_TEST_COLOR_INDEX = 373,
    DATA_ID_CHANNEL_HAS_ADVANCED_OPTIONS = 374,
    DATA_ID_CHANNEL_HAS_FIRMWARE_UPDATE = 375,
    DATA_ID_CHANNEL_CALIBRATION_VALUE_TYPE_IS_SELECTABLE = 376,
    DATA_ID_SLOT_IS_ENABLED = 377,
    DATA_ID_SLOT_IS_DCPSUPPLY_MODULE = 378,
    DATA_ID_USER_SWITCH_ACTION = 379,
    DATA_ID_NTP_REFRESH_FREQUENCY = 380,
    DATA_ID_CHANNEL_CALIBRATION_IS_POWER_CHANNEL = 381,
    DATA_ID_HAS_CUSTOM_BITMAP = 382,
    DATA_ID_CUSTOM_BITMAP = 383,
    DATA_ID_SLOT_INFO_WITH_FW_VER = 384,
    DATA_ID_MASTER_INFO_WITH_FW_VER = 385,
    DATA_ID_SLOT1_LABELS_AND_COLORS_VIEW = 386,
    DATA_ID_SLOT2_LABELS_AND_COLORS_VIEW = 387,
    DATA_ID_SLOT3_LABELS_AND_COLORS_VIEW = 388,
    DATA_ID_COLORS = 389,
    DATA_ID_KEYPAD_CAN_SET_DEFAULT = 390,
    DATA_ID_LABELS_AND_COLORS_PAGE_CHANNEL_TITLE = 391,
    DATA_ID_LABELS_AND_COLORS_IS_COLOR_MODIFIED = 392,
    DATA_ID_DLOG_ITEMS = 393,
    DATA_ID_DLOG_ITEMS_NUM_SELECTED = 394,
    DATA_ID_DLOG_ITEM_IS_CHECKED = 395,
    DATA_ID_DLOG_ITEM_CHANNEL = 396,
    DATA_ID_DLOG_ITEM_LABEL = 397,
    DATA_ID_DLOG_START_ENABLED = 398,
    DATA_ID_HAS_MULTIPLE_DISK_DRIVES = 399,
    DATA_ID_SELECTED_MASS_STORAGE_DEVICE = 400,
    DATA_ID_FILE_MANAGER_IS_SORT_FILES_OPTION_AVAILABLE = 401,
    DATA_ID_DLOG_PREVIEW_OVERLAY = 402,
    DATA_ID_DLOG_ITEM_IS_AVAILABLE = 403,
    DATA_ID_MODULE_IS_RESYNC_SUPPORTED = 404,
    DATA_ID_CHANNEL_IS_CALIBRATION_VALUE_SOURCE = 405,
    DATA_ID_CALIBRATION_POINT_CAN_EDIT_SET_VALUE = 406,
    DATA_ID_CALIBRATION_POINT_LIVE_MEASURED_VALUE = 407,
    DATA_ID_AC_MAINS = 408,
    DATA_ID_SLOT_IS_2CH_VIEW = 409,
    DATA_ID_COLOR_IS_SELECTED = 410,
    DATA_ID_MASTER_ERROR_MESSAGE = 411,
    DATA_ID_DLOG_PERIOD_HAS_PREDEFINED_VALUES = 412,
    DATA_ID_DLOG_VIEW_SELECTED_TAB = 413,
    DATA_ID_DLOG_BOOKMARKS = 414,
    DATA_ID_DLOG_BOOKMARK_X_VALUE = 415,
    DATA_ID_DLOG_BOOKMARK_TEXT = 416,
    DATA_ID_DLOG_BOOKMARK_IS_SELECTED = 417,
    DATA_ID_DLOG_VIEW_IS_DRAWER_OPEN = 418,
    DATA_ID_DLOG_VIEW_IS_ZOOM_IN_ENABLED = 419,
    DATA_ID_DLOG_VIEW_IS_ZOOM_OUT_ENABLED = 420,
    DATA_ID_DLOG_Y_VALUES = 421,
    DATA_ID_DLOG_Y_VALUE_LABEL = 422,
    DATA_ID_DLOG_Y_VALUE_IS_CHECKED = 423,
    DATA_ID_DLOG_Y_VALUE_IS_SELECTED = 424,
    DATA_ID_DLOG_Y_VALUE_IS_ENABLED = 425,
    DATA_ID_DLOG_Y_VALUE_OFFSET = 426,
    DATA_ID_DLOG_Y_VALUE_DIV = 427,
    DATA_ID_DLOG_Y_VALUE_CURSOR = 428,
    DATA_ID_FUNCTION_GENERATOR_CHANNELS = 429,
    DATA_ID_FUNCTION_GENERATOR_ANY_CHANNEL_SELECTED = 430,
    DATA_ID_FUNCTION_GENERATOR_CHANNEL = 431,
    DATA_ID_FUNCTION_GENERATOR_ITEM_LABEL = 432,
    DATA_ID_FUNCTION_GENERATOR_SELECTED_ITEM_LABEL = 433,
    DATA_ID_FUNCTION_GENERATOR_ITEM_IS_CHECKED = 434,
    DATA_ID_FUNCTION_GENERATOR_IS_MAX_SELECTED = 435,
    DATA_ID_FUNCTION_GENERATOR_NUM_SELECTED = 436,
    DATA_ID_FUNCTION_GENERATOR_ITEM_IS_SELECTED = 437,
    DATA_ID_FUNCTION_GENERATOR_WAVEFORM = 438,
    DATA_ID_FUNCTION_GENERATOR_WAVEFORM_LABEL = 439,
    DATA_ID_FUNCTION_GENERATOR_FREQUENCY = 440,
    DATA_ID_FUNCTION_GENERATOR_MODE = 441,
    DATA_ID_FUNCTION_GENERATOR_PHASE_SHIFT = 442,
    DATA_ID_FUNCTION_GENERATOR_AMPLITUDE = 443,
    DATA_ID_FUNCTION_GENERATOR_OFFSET = 444,
    DATA_ID_FUNCTION_GENERATOR_DUTY_CYCLE = 445,
    DATA_ID_FUNCTION_GENERATOR_CANVAS = 446,
    DATA_ID_FUNCTION_GENERATOR_HAS_MODE_SELECT = 447,
    DATA_ID_FUNCTION_GENERATOR_HAS_AMPLITUDE_AND_OFFSET = 448,
    DATA_ID_FUNCTION_GENERATOR_HAS_DUTY_CYCLE = 449,
    DATA_ID_FUNCTION_GENERATOR_IS_FREQ = 450,
    DATA_ID_FUNCTION_GENERATOR_IS_AMPL = 451,
    DATA_ID_FUNCTION_GENERATOR_IS_DC = 452,
    DATA_ID_FUNCTION_GENERATOR_ANY_SELECTED = 453,
    DATA_ID_OVERLAY_MINIMIZED = 454,
    DATA_ID_OVERLAY_HIDDEN = 455,
    DATA_ID_NEXT_CHANNEL_IN_MAX_VIEW_BUTTON_ENABLED = 456,
    DATA_ID_PREV_CHANNEL_IN_MAX_VIEW_BUTTON_ENABLED = 457,
    DATA_ID_IS_TOGGLE_CHANNELS_VIEW_MODE_ENABLED = 458,
    DATA_ID_DLOG_HAS_BOOKMARK = 459,
    DATA_ID_FUNCTION_GENERATOR_IS_ANY_CHANNEL_ACTIVE = 460,
    DATA_ID_TRIGGER_INITIATE_ALL = 461,
    DATA_ID_CHANNEL_OCP_TRIP_LEVEL_INFO = 462,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD = 463,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_OVERLAY = 464,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_OUT_ENABLED = 465,
    DATA_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_IN_ENABLED = 466,
    DATA_ID_SYS_SETTINGS_SCRIPTING_AUTO_START_SCRIPT = 467,
    DATA_ID_SYS_SETTINGS_SCRIPTING_AUTO_START_CONFIRMATION = 468,
    DATA_ID_SYS_SETTINGS_SCRIPTING_AUTO_START_SCRIPT_ENABLED = 469,
    DATA_ID_SYS_PROHIBIT_OUTPUT_ENABLE_IF_EXTERNAL_VOLTAGE_DETECTED = 470,
    DATA_ID_TEST_AGG_CANVAS = 471,
    DATA_ID_TEST_TOUCH_CANVAS = 472,
    DATA_ID_TEST_NEMA_GFX_CANVAS = 473,
    DATA_ID_DEBUG_INFO = 474,
    DATA_ID_POWER_CHANNEL_OFF_STATUS = 475,
    DATA_ID_CHANNEL_REFRESH_RATE = 476,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_MIN = 477,
    DATA_ID_CHANNEL_DISPLAY_VALUE1_MAX = 478,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_MIN = 479,
    DATA_ID_CHANNEL_DISPLAY_VALUE2_MAX = 480,
    DATA_ID_SLOT_VIEW_CONFIGURATION_LAYOUT = 481,
    DATA_ID_SLOT_VIEW_CONFIGURATION_DISPLAY_MODE = 482,
    DATA_ID_SLOT_LIST_CHANNEL_INDEX = 483,
    DATA_ID_SLOTS_SCROLLBAR_STATE = 484,
    DATA_ID_SLOT_VIEW_HIDE_ERROR_SLOTS = 485,
    DATA_ID_SLOT_VIEW_HIDE_NOTIFICATIONS_BAR = 486,
    DATA_ID_SETTINGS_SLOTS_SCROLLBAR_STATE = 487,
    DATA_ID_FRONT_PANEL_SLOT1_VIEW = 488,
    DATA_ID_SIMULATOR_LOAD_STATE = 489,
    DATA_ID_SIMULATOR_LOAD_STATE2 = 490,
    DATA_ID_SIMULATOR_LOAD = 491,
    DATA_ID_SIMULATOR_LOAD2 = 492,
    DATA_ID_MAIN_APP_VIEW = 493,
    DATA_ID_FRONT_PANEL_SLOT2_VIEW = 494,
    DATA_ID_FRONT_PANEL_SLOT3_VIEW = 495,
    DATA_ID_FRONT_PANEL_SLOT1_SIZE = 496,
    DATA_ID_FRONT_PANEL_SLOT2_SIZE = 497,
    DATA_ID_FRONT_PANEL_SLOT4_SIZE = 498,
    DATA_ID_FRONT_PANEL_SLOT4_VIEW = 499,
    DATA_ID_FRONT_PANEL_SLOT5_VIEW = 500
};

void data_none(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_title_def(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_title_settings(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_set_page_dirty(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_trigger_is_manual(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_labels_and_colors_page_slot_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_info_brand(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_serial_info(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_on_time_total(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_on_time_last(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_short_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_title_max(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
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
void data_channel_short_title_without_tracking_icon(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_long_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_animations_duration(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_test_result(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_default_view(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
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
void data_slot_error_message(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_current_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_device_class(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_usb_keyboard_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_display_test_color_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_has_advanced_options(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_has_firmware_update(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_channel_calibration_value_type_is_selectable(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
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
void data_labels_and_colors_page_channel_title(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_labels_and_colors_is_color_modified(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_items(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_items_num_selected(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_item_is_checked(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_item_channel(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_dlog_item_label(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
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
void data_slot_view_configuration_layout(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_view_configuration_display_mode(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_list_channel_index(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slots_scrollbar_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_view_hide_error_slots(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_slot_view_hide_notifications_bar(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
void data_settings_slots_scrollbar_state(DataOperationEnum operation, const WidgetCursor &cursor, Value &value);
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

typedef void (*DataOperationsFunction)(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value);

extern DataOperationsFunction g_dataOperationsFunctions[];

enum ActionsEnum {
    ACTION_ID_NONE = 0,
    ACTION_ID_SHOW_MAIN_PAGE = 1,
    ACTION_ID_EDIT = 2,
    ACTION_ID_SET = 3,
    ACTION_ID_SHOW_PREVIOUS_PAGE = 4,
    ACTION_ID_DISCARD = 5,
    ACTION_ID_TRIGGER_SHOW_GENERAL_SETTINGS = 6,
    ACTION_ID_EDIT_NO_FOCUS = 7,
    ACTION_ID_TRIGGER_MANUALLY = 8,
    ACTION_ID_TRIGGER_GENERATE_MANUAL = 9,
    ACTION_ID_SHOW_PINOUT = 10,
    ACTION_ID_CHANGE_SLOT_LABEL = 11,
    ACTION_ID_SHOW_SLOT_COLOR_PICKER = 12,
    ACTION_ID_CHANNEL_TOGGLE_OUTPUT = 13,
    ACTION_ID_EXIT_EDIT_MODE = 14,
    ACTION_ID_KEYPAD_KEY = 15,
    ACTION_ID_KEYPAD_SPACE = 16,
    ACTION_ID_KEYPAD_BACK = 17,
    ACTION_ID_KEYPAD_CLEAR = 18,
    ACTION_ID_TOGGLE_KEYPAD_MODE = 19,
    ACTION_ID_KEYPAD_OK = 20,
    ACTION_ID_KEYPAD_CANCEL = 21,
    ACTION_ID_KEYPAD_SIGN = 22,
    ACTION_ID_KEYPAD_UNIT = 23,
    ACTION_ID_KEYPAD_OPTION1 = 24,
    ACTION_ID_KEYPAD_OPTION2 = 25,
    ACTION_ID_YES = 26,
    ACTION_ID_NO = 27,
    ACTION_ID_OK = 28,
    ACTION_ID_CANCEL = 29,
    ACTION_ID_LATER = 30,
    ACTION_ID_STAND_BY = 31,
    ACTION_ID_SHOW_EVENT_QUEUE = 32,
    ACTION_ID_SHOW_SYS_SETTINGS = 33,
    ACTION_ID_SHOW_SYS_SETTINGS_TRIGGER = 34,
    ACTION_ID_SHOW_SYS_SETTINGS_IO = 35,
    ACTION_ID_SHOW_SYS_SETTINGS_DATE_TIME = 36,
    ACTION_ID_SHOW_SYS_SETTINGS_DISPLAY = 37,
    ACTION_ID_SHOW_SYS_SETTINGS_SERIAL = 38,
    ACTION_ID_SHOW_SYS_SETTINGS_ETHERNET = 39,
    ACTION_ID_SHOW_SYS_SETTINGS_PROTECTIONS = 40,
    ACTION_ID_SHOW_SYS_SETTINGS_AUX_OTP = 41,
    ACTION_ID_SHOW_SYS_SETTINGS_SOUND = 42,
    ACTION_ID_SHOW_SYS_SETTINGS_ENCODER = 43,
    ACTION_ID_SHOW_SYS_INFO = 44,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OCP = 45,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OVP = 46,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OPP = 47,
    ACTION_ID_SHOW_CH_SETTINGS_PROT_OTP = 48,
    ACTION_ID_SHOW_CH_SETTINGS_TRIGGER = 49,
    ACTION_ID_SHOW_CH_SETTINGS_LISTS = 50,
    ACTION_ID_SHOW_CH_SETTINGS_ADV_OPTIONS = 51,
    ACTION_ID_SHOW_CH_SETTINGS_ADV_RANGES = 52,
    ACTION_ID_SHOW_CH_SETTINGS_ADV_VIEW = 53,
    ACTION_ID_SHOW_CH_SETTINGS_INFO = 54,
    ACTION_ID_SHOW_CH_SETTINGS_CAL = 55,
    ACTION_ID_EDIT_CALIBRATION_PASSWORD = 56,
    ACTION_ID_CH_SETTINGS_CALIBRATION_START_CALIBRATION = 57,
    ACTION_ID_CH_SETTINGS_CALIBRATION_TOGGLE_ENABLE = 58,
    ACTION_ID_CH_SETTINGS_PROT_CLEAR = 59,
    ACTION_ID_CH_SETTINGS_PROT_TOGGLE_STATE = 60,
    ACTION_ID_CH_SETTINGS_PROT_TOGGLE_TYPE = 61,
    ACTION_ID_CH_SETTINGS_PROT_EDIT_LIMIT = 62,
    ACTION_ID_CH_SETTINGS_PROT_EDIT_LEVEL = 63,
    ACTION_ID_CH_SETTINGS_PROT_EDIT_DELAY = 64,
    ACTION_ID_EDIT_FIELD = 65,
    ACTION_ID_CH_SETTINGS_ADV_REMOTE_TOGGLE_SENSE = 66,
    ACTION_ID_CH_SETTINGS_ADV_REMOTE_TOGGLE_PROGRAMMING = 67,
    ACTION_ID_DATE_TIME_SELECT_DST_RULE = 68,
    ACTION_ID_SHOW_USER_PROFILES = 69,
    ACTION_ID_SHOW_USER_PROFILE_SETTINGS = 70,
    ACTION_ID_PROFILES_TOGGLE_AUTO_RECALL = 71,
    ACTION_ID_PROFILE_TOGGLE_IS_AUTO_RECALL_LOCATION = 72,
    ACTION_ID_PROFILE_RECALL = 73,
    ACTION_ID_PROFILE_SAVE = 74,
    ACTION_ID_PROFILE_DELETE = 75,
    ACTION_ID_PROFILE_EDIT_REMARK = 76,
    ACTION_ID_TOGGLE_CHANNELS_VIEW_MODE = 77,
    ACTION_ID_ETHERNET_TOGGLE = 78,
    ACTION_ID_MQTT_TOGGLE = 79,
    ACTION_ID_ETHERNET_TOGGLE_DHCP = 80,
    ACTION_ID_ETHERNET_EDIT_MAC_ADDRESS = 81,
    ACTION_ID_ETHERNET_EDIT_STATIC_ADDRESS = 82,
    ACTION_ID_ETHERNET_EDIT_IP_ADDRESS = 83,
    ACTION_ID_ETHERNET_EDIT_DNS = 84,
    ACTION_ID_ETHERNET_EDIT_GATEWAY = 85,
    ACTION_ID_ETHERNET_EDIT_SUBNET_MASK = 86,
    ACTION_ID_ETHERNET_EDIT_SCPI_PORT = 87,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_TOGGLE_OUTPUT_PROTECTION_COUPLE = 88,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_TOGGLE_SHUTDOWN_WHEN_PROTECTION_TRIPPED = 89,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_TOGGLE_FORCE_DISABLING_ALL_OUTPUTS_ON_POWER_UP = 90,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_TOGGLE_STATE = 91,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_EDIT_LEVEL = 92,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_EDIT_DELAY = 93,
    ACTION_ID_SYS_SETTINGS_PROTECTIONS_AUX_OTP_CLEAR = 94,
    ACTION_ID_EDIT_SYSTEM_PASSWORD = 95,
    ACTION_ID_SYS_FRONT_PANEL_LOCK = 96,
    ACTION_ID_SYS_FRONT_PANEL_UNLOCK = 97,
    ACTION_ID_SYS_SETTINGS_SOUND_TOGGLE = 98,
    ACTION_ID_SYS_SETTINGS_SOUND_TOGGLE_CLICK = 99,
    ACTION_ID_CH_SETTINGS_ADV_VIEW_EDIT = 100,
    ACTION_ID_SYS_SETTINGS_ENCODER_TOGGLE_CONFIRMATION_MODE = 101,
    ACTION_ID_TURN_DISPLAY_OFF = 102,
    ACTION_ID_CH_SETTINGS_TRIGGER_EDIT_TRIGGER_MODE = 103,
    ACTION_ID_CH_SETTINGS_LISTS_EDIT_LIST_COUNT = 104,
    ACTION_ID_CH_SETTINGS_LISTS_EDIT_ON_LIST_STOP = 105,
    ACTION_ID_CHANNEL_LISTS_PREVIOUS_PAGE = 106,
    ACTION_ID_CHANNEL_LISTS_NEXT_PAGE = 107,
    ACTION_ID_CHANNEL_LISTS_EDIT = 108,
    ACTION_ID_SHOW_CHANNEL_LISTS_INSERT_MENU = 109,
    ACTION_ID_SHOW_CHANNEL_LISTS_DELETE_MENU = 110,
    ACTION_ID_CHANNEL_LISTS_INSERT_ROW_ABOVE = 111,
    ACTION_ID_CHANNEL_LISTS_INSERT_ROW_BELOW = 112,
    ACTION_ID_CHANNEL_LISTS_DELETE_ROW = 113,
    ACTION_ID_CHANNEL_LISTS_CLEAR_COLUMN = 114,
    ACTION_ID_CHANNEL_LISTS_DELETE_ROWS = 115,
    ACTION_ID_CHANNEL_LISTS_DELETE_ALL = 116,
    ACTION_ID_TRIGGER_SELECT_SOURCE = 117,
    ACTION_ID_TRIGGER_EDIT_DELAY = 118,
    ACTION_ID_TRIGGER_TOGGLE_INITIATE_CONTINUOUSLY = 119,
    ACTION_ID_SHOW_STAND_BY_MENU = 120,
    ACTION_ID_RESET = 121,
    ACTION_ID_CH_SETTINGS_ADV_RANGES_SELECT_MODE = 122,
    ACTION_ID_CH_SETTINGS_ADV_RANGES_TOGGLE_AUTO_RANGING = 123,
    ACTION_ID_IO_PIN_TOGGLE_POLARITY = 124,
    ACTION_ID_IO_PIN_SELECT_FUNCTION = 125,
    ACTION_ID_IO_PIN_SELECT_UART_MODE = 126,
    ACTION_ID_IO_PIN_SELECT_UART_BAUD = 127,
    ACTION_ID_IO_PIN_SELECT_UART_PARITY = 128,
    ACTION_ID_IO_PIN_SELECT_UART_DATA_BITS = 129,
    ACTION_ID_IO_PIN_SELECT_UART_STOP_BITS = 130,
    ACTION_ID_NTP_TOGGLE = 131,
    ACTION_ID_NTP_EDIT_SERVER = 132,
    ACTION_ID_SELECT_THEME = 133,
    ACTION_ID_EDIT_ANIMATIONS_DURATION = 134,
    ACTION_ID_RESTART = 135,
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
    ACTION_ID_UNTRACK_ALL = 189,
    ACTION_ID_CH_SETTINGS_COPY = 190,
    ACTION_ID_SHOW_SYS_SETTINGS_ETHERNET_ERROR = 191,
    ACTION_ID_FILE_MANAGER_SELECT_LIST_VIEW = 192,
    ACTION_ID_SHOW_SYS_SETTINGS_RAMP_AND_DELAY = 193,
    ACTION_ID_CHANNEL_TOGGLE_RAMP_STATE = 194,
    ACTION_ID_DLOG_VIEW_SELECT_LEGEND_VIEW_OPTION = 195,
    ACTION_ID_SELECT_CHANNEL_CALIBRATION_VALUE_TYPE = 196,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_NEXT = 197,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_PREVIOUS = 198,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_DELETE = 199,
    ACTION_ID_CHANNEL_CALIBRATION_POINT_SAVE = 200,
    ACTION_ID_CHANNEL_CALIBRATION_CHART_ZOOM = 201,
    ACTION_ID_CH_SETTINGS_CALIBRATION_VIEW_POINTS = 202,
    ACTION_ID_SHOW_SLOT_SETTINGS = 203,
    ACTION_ID_SELECT_USB_MODE = 204,
    ACTION_ID_SELECT_USB_DEVICE_CLASS = 205,
    ACTION_ID_TOGGLE_DISPLAY_TEST_COLOR_INDEX = 206,
    ACTION_ID_SHOW_DISPLAY_TEST_PAGE = 207,
    ACTION_ID_EDIT_NTP_REFRESH_FREQUENCY = 208,
    ACTION_ID_KEYPAD_OPTION3 = 209,
    ACTION_ID_SHOW_LABELS_AND_COLORS = 210,
    ACTION_ID_CHANGE_CHANNEL_LABEL = 211,
    ACTION_ID_SHOW_CHANNEL_COLOR_PICKER = 212,
    ACTION_ID_PICK_COLOR = 213,
    ACTION_ID_KEYPAD_SET_DEFAULT = 214,
    ACTION_ID_PICK_DEFAULT_COLOR = 215,
    ACTION_ID_DLOG_ITEM_TOGGLE = 216,
    ACTION_ID_DLOG_TRIGGER_SELECT_SOURCE = 217,
    ACTION_ID_SELECT_MASS_STORAGE_DEVICE = 218,
    ACTION_ID_MODULE_RESYNC = 219,
    ACTION_ID_SELECT_AC_MAINS = 220,
    ACTION_ID_CH_SETTINGS_OVP_PROT_CLEAR = 221,
    ACTION_ID_CH_SETTINGS_OCP_PROT_CLEAR = 222,
    ACTION_ID_CH_SETTINGS_OPP_PROT_CLEAR = 223,
    ACTION_ID_CH_SETTINGS_OTP_PROT_CLEAR = 224,
    ACTION_ID_DLOG_PERIOD_SELECT_PREDEFINED_VALUE = 225,
    ACTION_ID_DLOG_VIEW_SELECT_BOOKMARKS_TAB = 226,
    ACTION_ID_DLOG_VIEW_SELECT_OPTIONS_TAB = 227,
    ACTION_ID_DLOG_VIEW_SELECT_BOOKMARK = 228,
    ACTION_ID_DLOG_VIEW_ZOOM_IN = 229,
    ACTION_ID_DLOG_VIEW_ZOOM_OUT = 230,
    ACTION_ID_DLOG_VIEW_SELECT_Y_VALUES_TAB = 231,
    ACTION_ID_DLOG_VIEW_SELECT_Y_VALUE = 232,
    ACTION_ID_DLOG_VIEW_TOGGLE_Y_VALUE_VISIBLE = 233,
    ACTION_ID_SCROLL = 234,
    ACTION_ID_SHOW_SYS_SETTINGS_FUNCTION_GENERATOR = 235,
    ACTION_ID_FUNCTION_GENERATOR_SELECT_WAVEFORM = 236,
    ACTION_ID_FUNCTION_GENERATOR_ITEM_TOGGLE_SELECTED = 237,
    ACTION_ID_FUNCTION_GENERATOR_ITEM_TOGGLE_CHECKED = 238,
    ACTION_ID_FUNCTION_GENERATOR_SELECT_CHANNELS = 239,
    ACTION_ID_FUNCTION_GENERATOR_MODE_SELECT_MODE = 240,
    ACTION_ID_SHOW_SYS_SETTINGS_FUNCTION_GENERATOR_SELECT_CHANNEL = 241,
    ACTION_ID_FUNCTION_GENERATOR_TRIGGER = 242,
    ACTION_ID_FUNCTION_GENERATOR_TOGGLE_FREQ = 243,
    ACTION_ID_FUNCTION_GENERATOR_TOGGLE_AMPL = 244,
    ACTION_ID_FUNCTION_GENERATOR_DESELECT_ALL = 245,
    ACTION_ID_TOGGLE_OVERLAY_MINIMIZED = 246,
    ACTION_ID_HIDE_OVERLAY = 247,
    ACTION_ID_SHOW_OVERLAY = 248,
    ACTION_ID_HIDE_OVERLAY_LONG_TOUCH = 249,
    ACTION_ID_FUNCTION_GENERATOR_SHOW_PREVIOUS_PAGE = 250,
    ACTION_ID_TRIGGER_TOGGLE_INITIATE_ALL = 251,
    ACTION_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_IN = 252,
    ACTION_ID_FUNCTION_GENERATOR_PREVIEW_PERIOD_ZOOM_OUT = 253,
    ACTION_ID_FUNCTION_GENERATOR_TOGGLE_SELECTED_ITEM = 254,
    ACTION_ID_SHOW_SYS_SETTINGS_SCRIPTING = 255,
    ACTION_ID_SYS_SETTINGS_SCRIPTING_SELECT_AUTO_START_SCRIPT = 256,
    ACTION_ID_SYS_SETTINGS_SCRIPTING_TOGGLE_AUTO_START_CONFIRMATION = 257,
    ACTION_ID_SYS_SETTINGS_SCRIPTING_CLEAR_AUTO_START_SCRIPT = 258,
    ACTION_ID_TOGGLE_SYS_PROHIBIT_OUTPUT_ENABLE_IF_EXTERNAL_VOLTAGE_DETECTED = 259,
    ACTION_ID_SELECT_SLOT_VIEW_LAYOUT = 260,
    ACTION_ID_SELECT_SLOT_VIEW_DISPLAY_MODE = 261,
    ACTION_ID_USER_SWITCH1_CLICKED = 262,
    ACTION_ID_USER_SWITCH2_CLICKED = 263,
    ACTION_ID_USER_SWITCH3_CLICKED = 264,
    ACTION_ID_USER_SWITCH4_CLICKED = 265,
    ACTION_ID_FRONT_PANEL_SELECT_SLOT1 = 266,
    ACTION_ID_FRONT_PANEL_SELECT_SLOT2 = 267,
    ACTION_ID_FRONT_PANEL_SELECT_SLOT3 = 268,
    ACTION_ID_SIMULATOR_LOAD = 269,
    ACTION_ID_FRONT_PANEL_SELECT_SLOT4 = 270,
    ACTION_ID_FRONT_PANEL_SELECT_SLOT5 = 271
};

void action_show_main_page();
void action_edit();
void action_set();
void action_show_previous_page();
void action_discard();
void action_trigger_show_general_settings();
void action_edit_no_focus();
void action_trigger_manually();
void action_trigger_generate_manual();
void action_show_pinout();
void action_change_slot_label();
void action_show_slot_color_picker();
void action_channel_toggle_output();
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
void action_edit_animations_duration();
void action_restart();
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
void action_show_slot_settings();
void action_select_usb_mode();
void action_select_usb_device_class();
void action_toggle_display_test_color_index();
void action_show_display_test_page();
void action_edit_ntp_refresh_frequency();
void action_keypad_option3();
void action_show_labels_and_colors();
void action_change_channel_label();
void action_show_channel_color_picker();
void action_pick_color();
void action_keypad_set_default();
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
void action_show_sys_settings_function_generator();
void action_function_generator_select_waveform();
void action_function_generator_item_toggle_selected();
void action_function_generator_item_toggle_checked();
void action_function_generator_select_channels();
void action_function_generator_mode_select_mode();
void action_show_sys_settings_function_generator_select_channel();
void action_function_generator_trigger();
void action_function_generator_toggle_freq();
void action_function_generator_toggle_ampl();
void action_function_generator_deselect_all();
void action_toggle_overlay_minimized();
void action_hide_overlay();
void action_show_overlay();
void action_hide_overlay_long_touch();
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
void action_select_slot_view_layout();
void action_select_slot_view_display_mode();
void action_user_switch1_clicked();
void action_user_switch2_clicked();
void action_user_switch3_clicked();
void action_user_switch4_clicked();
void action_front_panel_select_slot1();
void action_front_panel_select_slot2();
void action_front_panel_select_slot3();
void action_simulator_load();
void action_front_panel_select_slot4();
void action_front_panel_select_slot5();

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
    FONT_ID_IMAGES = 12,
    FONT_ID_MAIN_MENU_IMAGES = 13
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
    BITMAP_ID_FRONT_PANEL = 17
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
    STYLE_ID_OPTION_TOGGLE_L_CENTER = 54,
    STYLE_ID_EDIT_VALUE_M_LEFT = 55,
    STYLE_ID_DEFAULT_M = 56,
    STYLE_ID_VALUE_M_LEFT = 57,
    STYLE_ID_BUTTON_S = 58,
    STYLE_ID_MON_VALUE_48_RIGHT = 59,
    STYLE_ID_MON_VALUE_20_LEFT = 60,
    STYLE_ID_TRIGGER_BUTTON_14 = 61,
    STYLE_ID_EDIT_S = 62,
    STYLE_ID_MON_VALUE_14_CENTER = 63,
    STYLE_ID_LABELS_AND_COLORS_SLOT = 64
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
	COLOR_ID_CUSTOM_F2F0EC = 118
};

enum PagesEnum {
    PAGE_ID_NONE = 0,
    PAGE_ID_WELCOME = 1,
    PAGE_ID_MAIN = 2,
    PAGE_ID_MAIN_MENU = 3,
    PAGE_ID_SLOT_VIEW_CONFIGURATION = 4,
    PAGE_ID_EDIT_MODE_KEYPAD = 5,
    PAGE_ID_YES_NO = 6,
    PAGE_ID_YES_NO_L = 7,
    PAGE_ID_ARE_YOU_SURE_WITH_MESSAGE = 8,
    PAGE_ID_YES_NO_LATER = 9,
    PAGE_ID_YES_NO_FLASH_SLAVE = 10,
    PAGE_ID_YES_NO_AUTO_START = 11,
    PAGE_ID_YES_NO_AUTO_START_SKIPPED = 12,
    PAGE_ID_INFO_RESTART = 13,
    PAGE_ID_TEXT_MESSAGE = 14,
    PAGE_ID_ASYNC_OPERATION_IN_PROGRESS = 15,
    PAGE_ID_PROGRESS = 16,
    PAGE_ID_PROGRESS_WITHOUT_ABORT = 17,
    PAGE_ID_EVENT_QUEUE = 18,
    PAGE_ID_KEYPAD = 19,
    PAGE_ID_NUMERIC_KEYPAD = 20,
    PAGE_ID_SLOT_SETTINGS = 21,
    PAGE_ID_CH_SETTINGS = 22,
    PAGE_ID_CH_SETTINGS_PROT_OVP = 23,
    PAGE_ID_CH_SETTINGS_PROT_OCP = 24,
    PAGE_ID_CH_SETTINGS_PROT_OPP = 25,
    PAGE_ID_CH_SETTINGS_PROT_OTP = 26,
    PAGE_ID_CH_SETTINGS_TRIGGER = 27,
    PAGE_ID_CH_SETTINGS_LISTS = 28,
    PAGE_ID_CH_SETTINGS_LISTS_INSERT_MENU = 29,
    PAGE_ID_CH_SETTINGS_LISTS_FILE_MENU = 30,
    PAGE_ID_CH_SETTINGS_LISTS_DELETE_MENU = 31,
    PAGE_ID_CH_SETTINGS_CALIBRATION = 32,
    PAGE_ID_CH_SETTINGS_CALIBRATION_EDIT = 33,
    PAGE_ID_CH_SETTINGS_CALIBRATION_VIEW = 34,
    PAGE_ID_CH_SETTINGS_ADV_OPTIONS = 35,
    PAGE_ID_CH_SETTINGS_ADV_RANGES = 36,
    PAGE_ID_CH_SETTINGS_ADV_VIEW = 37,
    PAGE_ID_CH_SETTINGS_INFO = 38,
    PAGE_ID_SYS_SETTINGS = 39,
    PAGE_ID_SYS_SETTINGS_TEMPERATURE = 40,
    PAGE_ID_SYS_SETTINGS_PROTECTIONS = 41,
    PAGE_ID_SYS_SETTINGS_TRIGGER = 42,
    PAGE_ID_SYS_SETTINGS_IO = 43,
    PAGE_ID_SYS_SETTINGS_DATE_TIME = 44,
    PAGE_ID_SYS_SETTINGS_ENCODER = 45,
    PAGE_ID_SYS_SETTINGS_USB = 46,
    PAGE_ID_SYS_SETTINGS_ETHERNET = 47,
    PAGE_ID_SYS_SETTINGS_MQTT = 48,
    PAGE_ID_SYS_SETTINGS_ETHERNET_STATIC = 49,
    PAGE_ID_SYS_SETTINGS_DISPLAY = 50,
    PAGE_ID_SYS_SETTINGS_DISPLAY_TEST = 51,
    PAGE_ID_SYS_SETTINGS_SOUND = 52,
    PAGE_ID_SYS_SETTINGS_TRACKING = 53,
    PAGE_ID_SYS_SETTINGS_COUPLING = 54,
    PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY = 55,
    PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR = 56,
    PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR_SELECT_CHANNELS = 57,
    PAGE_ID_SYS_INFO = 58,
    PAGE_ID_SYS_SETTINGS_LABELS_AND_COLORS = 59,
    PAGE_ID_SYS_SETTINGS_SCRIPTING = 60,
    PAGE_ID_USER_PROFILES = 61,
    PAGE_ID_USER_PROFILE_SETTINGS = 62,
    PAGE_ID_USER_PROFILE_0_SETTINGS = 63,
    PAGE_ID_STAND_BY_MENU = 64,
    PAGE_ID_ENTERING_STANDBY = 65,
    PAGE_ID_STANDBY = 66,
    PAGE_ID_SAVING = 67,
    PAGE_ID_SHUTDOWN = 68,
    PAGE_ID_DISPLAY_OFF = 69,
    PAGE_ID_DLOG_VIEW = 70,
    PAGE_ID_DLOG_PARAMS = 71,
    PAGE_ID_IMAGE_VIEW = 72,
    PAGE_ID_PINOUT = 73,
    PAGE_ID_FILE_MANAGER = 74,
    PAGE_ID_FILE_BROWSER = 75,
    PAGE_ID_FILE_MENU = 76,
    PAGE_ID_FOCUS_VALUE_OVERLAY = 77,
    PAGE_ID_COLOR_PICKER = 78,
    PAGE_ID_TEST_TOUCH = 79,
    PAGE_ID_TEST_AGG = 80,
    PAGE_ID_TEST_NEMA_GFX = 81,
    PAGE_ID_DEBUG_INFO = 82,
    PAGE_ID_SLOT_COLUMN_VIEW = 83,
    PAGE_ID_SLOT_ROW_VIEW = 84,
    PAGE_ID_SLOT_MAX_VIEW = 85,
    PAGE_ID_SLOT_ERROR = 86,
    PAGE_ID_SLOT_NOT_INSTALLED = 87,
    PAGE_ID_SLOT_LABELS_AND_COLORS = 88,
    PAGE_ID_SLOT_SETTINGS_MAIN_MENU_COLUMN = 89,
    PAGE_ID_SLOT_SETTINGS_MAIN_MENU_ROW = 90,
    PAGE_ID_OVP_TYPE = 91,
    PAGE_ID_PROFILE_BASIC_INFO = 92,
    PAGE_ID_DLOG_VIEW_DRAWER = 93,
    PAGE_ID_FILE_MANAGER_DETAILS_VIEW = 94,
    PAGE_ID_FILE_MANAGER_SCRIPTS_VIEW = 95,
    PAGE_ID_FILE_MANAGER_SCRIPTS_ALTER_VIEW = 96,
    PAGE_ID_FILE_MANAGER_LARGE_ICONS_VIEW = 97,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_NUM_ON = 98,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VBAR_ON = 99,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_OFF = 100,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_COUPLED_SERIES = 101,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_VERT_COUPLED_PARALLEL = 102,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HBAR_ON = 103,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_YT_ON = 104,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_OFF = 105,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_COUPLED_SERIES = 106,
    PAGE_ID_POWER_CHANNEL_SLOT_DEF_1CH_HORZ_COUPLED_PARALLEL = 107,
    PAGE_ID_POWER_CHANNEL_SLOT_MAX = 108,
    PAGE_ID_POWER_CHANNEL_SLOT_MAX_BACKUP = 109,
    PAGE_ID_POWER_CHANNEL_VOLTAGE_MONITOR = 110,
    PAGE_ID_POWER_CHANNEL_CURRENT_MONITOR = 111,
    PAGE_ID_POWER_CHANNEL_LABELS_AND_COLORS = 112,
    PAGE_ID_FRONT_PANEL = 113,
    PAGE_ID_FRONT_PANEL_NUMERIC_KEYPAD = 114,
    PAGE_ID_FRONT_PANEL_EMPTY_SLOT = 115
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

extern const uint8_t assets[617969];

#endif

} // namespace gui
} // namespace eez