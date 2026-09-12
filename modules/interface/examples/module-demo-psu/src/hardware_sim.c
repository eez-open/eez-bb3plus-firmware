/*
    The simulated hardware of the Demo PSU, and the module as a shared library
    for the BB3+ simulator. Everything that a real board does differently is in
    this file. It has three parts:

      - the hw_... functions of hardware.h
      - a model of a power stage with a resistive load
      - the BB3_ModuleLibrary, which replaces the SPI link and main()
*/

#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#include "module.h"

// The type of the module in the simulator, see "Running in the simulator" in
// docs/module_firmware.md
#define MODULE_TYPE 9998

#define MAX_FRAME_SIZE 4096

// The readings kept for the raw streams: 1.6 seconds. It is a power of 2, so
// the readings stay in order when their number wraps around.
#define READINGS_KEPT 16384U

#define READING_PERIOD_US (1000000.0 / READINGS_PER_SECOND)

// The temperature of the power stage follows the power with this delay
#define THERMAL_RESISTANCE 0.6f   // degrees per watt
#define THERMAL_TIME_CONSTANT 10.0f // seconds

// At this many readings the simulated pins count up
#define DIN_PERIOD_READINGS 1000U

float sim_ambient_temperature = 25.0f;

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

    // the ADC
    uint32_t readings;
    int32_t raw[READINGS_KEPT][3];

    // the frame for the next exchange, built in the previous one
    uint8_t tx_frame[MAX_FRAME_SIZE];
} sim;

////////////////////////////////////////////////////////////////////////////////
// Time

static uint64_t get_time_us(void) {
#ifdef _WIN32
    LARGE_INTEGER frequency, counter;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return (uint64_t)(counter.QuadPart * 1000000LL / frequency.QuadPart);
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000U + (uint64_t)ts.tv_nsec / 1000U;
#endif
}

uint32_t hw_tick_ms(void) {
    return (uint32_t)((get_time_us() - sim.start_us) / 1000U);
}

////////////////////////////////////////////////////////////////////////////////
// hardware.h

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

// The first four pins count up, so the pins look alive on a graph.
uint8_t hw_read_din(void) {
    return (uint8_t)((sim.readings / DIN_PERIOD_READINGS) & 0x0F);
}

uint32_t hw_readings_taken(void) {
    return sim.readings;
}

uint32_t hw_oldest_reading(void) {
    return sim.readings - READINGS_KEPT;
}

bool hw_get_reading(uint8_t channel, uint32_t seq, int32_t *raw) {
    if (sim.readings - seq - 1 >= READINGS_KEPT) {
        return false;
    }
    *raw = sim.raw[seq % READINGS_KEPT][channel];
    return true;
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

    float target = sim_ambient_temperature + THERMAL_RESISTANCE * sim.u_out * sim.i_out;
    sim.temperature += (target - sim.temperature) / (THERMAL_TIME_CONSTANT * READINGS_PER_SECOND);
}

static void take_reading(void) {
    int32_t *raw = sim.raw[sim.readings % READINGS_KEPT];
    raw[READING_U] = (int32_t)(sim.u_out / U_FULL_SCALE * RAW_MAX);
    raw[READING_I] = (int32_t)(sim.i_out / I_FULL_SCALE * RAW_MAX);
    raw[READING_DIN] = hw_read_din();
    sim.readings++;
}

// On a real board the timer and the ADC run on their own. Here the time since
// the last call is made up: one output tick and one reading for each period.
static void update_hardware(void) {
    uint64_t elapsed_us = get_time_us() - sim.start_us;
    uint32_t readings = (uint32_t)((double)elapsed_us / READING_PERIOD_US);

    while (sim.readings != readings) {
        output_tick();
        update_power_stage();
        take_reading();
    }
}

////////////////////////////////////////////////////////////////////////////////
// The module library

static void *create_module_context(void) {
    memset(&sim, 0, sizeof(sim));
    sim.start_us = get_time_us();
    sim.temperature = sim_ambient_temperature;

    module_init();

    return &sim;
}

static void destroy_module_context(void *context) {
    (void)context;
}

// One exchange of frames. As on the SPI link, the frame that goes out was built
// before the frame that comes in was seen, so a reply comes one exchange later.
static int transmit(void *context, uint8_t *in_data, uint8_t *out_data, int data_length) {
    (void)context;

    if (data_length <= 0 || data_length > MAX_FRAME_SIZE) {
        return -1;
    }

    memcpy(out_data, sim.tx_frame, (size_t)data_length);

    bb3_on_frame_received(&module_link, in_data, (uint32_t)data_length);

    // the main loop of the firmware
    update_hardware();
    module_tick();

    memset(sim.tx_frame, 0, (size_t)data_length); // the unused part has to be zero
    bb3_build_frame(&module_link, sim.tx_frame, (uint32_t)data_length);

    return 0;
}

// There is no sync line in the simulator, BB3+ calls this instead. It is like an
// interrupt: it can come at any moment, so it only records the pulse.
static void sync_pulse(void *context) {
    (void)context;

    double position = (double)(get_time_us() - sim.start_us) / READING_PERIOD_US;
    uint32_t reading = (uint32_t)position;
    bb3_streams_on_sync_pulse(reading, (float)(position - reading));

    ch_on_sync_pulse();
    trigger_on_sync_pulse();
}

static BB3_ModuleLibrary module_library = {
    .module_type = MODULE_TYPE,
    .name = "Demo PSU",
    .create_module_context = create_module_context,
    .destroy_module_context = destroy_module_context,
    .transmit = transmit,
    .sync_pulse = sync_pulse
};

BB3_DLLEXPORT BB3_ModuleLibrary *BB3_get_module_library() {
    return &module_library;
}
