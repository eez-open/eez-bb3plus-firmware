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

#include "board.h"

////////////////////////////////////////////////////////////////////////////////
// Why the MCU was reset. What the module itself knows about it, before it resets
// the MCU, is kept in the backup registers, which only the loss of power clears.
// diag.c reports it to BB3+ after the start.

// TAMP->BKP0R: which record is in the registers after it, 0 - none
#define RECORD_HARD_FAULT 0xB1022101U
#define RECORD_CLOCK_LOST 0xB1022102U

#define REG_RECORD TAMP->BKP0R
#define REG_PC TAMP->BKP1R
#define REG_LR TAMP->BKP2R
#define REG_FAULT TAMP->BKP3R
#define REG_CLOCK_LOSSES TAMP->BKP4R

// the registers the exception puts on the stack: r0 - r3, r12, lr, pc, xpsr
#define FRAME_LR 5
#define FRAME_PC 6

static hw_reset_t reset;
static uint32_t pc;
static uint32_t lr;
static uint32_t fault;

static void enable_registers(void) {
    __HAL_RCC_RTC_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
}

static hw_reset_t find_reset(uint32_t flags, uint32_t record) {
    if (flags & RCC_RSR_BORRSTF) {
        return HW_RESET_POWER;
    }
    if (flags & (RCC_RSR_IWDGRSTF | RCC_RSR_WWDGRSTF)) {
        return HW_RESET_WATCHDOG;
    }
    if (flags & RCC_RSR_SFTRSTF) {
        switch (record) {
        case RECORD_HARD_FAULT: return HW_RESET_HARD_FAULT;
        case RECORD_CLOCK_LOST: return HW_RESET_CLOCK_LOST;
        default: return HW_RESET_SOFTWARE;
        }
    }
    return HW_RESET_PIN;
}

void fault_init(void) {
    enable_registers();

    reset = find_reset(RCC->RSR, REG_RECORD);
    __HAL_RCC_CLEAR_RESET_FLAGS();

    if (reset == HW_RESET_HARD_FAULT) {
        pc = REG_PC;
        lr = REG_LR;
        fault = REG_FAULT;
    }
    REG_RECORD = 0;
    if (reset == HW_RESET_POWER || reset == HW_RESET_PIN) {
        REG_CLOCK_LOSSES = 0;
    }
}

void fault_on_hard_fault(const uint32_t *frame) {
    if (DCB->DHCSR & DCB_DHCSR_C_DEBUGEN_Msk) {
        // the debugger stops here: frame[FRAME_PC] is where it happened
        __BKPT(0);
    }
    enable_registers();
    REG_PC = frame[FRAME_PC];
    REG_LR = frame[FRAME_LR];
    REG_FAULT = SCB->CFSR;
    REG_RECORD = RECORD_HARD_FAULT;
    NVIC_SystemReset();
}

void fault_on_nmi(void) {
    enable_registers();
    REG_PC = 0;
    REG_LR = 0;
    REG_FAULT = 0;
    REG_RECORD = RECORD_HARD_FAULT;
    NVIC_SystemReset();
}

void fault_on_clock_lost(void) {
    REG_CLOCK_LOSSES++;
    REG_RECORD = RECORD_CLOCK_LOST;
    NVIC_SystemReset();
}

uint32_t fault_get_num_clock_losses(void) {
    return REG_CLOCK_LOSSES;
}

void fault_get_diag(hw_diag_t *diag) {
    diag->reset = reset;
    diag->pc = pc;
    diag->lr = lr;
    diag->fault = fault;
}
