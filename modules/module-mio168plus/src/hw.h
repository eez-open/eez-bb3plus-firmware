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

#ifndef HW_H
#define HW_H

// The boundary to the hardware: the code of src/ reaches the hardware only
// through these functions. src/hw/ implements them on the board and
// src/simulator/hw_sim.c in the simulator. The hardware calls back into src/:
// the ADC interrupt puts the readings to readings.c (readings_set, ...), the
// TIM7 interrupt calls funcgen_on_sample() (funcgen.h).

#include <stdbool.h>
#include <stdint.h>

#include <bb3-module.h>

// The memory barrier between the ADC interrupt and the main loop (readings.c):
// the DMB instruction, as __DMB() of CMSIS. In the simulator the readings are
// taken in the thread that reads them.
#ifdef BB3_MODULE_SIMULATOR
#define MEMORY_BARRIER()
#else
#define MEMORY_BARRIER() __asm volatile("dmb 0xF" ::: "memory")
#endif

////////////////////////////////////////////////////////////////////////////////
// hw/board.c

// milliseconds, wraps around
uint32_t hw_tick_ms(void);
void hw_delay_ms(uint32_t ms);
// the unique device ID of the MCU
void hw_get_unique_id(uint32_t id[3]);

// TIM4 (PWM) and TIM7 (function generator) clock
#define APB1_TIMER_CLOCK 90000000U

////////////////////////////////////////////////////////////////////////////////
// hw/cs.c

// The function generator timer interrupt (funcgen_tim7.c) writes to the DACs
// and DOUT on SPI4, so the main loop locks the IO (SPI3, SPI4, chip select
// decoder) for each transfer: the timer interrupt is masked while locked and
// runs right after. Nested locks are allowed, the lock is not needed (and
// does nothing) in the interrupt.
void hw_io_lock(void);
void hw_io_unlock(void);

////////////////////////////////////////////////////////////////////////////////
// hw/afe3/adc.c - ADC ADS131E04 on SPI3

// The readings are signed, of ADC_RAW_BITS bits at every rate (the 16 bits of
// the faster rates are the top ones). The raw value of the full scale.
#define ADC_RAW_BITS 24
#define ADC_FULL_SCALE (1 << (ADC_RAW_BITS - 1))

// The ADC data rate, switched from the main loop for the field sample
// streams (streams.c): AIN_READINGS_PER_SECOND, AIN_MID_READINGS_PER_SECOND
// or AIN_MAX_READINGS_PER_SECOND readings per second. begin true: the ADC is
// switched, *reading is the first reading at the new rate (the time base
// continues, the conversions in between are invalid readings), the IO stays
// locked and DRDY masked until end, so readings.c and the streams can take
// the new rate before the next reading. begin false: no switch, the rate
// stays and the readings go on, end is not called. If the ADC has stopped or
// starts again (adc_restart), begin is true and it starts at the new rate. The
// same contract as hw_mon_rate_switch_begin/_end of DCP405+.
bool hw_adc_rate_switch_begin(uint32_t rate, uint32_t *reading);
void hw_adc_rate_switch_end(void);
// the format of the readings at the rate: 24 bits at AIN_READINGS_PER_SECOND,
// 16 bits at the faster rates
bb3_sample_format_t hw_adc_get_raw_format(uint32_t rate);
// Sets the PGA gain (1, 2, 4, 8 or 12) of the channel (0 .. 3). A gain set
// while the ADC isn't started, or that couldn't be written, is written at its
// (next) start, no readings until then. Returns false if invalid.
bool hw_adc_set_gain(uint8_t channel, uint8_t gain);
// Number of the ADC conversions so far (the reading numbers of readings.c).
uint32_t hw_adc_get_conversion_count(void);
// The part (0 .. 1) of the conversion in progress done, from the last DRDY
// (DRDY interrupt priority).
float hw_adc_get_conversion_fraction(void);

////////////////////////////////////////////////////////////////////////////////
// hw/din.c - IO expander PCAL9714 IOEXP1: digital inputs (port 0), DIN
// settings, sensor bias and AFE identification (port 1)

// port 1 outputs
#define IOEXP1_SLOW_DIN  (1 << 0) // DIN1, DIN2 low pass filter on
#define IOEXP1_LEVEL_DIN (1 << 1) // DIN high threshold
#define IOEXP1_BIAS_EN   (1 << 2) // +15 V / -15 V on PWM1 / PWM2 pins
#define IOEXP1_OUTPUTS_MASK (IOEXP1_SLOW_DIN | IOEXP1_LEVEL_DIN | IOEXP1_BIAS_EN)
// port 1 inputs
#define IOEXP1_AFE_ID0   (1 << 3)
#define IOEXP1_AFE_ID1   (1 << 4)
#define IOEXP1_DAC_ALARM (1 << 5) // DAC7760 alarm (open drain, low active)

// The state of all eight inputs (bit 0 - DIN1), for MEASure:DIGital:BYTE?
// and the field din: while the ADC converts, the state read at the end of
// the last window (readings_get_din), otherwise read now. Returns false on
// SPI error.
bool hw_din_read(uint8_t *state);
// Sets port 1 outputs (IOEXP1_SLOW_DIN, ...), returns false on SPI error.
bool hw_ioexp1_set_outputs(uint8_t outputs);
uint8_t hw_ioexp1_get_outputs(void);
// One port 1 output, written only if it changes. Returns false on SPI
// error.
bool hw_ioexp1_set_output(uint8_t output, bool on);
bool hw_ioexp1_get_output(uint8_t output);
// Reads port 1 (IOEXP1_AFE_ID0, ...), returns false on SPI error.
bool hw_ioexp1_read_inputs(uint8_t *inputs);

////////////////////////////////////////////////////////////////////////////////
// hw/dout.c - digital outputs, high-side switch TLE75008. The state the
// outputs should have is in funcgen.c (dout_set_fixed_state).

// Sets all eight outputs (bit 0 - DOUT1), returns false on SPI error.
bool hw_dout_write(uint8_t state);
// the state written last
uint8_t hw_dout_get(void);

////////////////////////////////////////////////////////////////////////////////
// hw/dac.c - analog outputs: DAC7760 (AOUT1, AOUT2) and DAC7563 (AOUT3, AOUT4)
// on SPI4

#define DAC7760_REG_DATA    0x01
#define DAC7760_REG_CONTROL 0x55
#define DAC7760_REG_RESET   0x56
#define DAC7760_REG_CONFIG  0x57

// DAC7760_REG_CONTROL bits
#define DAC7760_CONTROL_OUTEN (1 << 12)
// output range (bits 2:0, DAC7760_RANGE_...)
#define DAC7760_CONTROL_RANGE_MASK 0x07
#define DAC7760_RANGE_0_5V    0
#define DAC7760_RANGE_0_10V   1
#define DAC7760_RANGE_PM5V    2
#define DAC7760_RANGE_PM10V   3
#define DAC7760_RANGE_4_20MA  5
#define DAC7760_RANGE_0_20MA  6
#define DAC7760_RANGE_0_24MA  7

// Writes the register of the DAC7760 (0 - AOUT1, 1 - AOUT2), returns false
// on SPI error.
bool hw_dac7760_write(uint8_t dac, uint8_t reg, uint16_t value);

// Enables the internal 2.5 V reference and sets the gain to 1, returns false
// on SPI error.
bool hw_dac7563_init(void);
// Writes and updates the 12-bit code of the DAC7563 channel (0 - AOUT3, 1 -
// AOUT4), returns false on SPI error.
bool hw_dac7563_write(uint8_t channel, uint16_t code);

////////////////////////////////////////////////////////////////////////////////
// hw/pwm_tim4.c - PWM1, PWM2 outputs, TIM4 CH1 and CH2. Both channels share
// the timer, so they have the same frequency.

// Sets TIM4 prescaler, period (ARR) and CH1, CH2 pulses (CCR, 0 - always low,
// period + 1 - always high).
void hw_pwm_tim4_write(uint16_t prescaler, uint16_t period, uint32_t pulse1, uint32_t pulse2);

////////////////////////////////////////////////////////////////////////////////
// hw/eeprom.c - EEPROM M24C32 (4 KB) on I2C1

#define HW_EEPROM_SIZE 4096
#define HW_EEPROM_PAGE_SIZE 32
// the last page, for the write test of diag.c
#define HW_EEPROM_TEST_PAGE (HW_EEPROM_SIZE - HW_EEPROM_PAGE_SIZE)

// Return false on I2C error. Writes are split into pages and wait for the
// end of each page write (up to 5 ms per page).
bool hw_eeprom_read(uint16_t address, void *data, uint16_t size);
bool hw_eeprom_write(uint16_t address, const void *data, uint16_t size);

////////////////////////////////////////////////////////////////////////////////
// hw/funcgen_tim7.c - function generator sample timer, TIM7 update interrupt
// at FUNCGEN_SAMPLE_RATE calls funcgen_on_sample()

// Starts or stops the interrupt.
void hw_funcgen_tim7_enable(bool enable);

////////////////////////////////////////////////////////////////////////////////
// hw/afe3/ioexp.c - AFE3 IO expander PCAL9714

// port 0 outputs
#define AFE3_IOEXP_USEL1_3     (1 << 0)
#define AFE3_IOEXP_USEL20_3    (1 << 1)
#define AFE3_IOEXP_USEL100_3   (1 << 2)
#define AFE3_IOEXP_USEL_1      (1 << 3)
#define AFE3_IOEXP_ISEL_LOW_4  (1 << 4)
#define AFE3_IOEXP_ISEL_MID_4  (1 << 5)

// Configures port 0 outputs (all zero), returns false if the IOEXP doesn't
// respond.
bool hw_afe3_ioexp_init(void);
// Sets port 0 outputs (AFE3_IOEXP_...), returns false on SPI error.
bool hw_afe3_ioexp_set_outputs(uint8_t outputs);
uint8_t hw_afe3_ioexp_get_outputs(void);

// port 1 inputs: AMC3330 (AIN1) and AMC3301 (AIN2) DIAG outputs, open drain,
// low - fault
#define AFE3_IOEXP_DIAG_1 (1 << 0)
#define AFE3_IOEXP_DIAG_2 (1 << 1)

// Reads port 1 DIAG inputs (AFE3_IOEXP_DIAG_...), returns false on SPI
// error.
bool hw_afe3_ioexp_read_diag(uint8_t *diag);

////////////////////////////////////////////////////////////////////////////////
// hw/afe3/relay.c - AFE3 relay driver TLE75004

// outputs
#define AFE3_RELAY_ISEL5_2  (1 << 0)
#define AFE3_RELAY_ISEL5_4  (1 << 1)
#define AFE3_RELAY_ISEL_2   (1 << 2)
#define AFE3_RELAY_ISEL_4   (1 << 3)

// Resets the relay driver (all outputs off), returns false if it doesn't
// respond.
bool hw_afe3_relay_init(void);
// Sets outputs (AFE3_RELAY_...), returns false on SPI error.
bool hw_afe3_relay_set_outputs(uint8_t outputs);
uint8_t hw_afe3_relay_get_outputs(void);

////////////////////////////////////////////////////////////////////////////////
// What only the hardware knows about its state, for diag.c

// The last reset of the MCU (hw/fault.c), the values of the field diag.reset
typedef enum {
    HW_RESET_POWER,    // power-on or a brown-out
    HW_RESET_PIN,      // the reset line of BB3+
    HW_RESET_SOFTWARE, // the MCU itself, e.g. after a firmware update
    HW_RESET_CRASH     // the firmware crashed before it, see pc, lr and fault
} hw_reset_t;

typedef struct {
    // The chips on SPI4, up to amplifier_faults. They are read only at
    // AIN_READINGS_PER_SECOND and stay as they were at the faster rates, where a
    // transfer costs ADC readings. After an IO reset they are read once at any rate.

    // IOEXP1: its configuration reads back as written; din_conf is what was read,
    // port 0 in the high byte, port 1 has 6 pins
    bool din_ok;
    uint16_t din_conf;
    // the alarm of a DAC7760: an open current loop or too hot
    bool dac_alarm;
    // the switch of the digital outputs answers
    bool dout_ok;
    // the AFE3+, false and 0 without it: its IOEXP as IOEXP1, the relay driver
    // answers, the fault outputs of the isolated amplifiers (bit 0 - AIN1, bit 1 -
    // AIN2)
    bool afe_ioexp_ok;
    uint16_t afe_ioexp_conf;
    bool afe_relays_ok;
    uint8_t amplifier_faults;

    // the ADC didn't take its registers at the last start
    bool adc_failed;
    // since the start: the readings lost, and how many times the ADC stopped
    // converting and was started again
    uint32_t adc_lost;
    uint32_t adc_restarts;

    // the supply of the MCU (V) and its temperature (oC), measured with its
    // internal reference, NAN if not measured
    float vdda;
    float temperature;

    hw_reset_t reset;
    // HW_RESET_CRASH: the program counter, the link register and the fault status
    // register (CFSR)
    uint32_t pc;
    uint32_t lr;
    uint32_t fault;

    // the main loop: the passes per second and the longest pass (us) in the last
    // second
    uint32_t loops_per_second;
    uint32_t longest_loop_us;
} hw_diag_t;

// Reads the chips and measures the supply, takes less than 1 ms.
void hw_get_diag(hw_diag_t *diag);

#endif // HW_H
