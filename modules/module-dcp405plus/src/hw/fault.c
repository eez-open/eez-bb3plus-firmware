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

#include "board.h"

////////////////////////////////////////////////////////////////////////////////
// Why the MCU was reset. The reset flags don't tell that the firmware had crashed: it
// stays stopped until BB3+ resets the module. So a crash is kept in the backup
// registers, which only the loss of power clears (VBAT is on the 3.3 V of BB3+), and
// diag.c reports it after the start.

// TAMP->BKP0R: which record is in the registers after it, 0 - none
#define RECORD_CRASH 0xDC405001U
#define RECORD_CLOCK_LOST 0xDC405002U

#define REG_RECORD TAMP->BKP0R
#define REG_PC TAMP->BKP1R
#define REG_LR TAMP->BKP2R
#define REG_FAULT TAMP->BKP3R
#define REG_CLOCK_LOSSES TAMP->BKP4R

// the registers the exception puts on the stack: r0 - r3, r12, lr, pc, xpsr
#define FRAME_LR 5
#define FRAME_PC 6

static hw_reset_t reset;

static void enable_registers(void) {
    __HAL_RCC_RTC_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
}

static hw_reset_t find_reset(uint32_t flags, uint32_t record) {
    if (flags & RCC_RSR_BORRSTF) {
        return HW_RESET_POWER;
    }
    switch (record) {
    case RECORD_CRASH: return HW_RESET_CRASH;
    case RECORD_CLOCK_LOST: return HW_RESET_CLOCK_LOST;
    default: return flags & RCC_RSR_SFTRSTF ? HW_RESET_SOFTWARE : HW_RESET_PIN;
    }
}

void fault_init(void) {
    enable_registers();
    reset = find_reset(RCC->RSR, REG_RECORD);
    __HAL_RCC_CLEAR_RESET_FLAGS();
    REG_RECORD = 0;
    if (reset == HW_RESET_POWER || reset == HW_RESET_PIN) {
        REG_CLOCK_LOSSES = 0;
    }
}

static void keep_record(uint32_t record, uint32_t pc, uint32_t lr, uint32_t fault) {
    enable_registers();
    REG_PC = pc;
    REG_LR = lr;
    REG_FAULT = fault;
    REG_RECORD = record;
}

static void __attribute__((noreturn)) stop(uint32_t record, uint32_t pc, uint32_t lr, uint32_t fault) {
    keep_record(record, pc, lr, fault);
    for (;;) {
    }
}

void fault_on_hard_fault(const uint32_t *frame) {
    stop(RECORD_CRASH, frame[FRAME_PC], frame[FRAME_LR], SCB->CFSR);
}

// Not the clock: two wrong bits in a word of the flash or of the RAM. A record of a
// crash with zeros.
void fault_on_nmi(void) {
    stop(RECORD_CRASH, 0, 0, 0);
}

void fault_on_error(const void *address) {
    stop(RECORD_CRASH, (uint32_t)address, 0, 0);
}

// Longer than a pass of the main loop with the start of the ADC, the longest one. BB3+
// declares the slot in error after 1 s without an answer at the earliest.
#define HANG_MS 500

// not checked before the main loop starts
static volatile bool main_loop_started;
static volatile uint32_t ms_without_main_loop;

void fault_main_loop_runs(void) {
    ms_without_main_loop = 0;
    main_loop_started = true;
}

// SysTick has the highest priority, it comes also when an interrupt hangs.
void fault_on_tick(const uint32_t *frame) {
    HAL_IncTick();

    if (main_loop_started && ++ms_without_main_loop >= HANG_MS) {
        keep_record(RECORD_CRASH, frame[FRAME_PC], frame[FRAME_LR], 0);
        NVIC_SystemReset();
    }
}

void fault_stop_on_clock_lost(void) {
    stop(RECORD_CLOCK_LOST, 0, 0, 0);
}

void fault_restart_on_clock_lost(void) {
    enable_registers();
    REG_CLOCK_LOSSES++;
    REG_RECORD = RECORD_CLOCK_LOST;
    NVIC_SystemReset();
}

uint32_t fault_get_num_clock_losses(void) {
    return REG_CLOCK_LOSSES;
}

// The registers of the record stay as they are until the next one.
void fault_get_diag(hw_diag_t *diag) {
    bool is_crash = reset == HW_RESET_CRASH;
    diag->reset = reset;
    diag->pc = is_crash ? REG_PC : 0;
    diag->lr = is_crash ? REG_LR : 0;
    diag->fault = is_crash ? REG_FAULT : 0;
}
