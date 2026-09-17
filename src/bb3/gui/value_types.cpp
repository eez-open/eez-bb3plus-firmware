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

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <eez/core/util.h>

#include <bb3/firmware.h>
#include <bb3/datetime.h>
#include <bb3/event_queue.h>
#include <bb3/ontime.h>
#include <bb3/persist_conf.h>
#include <bb3/profile.h>
#include <bb3/sd_card.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/dlog/dlog_view.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/module/module.h>
#include <bb3/scripting/scripting.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/file_manager.h>
#include <bb3/gui/keypad.h>

#include <bb3/gui/document.h>

// The BB3+ value types (CUSTOM_VALUE_TYPES in conf/eez-framework-conf.h): the
// functions that make their values, and the compare, text and type name
// functions the framework calls for each type.

namespace eez {
namespace gui {

Value MakeValue(float value, Unit unit) {
    return Value(value, unit);
}

Value MakeLessThanMinMessageValue(float float_, const Value &value_) {
    Value value;
    if (value_.getType() == VALUE_TYPE_INT32) {
        value.int32Value = int(float_);
        value.type = VALUE_TYPE_LESS_THAN_MIN_INT;
    } else if (value_.getType() == VALUE_TYPE_TIME_ZONE) {
        value.type = VALUE_TYPE_LESS_THAN_MIN_TIME_ZONE;
    } else {
        value.floatValue = float_;
        value.unit = value_.getUnit();
        value.type = VALUE_TYPE_LESS_THAN_MIN_FLOAT;
    }
    return value;
}

Value MakeGreaterThanMaxMessageValue(float float_, const Value &value_) {
    Value value;
    if (value_.getType() == VALUE_TYPE_INT32) {
        value.int32Value = int(float_);
        value.type = VALUE_TYPE_GREATER_THAN_MAX_INT;
    } else if (value_.getType() == VALUE_TYPE_TIME_ZONE) {
        value.type = VALUE_TYPE_GREATER_THAN_MAX_TIME_ZONE;
    } else {
        value.floatValue = float_;
        value.unit = value_.getUnit();
        value.type = VALUE_TYPE_GREATER_THAN_MAX_FLOAT;
    }
    return value;
}

Value MakeMacAddressValue(uint8_t *macAddress) {
    Value value;
    value.type = VALUE_TYPE_MAC_ADDRESS;
    value.puint8Value = macAddress;
    return value;
}

Value MakeFirmwareVersionValue(uint8_t majorVersion, uint8_t minorVersion) {
    Value value;
    value.type = VALUE_TYPE_FIRMWARE_VERSION;
    value.uint16Value = (majorVersion << 8) | minorVersion;
    return value;
}

Value MakeScpiErrorValue(int16_t errorCode) {
    Value value;
    value.pairOfInt16Value.first = errorCode;
    value.pairOfInt16Value.second = g_errorPowerChannelIndex;
    g_errorPowerChannelIndex = -1;
    value.type = VALUE_TYPE_SCPI_ERROR;
    return value;
}

Value MakeLogEventMessageValue(int16_t eventId) {
    Value value;
    value.pairOfInt16Value.first = eventId;
    value.pairOfInt16Value.second = 0;
    value.type = VALUE_TYPE_LOG_EVENT_MESSAGE;
    return value;
}

static void printTime(double time, char *text, int count) {
    unsigned int d = (unsigned int)floor(time / (24 * 3600));
    time -= d * (24 * 3600);
    
    unsigned int h = (unsigned int)floor(time / 3600);
    time -= h * 3600;
    
    unsigned int m = (unsigned int)floor(time / 60);
    time -= m * 60;
    
    float s = (float)(floor(time * 1000) / 1000);

    if (d > 0) {
        if (h > 0) {
            snprintf(text, count, "%ud %uh", d, h);
        } else if (m > 0) {
            snprintf(text, count, "%ud %um", d, m);
        } else {
            snprintf(text, count, "%ud %ds", d, (unsigned int)floor(s));
        }
    } else if (h > 0) {
        if (m > 0) {
            snprintf(text, count, "%uh %um", h, m);
        } else {
            snprintf(text, count, "%uh %ds", h, (unsigned int)floor(s));
        }
    } else if (m > 0) {
        snprintf(text, count, "%um %us", m, (unsigned int)floor(s));
    } else {
        snprintf(text, count, "%gs", s);
    }
}

} // namespace gui

bool compare_PERCENTAGE_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void PERCENTAGE_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count - 1, "%d%%", value.getInt());
    text[count - 1] = 0;
}

const char *PERCENTAGE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SIZE_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void SIZE_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count - 1, "%u", (unsigned int)value.getUInt32());
    text[count - 1] = 0;
}

const char *SIZE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_LESS_THAN_MIN_FLOAT_value(const Value &a, const Value &b) {
    return a.getUnit() == b.getUnit() && a.getFloat() == b.getFloat();
}

void LESS_THAN_MIN_FLOAT_value_to_text(const Value &value, char *text, int count) {
    char valueText[64];
    MakeValue(value.getFloat(), (Unit)value.getUnit()).toText(valueText, sizeof(valueText));
    snprintf(text, count, "Value is less than %s", valueText);
}

const char *LESS_THAN_MIN_FLOAT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_GREATER_THAN_MAX_FLOAT_value(const Value &a, const Value &b) {
    return a.getUnit() == b.getUnit() && a.getFloat() == b.getFloat();
}

void GREATER_THAN_MAX_FLOAT_value_to_text(const Value &value, char *text, int count) {
    char valueText[64];
    MakeValue(value.getFloat(), (Unit)value.getUnit()).toText(valueText, sizeof(valueText));
    snprintf(text, count, "Value is greater than %s", valueText);
}

const char *GREATER_THAN_MAX_FLOAT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_LESS_THAN_MIN_INT_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void LESS_THAN_MIN_INT_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "Value is less than %d", value.getInt());
}

const char *LESS_THAN_MIN_INT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_LESS_THAN_MIN_TIME_ZONE_value(const Value &a, const Value &b) {
    return true;
}

void LESS_THAN_MIN_TIME_ZONE_value_to_text(const Value &value, char *text, int count) {
    stringCopy(text, count, "Value is less than -12:00");
}

const char *LESS_THAN_MIN_TIME_ZONE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_GREATER_THAN_MAX_INT_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void GREATER_THAN_MAX_INT_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "Value is greater than %d", value.getInt());
}

const char *GREATER_THAN_MAX_INT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_GREATER_THAN_MAX_TIME_ZONE_value(const Value &a, const Value &b) {
    return true;
}

void GREATER_THAN_MAX_TIME_ZONE_value_to_text(const Value &value, char *text, int count) {
    stringCopy(text, count, "Value is greater than +14:00");
}

const char *GREATER_THAN_MAX_TIME_ZONE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_LOG_EVENT_value(const Value &a, const Value &b) {
    return compareEventValues(a, b);
}

void LOG_EVENT_value_to_text(const Value &value, char *text, int count) {
    eventValueToText(value, text, count);
}

const char *LOG_EVENT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_LOG_EVENT_MESSAGE_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void LOG_EVENT_MESSAGE_value_to_text(const Value &value, char *text, int count) {
    stringCopy(text, count, event_queue::getEventMessage(value.getFirstInt16()));
}

const char *LOG_EVENT_MESSAGE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_ON_TIME_COUNTER_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void ON_TIME_COUNTER_value_to_text(const Value &value, char *text, int count) {
    ontime::counterToString(text, count, value.getUInt32());
}

const char *ON_TIME_COUNTER_value_type_name(const Value &value) {
    return "internal";
}

bool compare_DATE_DMY_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void DATE_DMY_value_to_text(const Value &value, char *text, int count) {
    int year, month, day, hour, minute, second;
    datetime::breakTime(value.getUInt32(), year, month, day, hour, minute, second);
    snprintf(text, count, "%02d - %02d - %d", day, month, year);
}

const char *DATE_DMY_value_type_name(const Value &value) {
    return "internal";
}

bool compare_DATE_MDY_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void DATE_MDY_value_to_text(const Value &value, char *text, int count) {
    int year, month, day, hour, minute, second;
    datetime::breakTime(value.getUInt32(), year, month, day, hour, minute, second);
    snprintf(text, count, "%02d - %02d - %d", month, day, year);
}

const char *DATE_MDY_value_type_name(const Value &value) {
    return "internal";
}

bool compare_YEAR_value(const Value &a, const Value &b) {
    return a.getUInt16() == b.getUInt16();
}

void YEAR_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%d", value.getUInt16());
}

const char *YEAR_value_type_name(const Value &value) {
    return "internal";
}

bool compare_MONTH_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void MONTH_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%02d", value.getUInt8());
}

const char *MONTH_value_type_name(const Value &value) {
    return "internal";
}

bool compare_DAY_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void DAY_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%02d", value.getUInt8());
}

const char *DAY_value_type_name(const Value &value) {
    return "internal";
}

bool compare_TIME_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void TIME_value_to_text(const Value &value, char *text, int count) {
    int year, month, day, hour, minute, second;
    datetime::breakTime(value.getUInt32(), year, month, day, hour, minute, second);
    snprintf(text, count, "%02d : %02d : %02d", hour, minute, second);
}

const char *TIME_value_type_name(const Value &value) {
    return "internal";
}

bool compare_TIME12_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void TIME12_value_to_text(const Value &value, char *text, int count) {
    int year, month, day, hour, minute, second;
    datetime::breakTime(value.getUInt32(), year, month, day, hour, minute, second);
    bool am;
    datetime::convertTime24to12(hour, am);
    snprintf(text, count, "%02d : %02d : %02d %s", hour, minute, second, am ? "AM" : "PM");
}

const char *TIME12_value_type_name(const Value &value) {
    return "internal";
}

bool compare_HOUR_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void HOUR_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%02d", value.getUInt8());
}

const char *HOUR_value_type_name(const Value &value) {
    return "internal";
}

bool compare_MINUTE_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void MINUTE_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%02d", value.getUInt8());
}

const char *MINUTE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SECOND_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void SECOND_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%02d", value.getUInt8());
}

const char *SECOND_value_type_name(const Value &value) {
    return "internal";
}

bool compare_USER_PROFILE_LABEL_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void USER_PROFILE_LABEL_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "[ %d ]", value.getInt());
}

const char *USER_PROFILE_LABEL_value_type_name(const Value &value) {
    return "internal";
}

bool compare_USER_PROFILE_NAME_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void USER_PROFILE_NAME_value_to_text(const Value &value, char *text, int count) {
    profile::getName(value.getInt(), text, count);
}

const char *USER_PROFILE_NAME_value_type_name(const Value &value) {
    return "internal";
}

bool compare_EDIT_INFO_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void EDIT_INFO_value_to_text(const Value &value, char *text, int count) {
    g_numericKeypad.getInfoText(text, count);
}

const char *EDIT_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_MAC_ADDRESS_value(const Value &a, const Value &b) {
    return memcmp(a.getPUint8(), b.getPUint8(), 6) == 0;
}

void MAC_ADDRESS_value_to_text(const Value &value, char *text, int count) {
    macAddressToString(value.getPUint8(), text);
}

const char *MAC_ADDRESS_value_type_name(const Value &value) {
    return "internal";
}

bool compare_PORT_value(const Value &a, const Value &b) {
    return a.getUInt16() == b.getUInt16();
}

void PORT_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%d", value.getUInt16());
}

const char *PORT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_TEXT_MESSAGE_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void TEXT_MESSAGE_value_to_text(const Value &value, char *text, int count) {
    stringCopy(text, count, getTextMessage());
}

const char *TEXT_MESSAGE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_STEP_VALUES_value(const Value &a, const Value &b) {
    const StepValues *aStepValues = getStepValues(a);
    const StepValues *bStepValues = getStepValues(b);

    if (aStepValues->unit != bStepValues->unit) {
        return false;
    }

    if (aStepValues->count != bStepValues->count) {
        return false;
    }

    for (int i = 0; i < aStepValues->count; i++) {
        if (aStepValues->values[i] != bStepValues->values[i]) {
            return false;
        }
    }

    return true;
}

void STEP_VALUES_value_to_text(const Value &value, char *text, int count) {
}

const char *STEP_VALUES_value_type_name(const Value &value) {
    return "internal";
}

bool compare_FLOAT_LIST_value(const Value &a, const Value &b) {
    return a.getFloatList() == b.getFloatList();
}

void FLOAT_LIST_value_to_text(const Value &value, char *text, int count) {
}

const char *FLOAT_LIST_value_type_name(const Value &value) {
    return "internal";
}

bool compare_CHANNEL_ID_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void CHANNEL_ID_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%d%02d", (int)value.getFirstUInt16() + 1, (int)value.getSecondUInt16() + 1);
}

const char *CHANNEL_ID_value_type_name(const Value &value) {
    return "internal";
}

bool compare_DLOG_VALUE_LABEL_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void DLOG_VALUE_LABEL_value_to_text(const Value &value, char *text, int count) {
    dlog_view::getLabel(dlog_view::getRecording(), value.getInt(), text, count);
}

const char *DLOG_VALUE_LABEL_value_type_name(const Value &value) {
    return "internal";
}

bool compare_FIRMWARE_VERSION_value(const Value &a, const Value &b) {
    return a.getUInt16() == b.getUInt16();
}

void FIRMWARE_VERSION_value_to_text(const Value &value, char *text, int count) {
    uint8_t majorVersion = value.getUInt16() >> 8;
    uint8_t minorVersion = value.getUInt16() & 0xFF;
    snprintf(text, count, "%d.%d", (int)majorVersion, (int)minorVersion);
}

const char *FIRMWARE_VERSION_value_type_name(const Value &value) {
    return "internal";
}

static double g_savedCurrentTime;

bool compare_DLOG_CURRENT_TIME_value(const Value &a, const Value &b) {
    double currentTime = dlog_record::getCurrentTime();
    bool result = g_savedCurrentTime == currentTime;
    g_savedCurrentTime = currentTime;
    return result;
}

void DLOG_CURRENT_TIME_value_to_text(const Value &value, char *text, int count) {
    printTime(g_savedCurrentTime, text, count);
}

const char *DLOG_CURRENT_TIME_value_type_name(const Value &value) {
    return "internal";
}

bool compare_FILE_LENGTH_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void FILE_LENGTH_value_to_text(const Value &value, char *text, int count) {
    formatBytes(value.getUInt32(), text, count);
}

const char *FILE_LENGTH_value_type_name(const Value &value) {
    return "internal";
}

bool compare_FILE_DATE_TIME_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void FILE_DATE_TIME_value_to_text(const Value &value, char *text, int count) {
    int year, month, day, hour, minute, second;
    datetime::breakTime(value.getUInt32(), year, month, day, hour, minute, second);

    int yearNow, monthNow, dayNow, hourNow, minuteNow, secondNow;
    datetime::breakTime(datetime::now(), yearNow, monthNow, dayNow, hourNow, minuteNow, secondNow);

    if (yearNow == year && monthNow == month && dayNow == day) {
        if (persist_conf::devConf.dateTimeFormat == datetime::FORMAT_DMY_24 || persist_conf::devConf.dateTimeFormat == datetime::FORMAT_MDY_24) {
            snprintf(text, count, "%02d:%02d:%02d", hour, minute, second);
        } else {
            bool am;
            datetime::convertTime24to12(hour, am);
            snprintf(text, count, "%02d:%02d:%02d %s", hour, minute, second, am ? "AM" : "PM");
        }
    } else {
        if (persist_conf::devConf.dateTimeFormat == datetime::FORMAT_DMY_24 || persist_conf::devConf.dateTimeFormat == datetime::FORMAT_DMY_12) {
            snprintf(text, count, "%02d-%02d-%02d", day, month, year % 100);
        } else {
            snprintf(text, count, "%02d-%02d-%02d", month, day, year % 100);
        }
    }
}

const char *FILE_DATE_TIME_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SLOT_INDEX_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void SLOT_INDEX_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "Slot #%d:", value.getInt() + 1);
}

const char *SLOT_INDEX_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SLOT_INFO_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void SLOT_INFO_value_to_text(const Value &value, char *text, int count) {
    int slotIndex = value.getInt();
    if (g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE) {
        auto moduleRevision = g_slots[slotIndex]->moduleRevision;
        snprintf(text, count, "%s R%dB%d", g_slots[slotIndex]->moduleName, (int)(moduleRevision >> 8), (int)(moduleRevision & 0xFF));
    } else {
        stringCopy(text, count, "Not installed");
    }
}

const char *SLOT_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SLOT_INFO_WITH_FW_VER_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void SLOT_INFO_WITH_FW_VER_value_to_text(const Value &value, char *text, int count) {
    int slotIndex = value.getInt() & 0xFF;
    if (g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE) {
        auto moduleName = g_slots[slotIndex]->moduleName;
        auto moduleRevision = g_slots[slotIndex]->moduleRevision;
        auto firmwareMajorVersion = g_slots[slotIndex]->firmwareMajorVersion;
        auto firmwareMinorVersion = g_slots[slotIndex]->firmwareMinorVersion;
        if (g_slots[slotIndex]->firmwareVersionAcquired && (firmwareMajorVersion != 0 || firmwareMinorVersion != 0)) {
            snprintf(text, count, "%s R%dB%d v%d.%d", moduleName, (int)(moduleRevision >> 8), (int)(moduleRevision & 0xFF), firmwareMajorVersion, firmwareMinorVersion);
        } else if (g_slots[slotIndex]->firmwareBasedModule && g_slots[slotIndex]->firmwareVersionAcquired) {
            snprintf(text, count, "%s R%dB%d ---", moduleName, (int)(moduleRevision >> 8), (int)(moduleRevision & 0xFF));
        } else {
            snprintf(text, count, "%s R%dB%d", moduleName, (int)(moduleRevision >> 8), (int)(moduleRevision & 0xFF));
        }
    } else {
        stringCopy(text, count, "Not installed");
    }
}

const char *SLOT_INFO_WITH_FW_VER_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SLOT_TITLE_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void SLOT_TITLE_value_to_text(const Value &value, char *text, int count) {
    int slotIndex = value.getInt();
    snprintf(text, count, "%s", labels_and_colors::getSlotLabelOrDefault(slotIndex));
}

const char *SLOT_TITLE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SLOT_TITLE_SHORT_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void SLOT_TITLE_SHORT_value_to_text(const Value &value, char *text, int count) {
    int slotIndex = value.getInt() & 0xFF;
    snprintf(text, count, "#%d", slotIndex + 1);
}

const char *SLOT_TITLE_SHORT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_MASTER_INFO_value(const Value &a, const Value &b) {
    return true;
}

void MASTER_INFO_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%s R%dB%d", CPU_NAME, 1, 1);
}

const char *MASTER_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_MASTER_INFO_WITH_FW_VER_value(const Value &a, const Value &b) {
    return true;
}

void MASTER_INFO_WITH_FW_VER_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%s R%dB%d v%s", CPU_NAME, 1, 1, FIRMWARE_VERSION_STRING);
}

const char *MASTER_INFO_WITH_FW_VER_value_type_name(const Value &value) {
    return "internal";
}

bool compare_TEST_RESULT_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void TEST_RESULT_value_to_text(const Value &value, char *text, int count) {
    TestResult testResult = (TestResult)value.getInt();
    if (testResult == TEST_FAILED) {
        stringCopy(text, count, "Failed");
    } else if (testResult == TEST_OK) {
        stringCopy(text, count, "OK");
    } else if (testResult == TEST_CONNECTING) {
        stringCopy(text, count, "Connecting");
    } else if (testResult == TEST_SKIPPED) {
        stringCopy(text, count, "Skipped");
    } else if (testResult == TEST_WARNING) {
        stringCopy(text, count, "Warning");
    } else {
        stringCopy(text, count, "");
    }
}

const char *TEST_RESULT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SCPI_ERROR_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void SCPI_ERROR_value_to_text(const Value &value, char *text, int count) {
    const char *scpiErrorMessage = SCPI_ErrorTranslate(value.getFirstInt16());
    if (value.getSecondInt16() != -1) {
        snprintf(text, count, "Ch%d: %s", value.getSecondInt16() + 1, scpiErrorMessage);
    } else {
        snprintf(text, count, "%s", scpiErrorMessage);
    }
}

const char *SCPI_ERROR_value_type_name(const Value &value) {
    return "internal";
}

bool compare_STORAGE_INFO_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void STORAGE_INFO_value_to_text(const Value &value, char *text, int count) {
    uint64_t usedSpace;
    uint64_t freeSpace;
    if (sd_card::getInfo(usedSpace, freeSpace, true)) { // "true" means get storage info from cache
        auto totalSpace = usedSpace + freeSpace;

        formatBytes(freeSpace, text, count -1);
        auto n = strlen(text);
        auto countLeft = count - n - 1;
        if (countLeft > 0) {
            auto percent = (int)floor(100.0 * freeSpace / totalSpace);
            snprintf(text + n, countLeft, " (%d%%) free of ", percent);
            text[count - 1] = 0;
            n = strlen(text);
            countLeft = count - n - 1;
            if (countLeft > 0) {
                formatBytes(totalSpace, text + n, (int)countLeft);
            }
        }
    } else {
        stringCopy(text, count, "Calculating storage info...");
    }
}

const char *STORAGE_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_FOLDER_INFO_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void FOLDER_INFO_value_to_text(const Value &value, char *text, int count) {
    if (value.getUInt32() == 1) {
        stringCopy(text, count, "1 item");
    } else {
        snprintf(text, count, "%u items ", (unsigned int)value.getUInt32());
    }
}

const char *FOLDER_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_MODULE_SERIAL_INFO_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void MODULE_SERIAL_INFO_value_to_text(const Value &value, char *text, int count) {
    getModuleSerialInfo(value.getInt(), text);
}

const char *MODULE_SERIAL_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_NUM_SELECTED_value(const Value &a, const Value &b) {
	return a.getUInt32() == b.getUInt32();
}

void NUM_SELECTED_value_to_text(const Value &value, char *text, int count) {
	snprintf(text, count, "%d of %d selected", (int)value.getFirstUInt16(), (int)value.getSecondUInt16());
}

const char *NUM_SELECTED_value_type_name(const Value &value) {
    return "internal";
}

bool compare_CURRENT_DIRECTORY_TITLE_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void CURRENT_DIRECTORY_TITLE_value_to_text(const Value &value, char *text, int count) {
	file_manager::getCurrentDirectoryTitle(text, count);
}

const char *CURRENT_DIRECTORY_TITLE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_AUTO_START_SCRIPT_CONFIRMATION_MESSAGE_value(const Value &a, const Value &b) {
	return a.getInt() == b.getInt();
}

void AUTO_START_SCRIPT_CONFIRMATION_MESSAGE_value_to_text(const Value &value, char *text, int count) {
	scripting::getAutoStartConfirmationMessage(text, count);
}

const char *AUTO_START_SCRIPT_CONFIRMATION_MESSAGE_value_type_name(const Value &value) {
    return "internal";
}

} // namespace eez
