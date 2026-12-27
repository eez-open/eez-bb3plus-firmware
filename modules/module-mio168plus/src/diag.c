/*
 * EEZ DIB MIO168+ firmware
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
#include "afe3/ain.h"
#include "diag.h"
#include "hw.h"

// The 3.3 V of BB3+
#define VDDA_MIN 3.1f
#define VDDA_MAX 3.5f

#define PERIOD_MS 1000

// the events of one part are not more frequent
#define EVENT_INTERVAL_MS 10000

#define BIT(item) (1 << (item))

// diag.afe, bits
#define AFE_IOEXP_FAILED 1
#define AFE_RELAYS_FAILED 2

// diag.eeprom
typedef enum {
    EEPROM_OK,
    EEPROM_NO_ANSWER,
    EEPROM_WRITE_FAILED // a written page reads back different
} eeprom_t;

typedef enum {
    TEST_IDLE,
    TEST_READ,
    TEST_WRITE,
    TEST_READ_BACK
} test_step_t;

// the hardware, once per period: at the faster ADC rates a part of it stays as it was
static hw_diag_t hw;

static uint32_t period_start_ms;
static uint32_t period_start_conversion;
static uint32_t adc_restarts;

static uint8_t eeprom;
static test_step_t test_step;
static uint8_t test_page[HW_EEPROM_PAGE_SIZE];

// the parts with an error or a warning in the last period, and the ones whose event
// was sent
static uint16_t last_problems;
static uint16_t reported;
static uint32_t event_ms[DIAG_NUM_ITEMS];

////////////////////////////////////////////////////////////////////////////////
// The EEPROM

static void eeprom_test_tick(void) {
    switch (test_step) {
    case TEST_IDLE:
        return;

    case TEST_READ:
        if (!hw_eeprom_read(HW_EEPROM_TEST_PAGE, test_page, sizeof(test_page))) {
            break;
        }
        // the inverted page is different in every bit
        for (uint8_t i = 0; i < sizeof(test_page); i++) {
            test_page[i] = (uint8_t)~test_page[i];
        }
        test_step = TEST_WRITE;
        return;

    case TEST_WRITE:
        if (!hw_eeprom_write(HW_EEPROM_TEST_PAGE, test_page, sizeof(test_page))) {
            break;
        }
        test_step = TEST_READ_BACK;
        return;

    case TEST_READ_BACK: {
        uint8_t read_back[HW_EEPROM_PAGE_SIZE];
        if (!hw_eeprom_read(HW_EEPROM_TEST_PAGE, read_back, sizeof(read_back))) {
            break;
        }
        eeprom = memcmp(test_page, read_back, sizeof(test_page)) == 0 ? EEPROM_OK : EEPROM_WRITE_FAILED;
        test_step = TEST_IDLE;
        return;
    }
    }

    eeprom = EEPROM_NO_ANSWER;
    test_step = TEST_IDLE;
}

////////////////////////////////////////////////////////////////////////////////
// Events

typedef struct {
    uint8_t channel;
    // at most BB3_STATUS_EVENT_TEXT_MAX_LENGTH characters, NULL without an event
    const char *text;
} event_t;

static event_t get_event(diag_item_t item) {
    switch (item) {
    case DIAG_DIN: return (event_t){ CHANNEL_DIN, "DIN I/O expander doesn't work" };
    case DIAG_DOUT: return (event_t){ CHANNEL_DOUT, "DOUT switch doesn't answer" };
    case DIAG_AFE: return (event_t){ BB3_SCPI_NO_CHANNEL, "AFE doesn't work" };
    case DIAG_ADC: return (event_t){ BB3_SCPI_NO_CHANNEL, "ADC doesn't work" };
    case DIAG_EEPROM: return (event_t){ BB3_SCPI_NO_CHANNEL, "EEPROM doesn't work" };
    case DIAG_MCU: return (event_t){ BB3_SCPI_NO_CHANNEL, "MCU supply out of range" };
    case DIAG_RESET: return (event_t){ BB3_SCPI_NO_CHANNEL, "Restarted after a crash" };
    // the alarms depend on what the user has connected
    default: return (event_t){ BB3_SCPI_NO_CHANNEL, NULL };
    }
}

// The parts that have a problem in two periods in a row
static void report(uint16_t problems, uint16_t errors) {
    uint16_t lasting = problems & last_problems;
    last_problems = problems;
    reported &= problems;

    for (diag_item_t item = 0; item < DIAG_NUM_ITEMS; item++) {
        event_t event = get_event(item);
        if (!event.text || !(lasting & ~reported & BIT(item))) {
            continue;
        }
        uint32_t now = hw_tick_ms();
        if (event_ms[item] != 0 && now - event_ms[item] < EVENT_INTERVAL_MS) {
            continue;
        }
        event_ms[item] = now;
        reported |= BIT(item);
        bb3_status_push_event(errors & BIT(item) ? BB3_EVENT_TYPE_ERROR : BB3_EVENT_TYPE_WARNING, event.channel, event.text);
    }
}

////////////////////////////////////////////////////////////////////////////////

static uint8_t get_afe_errors(void) {
    return (hw.afe_ioexp_ok ? 0 : AFE_IOEXP_FAILED) | (hw.afe_relays_ok ? 0 : AFE_RELAYS_FAILED);
}

// elapsed_ms: the time since the last update
static void update(uint32_t elapsed_ms) {
    hw_get_diag(&hw);

    uint32_t conversion = hw_adc_get_conversion_count();
    uint32_t rate = hw.adc_failed ? 0 : (uint32_t)((uint64_t)(conversion - period_start_conversion) * 1000U / elapsed_ms);
    period_start_conversion = conversion;
    bool adc_restarted = hw.adc_restarts != adc_restarts;
    adc_restarts = hw.adc_restarts;

    uint16_t errors = 0;
    uint16_t warnings = 0;
    uint16_t not_checked = 0;

    if (!hw.din_ok) {
        errors |= BIT(DIAG_DIN);
        // it reads the alarm
        not_checked |= BIT(DIAG_AOUT);
    } else if (hw.dac_alarm) {
        warnings |= BIT(DIAG_AOUT);
    }

    if (!hw.dout_ok) {
        errors |= BIT(DIAG_DOUT);
    }

    uint8_t afe_errors = 0;
    if (ain_is_afe_present()) {
        afe_errors = get_afe_errors();
        if (afe_errors != 0) {
            errors |= BIT(DIAG_AFE);
        }
        if (afe_errors & AFE_IOEXP_FAILED) {
            not_checked |= BIT(DIAG_AMPLIFIERS);
        } else if (hw.amplifier_faults != 0) {
            warnings |= BIT(DIAG_AMPLIFIERS);
        }
        if (rate == 0 || adc_restarted) {
            errors |= BIT(DIAG_ADC);
        }
    } else {
        // a missing AFE is not an error
        not_checked |= BIT(DIAG_AFE) | BIT(DIAG_AMPLIFIERS) | BIT(DIAG_ADC);
    }

    if (eeprom != EEPROM_OK) {
        errors |= BIT(DIAG_EEPROM);
    }

    if (isnan(hw.vdda)) {
        not_checked |= BIT(DIAG_MCU);
    } else if (hw.vdda < VDDA_MIN || hw.vdda > VDDA_MAX) {
        errors |= BIT(DIAG_MCU);
    }

    if (hw.reset == HW_RESET_CRASH) {
        warnings |= BIT(DIAG_RESET);
    }

    module_diag_t *f = &module_fields.diag;
    f->errors = errors;
    f->warnings = warnings;
    f->not_checked = not_checked;
    f->din_conf = hw.din_conf;
    f->afe = afe_errors;
    f->afe_conf = hw.afe_ioexp_conf;
    f->amplifier_faults = hw.amplifier_faults;
    f->adc_rate = (int32_t)rate;
    f->adc_lost = (int32_t)hw.adc_lost;
    f->adc_restarts = (int32_t)hw.adc_restarts;
    f->eeprom = eeprom;
    f->vdda = hw.vdda;
    f->temperature = hw.temperature;
    f->reset = hw.reset;
    f->fault_pc = (int32_t)hw.pc;
    f->fault_lr = (int32_t)hw.lr;
    f->fault_status = (int32_t)hw.fault;
    f->loops_per_second = (int32_t)hw.loops_per_second;
    f->longest_loop = (int32_t)hw.longest_loop_us;

    report(errors | warnings, errors);
}

void diag_init(void) {
    memset(&hw, 0, sizeof(hw));
    period_start_ms = hw_tick_ms();
    period_start_conversion = hw_adc_get_conversion_count();
    adc_restarts = 0;

    uint8_t page[HW_EEPROM_PAGE_SIZE];
    eeprom = hw_eeprom_read(HW_EEPROM_TEST_PAGE, page, sizeof(page)) ? EEPROM_OK : EEPROM_NO_ANSWER;
    test_step = TEST_IDLE;

    last_problems = 0;
    reported = 0;
    memset(event_ms, 0, sizeof(event_ms));
}

void diag_tick(void) {
    eeprom_test_tick();

    uint32_t now = hw_tick_ms();
    uint32_t elapsed_ms = now - period_start_ms;
    if (elapsed_ms >= PERIOD_MS) {
        period_start_ms = now;
        update(elapsed_ms);
    }
}

void diag_check(void) {
    if (test_step == TEST_IDLE) {
        test_step = TEST_READ;
    }
}
