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
// I2C1, by its registers: the transfers of HAL don't tell apart an address and a
// data byte that is not acknowledged, and wait for a bus held low without freeing
// it.

// 250 MHz / 7 = 28 ns, the data setup and hold times are for edges of 300 ns (2.2 k
// pull-ups, the level shifters and the cable of the user)
#define TIMING_100_KHZ 0x60FA8CD3U
#define TIMING_400_KHZ 0x60E91D31U

// the longest time a device can hold SCL low, for each byte
#define BYTE_TIMEOUT_US 10000
// the longest wait for the lines to go high before a transfer
#define LINES_TIMEOUT_US 1000

// half of a period of the pulses that free the bus
#define PULSE_US 5
#define NUM_PULSES 9

// Without BERR: the master can set it with nothing wrong on the bus, the transfer
// goes on (errata ES0621, 2.13.2). A real one ends in one of these or in a timeout.
#define ERROR_FLAGS (I2C_ISR_NACKF | I2C_ISR_ARLO)

static uint32_t timing = TIMING_100_KHZ;

static bool is_high(GPIO_TypeDef *port, uint16_t pin) {
    return HAL_GPIO_ReadPin(port, pin) == GPIO_PIN_SET;
}

static bool is_scl_high(void) {
    return is_high(I2C_SCL_GPIO_Port, I2C_SCL_Pin);
}

static bool is_sda_high(void) {
    return is_high(I2C_SDA_GPIO_Port, I2C_SDA_Pin);
}

void hw_i2c_get_lines(bool *scl, bool *sda, bool *smba) {
    *scl = is_scl_high();
    *sda = is_sda_high();
    *smba = is_high(I2C_SMBA_GPIO_Port, I2C_SMBA_Pin);
}

// Off and on again: also clears the flags and what is left of a transfer
static void restart(void) {
    I2C1->CR1 &= ~I2C_CR1_PE;
    // three clocks of the peripheral at least
    hw_delay_us(1);
    I2C1->TIMINGR = timing;
    I2C1->CR1 |= I2C_CR1_PE;
}

// the write of hw_i2c_start_write that runs, to its end
static void finish_write(void);

void hw_i2c_set_fast(bool fast) {
    finish_write();
    timing = fast ? TIMING_400_KHZ : TIMING_100_KHZ;
    restart();
}

////////////////////////////////////////////////////////////////////////////////
// The recovery

// SCL and SDA are on the same port
static void set_pins_mode(uint32_t mode) {
    GPIO_InitTypeDef init = {
        .Pin = I2C_SCL_Pin | I2C_SDA_Pin,
        .Mode = mode,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_LOW,
        .Alternate = GPIO_AF4_I2C1,
    };
    HAL_GPIO_Init(I2C_SCL_GPIO_Port, &init);
}

static void write_scl(bool high) {
    HAL_GPIO_WritePin(I2C_SCL_GPIO_Port, I2C_SCL_Pin, high ? GPIO_PIN_SET : GPIO_PIN_RESET);
    hw_delay_us(PULSE_US);
}

static void write_sda(bool high) {
    HAL_GPIO_WritePin(I2C_SDA_GPIO_Port, I2C_SDA_Pin, high ? GPIO_PIN_SET : GPIO_PIN_RESET);
    hw_delay_us(PULSE_US);
}

// A device that was in the middle of a byte, e.g. when the MCU was reset, holds SDA
// low until it gets the rest of the clock pulses. A stop follows, for all the
// devices.
static void free_bus(void) {
    write_scl(true);
    write_sda(true);
    set_pins_mode(GPIO_MODE_OUTPUT_OD);
    for (int i = 0; i < NUM_PULSES && !is_sda_high(); i++) {
        write_scl(false);
        write_scl(true);
    }
    write_scl(false);
    write_sda(false);
    write_scl(true);
    write_sda(true);
    set_pins_mode(GPIO_MODE_AF_OD);
    restart();
}

static bool wait_lines(void) {
    for (uint32_t us = 0; us < LINES_TIMEOUT_US; us += 10) {
        if (is_scl_high() && is_sda_high()) {
            return true;
        }
        hw_delay_us(10);
    }
    return false;
}

////////////////////////////////////////////////////////////////////////////////
// The transfer

// Waits for one of the flags, or for an error
static uint32_t wait_flags(uint32_t flags) {
    uint32_t start = DWT->CYCCNT;
    uint32_t timeout = BYTE_TIMEOUT_US * (SystemCoreClock / 1000000U);
    for (;;) {
        uint32_t isr = I2C1->ISR;
        if (isr & (flags | ERROR_FLAGS)) {
            return isr;
        }
        if (DWT->CYCCNT - start >= timeout) {
            return 0;
        }
    }
}

static hw_i2c_result_t get_error(uint32_t isr, bool answered) {
    if (isr & I2C_ISR_ARLO) {
        return HW_I2C_BUS_ERROR;
    }
    if (isr & I2C_ISR_NACKF) {
        return answered ? HW_I2C_REFUSED : HW_I2C_NO_ANSWER;
    }
    return HW_I2C_TIMEOUT;
}

static void start_part(uint8_t address, uint32_t size, uint32_t flags) {
    I2C1->CR2 = (uint32_t)address << 1 | size << I2C_CR2_NBYTES_Pos | flags | I2C_CR2_START;
}

// The bytes and the stop. The stop comes by itself at the end (AUTOEND), and after a
// byte that is not acknowledged.
static hw_i2c_result_t do_transfer(uint8_t address, const uint8_t *tx, uint16_t tx_size, uint8_t *rx, uint16_t rx_size) {
    // a flag other than the errors came, so the address was acknowledged
    bool answered = false;
    uint32_t isr;

    if (tx_size > 0 || rx_size == 0) {
        start_part(address, tx_size, rx_size > 0 ? 0 : I2C_CR2_AUTOEND);
        for (uint16_t i = 0; i < tx_size; i++) {
            isr = wait_flags(I2C_ISR_TXIS);
            if (!(isr & I2C_ISR_TXIS) || isr & ERROR_FLAGS) {
                return get_error(isr, answered);
            }
            answered = true;
            I2C1->TXDR = tx[i];
        }
    }

    if (rx_size > 0) {
        if (tx_size > 0) {
            isr = wait_flags(I2C_ISR_TC);
            if (!(isr & I2C_ISR_TC) || isr & ERROR_FLAGS) {
                return get_error(isr, answered);
            }
        }
        // the repeated start, or the start
        start_part(address, rx_size, I2C_CR2_RD_WRN | I2C_CR2_AUTOEND);
        for (uint16_t i = 0; i < rx_size; i++) {
            isr = wait_flags(I2C_ISR_RXNE);
            if (!(isr & I2C_ISR_RXNE)) {
                return get_error(isr, answered);
            }
            answered = true;
            rx[i] = (uint8_t)I2C1->RXDR;
        }
    }

    isr = wait_flags(I2C_ISR_STOPF);
    return isr & I2C_ISR_STOPF && !(isr & ERROR_FLAGS) ? HW_I2C_OK : get_error(isr, answered);
}

// Returns false if the bus can't be used: a line is low.
static bool prepare_bus(void) {
    if (!wait_lines()) {
        free_bus();
        if (!wait_lines()) {
            return false;
        }
    }
    if (I2C1->ISR & I2C_ISR_BUSY) {
        // the lines are high, so it missed a stop
        restart();
    }
    return true;
}

// the bus after a transfer, ready for the next one
static void end_transfer(hw_i2c_result_t result) {
    if (result == HW_I2C_NO_ANSWER || result == HW_I2C_REFUSED) {
        // the stop after the byte that is not acknowledged
        uint32_t start = DWT->CYCCNT;
        while (!(I2C1->ISR & I2C_ISR_STOPF) && DWT->CYCCNT - start < LINES_TIMEOUT_US * (SystemCoreClock / 1000000U)) {
        }
        restart();
    } else if (result != HW_I2C_OK) {
        // the device may be in the middle of a byte
        free_bus();
    }
    I2C1->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF | I2C_ICR_BERRCF;
}

hw_i2c_result_t hw_i2c_transfer(uint8_t address, const uint8_t *tx, uint16_t tx_size, uint8_t *rx, uint16_t rx_size) {
    finish_write();
    if (!prepare_bus()) {
        return HW_I2C_LINE_LOW;
    }
    hw_i2c_result_t result = do_transfer(address, tx, tx_size, rx, rx_size);
    end_transfer(result);
    return result;
}

////////////////////////////////////////////////////////////////////////////////
// The write without waiting: hw_i2c_poll_write gives the peripheral the next byte when
// it needs one, SCL stays low until then.

static struct {
    bool is_running;
    uint8_t tx[HW_I2C_MAX_WRITE_SIZE];
    uint8_t size;
    uint8_t next;
    // DWT cycle counter at the last byte
    uint32_t cycles;
    hw_i2c_result_t result;
} write;

static void end_write(hw_i2c_result_t result) {
    end_transfer(result);
    write.result = result;
    write.is_running = false;
}

void hw_i2c_start_write(uint8_t address, const uint8_t *tx, uint8_t tx_size) {
    finish_write();
    if (!prepare_bus()) {
        write.result = HW_I2C_LINE_LOW;
        return;
    }
    for (uint8_t i = 0; i < tx_size; i++) {
        write.tx[i] = tx[i];
    }
    write.size = tx_size;
    write.next = 0;
    write.cycles = DWT->CYCCNT;
    write.is_running = true;
    start_part(address, tx_size, I2C_CR2_AUTOEND);
}

bool hw_i2c_poll_write(hw_i2c_result_t *result) {
    if (write.is_running) {
        uint32_t isr = I2C1->ISR;
        if (isr & ERROR_FLAGS) {
            end_write(get_error(isr, write.next > 0));
        } else if (isr & I2C_ISR_STOPF) {
            end_write(HW_I2C_OK);
        } else if (isr & I2C_ISR_TXIS && write.next < write.size) {
            I2C1->TXDR = write.tx[write.next++];
            write.cycles = DWT->CYCCNT;
        } else if (DWT->CYCCNT - write.cycles >= BYTE_TIMEOUT_US * (SystemCoreClock / 1000000U)) {
            end_write(HW_I2C_TIMEOUT);
        }
    }
    *result = write.result;
    return !write.is_running;
}

static void finish_write(void) {
    hw_i2c_result_t result;
    while (!hw_i2c_poll_write(&result)) {
    }
}
