/*
 * EEZ BB3+ module interface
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

// A module built as a dynamic library for the BB3+ simulator, module-<name>.dll
// (.so, .dylib), see "Running in the simulator" in docs/module_firmware.md.
// BB3+ gets it with bb3_get_module_library. Only for the simulator: the
// library includes this file through bb3-module-sim.h, and BB3+ includes it
// to load the library.

#ifndef BB3_MODULE_LIBRARY_H
#define BB3_MODULE_LIBRARY_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define BB3_DLLEXPORT EMSCRIPTEN_KEEPALIVE
#elif _WIN32
#define BB3_DLLEXPORT __declspec(dllexport)
#else
#define BB3_DLLEXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

////////////////////////////////////////////////////////////////////////////////
// The simulated mainboard of the BB3+ simulator: the power outputs of the
// slots, connected by the coupling relays, and the ~DIB_FAULT line shared by
// all the slots. BB3+ gives it to init. A power module then lets the board
// compute the voltage and current of its power stage, so the outputs of
// coupled modules work together.

// A power stage as the board sees it: it regulates the voltage at u_set
// (CV) up to the current i_set (CC), with a small output resistance; it sinks
// current only with its down programmer, up to i_sink_max. With the output
// off it doesn't source current: the down programmer still sinks (towards
// u_set, up to i_sink_max), and a reverse diode conducts a negative voltage.
typedef struct {
    bool output_enabled;
    float u_set;      // V
    float i_set;      // A
    float i_sink_max; // A, 0 without the down programmer
    // The voltage is regulated and measured on the load, after the lead resistance.
    bool remote_sense;
    // F, the capacitor on the output, 0 for none. It gives the load a current above i_set
    // for a short time. i_set limits its charging current too: the power stage measures
    // its current before the capacitor.
    float output_capacitance;
} bb3_sim_power_stage_t;

// The operating point of a power stage.
typedef struct {
    float u; // V, power stage output (In+ - In-), on the load with remote_sense
    float i; // A, of the power stage: into the load and the output capacitor, negative while sinking
    bool cc; // limited by i_set
    bool cv; // regulates the voltage at u_set
    // V, bb3_sim_power_stage_t::u_set the point is computed for. With coupled modules it
    // can be older than the last one set.
    float u_set;
} bb3_sim_power_point_t;

typedef struct {
    // The power stage of the slot changed (call it whenever the DAC values or
    // the output enable change; an equal stage costs nothing).
    void (*set_power_stage)(int slot_index, const bb3_sim_power_stage_t *stage);

    // The operating point of the slot's power stage, for the power stages of
    // all the slots, the loads and the coupling relays. The loads change in time
    // (a capacitor is charged, a motor starts), up to time_us: the time of
    // bb3_sim_time_us, never less than in the last call. A module that simulates its
    // output in steps calls it for every step.
    void (*get_power_point)(int slot_index, uint64_t time_us, bb3_sim_power_point_t *point);

    // Connects a resistor to the terminals of the slot (Out+ to Out-), in place of
    // the load that is there: ohm, 0 for a short circuit, INFINITY for an open
    // circuit. It is 10 ohm at the start. The user selects the other loads in the
    // simulator, then get_load returns NAN.
    void (*set_load)(int slot_index, float ohm);
    float (*get_load)(int slot_index);

    // ~DIB_FAULT: the slot pulls the line low (true) or releases it (false).
    void (*set_dib_fault)(int slot_index, bool pull_low);

    // True while the line is low (some slot or the test pulls it).
    bool (*is_dib_fault_low)(void);

    // True if the line went low since the last call for the slot: the edge
    // interrupt of the module. Also for a pull by the slot itself, and also
    // if the line was released again in between.
    bool (*take_dib_fault_edge)(int slot_index);
} bb3_sim_board_t;

////////////////////////////////////////////////////////////////////////////////
// The front of the module on the front panel of the simulator: the picture of its
// front mask and its LEDs.
//
// A mask is 111.5 mm high and has one or two places of 17.75 mm on the front
// panel. The picture has 800 pixels for 108 mm (the pixels of the display): 131 x
// 826, or 263 x 826 for two places. The places of the LEDs are in mm from the left
// top corner of the mask.

#define BB3_SIM_MAX_LEDS 8
#define BB3_SIM_LED_MAX_COLORS 3

typedef struct {
    const char *name; // e.g. "CC", for the tooltip
    // the center and the diameter, mm
    float x;
    float y;
    float size;
    // the colors it can light in, 0xRRGGBB
    uint8_t num_colors;
    uint32_t colors[BB3_SIM_LED_MAX_COLORS];
} bb3_sim_led_t;

typedef struct {
    // places: 1 or 2 (as DCP405+, it covers the place beside the slot)
    uint8_t width;

    // the picture, a QOI file (https://qoiformat.org; bb3_embed_file in
    // interface/cmake/embed-file.cmake makes the array of it); NULL for a plain
    // mask with the name of the module
    const uint8_t *mask;
    uint32_t mask_size;

    const bb3_sim_led_t *leds;
    uint8_t num_leds;

    // The states of the LEDs, called after transmit: states[i] is 0 if the LED i
    // is off, n if it lights in its color n - 1. All are 0 before the call. NULL
    // if there are no LEDs.
    void (*get_leds)(uint8_t *states);
} bb3_sim_front_t;

////////////////////////////////////////////////////////////////////////////////
// The module library

typedef struct {
    // The module type of the metadata (MODULE_INFO_TYPE of module_fields.h),
    // which the simulator stores for the slot (slot_types.txt), and the name
    // in the module choice of its front panel. The simulator treats libraries
    // of the same type as copies of one module.
    uint16_t module_type;
    const char *name;

    // Starts the module for the slot slot_index (0 is slot 1). Returns false
    // if it fails. A library is one module (its state is in its globals): for
    // the same module in another slot BB3+ loads a copy of the library. board
    // is the simulated mainboard, for bb3_sim_instance_init (it is NULL in the web
    // simulator, where bb3_sim_instance_init gets the board in another way).
    bool (*init)(const bb3_sim_board_t *board, int slot_index);

    // One frame exchange, data_length bytes each way: in_data is the frame
    // from BB3+, out_data gets the frame the module built in the previous
    // exchange (as over SPI, see bb3_sim_receive). Returns 0, or -1 if
    // data_length is not valid.
    int (*transmit)(const uint8_t *in_data, uint8_t *out_data, int data_length);

    // The sync pulse (rising edge), as there is no sync line in the simulator.
    // NULL if the module doesn't need it.
    void (*sync_pulse)(void);

    // The front of the module, NULL for a plain mask with the name.
    const bb3_sim_front_t *front;
} bb3_module_library_t;

BB3_DLLEXPORT bb3_module_library_t *bb3_get_module_library(void);

#ifdef __cplusplus
}
#endif

#endif // BB3_MODULE_LIBRARY_H
