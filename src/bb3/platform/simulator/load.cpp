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

#include <math.h>

#include <algorithm>

#include <bb3/platform/simulator/load.h>

namespace eez {
namespace simulator {

////////////////////////////////////////////////////////////////////////////////
// The load types and their parameters

// a number in its base unit
#define NUMBER(scpiName, name, unit, min, max, def) \
    { scpiName, name, unit, unit, 1, min, max, def, nullptr, nullptr, 0, 0 }
// a number shown in another unit: factor is that unit in the base unit
#define SCALED(scpiName, name, baseUnit, unit, factor, min, max, def) \
    { scpiName, name, baseUnit, unit, factor, min, max, def, nullptr, nullptr, 0, 0 }
#define NUMBER_USED_WITH(scpiName, name, unit, min, max, def, param, options) \
    { scpiName, name, unit, unit, 1, min, max, def, nullptr, nullptr, param, options }
#define SCALED_USED_WITH(scpiName, name, baseUnit, unit, factor, min, max, def, param, options) \
    { scpiName, name, baseUnit, unit, factor, min, max, def, nullptr, nullptr, param, options }
// def is the index of the option
#define OPTION(scpiName, name, options, optionNames, def) \
    { scpiName, name, "", "", 1, 0, (float)(sizeof(options) / sizeof(options[0]) - 2), def, options, optionNames, 0, 0 }
#define LEAD_RESISTANCE SCALED("LEAD", "Lead resistance", "ohm", "mΩ", 1e-3, 0, 10, 0)

#define OHM(scpiName, name, min, max, def) SCALED(scpiName, name, "ohm", "Ω", 1, min, max, def)

enum { RESISTOR_RESISTANCE };
static const LoadParam g_resistorParams[] = {
    OHM("RESistance", "Resistance", 0, 10e6f, 10),
    LEAD_RESISTANCE
};

enum { ELECTRONIC_CC, ELECTRONIC_CR, ELECTRONIC_CP, ELECTRONIC_CV };
static const char *const g_electronicModes[] = { "CC", "CR", "CP", "CV", nullptr };
static const char *const g_electronicModeNames[] = { "Current (CC)", "Resistance (CR)", "Power (CP)", "Voltage (CV)", nullptr };
enum { ELECTRONIC_MODE, ELECTRONIC_CURRENT, ELECTRONIC_RESISTANCE, ELECTRONIC_POWER, ELECTRONIC_VOLTAGE, ELECTRONIC_MIN_VOLTAGE, ELECTRONIC_SLEW_RATE };
static const uint32_t ELECTRONIC_CC_CP = (1 << ELECTRONIC_CC) | (1 << ELECTRONIC_CP);
static const LoadParam g_electronicParams[] = {
    OPTION("MODE", "Mode", g_electronicModes, g_electronicModeNames, ELECTRONIC_CC),
    NUMBER_USED_WITH("CURRent", "Current", "A", 0, 10, 1, ELECTRONIC_MODE, 1 << ELECTRONIC_CC),
    SCALED_USED_WITH("RESistance", "Resistance", "ohm", "Ω", 1, 0.01f, 1e6f, 10, ELECTRONIC_MODE, 1 << ELECTRONIC_CR),
    NUMBER_USED_WITH("POWer", "Power", "W", 0, 200, 10, ELECTRONIC_MODE, 1 << ELECTRONIC_CP),
    NUMBER_USED_WITH("VOLTage", "Voltage", "V", 0, 40, 5, ELECTRONIC_MODE, 1 << ELECTRONIC_CV),
    NUMBER_USED_WITH("VMIN", "Minimum voltage", "V", 0.1f, 10, 1, ELECTRONIC_MODE, ELECTRONIC_CC_CP),
    SCALED_USED_WITH("SLEW", "Slew rate", "A/s", "A/ms", 1e3, 1, 1e6f, 1e3f, ELECTRONIC_MODE, ELECTRONIC_CC_CP),
    LEAD_RESISTANCE
};

enum { WAVEFORM_SINE, WAVEFORM_SQUARE, WAVEFORM_TRIANGLE };
static const char *const g_waveformShapes[] = { "SINe", "SQUare", "TRIangle", nullptr };
static const char *const g_waveformShapeNames[] = { "Sine", "Square", "Triangle", nullptr };
enum { WAVEFORM_SHAPE, WAVEFORM_CURRENT, WAVEFORM_AMPLITUDE, WAVEFORM_FREQUENCY, WAVEFORM_DUTY, WAVEFORM_NOISE };
static const LoadParam g_waveformParams[] = {
    OPTION("SHAPe", "Shape", g_waveformShapes, g_waveformShapeNames, WAVEFORM_SINE),
    NUMBER("CURRent", "DC current", "A", 0, 5, 1),
    NUMBER("AMPLitude", "Amplitude", "A", 0, 5, 0.5f),
    NUMBER("FREQuency", "Frequency", "Hz", 0.01f, 1000, 50),
    NUMBER_USED_WITH("DUTY", "Duty cycle", "%", 1, 99, 50, WAVEFORM_SHAPE, 1 << WAVEFORM_SQUARE),
    SCALED("NOISe", "Noise (RMS)", "A", "mA", 1e-3, 0, 1, 0),
    LEAD_RESISTANCE
};

enum { IOT_SLEEP_CURRENT, IOT_ACTIVE_CURRENT, IOT_TRANSMIT_CURRENT, IOT_PERIOD, IOT_ACTIVE_TIME, IOT_TRANSMIT_TIME, IOT_JITTER, IOT_MIN_VOLTAGE };
static const LoadParam g_iotParams[] = {
    SCALED("SLEep", "Sleep current", "A", "µA", 1e-6, 0, 10e-3f, 50e-6f),
    SCALED("ACTive", "Active current", "A", "mA", 1e-3, 0, 1, 20e-3f),
    SCALED("TRANsmit", "Transmit current", "A", "mA", 1e-3, 0, 2, 250e-3f),
    NUMBER("PERiod", "Period", "s", 0.01f, 3600, 2),
    SCALED("ATIMe", "Active time", "s", "ms", 1e-3, 1e-3f, 60, 200e-3f),
    SCALED("TTIMe", "Transmit time", "s", "ms", 1e-3, 0, 60, 20e-3f),
    NUMBER("JITTer", "Period jitter", "%", 0, 50, 5),
    NUMBER("VMIN", "Minimum voltage", "V", 0, 30, 1.8f),
    LEAD_RESISTANCE
};

enum { CAPACITOR_CAPACITANCE, CAPACITOR_ESR, CAPACITOR_PARALLEL_RESISTANCE, CAPACITOR_INITIAL_VOLTAGE };
static const LoadParam g_capacitorParams[] = {
    SCALED("CAPacitance", "Capacitance", "F", "µF", 1e-6, 1e-6f, 1, 1000e-6f),
    SCALED("ESR", "ESR", "ohm", "mΩ", 1e-3, 1e-3f, 100, 50e-3f),
    OHM("RPARallel", "Parallel resistance", 1, 10e6f, 100e3f),
    NUMBER("IVOLtage", "Initial voltage", "V", 0, 40, 0),
    LEAD_RESISTANCE
};

enum { CONVERTER_POWER, CONVERTER_EFFICIENCY, CONVERTER_START_VOLTAGE, CONVERTER_STOP_VOLTAGE, CONVERTER_CAPACITANCE, CONVERTER_SOFT_START };
static const LoadParam g_converterParams[] = {
    NUMBER("POWer", "Output power", "W", 0, 150, 10),
    NUMBER("EFFiciency", "Efficiency", "%", 10, 100, 90),
    NUMBER("VSTArt", "Start voltage", "V", 1, 40, 9),
    NUMBER("VSTOp", "Stop voltage", "V", 0.5f, 40, 8),
    SCALED("CAPacitance", "Input capacitance", "F", "µF", 1e-6, 10e-6f, 100e-3f, 100e-6f),
    SCALED("SSTart", "Soft start", "s", "ms", 1e-3, 0, 10, 10e-3f),
    LEAD_RESISTANCE
};

enum { LED_COUNT, LED_FORWARD_VOLTAGE, LED_RATED_CURRENT, LED_SERIES_RESISTANCE, LED_DRIFT, LED_WARM_UP_TIME };
static const LoadParam g_ledParams[] = {
    NUMBER("COUNt", "LEDs in series", "", 1, 20, 8),
    NUMBER("VFORward", "Forward voltage", "V", 1, 5, 3),
    SCALED("CURRent", "Rated current", "A", "mA", 1e-3, 1e-3f, 5, 350e-3f),
    OHM("RESistance", "Series resistance", 0.1f, 1e3f, 1),
    NUMBER("DRIFt", "Warm voltage drop", "%", 0, 20, 5),
    NUMBER("WTIMe", "Warm-up time", "s", 1, 600, 30),
    LEAD_RESISTANCE
};

enum { LAMP_VOLTAGE, LAMP_POWER, LAMP_RATIO, LAMP_TIME_CONSTANT };
static const LoadParam g_lampParams[] = {
    NUMBER("VOLTage", "Rated voltage", "V", 1, 40, 12),
    NUMBER("POWer", "Rated power", "W", 0.1f, 150, 21),
    NUMBER("RATio", "Hot / cold ratio", "", 2, 20, 10),
    SCALED("TIMe", "Time constant", "s", "ms", 1e-3, 5e-3f, 5, 100e-3f),
    LEAD_RESISTANCE
};

static const char *const g_offOn[] = { "OFF", "ON", nullptr };
static const char *const g_offOnNames[] = { "Off", "On", nullptr };
enum { MOTOR_RESISTANCE, MOTOR_INDUCTANCE, MOTOR_EMF_CONSTANT, MOTOR_INERTIA, MOTOR_FRICTION, MOTOR_LOAD_TORQUE, MOTOR_STALLED };
static const LoadParam g_motorParams[] = {
    OHM("RESistance", "Winding resistance", 0.05f, 100, 1),
    SCALED("INDuctance", "Winding inductance", "H", "mH", 1e-3, 10e-6f, 1, 1e-3f),
    { "EMF", "Motor constant", "Vs/rad", "Nm/A", 1, 1e-3f, 1, 0.05f, nullptr, nullptr, 0, 0 },
    SCALED("INERtia", "Inertia", "kgm2", "kg cm²", 1e-4, 1e-6f, 0.1f, 5e-4f),
    SCALED("FRICtion", "Friction", "Nms", "µNms", 1e-6, 0, 10e-3f, 10e-6f),
    SCALED("TORQue", "Load torque", "Nm", "mNm", 1e-3, 0, 5, 50e-3f),
    OPTION("STALl", "Stalled", g_offOn, g_offOnNames, 0),
    LEAD_RESISTANCE
};

enum { BATTERY_LI_ION, BATTERY_LIFEPO4, BATTERY_LEAD_ACID };
static const char *const g_chemistries[] = { "LIIon", "LFP", "LEAD", nullptr };
static const char *const g_chemistryNames[] = { "Li-ion", "LiFePO4", "Lead-acid", nullptr };
enum { BATTERY_CHEMISTRY, BATTERY_CELLS, BATTERY_CAPACITY, BATTERY_CHARGE, BATTERY_RESISTANCE, BATTERY_SPEED };
static const LoadParam g_batteryParams[] = {
    OPTION("CHEMistry", "Chemistry", g_chemistries, g_chemistryNames, BATTERY_LI_ION),
    NUMBER("CELLs", "Cells in series", "", 1, 12, 3),
    NUMBER("CAPacity", "Capacity", "Ah", 0.01f, 200, 2.2f),
    NUMBER("SOC", "State of charge", "%", 0, 100, 20),
    SCALED("RESistance", "Internal resistance", "ohm", "mΩ", 1e-3, 1e-3f, 10, 50e-3f),
    NUMBER("SPEed", "Time speed-up", "", 1, 3600, 60),
    LEAD_RESISTANCE
};

enum { FAULT_SHORT, FAULT_OPEN, FAULT_BOUNCE };
static const char *const g_faults[] = { "SHORt", "OPEN", "BOUNce", nullptr };
static const char *const g_faultNames[] = { "Short circuit", "Open circuit", "Bouncing contact", nullptr };
enum { FAULT_PERIODIC, FAULT_RANDOM };
static const char *const g_faultTimings[] = { "PERiodic", "RANDom", nullptr };
static const char *const g_faultTimingNames[] = { "Periodic", "Random", nullptr };
enum { FAULTY_RESISTANCE, FAULTY_FAULT, FAULTY_INTERVAL, FAULTY_DURATION, FAULTY_TIMING };
static const LoadParam g_faultyParams[] = {
    OHM("RESistance", "Resistance", 0.1f, 1e6f, 10),
    OPTION("FAULt", "Fault", g_faults, g_faultNames, FAULT_SHORT),
    NUMBER("INTerval", "Time between faults", "s", 0.01f, 3600, 5),
    SCALED("DURation", "Fault duration", "s", "ms", 1e-3, 1e-3f, 60, 100e-3f),
    OPTION("TIMing", "Timing", g_faultTimings, g_faultTimingNames, FAULT_PERIODIC),
    LEAD_RESISTANCE
};

enum { SOLENOID_RESISTANCE, SOLENOID_INDUCTANCE, SOLENOID_INCREASE, SOLENOID_PULL_IN_CURRENT, SOLENOID_RELEASE_CURRENT, SOLENOID_TRAVEL_TIME };
static const LoadParam g_solenoidParams[] = {
    OHM("RESistance", "Coil resistance", 0.1f, 10e3f, 24),
    SCALED("INDuctance", "Coil inductance", "H", "mH", 1e-3, 10e-6f, 10, 50e-3f),
    NUMBER("INCRease", "Inductance increase", "%", 0, 400, 100),
    SCALED("IPULl", "Pull-in current", "A", "mA", 1e-3, 1e-3f, 5, 400e-3f),
    SCALED("IRELease", "Release current", "A", "mA", 1e-3, 0, 5, 100e-3f),
    SCALED("TIMe", "Travel time", "s", "ms", 1e-3, 1e-3f, 1, 5e-3f),
    LEAD_RESISTANCE
};

enum { HEATER_RESISTANCE, HEATER_HEAT_CAPACITY, HEATER_THERMAL_RESISTANCE, HEATER_AMBIENT, HEATER_OFF_TEMPERATURE, HEATER_ON_TEMPERATURE, HEATER_SPEED };
static const LoadParam g_heaterParams[] = {
    OHM("RESistance", "Resistance", 0.1f, 10e3f, 10),
    NUMBER("HCAPacity", "Heat capacity", "J/K", 0.1f, 10e3f, 50),
    NUMBER("TRESistance", "Thermal resistance", "K/W", 0.1f, 100, 5),
    NUMBER("AMBient", "Ambient temperature", "°C", -40, 60, 25),
    NUMBER("TOFF", "Thermostat opens at", "°C", 0, 300, 80),
    NUMBER("TON", "Thermostat closes at", "°C", 0, 300, 70),
    NUMBER("SPEed", "Time speed-up", "", 1, 1000, 10),
    LEAD_RESISTANCE
};

#define LOAD_TYPE(scpiName, name, params) { scpiName, name, params, (int)(sizeof(params) / sizeof(params[0])) }

// the order of enum LoadType
static const LoadTypeInfo g_loadTypes[] = {
    LOAD_TYPE("RESistor", "Resistor", g_resistorParams),
    LOAD_TYPE("ELOad", "Electronic load", g_electronicParams),
    LOAD_TYPE("WAVeform", "Waveform", g_waveformParams),
    LOAD_TYPE("IOT", "IoT device", g_iotParams),
    LOAD_TYPE("CAPacitor", "Capacitor", g_capacitorParams),
    LOAD_TYPE("CONVerter", "DC/DC converter", g_converterParams),
    LOAD_TYPE("LED", "LED string", g_ledParams),
    LOAD_TYPE("LAMP", "Incandescent lamp", g_lampParams),
    LOAD_TYPE("MOTor", "DC motor", g_motorParams),
    LOAD_TYPE("BATTery", "Battery", g_batteryParams),
    LOAD_TYPE("FAULty", "Faulty load", g_faultyParams),
    LOAD_TYPE("SOLenoid", "Solenoid / relay", g_solenoidParams),
    LOAD_TYPE("HEATer", "Heater with thermostat", g_heaterParams),
};
static_assert(sizeof(g_loadTypes) / sizeof(g_loadTypes[0]) == NUM_LOAD_TYPES, "g_loadTypes");

const LoadTypeInfo &getLoadTypeInfo(int type) {
    return g_loadTypes[type];
}

////////////////////////////////////////////////////////////////////////////////
// Constants of the models

// a short circuit
static const double MIN_RESISTANCE = 1e-6;
// The electronic load in CV: volts over the set voltage for each ampere.
static const double ELECTRONIC_CV_RESISTANCE = 0.01;
// Below this voltage the electronic load has no supply and starts again.
static const double ELECTRONIC_OFF_VOLTAGE = 1e-3;
// The loads that sink a set current do it from this voltage up, below it they
// are a resistor.
static const double WAVEFORM_MIN_VOLTAGE = 0.5;
static const double IOT_SINK_VOLTAGE = 0.2;
// The input capacitor of the converter, and the current of a stopped converter.
static const double CONVERTER_ESR = 0.05;
static const double CONVERTER_IDLE_CURRENT = 1e-3;
// n * Vt of a power LED
static const double LED_SLOPE_VOLTAGE = 0.052;
// The filament at the rated voltage, and cold.
static const double LAMP_HOT_TEMPERATURE = 2800;
static const double LAMP_COLD_TEMPERATURE = 300;
static const double FAULT_SHORT_RESISTANCE = 0.02;
// A bouncing contact changes on average after so long.
static const double FAULT_BOUNCE_TIME = 1e-3;

static const double PI = 3.14159265358979323846;

// The open circuit voltage of a cell: state of charge (%), V. Above 100 % the
// cell is overcharged.
struct CellPoint {
    double charge;
    double voltage;
};
static const double MAX_CHARGE = 110;
static const CellPoint g_liIonCell[] = {
    { 0, 3.0 }, { 5, 3.35 }, { 10, 3.45 }, { 20, 3.55 }, { 30, 3.62 }, { 40, 3.68 }, { 50, 3.75 },
    { 60, 3.83 }, { 70, 3.92 }, { 80, 4.0 }, { 90, 4.09 }, { 100, 4.2 }, { MAX_CHARGE, 4.6 }
};
static const CellPoint g_lifepo4Cell[] = {
    { 0, 2.5 }, { 5, 3.0 }, { 10, 3.15 }, { 20, 3.22 }, { 30, 3.26 }, { 50, 3.3 }, { 70, 3.33 },
    { 90, 3.36 }, { 95, 3.39 }, { 100, 3.5 }, { MAX_CHARGE, 4.0 }
};
static const CellPoint g_leadAcidCell[] = {
    { 0, 1.93 }, { 10, 1.97 }, { 25, 2.01 }, { 50, 2.05 }, { 75, 2.09 }, { 100, 2.15 }, { MAX_CHARGE, 2.45 }
};

static double getCellVoltage(int chemistry, double charge) {
    const CellPoint *point = chemistry == BATTERY_LIFEPO4 ? g_lifepo4Cell : chemistry == BATTERY_LEAD_ACID ? g_leadAcidCell : g_liIonCell;
    while (point[1].charge < charge && point[1].charge < MAX_CHARGE) {
        point++;
    }
    return point[0].voltage + (point[1].voltage - point[0].voltage) * (charge - point[0].charge) / (point[1].charge - point[0].charge);
}

// The filament: its resistance grows with a power of the temperature, so that it
// is ratio times larger hot than cold.
static double getLampResistance(double hotResistance, double ratio, double temperature) {
    double exponent = log(ratio) / log(LAMP_HOT_TEMPERATURE / LAMP_COLD_TEMPERATURE);
    return hotResistance * pow(temperature / LAMP_HOT_TEMPERATURE, exponent);
}

// The filament radiates with the fourth power of the temperature: 0 cold, 1 at the
// rated voltage.
static double getLampRadiation(double temperature) {
    static const double COLD = pow(LAMP_COLD_TEMPERATURE / LAMP_HOT_TEMPERATURE, 4);
    return (pow(temperature / LAMP_HOT_TEMPERATURE, 4) - COLD) / (1 - COLD);
}

// w of w + ln(w) = y
static double solveLambert(double y) {
    double w = y > 1 ? y - log(y) : exp(y - exp(std::min(y, 0.0)) * 0.5);
    for (int i = 0; i < 20 && w > 0; i++) {
        double next = w * (1 + y - log(w)) / (1 + w);
        bool done = fabs(next - w) <= 1e-13 * w;
        w = next;
        if (done) {
            break;
        }
    }
    return std::max(w, 0.0);
}

// A load that sinks the current from minVoltage up. Below it is a resistor.
static double sinkCurrent(double current, double minVoltage, double u, double &g) {
    g = 0;
    if (u <= 0) {
        return 0;
    }
    if (u >= minVoltage) {
        return current;
    }
    g = current / minVoltage;
    return g * u;
}

////////////////////////////////////////////////////////////////////////////////

Load::Load()
    : m_type(LOAD_TYPE_RESISTOR), m_connected(true), m_leadResistance(0), m_random(2463534242U)
{
    for (int type = 0; type < NUM_LOAD_TYPES; type++) {
        const LoadTypeInfo &info = g_loadTypes[type];
        for (int i = 0; i < MAX_LOAD_PARAMS; i++) {
            m_params[type][i] = i < info.numParams ? info.params[i].def : 0;
        }
    }
    reset();
}

void Load::setType(int type) {
    m_type = type;
    reset();
}

float Load::getParam(int index) const {
    return getParam(m_type, index);
}

bool Load::setParam(int index, float value) {
    return setParam(m_type, index, value);
}

float Load::getParam(int type, int index) const {
    return index == g_loadTypes[type].numParams - 1 ? m_leadResistance : m_params[type][index];
}

bool Load::setParam(int type, int index, float value) {
    const LoadTypeInfo &info = g_loadTypes[type];
    const LoadParam &param = info.params[index];
    bool isOpenCircuit = type == LOAD_TYPE_RESISTOR && index == RESISTOR_RESISTANCE && isinf(value) && value > 0;
    if (!isOpenCircuit && !(value >= param.min && value <= param.max)) {
        return false;
    }
    if (index == info.numParams - 1) {
        m_leadResistance = value;
        return true;
    }

    bool isInteger = param.options || (type == LOAD_TYPE_LED && index == LED_COUNT) || (type == LOAD_TYPE_BATTERY && index == BATTERY_CELLS);
    m_params[type][index] = isInteger ? roundf(value) : value;

    if (type != m_type) {
        return true;
    }

    // these are the state
    if (m_type == LOAD_TYPE_CAPACITOR && index == CAPACITOR_INITIAL_VOLTAGE) {
        m_voltage = value;
    } else if (m_type == LOAD_TYPE_BATTERY && index == BATTERY_CHARGE) {
        m_charge = value;
    } else if (m_type == LOAD_TYPE_FAULTY && (index == FAULTY_INTERVAL || index == FAULTY_TIMING)) {
        // the fault doesn't wait for the end of the old interval
        reset();
    }
    return true;
}

bool Load::isParamUsed(int index) const {
    const LoadParam &param = g_loadTypes[m_type].params[index];
    return param.usedWith == 0 || (param.usedWith & (1u << (int)m_params[m_type][param.usedWithParam])) != 0;
}

void Load::reset() {
    m_h = 0;
    m_g = 0;
    m_i0 = 0;

    m_voltage = 0;
    m_current = 0;
    m_temperature = 0;
    m_time = 0;
    m_cycle = 0;
    m_phase = 0;
    m_noise = 0;
    m_speed = 0;
    m_charge = 0;
    m_flux = 0;
    m_position = 0;
    m_on = false;
    m_contact = true;

    switch (m_type) {
    case LOAD_TYPE_CAPACITOR:
        m_voltage = param(CAPACITOR_INITIAL_VOLTAGE);
        break;
    case LOAD_TYPE_LAMP:
        m_temperature = LAMP_COLD_TEMPERATURE;
        break;
    case LOAD_TYPE_BATTERY:
        m_charge = param(BATTERY_CHARGE);
        break;
    case LOAD_TYPE_FAULTY:
        m_time = param(FAULTY_INTERVAL);
        break;
    case LOAD_TYPE_HEATER:
        m_temperature = param(HEATER_AMBIENT);
        break;
    default:
        break;
    }
}

double Load::nextRandom() {
    // xorshift, never 0
    m_random ^= m_random << 13;
    m_random ^= m_random >> 17;
    m_random ^= m_random << 5;
    return m_random / 4294967296.0;
}

void Load::setLine(double g, double i0) {
    m_g = g;
    m_i0 = i0;
}

// the torque that holds the motor back, without the friction
double Load::getMotorTorque() const {
    double torque = param(MOTOR_LOAD_TORQUE);
    return m_speed > 0 ? torque : m_speed < 0 ? -torque : 0;
}

bool Load::isLinear() const {
    return !m_connected || !(m_type == LOAD_TYPE_ELECTRONIC || m_type == LOAD_TYPE_WAVEFORM || m_type == LOAD_TYPE_IOT_DEVICE || m_type == LOAD_TYPE_LED);
}

// The states with energy (capacitor, inductance, speed) are solved for the end of the
// step (backward Euler), so a step of any length is stable.
void Load::prepare(double h) {
    m_h = h;
    setLine(0, 0);
    if (!m_connected) {
        return;
    }

    switch (m_type) {
    case LOAD_TYPE_RESISTOR: {
        double resistance = param(RESISTOR_RESISTANCE);
        setLine(isinf(resistance) ? 0 : 1 / std::max(resistance, MIN_RESISTANCE), 0);
        break;
    }

    case LOAD_TYPE_ELECTRONIC:
        m_i0 = m_current;
        break;

    case LOAD_TYPE_WAVEFORM: {
        double phase = m_phase + param(WAVEFORM_FREQUENCY) * h;
        phase -= floor(phase);
        double wave;
        switch ((int)param(WAVEFORM_SHAPE)) {
        case WAVEFORM_SQUARE:
            wave = phase < param(WAVEFORM_DUTY) / 100 ? 1 : -1;
            break;
        case WAVEFORM_TRIANGLE:
            wave = phase < 0.25 ? 4 * phase : phase < 0.75 ? 2 - 4 * phase : 4 * phase - 4;
            break;
        default:
            wave = sin(2 * PI * phase);
            break;
        }
        m_i0 = std::max(param(WAVEFORM_CURRENT) + param(WAVEFORM_AMPLITUDE) * wave + param(WAVEFORM_NOISE) * m_noise, 0.0);
        break;
    }

    case LOAD_TYPE_IOT_DEVICE: {
        double activeTime = param(IOT_ACTIVE_TIME);
        if (!m_on) {
            m_i0 = 0;
        } else if (m_time >= activeTime) {
            m_i0 = param(IOT_SLEEP_CURRENT);
        } else if (m_time >= activeTime - param(IOT_TRANSMIT_TIME)) {
            // it sends at the end of the active time
            m_i0 = param(IOT_TRANSMIT_CURRENT);
        } else {
            m_i0 = param(IOT_ACTIVE_CURRENT);
        }
        break;
    }

    case LOAD_TYPE_CAPACITOR: {
        double gStep = param(CAPACITOR_CAPACITANCE) / h;
        double gAll = gStep + 1 / param(CAPACITOR_PARALLEL_RESISTANCE);
        double g = 1 / (param(CAPACITOR_ESR) + 1 / gAll);
        setLine(g, -g * m_voltage * gStep / gAll);
        break;
    }

    case LOAD_TYPE_CONVERTER: {
        double gStep = param(CONVERTER_CAPACITANCE) / h;
        // what the converter takes from its input capacitor, at most all of it
        m_current = 0;
        if (m_voltage > 0) {
            double current = m_on ? m_position * param(CONVERTER_POWER) / (param(CONVERTER_EFFICIENCY) / 100) / m_voltage : CONVERTER_IDLE_CURRENT;
            m_current = std::min(current, m_voltage * gStep);
        }
        double g = 1 / (CONVERTER_ESR + 1 / gStep);
        setLine(g, -g * (m_voltage - m_current / gStep));
        break;
    }

    case LOAD_TYPE_LED:
        break;

    case LOAD_TYPE_LAMP: {
        double hotResistance = param(LAMP_VOLTAGE) * param(LAMP_VOLTAGE) / param(LAMP_POWER);
        setLine(1 / getLampResistance(hotResistance, param(LAMP_RATIO), m_temperature), 0);
        break;
    }

    case LOAD_TYPE_MOTOR: {
        // u = R i + L di/dt + k w, J dw/dt = k i - torque
        double rL = param(MOTOR_INDUCTANCE) / h;
        double k = param(MOTOR_EMF_CONSTANT);
        double r = param(MOTOR_RESISTANCE) + rL;
        double emf = 0;
        if (param(MOTOR_STALLED) == 0) {
            double inertia = param(MOTOR_INERTIA) + h * param(MOTOR_FRICTION);
            emf = k * (param(MOTOR_INERTIA) * m_speed - h * getMotorTorque()) / inertia;
            r += k * k * h / inertia;
        }
        setLine(1 / r, (rL * m_current - emf) / r);
        break;
    }

    case LOAD_TYPE_BATTERY: {
        double g = 1 / param(BATTERY_RESISTANCE);
        setLine(g, -g * param(BATTERY_CELLS) * getCellVoltage((int)param(BATTERY_CHEMISTRY), m_charge));
        break;
    }

    case LOAD_TYPE_FAULTY: {
        double g = 1 / param(FAULTY_RESISTANCE);
        if (m_on) {
            int fault = (int)param(FAULTY_FAULT);
            if (fault == FAULT_SHORT) {
                g = 1 / FAULT_SHORT_RESISTANCE;
            } else if (fault == FAULT_OPEN || !m_contact) {
                g = 0;
            }
        }
        setLine(g, 0);
        break;
    }

    case LOAD_TYPE_SOLENOID: {
        // The armature moves in this step already: the inductance grows with it.
        double move = h / param(SOLENOID_TRAVEL_TIME);
        m_phase = std::max(0.0, std::min(1.0, m_position + (m_on ? move : -move)));
        double inductance = param(SOLENOID_INDUCTANCE) * (1 + param(SOLENOID_INCREASE) / 100 * m_phase);
        double r = param(SOLENOID_RESISTANCE) + inductance / h;
        setLine(1 / r, m_flux / h / r);
        break;
    }

    case LOAD_TYPE_HEATER:
        setLine(m_contact ? 1 / param(HEATER_RESISTANCE) : 0, 0);
        break;
    }
}

double Load::getCurrent(double u, double &g) const {
    if (isLinear()) {
        g = m_g;
        return m_g * u + m_i0;
    }

    switch (m_type) {
    case LOAD_TYPE_ELECTRONIC:
        switch ((int)param(ELECTRONIC_MODE)) {
        case ELECTRONIC_CR:
            g = 1 / param(ELECTRONIC_RESISTANCE);
            return g * u;
        case ELECTRONIC_CV:
            g = u > param(ELECTRONIC_VOLTAGE) ? 1 / ELECTRONIC_CV_RESISTANCE : 0;
            return g * (u - param(ELECTRONIC_VOLTAGE));
        default:
            return sinkCurrent(m_i0, param(ELECTRONIC_MIN_VOLTAGE), u, g);
        }

    case LOAD_TYPE_WAVEFORM:
        return sinkCurrent(m_i0, WAVEFORM_MIN_VOLTAGE, u, g);

    case LOAD_TYPE_IOT_DEVICE:
        return sinkCurrent(m_i0, IOT_SINK_VOLTAGE, u, g);

    default: {
        // the LED string: u = n Vf + n Vslope ln(i / rated) + R i
        double count = param(LED_COUNT);
        double forward = param(LED_FORWARD_VOLTAGE) * (1 - param(LED_DRIFT) / 100 * m_temperature);
        // R i is not in the forward voltage of the rated current
        double slope = count * LED_SLOPE_VOLTAGE;
        double resistance = param(LED_SERIES_RESISTANCE);
        double w = solveLambert(log(resistance * param(LED_RATED_CURRENT) / slope) + (u - count * forward) / slope);
        g = w / (1 + w) / resistance;
        return w * slope / resistance;
    }
    }
}

void Load::commit(double u) {
    double h = m_h;
    double g;
    double i = getCurrent(u, g);

    switch (m_type) {
    case LOAD_TYPE_ELECTRONIC: {
        int mode = (int)param(ELECTRONIC_MODE);
        double current = 0;
        if (m_connected && u >= ELECTRONIC_OFF_VOLTAGE) {
            double target = mode == ELECTRONIC_CP ? param(ELECTRONIC_POWER) / std::max(u, param(ELECTRONIC_MIN_VOLTAGE)) : param(ELECTRONIC_CURRENT);
            double change = param(ELECTRONIC_SLEW_RATE) * h;
            current = std::max(m_current - change, std::min(m_current + change, target));
        }
        m_current = mode == ELECTRONIC_CC || mode == ELECTRONIC_CP ? current : 0;
        break;
    }

    case LOAD_TYPE_WAVEFORM:
        m_phase += param(WAVEFORM_FREQUENCY) * h;
        m_phase -= floor(m_phase);
        if (param(WAVEFORM_NOISE) > 0) {
            // Gaussian
            double radius = sqrt(-2 * log(nextRandom()));
            m_noise = radius * cos(2 * PI * nextRandom());
        }
        break;

    case LOAD_TYPE_IOT_DEVICE: {
        bool isSupplied = m_connected && u > 0 && u >= param(IOT_MIN_VOLTAGE);
        bool isCycleStart = isSupplied && !m_on;
        if (m_on) {
            m_time += h;
            isCycleStart = m_time >= m_cycle;
        }
        m_on = isSupplied;
        if (isCycleStart) {
            // starts, or wakes up again
            m_time = 0;
            m_cycle = param(IOT_PERIOD) * (1 + param(IOT_JITTER) / 100 * (2 * nextRandom() - 1));
        }
        break;
    }

    case LOAD_TYPE_CAPACITOR: {
        double gStep = param(CAPACITOR_CAPACITANCE) / h;
        m_voltage = (i + gStep * m_voltage) / (gStep + 1 / param(CAPACITOR_PARALLEL_RESISTANCE));
        break;
    }

    case LOAD_TYPE_CONVERTER: {
        double startVoltage = param(CONVERTER_START_VOLTAGE);
        double softStart = param(CONVERTER_SOFT_START);
        if (!m_connected) {
            // not prepared: it only runs from its capacitor
            m_current = std::min(m_on ? param(CONVERTER_POWER) / startVoltage : CONVERTER_IDLE_CURRENT, std::max(m_voltage, 0.0) * param(CONVERTER_CAPACITANCE) / h);
        }
        m_voltage += (i - m_current) * h / param(CONVERTER_CAPACITANCE);
        if (m_on) {
            // the soft start: 0 to 1
            m_position = softStart > 0 ? std::min(m_position + h / softStart, 1.0) : 1;
            m_on = m_voltage >= std::min(param(CONVERTER_STOP_VOLTAGE), startVoltage);
        } else if (m_voltage >= startVoltage) {
            m_on = true;
            m_position = softStart > 0 ? 0 : 1;
        }
        break;
    }

    case LOAD_TYPE_LED: {
        double ratedPower = param(LED_COUNT) * param(LED_FORWARD_VOLTAGE) * param(LED_RATED_CURRENT);
        double target = std::min(std::max(i * u, 0.0) / ratedPower, 2.0);
        m_temperature = target + (m_temperature - target) * exp(-h / param(LED_WARM_UP_TIME));
        break;
    }

    case LOAD_TYPE_LAMP: {
        double hotResistance = param(LAMP_VOLTAGE) * param(LAMP_VOLTAGE) / param(LAMP_POWER);
        double power = i * i * getLampResistance(hotResistance, param(LAMP_RATIO), m_temperature);
        // the time constant is the one of small changes around the rated voltage
        double heatCapacity = 4 * param(LAMP_POWER) * param(LAMP_TIME_CONSTANT) / LAMP_HOT_TEMPERATURE;
        m_temperature += h * (power - param(LAMP_POWER) * getLampRadiation(m_temperature)) / heatCapacity;
        // tungsten melts at 3695 K, this lamp doesn't
        m_temperature = std::max(LAMP_COLD_TEMPERATURE, std::min(m_temperature, 2 * LAMP_HOT_TEMPERATURE));
        break;
    }

    case LOAD_TYPE_MOTOR: {
        m_current = i;
        double drive = param(MOTOR_EMF_CONSTANT) * i;
        double inertia = param(MOTOR_INERTIA);
        double torque = getMotorTorque();
        if (param(MOTOR_STALLED) != 0) {
            m_speed = 0;
        } else if (torque == 0 && fabs(drive) <= param(MOTOR_LOAD_TORQUE)) {
            // it stands until the current is enough for the load torque
            m_speed = 0;
        } else {
            if (torque == 0) {
                torque = drive > 0 ? param(MOTOR_LOAD_TORQUE) : -param(MOTOR_LOAD_TORQUE);
            }
            double speed = (inertia * m_speed + h * (drive - torque)) / (inertia + h * param(MOTOR_FRICTION));
            // the load torque stops the motor, it doesn't turn it the other way
            m_speed = speed * m_speed < 0 ? 0 : speed;
        }
        break;
    }

    case LOAD_TYPE_BATTERY:
        m_charge += 100 * i * h * param(BATTERY_SPEED) / (3600 * param(BATTERY_CAPACITY));
        m_charge = std::max(0.0, std::min(m_charge, MAX_CHARGE));
        break;

    case LOAD_TYPE_FAULTY:
        m_time -= h;
        if (m_time <= 0) {
            m_on = !m_on;
            m_contact = !m_on;
            m_time = m_on ? param(FAULTY_DURATION) : param(FAULTY_TIMING) == FAULT_RANDOM ? -log(nextRandom()) * param(FAULTY_INTERVAL) : param(FAULTY_INTERVAL);
        } else if (m_on && nextRandom() < h / FAULT_BOUNCE_TIME) {
            m_contact = !m_contact;
        }
        break;

    case LOAD_TYPE_SOLENOID: {
        if (!m_connected) {
            // the spring moves the armature back
            m_phase = std::max(0.0, m_position - h / param(SOLENOID_TRAVEL_TIME));
        }
        m_position = m_phase;
        m_flux = param(SOLENOID_INDUCTANCE) * (1 + param(SOLENOID_INCREASE) / 100 * m_position) * i;
        double pullInCurrent = param(SOLENOID_PULL_IN_CURRENT);
        if (i >= pullInCurrent) {
            m_on = true;
        } else if (i < std::min(param(SOLENOID_RELEASE_CURRENT), pullInCurrent) || i <= 0) {
            m_on = false;
        }
        break;
    }

    case LOAD_TYPE_HEATER: {
        double thermalResistance = param(HEATER_THERMAL_RESISTANCE);
        double target = param(HEATER_AMBIENT) + i * i * param(HEATER_RESISTANCE) * thermalResistance;
        m_temperature = target + (m_temperature - target) * exp(-h * param(HEATER_SPEED) / (thermalResistance * param(HEATER_HEAT_CAPACITY)));
        if (m_temperature >= param(HEATER_OFF_TEMPERATURE)) {
            m_contact = false;
        } else if (m_temperature <= std::min(param(HEATER_ON_TEMPERATURE), param(HEATER_OFF_TEMPERATURE))) {
            m_contact = true;
        }
        break;
    }

    default:
        break;
    }
}

////////////////////////////////////////////////////////////////////////////////

int Load::getValues(LoadValue values[MAX_LOAD_VALUES]) const {
    int count = 0;
    auto number = [&](const char *name, double value, const char *unit, int decimals) {
        values[count++] = { name, nullptr, (float)value, unit, decimals };
    };
    auto state = [&](const char *name, const char *text) {
        values[count++] = { name, text, 0, "", 0 };
    };

    switch (m_type) {
    case LOAD_TYPE_IOT_DEVICE:
        state("State", !m_on ? "OFF" : m_time >= param(IOT_ACTIVE_TIME) ? "SLEEP" : m_time >= param(IOT_ACTIVE_TIME) - param(IOT_TRANSMIT_TIME) ? "TRANSMIT" : "ACTIVE");
        break;
    case LOAD_TYPE_CAPACITOR:
        number("Capacitor voltage", m_voltage, "V", 3);
        break;
    case LOAD_TYPE_CONVERTER:
        state("Converter", m_on ? "ON" : "OFF");
        number("Input capacitor", m_voltage, "V", 2);
        break;
    case LOAD_TYPE_LED:
        number("Warm-up", 100 * m_temperature, "%", 0);
        break;
    case LOAD_TYPE_LAMP:
        number("Filament", m_temperature - 273.15, "°C", 0);
        number("Radiated power", 100 * getLampRadiation(m_temperature), "%", 0);
        break;
    case LOAD_TYPE_MOTOR:
        number("Speed", m_speed * 30 / PI, "rpm", 0);
        break;
    case LOAD_TYPE_BATTERY:
        number("State of charge", m_charge, "%", 1);
        number("Open circuit voltage", param(BATTERY_CELLS) * getCellVoltage((int)param(BATTERY_CHEMISTRY), m_charge), "V", 2);
        break;
    case LOAD_TYPE_FAULTY:
        state("Fault", m_on ? "ON" : "OFF");
        break;
    case LOAD_TYPE_SOLENOID:
        number("Armature", 100 * m_position, "%", 0);
        break;
    case LOAD_TYPE_HEATER:
        number("Temperature", m_temperature, "°C", 1);
        state("Thermostat", m_contact ? "ON" : "OFF");
        break;
    default:
        break;
    }
    return count;
}

} // namespace simulator
} // namespace eez
