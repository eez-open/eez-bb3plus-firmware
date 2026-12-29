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

#include <stdio.h>
#include <string.h>

#include "../channel.h"

////////////////////////////////////////////////////////////////////////////////
// Hardware of the power channel core (channel.h) on the STM32: IOEXP outputs
// and inputs (ioexp.c), the LEDs, ADC, EEPROM. The DAC functions are in
// dac_output.c.

uint32_t hw_tick_ms(void) {
    return HAL_GetTick();
}

// DWT cycle counter, accumulated (it wraps around in seconds). board_init
// starts it from 0.
uint32_t hw_tick_us(void) {
    static uint32_t last_cycles;
    static uint32_t remainder;
    static uint32_t us;

    uint32_t cycles = DWT->CYCCNT;
    uint32_t cycles_per_us = SystemCoreClock / 1000000U;
    remainder += cycles - last_cycles;
    last_cycles = cycles;
    us += remainder / cycles_per_us;
    remainder %= cycles_per_us;
    return us;
}

////////////////////////////////////////////////////////////////////////////////
// Output enable: OE_TRIG, PREG_OE and the green OE LED. SET_DP (active low,
// the down programmer) doesn't follow the output enable: it is low also with
// the output off, and high only while the down programmer is disabled
// (hw_set_dp_enable, channel.c decides when).

// with the output LED: green, red while coupled (hw_set_coupled_led)
#define OE_OUTPUTS (OUTPUT_OE_TRIG | OUTPUT_PREG_OE)
#define OE_LEDS (OUTPUT_OE_LED_GREEN | OUTPUT_OE_LED_RED)

static bool output_enabled;
static bool coupled_led;

static uint8_t oe_led(void) {
    return coupled_led ? OUTPUT_OE_LED_RED : OUTPUT_OE_LED_GREEN;
}

void hw_set_output_enable(bool enable) {
    ioexp_set_outputs(1, OE_OUTPUTS | OE_LEDS, enable ? OE_OUTPUTS | oe_led() : 0);
    output_enabled = enable;
}

void hw_set_dp_enable(bool enable) {
    ioexp_set_outputs(0, OUTPUT_SET_DP, enable ? 0 : OUTPUT_SET_DP);
}

void hw_set_coupled_led(bool coupled) {
    coupled_led = coupled;
    if (output_enabled) {
        ioexp_set_outputs(1, OE_LEDS, oe_led());
    }
}

// ~DIB_FAULT (PA10) stays as main.c sets it, driven low on the boards with the
// STM32H503, released (open drain) on r4B5, until it is open drain with an EXTI on the
// falling edge on all of them (the hardware step of the coupling plan): until then the
// module neither pulls nor reads it.
void hw_set_dib_fault(bool pull_low) {
    (void)pull_low;
}

bool hw_take_dib_fault_edge(void) {
    return false;
}

////////////////////////////////////////////////////////////////////////////////
// The other IOEXP outputs

void hw_set_current_range(uint8_t range) {
    ioexp_set_outputs(0, OUTPUT_CURR_HI | OUTPUT_CURR_LO, range == CH_CURRENT_RANGE_LOW ? OUTPUT_CURR_LO : OUTPUT_CURR_HI);
}

void hw_set_current_range_off(void) {
    ioexp_set_outputs(0, OUTPUT_CURR_HI | OUTPUT_CURR_LO, 0);
}

void hw_set_ovp_enable(bool enable) {
    ioexp_set_outputs(1, OUTPUT_OVP_EN, enable ? OUTPUT_OVP_EN : 0);
}

void hw_set_remote_sense(bool enable) {
    ioexp_set_outputs(0, OUTPUT_RSENSE, enable ? OUTPUT_RSENSE : 0);
}

// one write: the two switches are never on together
void hw_set_remote_programming(uint8_t rprog) {
    ioexp_set_outputs(0, OUTPUT_AUX_USET_SW | OUTPUT_AUX_ISET_SW,
        rprog == CH_RPROG_VOLTAGE ? OUTPUT_AUX_USET_SW : rprog == CH_RPROG_CURRENT ? OUTPUT_AUX_ISET_SW : 0);
}

////////////////////////////////////////////////////////////////////////////////
// IOEXP inputs, read by ioexp_tick()

bool hw_is_cc_active(void) {
    return (ioexp_get_inputs() & INPUT_CC_ACTIVE) != 0;
}

bool hw_is_cv_active(void) {
    return (ioexp_get_inputs() & INPUT_CV_ACTIVE) != 0;
}

// only with the isolated side set up (analog.c)
bool hw_is_power_good(void) {
    return analog_is_up() && (ioexp_get_inputs() & INPUT_PWRGOOD) != 0;
}

// active low
bool hw_is_rsense_error(void) {
    return (ioexp_get_inputs() & INPUT_RSENSE_ERR) == 0;
}

// active low, latched in the IOEXP
bool hw_take_ovp_fault(void) {
    return ioexp_take_ovp_fault();
}

bool hw_is_test_ok(void) {
    return !analog_failed();
}

////////////////////////////////////////////////////////////////////////////////
// The LEDs

void hw_tick(void) {
    // CC and CV while the output is enabled
    uint8_t leds = 0;
    if (output_enabled && hw_is_cc_active()) {
        leds |= OUTPUT_CC_LED_OUT;
    }
    if (output_enabled && hw_is_cv_active()) {
        leds |= OUTPUT_CV_LED_OUT;
    }
    ioexp_set_outputs(0, OUTPUT_CC_LED_OUT | OUTPUT_CV_LED_OUT, leds);

#ifdef ACT_LED_Pin
    // the activity LED (not on r4B5) blinks while the power is good
    bool act_led = HAL_GetTick() % 1000 < 500 && hw_is_power_good();
    HAL_GPIO_WritePin(ACT_LED_GPIO_Port, ACT_LED_Pin, act_led ? GPIO_PIN_SET : GPIO_PIN_RESET);
#endif
}

////////////////////////////////////////////////////////////////////////////////
// ADC, see adc_read_mon() in adc.c

bool hw_read_mon(float *u_mon, float *i_mon) {
    float u, i;
    if (!adc_read_mon(&u, &i)) {
        return false;
    }
    *u_mon = u / CH_MON_RAW_MAX;
    *i_mon = i / CH_MON_RAW_MAX;
    return true;
}

uint32_t hw_mon_reading_rate(void) {
    return adc_get_rate();
}

bool hw_mon_rate_switch_begin(uint32_t rate, uint32_t *reading) {
    return adc_rate_switch_begin(rate, reading);
}

void hw_mon_rate_switch_end(void) {
    adc_rate_switch_end();
}

uint32_t hw_mon_readings_taken(void) {
    return adc_get_readings_taken();
}

uint32_t hw_mon_oldest_reading(void) {
    return adc_get_oldest_reading();
}

uint32_t hw_mon_sync_position(float *fraction) {
    return adc_get_sync_position(fraction);
}

bool hw_get_mon_reading(uint32_t reading, int32_t *u_raw, int32_t *i_raw) {
    return adc_get_reading(reading, u_raw, i_raw);
}

////////////////////////////////////////////////////////////////////////////////
// Sync (PC14, EXTI14): the field sample streams take the ADC reading at
// the pulse (rising edge) as its time, the output enable is latched by the
// pulse in the hardware, the trigger (*TRG) starts the execution.

void HAL_GPIO_EXTI_Rising_Callback(uint16_t GPIO_Pin) {
    if (GPIO_Pin == DIB_SYNC_Pin) {
        // sample streams and sync actions (*TRG starts the execution at the pulse)
        bb3_sync_on_pulse();
    }
}

////////////////////////////////////////////////////////////////////////////////
// Temperature

// TMP126 (TI SNIS209C) on the SPI of io_spi.c, CS is TEMP_CS. A transaction is a 16-bit
// command word (bit 8 read, bits 7..0 the register) and a 16-bit data word,
// MSB first, SPI mode 0. The TMP126 has one data pin (SIO): the MCU sends the
// command on MOSI through an isolation resistor to SIO and reads the data on
// MISO, which is connected to SIO directly (datasheet section 9.2). It
// converts once per second (the default), the reading here is every
// TEMP_READ_INTERVAL_MS, channel_tick gets the last one.

#define TMP126_REG_TEMP_RESULT 0x00
#define TMP126_REG_DEVICE_ID 0x0C
#define TMP126_CMD_READ 0x0100
#define TMP126_DEVICE_ID 0x126 // bits 11..0 of the Device_ID register

#define TEMP_READ_INTERVAL_MS 250
// the device ID is checked again from time to time: a missing sensor could
// read as 0x0000, which is a valid temperature (0 C); a sensor not found is
// looked for once per second
#define TEMP_ID_CHECK_INTERVAL_MS 5000
#define TEMP_ID_RETRY_INTERVAL_MS 1000

static bool tmp126_read_register(uint8_t reg, uint16_t *value) {
    uint16_t command = TMP126_CMD_READ | reg;
    uint8_t tx[4] = { (uint8_t)(command >> 8), (uint8_t)command, 0, 0 };
    uint8_t rx[4] = { 0 };

    // the DAC tick (TIM6) uses the same SPI
    HAL_NVIC_DisableIRQ(TIM6_IRQn);
    io_spi_select_temp_sensor();
    HAL_GPIO_WritePin(TEMP_CS_GPIO_Port, TEMP_CS_Pin, GPIO_PIN_RESET);
    HAL_StatusTypeDef status = HAL_SPI_TransmitReceive(&IO_SPI_HANDLE, tx, rx, sizeof(tx), SPI_TIMEOUT);
    HAL_GPIO_WritePin(TEMP_CS_GPIO_Port, TEMP_CS_Pin, GPIO_PIN_SET);
    if (status != HAL_OK) {
        io_spi_restart();
    }
    HAL_NVIC_EnableIRQ(TIM6_IRQn);

    if (status != HAL_OK) {
        return false;
    }
    *value = (uint16_t)((rx[2] << 8) | rx[3]);
    return true;
}

static struct {
    bool found;
    uint16_t device_id; // the last Device_ID read, for the diagnostics
    uint32_t last_read_ms;
    uint32_t last_id_check_ms;
    bool valid;
    float temperature;
} tmp126;

static bool tmp126_check_id(void) {
    uint16_t id;
    tmp126.found = tmp126_read_register(TMP126_REG_DEVICE_ID, &id) && (id & 0x0FFF) == TMP126_DEVICE_ID;
    tmp126.device_id = id;
    return tmp126.found;
}

bool hw_read_temperature(float *temperature) {
    uint32_t now = HAL_GetTick();
    if (tmp126.last_read_ms != 0 && now - tmp126.last_read_ms < TEMP_READ_INTERVAL_MS) {
        *temperature = tmp126.temperature;
        return tmp126.valid;
    }
    tmp126.last_read_ms = now ? now : 1;

    uint32_t id_check_interval = tmp126.found ? TEMP_ID_CHECK_INTERVAL_MS : TEMP_ID_RETRY_INTERVAL_MS;
    if (tmp126.last_id_check_ms == 0 || now - tmp126.last_id_check_ms >= id_check_interval) {
        tmp126.last_id_check_ms = now ? now : 1;
        tmp126_check_id();
    }
    if (!tmp126.found) {
        tmp126.valid = false;
        return false;
    }

    // 14-bit two's complement in bits 15..2, 0.03125 C per LSB: raw / 128
    uint16_t raw;
    tmp126.valid = tmp126_read_register(TMP126_REG_TEMP_RESULT, &raw) && (raw & 0x0003) == 0;
    if (tmp126.valid) {
        tmp126.temperature = (int16_t)raw / 128.0f;
    }
    *temperature = tmp126.temperature;
    return tmp126.valid;
}

////////////////////////////////////////////////////////////////////////////////
// Unique device ID

// The UID is in the read-only area of the STM32H5, which is not cacheable: a
// read through the ICACHE (on since MX_ICACHE_Init) is a bus fault, so the
// ICACHE is off during the read.
void hw_get_unique_id(uint32_t id[3]) {
    HAL_ICACHE_Disable();
    id[0] = HAL_GetUIDw0();
    id[1] = HAL_GetUIDw1();
    id[2] = HAL_GetUIDw2();
    HAL_ICACHE_Enable();
}

////////////////////////////////////////////////////////////////////////////////
// Diagnostics (global_vars.diag, see update_measurements in board.c)

void hw_get_diag(hw_diag_t *diag) {
    diag->ioexp_ok = ioexp_check(&diag->ioexp_conf, &diag->ioexp_conf_written);
    diag->power_good = diag->ioexp_ok && (ioexp_get_inputs() & INPUT_PWRGOOD) != 0;
    diag->sensor_ok = tmp126_check_id();
    diag->sensor_id = tmp126.device_id;
    diag->fuse_detection = ioexp_has_fuse_detection();
    diag->fuse_open = ioexp_is_fuse_open();

    diag->adc_failed = analog_failed();
    diag->adc_rate = global_vars.measured_reading_rate;
    diag->adc_errors = global_vars.diag.adc_busy + global_vars.diag.adc_errors;
    diag->adc_restarts = global_vars.diag.adc_stalls;

    diag->clock = clock_get_source();
    mcu_get_diag(diag);
    fault_get_diag(diag);
    diag->loops_per_second = global_vars.diag.loops_per_second;
    diag->longest_loop_us = global_vars.diag.longest_loop_us;
}

void hw_diag_adc_lines(diag_line_t line, void *ctx) {
    char buffer[64];

    snprintf(buffer, sizeof(buffer), "ADC_RATE=%lu SPS", (unsigned long)global_vars.measured_reading_rate);
    line(ctx, buffer);

    // the data rate set (follows the field sample streams), its changes and
    // the ones the ADC didn't confirm (initialized again)
    uint32_t switches, switch_errors;
    adc_get_rate_diag(&switches, &switch_errors);
    snprintf(buffer, sizeof(buffer), "ADC_SET_RATE=%lu SWITCH=%lu ERR=%lu", (unsigned long)adc_get_rate(),
        (unsigned long)switches, (unsigned long)switch_errors);
    line(ctx, buffer);

    // DRDY while the previous frame was still on the wire, SPI errors,
    // capture restarts
    snprintf(buffer, sizeof(buffer), "ADC_BUSY=%lu ERR=%lu STALL=%lu", (unsigned long)global_vars.diag.adc_busy,
        (unsigned long)global_vars.diag.adc_errors, (unsigned long)global_vars.diag.adc_stalls);
    line(ctx, buffer);
}

void hw_diag_cpu_lines(diag_line_t line, void *ctx) {
    char buffer[64];

    // CPU load in the last second: ADC capture interrupts, USB interrupt,
    // building the USB frames (main loop, with the interrupts meanwhile)
    snprintf(buffer, sizeof(buffer), "CPU_ADC_ISR=%u.%u %%", global_vars.diag.adc_isr / 10, global_vars.diag.adc_isr % 10);
    line(ctx, buffer);
    snprintf(buffer, sizeof(buffer), "CPU_USB_ISR=%u.%u %%", global_vars.diag.usb_isr / 10, global_vars.diag.usb_isr % 10);
    line(ctx, buffer);
    snprintf(buffer, sizeof(buffer), "CPU_USB_BUILD=%u.%u %%", global_vars.diag.usb_build / 10, global_vars.diag.usb_build % 10);
    line(ctx, buffer);

    snprintf(buffer, sizeof(buffer), "LOOPS=%lu/s USB_FRAMES=%lu/s", (unsigned long)global_vars.diag.loops_per_second,
        (unsigned long)global_vars.diag.usb_frames_per_second);
    line(ctx, buffer);

    // the USB frames dropped since the start because the host didn't take
    // them in time (a lost transfer completion, or BB3+ had the port closed)
    snprintf(buffer, sizeof(buffer), "USB_TX_TIMEOUTS=%lu", (unsigned long)usb_get_tx_timeouts());
    line(ctx, buffer);
}

void hw_diag_regs_lines(diag_line_t line, void *ctx) {
    char buffer[64];

    // the temperature sensor: found by its device ID (the last ID read)
    snprintf(buffer, sizeof(buffer), "TMP126=%s ID=%04X", tmp126.found ? "OK" : "NOT_FOUND", tmp126.device_id);
    line(ctx, buffer);

    // the IOEXP: its configuration read back at init, the inputs (PWRGOOD)
    ioexp_diag_line(buffer, sizeof(buffer));
    line(ctx, buffer);

    // the transfers of the DAC, the IOEXP and the temperature sensor that failed
    snprintf(buffer, sizeof(buffer), "IO_SPI_FAILURES=%lu", (unsigned long)io_spi_get_num_failures());
    line(ctx, buffer);

    // the transfers of the link with BB3+ that failed
    uint32_t link_errors, link_lost;
    spi_get_num_errors(&link_errors, &link_lost);
    snprintf(buffer, sizeof(buffer), "LINK_SPI_ERRORS=%lu LOST=%lu", (unsigned long)link_errors, (unsigned long)link_lost);
    line(ctx, buffer);

    // the power of the isolated side
    analog_diag_line(buffer, sizeof(buffer));
    line(ctx, buffer);

    // the output fuse (the detection is valid only with the output on) and the clock
    static const char *const clocks[] = { "CRYSTAL", "BB3", "INTERNAL" };
    snprintf(buffer, sizeof(buffer), "FUSE=%s CLOCK=%s",
        !ioexp_has_fuse_detection() ? "NOT_DETECTED" : ioexp_is_fuse_open() ? "OPEN" : "OK", clocks[clock_get_source()]);
    line(ctx, buffer);
}

////////////////////////////////////////////////////////////////////////////////
// EEPROM (M24C32 on I2C1)

#define EEPROM_ADDRESS 0b10100000 // 0xA0
#define EEPROM_NRETRIES 10
#define EEPROM_WRITE_TIMEOUT_MS 20 // the write cycle takes up to 5 ms

// The device doesn't acknowledge its address during the write cycle. The
// trials of HAL_I2C_IsDeviceReady follow each other without a delay (a trial
// takes about 0.1 ms at 100 kHz), so the trials are made here, by time.
static bool eeprom_wait_write_cycle(void) {
    uint32_t start = HAL_GetTick();
    for (;;) {
        if (HAL_I2C_IsDeviceReady(&hi2c1, EEPROM_ADDRESS, 1, EEPROM_WRITE_TIMEOUT_MS) == HAL_OK) {
            return true;
        }
        if (HAL_GetTick() - start >= EEPROM_WRITE_TIMEOUT_MS) {
            return false;
        }
        HAL_Delay(1);
    }
}

bool hw_eeprom_read(uint16_t address, void *data, uint16_t size) {
    for (int i = 0; i < EEPROM_NRETRIES; i++) {
        if (HAL_I2C_Mem_Read(&hi2c1, EEPROM_ADDRESS, address, I2C_MEMADD_SIZE_16BIT, (uint8_t *)data, size, HAL_MAX_DELAY) == HAL_OK) {
            return true;
        }
        HAL_Delay(1);
    }
    return false;
}

// Writes within one page, waits for the write cycle to finish.
static bool eeprom_write_page(uint16_t address, const uint8_t *data, uint16_t size) {
    // many pages can take longer than a pass of the main loop may
    fault_main_loop_runs();

    bool written = false;
    for (int i = 0; i < EEPROM_NRETRIES && !written; i++) {
        if (HAL_I2C_Mem_Write(&hi2c1, EEPROM_ADDRESS, address, I2C_MEMADD_SIZE_16BIT, (uint8_t *)data, size, HAL_MAX_DELAY) == HAL_OK) {
            written = true;
        } else {
            HAL_Delay(1);
        }
    }
    if (!written) {
        return false;
    }

    return eeprom_wait_write_cycle();
}

bool hw_eeprom_write(uint16_t address, const void *data, uint16_t size) {
    const uint8_t *p = (const uint8_t *)data;
    while (size > 0) {
        uint16_t n = HW_EEPROM_PAGE_SIZE - address % HW_EEPROM_PAGE_SIZE;
        if (n > size) {
            n = size;
        }
        if (!eeprom_write_page(address, p, n)) {
            return false;
        }
        address += n;
        p += n;
        size -= n;
    }
    return true;
}
