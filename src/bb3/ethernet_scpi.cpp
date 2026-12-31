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
#include <bb3/gui/remote_input.h>
#include <bb3/storage/file_transfer.h>

#include <bb3/platform/ethernet.h>

namespace eez {

using namespace scpi;

namespace ethernet {

TestResult g_testResult = TEST_FAILED;

// the port the SCPI server listens on, 0 if it doesn't
static uint16_t g_serverPort;

static void beginServer() {
    g_serverPort = persist_conf::devConf.ethernetScpiPort;
    eez::platform::ethernet::beginServer(g_serverPort);
}

////////////////////////////////////////////////////////////////////////////////

// The connections of the SCPI port (MAX_SCPI_CLIENTS), each with its own SCPI context:
// error queue, status registers, selected channel, output. Their commands are executed
// one after another in the SCPI thread.

static const size_t OUTPUT_BUFFER_MAX_SIZE = 1024;
static char g_outputBuffers[MAX_SCPI_CLIENTS][OUTPUT_BUFFER_MAX_SIZE];

static size_t ethernetClientWrite(void *writeContext, const char *data, size_t len) {
    return eez::platform::ethernet::writeScpiBuffer((int)(intptr_t)writeContext, data, (uint32_t)len);
}

static scpi_t g_scpiContexts[MAX_SCPI_CLIENTS];

static_assert(MAX_SCPI_CLIENTS == 4, "a channel for each client");
static ScpiChannel g_scpiChannels[MAX_SCPI_CLIENTS] = {
    ScpiChannel(g_scpiContexts[0], "ethernet1", g_outputBuffers[0], OUTPUT_BUFFER_MAX_SIZE, ethernetClientWrite, (void *)0),
    ScpiChannel(g_scpiContexts[1], "ethernet2", g_outputBuffers[1], OUTPUT_BUFFER_MAX_SIZE, ethernetClientWrite, (void *)1),
    ScpiChannel(g_scpiContexts[2], "ethernet3", g_outputBuffers[2], OUTPUT_BUFFER_MAX_SIZE, ethernetClientWrite, (void *)2),
    ScpiChannel(g_scpiContexts[3], "ethernet4", g_outputBuffers[3], OUTPUT_BUFFER_MAX_SIZE, ethernetClientWrite, (void *)3),
};

// the status of a power up goes to the first client after it
static unsigned g_powerOnCount;

static bool g_isClientConnected[MAX_SCPI_CLIENTS];
// the order of the connections, for getUploadContext
static uint32_t g_connectionNumbers[MAX_SCPI_CLIENTS];
static uint32_t g_lastConnectionNumber;

static bool isClient(int client) {
    return client >= 0 && client < MAX_SCPI_CLIENTS;
}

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
    for (auto &channel : g_scpiChannels) {
        channel.sharePowerOn(g_powerOnCount);
        channel.init();
    }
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

void onClientConnected(int client) {
    if (!isClient(client)) {
        return;
    }
    g_isClientConnected[client] = true;
    g_connectionNumbers[client] = ++g_lastConnectionNumber;
    g_scpiChannels[client].connect();
}

void onClientDisconnected(int client) {
    if (!isClient(client)) {
        return;
    }
    g_isClientConnected[client] = false;
    // what it pressed on the display, the encoder or the user switches
    gui::remote_input::onConnectionClosed(&g_scpiContexts[client]);
    file_transfer::onClientDisconnected(&g_scpiContexts[client]);
    // SYSTem:REMote of a client ends with the last one
    if (!isConnected()) {
        onRemoteClientDisconnected();
    }
}

void onInputAvailable(int client) {
    if (!isClient(client)) {
        return;
    }
    char *buffer;
    uint32_t length;
    eez::platform::ethernet::getScpiInputBuffer(client, &buffer, &length);
    if (buffer && length) {
        input(g_scpiContexts[client], (const char *)buffer, length);
    }
    eez::platform::ethernet::releaseScpiInputBuffer(client);
}

void forEachContext(const std::function<void(scpi_t *context)> &fn, bool connectedOnly) {
    for (int client = 0; client < MAX_SCPI_CLIENTS; client++) {
        if (!connectedOnly || g_isClientConnected[client]) {
            fn(&g_scpiContexts[client]);
        }
    }
}

scpi_t *getUploadContext() {
    int found = -1;
    for (int client = 0; client < MAX_SCPI_CLIENTS; client++) {
        if (g_isClientConnected[client] && (found == -1 || g_connectionNumbers[client] > g_connectionNumbers[found])) {
            found = client;
        }
    }
    return found == -1 ? nullptr : &g_scpiContexts[found];
}

uint32_t getIpAddress() {
    return eez::platform::ethernet::localIP();
}

bool isConnected() {
    for (bool connected : g_isClientConnected) {
        if (connected) {
            return true;
        }
    }
    return false;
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
        if (isConnected()) {
            eez::platform::ethernet::disconnectClients();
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
