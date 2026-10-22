#include "dcp405.h"

#include <stdio.h>
#include <string.h>

#include "channel.h"

////////////////////////////////////////////////////////////////////////////////
// Hardware of the power channel core (channel.h) on the STM32: IOEXP outputs
// and inputs (ioexp.c), the LEDs, ADC, EEPROM. The DAC functions are in
// dac_output.c.

uint32_t hw_tick_ms(void) {
    return HAL_GetTick();
}

// DWT cycle counter, accumulated (it wraps around in seconds). dcp405_init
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
// the down programmer) is cleared when the output is enabled, and set again
// SET_DP_DELAY_MS after it is disabled (hw_tick). It stays set while the down
// programmer is disabled (hw_set_dp_enable, the follower in parallel).

// with the output LED: green, red while coupled (hw_set_coupled_led)
#define OE_OUTPUTS (OUTPUT_OE_TRIG | OUTPUT_PREG_OE)
#define OE_LEDS (OUTPUT_OE_LED_GREEN | OUTPUT_OE_LED_RED)
#define SET_DP_DELAY_MS 1000

static bool output_enabled;
static bool coupled_led;
static bool dp_disabled;

static uint8_t oe_led(void) {
    return coupled_led ? OUTPUT_OE_LED_RED : OUTPUT_OE_LED_GREEN;
}

// HAL_GetTick() when the output was disabled, 0 if SET_DP is not pending
static uint32_t set_dp_start_tick;

void hw_set_output_enable(bool enable) {
    if (enable) {
        set_dp_start_tick = 0;
        ioexp_set_outputs(0, OUTPUT_SET_DP, dp_disabled ? OUTPUT_SET_DP : 0);
        ioexp_set_outputs(1, OE_OUTPUTS | OE_LEDS, OE_OUTPUTS | oe_led());
    } else {
        ioexp_set_outputs(1, OE_OUTPUTS | OE_LEDS, 0);
        set_dp_start_tick = HAL_GetTick();
        if (set_dp_start_tick == 0) {
            set_dp_start_tick = 1;
        }
    }
    output_enabled = enable;
}

void hw_set_dp_enable(bool enable) {
    dp_disabled = !enable;
    if (output_enabled) {
        ioexp_set_outputs(0, OUTPUT_SET_DP, dp_disabled ? OUTPUT_SET_DP : 0);
    }
}

void hw_set_coupled_led(bool coupled) {
    coupled_led = coupled;
    if (output_enabled) {
        ioexp_set_outputs(1, OE_LEDS, oe_led());
    }
}

// ~DIB_FAULT (PA10) is a push-pull output driven low by main.c until it is
// made open drain with an EXTI on the falling edge (the hardware step of the
// coupling plan): until then the module neither pulls nor reads it.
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

void hw_set_ovp_enable(bool enable) {
    ioexp_set_outputs(1, OUTPUT_OVP_EN, enable ? OUTPUT_OVP_EN : 0);
}

void hw_set_remote_sense(bool enable) {
    ioexp_set_outputs(0, OUTPUT_RSENSE, enable ? OUTPUT_RSENSE : 0);
}

void hw_set_remote_programming(bool enable) {
    uint8_t switches = OUTPUT_AUX_ISET_SW | OUTPUT_AUX_USET_SW;
    ioexp_set_outputs(0, switches, enable ? switches : 0);
}

////////////////////////////////////////////////////////////////////////////////
// IOEXP inputs, read by ioexp_tick()

bool hw_is_cc_active(void) {
    return (ioexp_get_inputs() & INPUT_CC_ACTIVE) != 0;
}

bool hw_is_cv_active(void) {
    return (ioexp_get_inputs() & INPUT_CV_ACTIVE) != 0;
}

bool hw_is_power_good(void) {
    return (ioexp_get_inputs() & INPUT_PWRGOOD) != 0;
}

// active low
bool hw_is_rsense_error(void) {
    return (ioexp_get_inputs() & INPUT_RSENSE_ERR) == 0;
}

// active low
bool hw_is_ovp_fault(void) {
    return (ioexp_get_inputs() & INPUT_OVP_FAULT) == 0;
}

bool hw_is_test_ok(void) {
    return ioexp_is_ok();
}

////////////////////////////////////////////////////////////////////////////////
// SET_DP after the output is disabled, and the LEDs

void hw_tick(void) {
    if (set_dp_start_tick != 0 && HAL_GetTick() - set_dp_start_tick >= SET_DP_DELAY_MS) {
        ioexp_set_outputs(0, OUTPUT_SET_DP, OUTPUT_SET_DP);
        set_dp_start_tick = 0;
    }

    // CC and CV while the output is enabled
    uint8_t leds = 0;
    if (output_enabled && hw_is_cc_active()) {
        leds |= OUTPUT_CC_LED_OUT;
    }
    if (output_enabled && hw_is_cv_active()) {
        leds |= OUTPUT_CV_LED_OUT;
    }
    ioexp_set_outputs(0, OUTPUT_CC_LED_OUT | OUTPUT_CV_LED_OUT, leds);

    // the activity LED blinks while the power is good
    bool act_led = HAL_GetTick() % 1000 < 500 && hw_is_power_good();
    HAL_GPIO_WritePin(ACT_LED_GPIO_Port, ACT_LED_Pin, act_led ? GPIO_PIN_SET : GPIO_PIN_RESET);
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

bool hw_get_mon_reading(uint32_t reading, int32_t *u_raw, int32_t *i_raw) {
    return adc_get_reading(reading, u_raw, i_raw);
}

////////////////////////////////////////////////////////////////////////////////
// Sync (PC14, EXTI14): the field sample streams take the ADC reading at
// the pulse (rising edge) as its time, the output enable is latched by the
// pulse in the hardware, the trigger (*TRG) starts the execution.

void HAL_GPIO_EXTI_Rising_Callback(uint16_t GPIO_Pin) {
    if (GPIO_Pin == DIB_SYNC_Pin) {
        bb3_streams_on_sync_pulse(adc_get_readings_taken(), 0);
        // the sync actions: *TRG starts the execution at the pulse
        bb3_on_sync_pulse();
    }
}

////////////////////////////////////////////////////////////////////////////////
// Temperature

bool hw_read_temperature(float *temperature) {
    // TODO TMP126 (TEMP_CS) driver
    (void)temperature;
    return false;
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
// Diagnostics (global_vars.diag, see update_measurements in dcp405.c)

void hw_diag_lines(diag_line_t line, void *ctx) {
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

    // DRDY while the previous frame was still on the wire, SPI2 errors,
    // capture restarts
    snprintf(buffer, sizeof(buffer), "ADC_BUSY=%lu ERR=%lu STALL=%lu", (unsigned long)global_vars.diag.adc_busy,
        (unsigned long)global_vars.diag.adc_errors, (unsigned long)global_vars.diag.adc_stalls);
    line(ctx, buffer);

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
}

////////////////////////////////////////////////////////////////////////////////
// EEPROM (M24C32 on I2C1)

#define EEPROM_ADDRESS 0b10100000 // 0xA0
#define EEPROM_PAGE_SIZE 32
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
        uint16_t n = EEPROM_PAGE_SIZE - address % EEPROM_PAGE_SIZE;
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
