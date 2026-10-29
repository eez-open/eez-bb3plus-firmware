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

#include <eez/gui/gui.h>
using namespace eez::gui;

#include <bb3/datetime.h>
#include <bb3/io_pins.h>
#include <bb3/serial_scpi.h>
#include <bb3/trigger.h>

namespace eez {
namespace gui {

class SysSettingsDateTimePage : public SetPage {
  public:
    void pageAlloc();

    int getDirty();
    void set();

    void selectFormat();

    datetime::Format dateTimeFormat;

  private:
    datetime::Format origDateTimeFormat;

    static void onDateTimeFormatSet(uint16_t value);
};

class SysSettingsEthernetPage : public SetPage {
  public:
    void pageAlloc();

    // the settings of the OS, once they are known
    void load();

    void selectMethod();
    void editIpAddress();
    void editSubnetMask();
    void editGateway();
    void editDns();
    void editHostName();
    void editScpiPort();

    int getDirty();
    void set();

    struct Network {
        bool isDhcp;
        uint32_t ipAddress;
        uint32_t subnetMask;
        uint32_t gateway;
        uint32_t dns;
    };

    // false while the settings of the OS are not known, or can't be changed
    bool m_isLoaded;
    Network m_network;
    char m_hostName[ETHERNET_HOST_NAME_SIZE + 1];
    uint16_t m_scpiPort;

  private:
    Network m_networkOrig;
    char m_hostNameOrig[ETHERNET_HOST_NAME_SIZE + 1];
    uint16_t m_scpiPortOrig;

    bool isNetworkDirty();
    bool isHostNameDirty();

    void editAddress(const char *label, uint32_t value, void (*ok)(uint32_t));

    static void onSetMethod(uint16_t value);
    static void onSetIpAddress(uint32_t value);
    static void onSetSubnetMask(uint32_t value);
    static void onSetGateway(uint32_t value);
    static void onSetDns(uint32_t value);
    static void onSetHostName(char *value);
    static void onSetScpiPort(float value);

    static void onNetworkApplied();
    static void onHostNameApplied();
    static void applyAndRestart();
};

class SysSettingsMqttPage : public SetPage {
public:
    void pageAlloc();


    int getDirty();
    void set();

    bool m_enabled;
    char m_host[64+1];
    uint16_t m_port;
    char m_username[32 + 1];
    char m_password[32 + 1];
    float m_period;

private:
    bool m_enabledOrig;
    char m_hostOrig[64 + 1];
    uint16_t m_portOrig;
    char m_usernameOrig[32 + 1];
    char m_passwordOrig[32 + 1];
    float m_periodOrig;
};

class SysSettingsEncoderPage : public SetPage {
  public:
    void pageAlloc();


    int getDirty();
    void set();

    uint8_t confirmationMode;
    uint8_t movingSpeedDown;
    uint8_t movingSpeedUp;

  private:
    uint8_t origConfirmationMode;
    uint8_t origMovingSpeedDown;
    uint8_t origMovingSpeedUp;
};

class SysSettingsTriggerPage : public SetPage {
  public:
    void pageAlloc();

    void selectSource();
    void editDelay();

    int getDirty();
    void set();

    trigger::Source m_source;
    float m_delay;
    bool m_initiateContinuously;
    bool m_initiateAll;

  private:
    trigger::Source m_sourceOrig;
    float m_delayOrig;
    bool m_initiateContinuouslyOrig;
    bool m_initiateAllOrig;

    static void onTriggerSourceSet(uint16_t value);
    static void onDelaySet(float value);
};

class SysSettingsIOPinsPage : public SetPage {
  public:
    void pageAlloc();

    void togglePolarity();
    void selectFunction();

	  void selectUartMode();
    void selectUartBaudRate();
    void selectUartDataBits();
    void selectUartStopBits();
    void selectUartParity();

    int getDirty();
    void set();

    io_pins::Polarity m_polarity[NUM_IO_PINS];
    io_pins::Function m_function[NUM_IO_PINS];

	  uart::UartMode m_uartMode;
    uint32_t m_uartBaudRate;
    uint32_t m_uartDataBits;
    uint32_t m_uartStopBits;
    uint32_t m_uartParity;

  private:
    // the pin of the function select page
    int m_pinNumber;

    io_pins::Polarity m_polarityOrig[NUM_IO_PINS];
    io_pins::Function m_functionOrig[NUM_IO_PINS];

	  uart::UartMode m_uartModeOrig;
    uint32_t m_uartBaudRateOrig;
    uint32_t m_uartDataBitsOrig;
    uint32_t m_uartStopBitsOrig;
    uint32_t m_uartParityOrig;

    static void onFunctionSet(uint16_t value);
	  static void onUartModeSet(uint16_t value);
    static void onUartBaudRateSet(uint16_t value);
    static void onUartDataBitsSet(uint16_t value);
    static void onUartStopBitsSet(uint16_t value);
    static void onUartParitySet(uint16_t value);
};

class SysSettingsRampAndDelayPage : public SetPage {
public:
    void pageAlloc();

    int getDirty();
    void set();
    
    bool rampState[CH_MAX];
    void toggleRampState(int powerChannelIndex);

    float triggerVoltage[CH_MAX];
    float triggerVoltageMin[CH_MAX];
    float triggerVoltageMax[CH_MAX];
    void setTriggerVoltage(int powerChannelIndex, float value);

    float triggerCurrent[CH_MAX];
    float triggerCurrentMin[CH_MAX];
    float triggerCurrentMax[CH_MAX];
    void setTriggerCurrent(int powerChannelIndex, float value);

    float voltageRampDuration[CH_MAX];
    float voltageRampDurationMin[CH_MAX];
    void setVoltageRampDuration(int powerChannelIndex, float value);

    float currentRampDuration[CH_MAX];
    void setCurrentRampDuration(int powerChannelIndex, float value);

    float outputDelayDuration[CH_MAX];
    void setOutputDelayDuration(int powerChannelIndex, float value);

    int version;

    Value getRefreshState();
    static void draw(const WidgetCursor &widgetCursor);

private:
    bool rampStateOrig[CH_MAX];
    float triggerVoltageOrig[CH_MAX];
    float triggerCurrentOrig[CH_MAX];
    float voltageRampDurationOrig[CH_MAX];
    float currentRampDurationOrig[CH_MAX];
    float outputDelayDurationOrig[CH_MAX];

    void drawRamp(const WidgetCursor &widgetCursor, int powerChannelIndex, bool drawVoltageRamps, float T, float limit, int yOffset = 0);
};

} // namespace gui
} // namespace eez
