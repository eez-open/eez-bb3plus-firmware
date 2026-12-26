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

// The loads of the simulated mainboard (src/bb3/platform/simulator/load.*), driven here by
// a power supply with a voltage and a current limit.

#include "test.h"

#include <math.h>
#include <string.h>

#include <bb3/platform/simulator/load.h>

using namespace eez::simulator;

static const double STEP = 200e-6;

static bool isNear(double a, double b, double tolerance) {
    return fabs(a - b) <= tolerance;
}

#define CHECK_NEAR(a, b, tolerance)                                                      \
    do {                                                                                 \
        double a_ = (a);                                                                 \
        double b_ = (b);                                                                 \
        if (!isNear(a_, b_, tolerance)) {                                                \
            testFail(__FILE__, __LINE__, "%s is %g, not %s (%g)", #a, a_, #b, b_);       \
        }                                                                                \
    } while (0)

// The parameter of the current type with the SCPI name.
static int findParam(const Load &load, const char *scpiName) {
    const LoadTypeInfo &info = getLoadTypeInfo(load.getType());
    for (int i = 0; i < info.numParams; i++) {
        if (strcmp(info.params[i].scpiName, scpiName) == 0) {
            return i;
        }
    }
    testFail(__FILE__, __LINE__, "no parameter %s", scpiName);
    return 0;
}

static void setParam(Load &load, const char *scpiName, double value) {
    if (!load.setParam(findParam(load, scpiName), (float)value)) {
        testFail(__FILE__, __LINE__, "%s %g is refused", scpiName, value);
    }
}

static double getValue(const Load &load, const char *name) {
    LoadValue values[MAX_LOAD_VALUES];
    int count = load.getValues(values);
    for (int i = 0; i < count; i++) {
        if (strcmp(values[i].name, name) == 0) {
            return values[i].text ? strcmp(values[i].text, "ON") == 0 : values[i].value;
        }
    }
    testFail(__FILE__, __LINE__, "no value %s", name);
    return 0;
}

struct Point {
    double u;
    double i;
};

// One step on a supply that gives uSet up to iSet, and sinks nothing: the voltage is
// found by halving the interval, as the current of a load never falls with the voltage.
static Point step(Load &load, double uSet, double iSet, double h = STEP) {
    load.prepare(h);
    double g;
    double u = uSet;
    double i = load.getCurrent(u, g);
    if (i > iSet || i < 0) {
        double target = i > iSet ? iSet : 0;
        double low = -100;
        double high = 100;
        for (int k = 0; k < 100; k++) {
            u = (low + high) / 2;
            (load.getCurrent(u, g) > target ? high : low) = u;
        }
        i = target;
    }
    load.commit(u);
    return { u, i };
}

static Point run(Load &load, double uSet, double iSet, double seconds, double h = STEP) {
    Point point = { 0, 0 };
    for (int k = 0, n = (int)(seconds / h + 0.5); k < n; k++) {
        point = step(load, uSet, iSet, h);
    }
    return point;
}

TEST(load_types_and_parameters) {
    for (int type = 0; type < NUM_LOAD_TYPES; type++) {
        const LoadTypeInfo &info = getLoadTypeInfo(type);
        CHECK(info.numParams <= MAX_LOAD_PARAMS);
        CHECK(strcmp(info.params[info.numParams - 1].scpiName, "LEAD") == 0);
        Load load;
        load.setType(type);
        for (int i = 0; i < info.numParams; i++) {
            const LoadParam &param = info.params[i];
            CHECK(param.def >= param.min && param.def <= param.max);
            CHECK(load.getParam(i) == param.def);
            CHECK(load.setParam(i, param.min) && load.getParam(i) == param.min);
            CHECK(load.setParam(i, param.max) && load.getParam(i) == param.max);
            CHECK(!load.setParam(i, param.max * 1.01f + 1));
            CHECK(!load.setParam(i, NAN));
            CHECK(load.getParam(i) == param.max);
            for (int j = 0; j < i; j++) {
                CHECK(strcmp(param.scpiName, info.params[j].scpiName) != 0);
            }
        }
    }
}

// A parameter of a type that is not selected doesn't change the state of the load.
TEST(load_parameters_of_another_type) {
    Load load;
    load.setType(LOAD_TYPE_CAPACITOR);
    int voltageIndex = findParam(load, "IVOLtage");
    load.setType(LOAD_TYPE_BATTERY);
    int chargeIndex = findParam(load, "SOC");
    setParam(load, "SOC", 40);

    CHECK(load.setParam(LOAD_TYPE_CAPACITOR, voltageIndex, 5));
    CHECK(load.getParam(LOAD_TYPE_CAPACITOR, voltageIndex) == 5);
    CHECK(load.getParam(chargeIndex) == 40);
    CHECK_NEAR(getValue(load, "State of charge"), 40, 1e-6);

    load.setType(LOAD_TYPE_CAPACITOR);
    CHECK(load.getParam(voltageIndex) == 5);
    CHECK(load.getParam(LOAD_TYPE_BATTERY, chargeIndex) == 40);

    // one lead resistance for all the types
    int leadIndex = getLoadTypeInfo(LOAD_TYPE_LED).numParams - 1;
    CHECK(load.setParam(LOAD_TYPE_LED, leadIndex, 0.5f));
    CHECK(load.getLeadResistance() == 0.5);
    CHECK(load.getParam(getLoadTypeInfo(LOAD_TYPE_CAPACITOR).numParams - 1) == 0.5f);
}

// Every type with the smallest, the default and the largest parameters: the current never
// falls when the voltage grows, g is its slope, and nothing gets infinite.
TEST(load_current_grows_with_voltage) {
    for (int type = 0; type < NUM_LOAD_TYPES; type++) {
        const LoadTypeInfo &info = getLoadTypeInfo(type);
        for (int set = 0; set < 3; set++) {
            for (int option = 0; option < 4; option++) {
                Load load;
                load.setType(type);
                for (int i = 0; i < info.numParams; i++) {
                    const LoadParam &param = info.params[i];
                    if (param.options) {
                        load.setParam(i, (float)(option <= param.max ? option : param.max));
                    } else if (set != 1) {
                        load.setParam(i, set == 0 ? param.min : param.max);
                    }
                }
                load.reset();
                for (int k = 0; k < 3000; k++) {
                    double uSet = k < 2000 ? 12 : 0;
                    if (k % 100 == 0) {
                        load.prepare(k % 200 ? STEP : 1e-6);
                        double gLast = 0;
                        double last = load.getCurrent(-10, gLast);
                        for (double u = -10; u <= 45; u += 0.05) {
                            double g;
                            double i = load.getCurrent(u, g);
                            if (!(i >= last - 1e-9 * (1 + fabs(last))) || !(g >= 0) || !isfinite(i) || !isfinite(g)) {
                                testFail(__FILE__, __LINE__, "%s: set %d, option %d, u %g: %g after %g, g %g", info.name, set, option, u, i, last, g);
                                return;
                            }
                            last = i;
                        }
                    }
                    Point point = step(load, uSet, 5);
                    LoadValue values[MAX_LOAD_VALUES];
                    int count = load.getValues(values);
                    bool ok = isfinite(point.u) && isfinite(point.i);
                    for (int i = 0; i < count; i++) {
                        ok = ok && isfinite(values[i].value);
                    }
                    if (!ok) {
                        testFail(__FILE__, __LINE__, "%s: set %d, option %d, step %d: not finite", info.name, set, option, k);
                        return;
                    }
                }
            }
        }
    }
}

TEST(load_resistor) {
    Load load;
    CHECK_NEAR(step(load, 5, 1).i, 0.5, 1e-9);
    setParam(load, "RESistance", 2);
    Point point = step(load, 5, 1);
    CHECK_NEAR(point.u, 2, 1e-9);
    CHECK(load.setParam(0, INFINITY));
    CHECK_NEAR(step(load, 5, 1).i, 0, 1e-12);
    CHECK(!load.setParam(1, INFINITY));
    setParam(load, "RESistance", 10);
    load.setConnected(false);
    CHECK_NEAR(step(load, 5, 1).i, 0, 1e-12);
}

TEST(load_electronic) {
    Load load;
    load.setType(LOAD_TYPE_ELECTRONIC);
    setParam(load, "SLEW", 100);
    // 1 A at 100 A/s: half of it after 5 ms
    CHECK_NEAR(run(load, 10, 5, 5e-3).i, 0.5, 0.05);
    CHECK_NEAR(run(load, 10, 5, 10e-3).i, 1, 1e-9);
    // below its minimum voltage it is a resistor
    CHECK_NEAR(run(load, 10, 0.4, 10e-3).u, 0.4, 1e-6);
    setParam(load, "MODE", 1);
    CHECK_NEAR(run(load, 10, 5, 10e-3).i, 1, 1e-9);
    setParam(load, "MODE", 2);
    setParam(load, "POWer", 20);
    CHECK_NEAR(run(load, 10, 5, 100e-3).i, 2, 1e-6);
    CHECK_NEAR(run(load, 20, 5, 100e-3).i, 1, 1e-6);
    // 20 W at 10 V need 2 A: with less the voltage falls to almost nothing
    Point point = run(load, 10, 1, 100e-3);
    CHECK_NEAR(point.i, 1, 1e-6);
    CHECK(point.u < 1);
    setParam(load, "MODE", 3);
    CHECK_NEAR(run(load, 10, 1, 10e-3).u, 5, 0.02);
    CHECK_NEAR(run(load, 4, 1, 10e-3).i, 0, 1e-9);
}

TEST(load_waveform) {
    for (int shape = 0; shape < 3; shape++) {
        Load load;
        load.setType(LOAD_TYPE_WAVEFORM);
        setParam(load, "SHAPe", shape);
        double sum = 0;
        double squares = 0;
        double min = 10;
        double max = 0;
        const int N = 5000; // 1 s, 50 periods
        for (int k = 0; k < N; k++) {
            double i = step(load, 10, 5).i;
            sum += i;
            squares += (i - 1) * (i - 1);
            min = fmin(min, i);
            max = fmax(max, i);
        }
        static const double RMS[] = { 0.5 / 1.41421356, 0.5, 0.5 / 1.73205081 };
        CHECK_NEAR(sum / N, 1, 0.005);
        CHECK_NEAR(sqrt(squares / N), RMS[shape], 0.003);
        CHECK_NEAR(min, 0.5, 0.01);
        CHECK_NEAR(max, 1.5, 0.01);
    }

    // the noise
    Load load;
    load.setType(LOAD_TYPE_WAVEFORM);
    setParam(load, "AMPLitude", 0);
    setParam(load, "NOISe", 0.05);
    double sum = 0;
    double squares = 0;
    const int N = 20000;
    for (int k = 0; k < N; k++) {
        double i = step(load, 10, 5).i;
        sum += i - 1;
        squares += (i - 1) * (i - 1);
    }
    CHECK_NEAR(sum / N, 0, 0.002);
    CHECK_NEAR(sqrt(squares / N), 0.05, 0.002);
}

TEST(load_iot_device) {
    Load load;
    load.setType(LOAD_TYPE_IOT_DEVICE);
    setParam(load, "JITTer", 0);
    double charge = 0;
    const int N = 50000; // 10 s, 5 periods
    for (int k = 0; k < N; k++) {
        charge += step(load, 3.3, 5).i * STEP;
    }
    // 180 ms of 20 mA, 20 ms of 250 mA, 1.8 s of 50 uA
    CHECK_NEAR(charge / 5, 0.18 * 0.02 + 0.02 * 0.25 + 1.8 * 50e-6, 0.1e-3);
    // below its minimum voltage it is off, then it starts again
    CHECK_NEAR(run(load, 1.5, 5, 0.1).i, 0, 1e-12);
    CHECK_NEAR(run(load, 3.3, 5, 0.1).i, 0.02, 1e-9);
}

TEST(load_capacitor) {
    Load load;
    load.setType(LOAD_TYPE_CAPACITOR);
    // 1 A in 1000 uF: 1 V in 1 ms, and 50 mV on the ESR
    CHECK_NEAR(run(load, 20, 1, 5e-3).u, 5.05, 0.01);
    Point point = run(load, 10, 1, 1);
    CHECK_NEAR(point.i, 10 / 100e3, 1e-6);
    CHECK_NEAR(getValue(load, "Capacitor voltage"), 10, 1e-3);
    // it keeps its voltage, and discharges in its parallel resistance: 100 s
    load.setConnected(false);
    run(load, 0, 1, 10, 1e-3);
    CHECK_NEAR(getValue(load, "Capacitor voltage"), 10 * exp(-0.1), 0.01);
    setParam(load, "IVOLtage", 3);
    CHECK_NEAR(getValue(load, "Capacitor voltage"), 3, 1e-6);
}

TEST(load_converter) {
    Load load;
    load.setType(LOAD_TYPE_CONVERTER);
    CHECK_NEAR(run(load, 8.5, 5, 0.1).i, 1e-3, 1e-6);
    // 10 W / 90 %
    CHECK_NEAR(run(load, 12, 5, 0.1).i, 10 / 0.9 / 12, 0.01);
    CHECK_NEAR(run(load, 24, 5, 0.1).i, 10 / 0.9 / 24, 0.01);
    // between the stop and the start voltage it stays on
    CHECK_NEAR(run(load, 8.5, 5, 0.1).i, 10 / 0.9 / 8.5, 0.02);
    CHECK_NEAR(run(load, 7.5, 5, 0.1).i, 1e-3, 1e-6);
    // the current limit is too low: it starts and stops all the time
    int starts = 0;
    bool wasOn = false;
    for (int k = 0; k < 5000; k++) {
        step(load, 12, 0.5);
        bool isOn = getValue(load, "Converter") != 0;
        starts += isOn && !wasOn;
        wasOn = isOn;
    }
    CHECK(starts > 5);
}

TEST(load_led) {
    Load load;
    load.setType(LOAD_TYPE_LED);
    // 8 x 3 V and 0.35 V on the resistor, cold
    CHECK_NEAR(step(load, 24.35, 5).i, 0.35, 1e-6);
    CHECK(step(load, 18, 5).i < 1e-3);
    // warm: 5 % less voltage at the same power
    Point point = run(load, 30, 0.35, 300, 10e-3);
    CHECK_NEAR(point.u, 24 * 0.95 + 0.35, 0.1);
}

TEST(load_lamp) {
    Load load;
    load.setType(LOAD_TYPE_LAMP);
    // cold: a tenth of the resistance
    CHECK_NEAR(step(load, 12, 50).i, 17.5, 0.01);
    CHECK_NEAR(run(load, 12, 50, 2).i, 1.75, 0.01);
    CHECK_NEAR(getValue(load, "Radiated power"), 100, 1);
}

TEST(load_motor) {
    Load load;
    load.setType(LOAD_TYPE_MOTOR);
    // the start current after a few L/R of 1 ms
    CHECK(run(load, 12, 50, 5e-3).i > 10);
    Point point = run(load, 12, 50, 5);
    double speed = getValue(load, "Speed") * 3.14159265 / 30;
    CHECK_NEAR(point.i, (50e-3 + 10e-6 * speed) / 0.05, 0.01);
    CHECK_NEAR(speed, (12 - point.i) / 0.05, 0.5);
    // the supply sinks nothing: the voltage of the motor
    point = step(load, 0, 5);
    point = step(load, 0, 5);
    CHECK_NEAR(point.u, 0.05 * speed, 0.3);
    // the load torque stops it
    run(load, 0, 5, 10);
    CHECK_NEAR(getValue(load, "Speed"), 0, 1e-9);
    // not enough current for the load torque
    CHECK_NEAR(run(load, 12, 0.5, 1).u, 0.5, 1e-3);
    CHECK_NEAR(getValue(load, "Speed"), 0, 1e-9);
    setParam(load, "STALl", 1);
    CHECK_NEAR(run(load, 5, 50, 0.1).i, 5, 1e-3);
}

TEST(load_battery) {
    Load load;
    load.setType(LOAD_TYPE_BATTERY);
    double u = getValue(load, "Open circuit voltage");
    CHECK_NEAR(u, 3 * 3.55, 1e-3);
    CHECK_NEAR(step(load, 0, 1).u, u, 1e-6);
    // 1.1 A is half of the capacity in an hour, 60 times faster
    Point point = run(load, 12.6, 1.1, 60, 1e-3);
    CHECK_NEAR(point.i, 1.1, 1e-6);
    CHECK_NEAR(getValue(load, "State of charge"), 70, 0.1);
    // then with a constant voltage: the current falls
    point = run(load, 12.6, 1.1, 300, 1e-3);
    CHECK(point.i < 0.05);
    CHECK_NEAR(getValue(load, "State of charge"), 100, 1);
}

TEST(load_faulty) {
    Load load;
    load.setType(LOAD_TYPE_FAULTY);
    setParam(load, "INTerval", 0.5);
    int shorted = 0;
    for (int k = 0; k < 15000; k++) { // 3 s, 5 faults
        shorted += step(load, 10, 2).u < 1;
    }
    CHECK_NEAR(shorted * STEP, 0.5, 0.01);
    load.reset();
    setParam(load, "FAULt", 1);
    CHECK_NEAR(run(load, 10, 2, 0.45).i, 1, 1e-9);
    CHECK_NEAR(run(load, 10, 2, 0.1).i, 0, 1e-9);
    // the contact changes many times
    setParam(load, "FAULt", 2);
    load.reset();
    run(load, 10, 2, 0.499);
    int changes = 0;
    double last = 1;
    for (int k = 0; k < 500; k++) {
        double i = step(load, 10, 2).i;
        changes += i != last;
        last = i;
    }
    CHECK(changes > 20);
}

TEST(load_solenoid) {
    Load load;
    load.setType(LOAD_TYPE_SOLENOID);
    // L / R is 2 ms: 63 % of 0.5 A
    CHECK_NEAR(run(load, 12, 5, 50e-3 / 24).i, 0.5 * (1 - exp(-1.0)), 0.03);
    // the current falls while the armature moves
    double max = 0;
    bool dipped = false;
    for (int k = 0; k < 100; k++) {
        double i = step(load, 12, 5).i;
        dipped = dipped || i < max - 0.005;
        max = fmax(max, i);
    }
    CHECK(dipped);
    CHECK_NEAR(run(load, 12, 5, 0.1).i, 0.5, 1e-3);
    CHECK_NEAR(getValue(load, "Armature"), 100, 1e-9);
    // it stays pulled in above the release current
    run(load, 4, 5, 0.1);
    CHECK_NEAR(getValue(load, "Armature"), 100, 1e-9);
    run(load, 2, 5, 0.1);
    CHECK_NEAR(getValue(load, "Armature"), 0, 1e-9);
}

TEST(load_heater) {
    Load load;
    load.setType(LOAD_TYPE_HEATER);
    int switches = 0;
    bool wasOn = true;
    double min = 1000;
    double max = 0;
    for (int k = 0; k < 200000; k++) { // 200 s, 10 times faster
        step(load, 12, 5, 1e-3);
        bool isOn = getValue(load, "Thermostat") != 0;
        switches += isOn != wasOn;
        wasOn = isOn;
        double temperature = getValue(load, "Temperature");
        max = fmax(max, temperature);
        if (switches > 0) {
            min = fmin(min, temperature);
        }
    }
    CHECK(switches >= 4);
    CHECK_NEAR(max, 80, 0.1);
    CHECK_NEAR(min, 70, 0.1);
}
