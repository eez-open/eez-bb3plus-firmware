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
#include <string.h>

#include <bb3/firmware.h>

#include <bb3/serial_scpi.h>

namespace eez {

using namespace scpi;

namespace serial {

TestResult g_testResult = TEST_FAILED;

static const size_t OUTPUT_BUFFER_MAX_SIZE = 16 * 1024;
static char g_outputBuffer[OUTPUT_BUFFER_MAX_SIZE];

static size_t serialWrite(void *writeContext, const char *data, size_t len) {
    console::write(data, len);
    return len;
}

scpi_t g_scpiContext;
static ScpiChannel g_scpiChannel(g_scpiContext, "serial", g_outputBuffer, OUTPUT_BUFFER_MAX_SIZE, serialWrite);

static bool g_isConnected;

////////////////////////////////////////////////////////////////////////////////

void init() {
    initScpi();
    g_testResult = TEST_OK;

#ifdef EEZ_PLATFORM_SIMULATOR
    char banner[64];
    snprintf(banner, sizeof(banner), "EEZ BB3+ simulator v%s\n", FIRMWARE_VERSION_STRING);
    console::write(banner, strlen(banner));
#endif
}

void onLineStateChanged(bool connected) {
    bool wasConnected = isConnected();
    g_isConnected = connected;
    if (isConnected() && !wasConnected) {
        g_scpiChannel.connect();
    } else if (!isConnected() && wasConnected) {
        onRemoteClientDisconnected();
    }
}

void onInput(char ch) {
    if (g_testResult == TEST_OK) {
        input(g_scpiContext, &ch, 1);
    }
}

bool isConnected() {
    return g_testResult == TEST_OK && g_isConnected;
}

void initScpi() {
    g_scpiChannel.init();
}

} // namespace serial
} // namespace eez
