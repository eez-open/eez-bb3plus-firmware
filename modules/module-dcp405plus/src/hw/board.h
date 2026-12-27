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

#ifndef BOARD_H
#define BOARD_H

// The board part of the DCP405+ firmware, only in src/hw/ and main.c: the HAL
// handles, the drivers and the links with BB3+. The files in src/hw/
// implement hw.h on the board, the simulator doesn't compile them: it has its
// own versions of the functions of hw.h.

#include "main.h"

#include "../module.h"
#include "../hw.h"
#include "ADS131A04/ADS131A04.h"

////////////////////////////////////////////////////////////////////////////////
// Configuration

// timeout for the blocking SPI3 transfers (IOEXP and DAC)
#define SPI_TIMEOUT 10

////////////////////////////////////////////////////////////////////////////////
// HAL handles (main.c)

extern SPI_HandleTypeDef hspi1;
extern SPI_HandleTypeDef hspi2;
extern SPI_HandleTypeDef hspi3;

extern I2C_HandleTypeDef hi2c1;

extern TIM_HandleTypeDef htim6;

////////////////////////////////////////////////////////////////////////////////
// The state shared by the files of src/hw/ (defined in board.c)

typedef struct {
    // the codes the DACs output (dac.c)
    uint16_t u_dac;
    uint16_t i_dac;

    // measured ADC readings per second, for DIAG:INFO:ADC? (the runtime
    // measures the rate for BB3+ by itself)
    uint32_t measured_reading_rate;

    // CPU load in the last second (permille of the CPU cycles) and the ADC
    // capture counters, see update_measurements(), DIAG:INFO:CPU? and ADC?
    struct {
        uint16_t adc_isr;
        uint16_t usb_isr;
        uint16_t usb_build;
        uint32_t loops_per_second;
        uint32_t longest_loop_us;
        uint32_t usb_frames_per_second;
        uint32_t adc_busy;
        uint32_t adc_errors;
        uint32_t adc_stalls;
    } diag;
} global_vars_t;

extern global_vars_t global_vars;

////////////////////////////////////////////////////////////////////////////////
// Links with BB3+: SPI1 (spi.c) and USB CDC (usb.c). The wire format is in
// "Links" ("SPI", "USB CDC") and "Frames" in docs/module_protocol.md. The
// runtime builds and handles the frames (protocol.c), spi.c and usb.c only
// move them.

// SPI frame size. The CRC-8 byte after the frame is appended and checked by
// the SPI1 hardware CRC unit (polynomial 0x107, all zero init, see
// MX_SPI1_Init), so the DMA transfer length is FRAME_SIZE.
#define FRAME_SIZE 1024

////////////////////////////////////////////////////////////////////////////////
// IOEXP PCAL9722 pins

// output port 0
#define OUTPUT_AUX_ISET_SW   (1 << 0)
#define OUTPUT_AUX_USET_SW   (1 << 1)
#define OUTPUT_CC_LED_OUT    (1 << 2)
#define OUTPUT_CV_LED_OUT    (1 << 3)
#define OUTPUT_SET_DP        (1 << 4)
#define OUTPUT_RSENSE        (1 << 5)
#define OUTPUT_CURR_HI       (1 << 6)
#define OUTPUT_CURR_LO       (1 << 7)

// output port 1
#define OUTPUT_OE_TRIG       (1 << 0)
#define OUTPUT_TEMP_CS       (1 << 1)
#define OUTPUT_OE_LED_RED    (1 << 2)
#define OUTPUT_OE_LED_GREEN  (1 << 3)
#define OUTPUT_DUTY_100      (1 << 4)
#define OUTPUT_PREG_OE       (1 << 5)
#define OUTPUT_RESERVED_1    (1 << 6)
#define OUTPUT_OVP_EN        (1 << 7)

// input port 2
#define INPUT_RSENSE_ERR     (1 << 0)
#define INPUT_PWRGOOD        (1 << 1)
#define INPUT_CC_ACTIVE      (1 << 2)
#define INPUT_CV_ACTIVE      (1 << 3)
#define INPUT_OVP_FAULT      (1 << 4)
#define INPUT_RESERVED_1     (1 << 5)

////////////////////////////////////////////////////////////////////////////////
// board.c, called from main.c: the drivers and the links, around module_init
// and module_tick (module.c)

void board_init(void);
void board_tick(void);

////////////////////////////////////////////////////////////////////////////////
// hw.c, besides the hw_... functions of hw.h

// From the main loop, after ioexp_tick: the LEDs.
void hw_tick(void);

////////////////////////////////////////////////////////////////////////////////
// spi.c

void spi_init(void);
void spi_tick(void);

////////////////////////////////////////////////////////////////////////////////
// usb.c

void usb_init(void);
void usb_tick(void);
// the frames sent over USB so far, for DIAG:INFO:CPU?
uint32_t usb_get_frame_count(void);
// the frames dropped so far because the host didn't take them in time, for
// DIAG:INFO:CPU?
uint32_t usb_get_tx_timeouts(void);
// CPU cycles spent in the USB interrupt and in building the frames so far
void usb_get_cycles(uint32_t *isr_cycles, uint32_t *build_cycles);
void usb_on_irq_cycles(uint32_t cycles);

////////////////////////////////////////////////////////////////////////////////
// adc.c

// Size of one reading in the ring of the captured readings: U_mon and I_mon,
// each signed 24-bit little endian
#define ADC_READING_SIZE (2 * 3)

// sps: the data rate, an ADS131_Sps value; the device is brought up by
// adc_power_up (analog.c)
void adc_init(uint32_t sps);
// the isolated side has power: the device is set up and the capture starts,
// false if the device didn't answer
bool adc_power_up(void);
// the isolated side lost its power: the capture stops, the readings are
// counted by the time (invalid)
void adc_power_down(void);
uint32_t adc_get_readings_taken(void);
uint32_t adc_get_oldest_reading(void);
bool adc_get_reading(uint32_t seq, int32_t *u_mon, int32_t *i_mon);
// average of the valid ADC values (signed 24-bit full scale) since the last
// call
bool adc_read_mon(float *u_mon, float *i_mon);
// the position of the DIB_SYNC pulse in the readings, called from its
// interrupt (hw_mon_sync_position)
uint32_t adc_get_sync_position(float *fraction);
uint32_t adc_get_rate(void);
bool adc_rate_switch_begin(uint32_t sps, uint32_t *reading);
void adc_rate_switch_end(void);
void adc_tick(void);
void adc_drdy_irq(void);
void adc_spi_irq(void);
void adc_get_diag(uint32_t *busy, uint32_t *errors, uint32_t *stalls, uint32_t *isr_cycles);
void adc_get_rate_diag(uint32_t *switches, uint32_t *errors);

////////////////////////////////////////////////////////////////////////////////
// dac.c, besides the hw_... functions of channel.h

// the DAC at 0, at every power-up of the isolated side
void dac_init(void);
void dac_start(void);

////////////////////////////////////////////////////////////////////////////////
// ioexp.c

// sets up the IOEXP, true if it answered: its configuration read back as
// written (analog.c, as long as it doesn't)
bool ioexp_init(void);
// From the main loop: reads the inputs, writes the outputs again after a
// failed write.
void ioexp_tick(void);
// the IOEXP answered at the last ioexp_init
bool ioexp_is_ok(void);
// Reads the configuration again, true if it is still the written one: after a loss
// of its power, too short for PWRGOOD, all its pins are inputs. conf: port 0 in the
// highest of the 3 bytes.
bool ioexp_check(uint32_t *conf);
// IOEXP=OK|NOT_FOUND CONF=<read back> IN=<input port> OUT=<output ports>
// (DIAGnostic:INFOrmation:REGS?)
void ioexp_diag_line(char *buffer, size_t size);
// Output port 0 or 1: the bits in mask get the values in bits, the port is
// written if it changed.
void ioexp_set_outputs(uint8_t port, uint8_t mask, uint8_t bits);
// input port 2, as read by the last ioexp_tick
uint8_t ioexp_get_inputs(void);
// OVP_FAULT (latched) was low at a read of the input port since the last call
bool ioexp_take_ovp_fault(void);

////////////////////////////////////////////////////////////////////////////////
// analog.c: the power of the isolated side (IOEXP, ADC, DAC, temperature
// sensor), which comes with the AC power of the module

// at the start: waits a while for the power, so the channel starts with it
void analog_init(void);
// From the main loop, after ioexp_tick.
void analog_tick(void);
// the power is good and the parts are set up
bool analog_is_up(void);
// the ADC didn't answer at the last power-up
bool analog_failed(void);
// ANALOG=UP|POWERING|DOWN POWER_UPS=<n> FAILED=<n> (DIAGnostic:INFOrmation:REGS?)
void analog_diag_line(char *buffer, size_t size);

////////////////////////////////////////////////////////////////////////////////
// fault.c: why the MCU was reset

// The first step of the start (main.c).
void fault_init(void);
// From HardFault_Handler (stm32h5xx_it.c), with the registers that the exception put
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

////////////////////////////////////////////////////////////////////////////////
// spi3.c: SPI3 is shared by the IOEXP and the DAC, each sets it up for itself
// before a transfer.

void spi3_select_ioexp(void);
void spi3_select_temp_sensor(void);
void spi3_select_dac(void);

#endif // BOARD_H
