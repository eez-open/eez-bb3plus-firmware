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

#include <ctype.h>
#include <float.h>
#include <stddef.h>
#include <string.h>

#include <filesystem>
#include <limits>
#include <random>
#include <system_error>
#include <type_traits>

#include <bb3/system.h>
#include <bb3/analysis/spectrum.h>
#include <bb3/analysis/spectrum_limits.h>
#include <bb3/firmware.h>
#include <bb3/dlog/dlog_edits.h>
#include <bb3/platform/encoder.h>
#include <bb3/event_queue.h>
#include <bb3/fan.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <eez/gui/gui.h>
#include <eez/gui/thread.h>
#include <bb3/gui/document.h>
using namespace eez::gui;
using namespace eez::gui::display;

#include <bb3/ethernet_scpi.h>
#include <bb3/mqtt.h>

#include <bb3/datetime.h>
#include <bb3/debug_log.h>
#include <bb3/module/module.h>
#include <bb3/ontime.h>
#include <bb3/profile.h>
#include <bb3/sound.h>
#include <bb3/storage/file.h>
#include <bb3/storage/storage.h>

#if !EEZ_FOR_LVGL_SHA256_OPTION
#error "the password hashes need eez/libs/sha256 (EEZ_FOR_LVGL_SHA256_OPTION)"
#endif
extern "C" {
#include <eez/libs/sha256/sha256.h>
}

namespace eez {
namespace persist_conf {

DeviceConfiguration g_devConf;
const DeviceConfiguration &devConf = g_devConf;

static DeviceConfiguration g_defaultDevConf;

////////////////////////////////////////////////////////////////////////////////
// password hashes, see PASSWORD_HASH_LENGTH

static_assert(PASSWORD_HASH_SIZE == SHA256_BLOCK_SIZE, "SHA-256 hash size");

static void toHex(const uint8_t *data, size_t size, char *hex) {
    static const char HEX_DIGITS[] = "0123456789abcdef";
    for (size_t i = 0; i < size; i++) {
        *hex++ = HEX_DIGITS[data[i] >> 4];
        *hex++ = HEX_DIGITS[data[i] & 0x0F];
    }
}

static int fromHexDigit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static bool fromHex(const char *hex, uint8_t *data, size_t size) {
    for (size_t i = 0; i < size; i++) {
        int high = fromHexDigit(*hex++);
        int low = fromHexDigit(*hex++);
        if (high < 0 || low < 0) {
            return false;
        }
        data[i] = (uint8_t)((high << 4) | low);
    }
    return true;
}

static void hashPassword(const uint8_t *salt, const char *text, size_t textLength, uint8_t *hash) {
    SHA256_CTX ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, salt, PASSWORD_SALT_SIZE);
    sha256_update(&ctx, (const BYTE *)text, textLength);
    sha256_final(&ctx, hash);
}

// passwordHash has PASSWORD_HASH_LENGTH + 1 chars, a new random salt
static void makePasswordHash(const char *text, size_t textLength, char *passwordHash) {
    if (textLength == 0) {
        passwordHash[0] = 0;
        return;
    }

    uint8_t salt[PASSWORD_SALT_SIZE];
    std::random_device random;
    for (auto &byte : salt) {
        byte = (uint8_t)random();
    }

    uint8_t hash[PASSWORD_HASH_SIZE];
    hashPassword(salt, text, textLength, hash);

    toHex(salt, PASSWORD_SALT_SIZE, passwordHash);
    passwordHash[2 * PASSWORD_SALT_SIZE] = ':';
    toHex(hash, PASSWORD_HASH_SIZE, passwordHash + 2 * PASSWORD_SALT_SIZE + 1);
    passwordHash[PASSWORD_HASH_LENGTH] = 0;
}

static bool parsePasswordHash(const char *passwordHash, uint8_t *salt, uint8_t *hash) {
    return strlen(passwordHash) == PASSWORD_HASH_LENGTH &&
        passwordHash[2 * PASSWORD_SALT_SIZE] == ':' &&
        fromHex(passwordHash, salt, PASSWORD_SALT_SIZE) &&
        fromHex(passwordHash + 2 * PASSWORD_SALT_SIZE + 1, hash, PASSWORD_HASH_SIZE);
}

// an empty string or a hash
static bool isPasswordHashValid(const char *passwordHash) {
    uint8_t salt[PASSWORD_SALT_SIZE];
    uint8_t hash[PASSWORD_HASH_SIZE];
    return passwordHash[0] == 0 || parsePasswordHash(passwordHash, salt, hash);
}

static bool matchPasswordHash(const char *passwordHash, const char *text, size_t textLength) {
    if (passwordHash[0] == 0) {
        return textLength == 0;
    }

    uint8_t salt[PASSWORD_SALT_SIZE];
    uint8_t expectedHash[PASSWORD_HASH_SIZE];
    if (!parsePasswordHash(passwordHash, salt, expectedHash)) {
        return false;
    }

    uint8_t hash[PASSWORD_HASH_SIZE];
    hashPassword(salt, text, textLength, hash);
    return memcmp(hash, expectedHash, PASSWORD_HASH_SIZE) == 0;
}

static char *getPasswordHash(DeviceConfiguration &conf, PasswordType passwordType) {
    return passwordType == PASSWORD_TYPE_SYSTEM ? conf.systemPasswordHash : conf.calibrationPasswordHash;
}

////////////////////////////////////////////////////////////////////////////////

static void initDefaultDevConf() {
    auto &conf = g_defaultDevConf;

    memset(&conf, 0, sizeof(conf));

    // no system password
    makePasswordHash(CALIBRATION_PASSWORD_DEFAULT, strlen(CALIBRATION_PASSWORD_DEFAULT), conf.calibrationPasswordHash);

    conf.dateTimeFormat = datetime::FORMAT_DMY_24;

    conf.profileAutoRecallEnabled = true;
    conf.profileAutoRecallLocation = 0;

    conf.ethernetEnabled = true;
    conf.ethernetScpiPort = TCP_PORT;

    conf.mqttEnabled = false;
    conf.mqttPort = 1883;
    conf.mqttPeriod = mqtt::PERIOD_DEFAULT;

    conf.displayState = true;
    conf.displayBrightness = DISPLAY_BRIGHTNESS_DEFAULT;
    conf.selectedThemeIndex = THEME_ID_DARK;
    conf.animationsDuration = CONF_DEFAULT_ANIMATIONS_DURATION;

    conf.isSoundEnabled = true;
    conf.isClickSoundEnabled = false;
    conf.soundOutput = sound::OUTPUT_BUZZER;

    conf.encoderConfirmationMode = false;
    conf.encoderMovingSpeedDown = platform::encoder::DEFAULT_MOVING_DOWN_SPEED;
    conf.encoderMovingSpeedUp = platform::encoder::DEFAULT_MOVING_UP_SPEED;

    conf.userSwitchActions[0] = USER_SWITCH_ACTION_MAIN_MENU;
    conf.userSwitchActions[1] = USER_SWITCH_ACTION_SLOT_VIEW_CONFIGURATION;
    conf.userSwitchActions[2] = USER_SWITCH_ACTION_MODULE_SETTINGS;
    conf.userSwitchActions[3] = USER_SWITCH_ACTION_ENCODER_STEP;

    conf.fanMode = FAN_MODE_AUTO;
    conf.fanManualLevel = FAN_DEFAULT_MANUAL_LEVEL;

    conf.slotViewLayout = SLOT_VIEW_CONFIGURATION_LAYOUT_3COLS;
    for (auto &displayMode : conf.slotViewDisplayModes) {
        displayMode = SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_NUMERIC;
    }
    conf.slotViewHideErrorSlots = true;
    conf.slotViewHideNotificationsBar = true;

    conf.sortFilesOption = SORT_FILES_BY_TIME_DESC;

    conf.eventQueueFilter = event_queue::EVENT_TYPE_INFO;

    conf.historyView.timePerDivision = 300;

    conf.analysisView.drawerIsOpen = true;
    conf.analysisView.window = analysis::WINDOW_BLACKMAN_HARRIS;
    conf.analysisView.harmonicsMethod = analysis::HARMONICS_SYNCHRONOUS;
    conf.analysisView.iecValue = analysis::IEC_GROUP;
    conf.analysisView.harmonics = 40;
    conf.analysisView.harmonicsRange = true;
    conf.analysisView.liveSampleRate = 16000;
    conf.analysisView.liveTime = 1;

    conf.debugLogLevel = debug_log::LEVEL_OFF;
    conf.developerMode = false;
    conf.updateCheckEnabled = true;
    conf.updateAnnounced[0] = 0;

    conf.slotEnabledBits = 0xFF;
}

////////////////////////////////////////////////////////////////////////////////
// /config.txt
//
// The format of the profiles (profile::WriteContext, profile::ReadContext):
//
//     [display]
//         brightness=15
//         animationsDuration=0.15
//     [mqtt]
//         host="192.168.1.10"
//
// Booleans are 0 or 1, enums are numbers. A property that is missing keeps
// its default value, as does a value that can't be parsed or is out of its
// range (it is reported in the debug log). Unknown properties and lines
// without '=' are skipped.
// The scalar properties are in PROPERTIES, the slot groups ([system],
// [slot1] ... [slot5]) and the encoder steps of the module fields
// ([encoder_step1] ...: moduleType, field, step, custom) and the traces and the
// scales of the history page ([history_trace1] ...: source, field, color,
// [history_scale1] ...: unit, div, offset) are written and read by their own
// functions.

#define CONFIG_FILE_PATH "/config.txt"
// written first, then renamed to CONFIG_FILE_PATH: a power loss while saving
// leaves the previous file
#define CONFIG_FILE_TEMP_PATH "/config.txt.tmp"

static const uint64_t SAVE_RETRY_INTERVAL_MS = 1000;

template <typename T>
struct FieldType {
    static constexpr bool isString = std::is_array<T>::value;
    static constexpr bool isFloat = std::is_floating_point<T>::value;

    // the natural range of the type
    static constexpr double min() {
        if constexpr (std::is_array<T>::value) {
            return 0;
        } else if constexpr (std::is_enum<T>::value) {
            return (double)std::numeric_limits<typename std::underlying_type<T>::type>::lowest();
        } else {
            return (double)std::numeric_limits<T>::lowest();
        }
    }

    static constexpr double max() {
        if constexpr (std::is_array<T>::value) {
            return 0;
        } else if constexpr (std::is_enum<T>::value) {
            return (double)std::numeric_limits<typename std::underlying_type<T>::type>::max();
        } else {
            return (double)std::numeric_limits<T>::max();
        }
    }

    static bool write(profile::WriteContext &ctx, const char *name, const void *field) {
        if constexpr (std::is_array<T>::value) {
            return ctx.property(name, (const char *)field);
        } else if constexpr (std::is_floating_point<T>::value) {
            return ctx.property(name, (float)*(const T *)field);
        } else {
            return ctx.property(name, (int64_t)*(const T *)field);
        }
    }

    // false if the value is not valid, the field is then unchanged
    static bool read(profile::ReadContext &ctx, const char *name, void *field, double min, double max) {
        // the parsers skip the line ends, they would read the next line
        if (ctx.isValueMissing()) {
            return false;
        }

        if constexpr (std::is_array<T>::value) {
            char value[sizeof(T)] = {};
            if (!ctx.property(name, value, sizeof(value) - 1) || !ctx.result) {
                return false;
            }
            memcpy(field, value, sizeof(value));
        } else if constexpr (std::is_floating_point<T>::value) {
            float value;
            // !(a && b) is also true for NaN
            if (!ctx.property(name, value) || !ctx.result || !(value >= min && value <= max)) {
                return false;
            }
            *(T *)field = (T)value;
        } else {
            int64_t value;
            if (!ctx.property(name, value) || !ctx.result || value < min || value > max) {
                return false;
            }
            *(T *)field = (T)value;
        }
        return true;
    }
};

struct Property {
    const char *group;
    const char *name;
    size_t offset; // of the field in DeviceConfiguration
    bool (*write)(profile::WriteContext &ctx, const char *name, const void *field);
    bool (*read)(profile::ReadContext &ctx, const char *name, void *field, double min, double max);
    double min;
    double max;
};

#define FIELD_TYPE(field) FieldType<decltype(DeviceConfiguration::field)>

// a property in the natural range of its field type (false/true for bool)
#define PROPERTY(group, name, field) \
    { group, name, offsetof(DeviceConfiguration, field), &FIELD_TYPE(field)::write, &FIELD_TYPE(field)::read, FIELD_TYPE(field)::min(), FIELD_TYPE(field)::max() }

#define RANGE_PROPERTY(group, name, field, min, max) \
    { group, name, offsetof(DeviceConfiguration, field), &FIELD_TYPE(field)::write, &FIELD_TYPE(field)::read, (double)(min), (double)(max) }

// one element of an array field, not a string
#define ELEMENT_TYPE(field) FieldType<std::remove_extent_t<decltype(DeviceConfiguration::field)>>
#define ELEMENT_RANGE_PROPERTY(group, name, field, index, min, max) \
    { group, name, offsetof(DeviceConfiguration, field) + (index) * sizeof(DeviceConfiguration::field[0]), &ELEMENT_TYPE(field)::write, &ELEMENT_TYPE(field)::read, (double)(min), (double)(max) }

#define SLOT_VIEW_DISPLAY_MODE_PROPERTY(name, layout) \
    ELEMENT_RANGE_PROPERTY("slot_view", name, slotViewDisplayModes, layout, SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_NUMERIC, SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_YT_SCAN)

#define USER_SWITCH_ACTION_PROPERTY(name, switchIndex) \
    ELEMENT_RANGE_PROPERTY("user_switch", name, userSwitchActions, switchIndex, USER_SWITCH_ACTION_NONE, NUM_USER_SWITCH_ACTIONS - 1)

static const Property PROPERTIES[] = {
    // load() checks the hash format
    PROPERTY("security", "systemPasswordHash", systemPasswordHash),
    PROPERTY("security", "calibrationPasswordHash", calibrationPasswordHash),
    PROPERTY("security", "frontPanelLocked", isFrontPanelLocked),
    PROPERTY("security", "storageLocked", storageLocked),

    RANGE_PROPERTY("datetime", "format", dateTimeFormat, datetime::FORMAT_DMY_24, datetime::FORMAT_MDY_12),

    PROPERTY("profile", "autoRecallEnabled", profileAutoRecallEnabled),
    RANGE_PROPERTY("profile", "autoRecallLocation", profileAutoRecallLocation, 0, NUM_PROFILE_LOCATIONS - 1),

    PROPERTY("outputs", "protectionCouple", outputProtectionCouple),
    PROPERTY("outputs", "shutdownWhenProtectionTripped", shutdownWhenProtectionTripped),
    PROPERTY("outputs", "forceDisablingAllOutputsOnPowerUp", forceDisablingAllOutputsOnPowerUp),
    PROPERTY("outputs", "inhibitedByUser", isInhibitedByUser),

    PROPERTY("ethernet", "enabled", ethernetEnabled),
    PROPERTY("ethernet", "scpiPort", ethernetScpiPort),

    PROPERTY("mqtt", "enabled", mqttEnabled),
    PROPERTY("mqtt", "host", mqttHost),
    PROPERTY("mqtt", "port", mqttPort),
    PROPERTY("mqtt", "username", mqttUsername),
    PROPERTY("mqtt", "password", mqttPassword),
    RANGE_PROPERTY("mqtt", "period", mqttPeriod, mqtt::PERIOD_MIN, mqtt::PERIOD_MAX),

    PROPERTY("display", "on", displayState),
    RANGE_PROPERTY("display", "brightness", displayBrightness, DISPLAY_BRIGHTNESS_MIN, DISPLAY_BRIGHTNESS_MAX),
    // the number of themes is in the assets, display::getSelectedThemeIndexHook
    // checks it
    PROPERTY("display", "theme", selectedThemeIndex),
    RANGE_PROPERTY("display", "animationsDuration", animationsDuration, 0, 2),

    PROPERTY("sound", "enabled", isSoundEnabled),
    PROPERTY("sound", "clickEnabled", isClickSoundEnabled),
    RANGE_PROPERTY("sound", "output", soundOutput, sound::OUTPUT_BUZZER, sound::OUTPUT_AUDIO),
    PROPERTY("sound", "audioDevice", soundAudioDevice),

    PROPERTY("encoder", "confirmationMode", encoderConfirmationMode),
    RANGE_PROPERTY("encoder", "movingSpeedDown", encoderMovingSpeedDown, platform::encoder::MIN_MOVING_SPEED, platform::encoder::MAX_MOVING_SPEED),
    RANGE_PROPERTY("encoder", "movingSpeedUp", encoderMovingSpeedUp, platform::encoder::MIN_MOVING_SPEED, platform::encoder::MAX_MOVING_SPEED),

    USER_SWITCH_ACTION_PROPERTY("action1", 0),
    USER_SWITCH_ACTION_PROPERTY("action2", 1),
    USER_SWITCH_ACTION_PROPERTY("action3", 2),
    USER_SWITCH_ACTION_PROPERTY("action4", 3),

    RANGE_PROPERTY("fan", "mode", fanMode, FAN_MODE_AUTO, FAN_MODE_MANUAL),
    RANGE_PROPERTY("fan", "manualLevel", fanManualLevel, 0, 100),

    RANGE_PROPERTY("slot_view", "layout", slotViewLayout, SLOT_VIEW_CONFIGURATION_LAYOUT_3COLS, SLOT_VIEW_CONFIGURATION_LAYOUT_MAX),
    SLOT_VIEW_DISPLAY_MODE_PROPERTY("displayMode3Columns", SLOT_VIEW_CONFIGURATION_LAYOUT_3COLS),
    SLOT_VIEW_DISPLAY_MODE_PROPERTY("displayMode2Columns", SLOT_VIEW_CONFIGURATION_LAYOUT_2COLS),
    SLOT_VIEW_DISPLAY_MODE_PROPERTY("displayMode3Rows", SLOT_VIEW_CONFIGURATION_LAYOUT_3ROWS),
    SLOT_VIEW_DISPLAY_MODE_PROPERTY("displayMode2Rows", SLOT_VIEW_CONFIGURATION_LAYOUT_2ROWS),
    SLOT_VIEW_DISPLAY_MODE_PROPERTY("displayModeFullSize", SLOT_VIEW_CONFIGURATION_LAYOUT_MAX),
    PROPERTY("slot_view", "hideErrorSlots", slotViewHideErrorSlots),
    PROPERTY("slot_view", "hideNotificationsBar", slotViewHideNotificationsBar),
    PROPERTY("slot_view", "scrollPosition", slotViewScrollPosition),

    RANGE_PROPERTY("file_manager", "sortFilesOption", sortFilesOption, SORT_FILES_BY_NAME_ASC, SORT_FILES_BY_TIME_DESC),

    RANGE_PROPERTY("event_queue", "filter", eventQueueFilter, event_queue::EVENT_TYPE_INFO, event_queue::EVENT_TYPE_ERROR),

    PROPERTY("dlog", "saveFile", saveDlogFile),

    RANGE_PROPERTY("history_view", "timePerDivision", historyView.timePerDivision, 1e-6, 1e9),
    PROPERTY("history_view", "overlay", historyView.overlay),
    PROPERTY("history_view", "channelColors", historyView.channelColors),
    PROPERTY("history_view", "drawerIsOpen", historyView.drawerIsOpen),
    RANGE_PROPERTY("history_view", "drawerTab", historyView.drawerTab, 0, 2),

    RANGE_PROPERTY("analysis", "view", analysisView.view, 0, 2),
    PROPERTY("analysis", "drawerIsOpen", analysisView.drawerIsOpen),
    RANGE_PROPERTY("analysis", "drawerTab", analysisView.drawerTab, 0, 1),
    RANGE_PROPERTY("analysis", "window", analysisView.window, analysis::WINDOW_RECTANGULAR, analysis::WINDOW_FLAT_TOP),
    RANGE_PROPERTY("analysis", "harmonicsMethod", analysisView.harmonicsMethod, analysis::HARMONICS_FFT, analysis::HARMONICS_IEC),
    RANGE_PROPERTY("analysis", "iecValue", analysisView.iecValue, analysis::IEC_HARMONIC, analysis::IEC_GROUP),
    PROPERTY("analysis", "iecSmoothing", analysisView.iecSmoothing),
    RANGE_PROPERTY("analysis", "harmonics", analysisView.harmonics, 2, 100),
    RANGE_PROPERTY("analysis", "fundamental", analysisView.fundamental, 0, 1e6),
    PROPERTY("analysis", "thdOfTotal", analysisView.thdOfTotal),
    PROPERTY("analysis", "linearScale", analysisView.linearScale),
    PROPERTY("analysis", "logarithmicAxis", analysisView.logarithmicAxis),
    PROPERTY("analysis", "harmonicsRange", analysisView.harmonicsRange),
    RANGE_PROPERTY("analysis", "liveSampleRate", analysisView.liveSampleRate, 1, 1e6),
    RANGE_PROPERTY("analysis", "liveTime", analysisView.liveTime, 0, 1000),
    RANGE_PROPERTY("analysis", "liveAverage", analysisView.liveAverage, 0, 7),
    RANGE_PROPERTY("analysis", "limitClass", analysisView.limitClass, analysis::LIMIT_CLASS_NONE, analysis::LIMIT_CLASS_D),
    PROPERTY("analysis", "voltageSource", analysisView.voltageSource),
    PROPERTY("analysis", "voltageField", analysisView.voltageField),
    RANGE_PROPERTY("analysis", "power", analysisView.power, 0, 1e6),
    RANGE_PROPERTY("analysis", "powerFactor", analysisView.powerFactor, 0, 1),

    RANGE_PROPERTY("debug_log", "level", debugLogLevel, debug_log::LEVEL_OFF, debug_log::LEVEL_MAX),
    PROPERTY("developer", "mode", developerMode),

    PROPERTY("update", "checkEnabled", updateCheckEnabled),
    PROPERTY("update", "announced", updateAnnounced),
};

static const int NUM_ON_TIME_COUNTERS = sizeof(DeviceConfiguration::totalOnTime) / sizeof(DeviceConfiguration::totalOnTime[0]);
static_assert(NUM_ON_TIME_COUNTERS == ontime::OTHER_COUNTER, "DeviceConfiguration::totalOnTime size");
static_assert(ontime::ON_TIME_COUNTER_SLOT1 + NUM_SLOTS == NUM_ON_TIME_COUNTERS, "an on-time counter per slot");
static_assert(NUM_SLOTS <= 8, "DeviceConfiguration::slotEnabledBits size");

static bool writeProperties(profile::WriteContext &ctx, const DeviceConfiguration &conf) {
    const char *group = nullptr;
    for (auto &property : PROPERTIES) {
        if (!group || strcmp(group, property.group) != 0) {
            group = property.group;
            if (!ctx.group(group)) {
                return false;
            }
        }
        if (!property.write(ctx, property.name, (const uint8_t *)&conf + property.offset)) {
            return false;
        }
    }

    if (!ctx.group("system")) {
        return false;
    }
    WRITE_PROPERTY("onTime", conf.totalOnTime[ontime::ON_TIME_COUNTER_SYSTEM]);

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (!ctx.group("slot", slotIndex + 1)) {
            return false;
        }
        WRITE_PROPERTY("enabled", (conf.slotEnabledBits & (1 << slotIndex)) ? 1 : 0);
        WRITE_PROPERTY("onTime", conf.totalOnTime[ontime::ON_TIME_COUNTER_SLOT1 + slotIndex]);
    }

    for (int i = 0; i < MAX_ENCODER_STEPS && conf.encoderSteps[i].moduleType != 0; i++) {
        auto &entry = conf.encoderSteps[i];
        if (!ctx.group("encoder_step", i + 1)) {
            return false;
        }
        WRITE_PROPERTY("moduleType", entry.moduleType);
        WRITE_PROPERTY("field", entry.fieldName);
        WRITE_PROPERTY("step", entry.step);
        WRITE_PROPERTY("custom", entry.custom ? 1 : 0);
    }

    for (int i = 0; i < MAX_HISTORY_TRACES && conf.historyView.traces[i].source[0]; i++) {
        auto &trace = conf.historyView.traces[i];
        if (!ctx.group("history_trace", i + 1)) {
            return false;
        }
        WRITE_PROPERTY("source", trace.source);
        WRITE_PROPERTY("field", trace.field);
        WRITE_PROPERTY("color", (unsigned int)trace.color);
        WRITE_PROPERTY("customColor", trace.customColor);
        WRITE_PROPERTY("measurements", (unsigned int)trace.measurements);
    }

    for (int i = 0; i < MAX_HISTORY_SCALES && conf.historyView.scales[i].isUsed; i++) {
        auto &scale = conf.historyView.scales[i];
        if (!ctx.group("history_scale", i + 1)) {
            return false;
        }
        WRITE_PROPERTY("unit", (unsigned int)scale.unit);
        WRITE_PROPERTY("mode", (unsigned int)scale.mode);
        WRITE_PROPERTY("includeZero", scale.includeZero ? 1 : 0);
        WRITE_PROPERTY("min", scale.min);
        WRITE_PROPERTY("max", scale.max);
    }

    return true;
}

// the groups [history_trace1] ... and [history_scale1] ...
static bool readHistoryViewProperty(profile::ReadContext &ctx, DeviceConfiguration &conf, bool &valid) {
    int number;
    if (ctx.matchGroup("history_trace", number) && number >= 1 && number <= MAX_HISTORY_TRACES) {
        auto &trace = conf.historyView.traces[number - 1];
        if (ctx.matchProperty("source")) {
            valid = FieldType<decltype(trace.source)>::read(ctx, "source", trace.source, 0, 0);
        } else if (ctx.matchProperty("field")) {
            valid = FieldType<decltype(trace.field)>::read(ctx, "field", trace.field, 0, 0);
        } else if (ctx.matchProperty("color")) {
            valid = FieldType<uint8_t>::read(ctx, "color", &trace.color, 0, labels_and_colors::NUM_COLORS);
        } else if (ctx.matchProperty("customColor")) {
            valid = FieldType<decltype(trace.customColor)>::read(ctx, "customColor", trace.customColor, 0, 0);
        } else if (ctx.matchProperty("measurements")) {
            valid = FieldType<uint32_t>::read(ctx, "measurements", &trace.measurements, 0, UINT32_MAX);
        } else {
            return false;
        }
        return true;
    }
    if (ctx.matchGroup("history_scale", number) && number >= 1 && number <= MAX_HISTORY_SCALES) {
        auto &scale = conf.historyView.scales[number - 1];
        if (ctx.matchProperty("unit")) {
            valid = FieldType<uint16_t>::read(ctx, "unit", &scale.unit, 0, UINT16_MAX);
            scale.isUsed = valid;
        } else if (ctx.matchProperty("mode")) {
            valid = FieldType<uint8_t>::read(ctx, "mode", &scale.mode, dlog_file::AXIS_MODE_FULL, dlog_file::AXIS_MODE_FIXED);
        } else if (ctx.matchProperty("includeZero")) {
            valid = FieldType<bool>::read(ctx, "includeZero", &scale.includeZero, 0, 1);
        } else if (ctx.matchProperty("min")) {
            valid = FieldType<float>::read(ctx, "min", &scale.min, -FLT_MAX, FLT_MAX);
        } else if (ctx.matchProperty("max")) {
            valid = FieldType<float>::read(ctx, "max", &scale.max, -FLT_MAX, FLT_MAX);
        } else {
            return false;
        }
        return true;
    }
    return false;
}

// After the load: the complete traces and scales without gaps. False if one was
// dropped.
static bool compactHistoryView(HistoryView &view) {
    bool result = true;
    int count = 0;
    for (int i = 0; i < MAX_HISTORY_TRACES; i++) {
        if (view.traces[i].source[0] && view.traces[i].field[0]) {
            memmove(&view.traces[count++], &view.traces[i], sizeof(HistoryTrace));
        } else if (view.traces[i].source[0] || view.traces[i].field[0]) {
            result = false;
        }
    }
    memset(&view.traces[count], 0, (MAX_HISTORY_TRACES - count) * sizeof(HistoryTrace));
    count = 0;
    for (int i = 0; i < MAX_HISTORY_SCALES; i++) {
        if (view.scales[i].isUsed && (view.scales[i].mode != dlog_file::AXIS_MODE_FIXED || view.scales[i].min < view.scales[i].max)) {
            memmove(&view.scales[count++], &view.scales[i], sizeof(HistoryScale));
        }
    }
    memset(&view.scales[count], 0, (MAX_HISTORY_SCALES - count) * sizeof(HistoryScale));
    return result;
}

// the groups of the encoder steps: [encoder_step1] ... [encoder_step32]
static bool readEncoderStepProperty(profile::ReadContext &ctx, DeviceConfiguration &conf, bool &valid) {
    int number;
    if (!ctx.matchGroup("encoder_step", number) || number < 1 || number > MAX_ENCODER_STEPS) {
        return false;
    }

    auto &entry = conf.encoderSteps[number - 1];
    if (ctx.matchProperty("moduleType")) {
        valid = FieldType<uint16_t>::read(ctx, "moduleType", &entry.moduleType, 1, UINT16_MAX);
    } else if (ctx.matchProperty("field")) {
        valid = FieldType<decltype(entry.fieldName)>::read(ctx, "field", entry.fieldName, 0, 0);
    } else if (ctx.matchProperty("step")) {
        valid = FieldType<float>::read(ctx, "step", &entry.step, FLT_MIN, FLT_MAX);
    } else if (ctx.matchProperty("custom")) {
        valid = FieldType<bool>::read(ctx, "custom", &entry.custom, 0, 1);
    } else {
        return false;
    }
    return true;
}

static bool isEncoderStepComplete(const EncoderStep &entry) {
    return entry.moduleType != 0 && entry.fieldName[0] && entry.step > 0;
}

// After the load: the complete entries without gaps, one per field (the last
// one). False if an entry was dropped.
static bool compactEncoderSteps(DeviceConfiguration &conf) {
    bool result = true;
    auto *entries = conf.encoderSteps;
    int count = 0;
    for (int i = 0; i < MAX_ENCODER_STEPS; i++) {
        if (!isEncoderStepComplete(entries[i])) {
            static const EncoderStep EMPTY = {};
            if (memcmp(&entries[i], &EMPTY, sizeof(EncoderStep)) != 0) {
                debug_log::report("error", "system", -1, "%s: incomplete encoder_step%d, it is dropped", CONFIG_FILE_PATH, i + 1);
                result = false;
            }
            continue;
        }
        for (int j = 0; j < count; j++) {
            if (entries[j].moduleType == entries[i].moduleType && strcmp(entries[j].fieldName, entries[i].fieldName) == 0) {
                memmove(&entries[j], &entries[j + 1], (count - j - 1) * sizeof(EncoderStep));
                count--;
                result = false;
                break;
            }
        }
        if (count != i) {
            memmove(&entries[count], &entries[i], sizeof(EncoderStep));
        }
        count++;
    }
    memset(&entries[count], 0, (MAX_ENCODER_STEPS - count) * sizeof(EncoderStep));
    return result;
}

// After the load: an action on more than one user switch stays on the first
// one, the others get None. False if an action was removed.
static bool removeRepeatedUserSwitchActions(DeviceConfiguration &conf) {
    bool result = true;
    for (int i = 1; i < NUM_USER_SWITCHES; i++) {
        for (int j = 0; j < i; j++) {
            if (conf.userSwitchActions[i] != USER_SWITCH_ACTION_NONE && conf.userSwitchActions[i] == conf.userSwitchActions[j]) {
                debug_log::report("error", "system", -1, "%s: the action of user switch %d is the action of user switch %d, it is removed", CONFIG_FILE_PATH, i + 1, j + 1);
                conf.userSwitchActions[i] = USER_SWITCH_ACTION_NONE;
                result = false;
                break;
            }
        }
    }
    return result;
}

// the slot groups: [system], [slot1] ... [slot5]
static bool readSlotProperty(profile::ReadContext &ctx, DeviceConfiguration &conf, bool &valid) {
    uint32_t *onTime = nullptr;
    int slotIndex = -1;

    int slotNumber;
    if (ctx.matchGroup("system")) {
        onTime = &conf.totalOnTime[ontime::ON_TIME_COUNTER_SYSTEM];
    } else if (ctx.matchGroup("slot", slotNumber) && slotNumber >= 1 && slotNumber <= NUM_SLOTS) {
        slotIndex = slotNumber - 1;
        onTime = &conf.totalOnTime[ontime::ON_TIME_COUNTER_SLOT1 + slotIndex];
    } else {
        return false;
    }

    if (ctx.matchProperty("onTime")) {
        valid = FieldType<uint32_t>::read(ctx, "onTime", onTime, 0, UINT32_MAX);
        return true;
    }

    if (slotIndex != -1 && ctx.matchProperty("enabled")) {
        bool enabled;
        valid = FieldType<bool>::read(ctx, "enabled", &enabled, 0, 1);
        if (valid) {
            if (enabled) {
                conf.slotEnabledBits |= 1 << slotIndex;
            } else {
                conf.slotEnabledBits &= ~(1 << slotIndex);
            }
        }
        return true;
    }

    return false;
}

// false if the property is unknown, valid is false if its value is not valid
static bool readProperty(profile::ReadContext &ctx, DeviceConfiguration &conf, bool &valid) {
    for (auto &property : PROPERTIES) {
        if (ctx.matchGroup(property.group) && ctx.matchProperty(property.name)) {
            valid = property.read(ctx, property.name, (uint8_t *)&conf + property.offset, property.min, property.max);
            return true;
        }
    }

    return readSlotProperty(ctx, conf, valid) || readEncoderStepProperty(ctx, conf, valid) ||
        readHistoryViewProperty(ctx, conf, valid);
}

// Reads /config.txt into g_devConf. False if there is no file or it has an
// error: g_devConf then differs from the file (or may differ), so it is
// saved in the next tick.
static bool load() {
    storage::File file;
    if (!file.open(CONFIG_FILE_PATH, storage::File::MODE_READ)) {
        return false;
    }

    bool result = true;

    profile::ReadContext ctx(file);
    while (ctx.nextProperty()) {
        bool valid = true;
        if (readProperty(ctx, g_devConf, valid) && !valid) {
            debug_log::report("error", "system", -1, "%s: invalid value of %s/%s, the default is used", CONFIG_FILE_PATH, ctx.getGroupName(), ctx.getPropertyName());
            ctx.result = true;
            result = false;
        }
        // the rest of the line, or the value of an unknown property
        ctx.skipLine();
    }

    file.close();

    if (!compactEncoderSteps(g_devConf)) {
        result = false;
    }

    if (!compactHistoryView(g_devConf.historyView)) {
        result = false;
    }

    if (!removeRepeatedUserSwitchActions(g_devConf)) {
        result = false;
    }

    // a broken hash would never match
    for (auto passwordType : { PASSWORD_TYPE_SYSTEM, PASSWORD_TYPE_CALIBRATION }) {
        char *passwordHash = getPasswordHash(g_devConf, passwordType);
        if (!isPasswordHashValid(passwordHash)) {
            debug_log::report("error", "system", -1, "%s: invalid %s password hash, the default is used", CONFIG_FILE_PATH, passwordType == PASSWORD_TYPE_SYSTEM ? "system" : "calibration");
            stringCopy(passwordHash, PASSWORD_HASH_LENGTH + 1, getPasswordHash(g_defaultDevConf, passwordType));
            result = false;
        }
    }

    return result;
}

static bool writeFile(const char *path, const DeviceConfiguration &conf) {
    storage::File file;
    if (!file.open(path, storage::File::MODE_CREATE)) {
        return false;
    }

    profile::WriteContext ctx(file);
    bool result = writeProperties(ctx, conf) && ctx.flush() && file.sync();
    return file.close() && result;
}

static bool saveFile(const DeviceConfiguration &conf) {
    if (!writeFile(CONFIG_FILE_TEMP_PATH, conf)) {
        DebugLogError(debug_log::LEVEL_BASIC, "system", "cannot write %s", CONFIG_FILE_TEMP_PATH);
        return false;
    }

    std::error_code ec;
    std::filesystem::rename(storage::getRealPath(CONFIG_FILE_TEMP_PATH), storage::getRealPath(CONFIG_FILE_PATH), ec);
    if (ec) {
        DebugLogError(debug_log::LEVEL_BASIC, "system", "cannot rename %s to %s: %s", CONFIG_FILE_TEMP_PATH, CONFIG_FILE_PATH, ec.message().c_str());
        return false;
    }

    return true;
}

// the configuration in /config.txt
static DeviceConfiguration g_savedDevConf;
static bool g_initialized;

// false if the file can't be written
static bool saveIfChanged() {
    if (!g_initialized) {
        return true;
    }

    // memcmp: both structures are only copied with memcpy and their padding
    // bytes stay zero
    if (memcmp(&g_savedDevConf, &g_devConf, sizeof(DeviceConfiguration)) == 0) {
        return true;
    }

    // a copy: the other threads change g_devConf
    DeviceConfiguration conf;
    memcpy(&conf, &g_devConf, sizeof(DeviceConfiguration));

    if (!saveFile(conf)) {
        return false;
    }

    memcpy(&g_savedDevConf, &conf, sizeof(DeviceConfiguration));
    return true;
}

////////////////////////////////////////////////////////////////////////////////

void init() {
    initDefaultDevConf();
    memcpy(&g_devConf, &g_defaultDevConf, sizeof(DeviceConfiguration));

    if (load()) {
        memcpy(&g_savedDevConf, &g_devConf, sizeof(DeviceConfiguration));
    } else {
        // all zeros: differs from g_devConf, saved in the next tick
        memset(&g_savedDevConf, 0, sizeof(DeviceConfiguration));
    }

    g_initialized = true;
}

void tick(uint64_t nowMs) {
    static uint64_t nextSaveAttemptMs;
    if (nowMs < nextSaveAttemptMs) {
        return;
    }

    if (!saveIfChanged()) {
        nextSaveAttemptMs = nowMs + SAVE_RETRY_INTERVAL_MS;
    }
}

void save() {
    saveIfChanged();
}

////////////////////////////////////////////////////////////////////////////////

bool isPasswordSet(PasswordType passwordType) {
    return getPasswordHash(g_devConf, passwordType)[0] != 0;
}

bool checkPassword(PasswordType passwordType, const char *text, size_t textLength) {
    return matchPasswordHash(getPasswordHash(g_devConf, passwordType), text, textLength);
}

bool isPasswordValid(const char *text, size_t textLength, int16_t &err) {
    if (textLength < PASSWORD_MIN_LENGTH) {
        err = SCPI_ERROR_PASSWORD_TOO_SHORT;
        return false;
    }

    if (textLength > PASSWORD_MAX_LENGTH) {
        err = SCPI_ERROR_PASSWORD_TOO_LONG;
        return false;
    }

    return true;
}

void changePassword(PasswordType passwordType, const char *text, size_t textLength) {
    makePasswordHash(text, textLength, getPasswordHash(g_devConf, passwordType));

    event_queue::pushEvent(passwordType == PASSWORD_TYPE_SYSTEM ?
        event_queue::EVENT_INFO_SYSTEM_PASSWORD_CHANGED :
        event_queue::EVENT_INFO_CALIBRATION_PASSWORD_CHANGED);
}

void enableSound(bool enable) {
    g_devConf.isSoundEnabled = enable;
    event_queue::pushEvent(enable ? event_queue::EVENT_INFO_SOUND_ENABLED : event_queue::EVENT_INFO_SOUND_DISABLED);
}

bool isSoundEnabled() {
    return g_devConf.isSoundEnabled;
}

void enableClickSound(bool enable) {
    g_devConf.isClickSoundEnabled = enable;
}

bool isClickSoundEnabled() {
    return g_devConf.isClickSoundEnabled;
}

void setSoundOutput(uint8_t output) {
    g_devConf.soundOutput = output;
}

void setSoundAudioDevice(const char *name) {
    stringCopy(g_devConf.soundAudioDevice, sizeof(g_devConf.soundAudioDevice), name);
}

void enableProfileAutoRecall(bool enable) {
    g_devConf.profileAutoRecallEnabled = enable;
}

bool isProfileAutoRecallEnabled() {
    return g_devConf.profileAutoRecallEnabled;
}

void setProfileAutoRecallLocation(int location) {
    g_devConf.profileAutoRecallLocation = (int8_t)location;
    event_queue::pushEvent(event_queue::EVENT_INFO_DEFAULT_PROFILE_CHANGED_TO_0 + location);
}

int getProfileAutoRecallLocation() {
    return g_devConf.profileAutoRecallLocation;
}

unsigned int getSlotViewConfigurationLayout() {
    return g_devConf.slotViewLayout;
}

void setSlotViewConfigurationLayout(unsigned int layoutIndex) {
    g_devConf.slotViewLayout = (uint8_t)layoutIndex;
}

unsigned int getSlotViewConfigurationDisplayMode() {
    return g_devConf.slotViewDisplayModes[g_devConf.slotViewLayout];
}

void setSlotViewConfigurationDisplayMode(unsigned int displayModeIndex) {
    g_devConf.slotViewDisplayModes[g_devConf.slotViewLayout] = (uint8_t)displayModeIndex;
}

bool isVerticalSlotViewConfiguration() {
    return getSlotViewConfigurationLayout() == SLOT_VIEW_CONFIGURATION_LAYOUT_3COLS || getSlotViewConfigurationLayout() == SLOT_VIEW_CONFIGURATION_LAYOUT_2COLS;
}

unsigned int getSlotViewScrollPosition() {
    return g_devConf.slotViewScrollPosition;
}

void setSlotViewScrollPosition(unsigned int scrollPosition) {
    g_devConf.slotViewScrollPosition = (uint8_t)scrollPosition;
}

bool getSlotViewHideErrorSlots() {
    return g_devConf.slotViewHideErrorSlots;
}

void setSlotViewHideErrorSlots(bool hideErrorSlots) {
    g_devConf.slotViewHideErrorSlots = hideErrorSlots;
}

bool getSlotViewHideNotificationsBar() {
    return g_devConf.slotViewHideNotificationsBar;
}

void setSlotViewHideNotificationsBar(bool hideNotificationsBar) {
    g_devConf.slotViewHideNotificationsBar = hideNotificationsBar;
}

uint32_t readTotalOnTime(int type) {
    return type >= 0 && type < NUM_ON_TIME_COUNTERS ? g_devConf.totalOnTime[type] : 0;
}

// saved to /config.txt in the next control thread tick
bool writeTotalOnTime(int type, uint32_t time) {
    if (type < 0 || type >= NUM_ON_TIME_COUNTERS) {
        return false;
    }
    g_devConf.totalOnTime[type] = time;
    return true;
}

void enableOutputProtectionCouple(bool enable) {
    if (g_devConf.outputProtectionCouple == enable) {
        return;
    }

    g_devConf.outputProtectionCouple = enable;

    if (enable) {
        event_queue::pushEvent(event_queue::EVENT_INFO_OUTPUT_PROTECTION_COUPLED);
    } else {
        event_queue::pushEvent(event_queue::EVENT_INFO_OUTPUT_PROTECTION_DECOUPLED);
    }
}

bool isOutputProtectionCoupleEnabled() {
    return g_devConf.outputProtectionCouple;
}

void enableShutdownWhenProtectionTripped(bool enable) {
    if (g_devConf.shutdownWhenProtectionTripped == enable) {
        return;
    }

    g_devConf.shutdownWhenProtectionTripped = enable;

    if (enable) {
        event_queue::pushEvent(event_queue::EVENT_INFO_SHUTDOWN_WHEN_PROTECTION_TRIPPED_ENABLED);
    } else {
        event_queue::pushEvent(event_queue::EVENT_INFO_SHUTDOWN_WHEN_PROTECTION_TRIPPED_DISABLED);
    }
}

bool isShutdownWhenProtectionTrippedEnabled() {
    return g_devConf.shutdownWhenProtectionTripped;
}

void enableForceDisablingAllOutputsOnPowerUp(bool enable) {
    if (g_devConf.forceDisablingAllOutputsOnPowerUp == enable) {
        return;
    }

    g_devConf.forceDisablingAllOutputsOnPowerUp = enable;

    if (enable) {
        event_queue::pushEvent(event_queue::EVENT_INFO_FORCE_DISABLING_ALL_OUTPUTS_ON_POWERUP_ENABLED);
    } else {
        event_queue::pushEvent(event_queue::EVENT_INFO_FORCE_DISABLING_ALL_OUTPUTS_ON_POWERUP_DISABLED);
    }
}

bool isForceDisablingAllOutputsOnPowerUpEnabled() {
    return g_devConf.forceDisablingAllOutputsOnPowerUp;
}

void lockFrontPanel(bool lock) {
    g_rlState = lock ? RL_STATE_REMOTE : RL_STATE_LOCAL;

    if (g_devConf.isFrontPanelLocked == lock) {
        return;
    }

    g_devConf.isFrontPanelLocked = lock;

    if (lock) {
        event_queue::pushEvent(event_queue::EVENT_INFO_FRONT_PANEL_LOCKED);
    } else {
        event_queue::pushEvent(event_queue::EVENT_INFO_FRONT_PANEL_UNLOCKED);
    }
}

void setEncoderSettings(uint8_t confirmationMode, uint8_t movingSpeedDown, uint8_t movingSpeedUp) {
    g_devConf.encoderConfirmationMode = confirmationMode != 0;
    g_devConf.encoderMovingSpeedDown = movingSpeedDown;
    g_devConf.encoderMovingSpeedUp = movingSpeedUp;
}

static int findEncoderStep(uint16_t moduleType, const char *fieldName) {
    for (int i = 0; i < MAX_ENCODER_STEPS && g_devConf.encoderSteps[i].moduleType != 0; i++) {
        auto &entry = g_devConf.encoderSteps[i];
        if (entry.moduleType == moduleType && strcmp(entry.fieldName, fieldName) == 0) {
            return i;
        }
    }
    return -1;
}

static int getNumEncoderSteps() {
    int count = 0;
    while (count < MAX_ENCODER_STEPS && g_devConf.encoderSteps[count].moduleType != 0) {
        count++;
    }
    return count;
}

bool getEncoderStep(uint16_t moduleType, const char *fieldName, float &step, bool &custom) {
    int i = findEncoderStep(moduleType, fieldName);
    if (i == -1) {
        return false;
    }
    step = g_devConf.encoderSteps[i].step;
    custom = g_devConf.encoderSteps[i].custom;
    return true;
}

bool setEncoderStep(uint16_t moduleType, const char *fieldName, float step, bool custom) {
    if (moduleType == 0 || !fieldName || !*fieldName || strlen(fieldName) >= ENCODER_STEP_FIELD_NAME_SIZE) {
        return false;
    }

    // whole entries are moved and cleared: their padding stays zero (saveIfChanged
    // compares the configurations with memcmp)
    auto *entries = g_devConf.encoderSteps;
    int count = getNumEncoderSteps();

    // removed, so the one set again goes to the end
    int i = findEncoderStep(moduleType, fieldName);
    if (i != -1) {
        memmove(&entries[i], &entries[i + 1], (count - i - 1) * sizeof(EncoderStep));
        memset(&entries[--count], 0, sizeof(EncoderStep));
    }

    if (!(step > 0)) {
        return true;
    }

    // all used: the one set the longest ago is dropped
    if (count == MAX_ENCODER_STEPS) {
        memmove(&entries[0], &entries[1], (count - 1) * sizeof(EncoderStep));
        count--;
    }

    EncoderStep entry;
    memset(&entry, 0, sizeof(entry));
    entry.moduleType = moduleType;
    stringCopy(entry.fieldName, sizeof(entry.fieldName), fieldName);
    entry.step = step;
    entry.custom = custom;
    memcpy(&entries[count], &entry, sizeof(EncoderStep));

    return true;
}

void setDisplayState(unsigned newState) {
    g_devConf.displayState = newState != 0;
}

void setDisplayBrightness(uint8_t displayBrightness) {
    g_devConf.displayBrightness = displayBrightness;

    updateBrightness();
}

bool enableEthernet(bool enable) {
    if (g_devConf.ethernetEnabled != enable) {
        g_devConf.ethernetEnabled = enable;
        event_queue::pushEvent(enable ? event_queue::EVENT_INFO_ETHERNET_ENABLED
                                      : event_queue::EVENT_INFO_ETHERNET_DISABLED);
        ethernet::update();
    }
    return true;
}

bool isEthernetEnabled() {
    return g_devConf.ethernetEnabled;
}

bool setEthernetScpiPort(uint16_t scpiPort) {
    if (g_devConf.ethernetScpiPort != scpiPort) {
        g_devConf.ethernetScpiPort = scpiPort;
        ethernet::update();
    }
    return true;
}

bool setMqttSettings(bool enable, const char *host, uint16_t port, const char *username, const char *password, float period) {
    bool reconnectRequired = g_devConf.mqttEnabled != enable ||
        strcmp(g_devConf.mqttHost, host) != 0 ||
        g_devConf.mqttPort != port ||
        strcmp(g_devConf.mqttUsername, username) != 0 ||
        strcmp(g_devConf.mqttPassword, password) != 0;

    g_devConf.mqttEnabled = enable;
    stringCopy(g_devConf.mqttHost, sizeof(g_devConf.mqttHost), host);
    g_devConf.mqttPort = port;
    stringCopy(g_devConf.mqttUsername, sizeof(g_devConf.mqttUsername), username);
    stringCopy(g_devConf.mqttPassword, sizeof(g_devConf.mqttPassword), password);
    g_devConf.mqttPeriod = period;

    if (reconnectRequired) {
        mqtt::reconnect();
    }

    return true;
}

void enableMqtt(bool enable) {
    setMqttSettings(enable, g_devConf.mqttHost, g_devConf.mqttPort, g_devConf.mqttUsername, g_devConf.mqttPassword, g_devConf.mqttPeriod);
}

void setStorageLocked(bool storageLocked) {
    g_devConf.storageLocked = storageLocked;
}

bool isStorageLocked() {
    return g_devConf.storageLocked;
}

void setAnimationsDuration(float value) {
    g_devConf.animationsDuration = value;
}

void setFanMode(uint8_t fanMode) {
    g_devConf.fanMode = fanMode;
}

void setFanManualLevel(uint8_t level) {
    g_devConf.fanManualLevel = level;
}

void setDateTimeFormat(unsigned dateTimeFormat) {
    g_devConf.dateTimeFormat = (uint8_t)dateTimeFormat;
}

void setSelectedThemeIndex(uint8_t selectedThemeIndex) {
    g_devConf.selectedThemeIndex = selectedThemeIndex;
}

void setUserSwitchAction(int switchIndex, UserSwitchAction userSwitchAction) {
    g_devConf.userSwitchActions[switchIndex] = userSwitchAction;
}

void setSortFilesOption(SortFilesOption sortFilesOption) {
    g_devConf.sortFilesOption = sortFilesOption;
}

void setEventQueueFilter(int eventQueueFilter) {
    g_devConf.eventQueueFilter = eventQueueFilter;
}

void setDebugLogLevel(uint8_t debugLogLevel) {
    g_devConf.debugLogLevel = debugLogLevel;
}

void setDeveloperMode(bool developerMode) {
    g_devConf.developerMode = developerMode;
}

void setUpdateCheckEnabled(bool enable) {
    g_devConf.updateCheckEnabled = enable;
}

void setUpdateAnnounced(const char *version) {
    stringCopy(g_devConf.updateAnnounced, sizeof(g_devConf.updateAnnounced), version);
}

void setIsInhibitedByUser(int isInhibitedByUser) {
    g_devConf.isInhibitedByUser = isInhibitedByUser != 0;
}

void setHistoryView(const HistoryView &historyView) {
    memcpy(&g_devConf.historyView, &historyView, sizeof(HistoryView));
}

void setSaveDlogFile(bool saveDlogFile) {
    g_devConf.saveDlogFile = saveDlogFile;
}

void setAnalysisView(const AnalysisView &analysisView) {
    memcpy(&g_devConf.analysisView, &analysisView, sizeof(AnalysisView));
}

bool isSlotEnabled(int slotIndex) {
    return (g_devConf.slotEnabledBits & (1 << slotIndex)) != 0;
}

void setSlotEnabled(int slotIndex, bool enabled) {
    if (enabled) {
        g_devConf.slotEnabledBits |= 1 << slotIndex;
    } else {
        g_devConf.slotEnabledBits &= ~(1 << slotIndex);
    }
}

} // namespace persist_conf
} // namespace eez
