#include <eez/conf-internal.h>

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <bb3/persist_conf_file.h>
#include <bb3/psu/psu.h>
#include <bb3/psu/persist_conf.h>
#include <bb3/sysmcu.h>
#include <eez/fs/fs.h>

#define PERSIST_CONF_SIZE (512U - 16U)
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

static int readHexDigit(eez::File &file) {
    int value;
    do {
        value = file.read();
    } while (value == ' ' || value == '\t' || value == '\r' || value == '\n');
    return fromHexDigit(value);
}

bool loadPersistConfFile() {
    eez::File file;
    if (!file.open(PERSIST_CONF_FILE_PATH, FILE_OPEN_EXISTING | FILE_READ)) {
        return false;
    }

    const char *header = PERSIST_CONF_FILE_HEADER;
    for (size_t index = 0; header[index]; ++index) {
        if (file.read() != header[index]) {
            fprintf(stderr, "Persistent configuration: invalid header in %s\n", PERSIST_CONF_FILE_PATH);
            return false;
        }
    }

    uint8_t persistConf[PERSIST_CONF_SIZE];
    for (size_t index = 0; index < sizeof(persistConf); ++index) {
        int high = readHexDigit(file);
        int low = readHexDigit(file);
        if (high < 0 || low < 0) {
            fprintf(stderr, "Persistent configuration: invalid data in %s\n", PERSIST_CONF_FILE_PATH);
            return false;
        }
        persistConf[index] = (uint8_t)((high << 4) | low);
    }

    eez::psu::persist_conf::setPersistConf(persistConf, sizeof(persistConf));
    memcpy(g_lastPersistConf, persistConf, sizeof(g_lastPersistConf));
    g_lastPersistConfValid = true;
    return true;
}

static bool savePersistConfFile(const uint8_t *persistConf) {
    eez::File file;
    if (!file.open(PERSIST_CONF_FILE_PATH, FILE_CREATE_ALWAYS | FILE_WRITE)) {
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

void tickPersistConfFile(uint64_t now) {
    static uint64_t nextSaveAttemptMs;
    if (!g_persistConfReady || now < nextSaveAttemptMs) {
        return;
    }

    uint8_t persistConf[PERSIST_CONF_SIZE] = {};
    eez::psu::persist_conf::getPersistConf(persistConf, sizeof(persistConf));
    if (g_lastPersistConfValid && memcmp(g_lastPersistConf, persistConf, sizeof(persistConf)) == 0) {
        return;
    }

    if (!savePersistConfFile(persistConf)) {
        fprintf(stderr, "Persistent configuration: cannot write %s: %s\n", PERSIST_CONF_FILE_PATH, strerror(errno));
        nextSaveAttemptMs = now + RETRY_INTERVAL_MS;
        return;
    }

    memcpy(g_lastPersistConf, persistConf, sizeof(g_lastPersistConf));
    g_lastPersistConfValid = true;
}

#endif
