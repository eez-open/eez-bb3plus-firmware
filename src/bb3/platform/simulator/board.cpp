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

#include <algorithm>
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
// - a power stage between In+ and In- of a slot with a power module, with its output
//   capacitor
// - the load of a slot between its Out+ and Out- (load.h), with the lead
//   resistance in series
// - a tiny conductance from every node to the ground, so that nodes that
//   nothing drives (an open terminal) have a voltage
//
// A slot whose power stage has only the load of the slot is a circuit of its own
// (Slot::isCoupled is false), solved for one voltage (solveSlot). The coupled slots
// are one circuit, solved for the voltages of the nodes (solveCoupled). The current of
// a power stage and of a load depends on its voltage: CV, CC, sinking, the reverse
// diode, ... (getStageCurrent, Load::getCurrent).
//
// The loads and the output capacitors change in time. Each circuit has its time: the module asks for the
// operating point at a time (get_power_point), the circuit is stepped up to it. The
// coupled modules ask one after the other for the same times, so the one that comes
// later gets the points kept from then (Slot::history).

// Output resistance of a power stage in CV (two stages in parallel need one).
static const double R_OUT = 0.001;
// Reverse diode across a power stage with the output off.
static const double DIODE_U = 0.6;
static const double DIODE_R = 0.01;
// A power stage with the output off, not conducting.
static const double G_OFF = 1e-6;
// From every node to the ground.
static const double G_LEAK = 1e-9;
// No voltage in the circuit is above it.
static const double U_LIMIT = 200;

// The loads and the output capacitors are stepped at least this often.
static const uint64_t MAX_STEP_US = 200;
// After a longer pause (e.g. another module in the slot) the loads don't catch up.
static const uint64_t MAX_ADVANCE_US = 50000;
// The step for the operating point after a change at the same time: short enough that
// the loads and the output capacitors stay as they are.
static const double NO_TIME = 1e-6;
// An output capacitor whose voltage changes less than this in a step is settled.
static const double SETTLED_VOLTAGE = 1e-8;

static const int NUM_POWER_SLOTS = NUM_SLOTS;
static const int NUM_TERMINAL_NODES = COUPLING_NET_COUNT + 2 * NUM_SLOTS;
// with a node between the lead resistance and the load for each slot
static const int NUM_NODES = NUM_TERMINAL_NODES + NUM_SLOTS;

// the operating points of a coupled power stage
struct History {
    static const uint32_t SIZE = 1024;
    uint64_t times[SIZE];
    bb3_sim_power_point_t points[SIZE];
    uint32_t count; // since the start, the last SIZE of them are kept

    void add(uint64_t time, const bb3_sim_power_point_t &point) {
        times[count % SIZE] = time;
        points[count % SIZE] = point;
        count++;
    }

    // The point at the time, the oldest one if it is not kept.
    const bb3_sim_power_point_t &get(uint64_t time) const {
        uint32_t kept = std::min(count, SIZE);
        uint32_t i = 1;
        while (i < kept && times[(count - i) % SIZE] > time) {
            i++;
        }
        return points[(count - i) % SIZE];
    }
};

struct Slot {
    bool hasStage;
    bb3_sim_power_stage_t stage;
    double stageVoltage;
    // The output capacitor: its voltage at the start of the step, its capacitance divided
    // by the length of the step, and whether its voltage stays as it is (then the circuit
    // needs no steps for it).
    double capacitorVoltage;
    double capacitorConductance;
    bool isCapacitorSettled;
    Load load;
    // on the load, after the lead resistance
    double loadVoltage;
    double loadCurrent;
    bb3_sim_power_point_t point;
    // the power stage or the load is changed since the last solution
    bool dirty;
    bool isCoupled;
    // the time of its circuit, 0 before the first one; g_coupledTime if it is coupled
    uint64_t time;
    History history;
    bool dibFaultPull;
    bool dibFaultEdge;
};

static std::mutex g_mutex;
static Slot g_slots[NUM_POWER_SLOTS];
// the node of each net or terminal: the closed relay contacts join them
static int g_nodes[NUM_TERMINAL_NODES];
// the relays, or which slots have a power stage, are changed
static bool g_topologyDirty = true;
// what loads_file.cpp stores is changed (takeChangedLoads)
static bool g_loadsChanged;
static uint64_t g_coupledTime;
// the last solution of the coupled slots, where the next one starts
static double g_nodeVoltages[NUM_NODES];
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
    coupling_relays_init(&g_relays, 0);
    ac_power_init(&g_acPower);
}

// the relays switch with the time
static void tick() {
    init();
    if (coupling_relays_tick(&g_relays, nowMs())) {
        g_topologyDirty = true;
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

static double getLeadResistance(const Slot &slot) {
    // the remote sense makes up for the voltage on the leads and measures after them
    return slot.stage.remote_sense ? 0 : slot.load.getLeadResistance();
}

// Joins the nodes of the closed contacts and finds the coupled slots.
static void updateTopology() {
    g_topologyDirty = false;

    for (int i = 0; i < NUM_TERMINAL_NODES; i++) {
        g_nodes[i] = i;
    }
    const coupling_contact_t *contacts;
    int numContacts = coupling_relays_contacts(g_relays.board, &contacts);
    for (int i = 0; i < numContacts; i++) {
        int other = (g_relays.output & contacts[i].relay) ? contacts[i].normally_open : contacts[i].normally_closed;
        if (other != COUPLING_NET_NONE) {
            g_nodes[findNode(g_nodes, contacts[i].common)] = findNode(g_nodes, other);
        }
    }
    for (int i = 0; i < NUM_TERMINAL_NODES; i++) {
        g_nodes[i] = findNode(g_nodes, i);
    }

    // how many slots have something on the node
    int numSlots[NUM_TERMINAL_NODES] = {};
    for (int i = 0; i < NUM_POWER_SLOTS; i++) {
        Terminals t = terminalsOfSlot(i);
        bool isOnNode[NUM_TERMINAL_NODES] = {};
        isOnNode[g_nodes[t.outPos]] = true;
        isOnNode[g_nodes[t.outNeg]] = true;
        if (g_slots[i].hasStage) {
            isOnNode[g_nodes[t.inPos]] = true;
            isOnNode[g_nodes[t.inNeg]] = true;
        }
        for (int j = 0; j < NUM_TERMINAL_NODES; j++) {
            numSlots[j] += isOnNode[j];
        }
    }

    uint64_t coupledTime = 0;
    for (int i = 0; i < NUM_POWER_SLOTS; i++) {
        Slot &slot = g_slots[i];
        slot.dirty = true;
        slot.time = slot.isCoupled ? g_coupledTime : slot.time;
        if (!slot.hasStage) {
            slot.isCoupled = false;
            continue;
        }
        // No current flows out of the slot through only one common node.
        Terminals t = terminalsOfSlot(i);
        int pos = g_nodes[t.inPos];
        int neg = g_nodes[t.inNeg];
        slot.isCoupled = pos != g_nodes[t.outPos] || neg != g_nodes[t.outNeg] || (numSlots[pos] > 1 && numSlots[neg] > 1);
        slot.history.count = 0;
        if (slot.isCoupled) {
            coupledTime = std::max(coupledTime, slot.time);
        }
    }
    g_coupledTime = coupledTime;
    std::fill(g_nodeVoltages, g_nodeVoltages + NUM_NODES, 0.0);
}

// The current out of In+ of a power stage for the voltage u, g is its change with u.
static double getStageCurrent(const bb3_sim_power_stage_t &stage, double u, double &g) {
    double iCv = (stage.u_set - u) / R_OUT;
    double i;
    g = 0;
    if (stage.output_enabled) {
        if (iCv >= stage.i_set) {
            i = stage.i_set;
        } else if (iCv <= -stage.i_sink_max) {
            i = -stage.i_sink_max;
        } else {
            i = iCv;
            g = -1 / R_OUT;
        }
    } else {
        // the down programmer sinks also with the output off, it never sources
        i = 0;
        if (stage.i_sink_max > 0 && iCv < 0) {
            if (iCv <= -stage.i_sink_max) {
                i = -stage.i_sink_max;
            } else {
                i = iCv;
                g = -1 / R_OUT;
            }
        }
        i -= u * G_OFF;
        g -= G_OFF;
    }
    if (u < -DIODE_U) {
        i += (-DIODE_U - u) / DIODE_R;
        g -= 1 / DIODE_R;
    }
    return i;
}

// The current out of In+ of the slot: of the power stage, without what its output
// capacitor takes in this step (backward Euler). Never grows with the voltage.
static double getOutputCurrent(const Slot &slot, double u, double &g) {
    double i = getStageCurrent(slot.stage, u, g);
    g -= slot.capacitorConductance;
    return i - slot.capacitorConductance * (u - slot.capacitorVoltage);
}

// The operating point for the voltage of the power stage.
static void setPowerPoint(Slot &slot, double u) {
    const bb3_sim_power_stage_t &stage = slot.stage;
    double g;
    slot.stageVoltage = u;
    slot.point.u = (float)u;
    slot.point.u_set = stage.u_set;
    slot.point.i = (float)getStageCurrent(stage, u, g);
    double iCv = (stage.u_set - u) / R_OUT;
    slot.point.cc = stage.output_enabled && iCv > stage.i_set + 1e-6;
    slot.point.cv = stage.output_enabled && !slot.point.cc && iCv > -stage.i_sink_max;
}

// A slot that is not coupled: the voltage on the load for which the load takes the
// current that the output gives. The current of the load never falls with the
// voltage, the one of the output never grows, so there is one, found with
// Newton's method inside an interval that gets smaller.
static void solveSlot(Slot &slot) {
    double leadResistance = getLeadResistance(slot);
    double low = -U_LIMIT;
    double high = U_LIMIT;
    double u = slot.loadVoltage;
    double uStage = 0;
    for (int iteration = 0; iteration < 200; iteration++) {
        double gLoad;
        double gStage;
        // the leakage of both nodes to the ground: in series
        double iLoad = slot.load.getCurrent(u, gLoad) + u * G_LEAK / 2;
        gLoad += G_LEAK / 2;
        uStage = u + leadResistance * iLoad;
        double difference = iLoad - getOutputCurrent(slot, uStage, gStage);
        if (difference == 0) {
            break;
        }
        if (difference > 0) {
            high = u;
        } else {
            low = u;
        }
        double next = u - difference / (gLoad - gStage * (1 + leadResistance * gLoad));
        if (fabs(next - u) < 1e-13 && fabs(difference) < 1e-9) {
            break;
        }
        // every fourth step halves the interval, so it ends for any load
        if (!(next > low && next < high) || iteration % 4 == 3) {
            next = (low + high) / 2;
        }
        if (next == u) {
            break;
        }
        u = next;
    }

    double g;
    slot.loadVoltage = u;
    slot.loadCurrent = slot.load.getCurrent(u, g);
    setPowerPoint(slot, uStage);
}

// The coupled slots, one circuit. The solution is the minimum of a convex function
// (its slope in a node is the current that is left over there), so Newton's method
// with the best length of each step always gets to it.
static void solveCoupled() {
    int index[NUM_NODES];
    int n = 0;
    for (int i = 0; i < NUM_TERMINAL_NODES; i++) {
        if (g_nodes[i] == i) {
            index[i] = n++;
        }
    }
    for (int i = 0; i < NUM_TERMINAL_NODES; i++) {
        index[i] = index[g_nodes[i]];
    }

    // Between two nodes: a power stage with its output capacitor, a load or a lead resistance.
    struct Element {
        const Slot *output;
        const Load *load;
        double conductance;
        int pos;
        int neg;

        // from pos to neg through the element, g is its change with u
        double getCurrent(double u, double &g) const {
            if (output) {
                double i = -getOutputCurrent(*output, u, g);
                g = -g;
                return i;
            }
            if (load) {
                return load->getCurrent(u, g);
            }
            g = conductance;
            return g * u;
        }
    };
    Element elements[3 * NUM_POWER_SLOTS];
    int numElements = 0;
    int stageElements[NUM_POWER_SLOTS];
    int loadElements[NUM_POWER_SLOTS];
    for (int i = 0; i < NUM_POWER_SLOTS; i++) {
        const Slot &slot = g_slots[i];
        if (!slot.isCoupled) {
            continue;
        }
        Terminals t = terminalsOfSlot(i);
        int loadPos = index[t.outPos];
        double leadResistance = getLeadResistance(slot);
        if (leadResistance > 0) {
            loadPos = n++;
            elements[numElements++] = { nullptr, nullptr, 1 / leadResistance, index[t.outPos], loadPos };
        }
        loadElements[i] = numElements;
        elements[numElements++] = { nullptr, &slot.load, 0, loadPos, index[t.outNeg] };
        stageElements[i] = numElements;
        elements[numElements++] = { &slot, nullptr, 0, index[t.inPos], index[t.inNeg] };
    }

    double *v = g_nodeVoltages;
    double a[NUM_NODES * NUM_NODES];
    double step[NUM_NODES];
    for (int iteration = 0; iteration < 100; iteration++) {
        memset(a, 0, sizeof(double) * n * n);
        for (int i = 0; i < n; i++) {
            a[i * n + i] = G_LEAK;
            step[i] = -G_LEAK * v[i];
        }
        for (int k = 0; k < numElements; k++) {
            int p = elements[k].pos;
            int q = elements[k].neg;
            double g;
            double i = elements[k].getCurrent(v[p] - v[q], g);
            a[p * n + p] += g;
            a[q * n + q] += g;
            a[p * n + q] -= g;
            a[q * n + p] -= g;
            step[p] -= i;
            step[q] += i;
        }
        solveLinear(a, step, n);

        // the slope of the function along the step, it grows with the length
        auto getSlope = [&](double length) {
            double slope = 0;
            for (int i = 0; i < n; i++) {
                slope += step[i] * G_LEAK * (v[i] + length * step[i]);
            }
            for (int k = 0; k < numElements; k++) {
                double u = v[elements[k].pos] - v[elements[k].neg];
                double du = step[elements[k].pos] - step[elements[k].neg];
                double g;
                slope += du * elements[k].getCurrent(u + length * du, g);
            }
            return slope;
        };
        // the length where the slope is 0, or 1 if there it is much smaller already
        double length = 1;
        double slope0 = getSlope(0);
        double slope1 = getSlope(1);
        if (fabs(slope1) > 0.1 * fabs(slope0)) {
            double low = 0;
            double high = 1;
            for (int i = 0; slope1 < 0 && i < 20; i++) {
                low = high;
                high *= 2;
                slope1 = getSlope(high);
            }
            for (int i = 0; i < 40; i++) {
                length = (low + high) / 2;
                (getSlope(length) > 0 ? high : low) = length;
            }
        }

        double change = 0;
        for (int i = 0; i < n; i++) {
            v[i] = std::max(-U_LIMIT, std::min(v[i] + length * step[i], U_LIMIT));
            change = std::max(change, fabs(length * step[i]));
        }
        if (change < 1e-10) {
            break;
        }
    }

    for (int i = 0; i < NUM_POWER_SLOTS; i++) {
        Slot &slot = g_slots[i];
        if (!slot.isCoupled) {
            continue;
        }
        const Element &load = elements[loadElements[i]];
        double g;
        slot.loadVoltage = v[load.pos] - v[load.neg];
        slot.loadCurrent = slot.load.getCurrent(slot.loadVoltage, g);
        const Element &stage = elements[stageElements[i]];
        setPowerPoint(slot, v[stage.pos] - v[stage.neg]);
    }
}

// Calls f(slot) for the slots of the circuit of the slot.
template <typename T> static void forEachSlotOfCircuit(Slot &slot, T f) {
    if (!slot.isCoupled) {
        f(slot);
        return;
    }
    for (int i = 0; i < NUM_POWER_SLOTS; i++) {
        if (g_slots[i].isCoupled) {
            f(g_slots[i]);
        }
    }
}

// Solves the circuit of the slot for a step of h seconds.
static void solve(Slot &slot, double h) {
    forEachSlotOfCircuit(slot, [&](Slot &s) {
        s.load.prepare(h);
        s.capacitorConductance = s.stage.output_capacitance / h;
    });
    if (slot.isCoupled) {
        solveCoupled();
    } else {
        solveSlot(slot);
    }
}

// The step is done.
static void commit(Slot &slot) {
    slot.load.commit(slot.loadVoltage);
    slot.isCapacitorSettled = fabs(slot.stageVoltage - slot.capacitorVoltage) < SETTLED_VOLTAGE;
    slot.capacitorVoltage = slot.stageVoltage;
}

// Steps the circuit of the slot to the time.
static void advance(Slot &slot, uint64_t time) {
    uint64_t &circuitTime = slot.isCoupled ? g_coupledTime : slot.time;
    if (circuitTime == 0) {
        circuitTime = time;
    }

    bool isDirty = false;
    bool isStatic = true;
    forEachSlotOfCircuit(slot, [&](Slot &s) {
        isDirty |= s.dirty;
        isStatic &= s.load.isStatic();
        // e.g. a disconnected motor slows down
        isStatic &= s.load.getType() == LOAD_TYPE_RESISTOR;
        s.dirty = false;
    });
    forEachSlotOfCircuit(slot, [&](Slot &s) {
        s.isCapacitorSettled &= !isDirty;
        isStatic &= s.isCapacitorSettled || s.stage.output_capacitance == 0;
    });

    bool isSolved = false;
    if (time > circuitTime) {
        if (!isStatic) {
            uint64_t duration = std::min(time - circuitTime, MAX_ADVANCE_US);
            uint64_t numSteps = (duration + MAX_STEP_US - 1) / MAX_STEP_US;
            double h = duration * 1e-6 / numSteps;
            for (uint64_t i = 0; i < numSteps; i++) {
                solve(slot, h);
                forEachSlotOfCircuit(slot, commit);
            }
            isSolved = true;
        }
        circuitTime = time;
    }
    if (isDirty && !isSolved) {
        solve(slot, NO_TIME);
        isSolved = true;
    }

    if (isSolved && slot.isCoupled) {
        forEachSlotOfCircuit(slot, [](Slot &s) { s.history.add(g_coupledTime, s.point); });
    }
}

////////////////////////////////////////////////////////////////////////////////
// bb3_sim_board_t

static bool validSlot(int slotIndex) {
    return slotIndex >= 0 && slotIndex < NUM_POWER_SLOTS;
}

static bool isSameStage(const bb3_sim_power_stage_t &a, const bb3_sim_power_stage_t &b) {
    return a.output_enabled == b.output_enabled && a.u_set == b.u_set && a.i_set == b.i_set && a.i_sink_max == b.i_sink_max && a.remote_sense == b.remote_sense &&
        a.output_capacitance == b.output_capacitance;
}

static void setPowerStage(int slotIndex, const bb3_sim_power_stage_t *stage) {
    if (!validSlot(slotIndex)) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    Slot &slot = g_slots[slotIndex];
    if (!slot.hasStage) {
        slot.hasStage = true;
        slot.stage = *stage;
        slot.capacitorVoltage = 0;
        g_topologyDirty = true;
    } else if (!isSameStage(slot.stage, *stage)) {
        slot.stage = *stage;
        slot.dirty = true;
    }
}

static void getPowerPoint(int slotIndex, uint64_t timeUs, bb3_sim_power_point_t *point) {
    memset(point, 0, sizeof(*point));
    if (!validSlot(slotIndex)) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    tick();
    if (g_topologyDirty) {
        updateTopology();
    }
    Slot &slot = g_slots[slotIndex];
    if (!slot.hasStage) {
        return;
    }
    advance(slot, timeUs);
    *point = slot.isCoupled && timeUs < g_coupledTime ? slot.history.get(timeUs) : slot.point;
}

static void setLoadResistance(int slotIndex, float ohm) {
    if (!validSlot(slotIndex)) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    Slot &slot = g_slots[slotIndex];
    if (slot.load.getType() != LOAD_TYPE_RESISTOR) {
        slot.load.setType(LOAD_TYPE_RESISTOR);
    }
    slot.load.setParam(0, ohm);
    slot.load.setConnected(true);
    slot.dirty = true;
    g_loadsChanged = true;
}

static float getLoadResistance(int slotIndex) {
    if (!validSlot(slotIndex)) {
        return INFINITY;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    const Load &load = g_slots[slotIndex].load;
    if (load.getType() == LOAD_TYPE_RESISTOR) {
        return load.getParam(0);
    }
    return NAN;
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
    setLoadResistance,
    getLoadResistance,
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
    memset(&slot.point, 0, sizeof(slot.point));
    setDibFaultPull(slot.dibFaultPull, false);
    slot.dibFaultEdge = false;
    g_topologyDirty = true;
}

////////////////////////////////////////////////////////////////////////////////
// The loads

bool hasPowerOutput(int slotIndex) {
    std::lock_guard<std::mutex> lock(g_mutex);
    return validSlot(slotIndex) && g_slots[slotIndex].hasStage;
}

void getLoadState(int slotIndex, LoadState &state) {
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    const Slot &slot = g_slots[slotIndex];
    state.type = slot.load.getType();
    state.isConnected = slot.load.isConnected();
    state.numParams = getLoadTypeInfo(state.type).numParams;
    for (int i = 0; i < state.numParams; i++) {
        state.params[i] = slot.load.getParam(i);
        state.isParamUsed[i] = slot.load.isParamUsed(i);
    }
    state.voltage = slot.hasStage ? (float)slot.loadVoltage : 0;
    state.current = slot.hasStage ? (float)slot.loadCurrent : 0;
    state.numValues = slot.load.getValues(state.values);
}

void setLoadType(int slotIndex, int type) {
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    g_slots[slotIndex].load.setType(type);
    g_slots[slotIndex].dirty = true;
    g_loadsChanged = true;
}

bool setLoadParam(int slotIndex, int type, int index, float value) {
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    Slot &slot = g_slots[slotIndex];
    if (slot.load.getType() != type || !slot.load.setParam(index, value)) {
        return false;
    }
    slot.dirty = true;
    g_loadsChanged = true;
    return true;
}

void setLoadConnected(int slotIndex, bool isConnected) {
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    g_slots[slotIndex].load.setConnected(isConnected);
    g_slots[slotIndex].dirty = true;
    g_loadsChanged = true;
}

void resetLoad(int slotIndex) {
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    g_slots[slotIndex].load.reset();
    g_slots[slotIndex].dirty = true;
}

void setLoad(int slotIndex, const Load &load) {
    std::lock_guard<std::mutex> lock(g_mutex);
    init();
    g_slots[slotIndex].load = load;
    g_slots[slotIndex].dirty = true;
}

bool takeChangedLoads(Load loads[NUM_SLOTS]) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_loadsChanged) {
        return false;
    }
    g_loadsChanged = false;
    for (int i = 0; i < NUM_SLOTS; i++) {
        loads[i] = g_slots[i].load;
    }
    return true;
}

////////////////////////////////////////////////////////////////////////////////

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
