/*
 * EEZ DIB DCP405+ firmware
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
#include "channel.h"
#include "diag.h"
#include "hw.h"

// The 3.3 V of BB3+
#define VDDA_MIN 3.1f
#define VDDA_MAX 3.5f

// An open output fuse is detected from the voltage in front of it, which has to be
// above some 4 V.
#define FUSE_U_MIN 4.5f

#define PERIOD_MS 1000

// the events are not more frequent
#define EVENT_INTERVAL_MS 10000

#define BIT(item) (1 << (item))

// diag.power
typedef enum {
    POWER_GOOD,
    POWER_NOT_GOOD,  // PWRGOOD is low
    POWER_NO_ANSWER, // neither chip of the isolated side answers
    POWER_UNKNOWN    // only the IOEXP doesn't answer, it reads PWRGOOD
} power_t;

// diag.fuse
typedef enum {
    FUSE_OK,
    FUSE_OPEN,
    FUSE_NOT_CHECKED, // the output is off or its voltage is too low
    FUSE_NOT_DETECTED // the board doesn't detect it
} fuse_t;

// diag.eeprom
typedef enum {
    EEPROM_OK,
    EEPROM_NO_ANSWER,
    EEPROM_WRITE_FAILED // a written page reads back different
} eeprom_t;

static uint32_t period_start_ms;
static uint32_t adc_restarts;
static uint8_t eeprom;

// the parts with an error or a warning in the last period, and the ones whose event
// was sent
static uint16_t last_problems;
static uint16_t reported;
static uint32_t event_ms;

////////////////////////////////////////////////////////////////////////////////
// The EEPROM

static eeprom_t check_eeprom(bool write_test) {
    uint8_t page[HW_EEPROM_PAGE_SIZE];
    if (!hw_eeprom_read(HW_EEPROM_TEST_PAGE, page, sizeof(page))) {
        return EEPROM_NO_ANSWER;
    }
    if (!write_test) {
        return EEPROM_OK;
    }

    // the inverted page is different in every bit
    for (uint8_t i = 0; i < sizeof(page); i++) {
        page[i] = (uint8_t)~page[i];
    }
    uint8_t read_back[HW_EEPROM_PAGE_SIZE];
    if (!hw_eeprom_write(HW_EEPROM_TEST_PAGE, page, sizeof(page)) || !hw_eeprom_read(HW_EEPROM_TEST_PAGE, read_back, sizeof(read_back))) {
        return EEPROM_NO_ANSWER;
    }
    return memcmp(page, read_back, sizeof(page)) == 0 ? EEPROM_OK : EEPROM_WRITE_FAILED;
}

////////////////////////////////////////////////////////////////////////////////
// Events

// At most BB3_STATUS_EVENT_TEXT_MAX_LENGTH characters. NULL without an event: without
// power BB3+ shows the fault of the channel.
static const char *get_event_text(diag_item_t item) {
    switch (item) {
    case DIAG_IOEXP: return "I/O expander doesn't work";
    case DIAG_ADC: return "ADC doesn't work";
    case DIAG_SENSOR: return "No temperature sensor";
    case DIAG_FUSE: return "Output fuse is open";
    case DIAG_EEPROM: return "EEPROM doesn't work";
    case DIAG_MCU: return "MCU supply out of range";
    case DIAG_CLOCK: return "No 10 MHz clock from BB3+";
    case DIAG_RESET: return module_fields.diag.reset == HW_RESET_CRASH ? "Restarted after a crash" : "Restarted, its clock stopped";
    default: return NULL;
    }
}

// The parts that have a problem in two periods in a row: when the power goes off, the
// chips of the isolated side stop one after the other.
static void report(uint16_t problems, uint16_t errors) {
    uint16_t lasting = problems & last_problems;
    last_problems = problems;
    reported &= problems;

    for (diag_item_t item = 0; item < DIAG_NUM_ITEMS; item++) {
        const char *text = get_event_text(item);
        if (!text || !(lasting & ~reported & BIT(item))) {
            continue;
        }
        uint32_t now = hw_tick_ms();
        if (event_ms != 0 && now - event_ms < EVENT_INTERVAL_MS) {
            return;
        }
        event_ms = now;
        reported |= BIT(item);
        bb3_status_push_event(errors & BIT(item) ? BB3_EVENT_TYPE_ERROR : BB3_EVENT_TYPE_WARNING, BB3_SCPI_NO_CHANNEL, text);
    }
}

////////////////////////////////////////////////////////////////////////////////

static power_t get_power(const hw_diag_t *hw) {
    if (hw->ioexp_ok) {
        return hw->power_good ? POWER_GOOD : POWER_NOT_GOOD;
    }
    return hw->sensor_ok ? POWER_UNKNOWN : POWER_NO_ANSWER;
}

static fuse_t get_fuse(const hw_diag_t *hw, power_t power) {
    if (!hw->fuse_detection) {
        return FUSE_NOT_DETECTED;
    }
    if (power != POWER_GOOD || !channel_state.output_enabled || !(channel_state.u_mon.avg > FUSE_U_MIN)) {
        return FUSE_NOT_CHECKED;
    }
    return hw->fuse_open ? FUSE_OPEN : FUSE_OK;
}

static void update(void) {
    hw_diag_t hw;
    hw_get_diag(&hw);

    power_t power = get_power(&hw);
    bool adc_restarted = hw.adc_restarts != adc_restarts;
    adc_restarts = hw.adc_restarts;

    uint16_t errors = 0;
    uint16_t warnings = 0;
    uint16_t not_checked = 0;

    if (power == POWER_UNKNOWN) {
        not_checked |= BIT(DIAG_POWER);
    } else if (power != POWER_GOOD) {
        errors |= BIT(DIAG_POWER);
    }

    if (power == POWER_NO_ANSWER) {
        not_checked |= BIT(DIAG_IOEXP) | BIT(DIAG_SENSOR);
    } else {
        errors |= hw.ioexp_ok ? 0 : BIT(DIAG_IOEXP);
        // only the over-temperature protection needs it
        warnings |= hw.sensor_ok ? 0 : BIT(DIAG_SENSOR);
    }

    // the ADC starts with PWRGOOD
    if (power != POWER_GOOD) {
        not_checked |= BIT(DIAG_ADC);
    } else if (hw.adc_failed || adc_restarted) {
        errors |= BIT(DIAG_ADC);
    }

    fuse_t fuse = get_fuse(&hw, power);
    if (fuse == FUSE_OPEN) {
        errors |= BIT(DIAG_FUSE);
    } else if (fuse != FUSE_OK) {
        not_checked |= BIT(DIAG_FUSE);
    }

    if (eeprom != EEPROM_OK) {
        errors |= BIT(DIAG_EEPROM);
    }

    if (isnan(hw.vdda)) {
        not_checked |= BIT(DIAG_MCU);
    } else if (hw.vdda < VDDA_MIN || hw.vdda > VDDA_MAX) {
        errors |= BIT(DIAG_MCU);
    }

    if (hw.clock == HW_CLOCK_INTERNAL) {
        warnings |= BIT(DIAG_CLOCK);
    }

    if (hw.reset == HW_RESET_CRASH || hw.reset == HW_RESET_CLOCK_LOST) {
        warnings |= BIT(DIAG_RESET);
    }

    module_diag_t *f = &module_fields.diag;
    f->errors = errors;
    f->warnings = warnings;
    f->not_checked = not_checked;
    f->power = power;
    f->ioexp_conf = (int32_t)hw.ioexp_conf;
    f->ioexp_written = (int32_t)hw.ioexp_conf_written;
    f->sensor_id = hw.sensor_id;
    f->fuse = fuse;
    f->adc_rate = hw.adc_failed ? 0 : (int32_t)hw.adc_rate;
    f->adc_errors = (int32_t)(hw.adc_errors + hw.adc_restarts);
    f->eeprom = eeprom;
    f->vdda = hw.vdda;
    f->temperature = hw.temperature;
    f->clock = hw.clock;
    f->reset = hw.reset;
    f->fault_pc = (int32_t)hw.pc;
    f->fault_lr = (int32_t)hw.lr;
    f->fault_status = (int32_t)hw.fault;
    f->loops_per_second = (int32_t)hw.loops_per_second;
    f->longest_loop = (int32_t)hw.longest_loop_us;

    report(errors | warnings, errors);
}

void diag_init(void) {
    period_start_ms = hw_tick_ms();
    adc_restarts = 0;
    eeprom = check_eeprom(false);
    last_problems = 0;
    reported = 0;
    event_ms = 0;
}

void diag_tick(void) {
    uint32_t now = hw_tick_ms();
    if (now - period_start_ms >= PERIOD_MS) {
        period_start_ms = now;
        update();
    }
}

void diag_check(void) {
    if (channel_state.output_enabled) {
        return;
    }
    eeprom = check_eeprom(true);
    update();
}
