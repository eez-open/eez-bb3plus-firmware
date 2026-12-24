/*
 * EEZ BB3+ Demo PSU module
 *
 * MIT License
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

/*
    The simulated hardware of the Demo PSU, and the module as a shared library
    for the BB3+ simulator. Everything that a real board does differently is in
    this file. It has four parts:

      - the hw_... functions of hw.h
      - a model of a power stage with a resistive load
      - the SIMUlator commands, which only the simulator has
      - the bb3_module_library_t, which replaces the SPI link and main()
*/

#include <string.h>

#include "../module.h"
#include "../hw.h"

// the helpers for the simulator libraries: the time, the module instance, the
// frame exchange
#include <bb3-module-sim.h>

#define READING_PERIOD_US (1000000.0 / READINGS_PER_SECOND)

// The temperature of the power stage follows the power with this delay
#define THERMAL_RESISTANCE 0.6f   // degrees per watt
#define THERMAL_TIME_CONSTANT 10.0f // seconds

// At this many readings the simulated pins count up
#define DIN_PERIOD_READINGS 1000U

// SIMUlator:TEMPerature:AMBient
static float ambient_temperature = 25.0f;

static struct {
    uint64_t start_us;

    // what the firmware set
    bool output_on;
    float u_set;
    float i_set;

    // the power stage
    float u_out;
    float i_out;
    bool cc;
    float temperature;

    // the ADC: the number of the readings taken
    uint32_t readings;
} sim;

////////////////////////////////////////////////////////////////////////////////
// Time

uint32_t hw_tick_ms(void) {
    return (uint32_t)((bb3_sim_time_us() - sim.start_us) / 1000U);
}

////////////////////////////////////////////////////////////////////////////////
// hw.h

void hw_set_output(bool enable) {
    sim.output_on = enable;
}

void hw_set_levels(float u, float i) {
    sim.u_set = u;
    sim.i_set = i;
}

bool hw_is_cc(void) {
    return sim.cc;
}

float hw_read_temperature(void) {
    return sim.temperature;
}

// from the instance name, so the module in each slot has its own
void hw_get_unique_id(uint32_t id[3]) {
    bb3_sim_get_unique_id(id);
}

// The first four pins count up, so the pins look alive on a graph.
uint8_t hw_read_din(void) {
    return (uint8_t)((sim.readings / DIN_PERIOD_READINGS) & 0x0F);
}

////////////////////////////////////////////////////////////////////////////////
// The model of the power stage

static void update_power_stage(void) {
    float load = module_fields.load_r;

    if (!sim.output_on) {
        sim.u_out = 0;
        sim.i_out = 0;
        sim.cc = false;
    } else if (sim.u_set / load > sim.i_set) {
        // the load wants more current than the limit, so the voltage falls
        sim.i_out = sim.i_set;
        sim.u_out = sim.i_set * load;
        sim.cc = true;
    } else {
        sim.u_out = sim.u_set;
        sim.i_out = sim.u_set / load;
        sim.cc = false;
    }

    float target = ambient_temperature + THERMAL_RESISTANCE * sim.u_out * sim.i_out;
    sim.temperature += (target - sim.temperature) / (THERMAL_TIME_CONSTANT * READINGS_PER_SECOND);
}

static void take_reading(void) {
    int32_t u_raw = (int32_t)(sim.u_out / U_FULL_SCALE * RAW_MAX);
    int32_t i_raw = (int32_t)(sim.i_out / I_FULL_SCALE * RAW_MAX);
    streams_on_reading(u_raw, i_raw, hw_read_din());
    sim.readings++;
}

// On a real board the timer and the ADC run on their own. Here the time since
// the last call is made up: one output tick and one reading for each period.
static void update_hardware(void) {
    uint64_t elapsed_us = bb3_sim_time_us() - sim.start_us;
    uint32_t readings = (uint32_t)((double)elapsed_us / READING_PERIOD_US);

    while (sim.readings != readings) {
        output_tick();
        update_power_stage();
        take_reading();
    }
}

////////////////////////////////////////////////////////////////////////////////
// The SIMUlator commands. The project has one command list for the simulator
// and a board, so a board needs these handlers too: there they answer as for an
// unknown command (see "Moving to real hardware" in README.md). They also show
// the addressing kinds, see "Addressing" in docs/module_firmware.md.

// Auto addressing: no channel list and no # suffix, so this is for the selected
// channel (INSTrument CH1, then SIMUlator:LOAD 10)
bb3_scpi_result_t scpi_cmd_simulatorLoad(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    if (channel != CHANNEL_POWER) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    // writing a field is enough, the runtime sends the change to BB3+
    return bb3_scpi_get_number(req, &value, &module_fields.load_r, LOAD_MIN, LOAD_MAX, LOAD_DEF, 0) ? BB3_SCPI_RESULT_OK : BB3_SCPI_RESULT_ERROR;
}

bb3_scpi_result_t scpi_cmd_simulatorLoadQ(bb3_scpi_req_t *req, uint8_t channel) {
    if (channel != CHANNEL_POWER) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    return bb3_scpi_result_number(req, module_fields.load_r);
}

// Module addressing: this is about the whole module, so there is no channel
bb3_scpi_result_t scpi_cmd_simulatorTemperatureAmbient(bb3_scpi_req_t *req, bb3_scpi_number_t value) {
    ambient_temperature = (float)value.value;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_simulatorTemperatureAmbientQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_number(req, ambient_temperature);
}

// Slot suffix addressing: SIMUlator1:READings? is for the module in slot 1
bb3_scpi_result_t scpi_cmd_simulatorReadingsQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_int32(req, (int32_t)bb3_readings_taken());
}

////////////////////////////////////////////////////////////////////////////////
// The module library

// The link with BB3+ (bb3-module.h), and the frame for the next exchange,
// built in the previous one.
static struct {
    bb3_sim_exchange_t exchange;
    bb3_link_t link;
    uint8_t field_versions[MODULE_NUM_FIELDS];
    bb3_stream_link_state_t stream_states[NUM_STREAMS];
} sim_link;

// The module in the slot slot_index. The library is one module: for the same
// module in another slot the simulator loads a copy of it.
static bool init(const bb3_sim_board_t *board, int slot_index) {
    bb3_sim_instance_init("demo-psu", board, slot_index);

    memset(&sim, 0, sizeof(sim));
    sim.start_us = bb3_sim_time_us();
    sim.temperature = ambient_temperature;

    memset(&sim_link, 0, sizeof(sim_link));
    bb3_link_init(&sim_link.link, sim_link.field_versions, MODULE_NUM_FIELDS, sim_link.stream_states, NUM_STREAMS);

    return module_init();
}

// One exchange of frames. As on the SPI link, the frame that goes out was built
// before the frame that comes in was seen, so a reply comes one exchange later.
static int transmit(const uint8_t *in_data, uint8_t *out_data, int data_length) {
    if (!bb3_sim_receive(&sim_link.exchange, &sim_link.link, in_data, out_data, data_length)) {
        return -1;
    }

    // the main loop of the firmware
    update_hardware();
    module_tick();

    bb3_sim_build(&sim_link.exchange, &sim_link.link, data_length);
    return 0;
}

uint32_t hw_sync_position(float *fraction) {
    double position = (double)(bb3_sim_time_us() - sim.start_us) / READING_PERIOD_US;
    uint32_t reading = (uint32_t)position;
    *fraction = (float)(position - reading);
    return reading;
}

// There is no sync line in the simulator, BB3+ calls this instead. It is like an
// interrupt: it can come at any moment, so it only records the pulse.
static void sync_pulse(void) {
    // sample streams and sync actions (OUTPut and *TRG)
    bb3_sync_on_pulse();
}

// The front: a plain mask with the name of the module and a LED that lights while
// the output is on
static const bb3_sim_led_t leds[] = {
    { "Output", 8.9f, 26.5f, 2.9f, 1, { 0x20E040 } }
};

static void get_leds(uint8_t *states) {
    states[0] = sim.output_on;
}

static const bb3_sim_front_t front = {
    .width = 1,
    .leds = leds,
    .num_leds = 1,
    .get_leds = get_leds
};

static bb3_module_library_t module_library = {
    .module_type = MODULE_INFO_TYPE,
    .name = "Demo PSU",
    .init = init,
    .transmit = transmit,
    .sync_pulse = sync_pulse,
    .front = &front
};

BB3_DLLEXPORT bb3_module_library_t *bb3_get_module_library() {
    return &module_library;
}
