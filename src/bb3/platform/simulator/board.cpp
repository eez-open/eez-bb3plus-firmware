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
#include <string.h>

#include <chrono>
#include <mutex>
#include <vector>

#if !defined(__EMSCRIPTEN__)
#include <SDL.h>
#endif

#include <bb3/module/module.h>
#include <bb3/platform/simulator/board.h>

namespace eez {
namespace simulator {
namespace board {

////////////////////////////////////////////////////////////////////////////////
// The circuit
//
// Nodes: the nets of the coupling relays (coupling_net_t) for the slots with
// the power connectors, two more nodes for each other slot. The closed relay
// contacts join nets into one node. Elements:
// - a power stage between In+ and In- of a slot with a power module
// - the load of a slot between its Out+ and Out-
// - a tiny conductance from every node to the ground, so that nodes that
//   nothing drives (an open terminal) have a voltage
//
// A power stage is piecewise linear, solved by guessing the region of each
// stage (CV, CC, sinking; with the output off open, the down programmer
// sinking or the reverse diode conducting), solving the linear circuit and
// correcting the guesses until they fit.

// Output resistance of a power stage in CV (two stages in parallel need one).
static const double R_OUT = 0.001;
// Reverse diode across a power stage with the output off.
static const double DIODE_U = 0.6;
static const double DIODE_R = 0.01;
// A power stage with the output off, not conducting.
static const double G_OFF = 1e-6;
// From every node to the ground.
static const double G_LEAK = 1e-9;
// A load of 0 ohm.
static const double R_LOAD_MIN = 1e-6;

static const float LOAD_DEF = 10.0f;

static const int NUM_POWER_SLOTS = NUM_SLOTS;
static const int NUM_NODES = COUPLING_NET_COUNT + 2 * NUM_SLOTS;

// REGION_DP: the output is off, the down programmer sinks towards u_set below
// i_sink_max (at i_sink_max it is REGION_SINK)
enum Region { REGION_CV, REGION_CC, REGION_SINK, REGION_OFF, REGION_DP, REGION_DIODE };

struct Slot {
    bool hasStage;
    bb3_sim_power_stage_t stage;
    float load;
    Region region;
    bb3_sim_power_point_t point;
    bool dibFaultPull;
    bool dibFaultEdge;
};

static std::mutex g_mutex;
static Slot g_slots[NUM_POWER_SLOTS];
static bool g_dirty = true;
static coupling_relays_t g_relays;
static ac_power_t g_acPower;
static bool g_testDibFaultPull;
static bool g_initialized;

static uint32_t nowMs() {
    using namespace std::chrono;
    return (uint32_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

static void init() {
    if (g_initialized) {
        return;
    }
    g_initialized = true;
    for (int i = 0; i < NUM_POWER_SLOTS; i++) {
        g_slots[i].load = LOAD_DEF;
        g_slots[i].region = REGION_CV;
    }
    coupling_relays_init(&g_relays, 0);
    ac_power_init(&g_acPower);
}

// the relays switch with the time
static void tick() {
    init();
    if (coupling_relays_tick(&g_relays, nowMs())) {
        g_dirty = true;
    }
    ac_power_tick(&g_acPower, nowMs());
}

// The relay net of the slot's channel (CH1 slot 1, CH2 slot 2, CH3 slot 4), -1
// for the other slots.
static int channelOfSlot(int slotIndex) {
    return slotIndex == 0 ? 0 : slotIndex == 1 ? 1 : slotIndex == 3 ? 2 : -1;
}

struct Terminals {
    int inPos, inNeg, outPos, outNeg;
};

static Terminals terminalsOfSlot(int slotIndex) {
    switch (channelOfSlot(slotIndex)) {
    case 0:
        return { COUPLING_NET_CH1_IN_POS, COUPLING_NET_CH1_OUT_NEG, COUPLING_NET_CH1_OUT_POS, COUPLING_NET_CH1_OUT_NEG };
    case 1:
        return { COUPLING_NET_CH2_IN_POS, COUPLING_NET_CH2_IN_NEG, COUPLING_NET_CH2_OUT_POS, COUPLING_NET_CH2_OUT_NEG };
    case 2:
        return { COUPLING_NET_CH3_IN_POS, COUPLING_NET_CH3_IN_NEG, COUPLING_NET_CH3_OUT_POS, COUPLING_NET_CH3_OUT_NEG };
    default: {
        // the power stage on its own terminals
        int pos = COUPLING_NET_COUNT + 2 * slotIndex;
        return { pos, pos + 1, pos, pos + 1 };
    }
    }
}

static int findNode(int *parent, int node) {
    while (parent[node] != node) {
        node = parent[node] = parent[parent[node]];
    }
    return node;
}

// Gaussian elimination with partial pivoting, a is n x n (row major), b gets x.
static void solveLinear(double *a, double *b, int n) {
    for (int col = 0; col < n; col++) {
        int pivot = col;
        for (int row = col + 1; row < n; row++) {
            if (fabs(a[row * n + col]) > fabs(a[pivot * n + col])) {
                pivot = row;
            }
        }
        if (pivot != col) {
            for (int k = 0; k < n; k++) {
                double t = a[col * n + k];
                a[col * n + k] = a[pivot * n + k];
                a[pivot * n + k] = t;
            }
            double t = b[col];
            b[col] = b[pivot];
            b[pivot] = t;
        }
        double d = a[col * n + col];
        if (d == 0) {
            continue;
        }
        for (int row = col + 1; row < n; row++) {
            double f = a[row * n + col] / d;
            if (f != 0) {
                for (int k = col; k < n; k++) {
                    a[row * n + k] -= f * a[col * n + k];
                }
                b[row] -= f * b[col];
            }
        }
    }
    for (int row = n - 1; row >= 0; row--) {
        double s = b[row];
        for (int k = row + 1; k < n; k++) {
            s -= a[row * n + k] * b[k];
        }
        double d = a[row * n + row];
        b[row] = d != 0 ? s / d : 0;
    }
}

// The current out of In+ of a power stage in its region, for the voltage u.
static double stageCurrent(const Slot &slot, double u) {
    const bb3_sim_power_stage_t &stage = slot.stage;
    switch (slot.region) {
    case REGION_CV:
    case REGION_DP:
        return (stage.u_set - u) / R_OUT;
    case REGION_CC:
        return stage.i_set;
    case REGION_SINK:
        return -stage.i_sink_max;
    case REGION_DIODE:
        return (-DIODE_U - u) / DIODE_R;
    case REGION_OFF:
    default:
        return -u * G_OFF;
    }
}

// The region that fits the voltage u, starting from the current region.
static Region fittingRegion(const Slot &slot, double u) {
    const bb3_sim_power_stage_t &stage = slot.stage;
    double iCv = (stage.u_set - u) / R_OUT;
    if (!stage.output_enabled) {
        if (u < -DIODE_U) {
            return REGION_DIODE;
        }
        // the down programmer sinks also with the output off, it never sources
        if (stage.i_sink_max <= 0 || iCv >= 0) {
            return REGION_OFF;
        }
        return iCv <= -stage.i_sink_max ? REGION_SINK : REGION_DP;
    }
    switch (slot.region) {
    case REGION_CC:
        return iCv >= stage.i_set ? REGION_CC : REGION_CV;
    case REGION_SINK:
        return iCv <= -stage.i_sink_max ? REGION_SINK : REGION_CV;
    default:
        if (iCv > stage.i_set) {
            return REGION_CC;
        }
        if (iCv < -stage.i_sink_max) {
            return REGION_SINK;
        }
        return REGION_CV;
    }
}

static void solve() {
    // the nodes joined by the closed contacts
    int parent[NUM_NODES];
    for (int i = 0; i < NUM_NODES; i++) {
        parent[i] = i;
    }
    const coupling_contact_t *contacts;
    int numContacts = coupling_relays_contacts(g_relays.board, &contacts);
    for (int i = 0; i < numContacts; i++) {
        int other = (g_relays.output & contacts[i].relay) ? contacts[i].normally_open : contacts[i].normally_closed;
        if (other != COUPLING_NET_NONE) {
            parent[findNode(parent, contacts[i].common)] = findNode(parent, other);
        }
    }
    int index[NUM_NODES];
    int n = 0;
    for (int i = 0; i < NUM_NODES; i++) {
        if (findNode(parent, i) == i) {
            index[i] = n++;
        }
    }
    for (int i = 0; i < NUM_NODES; i++) {
        index[i] = index[findNode(parent, i)];
    }

    for (int i = 0; i < NUM_POWER_SLOTS; i++) {
        if (g_slots[i].hasStage && !g_slots[i].stage.output_enabled) {
            g_slots[i].region = REGION_OFF;
        } else if (g_slots[i].hasStage && (g_slots[i].region == REGION_OFF || g_slots[i].region == REGION_DIODE)) {
            g_slots[i].region = REGION_CV;
        }
    }

    double a[NUM_NODES * NUM_NODES];
    double b[NUM_NODES];
    double u[NUM_POWER_SLOTS] = {};

    auto conductance = [&](int p, int q, double g) {
        p = index[p];
        q = index[q];
        a[p * n + p] += g;
        a[q * n + q] += g;
        a[p * n + q] -= g;
        a[q * n + p] -= g;
    };
    // current i into p, out of q
    auto current = [&](int p, int q, double i) {
        b[index[p]] += i;
        b[index[q]] -= i;
    };

    for (int iteration = 0; iteration < 64; iteration++) {
        memset(a, 0, sizeof(double) * n * n);
        memset(b, 0, sizeof(double) * n);
        for (int i = 0; i < n; i++) {
            a[i * n + i] += G_LEAK;
        }

        for (int i = 0; i < NUM_POWER_SLOTS; i++) {
            Slot &slot = g_slots[i];
            Terminals t = terminalsOfSlot(i);
            if (isfinite(slot.load)) {
                conductance(t.outPos, t.outNeg, 1.0 / fmax(slot.load, R_LOAD_MIN));
            }
            if (!slot.hasStage) {
                continue;
            }
            switch (slot.region) {
            case REGION_CV:
            case REGION_DP:
                conductance(t.inPos, t.inNeg, 1.0 / R_OUT);
                current(t.inPos, t.inNeg, slot.stage.u_set / R_OUT);
                break;
            case REGION_CC:
                current(t.inPos, t.inNeg, slot.stage.i_set);
                break;
            case REGION_SINK:
                current(t.inPos, t.inNeg, -slot.stage.i_sink_max);
                break;
            case REGION_DIODE:
                conductance(t.inPos, t.inNeg, 1.0 / DIODE_R);
                current(t.inPos, t.inNeg, -DIODE_U / DIODE_R);
                break;
            case REGION_OFF:
                conductance(t.inPos, t.inNeg, G_OFF);
                break;
            }
        }

        solveLinear(a, b, n);

        bool changed = false;
        for (int i = 0; i < NUM_POWER_SLOTS; i++) {
            Slot &slot = g_slots[i];
            if (!slot.hasStage) {
                continue;
            }
            Terminals t = terminalsOfSlot(i);
            u[i] = b[index[t.inPos]] - b[index[t.inNeg]];
            Region region = fittingRegion(slot, u[i]);
            if (region != slot.region) {
                slot.region = region;
                changed = true;
            }
        }
        if (!changed) {
            break;
        }
    }

    for (int i = 0; i < NUM_POWER_SLOTS; i++) {
        Slot &slot = g_slots[i];
        if (!slot.hasStage) {
            continue;
        }
        slot.point.u = (float)u[i];
        slot.point.i = (float)stageCurrent(slot, u[i]);
        slot.point.cc = slot.region == REGION_CC;
        slot.point.cv = slot.region == REGION_CV;
    }

    g_dirty = false;
}

////////////////////////////////////////////////////////////////////////////////
// bb3_sim_board_t

static bool validSlot(int slotIndex) {
    return slotIndex >= 0 && slotIndex < NUM_POWER_SLOTS;
}

static void setPowerStage(int slotIndex, const bb3_sim_power_stage_t *stage) {
    if (!validSlot(slotIndex)) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    Slot &slot = g_slots[slotIndex];
    if (!slot.hasStage || memcmp(&slot.stage, stage, sizeof(*stage)) != 0) {
        slot.hasStage = true;
        slot.stage = *stage;
        g_dirty = true;
    }
}

static void getPowerPoint(int slotIndex, bb3_sim_power_point_t *point) {
    memset(point, 0, sizeof(*point));
    if (!validSlot(slotIndex)) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    tick();
    if (g_dirty) {
        solve();
    }
    if (g_slots[slotIndex].hasStage) {
        *point = g_slots[slotIndex].point;
    }
}

static void setLoad(int slotIndex, float ohm) {
    if (!validSlot(slotIndex)) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    if (!(g_slots[slotIndex].load == ohm)) {
        g_slots[slotIndex].load = ohm;
        g_dirty = true;
    }
}

static float getLoad(int slotIndex) {
    if (!validSlot(slotIndex)) {
        return LOAD_DEF;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    return g_slots[slotIndex].load;
}

static bool dibFaultLow() {
    if (g_testDibFaultPull) {
        return true;
    }
    for (int i = 0; i < NUM_POWER_SLOTS; i++) {
        if (g_slots[i].dibFaultPull) {
            return true;
        }
    }
    return false;
}

// every slot sees the falling edge
static void setDibFaultPull(bool &pull, bool value) {
    bool wasLow = dibFaultLow();
    pull = value;
    if (!wasLow && dibFaultLow()) {
        for (int i = 0; i < NUM_POWER_SLOTS; i++) {
            g_slots[i].dibFaultEdge = true;
        }
    }
}

static void setDibFault(int slotIndex, bool pullLow) {
    if (!validSlot(slotIndex)) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    setDibFaultPull(g_slots[slotIndex].dibFaultPull, pullLow);
}

static bool isDibFaultLowForModule() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return dibFaultLow();
}

static bool takeDibFaultEdge(int slotIndex) {
    if (!validSlot(slotIndex)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    bool edge = g_slots[slotIndex].dibFaultEdge;
    g_slots[slotIndex].dibFaultEdge = false;
    return edge;
}

static const bb3_sim_board_t g_board = {
    setPowerStage,
    getPowerPoint,
    setLoad,
    getLoad,
    setDibFault,
    isDibFaultLowForModule,
    takeDibFaultEdge,
};

const bb3_sim_board_t *get() {
    return &g_board;
}

void resetSlot(int slotIndex) {
    if (!validSlot(slotIndex)) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    Slot &slot = g_slots[slotIndex];
    slot.hasStage = false;
    slot.region = REGION_CV;
    memset(&slot.point, 0, sizeof(slot.point));
    setDibFaultPull(slot.dibFaultPull, false);
    slot.dibFaultEdge = false;
    g_dirty = true;
}

coupling_relays_check_t requestRelays(uint8_t combination) {
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    coupling_relays_check_t check = coupling_relays_request(&g_relays, combination, nowMs());
    tick();
    return check;
}

uint8_t getRelays() {
    std::lock_guard<std::mutex> lock(g_mutex);
    tick();
    return g_relays.output;
}

bool isSwitchingRelays() {
    std::lock_guard<std::mutex> lock(g_mutex);
    tick();
    return coupling_relays_busy(&g_relays);
}

void requestAcPower(bool on) {
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    ac_power_request(&g_acPower, on);
    tick();
}

bool isAcPowerOn() {
    std::lock_guard<std::mutex> lock(g_mutex);
    tick();
    return ac_power_is_on(&g_acPower);
}

bool isSwitchingAcPower() {
    std::lock_guard<std::mutex> lock(g_mutex);
    tick();
    return ac_power_busy(&g_acPower);
}

void setTestDibFault(bool pullLow) {
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    setDibFaultPull(g_testDibFaultPull, pullLow);
}

bool isDibFaultLow() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return dibFaultLow();
}

////////////////////////////////////////////////////////////////////////////////
// The buzzer

static std::mutex g_buzzerMutex;
static uint32_t g_buzzerPatterns;
static uint16_t g_buzzerPattern[BUZZER_PATTERN_SIZE];

#if !defined(__EMSCRIPTEN__)

static const int BUZZER_SAMPLE_RATE = 48000;
// CMI-9605-1280T
static const float BUZZER_FREQUENCY = 2700.0f;
static const float BUZZER_AMPLITUDE = 10000.0f;
// the tone starts and stops in about this time
static const int BUZZER_EDGE_SAMPLES = BUZZER_SAMPLE_RATE / 1000;
// a longer pattern is cut (it can be 8 x 65 s)
static const uint32_t BUZZER_MAX_MS = 10000;

static SDL_AudioDeviceID g_buzzerAudioDevice;
static bool g_buzzerAudioFailed;

// The samples of the pattern: a magnetic buzzer is no pure sine, so with a
// third harmonic.
static void makeBuzzerSamples(const uint16_t pattern[BUZZER_PATTERN_SIZE], std::vector<int16_t> &samples) {
    const float pi = 3.14159265f;
    uint32_t totalMs = 0;
    for (int step = 0; step < BUZZER_PATTERN_SIZE && pattern[step] != 0 && totalMs < BUZZER_MAX_MS; step++) {
        uint32_t ms = pattern[step] < BUZZER_MAX_MS - totalMs ? pattern[step] : BUZZER_MAX_MS - totalMs;
        totalMs += ms;
        int n = (int)(BUZZER_SAMPLE_RATE * ms / 1000);
        for (int k = 0; k < n; k++) {
            float sample = 0;
            if (step % 2 == 0) {
                int edgeDistance = k < n - 1 - k ? k : n - 1 - k;
                float edge = edgeDistance < BUZZER_EDGE_SAMPLES ? (float)edgeDistance / BUZZER_EDGE_SAMPLES : 1.0f;
                float phase = 2 * pi * BUZZER_FREQUENCY * k / BUZZER_SAMPLE_RATE;
                sample = edge * (sinf(phase) + 0.3f * sinf(3 * phase)) / 1.3f;
            }
            samples.push_back((int16_t)(sample * BUZZER_AMPLITUDE));
        }
    }
}

static void playBuzzerTone(const uint16_t pattern[BUZZER_PATTERN_SIZE]) {
    if (!g_buzzerAudioDevice) {
        if (g_buzzerAudioFailed) {
            return;
        }
        SDL_InitSubSystem(SDL_INIT_AUDIO);
        // The dummy driver (SDL_AUDIODRIVER=dummy, the tests) has one output
        // device, the audio output of the sound settings needs it. Nothing is
        // heard there anyway.
        const char *driver = SDL_GetCurrentAudioDriver();
        if (driver && strcmp(driver, "dummy") == 0) {
            g_buzzerAudioFailed = true;
            return;
        }
        SDL_AudioSpec spec;
        SDL_memset(&spec, 0, sizeof(spec));
        spec.freq = BUZZER_SAMPLE_RATE;
        spec.format = AUDIO_S16SYS;
        spec.channels = 1;
        spec.samples = 1024;
        g_buzzerAudioDevice = SDL_OpenAudioDevice(nullptr, 0, &spec, nullptr, 0);
        if (!g_buzzerAudioDevice) {
            g_buzzerAudioFailed = true;
            return;
        }
        SDL_PauseAudioDevice(g_buzzerAudioDevice, 0);
    }

    std::vector<int16_t> samples;
    makeBuzzerSamples(pattern, samples);
    SDL_ClearQueuedAudio(g_buzzerAudioDevice);
    if (!samples.empty()) {
        SDL_QueueAudio(g_buzzerAudioDevice, samples.data(), (Uint32)(samples.size() * sizeof(int16_t)));
    }
}

#endif

void playBuzzer(const uint16_t pattern[BUZZER_PATTERN_SIZE]) {
    std::lock_guard<std::mutex> lock(g_buzzerMutex);
    memcpy(g_buzzerPattern, pattern, sizeof(g_buzzerPattern));
    g_buzzerPatterns++;
#if !defined(__EMSCRIPTEN__)
    playBuzzerTone(pattern);
#endif
}

uint32_t getBuzzerPatterns(uint16_t pattern[BUZZER_PATTERN_SIZE]) {
    std::lock_guard<std::mutex> lock(g_buzzerMutex);
    memcpy(pattern, g_buzzerPattern, sizeof(g_buzzerPattern));
    return g_buzzerPatterns;
}

} // namespace board
} // namespace simulator
} // namespace eez

#endif
