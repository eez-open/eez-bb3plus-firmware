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
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "module.h"
#include "hw.h"
#include "ain.h"
#include "cal.h"
#include "diag.h"
#include "din.h"
#include "eeprom.h"
#include "ioexp.h"
#include "readings.h"

// the reference IC3 is 2.495 V, the ADC and the DAC are off by as much as it is
#define VDDA_MIN 2.40f
#define VDDA_MAX 2.60f

#define PERIOD_MS 1000

// a line is low if it was not high for so long: a device of the user may hold it
// for a while
#define LINE_LOW_MS 100

// the events of one part are not more frequent
#define EVENT_INTERVAL_MS 10000

static uint32_t period_start_ms;

// the hardware, once per period
static hw_diag_t hw;

static bool eeprom_works;

#define LINE_SCL 1
#define LINE_SDA 2
#define LINE_SMBA 4
#define NUM_LINES 3
static uint32_t line_high_ms[NUM_LINES];
static uint8_t lines_low;

static uint32_t period_start_reading;
static uint32_t readings_per_second;
// by the analog inputs that are on, 0 before they start
static double expected_readings;

typedef struct {
    diag_status_t status;
    // the text of the event, to report another error of the same part
    const char *text;
    uint32_t ms;
    bool is_reported;
} report_t;

static report_t reports[DIAG_NUM_ITEMS];

////////////////////////////////////////////////////////////////////////////////
// The state

static bool is_reset_problem(void) {
    return hw.reset == HW_RESET_HARD_FAULT || hw.reset == HW_RESET_WATCHDOG || hw.reset == HW_RESET_CLOCK_LOST;
}

static bool is_adc_working(void) {
    return readings_per_second >= expected_readings * 0.9 && readings_per_second <= expected_readings * 1.1;
}

static ioexp_status_t get_ioexp_status(void) {
    ioexp_diag_t diag;
    ioexp_get_diag(&diag);
    return diag.status;
}

diag_status_t diag_get_status(diag_item_t item) {
    switch (item) {
    case DIAG_CLOCK:
        return hw.external_clock ? DIAG_OK : DIAG_ERROR;
    case DIAG_SUPPLY:
        return isnan(hw.vdda) || (hw.vdda >= VDDA_MIN && hw.vdda <= VDDA_MAX) ? DIAG_OK : DIAG_ERROR;
    case DIAG_I2C_LINES:
        // SMBA is only an input for the devices of the user
        return lines_low & (LINE_SCL | LINE_SDA) ? DIAG_ERROR : lines_low ? DIAG_WARNING : DIAG_OK;
    case DIAG_IOEXP:
        return get_ioexp_status() == IOEXP_OK ? DIAG_OK : DIAG_ERROR;
    case DIAG_EEPROM:
        return eeprom_works ? DIAG_OK : DIAG_ERROR;
    case DIAG_CLAMP:
        return din_is_tripped() ? DIAG_ERROR : DIAG_OK;
    case DIAG_ADC:
        return is_adc_working() ? DIAG_OK : DIAG_ERROR;
    case DIAG_START:
        return hw.failed_init ? DIAG_ERROR : DIAG_OK;
    default:
        return is_reset_problem() ? DIAG_WARNING : DIAG_OK;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The texts

static const char *const i2c_texts[] = {
    [HW_I2C_OK] = "OK",
    [HW_I2C_NO_ANSWER] = "address not acknowledged",
    [HW_I2C_REFUSED] = "data byte not acknowledged",
    [HW_I2C_LINE_LOW] = "SCL or SDA held low",
    [HW_I2C_BUS_ERROR] = "bus error",
    [HW_I2C_TIMEOUT] = "timeout",
};

// appends to the text
static void add(char *text, size_t size, const char *format, ...) {
    size_t length = strlen(text);
    va_list args;
    va_start(args, format);
    vsnprintf(text + length, size - length, format, args);
    va_end(args);
}

static void add_ioexp_text(char *text, size_t size) {
    ioexp_diag_t d;
    ioexp_get_diag(&d);

    add(text, size, "I/O expander: ");
    switch (d.status) {
    case IOEXP_OK:
        add(text, size, "FXL6408 works, ID 0x%02X", d.id);
        break;
    case IOEXP_NO_ANSWER:
        add(text, size, "no answer at 0x%02X, %s", IOEXP_ADDRESS, i2c_texts[d.i2c]);
        break;
    case IOEXP_WRONG_ID:
        add(text, size, "not a FXL6408, ID 0x%02X", d.id);
        break;
    case IOEXP_WRONG_REGISTER:
        add(text, size, "register 0x%02X is 0x%02X, written 0x%02X", d.reg, d.read, d.written);
        break;
    case IOEXP_OPEN_PINS:
        add(text, size, "no connection to the driver of");
        for (uint8_t i = 0; i < NUM_SWITCHES; i++) {
            if (d.open_pins & (1 << i)) {
                add(text, size, " SW%u", i + 1U);
            }
        }
        break;
    }
    if (d.num_errors || d.num_resets) {
        add(text, size, ", failed transfers %lu, resets %lu", (unsigned long)d.num_errors, (unsigned long)d.num_resets);
    }
}

void diag_get_text(diag_item_t item, char *text, size_t size) {
    text[0] = 0;
    switch (item) {
    case DIAG_CLOCK:
        add(text, size, "Clock: %s", hw.external_clock ? "10 MHz of BB3+" : "no 10 MHz of BB3+, internal oscillator");
        break;
    case DIAG_SUPPLY:
        if (isnan(hw.vdda)) {
            add(text, size, "MCU supply: not measured");
        } else {
            add(text, size, "MCU supply: %d mV, MCU %d oC", (int)lroundf(hw.vdda * 1000.0f), (int)lroundf(hw.temperature));
        }
        break;
    case DIAG_I2C_LINES:
        add(text, size, "I2C lines: ");
        if (lines_low) {
            add(text, size, "low%s%s%s", lines_low & LINE_SCL ? " SCL" : "", lines_low & LINE_SDA ? " SDA" : "", lines_low & LINE_SMBA ? " SMBA" : "");
        } else {
            add(text, size, "high");
        }
        break;
    case DIAG_IOEXP:
        add_ioexp_text(text, size);
        break;
    case DIAG_EEPROM:
        add(text, size, "EEPROM: ");
        if (eeprom_works) {
            add(text, size, "M24C32 works");
        } else if (eeprom_is_write_failed()) {
            add(text, size, "a written page reads back different");
        } else {
            add(text, size, "no answer at 0x%02X, %s", EEPROM_ADDRESS, i2c_texts[eeprom_get_result()]);
        }
        break;
    case DIAG_CLAMP:
        // the signal has no other pin to check it: an input that the clamp pulls low
        add(text, size, "Pin voltage: ");
        if (din_is_tripped()) {
            add(text, size, "%s above +VIO, the digital inputs are blocked, high then:", din_is_over_voltage() ? "is" : "was");
            uint8_t pins = din_get_tripped_pins();
            for (uint8_t i = 0; i < NUM_DIN; i++) {
                if (pins & (1 << i)) {
                    add(text, size, " DIN%u", i + 1U);
                }
            }
            if (!pins) {
                add(text, size, " none");
            }
        } else {
            add(text, size, "not above +VIO");
        }
        add(text, size, ", CLAMP_FAULT is %s, now %s",
            hw.clamp_is_input ? "an input" : "NOT AN INPUT", hw.clamp_is_high ? "high" : "low");
        break;
    case DIAG_ADC:
        add(text, size, "Analog inputs: %lu readings per second", (unsigned long)readings_per_second);
        break;
    case DIAG_START:
        if (hw.failed_init) {
            add(text, size, "Start: failed %s, %u in all", hw.failed_init_name, hw.num_failed_inits);
        } else {
            add(text, size, "Start: all the peripherals started");
        }
        break;
    default: {
        static const char *const resets[] = {
            [HW_RESET_POWER] = "power-on",
            [HW_RESET_PIN] = "by BB3+",
            [HW_RESET_SOFTWARE] = "by the firmware",
            [HW_RESET_WATCHDOG] = "by the watchdog",
            [HW_RESET_HARD_FAULT] = "crash",
            [HW_RESET_CLOCK_LOST] = "the 10 MHz clock stopped",
        };
        add(text, size, "Last reset: %s", resets[hw.reset]);
        if (hw.reset == HW_RESET_HARD_FAULT) {
            add(text, size, ", PC %08lX, LR %08lX, CFSR %08lX", (unsigned long)hw.pc, (unsigned long)hw.lr, (unsigned long)hw.fault);
        }
        break;
    }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Events

// The event of a part that is not OK, at most BB3_STATUS_EVENT_TEXT_MAX_LENGTH
// characters, NULL without an event
static const char *get_event_text(diag_item_t item) {
    switch (item) {
    case DIAG_CLOCK: return "No 10 MHz clock from BB3+";
    case DIAG_SUPPLY: return "MCU supply out of range";
    case DIAG_I2C_LINES: return "I2C line is held low";
    case DIAG_IOEXP:
        switch (get_ioexp_status()) {
        case IOEXP_WRONG_ID: return "I/O expander: wrong ID";
        case IOEXP_WRONG_REGISTER: return "I/O expander: wrong register";
        case IOEXP_OPEN_PINS: return "I/O expander: open switch pin";
        default: return "I/O expander: no answer";
        }
    case DIAG_EEPROM: return eeprom_is_write_failed() ? "EEPROM: write failed" : "EEPROM: no answer";
    case DIAG_CLAMP: return NULL; // din.c reports the fault
    case DIAG_ADC: return "Analog inputs not measured";
    case DIAG_START: return "MCU peripheral not started";
    default:
        switch (hw.reset) {
        case HW_RESET_HARD_FAULT: return "Restarted after a crash";
        case HW_RESET_WATCHDOG: return "Restarted by the watchdog";
        default: return "Restarted, 10 MHz clock stopped";
        }
    }
}

// The event of a part that works again
static const char *get_ok_event_text(diag_item_t item) {
    switch (item) {
    case DIAG_SUPPLY: return "MCU supply in range";
    case DIAG_I2C_LINES: return "I2C lines are high";
    case DIAG_IOEXP: return "I/O expander works";
    case DIAG_EEPROM: return "EEPROM works";
    case DIAG_CLAMP: return "Digital inputs unblocked";
    case DIAG_ADC: return "Analog inputs measured";
    default: return NULL; // these stay until the next reset
    }
}

static void report(diag_item_t item) {
    report_t *r = &reports[item];
    diag_status_t status = diag_get_status(item);
    const char *text = status == DIAG_OK ? NULL : get_event_text(item);
    if (status == r->status && text == r->text) {
        return;
    }

    if (r->is_reported && hw_tick_ms() - r->ms < EVENT_INTERVAL_MS) {
        return;
    }
    r->status = status;
    r->text = text;
    r->ms = hw_tick_ms();
    r->is_reported = true;

    if (status == DIAG_OK) {
        text = get_ok_event_text(item);
    }
    if (text) {
        bb3_event_type_t type = status == DIAG_ERROR ? BB3_EVENT_TYPE_ERROR : status == DIAG_WARNING ? BB3_EVENT_TYPE_WARNING : BB3_EVENT_TYPE_INFO;
        bb3_status_push_event(type, BB3_SCPI_NO_CHANNEL, text);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The checks

static void check_lines(void) {
    uint32_t now = hw_tick_ms();
    bool high[NUM_LINES];
    hw_i2c_get_lines(&high[0], &high[1], &high[2]);
    lines_low = 0;
    for (uint8_t i = 0; i < NUM_LINES; i++) {
        if (high[i]) {
            line_high_ms[i] = now;
        } else if (now - line_high_ms[i] >= LINE_LOW_MS) {
            lines_low |= 1 << i;
        }
    }
}

static void check_eeprom(bool write_test) {
    bool worked = eeprom_works;
    eeprom_works = eeprom_check(write_test);
    if (!worked && eeprom_works) {
        // it was not read at the start
        cal_reload();
    }
}

void diag_init(void) {
    uint32_t now = hw_tick_ms();
    hw_get_diag(&hw);
    for (uint8_t i = 0; i < NUM_LINES; i++) {
        line_high_ms[i] = now;
    }
    lines_low = 0;
    eeprom_works = eeprom_check(false);
    memset(reports, 0, sizeof(reports));
    period_start_ms = now;
    period_start_reading = 0;
    // the inputs start later (check_expected_readings)
    expected_readings = 0;
    readings_per_second = 0;
}

// The analog inputs that are on changed, or the module has just started: the expected
// rate until a whole second at that rate is measured.
static void check_expected_readings(void) {
    double expected = ain_get_readings_per_second();
    if (expected != expected_readings) {
        expected_readings = expected;
        readings_per_second = (uint32_t)lround(expected);
        period_start_ms = hw_tick_ms();
        period_start_reading = readings_get_taken();
    }
}

void diag_tick(void) {
    check_lines();
    check_expected_readings();

    uint32_t elapsed = hw_tick_ms() - period_start_ms;
    if (elapsed >= PERIOD_MS) {
        period_start_ms += elapsed;
        uint32_t taken = readings_get_taken();
        readings_per_second = ((taken - period_start_reading) * 1000U + elapsed / 2) / elapsed;
        period_start_reading = taken;

        hw_get_diag(&hw);

        if (!eeprom_works && !eeprom_is_write_failed()) {
            check_eeprom(false);
        }
    }

    for (diag_item_t item = 0; item < DIAG_NUM_ITEMS; item++) {
        report(item);
    }
}

bool diag_check(void) {
    if (!ioexp_check()) {
        return false;
    }
    check_eeprom(true);
    return true;
}

////////////////////////////////////////////////////////////////////////////////

void diag_update_fields(module_diag_t *f) {
    int32_t errors = 0;
    int32_t warnings = 0;
    for (diag_item_t item = 0; item < DIAG_NUM_ITEMS; item++) {
        diag_status_t status = diag_get_status(item);
        errors |= (status == DIAG_ERROR) << item;
        warnings |= (status == DIAG_WARNING) << item;
    }
    f->errors = errors;
    f->warnings = warnings;

    f->clock = hw.external_clock ? 0 : hw.reset == HW_RESET_CLOCK_LOST ? 2 : 1;
    f->vdda = hw.vdda;
    f->temperature = hw.temperature;
    f->lines_low = lines_low;

    ioexp_diag_t ioexp;
    ioexp_get_diag(&ioexp);
    f->ioexp = ioexp.status;
    f->ioexp_i2c = ioexp.i2c;
    f->ioexp_id = ioexp.id;
    f->ioexp_register = ioexp.reg;
    f->ioexp_written = ioexp.written;
    f->ioexp_read = ioexp.read;
    f->ioexp_open_pins = ioexp.open_pins;
    f->ioexp_errors = (int32_t)ioexp.num_errors;
    f->ioexp_resets = (int32_t)ioexp.num_resets;

    f->eeprom = eeprom_works ? 0 : eeprom_is_write_failed() ? 2 : 1;
    f->eeprom_i2c = eeprom_get_result();
    f->clamp = din_is_over_voltage();
    f->adc_rate = (int32_t)readings_per_second;

    f->failed_init = hw.failed_init;
    f->num_failed_inits = hw.num_failed_inits;
    f->reset = hw.reset;
    f->fault_pc = (int32_t)hw.pc;
    f->fault_lr = (int32_t)hw.lr;
    f->fault_status = (int32_t)hw.fault;
    f->loops_per_second = (int32_t)hw.loops_per_second;
    f->longest_loop = (int32_t)hw.longest_loop_us;
}
