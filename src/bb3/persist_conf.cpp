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


#include <assert.h>
#include <ctype.h> 


#include <bb3/system.h>
#include <bb3/tasks.h>
#include <bb3/firmware.h>
#include <bb3/platform/encoder.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/event_queue.h>
#include <bb3/serial_scpi.h>
#include <bb3/ntp.h>
#include <eez/gui/gui.h>
#include <eez/gui/thread.h>
#include <bb3/gui/document.h>
using namespace eez::gui;
using namespace eez::gui::display;

#include <bb3/ethernet_scpi.h>
#include <bb3/mqtt.h>

#include <bb3/datetime.h>
#include <bb3/ontime.h>

#include <eez/gui/widgets/yt_graph.h>

#include <bb3/fan.h>

namespace eez {
namespace persist_conf {


////////////////////////////////////////////////////////////////////////////////


////////////////////////////////////////////////////////////////////////////////

DeviceConfiguration g_devConf;
const DeviceConfiguration &devConf = g_devConf;
DeviceConfiguration g_defaultDevConf;

////////////////////////////////////////////////////////////////////////////////

void initDefaultDevConf() {
    memset(&g_defaultDevConf, 0, sizeof(g_defaultDevConf));

    // block 1
    stringCopy(g_defaultDevConf.calibrationPassword, sizeof(g_defaultDevConf.calibrationPassword), CALIBRATION_PASSWORD_DEFAULT);

    // block2

    g_defaultDevConf.timeZone = 0;
    g_defaultDevConf.dstRule = datetime::DST_RULE_OFF;

    // block 3
    g_defaultDevConf.profileAutoRecallEnabled = 1;

    g_defaultDevConf.outputProtectionCouple = 0;
    g_defaultDevConf.shutdownWhenProtectionTripped = 0;
    g_defaultDevConf.forceDisablingAllOutputsOnPowerUp = 0;

    g_defaultDevConf.profileAutoRecallLocation = 0;

    g_defaultDevConf.outputProtectionMeasureDisabled = 0;

    // block 4
    g_defaultDevConf.ethernetEnabled = 1;
    g_defaultDevConf.ethernetDhcpEnabled = 1;

    g_defaultDevConf.encoderConfirmationMode = 0;

    g_defaultDevConf.isSoundEnabled = 1;
    g_defaultDevConf.isClickSoundEnabled = 0;

    g_defaultDevConf.ethernetIpAddress = getIpAddress(192, 168, 1, 100);
    g_defaultDevConf.ethernetDns = getIpAddress(192, 168, 1, 1);
    g_defaultDevConf.ethernetGateway = getIpAddress(192, 168, 1, 1);
    g_defaultDevConf.ethernetSubnetMask = getIpAddress(255, 255, 255, 0);
    g_defaultDevConf.ethernetScpiPort = TCP_PORT;
    stringCopy(g_defaultDevConf.ntpServer, sizeof(g_defaultDevConf.ntpServer), CONF_DEFAULT_NTP_SERVER);
    
    g_defaultDevConf.displayBrightness = DISPLAY_BRIGHTNESS_DEFAULT;
    g_defaultDevConf.displayBackgroundLuminosityStep = DISPLAY_BACKGROUND_LUMINOSITY_STEP_DEFAULT;
    g_defaultDevConf.selectedThemeIndex = THEME_ID_DARK;
    g_defaultDevConf.animationsDuration = CONF_DEFAULT_ANIMATIONS_DURATION;

    g_defaultDevConf.encoderMovingSpeedDown = platform::encoder::DEFAULT_MOVING_DOWN_SPEED;
    g_defaultDevConf.encoderMovingSpeedUp = platform::encoder::DEFAULT_MOVING_UP_SPEED;

    // block 5

    // block 6
    g_defaultDevConf.displayState = 1;

    g_defaultDevConf.slotViewConfiguration = SLOT_VIEW_CONFIGURATION_LAYOUT_3COLS | SLOT_VIEW_CONFIGURATION_DISPLAY_MODE_NUMERIC;
    g_defaultDevConf.slotViewHideErrorSlots = 0;
    g_defaultDevConf.slotViewHideNotificationsBar = 0;
    g_defaultDevConf.slotViewScrollPosition = 0;

    // block 7
    g_defaultDevConf.userSwitchAction = USER_SWITCH_ACTION_NONE;
    g_defaultDevConf.sortFilesOption = SORT_FILES_BY_TIME_DESC;
    g_defaultDevConf.eventQueueFilter = event_queue::EVENT_TYPE_INFO;
    g_defaultDevConf.viewFlags.dlogViewLegendViewOption = DLOG_VIEW_LEGEND_VIEW_OPTION_DOCK;
    g_defaultDevConf.viewFlags.dlogViewShowLabels = 1;
    g_defaultDevConf.viewFlags.dlogViewDrawerIsOpen = 0;
    g_defaultDevConf.ntpRefreshFrequency = NTP_REFRESH_FREQUENCY_DEF;

    // block 8
    stringCopy(g_defaultDevConf.ethernetHostName, sizeof(g_defaultDevConf.ethernetHostName), DEFAULT_ETHERNET_HOST_NAME);
    
    g_defaultDevConf.mqttEnabled = 0;
    g_defaultDevConf.mqttPort = 1883;
    g_defaultDevConf.mqttPeriod = 15.0f;

    // block 9
    g_defaultDevConf.fanMode = FAN_MODE_AUTO;
    g_defaultDevConf.fanSpeedPercentage = 100;
    g_defaultDevConf.fanSpeedPWM = FAN_MAX_PWM;

    // block 10
    g_defaultDevConf.slotEnabledBits = 0xFF;

    // block 11
    g_defaultDevConf.debugLogLevel = 0;
}

////////////////////////////////////////////////////////////////////////////////

#define PERSIST_CONF_MAGIC 0XEF8D43B2

static bool g_persistConfValid;
static bool g_persistConfInitialized;

void setPersistConf(const uint8_t *buffer, size_t buffer_size) {
    assert(buffer_size >= sizeof(DeviceConfiguration) + 4);
    g_persistConfValid = *((uint32_t *)buffer) == PERSIST_CONF_MAGIC;
    if (g_persistConfValid) {
        memcpy(&g_devConf, buffer + 4, sizeof(DeviceConfiguration));
    }
}

bool getPersistConf(uint8_t *buffer, size_t buffer_size) {
    assert(buffer_size >= sizeof(DeviceConfiguration) + 4);
    if (!g_persistConfInitialized) {
        return false;
    }
    *((uint32_t *)buffer) = PERSIST_CONF_MAGIC;
    memcpy(buffer + 4, &g_devConf, sizeof(DeviceConfiguration));
    return true;
}

////////////////////////////////////////////////////////////////////////////////

void init() {
    initDefaultDevConf();
    if (!g_persistConfValid) {
        memcpy(&g_devConf, &g_defaultDevConf, sizeof(DeviceConfiguration));
    }
    g_persistConfInitialized = true;
}

bool isSystemPasswordValid(const char *new_password, size_t new_password_len, int16_t &err) {
    if (new_password_len < PASSWORD_MIN_LENGTH) {
        err = SCPI_ERROR_PASSWORD_TOO_SHORT;
        return false;
    }

    if (new_password_len > PASSWORD_MAX_LENGTH) {
        err = SCPI_ERROR_PASSWORD_TOO_LONG;
        return false;
    }

    return true;
}

void changeSystemPassword(const char *new_password, size_t new_password_len) {
    memset(&g_devConf.systemPassword, 0, sizeof(g_devConf.systemPassword));
    memcpy(g_devConf.systemPassword, new_password, new_password_len);
    event_queue::pushEvent(event_queue::EVENT_INFO_SYSTEM_PASSWORD_CHANGED);
}

bool isCalibrationPasswordValid(const char *new_password, size_t new_password_len, int16_t &err) {
    if (new_password_len < PASSWORD_MIN_LENGTH) {
        err = SCPI_ERROR_PASSWORD_TOO_SHORT;
        return false;
    }

    if (new_password_len > PASSWORD_MAX_LENGTH) {
        err = SCPI_ERROR_PASSWORD_TOO_LONG;
        return false;
    }

    return true;
}

void changeCalibrationPassword(const char *new_password, size_t new_password_len) {
    memset(&g_devConf.calibrationPassword, 0, sizeof(g_devConf.calibrationPassword));
    memcpy(g_devConf.calibrationPassword, new_password, new_password_len);
    event_queue::pushEvent(event_queue::EVENT_INFO_CALIBRATION_PASSWORD_CHANGED);
}

void enableSound(bool enable) {
    g_devConf.isSoundEnabled = enable ? 1 : 0;
    event_queue::pushEvent(enable ? event_queue::EVENT_INFO_SOUND_ENABLED : event_queue::EVENT_INFO_SOUND_DISABLED);
}

bool isSoundEnabled() {
    return g_devConf.isSoundEnabled ? true : false;
}

void enableClickSound(bool enable) {
    g_devConf.isClickSoundEnabled = enable ? 1 : 0;
}

bool isClickSoundEnabled() {
    return g_devConf.isClickSoundEnabled ? true : false;
}

void enableProfileAutoRecall(bool enable) {
    g_devConf.profileAutoRecallEnabled = enable ? 1 : 0;
}

bool isProfileAutoRecallEnabled() {
    return g_devConf.profileAutoRecallEnabled ? true : false;
}

void setProfileAutoRecallLocation(int location) {
    g_devConf.profileAutoRecallLocation = (int8_t)location;
    event_queue::pushEvent(event_queue::EVENT_INFO_DEFAULT_PROFILE_CHANGED_TO_0 + location);
}

int getProfileAutoRecallLocation() {
    return g_devConf.profileAutoRecallLocation;
}

unsigned int getSlotViewConfigurationLayout() {
    return g_devConf.slotViewConfiguration & 0x1F;
}

// every display mode is allowed with every layout
void setSlotViewConfigurationLayout(unsigned int layoutIndex) {
    unsigned int displayModeIndex = getSlotViewConfigurationDisplayMode();
    g_devConf.slotViewConfiguration = (displayModeIndex << 5) | layoutIndex;
}

unsigned int getSlotViewConfigurationDisplayMode() {
    return g_devConf.slotViewConfiguration >> 5;
}

void setSlotViewConfigurationDisplayMode(unsigned int displayModeIndex) {
    unsigned int layoutIndex = getSlotViewConfigurationLayout();
    g_devConf.slotViewConfiguration = (displayModeIndex << 5) | layoutIndex;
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
    return g_devConf.slotViewHideErrorSlots ? true : false;
}

void setSlotViewHideErrorSlots(bool hideErrorSlots) {
    g_devConf.slotViewHideErrorSlots = hideErrorSlots ? 1 : 0;
}

bool getSlotViewHideNotificationsBar() {
    return g_devConf.slotViewHideNotificationsBar ? true : false;
}

void setSlotViewHideNotificationsBar(bool hideNotificationsBar) {
    g_devConf.slotViewHideNotificationsBar = hideNotificationsBar ? 1 : 0;
}

////////////////////////////////////////////////////////////////////////////////

static const int NUM_ON_TIME_COUNTERS = sizeof(DeviceConfiguration::totalOnTime) / sizeof(DeviceConfiguration::totalOnTime[0]);
static_assert(NUM_ON_TIME_COUNTERS == ontime::OTHER_COUNTER, "DeviceConfiguration::totalOnTime size");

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
    unsigned outputProtectionCouple = enable ? 1 : 0;

    if (g_devConf.outputProtectionCouple != outputProtectionCouple) {
        g_devConf.outputProtectionCouple = outputProtectionCouple;

        if (g_devConf.outputProtectionCouple) {
            event_queue::pushEvent(event_queue::EVENT_INFO_OUTPUT_PROTECTION_COUPLED);
        } else {
            event_queue::pushEvent(event_queue::EVENT_INFO_OUTPUT_PROTECTION_DECOUPLED);
        }
    }
}

bool isOutputProtectionCoupleEnabled() {
    return g_devConf.outputProtectionCouple ? true : false;
}

void enableOutputProtectionMeasure(bool enable) {
    unsigned outputProtectionMeasureDisabled = enable ? 0 : 1;

    if (g_devConf.outputProtectionMeasureDisabled != outputProtectionMeasureDisabled) {
        g_devConf.outputProtectionMeasureDisabled = outputProtectionMeasureDisabled;

        if (g_devConf.outputProtectionMeasureDisabled) {
            event_queue::pushEvent(event_queue::EVENT_INFO_OUTPUT_PROTECTION_MEASURE_OFF);
        } else {
            event_queue::pushEvent(event_queue::EVENT_INFO_OUTPUT_PROTECTION_MEASURE_ON);
        }
    }
}

bool isOutputProtectionMeasureEnabled() {
    return g_devConf.outputProtectionMeasureDisabled ? false : true;
}

void enableShutdownWhenProtectionTripped(bool enable) {
    unsigned shutdownWhenProtectionTripped = enable ? 1 : 0;

    if (g_devConf.shutdownWhenProtectionTripped == shutdownWhenProtectionTripped) {
        return;
    }

    g_devConf.shutdownWhenProtectionTripped = shutdownWhenProtectionTripped;

    if (g_devConf.shutdownWhenProtectionTripped) {
        event_queue::pushEvent(event_queue::EVENT_INFO_SHUTDOWN_WHEN_PROTECTION_TRIPPED_ENABLED);
    } else {
        event_queue::pushEvent(event_queue::EVENT_INFO_SHUTDOWN_WHEN_PROTECTION_TRIPPED_DISABLED);
    }
}

bool isShutdownWhenProtectionTrippedEnabled() {
    return g_devConf.shutdownWhenProtectionTripped ? true : false;
}

void enableForceDisablingAllOutputsOnPowerUp(bool enable) {
    unsigned forceDisablingAllOutputsOnPowerUp = enable ? 1 : 0;

    if (g_devConf.forceDisablingAllOutputsOnPowerUp == forceDisablingAllOutputsOnPowerUp) {
        return;
    }

    g_devConf.forceDisablingAllOutputsOnPowerUp = forceDisablingAllOutputsOnPowerUp;

    if (g_devConf.forceDisablingAllOutputsOnPowerUp) {
        event_queue::pushEvent(event_queue::EVENT_INFO_FORCE_DISABLING_ALL_OUTPUTS_ON_POWERUP_ENABLED);
    } else {
        event_queue::pushEvent(event_queue::EVENT_INFO_FORCE_DISABLING_ALL_OUTPUTS_ON_POWERUP_DISABLED);
    }
}

bool isForceDisablingAllOutputsOnPowerUpEnabled() {
    return g_devConf.forceDisablingAllOutputsOnPowerUp ? true : false;
}

void lockFrontPanel(bool lock) {
    g_rlState = lock ? RL_STATE_REMOTE : RL_STATE_LOCAL;

    unsigned isFrontPanelLocked = lock ? 1 : 0;

    if (g_devConf.isFrontPanelLocked == isFrontPanelLocked) {
        return;
    }

    g_devConf.isFrontPanelLocked = isFrontPanelLocked;

    if (g_devConf.isFrontPanelLocked) {
        event_queue::pushEvent(event_queue::EVENT_INFO_FRONT_PANEL_LOCKED);
    } else {
        event_queue::pushEvent(event_queue::EVENT_INFO_FRONT_PANEL_UNLOCKED);
    }
}

void setEncoderSettings(uint8_t confirmationMode, uint8_t movingSpeedDown, uint8_t movingSpeedUp) {
    g_devConf.encoderConfirmationMode = confirmationMode;
    g_devConf.encoderMovingSpeedDown = movingSpeedDown;
    g_devConf.encoderMovingSpeedUp = movingSpeedUp;
}

void setDisplayState(unsigned newState) {
    g_devConf.displayState = newState;
}

void setDisplayBrightness(uint8_t displayBrightness) {
    g_devConf.displayBrightness = displayBrightness;

    updateBrightness();
}

void setDisplayBackgroundLuminosityStep(uint8_t displayBackgroundLuminosityStep) {
    g_devConf.displayBackgroundLuminosityStep = displayBackgroundLuminosityStep;

    onLuminocityChanged();
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_REFRESH_SCREEN);
}

bool enableEthernet(bool enable) {
    unsigned ethernetEnabled = enable ? 1 : 0;
    if (!g_devConf.skipEthernetSetup || g_devConf.ethernetEnabled != ethernetEnabled) {
        g_devConf.ethernetEnabled = ethernetEnabled;
        g_devConf.skipEthernetSetup = 1;
        event_queue::pushEvent(enable ? event_queue::EVENT_INFO_ETHERNET_ENABLED
                                      : event_queue::EVENT_INFO_ETHERNET_DISABLED);
        ethernet::update();
    }
    return true;
}

bool isEthernetEnabled() {
    return g_devConf.ethernetEnabled ? true : false;
}

bool isEthernetDhcpEnabled() {
    return g_devConf.ethernetDhcpEnabled ? true : false;
}

const char *validateEthernetHostName(const char *hostName) {
    if (strlen(hostName) > ETHERNET_HOST_NAME_SIZE) {
#define MSG(X) "Max. "#X" characters are allowed."
        return MSG(ETHERNET_HOST_NAME_SIZE);
#undef MSG
    }

    for (const char *p = hostName; *p; p++) {
        if (!isalnum(*p) && !(p > hostName && *p == '-')) {
            return "Valid characters are letters from a to z,\nthe digits from 0 to 9, and the hyphen(-).\nA hostname may not start with a hyphen.";
        }
    }

    return nullptr;
}

bool setEthernetHostName(const char *hostName) {
    if (!g_devConf.skipEthernetSetup || strcmp(g_devConf.ethernetHostName, hostName) != 0) {
        stringCopy(g_devConf.ethernetHostName, sizeof(g_devConf.ethernetHostName), hostName);
        g_devConf.skipEthernetSetup = 1;
        ethernet::update();
    }
    return true;
}

bool setEthernetScpiPort(uint16_t scpiPort) {
    if (!g_devConf.skipEthernetSetup || g_devConf.ethernetScpiPort != scpiPort) {
        g_devConf.ethernetScpiPort = scpiPort;
        g_devConf.skipEthernetSetup = 1;
        ethernet::update();
    }
    return true;
}

void enableNtp(bool enable) {
    g_devConf.ntpEnabled = enable ? 1 : 0;
}

bool isNtpEnabled() {
    return g_devConf.ntpEnabled ? true : false;
}

void setNtpServer(const char *ntpServer, size_t ntpServerLength) {
    memcpy(g_devConf.ntpServer, ntpServer, ntpServerLength);
    g_devConf.ntpServer[ntpServerLength] = 0;
}

void setNtpRefreshFrequency(uint32_t ntpRefreshFrequency) {
    g_devConf.ntpRefreshFrequency = ntpRefreshFrequency;
}

void setNtpSettings(bool enable, const char *ntpServer, uint32_t ntpRefreshFrequency) {
    g_devConf.ntpEnabled = enable ? 1 : 0;
    stringCopy(g_devConf.ntpServer, sizeof(g_devConf.ntpServer), ntpServer);
    g_devConf.ntpRefreshFrequency = ntpRefreshFrequency;
}

bool setMqttSettings(bool enable, const char *host, uint16_t port, const char *username, const char *password, float period) {
    bool reconnectRequired = g_devConf.mqttEnabled != enable ||
        strcmp(g_devConf.mqttHost, host) != 0 ||
        g_devConf.mqttPort != port ||
        strcmp(g_devConf.mqttUsername, username) != 0 ||
        strcmp(g_devConf.mqttPassword, password) != 0;

    g_devConf.mqttEnabled = enable ? 1 : 0;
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
    setMqttSettings(enable, persist_conf::devConf.mqttHost, persist_conf::devConf.mqttPort, persist_conf::devConf.mqttUsername, persist_conf::devConf.mqttPassword, persist_conf::devConf.mqttPeriod);
}

void setSdLocked(bool sdLocked) {
    g_devConf.sdLocked = sdLocked ? 1 : 0;
}

bool isSdLocked() {
    return g_devConf.sdLocked ? true : false;
}

void setAnimationsDuration(float value) {
    g_devConf.animationsDuration = value;
}

void setFanSettings(uint8_t fanMode, uint8_t fanSpeedPercentage, uint8_t fanSpeedPWM) {
    g_devConf.fanMode = fanMode;
    g_devConf.fanSpeedPercentage = fanSpeedPercentage;
    g_devConf.fanSpeedPWM = fanSpeedPWM;
}

void setTimeZone(int16_t timeZone) {
    g_devConf.timeZone = timeZone;
}

void setDstRule(uint8_t dstRule) {
    g_devConf.dstRule = dstRule;
}

void setDateTimeFormat(unsigned dateTimeFormat) {
    g_devConf.dateTimeFormat = dateTimeFormat;
}

void setSelectedThemeIndex(uint8_t selectedThemeIndex) {
    g_devConf.selectedThemeIndex = selectedThemeIndex;
}

void setUserSwitchAction(UserSwitchAction userSwitchAction) {
    g_devConf.userSwitchAction = userSwitchAction;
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

void setIsInhibitedByUser(int isInhibitedByUser) {
    g_devConf.isInhibitedByUser = isInhibitedByUser;
}

void setDlogViewLegendViewOption(DlogViewLegendViewOption dlogViewLegendViewOption) {
    g_devConf.viewFlags.dlogViewLegendViewOption = dlogViewLegendViewOption;
}

void setDlogViewShowLabels(bool showLabels) {
    g_devConf.viewFlags.dlogViewShowLabels = showLabels;
}

void setDlogViewDrawerIsOpen(bool drawerIsOpen) {
    g_devConf.viewFlags.dlogViewDrawerIsOpen = drawerIsOpen;
}

bool isSlotEnabled(int slotIndex) {
    return (devConf.slotEnabledBits & (1 << slotIndex)) != 0;
}

void setSlotEnabled(int slotIndex, bool enabled) {
    if (enabled) {
        g_devConf.slotEnabledBits |= 1 << slotIndex;
    } else {
        g_devConf.slotEnabledBits &= ~(1 << slotIndex);
    }
}

int getPowerLineFrequency() {
    return g_devConf.powerLineFrequencyMode == 0 ? 50 : 60;
}

void setPowerLineFrequency(int powerLineFrequency) {
    if (powerLineFrequency == 50) {
        g_devConf.powerLineFrequencyMode = 0;
    } else if (powerLineFrequency == 60) {
        g_devConf.powerLineFrequencyMode = 1;
    }
}

void setOverlayVisibility(uint8_t overlayVisibility) {
	g_devConf.overlayVisibility = overlayVisibility;
}

void setOverlayPositions(int xOffsetMinimized, int yOffsetMinimized, int xOffsetMaximized, int yOffsetMaximized) {
	g_devConf.overlayMoved = true;
    g_devConf.overlayXOffsetMinimized = xOffsetMinimized;
    g_devConf.overlayYOffsetMinimized = yOffsetMinimized;
    g_devConf.overlayXOffsetMaximized = xOffsetMaximized;
    g_devConf.overlayYOffsetMaximized = yOffsetMaximized;
}

} // namespace persist_conf
} // namespace eez
