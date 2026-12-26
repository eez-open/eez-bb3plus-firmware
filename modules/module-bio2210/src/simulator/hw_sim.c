/*
 * EEZ DIB BIO2210 firmware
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

/*
BIO2210 firmware as a dynamic library for the BB3+ simulator.

The logic of the STM32 firmware is the same (everything in src/ except src/hw/),
this file provides the hardware functions of hw.h and glues the module to the
module library interface (bb3-module-library.h). The I/O expander and the EEPROM
are simulated at their I2C registers, so ioexp.c and eeprom.c, with the checks of
these devices, run as on the board.

Each transmit() is one SPI frame exchange. As on the real SPI link, the frame
sent to BB3+ was built before the frame from BB3+ was received (the response
to a frame is in the next exchange), BB3+ relies on it, e.g. it ignores the
response to the assets request frame.
*/

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../module.h"
#include "../hw.h"
#include "../ain.h"
#include "../din.h"
#include "../eeprom.h"
#include "../funcgen.h"
#include "../ioexp.h"
#include "../readings.h"
#include "../streams.h"

// the helpers for the simulator libraries: the time, the module instance, the
// frame exchange, the EEPROM file
#include <bb3-module-sim.h>

// the picture of the front mask, made of front_mask.qoi by the build (CMakeLists.txt)
#include "front_mask_qoi.h"

////////////////////////////////////////////////////////////////////////////////
// Test settings
//
// Environment variables, for the tests (bb3_sim_get_env_number): NAME is
// BIO2210 for the module in any slot, BIO2210_SLOT<n> for the module in slot n
// only (e.g. BIO2210_SLOT3_NO_CLOCK). The default is 0 - off.
//   <NAME>_TEST_SINE_HZ     AIN1 measures 10 V + 5 V sine of this frequency, the
//                           same signal as the test sine of the DCP405+ and
//                           MIO168+ simulators (the phase is from the PC clock)
//   <NAME>_TEST_DIN_HZ      DIN is a binary counter incremented at this frequency
//                           instead of the DOUT loopback
//   <NAME>_FRAME_LIMIT      at most this many bytes of each frame are used (a
//                           slower link than the real one)
// Hardware that doesn't work:
//   <NAME>_IOEXP_FAULT      1 no answer, 2 another device, 3 a bit of the register
//                           with the switches always reads 0
//   <NAME>_IOEXP_OPEN_PINS  the switch pins without a connection, bit 0 - SW1
//   <NAME>_IOEXP_LATE_MS    the I/O expander doesn't answer for so long after the
//                           start
//   <NAME>_EEPROM_FAULT     1 no answer, 2 it doesn't write
//   <NAME>_SDA_LOW          1 SDA is held low
//   <NAME>_NO_CLOCK         1 no 10 MHz clock of BB3+
//   <NAME>_CLAMP            an over-voltage on this digital input, 1 to 8
//   <NAME>_CLAMP_SWITCH     it is there only while this low-side switch, 1 to 7, is on
//   <NAME>_CRASH            1 the last reset was a crash of the firmware

static struct {
    double test_sine_hz;
    double test_din_hz;
    int ioexp_fault;
    uint8_t ioexp_open_pins;
    double ioexp_late_ms;
    int eeprom_fault;
    bool sda_low;
    bool no_clock;
    int clamp;
    int clamp_switch;
    bool crash;
} settings;

////////////////////////////////////////////////////////////////////////////////
// The state is in global variables, so one library is one BIO2210. For a second
// one the simulator loads a copy of the library, which gets another slot and so
// its own EEPROM file.

static uint64_t start_us;

// seconds since the start
static double get_time(void) {
    return (double)(bb3_sim_time_us() - start_us) / 1e6;
}

uint32_t hw_tick_ms(void) {
    return (uint32_t)(bb3_sim_time_us() / 1000U);
}

static uint64_t get_cycles(double t) {
    return (uint64_t)(t * HW_CLOCK);
}

uint64_t hw_get_cycles(void) {
    return (bb3_sim_time_us() - start_us) * (HW_CLOCK / 1000000U);
}

void hw_get_unique_id(uint32_t id[3]) {
    bb3_sim_get_unique_id(id);
}

// the frame exchanges, there is one pass of the main loop for each
static struct {
    uint64_t period_start_us;
    uint64_t last_us;
    uint32_t count;
    uint32_t longest_us;
    uint32_t per_second;
    uint32_t last_longest_us;
} loop;

static void count_loop(void) {
    uint64_t now_us = bb3_sim_time_us();
    uint32_t us = (uint32_t)(now_us - loop.last_us);
    loop.last_us = now_us;
    loop.count++;
    if (us > loop.longest_us) {
        loop.longest_us = us;
    }
    if (now_us - loop.period_start_us >= 1000000U) {
        loop.per_second = (uint32_t)((uint64_t)loop.count * 1000000U / (now_us - loop.period_start_us));
        loop.last_longest_us = loop.longest_us;
        loop.period_start_us = now_us;
        loop.count = 0;
        loop.longest_us = 0;
    }
}

void hw_get_diag(hw_diag_t *diag) {
    memset(diag, 0, sizeof(*diag));
    diag->external_clock = !settings.no_clock;
    if (settings.crash) {
        diag->reset = HW_RESET_HARD_FAULT;
        diag->pc = 0x08001234;
        diag->lr = 0x08005678;
        diag->fault = 0x00008200;
    }
    diag->clamp_is_input = true;
    diag->clamp_is_high = !hw_is_clamped();
    diag->vdda = 2.495f;
    diag->temperature = 34.0f;
    diag->loops_per_second = loop.per_second;
    diag->longest_loop_us = loop.last_longest_us;
}

////////////////////////////////////////////////////////////////////////////////
// The I2C bus: the I/O expander, the EEPROM, and a device of the user at the
// address 0x48 for the tests, with 256 registers. The first byte written is the
// number of the register, it goes to the next one after each byte.

#define USER_DEVICE_ADDRESS 0x48
static uint8_t user_registers[256];
static uint8_t user_register;

// FXL6408: its registers, with the values after a reset
#define FXL6408_ID 0x01
#define FXL6408_DIRECTION 0x03
#define FXL6408_OUTPUT 0x05
#define FXL6408_HIGH_Z 0x07
#define FXL6408_DEFAULT_INPUT 0x09
#define FXL6408_PULL_ENABLE 0x0B
#define FXL6408_PULL_SELECT 0x0D
#define FXL6408_INPUT 0x0F
#define FXL6408_INTERRUPT_MASK 0x11
#define FXL6408_INTERRUPT_STATUS 0x13
static uint8_t fxl6408[0x14];

static void reset_fxl6408(void) {
    memset(fxl6408, 0, sizeof(fxl6408));
    // the reset flag is set until the register is read
    fxl6408[FXL6408_ID] = 0xA2;
    fxl6408[FXL6408_HIGH_Z] = 0xFF;
    fxl6408[FXL6408_PULL_ENABLE] = 0xFF;
}

// the pins the expander drives, and their levels
static uint8_t get_fxl6408_driven(void) {
    return fxl6408[FXL6408_DIRECTION] & ~fxl6408[FXL6408_HIGH_Z];
}

static uint8_t read_fxl6408(uint8_t reg) {
    if (reg >= sizeof(fxl6408) || !(reg & 1)) {
        return 0;
    }
    uint8_t value = fxl6408[reg];
    if (reg == FXL6408_ID) {
        fxl6408[reg] = settings.ioexp_fault == 2 ? 0x40 : 0xA0;
    } else if (reg == FXL6408_OUTPUT && settings.ioexp_fault == 3) {
        value &= ~4;
    } else if (reg == FXL6408_INPUT) {
        // the inputs of the ULN2003 are low against the pull-ups of the expander,
        // a pin without a connection goes up with them
        uint8_t pulled_up = fxl6408[FXL6408_PULL_ENABLE] & fxl6408[FXL6408_PULL_SELECT] & settings.ioexp_open_pins;
        uint8_t driven = get_fxl6408_driven();
        value = (uint8_t)((fxl6408[FXL6408_OUTPUT] & driven) | (pulled_up & ~driven));
    }
    return value;
}

static void write_fxl6408(uint8_t reg, uint8_t value) {
    if (reg < sizeof(fxl6408) && reg & 1 && reg != FXL6408_ID && reg != FXL6408_INPUT && reg != FXL6408_INTERRUPT_STATUS) {
        fxl6408[reg] = value;
    }
}

// The switches that are on, bit 0 - SW1, and +VIO: 3.3 V with the pin 7 low
static uint8_t get_switches(void) {
    return fxl6408[FXL6408_OUTPUT] & get_fxl6408_driven() & 0x7F & ~settings.ioexp_open_pins;
}

static double get_vio(void) {
    return get_fxl6408_driven() & ~fxl6408[FXL6408_OUTPUT] & 0x80 ? 3.3 : 1.8;
}

// The EEPROM (bb3-module-sim.h): in a file, so the calibration survives
// restarts. Loaded in init.
static uint8_t eeprom_data[EEPROM_SIZE];
static bb3_sim_eeprom_t eeprom;
static uint16_t eeprom_address;

static hw_i2c_result_t transfer_ioexp(const uint8_t *tx, uint16_t tx_size, uint8_t *rx, uint16_t rx_size) {
    if (settings.ioexp_fault == 1 || get_time() * 1000.0 < settings.ioexp_late_ms) {
        return HW_I2C_NO_ANSWER;
    }
    static uint8_t reg;
    if (tx_size > 0) {
        reg = tx[0];
        for (uint16_t i = 1; i < tx_size; i++) {
            write_fxl6408(reg, tx[i]);
        }
    }
    for (uint16_t i = 0; i < rx_size; i++) {
        rx[i] = read_fxl6408(reg);
    }
    return HW_I2C_OK;
}

static hw_i2c_result_t transfer_eeprom(const uint8_t *tx, uint16_t tx_size, uint8_t *rx, uint16_t rx_size) {
    if (settings.eeprom_fault == 1) {
        return HW_I2C_NO_ANSWER;
    }
    if (tx_size >= 2) {
        eeprom_address = (uint16_t)(tx[0] << 8 | tx[1]) % EEPROM_SIZE;
        if (tx_size > 2 && settings.eeprom_fault != 2) {
            // a write stays in its page
            uint8_t page[EEPROM_PAGE_SIZE];
            uint16_t page_address = eeprom_address - eeprom_address % EEPROM_PAGE_SIZE;
            bb3_sim_eeprom_read(&eeprom, page_address, page, sizeof(page));
            for (uint16_t i = 2; i < tx_size; i++) {
                page[(eeprom_address + i - 2) % EEPROM_PAGE_SIZE] = tx[i];
            }
            bb3_sim_eeprom_write(&eeprom, page_address, page, sizeof(page));
        }
    }
    for (uint16_t i = 0; i < rx_size; i++) {
        rx[i] = eeprom_data[eeprom_address];
        eeprom_address = (eeprom_address + 1) % EEPROM_SIZE;
    }
    return HW_I2C_OK;
}

hw_i2c_result_t hw_i2c_transfer(uint8_t address, const uint8_t *tx, uint16_t tx_size, uint8_t *rx, uint16_t rx_size) {
    if (settings.sda_low) {
        return HW_I2C_LINE_LOW;
    }
    switch (address) {
    case IOEXP_ADDRESS:
        return transfer_ioexp(tx, tx_size, rx, rx_size);
    case EEPROM_ADDRESS:
        return transfer_eeprom(tx, tx_size, rx, rx_size);
    case USER_DEVICE_ADDRESS:
        for (uint16_t i = 0; i < tx_size; i++) {
            if (i == 0) {
                user_register = tx[0];
            } else {
                user_registers[user_register++] = tx[i];
            }
        }
        for (uint16_t i = 0; i < rx_size; i++) {
            rx[i] = user_registers[user_register++];
        }
        return HW_I2C_OK;
    default:
        return HW_I2C_NO_ANSWER;
    }
}

// the write is done at once
static hw_i2c_result_t write_result;

void hw_i2c_start_write(uint8_t address, const uint8_t *tx, uint8_t tx_size) {
    write_result = hw_i2c_transfer(address, tx, tx_size, NULL, 0);
}

bool hw_i2c_poll_write(hw_i2c_result_t *result) {
    *result = write_result;
    return true;
}

void hw_i2c_set_fast(bool fast) {
    (void)fast;
}

void hw_i2c_get_lines(bool *scl, bool *sda, bool *smba) {
    *scl = true;
    *sda = !settings.sda_low;
    *smba = true;
}

////////////////////////////////////////////////////////////////////////////////
// The digital outputs, with their functions, the pulses and the clock output

static uint8_t dout_state;
static hw_pin_function_t pin_functions[NUM_DOUT];

static struct {
    hw_pulse_t pulse;
    uint64_t origin;
} pulses[NUM_DOUT];

static double clock_output_frequency;

void hw_dout_write(uint8_t state) {
    dout_state = state;
}

void hw_pin_set_function(uint8_t pin, hw_pin_function_t function) {
    pin_functions[pin] = function;
}

void hw_pulse_write(uint8_t pin, const hw_pulse_t *pulse, uint64_t origin) {
    pulses[pin].pulse = *pulse;
    pulses[pin].origin = origin;
}

void hw_pulse_stop(uint8_t pin) {
    memset(&pulses[pin], 0, sizeof(pulses[pin]));
}

static bool is_pulse_high(uint8_t pin, double t) {
    const hw_pulse_t *pulse = &pulses[pin].pulse;
    if (pulse->period == 0) {
        // stopped
        return false;
    }
    uint64_t cycles = get_cycles(t);
    uint64_t ticks = cycles > pulses[pin].origin ? (cycles - pulses[pin].origin) / pulse->prescaler : 0;
    return (ticks + pulse->start) % pulse->period < pulse->high;
}

void hw_clock_output_write(uint8_t divider) {
    clock_output_frequency = divider ? (double)HW_CLOCK_OUTPUT_SOURCE / divider : 0;
}

static bool get_square(double frequency, double duty, double t) {
    double phase = t * frequency;
    return phase - floor(phase) < duty;
}

// the levels of the pins at the time t (s)
static uint8_t get_dout(double t) {
    uint8_t state = 0;
    for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
        bool high;
        switch (pin_functions[pin]) {
        case HW_PIN_PULSE: high = is_pulse_high(pin, t); break;
        case HW_PIN_CLOCK: high = get_square(clock_output_frequency, 0.5, t); break;
        case HW_PIN_UART: high = true; break;
        case HW_PIN_SPI: high = false; break;
        default: high = (dout_state >> pin) & 1; break;
        }
        state |= high << pin;
    }
    return state;
}

////////////////////////////////////////////////////////////////////////////////
// The inputs
//   AIN1: 24 V with a bit of ripple, or the test sine (<NAME>_TEST_SINE_HZ)
//   AIN2: 12 V, 0.9 V while SW1 is on (a load on SW1)
//   AIN3, AIN4: AOUT1 and AOUT2 (loopback)
//   AIN5: +VIO
//   AIN6: 5 V
//   AIN7, AIN8: 0 V
//   DIN1 .. DIN7: DOUT1 .. DOUT7 (loopback), DIN8: low; or the test counter
//   (<NAME>_TEST_DIN_HZ)

#define PI 3.14159265358979323846

static uint16_t dac_codes[NUM_AOUT];

void hw_dac_write(uint8_t aout, uint16_t code) {
    dac_codes[aout] = code;
}

static uint8_t dac_running;
static uint64_t dac_origin;

void hw_dac_run(uint8_t aouts, uint64_t origin) {
    dac_running = aouts;
    dac_origin = origin;
}

// the op-amp of an output doesn't go lower than a few mV
static double get_aout(uint8_t aout, double t) {
    uint16_t code = dac_codes[aout];
    uint64_t cycles = get_cycles(t);
    if (dac_running & (1 << aout) && cycles >= dac_origin) {
        funcgen_get_codes(aout, (cycles - dac_origin) / (HW_CLOCK / HW_DAC_RATE), &code, 1);
    }
    double voltage = code * 10.391 / (HW_DAC_CODE_MAX + 1);
    return voltage < 0.005 ? 0.005 : voltage;
}

static double get_ain(uint8_t ain, double t) {
    switch (ain) {
    case 0:
        if (settings.test_sine_hz > 0) {
            double pc_time = start_us / 1e6 + t;
            return 10.0 + 5.0 * sin(2 * PI * settings.test_sine_hz * fmod(pc_time, 1000.0 / settings.test_sine_hz));
        }
        return 24.0 + 0.1 * sin(2 * PI * 100.0 * fmod(t, 1.0));
    case 1: return get_switches() & 1 ? 0.9 : 12.0;
    case 2: return get_aout(0, t);
    case 3: return get_aout(1, t);
    case 4: return get_vio();
    case 5: return 5.0;
    default: return 0;
    }
}

static uint16_t get_raw(uint8_t ain, double t) {
    double raw = get_ain(ain, t) / ain_get_full_scale(ain) * HW_ADC_FULL_SCALE;
    return raw > HW_ADC_RAW_MAX ? HW_ADC_RAW_MAX : raw < 0 ? 0 : (uint16_t)(raw + 0.5);
}

bool hw_is_clamped(void) {
    return settings.clamp > 0 && (settings.clamp_switch == 0 || ((get_switches() >> (settings.clamp_switch - 1)) & 1));
}

static uint8_t get_din(double t) {
    uint8_t din = settings.test_din_hz > 0 ? (uint8_t)(uint64_t)(t * settings.test_din_hz) : get_dout(t);
    return hw_is_clamped() ? (uint8_t)(din | 1 << (settings.clamp - 1)) : din;
}

uint8_t hw_din_read(void) {
    return get_din(get_time());
}

uint8_t hw_dout_read(void) {
    return get_dout(get_time());
}

////////////////////////////////////////////////////////////////////////////////
// The readings and the function generator samples are "taken" up to the current
// time

static bool adc_started;
static uint8_t adc_inputs;
// since these inputs are read: the conversions and the readings per second, the time and
// the number of the first reading
static uint32_t adc_conversion_rate;
static double adc_rate;
static double adc_start_time;
static uint32_t adc_first_reading;
static bool funcgen_timer_enabled;
static uint64_t funcgen_samples;

void hw_adc_change_inputs_end(uint8_t inputs, uint32_t rate) {
    adc_inputs = inputs;
    adc_conversion_rate = rate;
    adc_rate = ain_get_readings_per_second();
    adc_first_reading = readings_get_taken();
    adc_start_time = get_time();
}

void hw_adc_start(uint8_t inputs, uint32_t rate) {
    hw_adc_change_inputs_end(inputs, rate);
    adc_started = true;
}

// the readings since the inputs changed
static double get_adc_position(void) {
    return (get_time() - adc_start_time) * adc_rate;
}

void hw_funcgen_timer_enable(bool enable) {
    funcgen_timer_enabled = enable;
}

// there is no interrupt
void hw_funcgen_timer_lock(void) {
}

void hw_funcgen_timer_unlock(void) {
}

static void take_funcgen_samples(double t) {
    uint64_t end = (uint64_t)(t * FUNCGEN_SAMPLE_RATE);
    if (!funcgen_timer_enabled) {
        funcgen_samples = end;
    }
    for (; funcgen_samples < end; funcgen_samples++) {
        funcgen_on_sample();
    }
}

void hw_adc_tick(void) {
    if (!adc_started) {
        return;
    }
    double now = get_time();
    uint32_t end = adc_first_reading + (uint32_t)(uint64_t)get_adc_position();
    uint32_t reading;
    while ((reading = readings_get_taken()) != end) {
        double t = adc_start_time + (double)(reading + 1U - adc_first_reading) / adc_rate;
        take_funcgen_samples(t);
        uint16_t raw[NUM_AIN];
        for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
            raw[ain] = (adc_inputs >> ain) & 1 ? get_raw(ain, t) >> HW_ADC_GET_RAW_SHIFT(adc_conversion_rate) : 0;
        }
        readings_put(raw, din_mask(get_din(t)));
    }
    take_funcgen_samples(now);
}

uint32_t hw_adc_change_inputs_begin(void) {
    hw_adc_tick();
    return readings_get_taken();
}

uint32_t hw_adc_get_sync_position(float *fraction) {
    double position = get_adc_position();
    uint64_t reading = (uint64_t)position;
    *fraction = (float)(position - (double)reading);
    return adc_first_reading + (uint32_t)reading;
}

////////////////////////////////////////////////////////////////////////////////
// The serial buses: the bytes sent come back (DOUT1 to DIN1, DOUT3 to DIN2)

static bool uart_started;
static uint8_t uart_rx[HW_UART_RX_SIZE];
static uint32_t uart_rx_head;
static uint32_t uart_rx_tail;
static hw_uart_errors_t uart_errors;

bool hw_uart_start(uint32_t baud, hw_uart_parity_t parity, uint8_t stop_bits) {
    (void)baud;
    (void)parity;
    (void)stop_bits;
    uart_started = true;
    uart_rx_head = uart_rx_tail = 0;
    memset(&uart_errors, 0, sizeof(uart_errors));
    return true;
}

void hw_uart_stop(void) {
    uart_started = false;
}

bool hw_uart_write(const uint8_t *data, uint16_t size) {
    if (!uart_started || size > HW_UART_TX_SIZE) {
        return false;
    }
    for (uint16_t i = 0; i < size; i++) {
        if (uart_rx_head - uart_rx_tail == HW_UART_RX_SIZE) {
            uart_errors.lost++;
        } else {
            uart_rx[uart_rx_head++ % HW_UART_RX_SIZE] = data[i];
        }
    }
    return true;
}

uint16_t hw_uart_get_received(void) {
    return (uint16_t)(uart_rx_head - uart_rx_tail);
}

uint16_t hw_uart_read(uint8_t *data, uint16_t size) {
    uint16_t count = 0;
    while (count < size && uart_rx_tail != uart_rx_head) {
        data[count++] = uart_rx[uart_rx_tail++ % HW_UART_RX_SIZE];
    }
    return count;
}

void hw_uart_get_errors(hw_uart_errors_t *errors) {
    *errors = uart_errors;
}

bool hw_spi_start(uint8_t prescaler, uint8_t mode) {
    (void)prescaler;
    (void)mode;
    return true;
}

void hw_spi_stop(void) {
}

bool hw_spi_transfer(const uint8_t *tx, uint8_t *rx, uint16_t size) {
    memcpy(rx, tx, size);
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// Module library

// The link with BB3+ (protocol.c, bb3-module.h), and the frame to be sent in
// the next exchange, built in the previous one, with the frame limit
// (<NAME>_FRAME_LIMIT). A library is one module, so they are global.
static struct {
    bb3_sim_exchange_t exchange;
    bb3_link_t link;
    uint8_t field_versions[MODULE_NUM_FIELDS];
    bb3_stream_link_state_t stream_states[NUM_STREAMS];
} sim_link;

static void read_settings(void) {
    settings.test_sine_hz = bb3_sim_get_env_number("_TEST_SINE_HZ");
    settings.test_din_hz = bb3_sim_get_env_number("_TEST_DIN_HZ");
    settings.ioexp_fault = (int)bb3_sim_get_env_number("_IOEXP_FAULT");
    settings.ioexp_open_pins = (uint8_t)bb3_sim_get_env_number("_IOEXP_OPEN_PINS");
    settings.ioexp_late_ms = bb3_sim_get_env_number("_IOEXP_LATE_MS");
    settings.eeprom_fault = (int)bb3_sim_get_env_number("_EEPROM_FAULT");
    settings.sda_low = bb3_sim_get_env_number("_SDA_LOW") != 0;
    settings.no_clock = bb3_sim_get_env_number("_NO_CLOCK") != 0;
    settings.clamp = (int)bb3_sim_get_env_number("_CLAMP");
    settings.clamp_switch = (int)bb3_sim_get_env_number("_CLAMP_SWITCH");
    settings.crash = bb3_sim_get_env_number("_CRASH") != 0;
    double frame_limit = bb3_sim_get_env_number("_FRAME_LIMIT");
    if (frame_limit > 0) {
        sim_link.exchange.frame_limit = (uint32_t)frame_limit;
    }
}

static bool init(const bb3_sim_board_t *board, int slot_index) {
    bb3_sim_instance_init("bio2210", board, slot_index);

    memset(&sim_link, 0, sizeof(sim_link));
    bb3_link_init(&sim_link.link, sim_link.field_versions, MODULE_NUM_FIELDS, sim_link.stream_states, NUM_STREAMS);

    read_settings();

    start_us = bb3_sim_time_us();
    loop.period_start_us = loop.last_us = start_us;

    reset_fxl6408();
    if (settings.ioexp_fault == 2) {
        fxl6408[FXL6408_ID] = 0x40;
    }
    // the EEPROM file of this instance, before cal_init reads it
    bb3_sim_eeprom_init(&eeprom, eeprom_data, sizeof(eeprom_data));

    // the inputs and outputs and the runtime, as on the board (board_init)
    return module_init();
}

static int transmit(const uint8_t *in_data, uint8_t *out_data, int data_length) {
    // out_data gets the frame built in the previous exchange, the runtime the
    // received frame
    if (!bb3_sim_receive(&sim_link.exchange, &sim_link.link, in_data, out_data, data_length)) {
        return -1;
    }

    // main loop of the firmware (board_tick), the response goes in the next
    // frame
    count_loop();
    module_tick();

    // the frame for the next exchange, zero filled after the records
    // (BB3_RECORD_TAG_NONE) as in spi.c
    bb3_sim_build(&sim_link.exchange, &sim_link.link, data_length);

    return 0;
}

// There is no sync line in the simulator, BB3+ calls this instead of the pulse.
static void sync_pulse(void) {
    bb3_sync_on_pulse();
}

// The front mask, it has no LEDs
static const bb3_sim_front_t front = {
    .width = 1,
    .mask = front_mask_qoi,
    .mask_size = sizeof(front_mask_qoi)
};

static bb3_module_library_t module_library = {
    .module_type = MODULE_INFO_TYPE,
    .name = "BIO2210 Sim",
    .init = init,
    .transmit = transmit,
    .sync_pulse = sync_pulse,
    .front = &front
};

BB3_DLLEXPORT bb3_module_library_t *bb3_get_module_library() {
    return &module_library;
}
