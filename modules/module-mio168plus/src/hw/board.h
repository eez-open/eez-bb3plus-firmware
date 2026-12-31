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

#ifndef BOARD_H
#define BOARD_H

// The board part of the MIO168+ firmware, only in src/hw/ and main.c: the HAL
// handles, the links with BB3+, the chip select decoder, the SPI4 devices and
// the parts of the drivers the logic doesn't call. The files in src/hw/
// implement hw.h on the board, the simulator doesn't compile them: it has its
// own versions of the functions of hw.h.

#include "main.h"

#include "../module.h"
#include "../hw.h"

////////////////////////////////////////////////////////////////////////////////
// HAL handles (main.c)

extern SPI_HandleTypeDef hspi2;

////////////////////////////////////////////////////////////////////////////////
// SPI link with BB3+ (SPI2): the transfers and the IRQ line are described in
// "Links" -> "SPI" in docs/module_protocol.md. On MIO168+ the CRC-8 byte is
// appended and checked by the SPI2 hardware CRC unit (CRCPR = 0x07, see
// MX_SPI2_Init), so the DMA transfer length is SPI_FRAME_SIZE. DIB_IRQ is the
// IRQ line (spi.c).

#define SPI_FRAME_SIZE 1024

void spi_init(void);
void spi_tick(void);

////////////////////////////////////////////////////////////////////////////////
// USB CDC link with BB3+ (USB OTG HS): the frame wrapping is described in
// "Links" -> "USB CDC" in docs/module_protocol.md, the runtime wraps and
// unwraps the frames (bb3_usb_...). MIO168+ builds a frame whenever one of its
// two TX buffers is free, so it sends frames continuously, as fast as BB3+
// reads them, not only when it has something to send (usb.c).

void usb_init(void);
void usb_tick(void);

////////////////////////////////////////////////////////////////////////////////
// board.c, besides the hw_... functions of hw.h

// Called from main.c: the drivers and the links, around module_init and
// module_tick (module.c).
void board_init(void);
void board_tick(void);

// Pulses IO_RESET (the ADC and all the SPI4 devices lose their state, the
// DACs too) and initializes them again with the last set state. Called by
// adc_tick() when the ADC stops converting. It takes about 25 ms, the ADC starts
// later (adc_restart).
void board_io_reset(void);

////////////////////////////////////////////////////////////////////////////////
// cs.c, besides hw_io_lock and hw_io_unlock (hw.h)

// Chip selects of the SPI3 and SPI4 devices are decoded from CS_A2..A0 by one
// decoder shared by both buses. Device codes: 000 - AFE3 relay driver (SPI4),
// 001 - ADC (SPI3), 010 - DAC7760 AOUT1 (SPI4), 011 - DAC7760 AOUT2 (SPI4),
// 100 - DAC7563 AOUT3, AOUT4 (SPI4), 101 - DOUT TLE75008 (SPI4), 110 - DIN
// IOEXP (SPI4), 111 - AFE3 IOEXP (SPI4).

// CS_A2..A0 code when nothing is selected. All eight codes are used, so the
// idle code selects the ADC: it is the only device on SPI3 and SPI3 is idle
// between the ADC commands. It must not be a SPI4 device: DAC7563 starts a
// frame on the falling edge of its SYNC and DAC7760 latches the frame on the
// rising edge of its LATCH, both have to see the edges of each transfer.
#define CS_CODE_NONE 0b001

void cs_set_code(uint8_t code);

// locked by the main loop, the ADC interrupt doesn't use the IO then
bool io_is_locked(void);

// Busy wait delay (DWT cycle counter), delay_init() must be called first.
void delay_init(void);
void delay_us(uint32_t us);

////////////////////////////////////////////////////////////////////////////////
// spi4.c - SPI4 bus, the devices are selected by their CS code (cs.c): the IO
// expanders PCAL9714 and the switches TLE7500x at 2.8 MHz, the DACs at
// 11.25 MHz

// Selects the device with the CS code and transfers data (rx can be NULL).
// SPI4 is reconfigured for the clock phase if needed. The IO is locked
// (hw_io_lock) during the transfer.
HAL_StatusTypeDef spi4_transfer(uint8_t cs_code, uint32_t clk_phase, const uint8_t *tx, uint8_t *rx, uint16_t size);
// With the SPI_BAUDRATEPRESCALER_... (the default is /32, 2.8 MHz).
HAL_StatusTypeDef spi4_transfer_ex(uint8_t cs_code, uint32_t clk_phase, uint32_t prescaler, const uint8_t *tx, uint8_t *rx, uint16_t size);
// without the IO lock: in the interrupt, or with the IO already locked
HAL_StatusTypeDef spi4_transfer_unlocked(uint8_t cs_code, uint32_t clk_phase, const uint8_t *tx, uint8_t *rx, uint16_t size);

////////////////////////////////////////////////////////////////////////////////
// pcal9714.c - IO expander PCAL9714 on SPI4 (din.c, afe3/ioexp.c), return
// false on SPI error

#define PCAL9714_REG_INPUT_PORT_0  0x00
#define PCAL9714_REG_INPUT_PORT_1  0x01
#define PCAL9714_REG_OUTPUT_PORT_0 0x02
#define PCAL9714_REG_OUTPUT_PORT_1 0x03
#define PCAL9714_REG_CONF_PORT_0   0x06
#define PCAL9714_REG_CONF_PORT_1   0x07
// P1_0 .. P1_5
#define PCAL9714_PORT_1_MASK 0x3F

bool pcal9714_write_reg(uint8_t cs_code, uint8_t reg, uint8_t value);
bool pcal9714_read_reg(uint8_t cs_code, uint8_t reg, uint8_t *value);
// without the IO lock: in the ADC interrupt, or with the IO already locked
bool pcal9714_read_reg_unlocked(uint8_t cs_code, uint8_t reg, uint8_t *value);
// Reads the configuration of both ports to conf (port 0 in the high byte, 0 on SPI
// error), true if it is the expected one.
bool pcal9714_check_conf(uint8_t cs_code, uint8_t port_0, uint8_t port_1, uint16_t *conf);

////////////////////////////////////////////////////////////////////////////////
// tle7500x.c - switch TLE7500x on SPI4 (dout.c, afe3/relay.c)

// Resets the switch (all outputs off), returns false if it doesn't respond.
bool tle7500x_init(uint8_t cs_code);
// Returns false if the switch doesn't respond, the outputs stay as they are.
bool tle7500x_check(uint8_t cs_code);
// Sets the outputs (bit 0 - OUT0), returns false on SPI error.
bool tle7500x_write_outputs(uint8_t cs_code, uint8_t outputs);

////////////////////////////////////////////////////////////////////////////////
// afe3/adc.c, besides the functions in hw.h

// Initializes the ADC and starts the conversion at the rate set last
// (AIN_READINGS_PER_SECOND at the start), read in the DRDY interrupt and put to
// readings.c. Returns when the ADC converts, after about 230 ms, false if the ADC
// registers couldn't be written (adc_tick tries again).
bool adc_init(void);
// The same without waiting (board_io_reset), adc_tick makes the steps. The gains
// and the rate set meanwhile are written before the ADC converts.
void adc_restart(void);
// the conversion is started (adc_init), until adc_tick starts the ADC again or a
// register couldn't be written
bool adc_is_started(void);
// the rate it is set to
uint32_t adc_get_rate(void);
// adc_failed, adc_lost and adc_restarts
void adc_get_diag(hw_diag_t *diag);
// DIN is not read at AIN_MAX_READINGS_PER_SECOND: SPI4 takes longer than the
// time between the ADC readings (they share the chip select decoder), the DIN
// state stays the last one read.
bool adc_is_din_paused(void);
// Waits for tSCCS after the last SCLK of the ADC reading, before another
// device is selected (cs_set_code).
void adc_wait_cs_hold(void);
// Initializes the ADC again (IO reset) if it stopped converting or a register
// couldn't be written, and the steps of that start.
void adc_tick(void);
// Interrupts: DRDY falling edge, SPI3 DMA transfer complete or error.
void adc_on_drdy(void);
void adc_dma_rx_irq(void);
// IO lock (cs.c): waits for the ADC transfer in progress, and reads the
// reading (and the DIN state) the DRDY interrupt couldn't read while the IO
// was locked.
void adc_wait_transfer(void);
void adc_on_io_unlock(void);

////////////////////////////////////////////////////////////////////////////////
// din.c, besides the functions in hw.h

// Configures port 0 as inputs and port 1 (outputs are set to the last value
// set with hw_ioexp1_set_outputs, all zero after power-up), returns false if the
// IOEXP doesn't respond.
bool din_init(void);
// Reads the configuration of both ports again (port 0 in the high byte), true if it is
// still the written one: after a loss of its power all the pins are inputs.
bool din_check(uint16_t *conf);
// Reads the inputs without the IO lock (ADC interrupt, adc_on_io_unlock).
bool din_read_unlocked(uint8_t *state);

////////////////////////////////////////////////////////////////////////////////
// dout.c, besides the functions in hw.h

// Resets the TLE75008 (all outputs off), returns false if it doesn't
// respond.
bool dout_hw_init(void);
bool dout_check(void);

////////////////////////////////////////////////////////////////////////////////
// afe3/ioexp.c and afe3/relay.c, besides the functions in hw.h: as din_check and
// dout_check

bool afe3_ioexp_check(uint16_t *conf);
bool afe3_relay_check(void);

////////////////////////////////////////////////////////////////////////////////
// pwm_tim4.c, besides hw_pwm_tim4_write (hw.h)

// Starts both channels (TIM4 runs at APB1_TIMER_CLOCK).
void pwm_tim4_init(void);

////////////////////////////////////////////////////////////////////////////////
// funcgen_tim7.c, besides hw_funcgen_tim7_enable (hw.h)

void funcgen_tim7_init(void);

////////////////////////////////////////////////////////////////////////////////
// fault.c: why the MCU was reset

// The first step of the start (main.c).
void fault_init(void);
// From HardFault_Handler (stm32f4xx_it.c), with the registers that the exception put
// on the stack, and from NMI_Handler: keep them for the report. The module stays
// stopped until BB3+ resets it.
void fault_on_hard_fault(const uint32_t *frame) __attribute__((noreturn));
void fault_on_nmi(void) __attribute__((noreturn));
// reset, pc, lr and fault
void fault_get_diag(hw_diag_t *diag);

////////////////////////////////////////////////////////////////////////////////
// mcu.c: the supply and the temperature of the MCU

void mcu_init(void);
// vdda and temperature
void mcu_get_diag(hw_diag_t *diag);

#endif // BOARD_H
