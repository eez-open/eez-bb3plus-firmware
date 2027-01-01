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

#if defined(EEZ_PLATFORM_SIMULATOR)

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>
#include <mutex>
#include <string>

#include <eez/core/util.h>

#include <bb3/firmware.h>
#include <bb3/temp_sensor.h>
#include <bb3/io_pins.h>
#include <bb3/uart.h>
#include <bb3/module/module.h>
#include <bb3/module/module-bridge-local.h>
#include <bb3/platform/platform.h>
#include <bb3/platform/ethernet.h>
#include <bb3/push/push_protocol.h>
#include <bb3/platform/simulator/simulator.h>
#include <bb3/platform/simulator/board.h>
#include <bb3/platform/simulator/loads_file.h>
#include <bb3/platform/simulator/front_panel.h>

// last: Windows.h defines macros (e.g. interface) that break the other headers
#ifdef _WIN32
#undef INPUT
#undef OUTPUT
#include <Shlobj.h>
#include <Windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace eez {

namespace simulator {

static float g_temperature[temp_sensor::NUM_TEMP_SENSORS];

void setTemperature(int sensor, float value) {
    g_temperature[sensor] = value;
}

float getTemperature(int sensor) {
    return g_temperature[sensor];
}

void exit() {
    eez::shutdown();
}

static std::string g_stateFolder;
static bool g_safeMode;
static uint16_t g_pushPort = push::PUSH_PORT;
static uint16_t g_debuggerPort = DEBUGGER_TCP_PORT;
static bool g_localhostOnly;

static void usage(const char *message, const char *arg) {
    fprintf(stderr, "%s: %s\n", message, arg);
    fprintf(stderr,
        "Options:\n"
        "  --state <folder>        data folder (default ~/.bb3_plus_sim_64bit)\n"
        "  --push-port <port>      push port (default %d)\n"
        "  --debugger-port <port>  flow debugger port (default %d)\n"
        "  --localhost             listen only on 127.0.0.1\n",
        (int)push::PUSH_PORT, (int)DEBUGGER_TCP_PORT);
    fflush(stderr);
    ::exit(2);
}

static uint16_t parsePort(const char *option, const char *value) {
    char *end;
    long port = strtol(value, &end, 10);
    if (*value == 0 || *end != 0 || port < 1 || port > 65535) {
        usage("Invalid port", option);
    }
    return (uint16_t)port;
}

void parseCommandLine(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        bool hasValue = i + 1 < argc;
        if (strcmp(arg, "--state") == 0 && hasValue) {
            g_stateFolder = argv[++i];
            while (g_stateFolder.size() > 1 && (g_stateFolder.back() == '/' || g_stateFolder.back() == '\\')) {
                g_stateFolder.pop_back();
            }
        } else if (strcmp(arg, "--push-port") == 0 && hasValue) {
            g_pushPort = parsePort(arg, argv[++i]);
        } else if (strcmp(arg, "--debugger-port") == 0 && hasValue) {
            g_debuggerPort = parsePort(arg, argv[++i]);
        } else if (strcmp(arg, "--safe-mode") == 0) {
            g_safeMode = true;
        } else if (strcmp(arg, "--localhost") == 0) {
            g_localhostOnly = true;
        } else {
            usage("Unknown option or missing value", arg);
        }
    }
}

void keepTimerResolution() {
#ifdef _WIN32
    // fails on Windows 10, which always keeps the resolution
    PROCESS_POWER_THROTTLING_STATE state = {};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
    state.StateMask = 0;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state));
#endif
}

} // namespace simulator

namespace platform {

void init() {
    for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; ++i) {
        simulator::g_temperature[i] = 25.0f;
    }

    simulator::readLoadsFile();

    loadDynamicModuleLibraries();
    gui::initModuleTypes();
}

void tick() {
}

bool powerOff() {
    return false;
}

bool reboot() {
    return false;
}

const char *getBoardRevision() {
    return "";
}

bool isSafeMode() {
    return simulator::g_safeMode;
}

bool getSysmcuVersion(int &, int &) {
    return false;
}

static int g_pins[NUM_IO_PINS];

int readPin(int pin) {
    return g_pins[pin];
}

void writePin(int pin, int state) {
    g_pins[pin] = state;
}

bool isPinAvailable(int pin) {
    return pin >= 0 && pin < NUM_IO_PINS;
}

// The DIN sampler: the readings are made when they are read, each from the
// pin states at that moment or from the test counter at the time of the
// reading. A backlog longer than DIN_SAMPLER_MAX_BACKLOG (the control thread
// was held up) is lost. The position of a sync pulse is from its time, on the
// clock of the readings.
static const float DIN_SAMPLER_MAX_RATE = 1000000.0f;
static const double DIN_SAMPLER_MAX_BACKLOG = 0.25;
// the positions of the sync pulses not read yet
static const uint32_t DIN_SAMPLER_MAX_SYNCS = 16;

static bool g_dinSamplerRunning;
static double g_dinSamplerPeriod;
static std::chrono::steady_clock::time_point g_dinSamplerStartTime;
static uint64_t g_dinSamplerNextSeq;
static double g_testDinHz = -1;

struct DinSamplerSync {
    uint32_t syncSeq;
    uint32_t seq;
    float fraction;
};
static DinSamplerSync g_dinSamplerSyncs[DIN_SAMPLER_MAX_SYNCS];
static uint32_t g_dinSamplerFirstSync;
static uint32_t g_dinSamplerNumSyncs;

// seconds since the first call
static double getDinSamplerTime(std::chrono::steady_clock::time_point time) {
    static std::chrono::steady_clock::time_point epoch = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(time - epoch).count();
}

// the inputs it samples, a bit for each (bit 0 is DIN1)
static uint8_t getSampledDinPins() {
    static const uint8_t ALL_PINS = 0x07;
    static uint8_t pins = 0;
    if (pins == 0) {
        const char *value = getenv("BB3PLUS_TEST_DIN_PINS");
        for (; value && *value; value++) {
            if (*value >= '1' && *value <= '3') {
                pins |= 1 << (*value - '1');
            }
        }
        if (pins == 0) {
            pins = ALL_PINS;
        }
    }
    return pins;
}

int getDinSamplerInputs(uint8_t pins[NUM_DIN_SAMPLER_INPUTS]) {
    int count = 0;
    for (uint8_t i = 0; i < NUM_DIN_SAMPLER_INPUTS; i++) {
        if (getSampledDinPins() & (1 << i)) {
            pins[count++] = DIN1 + i;
        }
    }
    return count;
}

// from a bit for each input to a bit for each one that is sampled
static uint8_t getDinReading(uint8_t inputs) {
    uint8_t reading = 0;
    int count = 0;
    for (int i = 0; i < NUM_DIN_SAMPLER_INPUTS; i++) {
        if (getSampledDinPins() & (1 << i)) {
            reading |= ((inputs >> i) & 1) << count++;
        }
    }
    return reading;
}

float getDinSamplerMaxRate() {
    return DIN_SAMPLER_MAX_RATE;
}

float startDinSampler(float period) {
    if (g_testDinHz < 0) {
        const char *value = getenv("BB3PLUS_TEST_DIN_HZ");
        g_testDinHz = value ? atof(value) : 0;
    }
    if (!(period > 0)) {
        g_dinSamplerRunning = false;
        return 0;
    }
    if (period < 1.0f / DIN_SAMPLER_MAX_RATE) {
        period = 1.0f / DIN_SAMPLER_MAX_RATE;
    }
    g_dinSamplerRunning = true;
    g_dinSamplerPeriod = period;
    g_dinSamplerStartTime = std::chrono::steady_clock::now();
    getDinSamplerTime(g_dinSamplerStartTime);
    g_dinSamplerNextSeq = 0;
    g_dinSamplerNumSyncs = 0;
    return period;
}

uint32_t readDinSampler(uint8_t *readings, uint32_t maxCount, uint32_t &seq) {
    if (!g_dinSamplerRunning) {
        return 0;
    }

    double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_dinSamplerStartTime).count();
    // the readings taken by now: 0 .. taken - 1
    uint64_t taken = (uint64_t)(elapsed / g_dinSamplerPeriod) + 1;
    uint64_t maxBacklog = (uint64_t)(DIN_SAMPLER_MAX_BACKLOG / g_dinSamplerPeriod) + 1;
    uint64_t next = g_dinSamplerNextSeq;
    if (taken - next > maxBacklog) {
        next = taken - maxBacklog;
    }
    uint64_t count = taken - next;
    if (count > maxCount) {
        count = maxCount;
    }

    seq = (uint32_t)next;
    if (g_testDinHz > 0) {
        double startTime = getDinSamplerTime(g_dinSamplerStartTime);
        for (uint32_t i = 0; i < count; i++) {
            double time = startTime + (double)(next + i) * g_dinSamplerPeriod;
            readings[i] = getDinReading((uint8_t)((uint64_t)(time * g_testDinHz) & 0x07));
        }
    } else {
        uint8_t reading = getDinReading((uint8_t)((g_pins[DIN1] ? 1 : 0) | (g_pins[DIN2] ? 2 : 0) | (g_pins[DIN3] ? 4 : 0)));
        memset(readings, reading, (size_t)count);
    }
    g_dinSamplerNextSeq = next + count;
    return (uint32_t)count;
}

void onDinSamplerSyncPulse(uint32_t syncSeq) {
    if (!g_dinSamplerRunning) {
        return;
    }
    // the reading n is taken at n * period from the start, in the middle of
    // its period (the positions n to n + 1)
    double position = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_dinSamplerStartTime).count() / g_dinSamplerPeriod + 0.5;
    double reading = floor(position);
    if (g_dinSamplerNumSyncs == DIN_SAMPLER_MAX_SYNCS) {
        g_dinSamplerFirstSync = (g_dinSamplerFirstSync + 1) % DIN_SAMPLER_MAX_SYNCS;
        g_dinSamplerNumSyncs--;
    }
    DinSamplerSync &sync = g_dinSamplerSyncs[(g_dinSamplerFirstSync + g_dinSamplerNumSyncs) % DIN_SAMPLER_MAX_SYNCS];
    sync.syncSeq = syncSeq;
    sync.seq = (uint32_t)(uint64_t)reading;
    sync.fraction = (float)(position - reading);
    g_dinSamplerNumSyncs++;
}

bool readDinSamplerSync(uint32_t &syncSeq, uint32_t &seq, float &fraction) {
    if (!g_dinSamplerRunning || g_dinSamplerNumSyncs == 0) {
        return false;
    }
    const DinSamplerSync &sync = g_dinSamplerSyncs[g_dinSamplerFirstSync];
    syncSeq = sync.syncSeq;
    seq = sync.seq;
    fraction = sync.fraction;
    g_dinSamplerFirstSync = (g_dinSamplerFirstSync + 1) % DIN_SAMPLER_MAX_SYNCS;
    g_dinSamplerNumSyncs--;
    return true;
}

// the UART: SIMUlator:UART receives, SIMUlator:UART? returns what was sent
static std::mutex g_uartMutex;
static bool g_uartOpen;
static std::string g_uartTransmitted;
static const size_t UART_TRANSMITTED_MAX_SIZE = 64 * 1024;

bool uartOpen(const UartFormat &format) {
    std::lock_guard<std::mutex> lock(g_uartMutex);
    g_uartOpen = true;
    return true;
}

void uartClose() {
    std::lock_guard<std::mutex> lock(g_uartMutex);
    g_uartOpen = false;
}

bool uartTransmit(const uint8_t *data, size_t size) {
    std::lock_guard<std::mutex> lock(g_uartMutex);
    if (!g_uartOpen || g_uartTransmitted.size() + size > UART_TRANSMITTED_MAX_SIZE) {
        return false;
    }
    g_uartTransmitted.append((const char *)data, size);
    return true;
}

uint16_t getPushPort() {
    return simulator::g_pushPort;
}

uint16_t getDebuggerPort() {
    return simulator::g_debuggerPort;
}

bool isLocalhostOnly() {
    return simulator::g_localhostOnly;
}

// the simulated board (board.h), as r1B4 with the K3C fix
bool hasCouplingRelays() {
    return true;
}

uint8_t getCouplingBoardFlags() {
    return 0;
}

void requestCouplingRelays(uint8_t relays) {
    eez::simulator::board::requestRelays(relays);
}

bool getCouplingRelays(uint8_t &relays) {
    if (eez::simulator::board::isSwitchingRelays()) {
        return false;
    }
    relays = eez::simulator::board::getRelays();
    return true;
}

// the simulated board (board.h)
void setAcPower(bool on) {
    eez::simulator::board::requestAcPower(on);
}

bool isAcPowerOn() {
    return eez::simulator::board::isAcPowerOn();
}

bool switchAcPowerOff(uint32_t timeoutMs) {
    eez::simulator::board::requestAcPower(false);
    uint32_t start = millis();
    while (eez::simulator::board::isAcPowerOn() || eez::simulator::board::isSwitchingAcPower()) {
        if (millis() - start >= timeoutMs) {
            return false;
        }
        sleepMs(1);
    }
    return true;
}

bool resetModules(uint32_t) {
    return true;
}

// the window of the simulator has no backlight
void setBacklight(bool, uint8_t) {
}

bool flushBacklight(uint32_t) {
    return true;
}

// the simulated board (board.h)
void playBuzzer(const uint16_t *steps, int numSteps) {
    uint16_t pattern[BUZZER_PATTERN_SIZE] = {};
    for (int i = 0; i < numSteps && i < BUZZER_PATTERN_SIZE; i++) {
        pattern[i] = steps[i];
    }
    eez::simulator::board::playBuzzer(pattern);
}

float readTemperature(int sensor) {
    return simulator::getTemperature(sensor);
}

// a fan with 3000 RPM at 100 %, it stalls below 10 % (a manual level of
// 1 .. 9 % tests the fan failure)
static int g_fanLevel = 10;

void setFanLevel(int level) {
    g_fanLevel = level < 0 ? 0 : level > 100 ? 100 : level;
}

FanState getFanState() {
    FanState state;
    state.installed = true;
    state.stall = g_fanLevel > 0 && g_fanLevel < 10;
    state.level = g_fanLevel;
    state.rpm = g_fanLevel >= 10 ? 30 * g_fanLevel : 0;
    return state;
}

std::string getDataFolderPath() {
    if (!simulator::g_stateFolder.empty()) {
        return simulator::g_stateFolder;
    }
#ifdef _WIN32
    char profilePath[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_PROFILE, NULL, 0, profilePath))) {
        return std::string(profilePath) + (sizeof(void *) == 4 ? "\\.bb3_plus_sim" : "\\.bb3_plus_sim_64bit");
    }
    return sizeof(void *) == 4 ? ".bb3_plus_sim" : ".bb3_plus_sim_64bit";
#elif defined(__EMSCRIPTEN__)
    // kept by the browser (src/emscripten/pre.js)
    return "/data";
#else
    const char *homeDir = getenv("HOME");
    if (!homeDir) {
        struct passwd *pw = getpwuid(getuid());
        homeDir = pw ? pw->pw_dir : "";
    }
    return std::string(homeDir) + (sizeof(void *) == 4 ? "/.bb3_plus_sim" : "/.bb3_plus_sim_64bit");
#endif
}

} // namespace platform

namespace simulator {

void uartReceive(const char *text, size_t textLen) {
    {
        std::lock_guard<std::mutex> lock(platform::g_uartMutex);
        if (!platform::g_uartOpen) {
            return;
        }
    }
    uart::onReceived((const uint8_t *)text, textLen);
}

std::string uartTakeTransmitted() {
    std::lock_guard<std::mutex> lock(platform::g_uartMutex);
    std::string text;
    text.swap(platform::g_uartTransmitted);
    return text;
}

} // namespace simulator
} // namespace eez

#endif
