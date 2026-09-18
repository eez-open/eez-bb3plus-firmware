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

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <bb3/persist_conf_file.h>
#include <bb3/firmware.h>
#include <bb3/persist_conf.h>
#include <bb3/debug_log.h>
#include <bb3/storage/file.h>

static_assert(sizeof(eez::persist_conf::DeviceConfiguration) + 4 <= PERSIST_CONF_SIZE, "DeviceConfiguration doesn't fit in /config.txt");

#define PERSIST_CONF_FILE_PATH "/config.txt"
#define PERSIST_CONF_FILE_HEADER "EEZ-BB3-PERSIST-CONF 1\n"
#define RETRY_INTERVAL_MS 1000U

static uint8_t g_lastPersistConf[PERSIST_CONF_SIZE];
static bool g_lastPersistConfValid;

static int fromHexDigit(int value) {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    return -1;
}

static int readHexDigit(eez::storage::File &file) {
    int value;
    do {
        value = file.read();
    } while (value == ' ' || value == '\t' || value == '\r' || value == '\n');
    return fromHexDigit(value);
}

bool loadPersistConfFile() {
    eez::storage::File file;
    if (!file.open(PERSIST_CONF_FILE_PATH, eez::storage::File::MODE_READ)) {
        return false;
    }

    const char *header = PERSIST_CONF_FILE_HEADER;
    for (size_t index = 0; header[index]; ++index) {
        if (file.read() != header[index]) {
            eez::debug_log::report("error", "system", -1, "Persistent configuration: invalid header in %s", PERSIST_CONF_FILE_PATH);
            return false;
        }
    }

    uint8_t persistConf[PERSIST_CONF_SIZE];
    for (size_t index = 0; index < sizeof(persistConf); ++index) {
        int high = readHexDigit(file);
        int low = readHexDigit(file);
        if (high < 0 || low < 0) {
            eez::debug_log::report("error", "system", -1, "Persistent configuration: invalid data in %s", PERSIST_CONF_FILE_PATH);
            return false;
        }
        persistConf[index] = (uint8_t)((high << 4) | low);
    }

    eez::persist_conf::setPersistConf(persistConf, sizeof(persistConf));
    memcpy(g_lastPersistConf, persistConf, sizeof(g_lastPersistConf));
    g_lastPersistConfValid = true;
    return true;
}

static bool savePersistConfFile(const uint8_t *persistConf) {
    eez::storage::File file;
    if (!file.open(PERSIST_CONF_FILE_PATH, eez::storage::File::MODE_CREATE)) {
        return false;
    }

    static const char hexDigits[] = "0123456789abcdef";
    if (file.write(PERSIST_CONF_FILE_HEADER, strlen(PERSIST_CONF_FILE_HEADER)) != strlen(PERSIST_CONF_FILE_HEADER)) {
        return false;
    }

    char line[64 + 1];
    for (size_t offset = 0; offset < PERSIST_CONF_SIZE; offset += 32) {
        size_t count = PERSIST_CONF_SIZE - offset;
        if (count > 32) {
            count = 32;
        }
        for (size_t index = 0; index < count; ++index) {
            uint8_t value = persistConf[offset + index];
            line[index * 2] = hexDigits[value >> 4];
            line[index * 2 + 1] = hexDigits[value & 0x0f];
        }
        line[count * 2] = '\n';
        if (file.write(line, count * 2 + 1) != count * 2 + 1) {
            return false;
        }
    }

    return file.sync() && file.close();
}

// false if the file can't be written
static bool saveIfChanged() {
    uint8_t persistConf[PERSIST_CONF_SIZE] = {};
    if (!eez::persist_conf::getPersistConf(persistConf, sizeof(persistConf))) {
        // persist_conf::init not called yet
        return true;
    }
    if (g_lastPersistConfValid && memcmp(g_lastPersistConf, persistConf, sizeof(persistConf)) == 0) {
        return true;
    }

    if (!savePersistConfFile(persistConf)) {
        DebugLogError(eez::debug_log::LEVEL_BASIC, "system", "Persistent configuration: cannot write %s: %s", PERSIST_CONF_FILE_PATH, strerror(errno));
        return false;
    }

    memcpy(g_lastPersistConf, persistConf, sizeof(g_lastPersistConf));
    g_lastPersistConfValid = true;
    return true;
}

void tickPersistConfFile(uint64_t nowMs) {
    static uint64_t nextSaveAttemptMs;
    if (nowMs < nextSaveAttemptMs) {
        return;
    }

    if (!saveIfChanged()) {
        nextSaveAttemptMs = nowMs + RETRY_INTERVAL_MS;
    }
}

void savePersistConfFileNow() {
    saveIfChanged();
}
