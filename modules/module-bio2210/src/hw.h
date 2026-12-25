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

#ifndef HW_H
#define HW_H

// The boundary to the hardware: the code of src/ reaches the hardware only
// through these functions. src/hw/ implements them on the board and
// src/simulator/hw_sim.c in the simulator. The hardware calls back into src/:
// the ADC interrupt or the DMA puts the readings to readings.c, the TIM7 interrupt
// calls funcgen_on_sample() (funcgen.h).

#include <stdbool.h>
#include <stdint.h>

#include "module.h"

////////////////////////////////////////////////////////////////////////////////
// hw/board.c

// milliseconds, wraps around
uint32_t hw_tick_ms(void);
// waits, only for the short waits of the drivers
void hw_delay_us(uint32_t us);
// the unique device ID of the MCU
void hw_get_unique_id(uint32_t id[3]);

// The last reset of the MCU (hw/fault.c).
typedef enum {
    HW_RESET_POWER,      // power-on or a brown-out
    HW_RESET_PIN,        // the reset line of BB3+
    HW_RESET_SOFTWARE,   // the module itself, e.g. after a firmware update
    HW_RESET_WATCHDOG,
    HW_RESET_HARD_FAULT, // the firmware crashed, see pc, lr and fault
    HW_RESET_CLOCK_LOST  // the 10 MHz clock of BB3+ stopped
} hw_reset_t;

// What only the hardware knows about its state, for diag.c.
typedef struct {
    // The MCU runs from the 10 MHz clock of BB3+. false: from its internal
    // oscillator, the clock was not there at the start.
    bool external_clock;
    // The first step of the start that failed: its number (from 1, 0 if none)
    // and its name (a peripheral, e.g. "I2C1", NULL if none), and how many did.
    // The steps are in main.c (init_steps), the Diagnostics page of the project
    // has the same list (the variable INIT_STEPS).
    uint8_t failed_init;
    const char *failed_init_name;
    uint8_t num_failed_inits;

    hw_reset_t reset;
    // HW_RESET_HARD_FAULT: the program counter, the link register and the fault
    // status register (CFSR)
    uint32_t pc;
    uint32_t lr;
    uint32_t fault;

    // the analog supply of the MCU (V) and its temperature (oC), measured with
    // its internal reference by ADC1; NAN until measured
    float vdda;
    float temperature;

    // the main loop: the passes per second and the longest pass (us) in the
    // last second
    uint32_t loops_per_second;
    uint32_t longest_loop_us;
} hw_diag_t;

void hw_get_diag(hw_diag_t *diag);

////////////////////////////////////////////////////////////////////////////////
// hw/adc.c - the analog inputs: the multiplexer (TMUX4051) and ADC2

// A reading is one conversion of each input that is on. The timer TIM6 starts the
// conversions, so many per second:
//
//   HW_ADC_SCAN_RATE    two inputs or more, shared by them. After each conversion the
//                       multiplexer goes to the next input, which has the rest of the
//                       period (~280 us) to settle.
//   HW_ADC_SINGLE_RATE  one input, or none: the multiplexer stays
//   HW_ADC_FAST_RATE_1  Fast ADC: one input. The DMA puts the readings in the memory
//   HW_ADC_FAST_RATE_2  (readings.h), the digital inputs are not read with them.
#define HW_ADC_SCAN_RATE 3200U
#define HW_ADC_SINGLE_RATE 125000U
#define HW_ADC_FAST_RATE_1 250000U
#define HW_ADC_FAST_RATE_2 500000U

// The raw values: the average of 32 conversions of 12 bits (8 of them at
// HW_ADC_SINGLE_RATE and HW_ADC_FAST_RATE_1, 4 at HW_ADC_FAST_RATE_2) in 1/8 of a bit,
// 0 .. HW_ADC_RAW_MAX. Value HW_ADC_FULL_SCALE would be the reference voltage of the ADC.
#define HW_ADC_RAW_BITS 16
#define HW_ADC_FULL_SCALE 32768
#define HW_ADC_RAW_MAX (4095 * 8)
// The conversions give the raw values shifted right by so many bits: the sum of 4
// conversions is in 1/4 of a bit.
#define HW_ADC_GET_RAW_SHIFT(rate) ((rate) == HW_ADC_FAST_RATE_2 ? 1 : 0)

// Starts the readings of the inputs, bit 0 - AIN1, after readings_start for them. rate:
// one of the rates above.
void hw_adc_start(uint8_t inputs, uint32_t rate);
// From the main loop: counts the readings that the DMA has put in the memory
// (readings_set_taken).
void hw_adc_tick(void);
// Another set of inputs or another rate. The begin stops the readings and returns the
// number of the next one, the end starts them again (after readings_start).
uint32_t hw_adc_change_inputs_begin(void);
void hw_adc_change_inputs_end(uint8_t inputs, uint32_t rate);
// The position of the sync pulse in the readings, called from its interrupt
// (get_sync_position of bb3_streams_callbacks_t).
uint32_t hw_adc_get_sync_position(float *fraction);

////////////////////////////////////////////////////////////////////////////////
// hw/dac.c - the analog outputs, DAC1 of the MCU

#define HW_DAC_CODE_MAX 4095

// also from the function generator interrupt
void hw_dac_write(uint8_t aout, uint16_t code);

////////////////////////////////////////////////////////////////////////////////
// hw/pins.c - the digital inputs and outputs

// all eight inputs, bit 0 - DIN1; also from an interrupt
uint8_t hw_din_read(void);

// The state of the outputs, bit 0 - DOUT1. An output with another function than
// HW_PIN_GPIO keeps it and gets the state when it is HW_PIN_GPIO again. Also from
// the function generator interrupt.
void hw_dout_write(uint8_t state);

typedef enum {
    HW_PIN_GPIO,
    HW_PIN_PWM,   // DOUT4 .. DOUT7: PWM1 .. PWM4
    HW_PIN_CLOCK, // DOUT6
    HW_PIN_UART,  // DOUT1
    HW_PIN_SPI    // DOUT2, DOUT3
} hw_pin_function_t;

// Sets the function of the output pin (0 - DOUT1).
void hw_pin_set_function(uint8_t pin, hw_pin_function_t function);

// The over-voltage clamp of the digital lines conducts: a voltage above +VIO is
// connected to one of them.
bool hw_is_clamped(void);

////////////////////////////////////////////////////////////////////////////////
// hw/pwm.c - the PWM timers and the clock output

// PWM1, PWM2 and PWM3 are on TIM1, PWM4 is on TIM5
#define HW_PWM_TIMER1_NUM_CHANNELS 3
#define HW_PWM_CLOCK 250000000U
// TIM1 is a 16-bit timer
#define HW_PWM_TIMER1_MAX_PERIOD 65535U

// The period in the timer ticks (HW_PWM_CLOCK / prescaler), and the ticks the
// output is high, 0 .. period.
void hw_pwm_timer1_write(uint32_t prescaler, uint32_t period, const uint32_t pulse[HW_PWM_TIMER1_NUM_CHANNELS]);
void hw_pwm_timer5_write(uint32_t period, uint32_t pulse);

// The clock output: HW_CLOCK_OUTPUT_SOURCE / divider, 0 - off. Only with the
// 10 MHz clock of BB3+ (hw_diag_t.external_clock).
#define HW_CLOCK_OUTPUT_SOURCE 10000000U
#define HW_CLOCK_OUTPUT_MIN_DIVIDER 3 // the output buffer goes to ~3.5 MHz
#define HW_CLOCK_OUTPUT_MAX_DIVIDER 15
void hw_clock_output_write(uint8_t divider);

////////////////////////////////////////////////////////////////////////////////
// hw/funcgen_timer.c - function generator sample timer, TIM7 update interrupt
// at FUNCGEN_SAMPLE_RATE calls funcgen_on_sample()

// Starts or stops the interrupt.
void hw_funcgen_timer_enable(bool enable);
// Masks the interrupt while the main loop changes what it uses.
void hw_funcgen_timer_lock(void);
void hw_funcgen_timer_unlock(void);

////////////////////////////////////////////////////////////////////////////////
// hw/i2c.c - I2C1: the I/O expander and the EEPROM of the module, and the SCL
// and SDA pins of the front panel, all on the same bus

typedef enum {
    HW_I2C_OK,
    HW_I2C_NO_ANSWER, // no device acknowledged the address
    HW_I2C_REFUSED,   // the device answered the address, but not a data byte
    HW_I2C_LINE_LOW,  // SCL or SDA is held low, nothing works on the bus
    HW_I2C_BUS_ERROR, // lost arbitration: SDA was low when the module let it high
    HW_I2C_TIMEOUT    // SCL held low for too long in a transfer
} hw_i2c_result_t;

// Writes tx_size bytes and reads rx_size bytes, with a repeated start between
// them. With neither it only checks whether a device answers. address: 7 bits.
// A device that holds SDA low in the middle of a byte is clocked out first
// (nine SCL pulses), HW_I2C_LINE_LOW only if that doesn't help.
#define HW_I2C_MAX_SIZE 255
hw_i2c_result_t hw_i2c_transfer(uint8_t address, const uint8_t *tx, uint16_t tx_size, uint8_t *rx, uint16_t rx_size);

// 400 kHz (fast) or 100 kHz
void hw_i2c_set_fast(bool fast);
// the lines as they are now, false: low
void hw_i2c_get_lines(bool *scl, bool *sda, bool *smba);

////////////////////////////////////////////////////////////////////////////////
// hw/uart.c - USART1 on DOUT1 (TX) and DIN1 (RX)

typedef enum {
    HW_UART_PARITY_NONE,
    HW_UART_PARITY_EVEN,
    HW_UART_PARITY_ODD
} hw_uart_parity_t;

#define HW_UART_TX_SIZE 512  // a power of 2
#define HW_UART_RX_SIZE 1024 // a power of 2

typedef struct {
    // received bytes with an error, and the ones lost because nobody read them
    uint32_t framing_errors;
    uint32_t parity_errors;
    uint32_t lost;
} hw_uart_errors_t;

// Both buffers are emptied. Returns false if the UART can't be set up so.
bool hw_uart_start(uint32_t baud, hw_uart_parity_t parity, uint8_t stop_bits);
void hw_uart_stop(void);
// Returns false if there is no room for all the bytes (none is sent).
bool hw_uart_write(const uint8_t *data, uint16_t size);
uint16_t hw_uart_get_received(void);
uint16_t hw_uart_read(uint8_t *data, uint16_t size);
void hw_uart_get_errors(hw_uart_errors_t *errors);

////////////////////////////////////////////////////////////////////////////////
// hw/spi_master.c - SPI3 on DOUT2 (SCK), DOUT3 (MOSI) and DIN2 (MISO)

// The clock of SPI3 is HW_SPI_CLOCK / (2 << prescaler), prescaler 5 .. 7
#define HW_SPI_CLOCK 125000000U
#define HW_SPI_MIN_PRESCALER 5 // 1.95 MHz, the inputs and outputs go to ~3 MHz
#define HW_SPI_MAX_PRESCALER 7 // 488 kHz

// mode: the SPI mode, 0 .. 3
bool hw_spi_start(uint8_t prescaler, uint8_t mode);
void hw_spi_stop(void);
bool hw_spi_transfer(const uint8_t *tx, uint8_t *rx, uint16_t size);

#endif // HW_H
