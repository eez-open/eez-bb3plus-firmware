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

#include <stdint.h>

// The load on the output terminals of a slot of the simulated mainboard
// (board.h): a resistor, a capacitor, a motor, a battery, ... with its
// parameters. The mainboard solves the circuit and gives the load its voltage.
//
// The load is stepped in time. In one step it is a function i(u), the current
// for the voltage on the load, which never falls when the voltage grows, so the
// circuit has one solution:
//
//   load.prepare(h);                  the step of h seconds
//   i = load.getCurrent(u, g);        for any u, g is di/du
//   load.commit(u);                   the step is done with this u
//
// Not thread safe, board.cpp locks it.

namespace eez {
namespace simulator {

enum LoadType {
    LOAD_TYPE_RESISTOR,
    LOAD_TYPE_ELECTRONIC,
    LOAD_TYPE_WAVEFORM,
    LOAD_TYPE_IOT_DEVICE,
    LOAD_TYPE_CAPACITOR,
    LOAD_TYPE_CONVERTER,
    LOAD_TYPE_LED,
    LOAD_TYPE_LAMP,
    LOAD_TYPE_MOTOR,
    LOAD_TYPE_BATTERY,
    LOAD_TYPE_FAULTY,
    LOAD_TYPE_SOLENOID,
    LOAD_TYPE_HEATER,
    NUM_LOAD_TYPES
};

// A parameter of a load type. The values are in the base unit (F, s, A, ...),
// for an option its index.
struct LoadParam {
    const char *scpiName; // e.g. "CAPacitance", unique in the load type
    const char *name;     // for the load panel
    const char *baseUnit; // "" if none
    const char *unit;     // the unit of the load panel, e.g. "µF"
    double factor;        // unit in baseUnit, e.g. 1e-6
    float min;
    float max;
    float def;
    // SCPI names of the options, ended with nullptr; nullptr for a number
    const char *const *options;
    // the names of the options for the load panel
    const char *const *optionNames;
    // Used only with some options of another parameter: bit n of usedWith is the
    // option n of the parameter usedWithParam. usedWith is 0 if always used.
    int usedWithParam;
    uint32_t usedWith;
};

struct LoadTypeInfo {
    const char *scpiName;
    const char *name;
    // the last one is the lead resistance, the same in all the types
    const LoadParam *params;
    int numParams;
};

const LoadTypeInfo &getLoadTypeInfo(int type);

static const int MAX_LOAD_PARAMS = 10;

// What the load shows besides its voltage and current, e.g. the speed of the motor
struct LoadValue {
    const char *name;
    // a state, e.g. "ON"; nullptr for a number
    const char *text;
    float value;
    const char *unit;
    int decimals;
};
static const int MAX_LOAD_VALUES = 2;

class Load {
public:
    Load();

    int getType() const { return m_type; }
    // The new load starts from its initial state, with the parameters it had.
    void setType(int type);

    // Parameters of the current type.
    float getParam(int index) const;
    // Returns false if the value is out of range. Only the resistance of the
    // resistor can be INFINITY (an open circuit).
    bool setParam(int index, float value);
    // Parameters of any type, also of one that is not selected.
    float getParam(int type, int index) const;
    bool setParam(int type, int index, float value);
    bool isParamUsed(int index) const;

    bool isConnected() const { return m_connected; }
    void setConnected(bool connected) { m_connected = connected; }

    // The initial state: the capacitor at its initial voltage, the motor stopped, ...
    void reset();

    // between the terminals and the load, ohm
    double getLeadResistance() const { return m_leadResistance; }

    // The current depends only on the voltage and not on the time.
    bool isStatic() const { return !m_connected || m_type == LOAD_TYPE_RESISTOR; }

    void prepare(double h);
    double getCurrent(double u, double &g) const;
    void commit(double u);

    int getValues(LoadValue values[MAX_LOAD_VALUES]) const;

private:
    int m_type;
    bool m_connected;
    float m_params[NUM_LOAD_TYPES][MAX_LOAD_PARAMS];
    float m_leadResistance;

    uint32_t m_random;

    // the step: a linear load is i = m_g * u + m_i0, one that sinks a set current
    // sinks m_i0
    double m_h;
    double m_g;
    double m_i0;

    // the state, each type uses some of it
    double m_voltage;     // capacitors
    double m_current;     // sunk by the electronic load, of the motor winding
    double m_temperature; // lamp K, heater °C, LED 0 (cold) to 1 (warm)
    double m_time;        // in the cycle, to the next change
    double m_cycle;       // the length of the cycle
    double m_phase;       // 0 to 1
    double m_noise;
    double m_speed;       // rad/s
    double m_charge;      // %
    double m_flux;        // Wb
    double m_position;    // 0 to 1
    bool m_on;
    bool m_contact;

    // i(u) is a line, g is the same for any u
    bool isLinear() const;
    double param(int index) const { return m_params[m_type][index]; }
    double nextRandom(); // 0 to 1, without 0
    void setLine(double g, double i0);
    double getMotorTorque() const;
};

} // namespace simulator
} // namespace eez
