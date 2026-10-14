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

#define SLOT_VIEW_CONFIGURATION_LAYOUT_3COLS   0
#define SLOT_VIEW_CONFIGURATION_LAYOUT_2COLS   1
#define SLOT_VIEW_CONFIGURATION_LAYOUT_3ROWS   2
#define SLOT_VIEW_CONFIGURATION_LAYOUT_2ROWS   3
// the Full Size layout (one slot), not a count of layouts
#define SLOT_VIEW_CONFIGURATION_LAYOUT_MAX     4

#define SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_NUMERIC          0
#define SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_VERTICAL_BAR     1
#define SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_HORIZONTAL_BAR   2
#define SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_YT_SCROLL        3
#define SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_YT_SCAN          4

#include <stddef.h>
#include <stdint.h>

#include <bb3/storage/file_type.h>

namespace eez {
namespace persist_conf {

enum UserSwitchAction {
    USER_SWITCH_ACTION_NONE,
    USER_SWITCH_ACTION_ENCODER_STEP,
    USER_SWITCH_ACTION_SCREENSHOT,
    USER_SWITCH_ACTION_MANUAL_TRIGGER,
    USER_SWITCH_ACTION_OUTPUT_ENABLE,
    USER_SWITCH_ACTION_HOME,
    USER_SWITCH_ACTION_INHIBIT,
    USER_SWITCH_ACTION_STANDBY
};

enum PasswordType {
    PASSWORD_TYPE_SYSTEM, // front panel lock, MMEM:LOCK, SYST:PASS:NEW
    PASSWORD_TYPE_CALIBRATION
};

// A stored password: "<salt>:<hash>" in hex, the hash is SHA-256 of the salt
// followed by the password. An empty string if there is no password.
static const size_t PASSWORD_SALT_SIZE = 16;
static const size_t PASSWORD_HASH_SIZE = 32;
static const size_t PASSWORD_HASH_LENGTH = 2 * PASSWORD_SALT_SIZE + 1 + 2 * PASSWORD_HASH_SIZE;

enum DlogViewLegendViewOption {
    DLOG_VIEW_LEGEND_VIEW_OPTION_HIDDEN,
    DLOG_VIEW_LEGEND_VIEW_OPTION_FLOAT,
    DLOG_VIEW_LEGEND_VIEW_OPTION_DOCK
};

/// The device configuration. It is saved in /config.txt, in the text format
/// of the profiles: "[group]" lines and "name=value" lines (persist_conf.cpp
/// lists the groups and the names).
struct DeviceConfiguration {
    // passwords (PASSWORD_HASH_LENGTH) and locks
    char systemPasswordHash[PASSWORD_HASH_LENGTH + 1];
    char calibrationPasswordHash[PASSWORD_HASH_LENGTH + 1];
    bool isFrontPanelLocked;
    bool storageLocked;

    // date and time
    int16_t timeZone;
    uint8_t dstRule; // datetime::DstRule
    uint8_t dateTimeFormat; // datetime::Format
    bool ntpEnabled;
    char ntpServer[32 + 1];
    uint32_t ntpRefreshFrequency; // in minutes

    // profiles
    bool profileAutoRecallEnabled;
    int8_t profileAutoRecallLocation;

    // outputs
    bool outputProtectionCouple;
    bool shutdownWhenProtectionTripped;
    bool forceDisablingAllOutputsOnPowerUp;
    bool isInhibitedByUser;
    uint8_t powerLineFrequency; // 50 or 60 Hz

    // ethernet, the OS configures the network itself
    bool ethernetEnabled;
    char ethernetHostName[ETHERNET_HOST_NAME_SIZE + 1];
    uint16_t ethernetScpiPort;

    // MQTT
    bool mqttEnabled;
    char mqttHost[64 + 1];
    uint16_t mqttPort;
    char mqttUsername[32 + 1];
    char mqttPassword[32 + 1];
    float mqttPeriod; // in seconds

    // display
    bool displayState; // false: the display is off
    uint8_t displayBrightness;
    uint8_t selectedThemeIndex;
    float animationsDuration; // in seconds
    bool displayFullRedraw; // every widget is drawn in every frame

    // sound
    bool isSoundEnabled;
    bool isClickSoundEnabled;

    // encoder
    bool encoderConfirmationMode;
    uint8_t encoderMovingSpeedDown;
    uint8_t encoderMovingSpeedUp;

    UserSwitchAction userSwitchAction;

    // the slot view of the main page
    uint8_t slotViewLayout; // SLOT_VIEW_CONFIGURATION_LAYOUT_...
    uint8_t slotViewDisplayMode; // SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_...
    bool slotViewHideErrorSlots;
    bool slotViewHideNotificationsBar;
    uint8_t slotViewScrollPosition;

    // the overlay with the values of a recording (gui/overlay.cpp)
    uint8_t overlayVisibility;
    bool overlayMoved;
    int overlayXOffsetMinimized;
    int overlayYOffsetMinimized;
    int overlayXOffsetMaximized;
    int overlayYOffsetMaximized;

    SortFilesOption sortFilesOption;

    int eventQueueFilter; // event_queue::EVENT_TYPE_...

    // the DLOG view
    DlogViewLegendViewOption dlogViewLegendViewOption;
    bool dlogViewShowLabels;
    bool dlogViewDrawerIsOpen;

    uint8_t debugLogLevel; // debug_log::LEVEL_...

    // bit N: the module in the slot N + 1 is enabled
    uint8_t slotEnabledBits;

    // total on-time in minutes of ontime::Counter: the BB3+ and the slots 1-5
    uint32_t totalOnTime[6];
};

extern const DeviceConfiguration &devConf;

// At the start of the boot: the default configuration, then the properties
// in /config.txt.
void init();
// In the control thread tick: saves /config.txt when the configuration
// changed.
void tick(uint64_t nowMs);
// At shutdown.
void save();

// false if there is no password (the system password can be empty)
bool isPasswordSet(PasswordType passwordType);
// true if text is the password, or text is empty and there is no password
bool checkPassword(PasswordType passwordType, const char *text, size_t textLength);
// a new password: PASSWORD_MIN_LENGTH .. PASSWORD_MAX_LENGTH characters, err is
// SCPI_ERROR_PASSWORD_TOO_SHORT or SCPI_ERROR_PASSWORD_TOO_LONG
bool isPasswordValid(const char *text, size_t textLength, int16_t &err);
// an empty text removes the password
void changePassword(PasswordType passwordType, const char *text, size_t textLength);

void enableSound(bool enable);
bool isSoundEnabled();

void enableClickSound(bool enable);
bool isClickSoundEnabled();

bool enableEthernet(bool enable);
bool isEthernetEnabled();

void enableProfileAutoRecall(bool enable);
bool isProfileAutoRecallEnabled();
void setProfileAutoRecallLocation(int location);
int getProfileAutoRecallLocation();

unsigned int getSlotViewConfigurationLayout();
void setSlotViewConfigurationLayout(unsigned int layoutIndex);

unsigned int getSlotViewConfigurationDisplayMode();
void setSlotViewConfigurationDisplayMode(unsigned int displayModeIndex);

bool isVerticalSlotViewConfiguration();

unsigned int getSlotViewScrollPosition();
void setSlotViewScrollPosition(unsigned int scrollPosition);

bool getSlotViewHideErrorSlots();
void setSlotViewHideErrorSlots(bool hideErrorSlots);

bool getSlotViewHideNotificationsBar();
void setSlotViewHideNotificationsBar(bool hideNotificationsBar);

uint32_t readTotalOnTime(int type);
bool writeTotalOnTime(int type, uint32_t time);

void enableOutputProtectionCouple(bool enable);
bool isOutputProtectionCoupleEnabled();

void enableShutdownWhenProtectionTripped(bool enable);
bool isShutdownWhenProtectionTrippedEnabled();

void enableForceDisablingAllOutputsOnPowerUp(bool enable);
bool isForceDisablingAllOutputsOnPowerUpEnabled();

void lockFrontPanel(bool lock);

void setEncoderSettings(uint8_t confirmationMode, uint8_t movingSpeedDown, uint8_t movingSpeedUp);

void setDisplayState(unsigned state);
void setDisplayBrightness(uint8_t displayBrightness);

const char *validateEthernetHostName(const char *hostName);
bool setEthernetHostName(const char *hostName);
bool setEthernetScpiPort(uint16_t scpiPort);

void enableNtp(bool enable);
bool isNtpEnabled();
void setNtpServer(const char *ntpServer, size_t ntpServerLength);
void setNtpRefreshFrequency(uint32_t ntpRefreshFrequency);
void setNtpSettings(bool enable, const char *ntpServer, uint32_t ntpRefreshFrequency);

bool setMqttSettings(bool enable, const char *host, uint16_t port, const char *username, const char *password, float period);
void enableMqtt(bool enable);

void setStorageLocked(bool storageLocked);
bool isStorageLocked();

void setAnimationsDuration(float value);

void enableDisplayFullRedraw(bool enable);
bool isDisplayFullRedrawEnabled();

void setTimeZone(int16_t time_zone);
void setDstRule(uint8_t dstRule);
void setDateTimeFormat(unsigned dateTimeFormat);

void setSelectedThemeIndex(uint8_t selectedThemeIndex);

void setUserSwitchAction(UserSwitchAction userSwitchAction);

void setSortFilesOption(SortFilesOption sortFilesOption);

void setEventQueueFilter(int eventQueueFilter);

void setDebugLogLevel(uint8_t debugLogLevel);

void setIsInhibitedByUser(int isInhibitedByUser);

void setDlogViewLegendViewOption(DlogViewLegendViewOption dlogViewLegendViewOption);
void setDlogViewShowLabels(bool showLabels);
void setDlogViewDrawerIsOpen(bool drawerIsOpen);

bool isSlotEnabled(int slotIndex);
void setSlotEnabled(int slotIndex, bool enabled);

// returns 50 or 60
int getPowerLineFrequency();

// powerLineFrequency parameter accepts value 50 or 60
void setPowerLineFrequency(int powerLineFrequency);

void setOverlayVisibility(uint8_t overlayVisibility);
void setOverlayPositions(int xOffsetMinimized, int yOffsetMinimized, int xOffsetMaximized, int yOffsetMaximized);

} // namespace persist_conf
} // namespace eez

