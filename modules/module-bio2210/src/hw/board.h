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

#ifndef BOARD_H
#define BOARD_H

// The board part of the BIO2210 firmware, only in src/hw/ and main.c: the HAL
// handles, the drivers and the links with BB3+. The files in src/hw/ implement
// hw.h on the board, the simulator doesn't compile them: it has its own versions
// of the functions of hw.h.

#include "main.h"

#include "../module.h"
#include "../hw.h"

////////////////////////////////////////////////////////////////////////////////
// HAL handles and init functions (main.c)

extern ADC_HandleTypeDef hadc1;
extern ADC_HandleTypeDef hadc2;
extern DAC_HandleTypeDef hdac1;
extern SPI_HandleTypeDef hspi1;
extern SPI_HandleTypeDef hspi3;
extern TIM_HandleTypeDef htim6;
extern UART_HandleTypeDef huart1;

void SystemClock_Config(void);
void PeriphCommonClock_Config(void);

////////////////////////////////////////////////////////////////////////////////
// board.c, called from main.c: the drivers and the links, around module_init and
// module_tick (module.c)

// The step of the start that follows. board_on_error (Error_Handler) counts it as
// failed, the module goes on.
void board_set_init_step(const char *name);
void board_on_error(void);

void board_init(void);
void board_tick(void);

// waits for the time of hw_get_cycles, less than 8 s from now
void board_wait_until(uint64_t cycles);
// stops a channel of GPDMA2 (pulse.c, dac.c), then it can be set up again
void board_stop_gpdma2(uint32_t channel);

////////////////////////////////////////////////////////////////////////////////
// clock.c

// 250 MHz from the 10 MHz clock of BB3+, or from the internal oscillator if
// there is no such clock
void clock_init(void);
bool clock_is_external(void);

////////////////////////////////////////////////////////////////////////////////
// fault.c: why the MCU was reset

// The first step of the start.
void fault_init(void);
// From HardFault_Handler (stm32h5xx_it.c), with the registers that the exception
// put on the stack: keeps them for the report and resets the MCU.
void fault_on_hard_fault(const uint32_t *frame) __attribute__((noreturn));
// The 10 MHz clock stopped, the MCU is reset.
void fault_on_clock_lost(void) __attribute__((noreturn));
// Another NMI: two wrong bits in a word of the flash. A record of a crash with zeros.
void fault_on_nmi(void) __attribute__((noreturn));
// how many times that happened since the module got power or was reset by BB3+
uint32_t fault_get_num_clock_losses(void);
// reset, pc, lr and fault
void fault_get_diag(hw_diag_t *diag);

////////////////////////////////////////////////////////////////////////////////
// pins.c, besides the functions of hw.h

// The digital outputs low, with their function HW_PIN_GPIO. Before the other init
// steps, it needs none of them.
void dout_drive_low(void);

// For pulse.c: the alternate function of the pin (GPIO_AF...), or a digital output
#define DOUT_NO_ALTERNATE 0xFF
void dout_set_alternate(uint8_t pin, uint8_t alternate);
// The DMA writes the pin, a digital output, then hw_dout_write leaves it. It gets its
// state when that ends.
void dout_set_dma(uint8_t pin, bool on);
void dout_write_pin(uint8_t pin, bool high);
// in the registers of its port
uint32_t dout_get_pin_mask(uint8_t pin);

// clamp_is_input and clamp_is_high
void pins_get_diag(hw_diag_t *diag);

////////////////////////////////////////////////////////////////////////////////
// pulse.c, besides the functions of hw.h

// The pin has the function HW_PIN_PULSE, or not any more. With the pulses it gets its
// alternate function here, for another one the caller sets it.
void pulse_connect(uint8_t pin, bool on);

////////////////////////////////////////////////////////////////////////////////
// adc.c, dac.c, besides the functions of hw.h

// vdda and temperature, takes ~21 us
void adc_get_diag(hw_diag_t *diag);
// the ADC2 interrupt (stm32h5xx_it.c)
void adc_on_conversion(void);

// both outputs at 0
void dac_init(void);
void dac_tick(void);

////////////////////////////////////////////////////////////////////////////////
// Links with BB3+: SPI1 (spi.c) and USB CDC (usb.c). The wire format is in
// "Links" ("SPI", "USB CDC") and "Frames" in docs/module_protocol.md. The
// runtime builds and handles the frames (protocol.c), spi.c and usb.c only move
// them.

// SPI frame size. The CRC-8 byte after the frame is appended and checked by the
// SPI1 hardware CRC unit (polynomial 0x107, all zero init, see MX_SPI1_Init), so
// the DMA transfer length is FRAME_SIZE.
#define FRAME_SIZE 1024

void spi_init(void);
void spi_tick(void);

void usb_init(void);
void usb_tick(void);

#endif // BOARD_H
