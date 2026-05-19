/*
 * EEZ Modular Firmware
 * Copyright (C) 2015-present, Envox d.o.o.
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
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <eez/conf-internal.h>

#include <eez/conf-internal.h>

#include <assert.h>
#include <ctype.h> 

#if defined(EEZ_PLATFORM_STM32)
#include <main.h>
#endif

#include <eez/core/eeprom.h>

#include <bb3/system.h>
#include <bb3/usb.h>
#include <bb3/tasks.h>
#include <bb3/psu/psu.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/mcu/encoder.h>
#include <bb3/bp3c/eeprom.h>
#include <bb3/psu/dlog_record.h>
#include <bb3/psu/event_queue.h>
#include <bb3/psu/serial_psu.h>
#include <bb3/psu/calibration.h>
#include <bb3/psu/ntp.h>
#if OPTION_ENCODER
#include <bb3/mcu/encoder.h>
#endif
#if OPTION_DISPLAY
#include <eez/gui/gui.h>
#include <eez/gui/thread.h>
#include <bb3/gui/document.h>
using namespace eez::gui;
using namespace eez::gui::display;
#endif

#if OPTION_ETHERNET
#include <bb3/psu/ethernet_scpi.h>
#include <bb3/mqtt.h>
#endif

#include <bb3/psu/datetime.h>
#include <bb3/psu/ontime.h>

#include <eez/gui/widgets/yt_graph.h>

#include <bb3/aux_ps/fan.h>

namespace eez {
namespace psu {
namespace persist_conf {

#define CONF_MAX_NUMBER_OF_SAVE_ERRORS_ALLOWED 2

////////////////////////////////////////////////////////////////////////////////

static const uint16_t MODULE_CONF_VERSION = 1;

////////////////////////////////////////////////////////////////////////////////

EXTRAM_DATA DeviceConfiguration g_devConf;
const DeviceConfiguration &devConf = g_devConf;
EXTRAM_DATA DeviceConfiguration g_defaultDevConf;

////////////////////////////////////////////////////////////////////////////////

void getSystemDerivedMacAddress(uint8_t *macAddress) {
#if defined(EEZ_PLATFORM_STM32)
    uint32_t idw0 = HAL_GetUIDw0();
    uint32_t idw1 = HAL_GetUIDw1();
    uint32_t idw2 = HAL_GetUIDw2();

    uint8_t *pIdw0 = (uint8_t *)&idw0;
    uint8_t *pIdw1 = (uint8_t *)&idw1;
    uint8_t *pIdw2 = (uint8_t *)&idw2;


    macAddress[0] = pIdw0[0] ^ pIdw1[0] ^ pIdw2[3] ^ pIdw2[0];
    macAddress[1] = pIdw0[1] ^ pIdw1[3] ^ pIdw2[2] ^ pIdw2[1];
    macAddress[2] = pIdw0[2] ^ pIdw1[1] ^ pIdw2[1] ^ pIdw0[2];
    macAddress[3] = pIdw0[3] ^ pIdw1[2] ^ pIdw2[0] ^ pIdw0[3];
    macAddress[4] = pIdw0[0] ^ pIdw1[2] ^ pIdw2[3] ^ pIdw1[3];
    macAddress[5] = pIdw0[1] ^ pIdw1[1] ^ pIdw2[2] ^ pIdw1[0];
#endif

#if defined(EEZ_PLATFORM_SIMULATOR) || EEZ_PLATFORM_CM5_RASPI
    macAddress[0] = 0;
    macAddress[1] = 0;
    macAddress[2] = 0;
    macAddress[3] = 0;
    macAddress[4] = 0;
    macAddress[5] = 0;
#endif

    macAddress[0] |= 0x02; // Locally administered
    macAddress[0] &= 0xFE; // Unicast
}

void initDefaultDevConf() {
    memset(&g_defaultDevConf, 0, sizeof(g_defaultDevConf));

    // block 1
    stringCopy(g_defaultDevConf.calibrationPassword, sizeof(g_defaultDevConf.calibrationPassword), CALIBRATION_PASSWORD_DEFAULT);

    // block2
    g_defaultDevConf.dateValid = 0;
    g_defaultDevConf.timeValid = 0;
    g_defaultDevConf.dst = 0;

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
    g_defaultDevConf.usbMode = USB_MODE_DEVICE;

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)
    g_defaultDevConf.ethernetEnabled = 1;
#else
    g_defaultDevConf.ethernetEnabled = 0;
#endif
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
    
    uint8_t macAddress[6];
    getSystemDerivedMacAddress(macAddress);
    memcpy(g_defaultDevConf.ethernetMacAddress, macAddress, 6);

    g_defaultDevConf.displayBrightness = DISPLAY_BRIGHTNESS_DEFAULT;
    g_defaultDevConf.displayBackgroundLuminosityStep = DISPLAY_BACKGROUND_LUMINOSITY_STEP_DEFAULT;
    g_defaultDevConf.selectedThemeIndex = THEME_ID_DARK;
    g_defaultDevConf.animationsDuration = CONF_DEFAULT_ANIMATIONS_DURATION;

    g_defaultDevConf.encoderMovingSpeedDown = mcu::encoder::DEFAULT_MOVING_DOWN_SPEED;
    g_defaultDevConf.encoderMovingSpeedUp = mcu::encoder::DEFAULT_MOVING_UP_SPEED;

    // block 5

    // block 6
    g_defaultDevConf.displayState = 1;
    g_defaultDevConf.channelsViewMode = 0;
    g_defaultDevConf.maxSlotIndex = 0;
    g_defaultDevConf.maxSubchannelIndex = 0;
    g_defaultDevConf.channelsViewModeInMax = 0;

    g_defaultDevConf.ytGraphUpdateMethod = YT_GRAPH_UPDATE_METHOD_SCROLL;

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
}

////////////////////////////////////////////////////////////////////////////////

#define PERSIST_CONF_MAGIC 0XEF8D43B2

static bool g_persistConfValid;
static bool g_persistConfInitialized;

void setPersistConf(const uint8_t *buffer, size_t buffer_size) {
    assert(buffer_size >= sizeof(DeviceConfiguration));
    g_persistConfValid = *((uint32_t *)buffer) == PERSIST_CONF_MAGIC;
    if (g_persistConfValid) {
        memcpy(&g_devConf, buffer + 4, sizeof(DeviceConfiguration));
    }
}

void getPersistConf(uint8_t *buffer, size_t buffer_size) {
    assert(buffer_size >= sizeof(DeviceConfiguration));
    if (g_persistConfInitialized) {
        *((uint32_t *)buffer) = PERSIST_CONF_MAGIC;
        memcpy(buffer + 4, &g_devConf, sizeof(DeviceConfiguration));
    }
}

////////////////////////////////////////////////////////////////////////////////

void init() {
    initDefaultDevConf();
    if (!g_persistConfValid) {
        memcpy(&g_devConf, &g_defaultDevConf, sizeof(DeviceConfiguration));
    }
    g_persistConfInitialized = true;
}

void initChannels() {
    // load channels calibration parameters
    for (int i = 0; i < CH_NUM; ++i) {
        int slotIndex, subchannelIndex;
        channel_dispatcher::getSlotAndSubchannelIndexFromChannelIndex(i, slotIndex, subchannelIndex);
        CalibrationConfiguration calConf = {};
        loadChannelCalibrationConfiguration(SlotAndSubchannelIndex{(uint8_t)slotIndex, (uint8_t)subchannelIndex}, calConf);
        channel_dispatcher::setCalibrationConfiguration(SlotAndSubchannelIndex{(uint8_t)slotIndex, (uint8_t)subchannelIndex}, calConf, nullptr);
    }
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

bool readSystemDate(uint8_t &year, uint8_t &month, uint8_t &day) {
    if (g_devConf.dateValid) {
        year = g_devConf.dateYear;
        month = g_devConf.dateMonth;
        day = g_devConf.dateDay;
        return true;
    }
    return false;
}

bool isDst() {
    return datetime::isDst(
        datetime::makeTime(
            2000 + g_devConf.dateYear,
            g_devConf.dateMonth,
            g_devConf.dateDay,
            g_devConf.timeHour,
            g_devConf.timeMinute,
            g_devConf.timeSecond
        ),
        (datetime::DstRule)g_devConf.dstRule
    );
}

void setDst(unsigned dst) {
    if (dst == 0) {
        g_devConf.dst = 0;
    } else if (dst == 1) {
        g_devConf.dst = 1;
    } else {
        g_devConf.dst = isDst();
    }
}

void writeSystemDate(uint8_t year, uint8_t month, uint8_t day, unsigned dst) {
    g_devConf.dateYear = year;
    g_devConf.dateMonth = month;
    g_devConf.dateDay = day;

    g_devConf.dateValid = 1;

    setDst(dst);
}

bool readSystemTime(uint8_t &hour, uint8_t &minute, uint8_t &second) {
    if (g_devConf.timeValid) {
        hour = g_devConf.timeHour;
        minute = g_devConf.timeMinute;
        second = g_devConf.timeSecond;
        return true;
    }
    return false;
}

void writeSystemTime(uint8_t hour, uint8_t minute, uint8_t second, unsigned dst) {
    g_devConf.timeHour = hour;
    g_devConf.timeMinute = minute;
    g_devConf.timeSecond = second;

    g_devConf.timeValid = 1;

    setDst(dst);
}

void writeSystemDateTime(uint8_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute,
                         uint8_t second, unsigned dst) {
    g_devConf.dateYear = year;
    g_devConf.dateMonth = month;
    g_devConf.dateDay = day;

    g_devConf.dateValid = 1;

    g_devConf.timeHour = hour;
    g_devConf.timeMinute = minute;
    g_devConf.timeSecond = second;

    g_devConf.timeValid = 1;

    setDst(dst);
}

void enableProfileAutoRecall(bool enable) {
    g_devConf.profileAutoRecallEnabled = enable ? 1 : 0;
}

bool isProfileAutoRecallEnabled() {
    return g_devConf.profileAutoRecallEnabled ? true : false;
}

void setProfileAutoRecallLocation(int location) {
    g_devConf.profileAutoRecallLocation = (int8_t)location;
    event_queue::pushEvent(event_queue::EVENT_INFO_DEFAULE_PROFILE_CHANGED_TO_0 + location);
}

int getProfileAutoRecallLocation() {
    return g_devConf.profileAutoRecallLocation;
}

void setChannelsViewMode(unsigned int channelsViewMode) {
    uint8_t ytGraphUpdateMethod = g_devConf.ytGraphUpdateMethod;

    if (channelsViewMode == CHANNELS_VIEW_MODE_YT) {
        ytGraphUpdateMethod = YT_GRAPH_UPDATE_METHOD_SCROLL;
    } else if (channelsViewMode == CHANNELS_VIEW_MODE_YT + 1) {
        if (ytGraphUpdateMethod == YT_GRAPH_UPDATE_METHOD_SCROLL) {
            channelsViewMode = CHANNELS_VIEW_MODE_YT;
            ytGraphUpdateMethod = YT_GRAPH_UPDATE_METHOD_SCAN_LINE;
        } else {
            channelsViewMode = CHANNELS_VIEW_MODE_NUMERIC;
        }
    }

    g_devConf.channelsViewMode = channelsViewMode;
    g_devConf.ytGraphUpdateMethod = ytGraphUpdateMethod;
}

unsigned int getChannelsViewMode() {
    if (g_devConf.channelsViewMode == CHANNELS_VIEW_MODE_YT && g_devConf.ytGraphUpdateMethod == YT_GRAPH_UPDATE_METHOD_SCAN_LINE) {
        return CHANNELS_VIEW_MODE_YT + 1;
    }
    return g_devConf.channelsViewMode;
}

void setChannelsViewModeInMax(unsigned int channelsViewModeInMax) {
    uint8_t ytGraphUpdateMethod = g_devConf.ytGraphUpdateMethod;

    if (channelsViewModeInMax == CHANNELS_VIEW_MODE_IN_MAX_YT) {
        ytGraphUpdateMethod = YT_GRAPH_UPDATE_METHOD_SCROLL;
    } else if (channelsViewModeInMax == CHANNELS_VIEW_MODE_IN_MAX_YT + 1) {
        if (ytGraphUpdateMethod == YT_GRAPH_UPDATE_METHOD_SCROLL) {
            channelsViewModeInMax = CHANNELS_VIEW_MODE_IN_MAX_YT;
            ytGraphUpdateMethod = YT_GRAPH_UPDATE_METHOD_SCAN_LINE;
        } else {
            channelsViewModeInMax = CHANNELS_VIEW_MODE_IN_MAX_NUMERIC;
        }
    }

    g_devConf.channelsViewModeInMax = channelsViewModeInMax;
    g_devConf.ytGraphUpdateMethod = ytGraphUpdateMethod;
}

void toggleChannelsViewMode() {
    if (isMaxView()) {
        if (CH_NUM > 0) {
            setChannelsViewModeInMax(g_devConf.channelsViewModeInMax + 1);
        }
    } else {
        if (CH_NUM > 0) {
            setChannelsViewMode(g_devConf.channelsViewMode + 1);
        } else {
            if (g_devConf.channelsViewMode == CHANNELS_VIEW_MODE_NUMERIC) {
                setChannelsViewMode(CHANNELS_VIEW_MODE_HORZ_BAR);
            } else {
                setChannelsViewMode(CHANNELS_VIEW_MODE_NUMERIC);
            }
        }
    }
}

bool isMaxView() {
    return getMaxSlotIndex() >= 0;
}

int getMaxSlotIndex() {
    return g_devConf.maxSlotIndex - 1;
}

void setMaxSlotIndex(int slotIndex) {
    g_devConf.maxSlotIndex = slotIndex + 1;
    g_devConf.maxSubchannelIndex = 0;
}

int getMaxSubchannelIndex() {
    return g_devConf.maxSubchannelIndex;
}

void toggleMaxSlotIndex(int slotIndex) {
    if (isMaxView() && slotIndex == getMaxSlotIndex()) {
        g_devConf.maxSlotIndex = 0;
        g_devConf.maxSubchannelIndex = 0;
    } else {
        setMaxSlotIndex(slotIndex);
    }
}

int getMaxChannelIndex() {
    int maxSlotIndex = getMaxSlotIndex();
    return channel_dispatcher::isPowerChannel(SlotAndSubchannelIndex{(uint8_t)maxSlotIndex}) ? channel_dispatcher::getChannelIndex(SlotAndSubchannelIndex{(uint8_t)maxSlotIndex}) + g_devConf.maxSubchannelIndex : -1;
}

void setMaxChannelIndex(int channelIndex) {
    int slotIndex, subchannelIndex;
    channel_dispatcher::getSlotAndSubchannelIndexFromChannelIndex(channelIndex, slotIndex, subchannelIndex);
    g_devConf.maxSlotIndex = slotIndex + 1;
    g_devConf.maxSubchannelIndex = subchannelIndex;
}

void toggleMaxChannelIndex(int channelIndex) {
    if (isMaxView() && channelIndex == getMaxChannelIndex()) {
        g_devConf.maxSlotIndex = 0;
        g_devConf.maxSubchannelIndex = 0;
    } else {
        setMaxChannelIndex(channelIndex);
    }
}

////////////////////////////////////////////////////////////////////////////////

uint32_t readTotalOnTime(int type) {
    // no valid time stored
    return 0;
}

bool writeTotalOnTime(int type, uint32_t time) {
    return false;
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

#if OPTION_DISPLAY
    updateBrightness();
#endif
}

void setDisplayBackgroundLuminosityStep(uint8_t displayBackgroundLuminosityStep) {
    g_devConf.displayBackgroundLuminosityStep = displayBackgroundLuminosityStep;

#if OPTION_DISPLAY
    onLuminocityChanged();
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_REFRESH_SCREEN);
#endif
}

void setUsbMode(int usbMode) {
    g_devConf.usbMode = usbMode;
}

int getUsbMode() {
    // return g_devConf.usbMode;
    return USB_MODE_DEVICE;
}

bool enableEthernet(bool enable) {
#if OPTION_ETHERNET
    unsigned ethernetEnabled = enable ? 1 : 0;
    if (!g_devConf.skipEthernetSetup || g_devConf.ethernetEnabled != ethernetEnabled) {
        g_devConf.ethernetEnabled = ethernetEnabled;
        g_devConf.skipEthernetSetup = 1;
        event_queue::pushEvent(enable ? event_queue::EVENT_INFO_ETHERNET_ENABLED
                                      : event_queue::EVENT_INFO_ETHERNET_DISABLED);
        ethernet::update();
    }
    return true;
#else
    return false;
#endif
}

bool isEthernetEnabled() {
    return g_devConf.ethernetEnabled ? true : false;
}

bool enableEthernetDhcp(bool enable) {
#if OPTION_ETHERNET
    unsigned ethernetDhcpEnabled = enable ? 1 : 0;
    if (!g_devConf.skipEthernetSetup ||
        g_devConf.ethernetDhcpEnabled != ethernetDhcpEnabled) {
        g_devConf.ethernetDhcpEnabled = ethernetDhcpEnabled;
        g_devConf.skipEthernetSetup = 1;
        ethernet::update();
    }
    return true;
#else
    return false;
#endif
}

bool isEthernetDhcpEnabled() {
    return g_devConf.ethernetDhcpEnabled ? true : false;
}

bool setEthernetMacAddress(uint8_t macAddress[]) {
#if OPTION_ETHERNET
    if (!g_devConf.skipEthernetSetup ||
        memcmp(g_devConf.ethernetMacAddress, macAddress, 6) != 0) {
        memcpy(g_devConf.ethernetMacAddress, macAddress, 6);
        g_devConf.skipEthernetSetup = 1;
        ethernet::update();
    }
    return true;
#else
    return false;
#endif
}

bool setEthernetIpAddress(uint32_t ipAddress) {
#if OPTION_ETHERNET
    if (!g_devConf.skipEthernetSetup || g_devConf.ethernetIpAddress != ipAddress) {
        g_devConf.ethernetIpAddress = ipAddress;
        g_devConf.skipEthernetSetup = 1;
        ethernet::update();
    }
    return true;
#else
    return false;
#endif
}

bool setEthernetDns(uint32_t dns) {
#if OPTION_ETHERNET
    if (!g_devConf.skipEthernetSetup || g_devConf.ethernetDns != dns) {
        g_devConf.ethernetDns = dns;
        g_devConf.skipEthernetSetup = 1;
        ethernet::update();
    }
    return true;
#else
    return false;
#endif
}

bool setEthernetGateway(uint32_t gateway) {
#if OPTION_ETHERNET
    if (!g_devConf.skipEthernetSetup || g_devConf.ethernetGateway != gateway) {
        g_devConf.ethernetGateway = gateway;
        g_devConf.skipEthernetSetup = 1;
        ethernet::update();
    }
    return true;
#else
    return false;
#endif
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
#if OPTION_ETHERNET
    if (!g_devConf.skipEthernetSetup) {
        stringCopy(g_devConf.ethernetHostName, sizeof(g_devConf.ethernetHostName), hostName);
        g_devConf.skipEthernetSetup = 1;
        ethernet::update();
    }
    return true;
#else
    return false;
#endif
}

bool setEthernetSubnetMask(uint32_t subnetMask) {
#if OPTION_ETHERNET
    if (!g_devConf.skipEthernetSetup || g_devConf.ethernetSubnetMask != subnetMask) {
        g_devConf.ethernetSubnetMask = subnetMask;
        g_devConf.skipEthernetSetup = 1;
        ethernet::update();
    }
    return true;
#else
    return false;
#endif
}

bool setEthernetScpiPort(uint16_t scpiPort) {
#if OPTION_ETHERNET
    if (!g_devConf.skipEthernetSetup || g_devConf.ethernetScpiPort != scpiPort) {
        g_devConf.ethernetScpiPort = scpiPort;
        g_devConf.skipEthernetSetup = 1;
        ethernet::update();
    }
    return true;
#else
    return false;
#endif
}

bool setEthernetSettings(bool enable, bool dhcpEnable, uint32_t ipAddress, uint32_t dns,
                         uint32_t gateway, uint32_t subnetMask, uint16_t scpiPort,
                         uint8_t *macAddress, const char *hostName) {
#if OPTION_ETHERNET
    unsigned ethernetEnabled = enable ? 1 : 0;
    unsigned ethernetDhcpEnabled = dhcpEnable ? 1 : 0;

    if (!g_devConf.skipEthernetSetup || g_devConf.ethernetEnabled != ethernetEnabled ||
        g_devConf.ethernetDhcpEnabled != ethernetDhcpEnabled ||
        memcmp(g_devConf.ethernetMacAddress, macAddress, 6) != 0 ||
        g_devConf.ethernetIpAddress != ipAddress || g_devConf.ethernetDns != dns ||
        g_devConf.ethernetGateway != gateway || g_devConf.ethernetSubnetMask != subnetMask ||
        g_devConf.ethernetScpiPort != scpiPort || strcmp(hostName, g_devConf.ethernetHostName)) {

        if (g_devConf.ethernetEnabled != ethernetEnabled) {
            g_devConf.ethernetEnabled = ethernetEnabled;
            event_queue::pushEvent(g_devConf.ethernetEnabled
                                       ? event_queue::EVENT_INFO_ETHERNET_ENABLED
                                       : event_queue::EVENT_INFO_ETHERNET_DISABLED);
        }

        g_devConf.ethernetDhcpEnabled = ethernetDhcpEnabled;
        memcpy(g_devConf.ethernetMacAddress, macAddress, 6);
        g_devConf.ethernetIpAddress = ipAddress;
        g_devConf.ethernetDns = dns;
        g_devConf.ethernetGateway = gateway;
        g_devConf.ethernetSubnetMask = subnetMask;
        g_devConf.ethernetScpiPort = scpiPort;
        stringCopy(g_devConf.ethernetHostName, sizeof(g_devConf.ethernetHostName), hostName);

        g_devConf.skipEthernetSetup = 1;
        ethernet::update();
    }

    return true;
#else
    return false;
#endif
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
#if OPTION_ETHERNET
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
#else
    return false;
#endif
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

void setDateValid(unsigned dateValid) {
    g_devConf.dateValid = dateValid;
}

void setTimeValid(unsigned timeValid) {
    g_devConf.timeValid = timeValid;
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

void setSkipChannelCalibrations(unsigned skipChannelCalibrations) {
    g_devConf.skipChannelCalibrations = skipChannelCalibrations;
}

void setSkipDateTimeSetup(unsigned skipDateTimeSetup) {
    g_devConf.skipDateTimeSetup = skipDateTimeSetup;
}

void setSkipEthernetSetup(unsigned skipEthernetSetup) {
    g_devConf.skipEthernetSetup = skipEthernetSetup;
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

////////////////////////////////////////////////////////////////////////////////

ModuleConfiguration g_moduleConf[NUM_SLOTS];

struct ModuleSerialNo {
    BlockHeader header;
    uint32_t idw0;
    uint32_t idw1;
    uint32_t idw2;
};

bool loadSerialNo(int slotIndex) {
    return false;
}

bool saveSerialNo(int slotIndex) {
    return false;
}

static void initModuleConf(int slotIndex) {
    ModuleConfiguration &moduleConf = g_moduleConf[slotIndex];
    memset(&moduleConf, 0, sizeof(ModuleConfiguration));
    moduleConf.header.checksum = 0;
    moduleConf.header.version = MODULE_CONF_VERSION;
    moduleConf.chCalEnabled = 0x00;
}

void loadModuleConf(int slotIndex) {
    initModuleConf(slotIndex);
}

bool saveModuleConf(int slotIndex) {
    return false;
}

bool isChannelCalibrationEnabled(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    ModuleConfiguration &moduleConf = g_moduleConf[slotIndex];
    return moduleConf.chCalEnabled & (1 << subchannelIndex);
}

void saveCalibrationEnabledFlag(SlotAndSubchannelIndex slotAndSubchannelIndex, bool enabled) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    ModuleConfiguration &moduleConf = g_moduleConf[slotIndex];
    if (enabled) {
        moduleConf.chCalEnabled |= 1 << subchannelIndex;
    } else {
        moduleConf.chCalEnabled &= ~(1 << subchannelIndex);
    }
    saveModuleConf(slotIndex);
}

uint8_t getAfeVersion(int slotIndex) {
    ModuleConfiguration &moduleConf = g_moduleConf[slotIndex];
    return moduleConf.afeVersion;
}

void setAfeVersion(int slotIndex, uint8_t afeVersion) {
    ModuleConfiguration &moduleConf = g_moduleConf[slotIndex];
    moduleConf.afeVersion = afeVersion;
    saveModuleConf(slotIndex);
}

bool loadChannelCalibrationConfiguration(SlotAndSubchannelIndex slotAndSubchannelIndex, BlockHeader *calConf, uint32_t calConfSize, int version) {
    return false;
}

void loadChannelCalibrationConfiguration(SlotAndSubchannelIndex slotAndSubchannelIndex, CalibrationConfiguration &calConf) {
}

bool saveChannelCalibrationConfiguration(SlotAndSubchannelIndex slotAndSubchannelIndex, const BlockHeader *calConf, uint32_t calConfSize, int version) {
    return false;
}

bool saveChannelCalibrationConfiguration(SlotAndSubchannelIndex slotAndSubchannelIndex, CalibrationConfiguration &calConf) {
    calConf.header.checksum = crc32(((const uint8_t *)&calConf) + sizeof(uint32_t), sizeof(calConf) - sizeof(uint32_t));

    return true;
}

bool saveChannelCalibration(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        CalibrationConfiguration calConf;
        channel_dispatcher::getCalibrationConfiguration(slotAndSubchannelIndex, calConf, nullptr);
        bool result = saveChannelCalibrationConfiguration(slotAndSubchannelIndex, calConf);
        channel_dispatcher::setCalibrationConfiguration(slotAndSubchannelIndex, calConf, nullptr);
        return result;
    }

    return g_slots[slotIndex]->saveChannelCalibration(subchannelIndex, nullptr);
}

uint32_t readCounter(int slotIndex, int counterIndex) {
    // no valid counter stored
    return 0;
}

bool writeCounter(int slotIndex, int counterIndex, uint32_t counter) {
    return false;
}

} // namespace persist_conf
} // namespace psu
} // namespace eez

extern "C" void getMacAddress(uint8_t macAddress[]) {
    memcpy(macAddress, eez::psu::persist_conf::g_devConf.ethernetMacAddress, 6);
}
