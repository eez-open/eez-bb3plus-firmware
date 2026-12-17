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
#include <string.h>
#include <stdio.h>

#include <algorithm>
#include <string>
#include <vector>

#include <bb3/firmware.h>
#include <eez/core/util.h>
#include <eez/flow/flow.h>

#include <bb3/ethernet_scpi.h>
#include <bb3/mqtt.h>
#include <bb3/ontime.h>
#include <bb3/persist_conf.h>
#include <bb3/profile.h>
#include <bb3/sound.h>
#include <bb3/temperature.h>
#include <bb3/platform/battery.h>
#include <bb3/platform/encoder.h>
#include <bb3/platform/ethernet.h>
#include <bb3/platform/platform.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/edit_mode.h>
#include <bb3/gui/keypad.h>
#include <bb3/gui/page_sys_settings.h>
#include <bb3/gui/password.h>

#include <bb3/os_settings/os_settings_gui.h>

#include <bb3/fan.h>
#include <bb3/power_channels.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/coupling/coupling.h>
#include <bb3/tracking/tracking.h>

#include <bb3/gui/document.h>
#include <bb3/storage/storage.h>

using namespace eez::gui;

namespace eez {
namespace gui {

////////////////////////////////////////////////////////////////////////////////
// The settings pages while they are on the page stack (getPage), otherwise
// nullptr. The rule for their data and action handlers: without the page a data
// handler gives no value (or the stored setting, where the item has a fallback)
// and an action does nothing.

static SysSettingsDateTimePage *getDateTimePage() {
    return (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
}

static SysSettingsEthernetPage *getEthernetPage() {
    return (SysSettingsEthernetPage *)getPage(PAGE_ID_SYS_SETTINGS_ETHERNET);
}

static SysSettingsMqttPage *getMqttPage() {
    return (SysSettingsMqttPage *)getPage(PAGE_ID_SYS_SETTINGS_MQTT);
}

static SysSettingsEncoderPage *getEncoderPage() {
    return (SysSettingsEncoderPage *)getPage(PAGE_ID_SYS_SETTINGS_ENCODER);
}

static SysSettingsTriggerPage *getTriggerPage() {
    return (SysSettingsTriggerPage *)getPage(PAGE_ID_SYS_SETTINGS_TRIGGER);
}

static SysSettingsIOPinsPage *getIOPinsPage() {
    return (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
}

static SysSettingsRampAndDelayPage *getRampAndDelayPage() {
    return (SysSettingsRampAndDelayPage *)getPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
}

////////////////////////////////////////////////////////////////////////////////
// The system settings page (PAGE_ID_SYS_SETTINGS): the list of the settings
// pages

void action_show_sys_settings() {
    // for the pages that show them
    os_settings::refresh();
    openPage(PAGE_ID_SYS_SETTINGS);
}

void action_show_sys_settings_trigger() {
    pushPage(PAGE_ID_SYS_SETTINGS_TRIGGER);
}

void action_show_sys_settings_io() {
    pushPage(PAGE_ID_SYS_SETTINGS_IO);
}

void action_show_sys_settings_date_time() {
    pushPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
}

void action_show_sys_settings_display() {
    pushPage(PAGE_ID_SYS_SETTINGS_DISPLAY);
}

void action_show_sys_settings_serial() {
    pushPage(PAGE_ID_SYS_SETTINGS_USB);
}

void action_show_sys_settings_ethernet() {
    pushPage(PAGE_ID_SYS_SETTINGS_ETHERNET);
}

void action_show_sys_settings_protections() {
    pushPage(PAGE_ID_SYS_SETTINGS_PROTECTIONS);
}

void action_show_sys_settings_temperature() {
    pushPage(PAGE_ID_SYS_SETTINGS_TEMPERATURE);
}

void action_show_sys_settings_sound() {
    pushPage(PAGE_ID_SYS_SETTINGS_SOUND);
}

void action_show_sys_settings_encoder() {
    pushPage(PAGE_ID_SYS_SETTINGS_ENCODER);
}

void action_show_sys_settings_user_switches() {
    pushPage(PAGE_ID_SYS_SETTINGS_USER_SWITCHES);
}

void action_show_sys_info() {
    pushPage(PAGE_ID_SYS_INFO);
}

void action_show_sys_settings_mqtt() {
    pushPage(PAGE_ID_SYS_SETTINGS_MQTT);
}

void action_show_sys_settings_ramp_and_delay() {
    Page *page = getActivePage();
    if (page && page->getDirty()) {
        page->set();
    }
    pushPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
}

////////////////////////////////////////////////////////////////////////////////
// Date and time (PAGE_ID_SYS_SETTINGS_DATE_TIME)

// The date, the time, the time zone and the daylight saving time are those of
// the OS (os_settings_gui.cpp sets them), only the format is a setting of BB3+.

void SysSettingsDateTimePage::readSettings() {
    dateTimeFormat = origDateTimeFormat = (datetime::Format)persist_conf::devConf.dateTimeFormat;
}

int SysSettingsDateTimePage::getDirty() {
    return dateTimeFormat != origDateTimeFormat ? 1 : 0;
}

void SysSettingsDateTimePage::set() {
    if (getDirty()) {
        persist_conf::setDateTimeFormat(dateTimeFormat);
    }

    popPage();
}

void data_date_time_date(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getDateTimePage();
        if (page) {
            bool dmy = page->dateTimeFormat == datetime::FORMAT_DMY_24 || page->dateTimeFormat == datetime::FORMAT_DMY_12;
            static char text[32];
            datetime::formatDate(datetime::now(), dmy, text, sizeof(text));
            value = text;
        }
    }
}

// "hh : mm : ss", with AM or PM in a 12 hour format
void data_date_time_time(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getDateTimePage();
        if (page) {
            int year, month, day, hour, minute, second;
            datetime::breakTime(datetime::now(), year, month, day, hour, minute, second);
            static char text[32];
            if (page->dateTimeFormat == datetime::FORMAT_DMY_24 || page->dateTimeFormat == datetime::FORMAT_MDY_24) {
                snprintf(text, sizeof(text), "%02d : %02d : %02d", hour, minute, second);
            } else {
                bool am;
                datetime::convertTime24to12(hour, am);
                snprintf(text, sizeof(text), "%02d : %02d : %02d %s", hour, minute, second, am ? "AM" : "PM");
            }
            value = text;
        }
    }
}

// The offset of the local time of the OS from UTC, the daylight saving time
// included. If the OS tells the name of the time zone: "Europe/Zagreb, +01:00 GMT".
void data_date_time_time_zone(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        int utcOffsetMinutes = datetime::getUtcOffsetMinutes();
        value = Value((int16_t)((utcOffsetMinutes / 60) * 100 + utcOffsetMinutes % 60), VALUE_TYPE_TIME_ZONE);

        os_settings::Status status;
        if (os_settings::getStatus(status) && !status.timeZone.empty()) {
            char offset[32];
            value.toText(offset, sizeof(offset));
            std::string text = status.timeZone + ", " + offset;
            std::replace(text.begin(), text.end(), '_', ' ');
            value = Value::makeStringRef(text.c_str(), -1, 0x2d51c7a3);
        }
    }
}

void data_date_time_dst(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = datetime::isDst() ? "On" : "Off";
    }
}

// the Format dropdown of the page; its options (DATE_TIME_FORMATS of the
// project) are in the order of datetime::Format
void data_date_time_format(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getDateTimePage();
    if (!page) {
        return;
    }
    if (operation == DATA_OPERATION_GET) {
        value = (int)page->dateTimeFormat;
    } else if (operation == DATA_OPERATION_SET) {
        int format = value.getInt();
        if (format >= datetime::FORMAT_DMY_24 && format <= datetime::FORMAT_MDY_12) {
            page->dateTimeFormat = (datetime::Format)format;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Ethernet (PAGE_ID_SYS_SETTINGS_ETHERNET) and the Ethernet status of the main
// page and the system settings page

// The network and the host name are settings of the OS (os_settings.h), they are only
// shown if it can't be asked.

void SysSettingsEthernetPage::readSettings() {
    m_isLoaded = false;
    m_network = m_networkOrig = {};
    m_hostName[0] = m_hostNameOrig[0] = 0;
    m_scpiPortOrig = m_scpiPort = persist_conf::devConf.ethernetScpiPort;
    load();
}

void SysSettingsEthernetPage::load() {
    os_settings::Status status;
    if (m_isLoaded || !os_settings::getStatus(status)) {
        return;
    }
    m_network.isDhcp = status.isDhcp;
    m_network.ipAddress = status.address;
    m_network.subnetMask = status.subnetMask;
    m_network.gateway = status.gateway;
    m_network.dns = status.dns;
    m_networkOrig = m_network;
    stringCopy(m_hostName, sizeof(m_hostName), status.hostName.c_str());
    stringCopy(m_hostNameOrig, sizeof(m_hostNameOrig), status.hostName.c_str());
    m_isLoaded = true;
}

bool SysSettingsEthernetPage::isNetworkDirty() {
    return m_isLoaded && (
        m_network.isDhcp != m_networkOrig.isDhcp ||
        (!m_network.isDhcp && (
            m_network.ipAddress != m_networkOrig.ipAddress ||
            m_network.subnetMask != m_networkOrig.subnetMask ||
            m_network.gateway != m_networkOrig.gateway ||
            m_network.dns != m_networkOrig.dns
        ))
    );
}

bool SysSettingsEthernetPage::isHostNameDirty() {
    return m_isLoaded && strcmp(m_hostName, m_hostNameOrig) != 0;
}

// the IP settings dropdown of the page: DHCP or a fixed address
void SysSettingsEthernetPage::setMethod(bool isDhcp) {
    if (!m_isLoaded) {
        return;
    }
    os_settings::Status status;
    if (os_settings::getStatus(status) && status.networkDevice.empty()) {
        g_deviceAppContext.errorMessage("There is no wired network interface.");
        return;
    }
    m_network.isDhcp = isDhcp;
    if (!isDhcp && m_network.ipAddress == 0) {
        // begin with those of now
        m_network.ipAddress = platform::ethernet::localIP();
        m_network.subnetMask = platform::ethernet::subnetMask();
        m_network.gateway = platform::ethernet::gatewayIP();
        m_network.dns = platform::ethernet::dnsServerIP();
        if (m_network.subnetMask == 0) {
            m_network.subnetMask = getIpAddress(255, 255, 255, 0);
        }
    }
}

void SysSettingsEthernetPage::editAddress(const char *label, uint32_t value, void (*ok)(uint32_t)) {
    NumericKeypadOptions options;
    startNumericKeypad(label, Value(value, VALUE_TYPE_IP_ADDRESS), options, nullptr, ok, nullptr);
}

void SysSettingsEthernetPage::onSetIpAddress(uint32_t value) {
    popPage();
    getEthernetPage()->m_network.ipAddress = value;
}

void SysSettingsEthernetPage::editIpAddress() {
    editAddress("IP address", m_network.ipAddress, onSetIpAddress);
}

void SysSettingsEthernetPage::onSetSubnetMask(uint32_t value) {
    if (os_settings::subnetMaskToPrefix(value) < 0) {
        g_deviceAppContext.errorMessage("The subnet mask is not valid");
        return;
    }
    popPage();
    getEthernetPage()->m_network.subnetMask = value;
}

void SysSettingsEthernetPage::editSubnetMask() {
    editAddress("Subnet mask", m_network.subnetMask, onSetSubnetMask);
}

void SysSettingsEthernetPage::onSetGateway(uint32_t value) {
    popPage();
    getEthernetPage()->m_network.gateway = value;
}

void SysSettingsEthernetPage::editGateway() {
    editAddress("Gateway", m_network.gateway, onSetGateway);
}

void SysSettingsEthernetPage::onSetDns(uint32_t value) {
    popPage();
    getEthernetPage()->m_network.dns = value;
}

void SysSettingsEthernetPage::editDns() {
    editAddress("DNS server", m_network.dns, onSetDns);
}

void SysSettingsEthernetPage::onSetHostName(char *value) {
    popPage();
    auto page = getEthernetPage();
    stringCopy(page->m_hostName, sizeof(page->m_hostName), value);
}

void SysSettingsEthernetPage::editHostName() {
    if (m_isLoaded) {
        startTextKeypad("Host name: ", m_hostName, 1, ETHERNET_HOST_NAME_SIZE, false, onSetHostName, popPage);
    }
}

void SysSettingsEthernetPage::onSetScpiPort(float value) {
    auto port = (uint16_t)value;
    if (port == platform::getDebuggerPort() || port == platform::getPushPort()) {
        static char message[32];
        snprintf(message, sizeof(message), "Port %d is reserved!", (int)port);
        g_deviceAppContext.errorMessage(message);
        return;
    }

    popPage();
    SysSettingsEthernetPage *page = (SysSettingsEthernetPage *)getActivePage();
    page->m_scpiPort = (uint16_t)value;
}

void SysSettingsEthernetPage::editScpiPort() {
    NumericKeypadOptions options;

    options.min = 1;
    options.max = 65535;
    options.def = TCP_PORT;

    options.enableDefButton();

    startNumericKeypad("SCPI port", Value((int)m_scpiPort), options, onSetScpiPort, 0, 0);
}

int SysSettingsEthernetPage::getDirty() {
    load();
    return m_scpiPortOrig != m_scpiPort || isNetworkDirty() || isHostNameDirty();
}

void SysSettingsEthernetPage::onNetworkApplied() {
    // the address of the connections can be a different one
    platform::ethernet::restartScpiServer(persist_conf::devConf.ethernetScpiPort);

    auto page = getEthernetPage();
    if (page) {
        page->m_networkOrig = page->m_network;
        page->set();
    }
}

void SysSettingsEthernetPage::onHostNameApplied() {
    auto page = getEthernetPage();
    if (page) {
        stringCopy(page->m_hostNameOrig, sizeof(page->m_hostNameOrig), page->m_hostName);
        page->set();
    }
}

// 0: none
static std::string getAddressText(uint32_t address) {
    char text[16] = "";
    if (address != 0) {
        ipAddressToString(address, text, sizeof(text));
    }
    return text;
}

void SysSettingsEthernetPage::applyAndRestart() {
    SysSettingsEthernetPage *page = (SysSettingsEthernetPage *)getActivePage();

    persist_conf::setEthernetScpiPort(page->m_scpiPort);

    eez::restart();
}

// One after another: the network, the host name and the SCPI port.
void SysSettingsEthernetPage::set() {
    if (isNetworkDirty()) {
        os_settings::Request request = { { "action", "set_network" }, { "method", m_network.isDhcp ? "auto" : "manual" } };
        if (!m_network.isDhcp) {
            request.push_back({ "address", getAddressText(m_network.ipAddress) });
            request.push_back({ "prefix", std::to_string(os_settings::subnetMaskToPrefix(m_network.subnetMask)) });
            request.push_back({ "gateway", getAddressText(m_network.gateway) });
            request.push_back({ "dns", getAddressText(m_network.dns) });
        }
        setOsSettings(request, onNetworkApplied);
    } else if (isHostNameDirty()) {
        setOsSettings({ { "action", "set_host_name" }, { "host_name", m_hostName } }, onHostNameApplied);
    } else if (m_scpiPortOrig != m_scpiPort) {
        g_deviceAppContext.yesNoDialog(PAGE_ID_INFO_RESTART, "", applyAndRestart, popPage, popPage);
    } else {
        popPage();
    }
}

void data_ethernet_installed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = true;
    }
}

void data_ethernet_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::isEthernetEnabled();
    }
}

void data_ethernet_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        if (ethernet::g_testResult == TEST_CONNECTING) {
            value = Value(TEST_CONNECTING);
        } else if (ethernet::g_testResult == TEST_FAILED) {
            value = Value(TEST_FAILED);
        } else {
            value = Value(ethernet::g_testResult);
        }
    }
}

void data_ethernet_and_mqtt_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        if (
            ethernet::g_testResult == TEST_CONNECTING ||
            (
                persist_conf::devConf.mqttEnabled &&
                (
                    mqtt::g_connectionState == mqtt::CONNECTION_STATE_STARTING ||
                    mqtt::g_connectionState == mqtt::CONNECTION_STATE_DNS_IN_PROGRESS ||
                    mqtt::g_connectionState == mqtt::CONNECTION_STATE_DNS_FOUND ||
                    mqtt::g_connectionState == mqtt::CONNECTION_STATE_CONNECTING
                )
            )
        ) {
            value = Value(TEST_CONNECTING);
        } else if (ethernet::g_testResult == TEST_FAILED || (persist_conf::devConf.mqttEnabled && mqtt::g_connectionState == mqtt::CONNECTION_STATE_ERROR)) {
            value = Value(TEST_FAILED);
        } else {
            value = Value(ethernet::g_testResult);
        }
    }
}

// the page with a fixed address, otherwise nullptr: then the address is the one of now
static SysSettingsEthernetPage *getFixedEthernetPage() {
    auto page = getEthernetPage();
    return page && page->m_isLoaded && !page->m_network.isDhcp ? page : nullptr;
}

void data_ethernet_is_fixed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getFixedEthernetPage() != nullptr;
    }
}

// the IP settings dropdown of the page (options ETHERNET_METHODS of the
// project): 0 DHCP, 1 a fixed address
void data_ethernet_method(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getFixedEthernetPage() ? 1 : 0;
    } else if (operation == DATA_OPERATION_SET) {
        auto page = getEthernetPage();
        if (page) {
            page->setMethod(value.getInt() == 0);
        }
    }
}

void data_ethernet_ip_address(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getFixedEthernetPage();
        value = Value(page ? page->m_network.ipAddress : ethernet::getIpAddress(), VALUE_TYPE_IP_ADDRESS);
    }
}

void data_ethernet_subnet_mask(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getFixedEthernetPage();
        value = Value(page ? page->m_network.subnetMask : (uint32_t)platform::ethernet::subnetMask(), VALUE_TYPE_IP_ADDRESS);
    }
}

void data_ethernet_gateway(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getFixedEthernetPage();
        value = Value(page ? page->m_network.gateway : (uint32_t)platform::ethernet::gatewayIP(), VALUE_TYPE_IP_ADDRESS);
    }
}

void data_ethernet_dns(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getFixedEthernetPage();
        value = Value(page ? page->m_network.dns : (uint32_t)platform::ethernet::dnsServerIP(), VALUE_TYPE_IP_ADDRESS);
    }
}

void data_ethernet_host_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getEthernetPage();
        if (page && page->m_isLoaded) {
            value = Value::makeStringRef(page->m_hostName, -1, 0x2d51c7a4);
        } else {
            value = platform::ethernet::getHostName();
        }
    }
}

void data_ethernet_scpi_port(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getEthernetPage();
        if (page) {
            value = (int)page->m_scpiPort;
        }
    }
}

void data_ethernet_is_connected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(ethernet::isConnected());
    }
}

void data_ethernet_mac(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        uint8_t macAddress[6];
        platform::ethernet::getMacAddress(macAddress);
        static char text[32];
        macAddressToString(macAddress, text);
        value = text;
    }
}

void action_ethernet_edit_ip_address() {
    ((SysSettingsEthernetPage *)getActivePage())->editIpAddress();
}

void action_ethernet_edit_subnet_mask() {
    ((SysSettingsEthernetPage *)getActivePage())->editSubnetMask();
}

void action_ethernet_edit_gateway() {
    ((SysSettingsEthernetPage *)getActivePage())->editGateway();
}

void action_ethernet_edit_dns() {
    ((SysSettingsEthernetPage *)getActivePage())->editDns();
}

void action_ethernet_edit_host_name() {
    ((SysSettingsEthernetPage *)getActivePage())->editHostName();
}

void action_ethernet_edit_scpi_port() {
    ((SysSettingsEthernetPage *)getActivePage())->editScpiPort();
}

////////////////////////////////////////////////////////////////////////////////
// MQTT (PAGE_ID_SYS_SETTINGS_MQTT)

void SysSettingsMqttPage::readSettings() {
    m_enabledOrig = m_enabled = persist_conf::devConf.mqttEnabled;
    stringCopy(m_hostOrig, sizeof(m_hostOrig), persist_conf::devConf.mqttHost);
    stringCopy(m_host, sizeof(m_host), persist_conf::devConf.mqttHost);
    m_portOrig = m_port = persist_conf::devConf.mqttPort;
    stringCopy(m_usernameOrig, sizeof(m_usernameOrig), persist_conf::devConf.mqttUsername);
    stringCopy(m_username, sizeof(m_username), persist_conf::devConf.mqttUsername);
    stringCopy(m_passwordOrig, sizeof(m_passwordOrig), persist_conf::devConf.mqttPassword);
    stringCopy(m_password, sizeof(m_password), persist_conf::devConf.mqttPassword);
    m_periodOrig = m_period = persist_conf::devConf.mqttPeriod;
}

int SysSettingsMqttPage::getDirty() {
    return m_enabledOrig != m_enabled ||
        strcmp(m_hostOrig, m_host) != 0 ||
        m_portOrig != m_port ||
        strcmp(m_usernameOrig, m_username) != 0 ||
        strcmp(m_passwordOrig, m_password) != 0 ||
        m_periodOrig != m_period;
}

void SysSettingsMqttPage::set() {
    if (getDirty()) {
        if (persist_conf::setMqttSettings(m_enabled, m_host, m_port, m_username, m_password, m_period)) {
            popPage();
        }
    }
}

void data_mqtt_in_error(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::devConf.mqttEnabled && mqtt::g_connectionState == mqtt::CONNECTION_STATE_ERROR;
    }
}

// the MQTT switch of the page sets it
void data_mqtt_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getMqttPage();
        if (page) {
            value = page->m_enabled ? 1 : 0;
        } else {
            value = persist_conf::devConf.mqttEnabled ? 1 : 0;
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = getMqttPage();
        if (page) {
            page->m_enabled = value.getInt() != 0;
        }
    }
}

void data_mqtt_connection_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = mqtt::g_connectionState + 1;
    }
}

void data_mqtt_host(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getMqttPage();
        if (page) {
            value = page->m_host;
        } else {
            value = persist_conf::devConf.mqttHost;
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = getMqttPage();
        if (page) {
            stringCopy(page->m_host, sizeof(page->m_host), value.getString());
        }
    }
}

void data_mqtt_port(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getMqttPage();
        if (page) {
            value = Value((int32_t)page->m_port, VALUE_TYPE_INT32);
        } else {
            value = Value(persist_conf::devConf.mqttPort, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = getMqttPage();
        if (page) {
            page->m_port = (uint16_t)value.toInt32();
        }
    }
}

void data_mqtt_username(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getMqttPage();
        if (page) {
            value = page->m_username;
        } else {
            value = persist_conf::devConf.mqttUsername;
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = getMqttPage();
        if (page) {
            stringCopy(page->m_username, sizeof(page->m_username), value.getString());
        }
    }
}

void data_mqtt_password(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getMqttPage();
        if (page) {
            value = page->m_password;
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = getMqttPage();
        if (page) {
            stringCopy(page->m_password, sizeof(page->m_password), value.getString());
        }
    }
}

void data_mqtt_period(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getMqttPage();
        if (page) {
            value = Value(page->m_period, UNIT_SECOND);
        } else {
            value = Value(persist_conf::devConf.mqttPeriod, UNIT_SECOND);
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = getMqttPage();
        if (page) {
            page->m_period = value.getFloat();
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// System protection (PAGE_ID_SYS_SETTINGS_PROTECTIONS)

// The switches of the page set these data items.

void data_sys_output_protection_coupled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::isOutputProtectionCoupleEnabled();
    } else if (operation == DATA_OPERATION_SET) {
        persist_conf::enableOutputProtectionCouple(value.getInt() != 0);
    }
}

void data_sys_shutdown_when_protection_tripped(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::isShutdownWhenProtectionTrippedEnabled();
    } else if (operation == DATA_OPERATION_SET) {
        persist_conf::enableShutdownWhenProtectionTripped(value.getInt() != 0);
    }
}

void data_sys_force_disabling_all_outputs_on_power_up(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::isForceDisablingAllOutputsOnPowerUpEnabled();
    } else if (operation == DATA_OPERATION_SET) {
        persist_conf::enableForceDisablingAllOutputsOnPowerUp(value.getInt() != 0);
    }
}

void action_edit_calibration_password() {
    editCalibrationPassword();
}

void action_edit_system_password() {
    editSystemPassword();
}

////////////////////////////////////////////////////////////////////////////////
// System temperature and fan (PAGE_ID_SYS_SETTINGS_TEMPERATURE)
//
// The temperatures of SYSMCU, CM5 and the power channels with a temperature
// sensor, the over-temperature protections of SYSMCU and CM5 and the fan.
// The changes apply at once, as with SCPI.

// a temperature or "Failed"
static Value getSensorTemperature(int sensorIndex) {
    temperature::TempSensorTemperature &tempSensor = temperature::sensors[sensorIndex];
    if (!tempSensor.isTestOK() || isNaN(tempSensor.temperature)) {
        return Value("Failed");
    }
    return Value(tempSensor.temperature, UNIT_CELSIUS);
}

void data_sys_temp_sysmcu(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getSensorTemperature(temp_sensor::SYSMCU);
    }
}

void data_sys_temp_cm5(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getSensorTemperature(temp_sensor::CM5);
    }
}

// sys_temp_chN: the N-th power channel with a temperature sensor, -1 if there
// is none
static int getTemperatureChannel(int n) {
    for (int i = 0; i < CH_NUM; i++) {
        if (power_channels::hasTemperature(i) && n-- == 0) {
            return i;
        }
    }
    return -1;
}

static void getChannelTemperature(int n, Value &value) {
    int powerChannelIndex = getTemperatureChannel(n);
    if (powerChannelIndex == -1) {
        value = Value("");
        return;
    }
    float temperature = power_channels::getTemperature(powerChannelIndex);
    if (isNaN(temperature)) {
        // the module doesn't measure it (e.g. no sensor driver) or doesn't answer
        value = Value(g_powerIsUp ? "Not measured" : "Power is down");
    } else {
        value = Value(temperature, UNIT_CELSIUS);
    }
}

static void getChannelTemperatureLabel(int n, Value &value) {
    int powerChannelIndex = getTemperatureChannel(n);
    if (powerChannelIndex == -1) {
        value = Value("");
        return;
    }
    ChannelAddress channelAddress = power_channels::getChannelAddress(powerChannelIndex);
    static char labels[CH_MAX][64];
    snprintf(labels[n], sizeof(labels[n]), "%s %s (@%d%02d)",
        labels_and_colors::getSlotLabelOrDefault(channelAddress.slotIndex),
        labels_and_colors::getChannelLabelOrDefault(channelAddress),
        channelAddress.slotIndex + 1, channelAddress.channelIndex + 1);
    value = Value(labels[n]);
}

#define CHANNEL_TEMPERATURE_DATA(N) \
    void data_sys_temp_ch##N(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) { \
        if (operation == DATA_OPERATION_GET) { \
            getChannelTemperature(N - 1, value); \
        } \
    } \
    void data_sys_temp_ch##N##_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) { \
        if (operation == DATA_OPERATION_GET) { \
            getChannelTemperatureLabel(N - 1, value); \
        } \
    }

CHANNEL_TEMPERATURE_DATA(1)
CHANNEL_TEMPERATURE_DATA(2)
CHANNEL_TEMPERATURE_DATA(3)
CHANNEL_TEMPERATURE_DATA(4)
CHANNEL_TEMPERATURE_DATA(5)
CHANNEL_TEMPERATURE_DATA(6)
static_assert(CH_MAX == 6, "a sys_temp_chN data item per power channel");

// The OTP of a sensor: the switch sets the state, level and delay are edited
// with the keypad.

static int g_otpEditSensor;

static void onOtpLevelSet(float value) {
    popPage();
    temperature::sensors[g_otpEditSensor].prot_conf.level = value;
}

static void editOtpLevel(int sensorIndex) {
    g_otpEditSensor = sensorIndex;

    temperature::ProtectionConfiguration defaultConf;
    temperature::getDefaultProtection(sensorIndex, defaultConf);

    NumericKeypadOptions options;
    options.editValueUnit = UNIT_CELSIUS;
    options.min = OTP_MIN_LEVEL;
    options.max = OTP_MAX_LEVEL;
    options.def = defaultConf.level;
    options.enableMaxButton();
    options.enableDefButton();
    options.flags.signButtonEnabled = true;
    options.flags.dotButtonEnabled = true;

    startNumericKeypad("Trip level", Value(temperature::sensors[sensorIndex].prot_conf.level, UNIT_CELSIUS), options, onOtpLevelSet, 0, 0);
}

static void onOtpDelaySet(float value) {
    popPage();
    temperature::sensors[g_otpEditSensor].prot_conf.delay = value;
}

static void editOtpDelay(int sensorIndex) {
    g_otpEditSensor = sensorIndex;

    temperature::ProtectionConfiguration defaultConf;
    temperature::getDefaultProtection(sensorIndex, defaultConf);

    NumericKeypadOptions options;
    options.editValueUnit = UNIT_SECOND;
    options.min = OTP_MIN_DELAY;
    options.max = OTP_MAX_DELAY;
    options.def = defaultConf.delay;
    options.enableMaxButton();
    options.enableDefButton();
    options.flags.signButtonEnabled = true;
    options.flags.dotButtonEnabled = true;

    startNumericKeypad("Trip delay", Value(temperature::sensors[sensorIndex].prot_conf.delay, UNIT_SECOND), options, onOtpDelaySet, 0, 0);
}

static void clearOtp(int sensorIndex) {
    temperature::sensors[sensorIndex].clearProtection();
    g_deviceAppContext.infoMessage("Cleared!");
}

#define OTP_DATA_AND_ACTIONS(NAME, SENSOR) \
    void data_sys_temp_##NAME##_otp_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) { \
        if (operation == DATA_OPERATION_GET) { \
            value = temperature::sensors[SENSOR].prot_conf.state ? 1 : 0; \
        } else if (operation == DATA_OPERATION_SET) { \
            temperature::sensors[SENSOR].prot_conf.state = value.getInt() != 0; \
        } \
    } \
    void data_sys_temp_##NAME##_otp_level(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) { \
        if (operation == DATA_OPERATION_GET) { \
            value = Value(temperature::sensors[SENSOR].prot_conf.level, UNIT_CELSIUS); \
        } \
    } \
    void data_sys_temp_##NAME##_otp_delay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) { \
        if (operation == DATA_OPERATION_GET) { \
            value = Value(temperature::sensors[SENSOR].prot_conf.delay, UNIT_SECOND); \
        } \
    } \
    void data_sys_temp_##NAME##_otp_is_tripped(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) { \
        if (operation == DATA_OPERATION_GET) { \
            value = temperature::sensors[SENSOR].isTripped(); \
        } \
    } \
    void action_sys_temp_##NAME##_otp_edit_level() { \
        editOtpLevel(SENSOR); \
    } \
    void action_sys_temp_##NAME##_otp_edit_delay() { \
        editOtpDelay(SENSOR); \
    } \
    void action_sys_temp_##NAME##_otp_clear() { \
        clearOtp(SENSOR); \
    }

OTP_DATA_AND_ACTIONS(sysmcu, temp_sensor::SYSMCU)
OTP_DATA_AND_ACTIONS(cm5, temp_sensor::CM5)

void data_sys_temp_otp_is_tripped(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = temperature::isAnyTripped();
    }
}

// the fan: FanStatus (the Select widgets of the system info and temperature
// pages), the level, the speed, the mode and the level of the Manual mode

void data_sys_info_fan_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = fan::getStatus();
    }
}

void data_sys_info_fan_speed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((float)fan::getRpm(), UNIT_RPM);
    }
}

void data_sys_fan_level(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((float)fan::getLevel(), UNIT_PERCENT);
    }
}

void data_sys_fan_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = fan::getMode();
    }
}

void data_sys_fan_manual_level(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((float)fan::getManualLevel(), UNIT_PERCENT);
    }
}

void action_sys_settings_fan_toggle_mode() {
    fan::setMode(fan::getMode() == FAN_MODE_AUTO ? FAN_MODE_MANUAL : FAN_MODE_AUTO);
}

static void onFanManualLevelSet(float value) {
    popPage();
    fan::setManualLevel((int)roundf(value));
}

void action_sys_settings_fan_edit_manual_level() {
    NumericKeypadOptions options;
    options.editValueUnit = UNIT_PERCENT;
    options.min = 0;
    options.max = 100;
    options.def = FAN_DEFAULT_MANUAL_LEVEL;
    options.enableMinButton();
    options.enableMaxButton();
    options.enableDefButton();
    options.flags.signButtonEnabled = false;
    options.flags.dotButtonEnabled = false;

    startNumericKeypad("Manual level", Value((float)fan::getManualLevel(), UNIT_PERCENT), options, onFanManualLevelSet, 0, 0);
}

////////////////////////////////////////////////////////////////////////////////
// Sound (PAGE_ID_SYS_SETTINGS_SOUND)

// The switches of the page set these data items.

void data_sys_sound_is_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::isSoundEnabled();
    } else if (operation == DATA_OPERATION_SET) {
        persist_conf::enableSound(value.getInt() != 0);
    }
}

void data_sys_sound_is_click_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::isClickSoundEnabled();
    } else if (operation == DATA_OPERATION_SET) {
        persist_conf::enableClickSound(value.getInt() != 0);
    }
}

// The options of the Output dropdown: the buzzer, the default audio output,
// then the audio outputs of the OS (g_soundOutputDevices). The audio output of
// the settings is the last one, marked, while it is not connected.
static const int SOUND_OUTPUT_OPTION_BUZZER = 0;
static const int SOUND_OUTPUT_OPTION_DEFAULT_AUDIO = 1;
static const int SOUND_OUTPUT_OPTION_FIRST_DEVICE = 2;
// the OS adds and removes outputs (HDMI, USB), looked up at most this often
static const uint32_t SOUND_OUTPUT_DEVICES_REFRESH_MS = 1000;

static std::vector<std::string> g_soundOutputDevices;
static bool g_soundOutputDeviceMissing;
static Value g_soundOutputOptions;
static uint32_t g_soundOutputDevicesTime;

static void refreshSoundOutputOptions() {
    if (g_soundOutputOptions.isArray() && millis() - g_soundOutputDevicesTime < SOUND_OUTPUT_DEVICES_REFRESH_MS) {
        return;
    }
    g_soundOutputDevicesTime = millis();

    std::vector<std::string> devices = sound::getAudioDevices();
    std::string selected = sound::getAudioDevice();
    bool missing = sound::getOutput() == sound::OUTPUT_AUDIO && !selected.empty() &&
        std::find(devices.begin(), devices.end(), selected) == devices.end();
    if (missing) {
        devices.push_back(selected);
    }

    if (g_soundOutputOptions.isArray() && devices == g_soundOutputDevices && missing == g_soundOutputDeviceMissing) {
        return;
    }
    g_soundOutputDevices = devices;
    g_soundOutputDeviceMissing = missing;

    g_soundOutputOptions = makeOptions(SOUND_OUTPUT_OPTION_FIRST_DEVICE + (int)devices.size(), [&](int i) {
        if (i == SOUND_OUTPUT_OPTION_BUZZER) {
            return Value("Buzzer");
        }
        if (i == SOUND_OUTPUT_OPTION_DEFAULT_AUDIO) {
            return Value("Default audio output");
        }
        int deviceIndex = i - SOUND_OUTPUT_OPTION_FIRST_DEVICE;
        std::string label = devices[deviceIndex];
        if (missing && deviceIndex == (int)devices.size() - 1) {
            label += " (not connected)";
        }
        return Value::makeStringRef(label.c_str(), (int)label.size(), 0x2c6b81e5);
    });
}

void data_sys_sound_output(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        refreshSoundOutputOptions();
        if (sound::getOutput() == sound::OUTPUT_BUZZER) {
            value = SOUND_OUTPUT_OPTION_BUZZER;
            return;
        }
        std::string selected = sound::getAudioDevice();
        auto it = std::find(g_soundOutputDevices.begin(), g_soundOutputDevices.end(), selected);
        value = selected.empty() || it == g_soundOutputDevices.end() ?
            SOUND_OUTPUT_OPTION_DEFAULT_AUDIO :
            SOUND_OUTPUT_OPTION_FIRST_DEVICE + (int)(it - g_soundOutputDevices.begin());
    } else if (operation == DATA_OPERATION_SET) {
        int option = value.getInt();
        if (option == SOUND_OUTPUT_OPTION_BUZZER) {
            sound::setOutput(sound::OUTPUT_BUZZER);
        } else if (option == SOUND_OUTPUT_OPTION_DEFAULT_AUDIO) {
            sound::setAudioDevice("");
            sound::setOutput(sound::OUTPUT_AUDIO);
        } else if (option >= SOUND_OUTPUT_OPTION_FIRST_DEVICE && option < SOUND_OUTPUT_OPTION_FIRST_DEVICE + (int)g_soundOutputDevices.size()) {
            sound::setAudioDevice(g_soundOutputDevices[option - SOUND_OUTPUT_OPTION_FIRST_DEVICE].c_str());
            sound::setOutput(sound::OUTPUT_AUDIO);
        } else {
            return;
        }
        // the list again: the output that was not connected is gone from it
        g_soundOutputOptions = Value();
        // to hear the output
        sound::playBeep();
    }
}

void data_sys_sound_outputs(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        refreshSoundOutputOptions();
        value = g_soundOutputOptions;
    }
}

////////////////////////////////////////////////////////////////////////////////
// Encoder (PAGE_ID_SYS_SETTINGS_ENCODER)

void SysSettingsEncoderPage::readSettings() {
    origConfirmationMode = confirmationMode = persist_conf::devConf.encoderConfirmationMode;
    origMovingSpeedDown = movingSpeedDown = persist_conf::devConf.encoderMovingSpeedDown;
    origMovingSpeedUp = movingSpeedUp = persist_conf::devConf.encoderMovingSpeedUp;
}

int SysSettingsEncoderPage::getDirty() {
    return origConfirmationMode != confirmationMode || origMovingSpeedDown != movingSpeedDown || origMovingSpeedUp != movingSpeedUp;
}

void SysSettingsEncoderPage::set() {
    if (getDirty()) {
        persist_conf::setEncoderSettings(confirmationMode, movingSpeedDown, movingSpeedUp);
        popPage();
		g_deviceAppContext.infoMessage("Encoder settings changed!");
    }
}

// the Confirmation mode switch of the page sets it
void data_sys_encoder_confirmation_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getEncoderPage();
        if (page) {
            value = Value((int)page->confirmationMode);
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = getEncoderPage();
        if (page) {
            page->confirmationMode = value.getInt() ? 1 : 0;
        }
    }
}

void data_sys_encoder_moving_up_speed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getEncoderPage();
        if (page) {
            value = Value((int)page->movingSpeedUp);
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = platform::encoder::MIN_MOVING_SPEED;
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = platform::encoder::MAX_MOVING_SPEED;
    } else if (operation == DATA_OPERATION_SET) {
        auto page = getEncoderPage();
        if (page) {
            page->movingSpeedUp = (uint8_t)value.getInt();
        }
    }
}

void data_sys_encoder_moving_down_speed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getEncoderPage();
        if (page) {
            value = Value((int)page->movingSpeedDown);
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = platform::encoder::MIN_MOVING_SPEED;
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = platform::encoder::MAX_MOVING_SPEED;
    } else if (operation == DATA_OPERATION_SET) {
        auto page = getEncoderPage();
        if (page) {
            page->movingSpeedDown = (uint8_t)value.getInt();
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// User switches (PAGE_ID_SYS_SETTINGS_USER_SWITCHES): the action of each user
// switch, set at once (the page has no Set). An action is on one user switch
// at most: the options of a user switch are None, its own action and the
// actions no other user switch has.

// the user switch with the action, -1 if none
static int findUserSwitchOfAction(persist_conf::UserSwitchAction action) {
    for (int i = 0; i < persist_conf::NUM_USER_SWITCHES; i++) {
        if (persist_conf::devConf.userSwitchActions[i] == action) {
            return i;
        }
    }
    return -1;
}

static bool isUserSwitchActionOption(int switchIndex, persist_conf::UserSwitchAction action) {
    if (action == persist_conf::USER_SWITCH_ACTION_NONE) {
        return true;
    }
    int actionSwitchIndex = findUserSwitchOfAction(action);
    return actionSwitchIndex == -1 || actionSwitchIndex == switchIndex;
}

// the options of a user switch, in the order of persist_conf::UserSwitchAction
static int getUserSwitchActionOptions(int switchIndex, persist_conf::UserSwitchAction *options) {
    int numOptions = 0;
    for (int action = 0; action < persist_conf::NUM_USER_SWITCH_ACTIONS; action++) {
        if (isUserSwitchActionOption(switchIndex, (persist_conf::UserSwitchAction)action)) {
            options[numOptions++] = (persist_conf::UserSwitchAction)action;
        }
    }
    return numOptions;
}

// the label of the action: USER_SWITCH_ACTIONS of the project, in the order of
// persist_conf::UserSwitchAction
static Value getUserSwitchActionLabel(persist_conf::UserSwitchAction action) {
    Value labels = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_USER_SWITCH_ACTIONS);
    if (!labels.isArray()) {
        return Value();
    }
    auto array = labels.getArray();
    if (action < 0 || action >= (int)array->arraySize) {
        return Value();
    }
    return array->values[action];
}

// Without a user switch with the Inhibit action the inhibit by the user can't
// end, so it ends now, with all the outputs off.
static void applyUserSwitchAction(int switchIndex, persist_conf::UserSwitchAction action) {
    if (!isUserSwitchActionOption(switchIndex, action)) {
        return;
    }
    persist_conf::setUserSwitchAction(switchIndex, action);
    if (io_pins::getIsInhibitedByUser() && findUserSwitchOfAction(persist_conf::USER_SWITCH_ACTION_INHIBIT) == -1) {
        modules::allOutputsOff();
        io_pins::setIsInhibitedByUser(false);
    }
}

// the dropdown of a user switch: the index of its action in its options
static void userSwitchAction(int switchIndex, DataOperationEnum operation, Value &value) {
    persist_conf::UserSwitchAction options[persist_conf::NUM_USER_SWITCH_ACTIONS];
    int numOptions = getUserSwitchActionOptions(switchIndex, options);
    if (operation == DATA_OPERATION_GET) {
        auto action = persist_conf::devConf.userSwitchActions[switchIndex];
        for (int i = 0; i < numOptions; i++) {
            if (options[i] == action) {
                value = i;
                return;
            }
        }
    } else if (operation == DATA_OPERATION_SET) {
        int index = value.getInt();
        if (index >= 0 && index < numOptions) {
            applyUserSwitchAction(switchIndex, options[index]);
        }
    }
}

// the options of the dropdown of a user switch
static void userSwitchActions(int switchIndex, DataOperationEnum operation, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        persist_conf::UserSwitchAction options[persist_conf::NUM_USER_SWITCH_ACTIONS];
        int numOptions = getUserSwitchActionOptions(switchIndex, options);
        value = makeOptions(numOptions, [&](int i) { return getUserSwitchActionLabel(options[i]); });
    }
}

void data_user_switch1_action(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    userSwitchAction(0, operation, value);
}

void data_user_switch2_action(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    userSwitchAction(1, operation, value);
}

void data_user_switch3_action(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    userSwitchAction(2, operation, value);
}

void data_user_switch4_action(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    userSwitchAction(3, operation, value);
}

void data_user_switch1_actions(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    userSwitchActions(0, operation, value);
}

void data_user_switch2_actions(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    userSwitchActions(1, operation, value);
}

void data_user_switch3_actions(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    userSwitchActions(2, operation, value);
}

void data_user_switch4_actions(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    userSwitchActions(3, operation, value);
}

// The select page of the action of a user switch: the options of the user
// switch, the value of an item is the action. Only one is open at a time.

static int g_selectUserSwitchIndex;
static persist_conf::UserSwitchAction g_selectUserSwitchOptions[persist_conf::NUM_USER_SWITCH_ACTIONS];
static int g_selectUserSwitchNumOptions;

static void selectUserSwitchActionItems(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    int cursor = widgetCursor.cursor;
    if (cursor < 0 || cursor >= g_selectUserSwitchNumOptions) {
        return;
    }
    if (operation == DATA_OPERATION_GET_VALUE) {
        value = (uint8_t)g_selectUserSwitchOptions[cursor];
    } else if (operation == DATA_OPERATION_GET_LABEL) {
        value = getUserSwitchActionLabel(g_selectUserSwitchOptions[cursor]);
    }
}

static void onSelectUserSwitchAction(uint16_t value) {
    popPage();
    applyUserSwitchAction(g_selectUserSwitchIndex, (persist_conf::UserSwitchAction)value);
}

bool isUserSwitchActionSelectActive() {
    return SelectFromEnumPage::getActiveSelectEnumDefinitionFunc() == selectUserSwitchActionItems;
}

// a long press of a user switch, or a click while its action is None; while a
// select page of a user switch action is open it closes it
void selectUserSwitchAction(int switchIndex) {
    if (
        getActivePageId() == PAGE_ID_RESET_AND_POWER_MENU ||
        getActivePageId() == PAGE_ID_SHUTDOWN ||
        getActivePageId() == PAGE_ID_ENTERING_STANDBY ||
        getActivePageId() == PAGE_ID_STANDBY ||
        getActivePageId() == PAGE_ID_SAVING ||
        getActivePageId() == PAGE_ID_DISPLAY_OFF ||
        getActivePageId() == PAGE_ID_WELCOME
    ) {
        return;
    }

    if (isUserSwitchActionSelectActive()) {
        SelectFromEnumPage::popSelectFromEnumPage();
        return;
    }

    if (isFrontPanelLocked()) {
        g_deviceAppContext.errorMessage("Front panel is locked!");
        return;
    }

    g_selectUserSwitchIndex = switchIndex;
    g_selectUserSwitchNumOptions = getUserSwitchActionOptions(switchIndex, g_selectUserSwitchOptions);
    clearFoundWidgetAtDown();
    pushSelectFromEnumPage(selectUserSwitchActionItems, persist_conf::devConf.userSwitchActions[switchIndex], nullptr, onSelectUserSwitchAction);
}

// the long touch of a user switch of the simulator front panel
// (FrontPanelAppContext::getLongTouchActionHook): the user switch of the
// touched widget
void action_select_user_switch_action() {
    static const int CLICK_ACTIONS[persist_conf::NUM_USER_SWITCHES] = {
        ACTION_ID_USER_SWITCH1_CLICKED,
        ACTION_ID_USER_SWITCH2_CLICKED,
        ACTION_ID_USER_SWITCH3_CLICKED,
        ACTION_ID_USER_SWITCH4_CLICKED
    };
    int action = getWidgetAction(getFoundWidgetAtDown());
    for (int i = 0; i < persist_conf::NUM_USER_SWITCHES; i++) {
        if (CLICK_ACTIONS[i] == action) {
            selectUserSwitchAction(i);
            return;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Trigger (PAGE_ID_SYS_SETTINGS_TRIGGER)

void SysSettingsTriggerPage::readSettings() {
    m_sourceOrig = m_source = trigger::g_triggerSource;
    m_delayOrig = m_delay = trigger::g_triggerDelay;
    m_initiateContinuouslyOrig = m_initiateContinuously = trigger::g_triggerContinuousInitializationEnabled;
    m_initiateAllOrig = m_initiateAll = trigger::g_triggerInitiateAll;
}

void SysSettingsTriggerPage::onDelaySet(float value) {
    popPage();
    SysSettingsTriggerPage *page = (SysSettingsTriggerPage *)getActivePage();
    page->m_delay = value;
}

void SysSettingsTriggerPage::editDelay() {
    NumericKeypadOptions options;

    options.editValueUnit = UNIT_SECOND;

    options.def = 0;
    options.min = 0;
    options.max = 3600;

    options.flags.signButtonEnabled = true;
    options.flags.dotButtonEnabled = true;

    startNumericKeypad("Trigger delay", Value(m_delay, UNIT_SECOND), options, onDelaySet, 0, 0);
}

int SysSettingsTriggerPage::getDirty() {
    return
        m_sourceOrig != m_source ||
        m_delayOrig != m_delay ||
        m_initiateContinuouslyOrig != m_initiateContinuously  ||
        m_initiateAllOrig != m_initiateAll;
}

void SysSettingsTriggerPage::set() {
    if (getDirty()) {
        trigger::setSource(m_source);
        trigger::setDelay(m_delay);
        trigger::enableInitiateContinuous(m_initiateContinuously);
        trigger::enableInitiateAll(m_initiateAll);

        popPage();
    }
}

// the Source dropdown of the page; its options (TRIGGER_SOURCES of the
// project) are in the order of trigger::Source, so the index is also the
// source, which the Select of the page shows a child by
void data_trigger_source(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getTriggerPage();
    if (!page) {
        return;
    }
    if (operation == DATA_OPERATION_GET) {
        value = (int)page->m_source;
    } else if (operation == DATA_OPERATION_SET) {
        int source = value.getInt();
        if (source >= trigger::SOURCE_BUS && source <= trigger::SOURCE_PIN3) {
            page->m_source = (trigger::Source)source;
        }
    }
}

void data_trigger_delay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getTriggerPage();
        if (page) {
            value = Value(page->m_delay, UNIT_SECOND);
        }
    }
}

// the switches of the page set these data items

void data_trigger_initiate_continuously(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getTriggerPage();
        if (page) {
            value = page->m_initiateContinuously;
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = getTriggerPage();
        if (page) {
            page->m_initiateContinuously = value.getInt() != 0;
        }
    }
}

void data_trigger_initiate_all(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getTriggerPage();
        if (page) {
            value = page->m_initiateAll;
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = getTriggerPage();
        if (page) {
            page->m_initiateAll = value.getInt() != 0;
        }
    }
}

void data_trigger_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = trigger::getState();
    }
}

void data_trigger_is_manual(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = trigger::g_triggerSource == trigger::SOURCE_MANUAL && !trigger::isTriggered();
    }
}

void action_trigger_edit_delay() {
    ((SysSettingsTriggerPage *)getActivePage())->editDelay();
}

void action_trigger_show_general_settings() {
    Page *page = getActivePage();
    if (page && page->getDirty()) {
        page->set();
    }
    pushPage(PAGE_ID_SYS_SETTINGS_TRIGGER);
}

////////////////////////////////////////////////////////////////////////////////
// Digital I/O pins (PAGE_ID_SYS_SETTINGS_IO)

// The functions of the function dropdown of a pin, in the order of its options
// (IO_PIN_FUNCTIONS[pin] of the project). The UART is only a function of DIN1
// and DOUT1, the last one of their lists.
static const io_pins::Function INPUT_FUNCTIONS[] = {
    io_pins::FUNCTION_NONE,
    io_pins::FUNCTION_INPUT,
    io_pins::FUNCTION_INHIBIT,
    io_pins::FUNCTION_SYSTRIG,
    io_pins::FUNCTION_DLOGTRIG,
    io_pins::FUNCTION_UART
};

// no PWM: BB3+ has no PWM driver for the IO port yet
static const io_pins::Function OUTPUT_FUNCTIONS[] = {
    io_pins::FUNCTION_NONE,
    io_pins::FUNCTION_OUTPUT,
    io_pins::FUNCTION_FAULT,
    io_pins::FUNCTION_ON_COUPLE,
    io_pins::FUNCTION_TOUTPUT,
    io_pins::FUNCTION_UART
};

static const io_pins::Function *getPinFunctions(int pin, int &numFunctions) {
    if (pin < DOUT1) {
        numFunctions = sizeof(INPUT_FUNCTIONS) / sizeof(INPUT_FUNCTIONS[0]) - (pin == DIN1 ? 0 : 1);
        return INPUT_FUNCTIONS;
    }
    numFunctions = sizeof(OUTPUT_FUNCTIONS) / sizeof(OUTPUT_FUNCTIONS[0]) - (pin == DOUT1 ? 0 : 1);
    return OUTPUT_FUNCTIONS;
}

// The rows of the UART dropdowns, in the order of their options
// (UART_BAUD_RATES, UART_DATA_BITS, UART_PARITIES, UART_STOP_BITS of the
// project). The baud rates are uart::BAUD_RATES, the parities 0 none, 1 even,
// 2 odd.
static const uint32_t UART_DATA_BITS[] = { 6, 7, 8 };
static const uint32_t UART_STOP_BITS[] = { 1, 2 };
static const uint32_t NUM_UART_PARITIES = 3;
static_assert(uart::NUM_BAUD_RATES == 4, "UART_BAUD_RATES of the project has the labels of uart::BAUD_RATES");

// the index of the value in the values, -1 if it is not one of them
static int getOptionIndex(const uint32_t *values, int numValues, uint32_t value) {
    for (int i = 0; i < numValues; i++) {
        if (values[i] == value) {
            return i;
        }
    }
    return -1;
}

void SysSettingsIOPinsPage::readSettings() {
    for (int i = 0; i < NUM_IO_PINS; i++) {
        m_polarityOrig[i] = m_polarity[i] = (io_pins::Polarity)io_pins::g_ioPins[i].polarity;
        m_functionOrig[i] = m_function[i] = (io_pins::Function)io_pins::g_ioPins[i].function;
    }

	m_uartMode = m_uartModeOrig = io_pins::g_uartMode;

    m_uartBaudRate = m_uartBaudRateOrig = io_pins::g_uartBaudRate;
    m_uartDataBits = m_uartDataBitsOrig = io_pins::g_uartDataBits;
    m_uartStopBits = m_uartStopBitsOrig = io_pins::g_uartStopBits;
    m_uartParity = m_uartParityOrig = io_pins::g_uartParity;
}

// the function of the pin from its dropdown, with the functions of the other
// pins that follow from it
void SysSettingsIOPinsPage::setFunction(int pin, io_pins::Function function) {
    if (m_function[pin] != function) {
		using namespace io_pins;

        // the GPIO line of the pin (both for the UART) couldn't be requested
        if (function != FUNCTION_NONE) {
            bool available = function == FUNCTION_UART
                ? platform::isPinAvailable(DIN1) && platform::isPinAvailable(DOUT1)
                : platform::isPinAvailable(pin);
            if (!available) {
                g_deviceAppContext.errorMessage("The pin can't be used (see the debug log)");
                return;
            }
        }

        if (pin == DIN1 && m_function[DIN1] == FUNCTION_UART) {
            m_function[DOUT1] = FUNCTION_NONE;
        }

        if (pin == DOUT1 && m_function[DOUT1] == FUNCTION_UART) {
            m_function[DIN1] = FUNCTION_NONE;
        }

        m_function[pin] = function;

        if (pin == DIN1 && function == FUNCTION_UART) {
            m_function[DOUT1] = FUNCTION_UART;
        }

        if (pin == DOUT1 && function == FUNCTION_UART) {
            m_function[DIN1] = FUNCTION_UART;
        }

        // one input at most is the system trigger or the DLOG trigger
        if (function == FUNCTION_SYSTRIG || function == FUNCTION_DLOGTRIG) {
            for (int otherPin = DIN1; otherPin < DOUT1; otherPin++) {
                if (otherPin != pin && m_function[otherPin] == function) {
                    m_function[otherPin] = FUNCTION_NONE;
                }
            }
        }
    }
}

int SysSettingsIOPinsPage::getDirty() {
    for (int i = 0; i < NUM_IO_PINS; ++i) {
        if (m_polarityOrig[i] != m_polarity[i] || m_functionOrig[i] != m_function[i]) {
            return true;
        }
    }
	if (m_uartMode != m_uartModeOrig || m_uartBaudRate != m_uartBaudRateOrig || m_uartDataBits != m_uartDataBitsOrig || m_uartStopBits != m_uartStopBitsOrig || m_uartParity != m_uartParityOrig) {
		return true;
	}
    return false;
}

void SysSettingsIOPinsPage::set() {
    if (getDirty()) {
		io_pins::g_uartMode = m_uartMode;
        io_pins::g_uartBaudRate = m_uartBaudRate;
        io_pins::g_uartDataBits = m_uartDataBits;
        io_pins::g_uartStopBits = m_uartStopBits;
        io_pins::g_uartParity = m_uartParity;

		for (int i = 0; i < NUM_IO_PINS; i++) {
            io_pins::setPinPolarity(i, m_polarity[i]);
            io_pins::setPinFunction(i, m_function[i]);
        }

        uart::reinit();

		readSettings();
    }
}

void data_io_pins(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = (int)NUM_IO_PINS;
    }
}

void data_io_pin_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
		const char *g_pin_label[] = {
			"#1 Din1",
			"#2 Din2",
			"#3 Din3",
			"#4 Dout1",
			"#5 Dout2",
			"#6 Dout3",
		};
		static_assert(sizeof(g_pin_label) / sizeof(g_pin_label[0]) == NUM_IO_PINS, "a label for each pin");
        value = g_pin_label[cursor];
    }
}

// the polarity dropdown of the pin; its options (IO_PIN_POLARITIES of the
// project) are in the order of io_pins::Polarity
void data_io_pin_polarity(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getIOPinsPage();
    if (!page) {
        return;
    }
    int pin = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = (int)page->m_polarity[pin];
    } else if (operation == DATA_OPERATION_SET) {
        int polarity = value.getInt();
        if (polarity == io_pins::POLARITY_NEGATIVE || polarity == io_pins::POLARITY_POSITIVE) {
            page->m_polarity[pin] = (io_pins::Polarity)polarity;
        }
    }
}

// the children of the Select widget io_pin_function_view: the settings of the
// pin
enum IoPinFunctionView {
    IO_PIN_FUNCTION_VIEW_PWM,
    IO_PIN_FUNCTION_VIEW_UART,
    IO_PIN_FUNCTION_VIEW_POLARITY_AND_STATE
};

void data_io_pin_function_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto page = getIOPinsPage();
        if (page) {
            if (page->m_function[cursor] == io_pins::FUNCTION_PWM) {
                value = IO_PIN_FUNCTION_VIEW_PWM;
            } else if (page->m_function[cursor] == io_pins::FUNCTION_UART) {
                value = IO_PIN_FUNCTION_VIEW_UART;
            } else {
                value = IO_PIN_FUNCTION_VIEW_POLARITY_AND_STATE;
            }
        }
    }
}

// the function dropdown of the pin (options IO_PIN_FUNCTIONS[pin] of the
// project); no option is selected for a function the dropdown doesn't offer
// (e.g. PWM from SCPI)
void data_io_pin_function(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getIOPinsPage();
    if (!page) {
        return;
    }
    int pin = widgetCursor.cursor;
    int numFunctions;
    const io_pins::Function *functions = getPinFunctions(pin, numFunctions);
    if (operation == DATA_OPERATION_GET) {
        value = -1;
        for (int i = 0; i < numFunctions; i++) {
            if (functions[i] == page->m_function[pin]) {
                value = i;
            }
        }
    } else if (operation == DATA_OPERATION_SET) {
        int index = value.getInt();
        if (index >= 0 && index < numFunctions) {
            page->setFunction(pin, functions[index]);
        }
    }
}

// the children of the Select widget io_pin_state; the state of an output pin
// can be changed (io_pin_toggle_state) if its function is output, on the page
// and in effect
enum IoPinState {
    IO_PIN_STATE_INACTIVE,
    IO_PIN_STATE_ACTIVE,
    IO_PIN_STATE_INACTIVE_CHANGEABLE,
    IO_PIN_STATE_ACTIVE_CHANGEABLE,
    IO_PIN_STATE_UNASSIGNED
};

void data_io_pin_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto page = getIOPinsPage();
        if (page) {
            int pin = cursor;
            if (page->m_function[pin] == io_pins::FUNCTION_NONE) {
                value = IO_PIN_STATE_UNASSIGNED;
            } else {
                bool active = io_pins::getPinState(pin);

                // the state with the polarity of the page
                if (page->m_polarity[pin] != io_pins::g_ioPins[pin].polarity) {
                    active = !active;
                }

                if (pin >= DOUT1 && page->m_function[pin] == io_pins::FUNCTION_OUTPUT && io_pins::g_ioPins[pin].function == io_pins::FUNCTION_OUTPUT) {
                    value = active ? IO_PIN_STATE_ACTIVE_CHANGEABLE : IO_PIN_STATE_INACTIVE_CHANGEABLE;
                } else {
                    value = active ? IO_PIN_STATE_ACTIVE : IO_PIN_STATE_INACTIVE;
                }
            }
        }
    }
}

// the UART mode dropdown, in the row of DIN1 while it is the UART; its options
// (IO_PIN_UART_MODES of the project) are in the order of uart::UartMode
void data_io_pin_uart_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getIOPinsPage();
    if (!page) {
        return;
    }
    if (operation == DATA_OPERATION_GET) {
        value = (int)page->m_uartMode;
    } else if (operation == DATA_OPERATION_SET) {
        int uartMode = value.getInt();
        if (uartMode >= uart::UART_MODE_BUFFER && uartMode <= uart::UART_MODE_BOOKMARK) {
            page->m_uartMode = (uart::UartMode)uartMode;
        }
    }
}

void data_io_pin_is_uart_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		auto page = getIOPinsPage();
		if (page) {
			value = page->m_function[0] == io_pins::FUNCTION_UART;
		}
	}
}

// the dropdowns of the UART rows

void data_io_pin_uart_baud(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getIOPinsPage();
    if (!page) {
        return;
    }
    if (operation == DATA_OPERATION_GET) {
        value = uart::getBaudRateIndex(page->m_uartBaudRate);
    } else if (operation == DATA_OPERATION_SET) {
        int index = value.getInt();
        if (index >= 0 && index < uart::NUM_BAUD_RATES) {
            page->m_uartBaudRate = uart::BAUD_RATES[index];
        }
    }
}

void data_io_pin_uart_data_bits(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getIOPinsPage();
    if (!page) {
        return;
    }
    int numValues = (int)(sizeof(UART_DATA_BITS) / sizeof(UART_DATA_BITS[0]));
    if (operation == DATA_OPERATION_GET) {
        value = getOptionIndex(UART_DATA_BITS, numValues, page->m_uartDataBits);
    } else if (operation == DATA_OPERATION_SET) {
        int index = value.getInt();
        if (index >= 0 && index < numValues) {
            page->m_uartDataBits = UART_DATA_BITS[index];
        }
    }
}

void data_io_pin_uart_parity(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getIOPinsPage();
    if (!page) {
        return;
    }
    if (operation == DATA_OPERATION_GET) {
        value = (int)page->m_uartParity;
    } else if (operation == DATA_OPERATION_SET) {
        int parity = value.getInt();
        if (parity >= 0 && parity < (int)NUM_UART_PARITIES) {
            page->m_uartParity = (uint32_t)parity;
        }
    }
}

void data_io_pin_uart_stop_bits(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getIOPinsPage();
    if (!page) {
        return;
    }
    int numValues = (int)(sizeof(UART_STOP_BITS) / sizeof(UART_STOP_BITS[0]));
    if (operation == DATA_OPERATION_GET) {
        value = getOptionIndex(UART_STOP_BITS, numValues, page->m_uartStopBits);
    } else if (operation == DATA_OPERATION_SET) {
        int index = value.getInt();
        if (index >= 0 && index < numValues) {
            page->m_uartStopBits = UART_STOP_BITS[index];
        }
    }
}

void action_io_pin_toggle_state() {
    int pin = getFoundWidgetAtDown().cursor;
    io_pins::setPinState(pin, io_pins::getPinState(pin) ? 0 : 1);
}

////////////////////////////////////////////////////////////////////////////////
// Ramp and delay of the power channels (PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY,
// power_channels::getRampAndDelay, setRampAndDelay), the page edits copies of
// them.
//
// Coupling and tracking work as over SCPI (and as in BB3): the follower of a
// series or parallel coupling has a read-only row, the leader's row edits the
// coupled channel and the leader's coupling fields give the follower the same
// ramp and delay; an edit of a tracked channel changes all the tracked
// channels, within the range that all of them accept.

// the module of the power channel is the follower of a series or parallel
// coupling
static bool isFollowerChannel(int powerChannelIndex) {
    int slotIndex, channelIndex;
    return power_channels::getChannelAddress(powerChannelIndex, slotIndex, channelIndex) && coupling::isFollower(slotIndex);
}

// an edit of the row of the power channel changes the other power channel too
static bool isLinkedChannel(int powerChannelIndex, int otherPowerChannelIndex) {
    return otherPowerChannelIndex == powerChannelIndex ||
        (tracking::isTracked(powerChannelIndex) && tracking::isTracked(otherPowerChannelIndex));
}

// sets the value of the row of the power channel and of its linked channels
template <typename T>
static void setLinkedValue(T *values, int powerChannelIndex, T value) {
    if (isFollowerChannel(powerChannelIndex)) {
        return;
    }
    for (int i = 0; i < CH_NUM; i++) {
        if (isLinkedChannel(powerChannelIndex, i)) {
            values[i] = value;
        }
    }
}

// the minimum and the maximum of a value of the row of the power channel: the
// range that all the linked channels accept
static float getLinkedMin(const float *mins, int powerChannelIndex) {
    float min = mins[powerChannelIndex];
    for (int i = 0; i < CH_NUM; i++) {
        if (isLinkedChannel(powerChannelIndex, i)) {
            min = MAX(min, mins[i]);
        }
    }
    return min;
}

static float getLinkedMax(const float *maxs, int powerChannelIndex) {
    float max = maxs[powerChannelIndex];
    for (int i = 0; i < CH_NUM; i++) {
        if (isLinkedChannel(powerChannelIndex, i)) {
            max = MIN(max, maxs[i]);
        }
    }
    return max;
}

void SysSettingsRampAndDelayPage::readSettings() {
    for (int i = 0; i < CH_NUM; i++) {
        power_channels::RampAndDelay rampAndDelay;
        power_channels::getRampAndDelay(i, rampAndDelay);

        rampState[i] = rampStateOrig[i] = rampAndDelay.enabled;

        triggerVoltage[i] = triggerVoltageOrig[i] = rampAndDelay.triggerVoltage;
        triggerVoltageMin[i] = rampAndDelay.triggerVoltageMin;
        triggerVoltageMax[i] = rampAndDelay.triggerVoltageMax;

        triggerCurrent[i] = triggerCurrentOrig[i] = rampAndDelay.triggerCurrent;
        triggerCurrentMin[i] = rampAndDelay.triggerCurrentMin;
        triggerCurrentMax[i] = rampAndDelay.triggerCurrentMax;

        voltageRampDuration[i] = voltageRampDurationOrig[i] = rampAndDelay.voltageRampDuration;
        voltageRampDurationMin[i] = rampAndDelay.voltageRampDurationMin;

        currentRampDuration[i] = currentRampDurationOrig[i] = rampAndDelay.currentRampDuration;

        outputDelayDuration[i] = outputDelayDurationOrig[i] = rampAndDelay.outputDelayDuration;
    }

    version++;
}

int SysSettingsRampAndDelayPage::getDirty() {
    for (int i = 0; i < CH_NUM; i++) {
        if (rampState[i] != rampStateOrig[i]) {
            return 1;
        }

        if (triggerVoltage[i] != triggerVoltageOrig[i] || triggerCurrent[i] != triggerCurrentOrig[i]) {
            return 1;
        }
        if (voltageRampDuration[i] != voltageRampDurationOrig[i] || currentRampDuration[i] != currentRampDurationOrig[i]) {
            return 1;
        }
        if (outputDelayDuration[i] != outputDelayDurationOrig[i]) {
            return 1;
        }
    }
    return 0;
}

void SysSettingsRampAndDelayPage::set() {
    power_channels::RampAndDelay rampAndDelay[CH_MAX];
    for (int i = 0; i < CH_NUM; i++) {
        rampAndDelay[i].enabled = rampState[i];
        rampAndDelay[i].triggerVoltage = triggerVoltage[i];
        rampAndDelay[i].triggerCurrent = triggerCurrent[i];
        rampAndDelay[i].voltageRampDuration = voltageRampDuration[i];
        rampAndDelay[i].currentRampDuration = currentRampDuration[i];
        rampAndDelay[i].outputDelayDuration = outputDelayDuration[i];
    }

    int err = power_channels::setRampAndDelay(rampAndDelay);
    if (err) {
        scpiErrorMessage(err);
        return;
    }

    popPage();
}

void SysSettingsRampAndDelayPage::toggleRampState(int powerChannelIndex) {
    setLinkedValue(rampState, powerChannelIndex, !rampState[powerChannelIndex]);
    version++;
}

void SysSettingsRampAndDelayPage::setTriggerVoltage(int powerChannelIndex, float value) {
    setLinkedValue(triggerVoltage, powerChannelIndex, value);
    version++;
}

void SysSettingsRampAndDelayPage::setTriggerCurrent(int powerChannelIndex, float value) {
    setLinkedValue(triggerCurrent, powerChannelIndex, value);
    version++;
}

void SysSettingsRampAndDelayPage::setVoltageRampDuration(int powerChannelIndex, float value) {
    setLinkedValue(voltageRampDuration, powerChannelIndex, value);
    version++;
}

void SysSettingsRampAndDelayPage::setCurrentRampDuration(int powerChannelIndex, float value) {
    setLinkedValue(currentRampDuration, powerChannelIndex, value);
    version++;
}

void SysSettingsRampAndDelayPage::setOutputDelayDuration(int powerChannelIndex, float value) {
    setLinkedValue(outputDelayDuration, powerChannelIndex, value);
    version++;
}

Value SysSettingsRampAndDelayPage::getRefreshState() {
    return Value((version << 24) | (g_focusDataId << 8) | (g_focusCursor.cursor & 0xFF), VALUE_TYPE_UINT32);
}

void SysSettingsRampAndDelayPage::draw(const WidgetCursor &widgetCursor) {
    auto page = getRampAndDelayPage();
    if (!page) {
        return;
    }

    const Widget *widget = widgetCursor.widget;
    const Style* style = getStyle(widget->style);
    drawRectangle(widgetCursor.x, widgetCursor.y, widgetCursor.w, widgetCursor.h, style);

    float drawVoltageRamps = (g_focusDataId != DATA_ID_CHANNEL_I_TRIGGER_VALUE && g_focusDataId != DATA_ID_CHANNEL_CURRENT_RAMP_DURATION);
    float T = 1E-3f;
    float limit = 1E-3f;

    // the follower's ramp is the leader's
    bool drawn[CH_MAX];
    for (int powerChannelIndex = 0; powerChannelIndex < CH_NUM; powerChannelIndex++) {
        drawn[powerChannelIndex] = page->rampState[powerChannelIndex] && !isFollowerChannel(powerChannelIndex);
    }

    for (int powerChannelIndex = 0; powerChannelIndex < CH_NUM; powerChannelIndex++) {
        if (drawn[powerChannelIndex]) {
            T = MAX(T, page->outputDelayDuration[powerChannelIndex] + (drawVoltageRamps ? page->voltageRampDuration[powerChannelIndex] : page->currentRampDuration[powerChannelIndex]));
            limit = MAX(limit, (drawVoltageRamps ? page->triggerVoltage[powerChannelIndex] : page->triggerCurrent[powerChannelIndex]));
        }
    }

    T *= 1.1f;
    limit *= 1.1f;

    for (int powerChannelIndex = 0; powerChannelIndex < CH_NUM; powerChannelIndex++) {
        if (drawn[powerChannelIndex] && powerChannelIndex != g_focusCursor.cursor) {
            page->drawRamp(widgetCursor, powerChannelIndex, drawVoltageRamps, T, limit);
        }
    }

    if (g_focusCursor.cursor >= 0 && g_focusCursor.cursor < CH_NUM && drawn[g_focusCursor.cursor]) {
        page->drawRamp(widgetCursor, g_focusCursor.cursor, drawVoltageRamps, T, limit);
        page->drawRamp(widgetCursor, g_focusCursor.cursor, drawVoltageRamps, T, limit, 1);
    }
}

void SysSettingsRampAndDelayPage::drawRamp(const WidgetCursor &widgetCursor, int powerChannelIndex, bool drawVoltageRamps, float T, float limit, int yOffset) {
    const Widget *widget = widgetCursor.widget;
    const Style* style = getStyle(widget->style);
    font::Font font = styleGetFont(style);
    int textHeight = font.getHeight();

    float delay = outputDelayDuration[powerChannelIndex];
    float duration = (drawVoltageRamps ? voltageRampDuration[powerChannelIndex] : currentRampDuration[powerChannelIndex]);

    float step = (drawVoltageRamps ? triggerVoltage[powerChannelIndex] : triggerCurrent[powerChannelIndex]);

    int x1 = widgetCursor.x;
    int x2 = x1 + (int)roundf(delay * (widgetCursor.w - 1) / T);
    int x3 = x1 + (int)roundf((delay + duration)  * (widgetCursor.w - 1) / T);
    int x4 = widgetCursor.x + widgetCursor.w - 1;

    int y1 = widgetCursor.y + widgetCursor.h - 1;
    int y2 = y1 - (int)roundf(step * (widgetCursor.h - 1) / limit);

    y1 -= yOffset;
    y2 -= yOffset;

    char label[20];
    snprintf(label, sizeof(label), "Ch%d %s", powerChannelIndex + 1, (drawVoltageRamps ? "U" : "I"));

    display::setColor(COLOR_ID_CHANNEL1);

    display::drawHLine(x1, y1, x2 - x1);
    drawLine(x2, y1, x3, y2);
    display::drawHLine(x3, y2, x4 - x3);

    if (yOffset) {
        int textWidth = display::measureStr(label, -1, font, 0);
        display::drawStr(label, -1,
            x4 - textWidth, y2 - textHeight > widgetCursor.y ? y2 - textHeight : y2,
            widgetCursor.x, widgetCursor.y, widgetCursor.x + widgetCursor.w - 1, widgetCursor.y + widgetCursor.h - 1,
            font, -1
        );
    }
}

// The trigger level (the step of the ramp) of the power channel (cursor): the
// voltage for UNIT_VOLT, otherwise the current.
static void triggerValueOperation(Unit unit, DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    bool isVoltage = unit == UNIT_VOLT;
    if (operation == DATA_OPERATION_GET || operation == DATA_OPERATION_GET_EDIT_VALUE) {
        auto page = getRampAndDelayPage();
        if (page) {
            value = Value(isVoltage ? page->triggerVoltage[cursor] : page->triggerCurrent[cursor], unit);
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = getRampAndDelayPage();
        if (page) {
            if (isVoltage) {
                page->setTriggerVoltage(cursor, value.getFloat());
            } else {
                page->setTriggerCurrent(cursor, value.getFloat());
            }
        }
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = isVoltage ? "Voltage step" : "Current step";
    } else if (operation == DATA_OPERATION_GET_MIN) {
        auto page = getRampAndDelayPage();
        if (page) {
            value = Value(getLinkedMin(isVoltage ? page->triggerVoltageMin : page->triggerCurrentMin, cursor), unit);
        }
    } else if (operation == DATA_OPERATION_GET_MAX || operation == DATA_OPERATION_GET_LIMIT) {
        auto page = getRampAndDelayPage();
        if (page) {
            value = Value(getLinkedMax(isVoltage ? page->triggerVoltageMax : page->triggerCurrentMax, cursor), unit);
        }
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = unit;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    }
}

void data_channel_u_trigger_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    triggerValueOperation(UNIT_VOLT, operation, widgetCursor, value);
}

void data_channel_i_trigger_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    triggerValueOperation(UNIT_AMPER, operation, widgetCursor, value);
}

void data_ramp_and_delay_list(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getRampAndDelayPage();
    if (!page) {
        return;
    }

    if (operation == DATA_OPERATION_COUNT) {
        value = CH_NUM;
    } else if (operation == DATA_OPERATION_GET) {
        value = Value((void *)SysSettingsRampAndDelayPage::draw, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_GET_CANVAS_REFRESH_STATE) {
        value = page->getRefreshState();
    }
}

void data_channel_ramp_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto page = getRampAndDelayPage();
        if (page) {
            // 2: the follower's read-only row
            value = isFollowerChannel(cursor) ? 2 : (page->rampState[cursor] ? 1 : 0);
        }
    }
}

static void getRampAndDelayDurationStepValues(Value &value) {
    auto stepValues = getStepValues(value);

    static float values[] = { 0.001f, 0.01f, 0.1f, 1.0f };
    stepValues->values = values;
    stepValues->count = sizeof(values) / sizeof(float);
    stepValues->unit = UNIT_SECOND;

    stepValues->encoderSettings.accelerationEnabled = true;
    stepValues->encoderSettings.range = stepValues->values[0] * 10.0f;
    stepValues->encoderSettings.step = stepValues->values[0];

    stepValues->encoderSettings.mode = edit_mode_step::g_rampAndDelayDurationEncoderMode;

    value = 1;
}

// A duration of the power channels on the page: the voltage ramp, the current
// ramp or the output delay.
struct RampAndDelayDuration {
    float (SysSettingsRampAndDelayPage::*durations)[CH_MAX];
    void (SysSettingsRampAndDelayPage::*setDuration)(int powerChannelIndex, float value);
    const char *name;
    bool allowZero;
};

static const RampAndDelayDuration VOLTAGE_RAMP_DURATION = {
    &SysSettingsRampAndDelayPage::voltageRampDuration, &SysSettingsRampAndDelayPage::setVoltageRampDuration, "U ramp dur.", false
};

static const RampAndDelayDuration CURRENT_RAMP_DURATION = {
    &SysSettingsRampAndDelayPage::currentRampDuration, &SysSettingsRampAndDelayPage::setCurrentRampDuration, "I ramp dur.", true
};

static const RampAndDelayDuration OUTPUT_DELAY_DURATION = {
    &SysSettingsRampAndDelayPage::outputDelayDuration, &SysSettingsRampAndDelayPage::setOutputDelayDuration, "Out. delay", true
};

// the duration of the power channel (cursor)
static void rampAndDelayDurationOperation(const RampAndDelayDuration &duration, DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET || operation == DATA_OPERATION_GET_EDIT_VALUE) {
        auto page = getRampAndDelayPage();
        if (page) {
            value = Value((page->*duration.durations)[cursor], UNIT_SECOND);
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = getRampAndDelayPage();
        if (page) {
            (page->*duration.setDuration)(cursor, value.getFloat());
        }
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = duration.name;
    } else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
        value = duration.allowZero ? 1 : 0;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value(RAMP_DURATION_MIN_VALUE, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(RAMP_DURATION_MAX_VALUE, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_LIMIT) {
        value = Value(RAMP_DURATION_MAX_VALUE, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        getRampAndDelayDurationStepValues(value);
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        edit_mode_step::g_rampAndDelayDurationEncoderMode = (EncoderMode)value.getInt();
    }
}

void data_channel_voltage_ramp_duration(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET_MIN) {
        // the minimum of the module
        auto page = getRampAndDelayPage();
        if (page) {
            value = Value(getLinkedMin(page->voltageRampDurationMin, widgetCursor.cursor), UNIT_SECOND);
        }
    } else {
        rampAndDelayDurationOperation(VOLTAGE_RAMP_DURATION, operation, widgetCursor, value);
    }
}

void data_channel_current_ramp_duration(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    rampAndDelayDurationOperation(CURRENT_RAMP_DURATION, operation, widgetCursor, value);
}

void data_channel_output_delay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    rampAndDelayDurationOperation(OUTPUT_DELAY_DURATION, operation, widgetCursor, value);
}

void action_channel_toggle_ramp_state() {
    auto page = getRampAndDelayPage();
    if (page) {
        page->toggleRampState(getFoundWidgetAtDown().cursor);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Display (PAGE_ID_SYS_SETTINGS_DISPLAY, PAGE_ID_SYS_SETTINGS_DISPLAY_TEST)

// the Theme dropdown of the page: the index of the theme in themes
void data_selected_theme(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = (int)persist_conf::devConf.selectedThemeIndex;
	} else if (operation == DATA_OPERATION_SET) {
		int themeIndex = value.getInt();
		if (themeIndex >= 0 && themeIndex < (int)getThemesCount() && themeIndex != persist_conf::devConf.selectedThemeIndex) {
			persist_conf::setSelectedThemeIndex((uint8_t)themeIndex);
			display::onThemeChanged();
			refreshScreen();
		}
	}
}

// the names of the themes of the assets, the options of the Theme dropdown
void data_themes(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		// the themes don't change: made once, in the GUI thread
		static Value g_themes;
		if (!g_themes.isArray()) {
			g_themes = makeOptions((int)getThemesCount(), [](int i) { return Value(getThemeName(i)); });
		}
		value = g_themes;
	}
}

void data_animations_duration(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(persist_conf::devConf.animationsDuration, UNIT_SECOND);
    }
}

static void onSetAnimationsDuration(float value) {
    popPage();
    persist_conf::setAnimationsDuration(value);
}

void action_edit_animations_duration() {
    NumericKeypadOptions options;

    options.editValueUnit = UNIT_SECOND;

    options.min = 0.0f;
    options.max = 2.0f;
    options.def = CONF_DEFAULT_ANIMATIONS_DURATION;

    options.enableDefButton();
    options.flags.signButtonEnabled = false;
    options.flags.dotButtonEnabled = true;

    startNumericKeypad("Animation duration", Value(persist_conf::devConf.animationsDuration, UNIT_SECOND), options, onSetAnimationsDuration, 0, 0);
}

////////////////////////////////////////////////////////////////////////////////
// System information (PAGE_ID_SYS_INFO) and the error marks of the system
// settings in the main menu and on the system settings page

static bool getSysInfoHasError() {
    for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; i++) {
        temperature::TempSensorTemperature &tempSensor = temperature::sensors[i];
        if (tempSensor.isInstalled() && !tempSensor.isTestOK()) {
            return true;
        }
    }
    return
        // FAN
        (fan::g_testResult == TEST_FAILED || fan::g_testResult == TEST_WARNING) ||
        // Battery
        platform::battery::g_testResult == TEST_FAILED ||
        // Storage
        eez::storage::g_testResult == TEST_FAILED;
}

void data_sys_info_has_error(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getSysInfoHasError();
    }
}

void data_sys_settings_has_error(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (getSysInfoHasError()
            // System temp & fan
            || temperature::isAnyTripped()
            // Ethernet
            || ethernet::g_testResult == TEST_FAILED
            // Mqtt
            || (persist_conf::devConf.mqttEnabled && mqtt::g_connectionState == mqtt::CONNECTION_STATE_ERROR)
        ) ? 1 : 0;
    }
}

void data_sys_info_firmware_ver(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(FIRMWARE_VERSION_STRING);
    }
}

void data_sys_info_serial_no(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(getSerialNumber());
    }
}

void data_sys_info_cpu(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static char text[32];
        const char *revision = platform::getBoardRevision();
        snprintf(text, sizeof(text), "%s%s%s", CPU_NAME, *revision ? " " : "", revision);
        value = text;
    }
}

// the children of the Select widget sys_info_battery_status
enum BatteryStatus {
    BATTERY_STATUS_FAILED,
    BATTERY_STATUS_OK,
    // not tested
    BATTERY_STATUS_NOT_INSTALLED
};

void data_sys_info_battery_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        if (platform::battery::g_testResult == TEST_FAILED) {
            value = BATTERY_STATUS_FAILED;
        } else if (platform::battery::g_testResult == TEST_OK) {
            value = BATTERY_STATUS_OK;
        } else {
            value = BATTERY_STATUS_NOT_INSTALLED;
        }
    }
}

void data_battery(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(platform::battery::g_battery, UNIT_VOLT);
    }
}

// the children of the Select widget sys_info_storage_status (system info page)
enum StorageStatus {
    STORAGE_STATUS_OK,
    STORAGE_STATUS_FAILED
};

void data_sys_info_storage_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = eez::storage::g_testResult == TEST_FAILED ? STORAGE_STATUS_FAILED : STORAGE_STATUS_OK;
    }
}

void data_sys_on_time_total(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static char text[64];
        ontime::counterToString(text, sizeof(text), ontime::g_systemCounter.getTotalTime());
        value = text;
    }
}

void data_sys_on_time_last(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static char text[64];
        ontime::counterToString(text, sizeof(text), ontime::g_systemCounter.getLastTime());
        value = text;
    }
}

} // namespace gui
} // namespace eez
