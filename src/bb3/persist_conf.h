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
#define SLOT_VIEW_CONFIGURATION_NUM_LAYOUTS    5

// Every layout has its own display mode. For BAR the module chooses the
// direction of the bars by its slot view page (vertical bars in
// slot_view_vert, horizontal in slot_view_horz and slot_view_max).
#define SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_NUMERIC     0
#define SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_BAR         1
#define SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_YT_SCROLL   2
#define SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_YT_SCAN     3

#include <stddef.h>
#include <stdint.h>

#include <bb3/storage/file_type.h>

namespace eez {
namespace persist_conf {

// the longest name of an audio output (soundAudioDevice)
static const int SOUND_AUDIO_DEVICE_MAX_LENGTH = 127;

// the user switches beside the display, numbered 1 to 4 from the top
static const int NUM_USER_SWITCHES = 4;

// The action of a user switch. Each action but None is on one user switch at
// most. The order is the order of the options (USER_SWITCH_ACTIONS of the
// project).
enum UserSwitchAction {
    USER_SWITCH_ACTION_NONE,
    USER_SWITCH_ACTION_MAIN_MENU,
    USER_SWITCH_ACTION_SLOT_VIEW_CONFIGURATION,
    USER_SWITCH_ACTION_MODULE_SETTINGS,
    USER_SWITCH_ACTION_HOME,
    USER_SWITCH_ACTION_ENCODER_STEP,
    USER_SWITCH_ACTION_SCREENSHOT,
    USER_SWITCH_ACTION_MANUAL_TRIGGER,
    USER_SWITCH_ACTION_OUTPUT_ENABLE,
    USER_SWITCH_ACTION_INHIBIT,
    USER_SWITCH_ACTION_STANDBY,
    NUM_USER_SWITCH_ACTIONS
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

// The encoder step of a module field (edit_mode_step), for all the modules of
// the type: a step chosen from its steps or a custom step. A free entry has
// moduleType 0 (MODULE_TYPE_NONE).
static const int MAX_ENCODER_STEPS = 32;
static const size_t ENCODER_STEP_FIELD_NAME_SIZE = 48;

struct EncoderStep {
    uint16_t moduleType;
    char fieldName[ENCODER_STEP_FIELD_NAME_SIZE];
    float step;
    bool custom;
};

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

    // date and time (the clock and the time zone are those of the OS)
    uint8_t dateTimeFormat; // datetime::Format

    // profiles
    bool profileAutoRecallEnabled;
    int8_t profileAutoRecallLocation;

    // outputs
    bool outputProtectionCouple;
    bool shutdownWhenProtectionTripped;
    bool forceDisablingAllOutputsOnPowerUp;
    bool isInhibitedByUser;

    // ethernet, the OS configures the network itself (also the host name)
    bool ethernetEnabled;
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

    // sound
    bool isSoundEnabled;
    bool isClickSoundEnabled;
    uint8_t soundOutput; // sound::Output (bb3/sound.h)
    // the audio output for sound::OUTPUT_AUDIO, the name the OS gives it, ""
    // for the default output
    char soundAudioDevice[SOUND_AUDIO_DEVICE_MAX_LENGTH + 1];

    // encoder
    bool encoderConfirmationMode;
    uint8_t encoderMovingSpeedDown;
    uint8_t encoderMovingSpeedUp;
    // the used entries first, the most recently set one last
    EncoderStep encoderSteps[MAX_ENCODER_STEPS];

    UserSwitchAction userSwitchActions[NUM_USER_SWITCHES];

    // the fan (fan.h)
    uint8_t fanMode; // FAN_MODE_AUTO or FAN_MODE_MANUAL
    uint8_t fanManualLevel; // in %

    // the slot view of the main page
    uint8_t slotViewLayout; // SLOT_VIEW_CONFIGURATION_LAYOUT_...
    // SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_... by SLOT_VIEW_CONFIGURATION_LAYOUT_...
    uint8_t slotViewDisplayModes[SLOT_VIEW_CONFIGURATION_NUM_LAYOUTS];
    bool slotViewHideErrorSlots;
    bool slotViewHideNotificationsBar;
    uint8_t slotViewScrollPosition;

    SortFilesOption sortFilesOption;

    int eventQueueFilter; // event_queue::EVENT_TYPE_...

    // the DLOG view
    DlogViewLegendViewOption dlogViewLegendViewOption;
    bool dlogViewShowLabels;
    // the traces have the channel colors instead of the field colors
    bool dlogViewChannelColors;
    bool dlogViewDrawerIsOpen;

    uint8_t debugLogLevel; // debug_log::LEVEL_...

    // For the development of modules: SYSTem:UPDate:MODule, any firmware in any
    // slot (system_update.h).
    bool developerMode;

    // the daily check for a new version of BB3+, and the version that was already
    // announced on the display (system_update/software_update.h)
    bool updateCheckEnabled;
    char updateAnnounced[48 + 1];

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

// Only by sound::setOutput and sound::setAudioDevice: the sounds are played in
// other threads.
void setSoundOutput(uint8_t output);
void setSoundAudioDevice(const char *name);

bool enableEthernet(bool enable);
bool isEthernetEnabled();

void enableProfileAutoRecall(bool enable);
bool isProfileAutoRecallEnabled();
void setProfileAutoRecallLocation(int location);
int getProfileAutoRecallLocation();

unsigned int getSlotViewConfigurationLayout();
void setSlotViewConfigurationLayout(unsigned int layoutIndex);

// the display mode of the present layout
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

// The encoder step of the field of the modules of the type, false if none.
bool getEncoderStep(uint16_t moduleType, const char *fieldName, float &step, bool &custom);
// Step 0 removes it. With all the entries used, the one set the longest ago is
// dropped. False if the field name is too long to keep.
bool setEncoderStep(uint16_t moduleType, const char *fieldName, float step, bool custom);

void setDisplayState(unsigned state);
void setDisplayBrightness(uint8_t displayBrightness);

bool setEthernetScpiPort(uint16_t scpiPort);

bool setMqttSettings(bool enable, const char *host, uint16_t port, const char *username, const char *password, float period);
void enableMqtt(bool enable);

void setStorageLocked(bool storageLocked);
bool isStorageLocked();

void setAnimationsDuration(float value);

// FAN_MODE_AUTO or FAN_MODE_MANUAL (fan.h)
void setFanMode(uint8_t fanMode);
// 0 .. 100 %
void setFanManualLevel(uint8_t level);

void setDateTimeFormat(unsigned dateTimeFormat);

void setSelectedThemeIndex(uint8_t selectedThemeIndex);

void setUserSwitchAction(int switchIndex, UserSwitchAction userSwitchAction);

void setSortFilesOption(SortFilesOption sortFilesOption);

void setEventQueueFilter(int eventQueueFilter);

void setDebugLogLevel(uint8_t debugLogLevel);

void setDeveloperMode(bool developerMode);

void setUpdateCheckEnabled(bool enable);
void setUpdateAnnounced(const char *version);

void setIsInhibitedByUser(int isInhibitedByUser);

void setDlogViewLegendViewOption(DlogViewLegendViewOption dlogViewLegendViewOption);
void setDlogViewShowLabels(bool showLabels);
void setDlogViewChannelColors(bool channelColors);
void setDlogViewDrawerIsOpen(bool drawerIsOpen);

bool isSlotEnabled(int slotIndex);
void setSlotEnabled(int slotIndex, bool enabled);

} // namespace persist_conf
} // namespace eez

