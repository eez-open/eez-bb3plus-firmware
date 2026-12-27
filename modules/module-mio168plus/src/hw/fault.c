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

#include "board.h"

////////////////////////////////////////////////////////////////////////////////
// Why the MCU was reset. The reset flags don't tell that the firmware had crashed: it
// stays stopped until BB3+ resets the module. So a crash is kept in the backup
// registers and diag.c reports it after the start. VBAT can have power from +VAUX (JP1)
// while the module has none: the record is not used after a power-on.

// the values are in the registers after it, 0 - none
#define RECORD_CRASH 0x10168001U

#define REG_RECORD RTC->BKP0R
#define REG_PC RTC->BKP1R
#define REG_LR RTC->BKP2R
#define REG_FAULT RTC->BKP3R

// the registers the exception puts on the stack: r0 - r3, r12, lr, pc, xpsr
#define FRAME_LR 5
#define FRAME_PC 6

static hw_reset_t reset;

static void enable_registers(void) {
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
}

static hw_reset_t find_reset(uint32_t flags, uint32_t record) {
    if (flags & (RCC_CSR_PORRSTF | RCC_CSR_BORRSTF)) {
        return HW_RESET_POWER;
    }
    if (record == RECORD_CRASH) {
        return HW_RESET_CRASH;
    }
    return flags & RCC_CSR_SFTRSTF ? HW_RESET_SOFTWARE : HW_RESET_PIN;
}

void fault_init(void) {
    enable_registers();
    reset = find_reset(RCC->CSR, REG_RECORD);
    __HAL_RCC_CLEAR_RESET_FLAGS();
    REG_RECORD = 0;
}

static void __attribute__((noreturn)) stop(uint32_t pc, uint32_t lr, uint32_t fault) {
    enable_registers();
    REG_PC = pc;
    REG_LR = lr;
    REG_FAULT = fault;
    REG_RECORD = RECORD_CRASH;
    for (;;) {
    }
}

void fault_on_hard_fault(const uint32_t *frame) {
    stop(frame[FRAME_PC], frame[FRAME_LR], SCB->CFSR);
}

// The clock security system is off, so it doesn't come in normal operation. A record
// of a crash with zeros.
void fault_on_nmi(void) {
    stop(0, 0, 0);
}

// The registers of the record stay as they are until the next one.
void fault_get_diag(hw_diag_t *diag) {
    bool is_crash = reset == HW_RESET_CRASH;
    diag->reset = reset;
    diag->pc = is_crash ? REG_PC : 0;
    diag->lr = is_crash ? REG_LR : 0;
    diag->fault = is_crash ? REG_FAULT : 0;
}
