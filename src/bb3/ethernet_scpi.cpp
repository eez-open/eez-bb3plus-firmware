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

#include <stdio.h>

#include <bb3/firmware.h>

#include <bb3/event_queue.h>
#include <bb3/persist_conf.h>
#include <bb3/serial_scpi.h>
#include <bb3/ethernet_scpi.h>
#include <bb3/push/push.h>

#include <bb3/platform/ethernet.h>

namespace eez {

using namespace scpi;

namespace ethernet {

TestResult g_testResult = TEST_FAILED;

static bool g_isConnected = false;

// the port the SCPI server listens on, 0 if it doesn't
static uint16_t g_serverPort;

static void beginServer() {
    g_serverPort = persist_conf::devConf.ethernetScpiPort;
    eez::platform::ethernet::beginServer(g_serverPort);
}

////////////////////////////////////////////////////////////////////////////////

static const size_t OUTPUT_BUFFER_MAX_SIZE = 1024;
static char g_outputBuffer[OUTPUT_BUFFER_MAX_SIZE];

static size_t ethernetClientWrite(void *writeContext, const char *data, size_t len) {
    return eez::platform::ethernet::writeScpiBuffer(data, (uint32_t)len);
}

scpi_t g_scpiContext;
static ScpiChannel g_scpiChannel(g_scpiContext, "ethernet", g_outputBuffer, OUTPUT_BUFFER_MAX_SIZE, ethernetClientWrite);

////////////////////////////////////////////////////////////////////////////////

void init() {
    initScpi();

    if (!persist_conf::isEthernetEnabled()) {
        g_testResult = TEST_SKIPPED;
        return;
    }

    eez::platform::ethernet::begin();

    g_testResult = TEST_CONNECTING;
}

void initScpi() {
    g_scpiChannel.init();
}

// The link state of the OS network interface: no link is a warning, not a
// failure (the SCPI server works again when the cable is connected).
bool test() {
    if (g_testResult == TEST_OK || g_testResult == TEST_WARNING) {
        TestResult testResult = eez::platform::ethernet::isLinkUp() ? TEST_OK : TEST_WARNING;
        if (testResult != g_testResult) {
            event_queue::pushEvent(testResult == TEST_OK ? event_queue::EVENT_INFO_ETHERNET_CONNECTED : event_queue::EVENT_WARNING_ETHERNET_NOT_CONNECTED);
            g_testResult = testResult;
        }
    }

    if (g_testResult == TEST_FAILED) {
        scpi::generateError(SCPI_ERROR_ETHERNET_TEST_FAILED);
    }

    return g_testResult != TEST_FAILED;
}

void onConnected(bool connected) {
    if (!connected) {
        g_testResult = TEST_WARNING;
        event_queue::pushEvent(event_queue::EVENT_WARNING_ETHERNET_NOT_CONNECTED);
        return;
    }

    if (g_testResult == TEST_WARNING) {
        event_queue::pushEvent(event_queue::EVENT_INFO_ETHERNET_CONNECTED);
    }

    g_testResult = TEST_OK;

    beginServer();
    push::setEnabled(true);
}

void onClientConnected() {
    g_isConnected = true;
    g_scpiChannel.connect();
}

void onClientDisconnected() {
    g_isConnected = false;
    onRemoteClientDisconnected();
}

void onInputAvailable() {
    char *buffer;
    uint32_t length;
    eez::platform::ethernet::getScpiInputBuffer(&buffer, &length);
    if (buffer && length) {
        input(g_scpiContext, (const char *)buffer, length);
        eez::platform::ethernet::releaseScpiInputBuffer();
    }
}

uint32_t getIpAddress() {
    return eez::platform::ethernet::localIP();
}

bool isConnected() {
    return g_isConnected;
}

void update() {
    static TestResult g_testResultAtBoot;

    if (persist_conf::isEthernetEnabled() && !g_shutdownInProgress) {
        auto callBeginServer = g_testResult == TEST_SKIPPED && g_testResultAtBoot == TEST_OK;

        g_testResult = g_testResultAtBoot;

        if (callBeginServer) {
            beginServer();
            push::setEnabled(true);
        } else if (g_serverPort != 0 && g_serverPort != persist_conf::devConf.ethernetScpiPort) {
            // the port is changed: the server listens on the new one at
            // once, the connected client is closed
            g_serverPort = persist_conf::devConf.ethernetScpiPort;
            eez::platform::ethernet::restartScpiServer(g_serverPort);
        }
    } else {
        if (g_isConnected) {
            eez::platform::ethernet::disconnectClients();
            g_isConnected = false;
        }

        eez::platform::ethernet::endServer();
        g_serverPort = 0;
        push::setEnabled(false);

        if (g_testResult != TEST_SKIPPED) {
            g_testResultAtBoot = g_testResult;
        }
        g_testResult = TEST_SKIPPED;
    }
}

} // namespace ethernet
} // namespace eez
