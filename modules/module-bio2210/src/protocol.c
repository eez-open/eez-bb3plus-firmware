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

#include <math.h>
#include <string.h>

#include "module.h"
#include "hw.h"
#include "ain.h"
#include "aout.h"
#include "cal.h"
#include "diag.h"
#include "din.h"
#include "funcgen.h"
#include "ioexp.h"
#include "pins.h"
#include "pwm.h"
#include "serial.h"
#include "streams.h"

#include "module_assets.h"
#include "module_scpi.h"

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// Comm protocol with BB3+: the frames and the module fields are handled by the
// shared runtime (bb3-module.c), this file provides what is specific to the
// module: the fields received from BB3+ are applied to the module
// (on_field_set) and the module state is copied to the fields (update_fields).
// The rest is SCPI: the runtime receives the commands (see "SCPI transport" in
// docs/module_protocol.md), the handlers of the module commands are in scpi.c.
// The runtime answers the status and trigger commands of BB3+ itself, with the
// callbacks below and the trigger callbacks of funcgen.c.

// The field groups of the module (generated module_fields.h): the function
// generator of each resource (DOUT1..7, then AOUT1, AOUT2, then SW1..SW7, as the
// funcgen.c resources), the analog inputs and outputs and the PWM channels.
_Static_assert(MODULE_FIELD_FUNCGEN_COUNT == FUNCGEN_NUM_RESOURCES, "funcgen fields");
_Static_assert(MODULE_FIELD_AIN_COUNT == NUM_AIN, "ain fields");
_Static_assert(MODULE_FIELD_AOUT_COUNT == NUM_AOUT, "aout fields");
_Static_assert(MODULE_FIELD_PWM_COUNT == NUM_PWM, "pwm fields");

////////////////////////////////////////////////////////////////////////////////
// Fields received from BB3+ (e.g. from the module GUI pages). The rules the
// SCPI commands follow are in the logic modules (e.g. the use of the output pins
// in pins.c), both use them. The declared ranges are already applied, the limits
// that depend on the module state are here. The value stored in the field is the
// one the module took (the runtime sends it back to BB3+ if it differs from the
// received one). A field that is only stored has no case: yt_view_rate.

// member: MODULE_FUNCGEN_..., the position in the element of the resource
static bool on_funcgen_field(uint8_t resource, uint16_t member, bb3_field_value_t *value) {
    const bb3_waveform_params_t *params = funcgen_get_params(resource);
    int32_t i = value->i32;

    switch (member) {
    case MODULE_FUNCGEN_TRIGGER_MODE:
        if ((i == BB3_TRIGGER_MODE_FIXED || i == BB3_TRIGGER_MODE_FUNCGEN) && i != funcgen_get_trigger_mode(resource)) {
            funcgen_set_trigger_mode(resource, (bb3_trigger_mode_t)i);
        }
        value->i32 = funcgen_get_trigger_mode(resource);
        break;
    case MODULE_FUNCGEN_WAVEFORM:
        if (i >= BB3_WAVEFORM_DC && i <= BB3_WAVEFORM_SAWTOOTH && i != params->waveform) {
            funcgen_set_waveform(resource, (bb3_waveform_shape_t)i);
        }
        value->i32 = params->waveform;
        break;
    case MODULE_FUNCGEN_FREQUENCY:
        if (value->f != params->frequency) {
            funcgen_set_frequency(resource, value->f);
        }
        value->f = params->frequency;
        break;
    case MODULE_FUNCGEN_PHASE_SHIFT:
        if (value->f != params->phase_shift) {
            funcgen_set_phase_shift(resource, value->f);
        }
        value->f = params->phase_shift;
        break;
    case MODULE_FUNCGEN_AMPLITUDE:
        if (value->f != params->amplitude) {
            funcgen_set_amplitude(resource, value->f);
        }
        value->f = params->amplitude;
        break;
    case MODULE_FUNCGEN_OFFSET:
        if (value->f != params->offset) {
            funcgen_set_offset(resource, value->f);
        }
        value->f = params->offset;
        break;
    case MODULE_FUNCGEN_DUTY:
        if (value->f != params->duty) {
            funcgen_set_duty(resource, value->f);
        }
        value->f = params->duty;
        break;
    }
    return true;
}

// member: MODULE_PWM_...
static bool on_pwm_field(uint8_t channel, uint16_t member, bb3_field_value_t *value) {
    switch (member) {
    case MODULE_PWM_STATE:
        if (value->b != pwm_get_state(channel)) {
            pwm_set_state(channel, value->b);
        }
        value->b = pwm_get_state(channel);
        break;
    case MODULE_PWM_FREQUENCY:
        if (value->f != pwm_get_frequency(channel)) {
            pwm_set_frequency(channel, value->f);
        }
        value->f = pwm_get_frequency(channel);
        break;
    case MODULE_PWM_DUTY:
        if (value->f != pwm_get_duty(channel)) {
            pwm_set_duty(channel, value->f);
        }
        value->f = pwm_get_duty(channel);
        break;
    }
    return true;
}

// member: MODULE_UART_...
static bool on_uart_field(uint16_t member, bb3_field_value_t *value) {
    uart_settings_t settings = *uart_get_settings();

    switch (member) {
    case MODULE_UART_ENABLED:
        uart_set_state(value->b);
        value->b = uart_get_state();
        break;
    case MODULE_UART_BAUD:
        if (value->i32 != settings.baud) {
            settings.baud = value->i32;
            uart_set_settings(&settings);
        }
        value->i32 = uart_get_settings()->baud;
        break;
    case MODULE_UART_PARITY:
        if (value->i32 != (int32_t)settings.parity) {
            settings.parity = (hw_uart_parity_t)value->i32;
            uart_set_settings(&settings);
        }
        value->i32 = uart_get_settings()->parity;
        break;
    case MODULE_UART_TWO_STOP_BITS:
        if (value->b != (settings.stop_bits == 2)) {
            settings.stop_bits = value->b ? 2 : 1;
            uart_set_settings(&settings);
        }
        value->b = uart_get_settings()->stop_bits == 2;
        break;
    }
    return true;
}

// The field spi.speed: 0 the fastest clock (HW_SPI_MIN_PRESCALER), the options of
// the GUI dropdown (SPI_SPEEDS)
static int32_t get_spi_speed(void) {
    return spi_get_settings()->prescaler - HW_SPI_MIN_PRESCALER;
}

// member: MODULE_SPI_...
static bool on_spi_field(uint16_t member, bb3_field_value_t *value) {
    spi_settings_t settings = *spi_get_settings();

    switch (member) {
    case MODULE_SPI_ENABLED:
        spi_set_state(value->b);
        value->b = spi_get_state();
        break;
    case MODULE_SPI_SPEED:
        if (value->i32 != get_spi_speed()) {
            settings.prescaler = (uint8_t)(HW_SPI_MIN_PRESCALER + value->i32);
            spi_set_settings(&settings);
        }
        value->i32 = get_spi_speed();
        break;
    case MODULE_SPI_MODE:
        if (value->i32 != settings.mode) {
            settings.mode = (uint8_t)value->i32;
            spi_set_settings(&settings);
        }
        value->i32 = spi_get_settings()->mode;
        break;
    case MODULE_SPI_CHIP_SELECT:
        if (value->i32 != settings.chip_select) {
            settings.chip_select = (uint8_t)value->i32;
            spi_set_settings(&settings);
        }
        value->i32 = spi_get_settings()->chip_select;
        break;
    }
    return true;
}

static bool on_field_set(uint16_t index, bb3_field_value_t *value) {
    // a field of a group: the element and the position of the field in it
    if (index >= MODULE_FIELD_FUNCGEN_FIRST && index <= MODULE_FIELD_FUNCGEN_LAST) {
        uint16_t offset = index - MODULE_FIELD_FUNCGEN_FIRST;
        return on_funcgen_field((uint8_t)(offset / MODULE_FUNCGEN_NUM_FIELDS), offset % MODULE_FUNCGEN_NUM_FIELDS, value);
    }

    if (index >= MODULE_FIELD_AIN_FIRST && index <= MODULE_FIELD_AIN_LAST) {
        uint16_t offset = index - MODULE_FIELD_AIN_FIRST;
        uint8_t ain = (uint8_t)(offset / MODULE_AIN_NUM_FIELDS);
        switch (offset % MODULE_AIN_NUM_FIELDS) {
        case MODULE_AIN_NPLC:
            if (fabsf(value->f - ain_get_nplc(ain)) > 1E-6f) {
                ain_set_nplc(ain, value->f);
            }
            value->f = ain_get_nplc(ain);
            break;
        case MODULE_AIN_FAST:
            ain_set_fast(ain, (ain_fast_t)value->i32);
            value->i32 = ain_get_fast(ain);
            break;
        case MODULE_AIN_ENABLED:
            ain_set_enabled((uint8_t)((ain_get_enabled() & ~(1 << ain)) | value->b << ain));
            break;
        }
        return true;
    }

    if (index >= MODULE_FIELD_AOUT_FIRST && index <= MODULE_FIELD_AOUT_LAST) {
        // the voltage is the only member
        uint8_t aout = (uint8_t)(index - MODULE_FIELD_AOUT_FIRST);
        if (value->f != aout_get_voltage(aout)) {
            aout_set_voltage(aout, value->f);
        }
        value->f = aout_get_voltage(aout);
        return true;
    }

    if (index >= MODULE_FIELD_PWM_FIRST && index <= MODULE_FIELD_PWM_LAST) {
        uint16_t offset = index - MODULE_FIELD_PWM_FIRST;
        return on_pwm_field((uint8_t)(offset / MODULE_PWM_NUM_FIELDS), offset % MODULE_PWM_NUM_FIELDS, value);
    }

    if (index >= MODULE_FIELD_UART_FIRST && index <= MODULE_FIELD_UART_LAST) {
        return on_uart_field(index - MODULE_FIELD_UART_FIRST, value);
    }

    if (index >= MODULE_FIELD_SPI_FIRST && index <= MODULE_FIELD_SPI_LAST) {
        return on_spi_field(index - MODULE_FIELD_SPI_FIRST, value);
    }

    switch (index) {
    case MODULE_FIELD_VIO:
        ioexp_set_vio_3v3(value->i32 != 0);
        value->i32 = ioexp_is_vio_3v3();
        return true;
    case MODULE_FIELD_DOUT: {
        // the field has the function generator state of the pins it drives
        // (dout_get_output_state), their fixed state is kept
        uint8_t mask = funcgen_get_dout_mask();
        uint8_t state = (uint8_t)(((uint8_t)value->i32 & ~mask) | (dout_get_fixed_state() & mask));
        if (state != dout_get_fixed_state()) {
            dout_set_fixed_state(state);
        }
        value->i32 = dout_get_output_state();
        return true;
    }
    case MODULE_FIELD_SWITCHES: {
        // as the digital outputs
        uint8_t mask = ioexp_get_funcgen_mask();
        ioexp_set_switches((uint8_t)(((uint8_t)value->i32 & ~mask) | (ioexp_get_switches() & mask)));
        value->i32 = ioexp_get_output();
        return true;
    }
    case MODULE_FIELD_DIN_ENABLED:
        din_set_enabled((uint8_t)value->i32);
        return true;
    case MODULE_FIELD_AIN_LINE_FREQUENCY:
        if (value->i32 != ain_get_line_frequency()) {
            ain_set_line_frequency(value->i32);
        }
        value->i32 = ain_get_line_frequency();
        return true;
    case MODULE_FIELD_CLOCK_OUTPUT(MODULE_CLOCK_OUTPUT_ENABLED):
        if (value->b != clock_output_get_state()) {
            clock_output_set_state(value->b);
        }
        value->b = clock_output_get_state();
        return true;
    case MODULE_FIELD_CLOCK_OUTPUT(MODULE_CLOCK_OUTPUT_FREQUENCY):
        if (value->f != clock_output_get_frequency()) {
            clock_output_set_frequency(value->f);
        }
        value->f = clock_output_get_frequency();
        return true;
    case MODULE_FIELD_I2C_FAST:
        i2c_set_fast(value->b);
        return true;
    default:
        return true;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The module state in the fields, before the runtime compares them with the
// values sent to BB3+

static int32_t get_cal_bits(bool enabled) {
    int32_t bits = 0;
    for (uint8_t channel = CHANNEL_AIN1; channel < CHANNEL_AOUT1 + NUM_AOUT; channel++) {
        const cal_conf_t *conf = cal_get_channel_conf(channel);
        if (conf && (enabled ? conf->enabled : conf->valid)) {
            bits |= 1 << channel;
        }
    }
    return bits;
}

static void update_fields(void) {
    module_fields_t *f = &module_fields;

    f->din = din_read();
    f->din_enabled = din_get_enabled();
    f->din_tripped = din_is_tripped();
    f->din_tripped_pins = din_get_tripped_pins();
    f->vio = ioexp_is_vio_3v3();
    // with the pins driven by the function generator
    f->dout = dout_get_output_state();
    int32_t users = 0;
    for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
        users |= pins_get_user(pin) << (3 * pin);
    }
    f->dout_users = users;
    // with the ones of the function generator
    f->switches = ioexp_get_output();

    int32_t running = 0;
    for (uint8_t resource = 0; resource < FUNCGEN_NUM_RESOURCES; resource++) {
        const bb3_waveform_params_t *params = funcgen_get_params(resource);
        module_funcgen_t *func = &f->funcgen[resource];
        func->trigger_mode = funcgen_get_trigger_mode(resource);
        func->waveform = params->waveform;
        func->frequency = params->frequency;
        func->phase_shift = params->phase_shift;
        func->amplitude = params->amplitude;
        func->offset = params->offset;
        func->duty = params->duty;
        // the limits of the function generator (funcgen.c)
        float min, def;
        funcgen_get_limits(resource, FUNCGEN_PARAMETER_FREQUENCY, &min, &func->frequency_max, &def);
        funcgen_get_limits(resource, FUNCGEN_PARAMETER_AMPLITUDE, &func->amplitude_min, &func->amplitude_max, &def);

        if (funcgen_is_running(resource)) {
            running |= 1 << resource;
        }
    }
    f->funcgen_running = running;

    int32_t overflow = 0;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        f->ain[ain].value = ain_get_value(ain);
        f->ain[ain].nplc = ain_get_nplc(ain);
        f->ain[ain].enabled = (ain_get_enabled() >> ain) & 1;
        f->ain[ain].fast = ain_get_fast(ain);
        if (ain_is_overflow(ain)) {
            overflow |= 1 << ain;
        }
    }
    f->ain_line_frequency = ain_get_line_frequency();
    f->ain_overflow = overflow;
    f->ain_active = ain_get_active();
    f->ain_rate = (float)ain_get_readings_per_second();

    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        // the value written by the function generator while it runs
        float value;
        f->aout[aout].voltage = funcgen_get_value(FUNCGEN_RESOURCE_AOUT1 + aout, &value) ? value : aout_get_voltage(aout);
    }

    for (uint8_t channel = 0; channel < NUM_PWM; channel++) {
        f->pwm[channel].state = pwm_get_state(channel);
        f->pwm[channel].frequency = pwm_get_frequency(channel);
        f->pwm[channel].duty = pwm_get_duty(channel);
    }
    f->clock_output.enabled = clock_output_get_state();
    f->clock_output.frequency = clock_output_get_frequency();

    const uart_settings_t *uart = uart_get_settings();
    f->uart.enabled = uart_get_state();
    f->uart.baud = uart->baud;
    f->uart.parity = uart->parity;
    f->uart.two_stop_bits = uart->stop_bits == 2;

    const spi_settings_t *spi = spi_get_settings();
    f->spi.enabled = spi_get_state();
    f->spi.speed = get_spi_speed();
    f->spi.mode = spi->mode;
    f->spi.chip_select = spi->chip_select;

    f->i2c_fast = i2c_is_fast();

    f->cal_valid = get_cal_bits(false);
    f->cal_enabled = get_cal_bits(true);
    f->cal_channel = cal_is_active() ? cal_get_channel() + 1 : 0;

    diag_update_fields(&f->diag);
}

////////////////////////////////////////////////////////////////////////////////

// The buttons of the module pages
static void on_action(uint16_t action, int32_t index) {
    (void)index;
    switch (action) {
    case MODULE_ACTION_DIAG_CHECK:
        diag_check();
        break;
    case MODULE_ACTION_CLEAR_DIN_PROTECTION:
        din_clear_protection();
        break;
    }
}

// BB3+ inhibit: the outputs are off while inhibited, also the ones the
// function generator drives (it keeps running), and as set again after
static void on_inhibit(bool inhibited) {
    aout_set_inhibited(inhibited);
    dout_set_inhibited(inhibited);
    // PWM, the clock output, UART and SPI
    pins_set_inhibited(inhibited);
    ioexp_set_inhibited(inhibited);
}

// BB3+ needs all the outputs off (power down, over-temperature): the function
// generator stops, the analog outputs 0 V, the digital outputs low, PWM, the
// clock output, UART, SPI and the switches off
static void on_all_outputs_off(void) {
    bb3_trigger_abort();
    ioexp_set_switches(0);
    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        aout_set_voltage(aout, 0);
    }
    dout_set_fixed_state(0);
    for (uint8_t channel = 0; channel < NUM_PWM; channel++) {
        pwm_set_state(channel, false);
    }
    clock_output_set_state(false);
    uart_set_state(false);
    spi_set_state(false);
}

// *RST: the channels to their default settings, the outputs off (BB3+ also
// sends it after an uncaught module flow error). The line frequency and the
// calibration are not channel settings.
static void on_reset(void) {
    // the waveforms stop first, the outputs get their fixed settings
    funcgen_reset();
    if (cal_is_active()) {
        cal_stop();
    }

    ioexp_set_switches(0);
    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        aout_set_voltage(aout, 0);
    }
    dout_set_fixed_state(0);
    pwm_reset();
    serial_reset();
    ioexp_set_vio_3v3(false);
    ain_reset();
    din_reset();
}

// in the order of the module channel indexes (module.h)
static const bb3_channel_type_t channel_types[NUM_CHANNELS] = {
    [CHANNEL_DIN] = BB3_CHANNEL_TYPE_DIGITAL_INPUT,
    [CHANNEL_DOUT] = BB3_CHANNEL_TYPE_DIGITAL_OUTPUT,
    [CHANNEL_AIN1] = BB3_CHANNEL_TYPE_ANALOG_INPUT,
    [CHANNEL_AIN1 + 1] = BB3_CHANNEL_TYPE_ANALOG_INPUT,
    [CHANNEL_AIN1 + 2] = BB3_CHANNEL_TYPE_ANALOG_INPUT,
    [CHANNEL_AIN1 + 3] = BB3_CHANNEL_TYPE_ANALOG_INPUT,
    [CHANNEL_AIN1 + 4] = BB3_CHANNEL_TYPE_ANALOG_INPUT,
    [CHANNEL_AIN1 + 5] = BB3_CHANNEL_TYPE_ANALOG_INPUT,
    [CHANNEL_AIN1 + 6] = BB3_CHANNEL_TYPE_ANALOG_INPUT,
    [CHANNEL_AIN1 + 7] = BB3_CHANNEL_TYPE_ANALOG_INPUT,
    [CHANNEL_AOUT1] = BB3_CHANNEL_TYPE_ANALOG_OUTPUT,
    [CHANNEL_AOUT1 + 1] = BB3_CHANNEL_TYPE_ANALOG_OUTPUT,
    [CHANNEL_PWM1] = BB3_CHANNEL_TYPE_PWM_SOURCE,
    [CHANNEL_PWM1 + 1] = BB3_CHANNEL_TYPE_PWM_SOURCE,
    [CHANNEL_PWM1 + 2] = BB3_CHANNEL_TYPE_PWM_SOURCE,
    [CHANNEL_PWM1 + 3] = BB3_CHANNEL_TYPE_PWM_SOURCE,
    [CHANNEL_SWITCH1] = BB3_CHANNEL_TYPE_RELAY,
    [CHANNEL_SWITCH1 + 1] = BB3_CHANNEL_TYPE_RELAY,
    [CHANNEL_SWITCH1 + 2] = BB3_CHANNEL_TYPE_RELAY,
    [CHANNEL_SWITCH1 + 3] = BB3_CHANNEL_TYPE_RELAY,
    [CHANNEL_SWITCH1 + 4] = BB3_CHANNEL_TYPE_RELAY,
    [CHANNEL_SWITCH1 + 5] = BB3_CHANNEL_TYPE_RELAY,
    [CHANNEL_SWITCH1 + 6] = BB3_CHANNEL_TYPE_RELAY,
};
_Static_assert(CHANNEL_AOUT1 - CHANNEL_AIN1 == 8 && CHANNEL_PWM1 - CHANNEL_AOUT1 == 2 && CHANNEL_SWITCH1 - CHANNEL_PWM1 == 4 && NUM_CHANNELS - CHANNEL_SWITCH1 == 7, "channel_types");

static BB3_FIELDS_STORAGE(module_fields_t, MODULE_NUM_FIELDS) fields_storage;
static uint8_t scpi_request_buffer[MODULE_SCPI_MAX_MESSAGE_SIZE];
static uint8_t scpi_response_buffer[MODULE_SCPI_MAX_MESSAGE_SIZE];
static bb3_channel_status_t status_channels[NUM_CHANNELS];
static bb3_status_event_t status_events[BB3_STATUS_EVENT_QUEUE_DEFAULT_SIZE];

static const bb3_callbacks_t callbacks = {
    .tick_ms = hw_tick_ms,
    .on_field_set = on_field_set,
    .on_action = on_action,
    .update_fields = update_fields,
    .on_inhibit = on_inhibit,
    .on_all_outputs_off = on_all_outputs_off,
    .on_reset = on_reset,
    .get_unique_id = hw_get_unique_id,
};

bool protocol_init(void) {
    const bb3_config_t config = {
        .callbacks = &callbacks,
        MODULE_PROJECT_CONFIG(fields_storage),
        // comparing all the fields takes too long for every frame
        .fields_scan_period_ms = 5,
        .channel_types = channel_types,
        .status_channels = status_channels,
        .num_channels = NUM_CHANNELS,
        .status_events = status_events,
        .status_event_queue_size = BB3_STATUS_EVENT_QUEUE_DEFAULT_SIZE,
        .scpi_request = scpi_request_buffer,
        .scpi_response = scpi_response_buffer,
    };
    if (!bb3_init(&config)) {
        return false;
    }

    streams_init();
    funcgen_init();
    return true;
}
