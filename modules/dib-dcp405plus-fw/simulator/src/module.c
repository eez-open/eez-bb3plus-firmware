/*
DCP405+ firmware as a dynamic library for the BB3+ simulator.

The part of the STM32 firmware that doesn't depend on the STM32 HAL is reused
as is (see simulator/CMakeLists.txt), while the hardware (IOEXP, DAC, ADC,
EEPROM, SPI, USB, ...) is replaced by this file: the hw_... functions of
channel.h with a simple model of the power stage (resistive load), glued to
the module library interface (bb3-module.h).

Each transmit() is one SPI frame exchange. As on the real SPI link, the frame
sent to BB3+ was built before the frame from BB3+ was received (the response
to a frame is in the next exchange), BB3+ relies on it, e.g. it ignores the
response to the assets request frame.
*/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../Core/Src/dcp405/dcp405.h"
#include "../../Core/Src/dcp405/channel.h"
#include "../../Core/Src/dcp405/module_scpi.h"

// the helpers for the simulator libraries: the time, the library name, the
// frame exchange, the EEPROM file
#include <bb3-module-sim.h>

// The simulated DCP405+ has a type of its own in the simulator
// (bb3_module_library_t.module_type, not the module type of the metadata, see
// "Running in the simulator" in docs/module_firmware.md).
#define MODULE_TYPE 10405

// Resistive load connected to the output (SIMUlator:LOAD), 0 is a short
// circuit, INFINITY an open circuit.
#define LOAD_OHM_MIN 0.0f
#define LOAD_OHM_MAX 10000000.0f
#define LOAD_OHM_DEF 10.0f

// SIMUlator:TEMPerature, the temperature of the power stage
#define TEMPERATURE_MIN -100.0f
#define TEMPERATURE_MAX 200.0f
#define TEMPERATURE_DEF 25.0f
static float sim_temperature = TEMPERATURE_DEF;

// SIMUlator:PWRGood, the PWRGOOD signal of the pre-regulator, false is a
// power fault
static bool sim_power_good = true;

// SIMUlator:EXTernal:VOLTage, an external source on the output terminals,
// measured while the output is off
#define EXTERNAL_VOLTAGE_MIN 0.0f
#define EXTERNAL_VOLTAGE_MAX 60.0f
#define EXTERNAL_VOLTAGE_DEF 0.0f
static float sim_external_voltage = EXTERNAL_VOLTAGE_DEF;

// SIMUlator:VOLTage:PROGram:EXTernal, the voltage on the remote programming
// input (RProg), 2.5 V is the full scale of the DACs
#define RPROG_VOLTAGE_MIN 0.0f
#define RPROG_VOLTAGE_MAX 5.0f
#define RPROG_VOLTAGE_DEF 0.0f
#define RPROG_FULL_SCALE 2.5f
static float sim_rprog_voltage = RPROG_VOLTAGE_DEF;

// The current the down programmer sinks at most (for the simulated mainboard,
// a value chosen for the simulator).
#define DOWN_PROGRAMMER_I_MAX 1.0f

// Raw ADC readings kept for the field sample streams, 1 s at 128 kSPS
#define RAW_RING_SIZE (1U << 17)

// DAC tick period, see DAC_TICK_PERIOD_SEC
#define DAC_TICK_PERIOD_US 200U

////////////////////////////////////////////////////////////////////////////////
// Time

static uint64_t start_us;

uint32_t hw_tick_ms(void) {
    return (uint32_t)((bb3_sim_time_us() - start_us) / 1000U);
}

uint32_t hw_tick_us(void) {
    return (uint32_t)(bb3_sim_time_us() - start_us);
}

////////////////////////////////////////////////////////////////////////////////
// Library name and test settings
//
// The library name is its file name without "module-" and the extension,
// "dcp405plus" for module-dcp405plus.dll (bb3_sim_get_library_name). A copy
// of the library with another name (e.g. module-dcp405plus2.dll) is a second
// module, with its own EEPROM file. Environment variables with the upper case
// name as the prefix (e.g. DCP405PLUS2_ADC_PPM) set, for the tests
// (bb3_sim_get_env_number):
//   <NAME>_ADC_PPM       ADC clock error in ppm (the clocks of two modules
//                        drift apart), default 0
//   <NAME>_TEST_SINE_HZ  U_mon measures 10 V + 5 V sine of this frequency,
//                        the same signal for all the modules (the phase is
//                        from the PC clock), default 0 - off
//   <NAME>_FRAME_LIMIT   at most this many bytes of each frame are used
//                        (a slower link than the real one), default 0 - all
//   <NAME>_RAW_KEPT      raw readings kept for the field sample streams, e.g.
//                        992 as on the module (1024 - 32 margin), default 0 -
//                        RAW_RING_SIZE
//   <NAME>_U_OFFSET      the power stage outputs this many volts more than
//                        set (a module that pushes more than its share in a
//                        coupled pair, the balancing), with the simulated
//                        mainboard only, default 0

static char library_name[64] = "dcp405plus";
static double adc_ppm;
static double test_sine_hz;
static uint32_t raw_kept = RAW_RING_SIZE;
static float u_offset;

////////////////////////////////////////////////////////////////////////////////
// Simulated hardware
//
// State is shared by all the module instances of the library, i.e. one
// simulated DCP405+ per library (see the library name above).

dcp405_global_vars_t global_vars;

static struct {
    bool output_enabled;
    bool dp_disabled; // hw_set_dp_enable
    bool coupled_led; // hw_set_coupled_led: the output LED would be red
    uint8_t current_range;
    bool ovp_enabled;
    bool remote_sense;
    uint8_t rprog; // CH_RPROG_..., the switch that is on

    float load_ohm;

    // power stage output
    float u_out;
    float i_out;
    bool cc;
    bool cv;
} hw;

// time up to which the DAC ticks are done
static uint64_t last_update_us;

// ADC readings are "captured" at the ADC rate (with the clock error) since the
// start, the raw readings taken up to the last DAC tick are in raw_ring,
// raw_write_seq is the number of them. The rate is adc_nominal_rate since the
// reading rate_start_seq (at rate_start_us, see
// hw_mon_rate_switch_begin).
static uint32_t adc_nominal_rate;
static double adc_rate;
static uint64_t rate_start_us;
static uint32_t rate_start_seq;
static int32_t raw_ring[RAW_RING_SIZE][2];
static uint32_t raw_write_seq;
static uint32_t mon_read_seq;

static void set_adc_rate(uint32_t rate, uint64_t time_us, uint32_t seq) {
    adc_nominal_rate = rate;
    adc_rate = ch_mon_exact_rate(rate) * (1.0 + adc_ppm * 1e-6);
    rate_start_us = time_us;
    rate_start_seq = seq;
}

void hw_set_output_enable(bool enable) {
    hw.output_enabled = enable;
}

void hw_set_dp_enable(bool enable) {
    hw.dp_disabled = !enable;
}

void hw_set_coupled_led(bool coupled) {
    hw.coupled_led = coupled;
}

// the ~DIB_FAULT line of the simulated board (shared by the slots)
void hw_set_dib_fault(bool pull_low) {
    if (bb3_sim_board) {
        bb3_sim_board->set_dib_fault(bb3_sim_slot_index, pull_low);
    }
}

bool hw_take_dib_fault_edge(void) {
    return bb3_sim_board ? bb3_sim_board->take_dib_fault_edge(bb3_sim_slot_index) : false;
}

// The largest current the I DAC code asked for at a current range switch with
// the output on, since the last DIAG:INFO:ADC?: the DAC has its new code before
// the switch to the 5 A range (channel.c set_hw_current_range)
static float range_switch_i_max;

void hw_set_current_range(uint8_t range) {
    if (range != hw.current_range && hw.output_enabled) {
        float i = global_vars.i_dac * ch_i_dac_full_scale(range) / CH_DAC_MAX;
        if (i > range_switch_i_max) {
            range_switch_i_max = i;
        }
    }
    hw.current_range = range;
}

// Both switches off (the output is off): read in the 5 A range, as channel.c
// converts the readings then (mon_range).
void hw_set_current_range_off(void) {
    hw.current_range = CH_CURRENT_RANGE_HIGH;
}

// the DAC ticks are done in update_model
void hw_write_i_dac_now(void) {
    global_vars.i_dac = dac_get_value(CH_RESOURCE_I);
}

void hw_set_ovp_enable(bool enable) {
    hw.ovp_enabled = enable;
}

void hw_set_remote_sense(bool enable) {
    hw.remote_sense = enable;
}

void hw_set_remote_programming(uint8_t rprog) {
    hw.rprog = rprog;
}

bool hw_is_cc_active(void) {
    return hw.cc;
}

bool hw_is_cv_active(void) {
    return hw.cv;
}

bool hw_is_power_good(void) {
    return sim_power_good;
}

bool hw_is_rsense_error(void) {
    return false;
}

bool hw_take_ovp_fault(void) {
    return false;
}

bool hw_is_test_ok(void) {
    return true;
}

// position of the time in the ADC readings, the integer part is the number of
// the readings taken by then
static double adc_position_at(uint64_t time_us) {
    return rate_start_seq + (double)(time_us - rate_start_us) * adc_rate / 1e6;
}

static uint32_t adc_seq_at(uint64_t time_us) {
    return rate_start_seq + (uint32_t)((double)(time_us - rate_start_us) * adc_rate / 1e6);
}

// Takes the ADC readings up to the time with the current output values.
static void take_adc_readings(uint64_t time_us) {
    uint32_t seq = adc_seq_at(time_us);
    if (seq - raw_write_seq > RAW_RING_SIZE) {
        // only the newest are kept anyway
        raw_write_seq = seq - RAW_RING_SIZE;
    }

    int32_t i_raw = (int32_t)(hw.i_out / ch_i_mon_full_scale(hw.current_range) * CH_MON_RAW_MAX);
    // the ADC saturates at the full scale (e.g. an external voltage above it)
    float u_out = fmaxf(-CH_U_MON_FULL_SCALE, fminf(hw.u_out, CH_U_MON_FULL_SCALE));
    int32_t u_raw = (int32_t)(u_out / CH_U_MON_FULL_SCALE * CH_MON_RAW_MAX);
    for (; raw_write_seq != seq; raw_write_seq++) {
        if (test_sine_hz > 0) {
            double t = ((double)rate_start_us + (double)(int32_t)(raw_write_seq - rate_start_seq) * 1e6 / adc_rate) / 1e6;
            double u = 10.0 + 5.0 * sin(2 * 3.141592653589793 * test_sine_hz * fmod(t, 1000.0 / test_sine_hz));
            u_raw = (int32_t)(u / CH_U_MON_FULL_SCALE * CH_MON_RAW_MAX);
        }
        raw_ring[raw_write_seq % RAW_RING_SIZE][0] = u_raw;
        raw_ring[raw_write_seq % RAW_RING_SIZE][1] = i_raw;
    }
}

// Average of the raw readings taken since the last call.
bool hw_read_mon(float *u_mon, float *i_mon) {
    uint32_t seq = raw_write_seq;
    if (seq == mon_read_seq) {
        return false;
    }
    if (seq - mon_read_seq > RAW_RING_SIZE) {
        mon_read_seq = seq - RAW_RING_SIZE;
    }

    double u_sum = 0;
    double i_sum = 0;
    uint32_t n = seq - mon_read_seq;
    for (uint32_t i = 0; i < n; i++) {
        u_sum += raw_ring[(mon_read_seq + i) % RAW_RING_SIZE][0];
        i_sum += raw_ring[(mon_read_seq + i) % RAW_RING_SIZE][1];
    }
    mon_read_seq = seq;

    *u_mon = (float)(u_sum / n / CH_MON_RAW_MAX);
    *i_mon = (float)(i_sum / n / CH_MON_RAW_MAX);
    return true;
}

uint32_t hw_mon_reading_rate(void) {
    return adc_nominal_rate;
}

static void update_model(void);

bool hw_mon_rate_switch_begin(uint32_t rate, uint32_t *reading) {
    if (!(ch_mon_exact_rate(rate) > 0)) {
        return false;
    }
    // the readings so far at the old rate, from the last DAC tick on at the
    // new one
    update_model();
    set_adc_rate(rate, last_update_us, raw_write_seq);
    *reading = raw_write_seq;
    return true;
}

void hw_mon_rate_switch_end(void) {
}

uint32_t hw_mon_readings_taken(void) {
    return raw_write_seq;
}

uint32_t hw_mon_oldest_reading(void) {
    return raw_write_seq - raw_kept;
}

bool hw_get_mon_reading(uint32_t reading, int32_t *u_raw, int32_t *i_raw) {
    if (raw_write_seq - reading - 1 >= raw_kept) {
        return false;
    }
    *u_raw = raw_ring[reading % RAW_RING_SIZE][0];
    *i_raw = raw_ring[reading % RAW_RING_SIZE][1];
    return true;
}

bool hw_read_temperature(float *temperature) {
    *temperature = sim_temperature;
    return true;
}

// from the library name, so each copy of the library has its own
void hw_get_unique_id(uint32_t id[3]) {
    bb3_sim_get_unique_id(library_name, id);
}

void hw_diag_adc_lines(diag_line_t line, void *ctx) {
    char buffer[48];
    snprintf(buffer, sizeof(buffer), "ADC_RATE=%lu SPS", (unsigned long)global_vars.measured_reading_rate);
    line(ctx, buffer);
    snprintf(buffer, sizeof(buffer), "RANGE_SWITCH_I_MAX=%g A", range_switch_i_max);
    line(ctx, buffer);
    range_switch_i_max = 0;
}

// the CPU load is not measured and there are no chips in the simulator
void hw_diag_cpu_lines(diag_line_t line, void *ctx) {
    line(ctx, "CPU=NOT_MEASURED");
}

void hw_diag_regs_lines(diag_line_t line, void *ctx) {
    line(ctx, "TMP126=SIMULATED");
    line(ctx, "IOEXP=SIMULATED");
}

////////////////////////////////////////////////////////////////////////////////
// EEPROM: kept in the file <library name>-eeprom.bin (dcp405plus-eeprom.bin)
// in the current directory (the BB3+ simulator directory), loaded when the
// first module context is created

static uint8_t eeprom_data[HW_EEPROM_SIZE];
static bool eeprom_loaded;
static bb3_sim_eeprom_t eeprom;

bool hw_eeprom_read(uint16_t address, void *data, uint16_t size) {
    return bb3_sim_eeprom_read(&eeprom, address, data, size);
}

bool hw_eeprom_write(uint16_t address, const void *data, uint16_t size) {
    return bb3_sim_eeprom_write(&eeprom, address, data, size);
}

////////////////////////////////////////////////////////////////////////////////
// Power stage model

// Output of the power stage for the DAC values. With the simulated mainboard
// (bb3_sim_board, BB3+ simulator) the board computes it, from the power stages
// of all the slots, the loads and the coupling relays; else from the load of
// this module.
static void update_power_stage(void) {
    float u_set = global_vars.u_dac * CH_U_DAC_FULL_SCALE / CH_DAC_MAX;
    float i_set = global_vars.i_dac * ch_i_dac_full_scale(hw.current_range) / CH_DAC_MAX;

    // remote programming: the switch of the value gives the loop the lower of
    // the DAC value and the input
    float rprog = sim_rprog_voltage / RPROG_FULL_SCALE;
    if (hw.rprog == CH_RPROG_VOLTAGE) {
        u_set = fminf(u_set, rprog * CH_U_DAC_FULL_SCALE);
    } else if (hw.rprog == CH_RPROG_CURRENT) {
        i_set = fminf(i_set, rprog * ch_i_dac_full_scale(hw.current_range));
    }

    if (bb3_sim_board) {
        bb3_sim_power_stage_t stage = { hw.output_enabled, u_set + u_offset, i_set, hw.dp_disabled ? 0.0f : DOWN_PROGRAMMER_I_MAX };
        bb3_sim_board->set_power_stage(bb3_sim_slot_index, &stage);
        bb3_sim_power_point_t point;
        bb3_sim_board->get_power_point(bb3_sim_slot_index, &point);
        hw.u_out = point.u;
        hw.i_out = point.i;
        hw.cc = point.cc;
        hw.cv = point.cv;
        return;
    }

    hw.u_out = 0;
    hw.i_out = 0;
    hw.cc = false;
    hw.cv = false;

    if (hw.output_enabled) {
        // i_set * INFINITY is INFINITY (NAN if i_set is 0), so an open circuit
        // is always CV
        if (u_set > i_set * hw.load_ohm) {
            // load wants more current than the limit
            hw.i_out = i_set;
            hw.u_out = i_set * hw.load_ohm;
            hw.cc = true;
        } else {
            hw.u_out = u_set;
            hw.i_out = hw.load_ohm > 0 ? u_set / hw.load_ohm : 0;
            hw.cv = true;
        }
    }
}

// The power stage output and, while the output is off, the voltage of the
// external source on the terminals (SIMUlator:EXTernal:VOLTage). The source
// is ideal and above the U DAC (0 with the output off), so the down
// programmer, while it is on, sinks its maximum from it (channel.c turns it
// off after a few seconds). While the output is on the source is not
// simulated.
static void update_output(void) {
    update_power_stage();
    if (!hw.output_enabled && sim_external_voltage > 0) {
        hw.u_out = sim_external_voltage;
        hw.i_out = hw.dp_disabled ? 0 : -DOWN_PROGRAMMER_I_MAX;
        hw.cc = false;
        hw.cv = false;
    }
}

////////////////////////////////////////////////////////////////////////////////
// SIMUlator commands, on the module they are an undefined header (scpi.c)

// The load, on the simulated mainboard if there is one (the load of the slot
// stays when the module restarts).
static void set_load(float ohm) {
    hw.load_ohm = ohm;
    if (bb3_sim_board) {
        bb3_sim_board->set_load(bb3_sim_slot_index, ohm);
    }
}

static float get_load(void) {
    return bb3_sim_board ? bb3_sim_board->get_load(bb3_sim_slot_index) : hw.load_ohm;
}

int scpi_cmd_simulatorLoad(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t resistance) {
    (void)channel;
    switch (resistance.special) {
    case BB3_SCPI_NUMBER_VALUE:
        if (resistance.value < LOAD_OHM_MIN || resistance.value > LOAD_OHM_MAX) {
            bb3_scpi_error_push(req, BB3_SCPI_ERROR_DATA_OUT_OF_RANGE);
            return BB3_SCPI_ERR;
        }
        set_load((float)resistance.value);
        break;
    case BB3_SCPI_NUMBER_MIN:
        set_load(LOAD_OHM_MIN);
        break;
    case BB3_SCPI_NUMBER_MAX:
        set_load(LOAD_OHM_MAX);
        break;
    case BB3_SCPI_NUMBER_DEF:
        set_load(LOAD_OHM_DEF);
        break;
    case BB3_SCPI_NUMBER_INF:
        set_load(INFINITY);
        break;
    default:
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return BB3_SCPI_ERR;
    }
    return BB3_SCPI_OK;
}

int scpi_cmd_simulatorLoadQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    (void)channel;
    float load = get_load();
    if (value) {
        if (value->special == BB3_SCPI_NUMBER_MIN) {
            load = LOAD_OHM_MIN;
        } else if (value->special == BB3_SCPI_NUMBER_MAX) {
            load = LOAD_OHM_MAX;
        } else if (value->special == BB3_SCPI_NUMBER_DEF) {
            load = LOAD_OHM_DEF;
        } else {
            bb3_scpi_error_push(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return BB3_SCPI_ERR;
        }
    }
    bb3_scpi_result_number(req, load);
    return BB3_SCPI_OK;
}

int scpi_cmd_simulatorTemperature(bb3_scpi_req_t *req, bb3_scpi_number_t temperature, const bb3_scpi_channel_list_t *sensor) {
    if (!bb3_scpi_check_channel(req, sensor, 0)) {
        return BB3_SCPI_ERR;
    }
    return bb3_scpi_get_number(req, &temperature, TEMPERATURE_MIN, TEMPERATURE_MAX, TEMPERATURE_DEF, 0, &sim_temperature) ? BB3_SCPI_OK : BB3_SCPI_ERR;
}

int scpi_cmd_simulatorTemperatureQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *sensor) {
    if (!bb3_scpi_check_channel(req, sensor, 0)) {
        return BB3_SCPI_ERR;
    }
    bb3_scpi_result_number(req, sim_temperature);
    return BB3_SCPI_OK;
}

// ch_tick reads it, as on the module
int scpi_cmd_simulatorPwrgood(bb3_scpi_req_t *req, uint8_t channel, bool state) {
    (void)req;
    (void)channel;
    sim_power_good = state;
    return BB3_SCPI_OK;
}

int scpi_cmd_simulatorPwrgoodQ(bb3_scpi_req_t *req, uint8_t channel) {
    (void)channel;
    bb3_scpi_result_bool(req, sim_power_good);
    return BB3_SCPI_OK;
}

int scpi_cmd_simulatorExternalVoltage(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t voltage) {
    (void)channel;
    if (!bb3_scpi_get_number(req, &voltage, EXTERNAL_VOLTAGE_MIN, EXTERNAL_VOLTAGE_MAX, EXTERNAL_VOLTAGE_DEF, 0, &sim_external_voltage)) {
        return BB3_SCPI_ERR;
    }
    update_output();
    return BB3_SCPI_OK;
}

int scpi_cmd_simulatorExternalVoltageQ(bb3_scpi_req_t *req, uint8_t channel) {
    (void)channel;
    bb3_scpi_result_number(req, sim_external_voltage);
    return BB3_SCPI_OK;
}

int scpi_cmd_simulatorVoltageProgramExternal(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t voltage) {
    (void)channel;
    if (!bb3_scpi_get_number(req, &voltage, RPROG_VOLTAGE_MIN, RPROG_VOLTAGE_MAX, RPROG_VOLTAGE_DEF, 0, &sim_rprog_voltage)) {
        return BB3_SCPI_ERR;
    }
    update_output();
    return BB3_SCPI_OK;
}

int scpi_cmd_simulatorVoltageProgramExternalQ(bb3_scpi_req_t *req, uint8_t channel) {
    (void)channel;
    bb3_scpi_result_number(req, sim_rprog_voltage);
    return BB3_SCPI_OK;
}

// Advances the DAC output (ramps, waveforms) by the DAC ticks that should have
// happened since the last update, the output of the power stage follows each
// tick and the ADC readings are taken with it.
static void update_model(void) {
    uint64_t now_us = bb3_sim_time_us();

    uint64_t elapsed_us = now_us - last_update_us;
    // don't spin for too long if BB3+ didn't talk to us for a while
    if (elapsed_us > 10000000U) {
        last_update_us = now_us - 10000000U;
        elapsed_us = 10000000U;
    }
    uint32_t ticks = (uint32_t)(elapsed_us / DAC_TICK_PERIOD_US);

    for (uint32_t i = 0; i < ticks; i++) {
        dac_compute_values(&global_vars.u_dac, &global_vars.i_dac);
        update_output();
        last_update_us += DAC_TICK_PERIOD_US;
        take_adc_readings(last_update_us);
    }

    // the output enable, current range, ... change between the ticks
    update_output();

    global_vars.measured_reading_rate = adc_nominal_rate;
}

////////////////////////////////////////////////////////////////////////////////
// Module library

typedef struct {
    // the frame to be sent in the next exchange, built in the previous one,
    // and the frame limit (<NAME>_FRAME_LIMIT)
    bb3_sim_exchange_t exchange;

    // state of the link with BB3+ (protocol.c, bb3-module.h)
    bb3_link_t link;
    uint8_t field_versions[MODULE_NUM_FIELDS];
    bb3_stream_link_state_t stream_states[DCP405_NUM_STREAMS];
} module_context_t;

static void *create_module_context(void) {
    module_context_t *module_context = (module_context_t *)calloc(1, sizeof(module_context_t));
    if (module_context) {
        bb3_link_init(&module_context->link, module_context->field_versions, MODULE_NUM_FIELDS, module_context->stream_states, DCP405_NUM_STREAMS);
        bb3_sim_get_library_name(library_name, sizeof(library_name));
        adc_ppm = bb3_sim_get_env_number(library_name, "_ADC_PPM");
        test_sine_hz = bb3_sim_get_env_number(library_name, "_TEST_SINE_HZ");
        u_offset = (float)bb3_sim_get_env_number(library_name, "_U_OFFSET");
        double frame_limit = bb3_sim_get_env_number(library_name, "_FRAME_LIMIT");
        module_context->exchange.frame_limit = frame_limit > 0 && frame_limit < BB3_SIM_FRAME_SIZE ? (uint32_t)frame_limit : 0;
        double kept = bb3_sim_get_env_number(library_name, "_RAW_KEPT");
        raw_kept = kept >= 64 && kept < RAW_RING_SIZE ? (uint32_t)kept : RAW_RING_SIZE;
        if (adc_ppm != 0 || test_sine_hz != 0 || frame_limit != 0) {
            printf("%s: ADC clock error %g ppm, test sine %g Hz, frame limit %g\n", library_name, adc_ppm, test_sine_hz, frame_limit);
        }

        if (!eeprom_loaded) {
            eeprom_loaded = true;
            bb3_sim_eeprom_init(&eeprom, eeprom_data, sizeof(eeprom_data), library_name);
        }

        uint64_t now_us = bb3_sim_time_us();
        start_us = now_us;
        last_update_us = now_us;
        set_adc_rate(CH_MON_READING_RATE_DEFAULT, now_us, 0);
        raw_write_seq = 0;
        mon_read_seq = 0;
        memset(&global_vars, 0, sizeof(global_vars));
        memset(&hw, 0, sizeof(hw));
        hw.load_ohm = LOAD_OHM_DEF;
        protocol_init();
        ch_init();
    }
    return module_context;
}

static void destroy_module_context(void *module_context) {
    free(module_context);
}

static int transmit(void *module_context_, uint8_t *in_data, uint8_t *out_data, int data_length) {
    module_context_t *module_context = (module_context_t *)module_context_;

    // out_data gets the frame built in the previous exchange, the runtime the
    // received frame
    if (!bb3_sim_receive(&module_context->exchange, &module_context->link, in_data, out_data, data_length)) {
        return -1;
    }

    // main loop of the firmware (dcp405_tick)
    update_model();
    ch_tick();
    bb3_scpi_poll();
    update_model();

    // the frame for the next exchange, the rest of the frame after the fields
    // is zero filled (BB3_FIELD_TAG_NONE), same as in spi.c
    bb3_sim_build(&module_context->exchange, &module_context->link, data_length);

    return 0;
}

// Sync pulse: the ADC readings taken by now are before it.
static void sync_pulse(void *module_context) {
    (void)module_context;
    update_model();
    uint64_t now_us = bb3_sim_time_us();
    double position = adc_position_at(now_us);
    bb3_streams_on_sync_pulse(adc_seq_at(now_us), (float)(position - floor(position)));
    // the sync actions: *TRG starts the execution at the pulse
    bb3_on_sync_pulse();
}

static bb3_module_library_t module_library = {
    MODULE_TYPE,
    "DCP405+ Sim",
    create_module_context,
    destroy_module_context,
    transmit,
    sync_pulse
};

BB3_DLLEXPORT bb3_module_library_t *bb3_get_module_library() {
    return &module_library;
}
