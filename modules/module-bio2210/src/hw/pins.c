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
// The digital inputs and outputs. The names of the pins (main.h) have the numbers
// of the schematic, from 0: DIN0 is DIN1 on the front panel.

typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
    // the alternate functions of the MCU pin, 0xFF - none
    uint8_t pwm;
    uint8_t clock;
    uint8_t uart;
    uint8_t spi;
} dout_pin_t;

#define NONE 0xFF

static const dout_pin_t dout_pins[NUM_DOUT] = {
    { DOUT0_UART_TX_GPIO_Port, DOUT0_UART_TX_Pin, NONE, NONE, GPIO_AF4_USART1, NONE },
    { DOUT1_SCK_GPIO_Port, DOUT1_SCK_Pin, NONE, NONE, NONE, GPIO_AF4_SPI3 },
    { DOUT2_MOSI_GPIO_Port, DOUT2_MOSI_Pin, NONE, NONE, NONE, GPIO_AF7_SPI3 },
    { DOUT3_PWM1_GPIO_Port, DOUT3_PWM1_Pin, GPIO_AF1_TIM1, NONE, NONE, NONE },
    { DOUT4_PWM2_GPIO_Port, DOUT4_PWM2_Pin, GPIO_AF1_TIM1, NONE, NONE, NONE },
    { DOUT5_PWM3_OSC_OUT_GPIO_Port, DOUT5_PWM3_OSC_OUT_Pin, GPIO_AF1_TIM1, GPIO_AF0_MCO, NONE, NONE },
    { DOUT6_PWM4_GPIO_Port, DOUT6_PWM4_Pin, GPIO_AF2_TIM5, NONE, NONE, NONE },
};

// all on the ports A and B
#define DOUT_PORT_A_PINS (DOUT3_PWM1_Pin | DOUT4_PWM2_Pin | DOUT5_PWM3_OSC_OUT_Pin | DOUT6_PWM4_Pin)
#define DOUT_PORT_B_PINS (DOUT0_UART_TX_Pin | DOUT1_SCK_Pin | DOUT2_MOSI_Pin)

// The output register keeps the state of a pin with an alternate function
void hw_dout_write(uint8_t state) {
    uint32_t a = 0;
    uint32_t b = 0;
    for (uint8_t i = 0; i < NUM_DOUT; i++) {
        if (state & (1 << i)) {
            if (dout_pins[i].port == GPIOA) {
                a |= dout_pins[i].pin;
            } else {
                b |= dout_pins[i].pin;
            }
        }
    }
    GPIOA->BSRR = a | (DOUT_PORT_A_PINS & ~a) << 16;
    GPIOB->BSRR = b | (DOUT_PORT_B_PINS & ~b) << 16;
}

static uint8_t get_alternate(const dout_pin_t *pin, hw_pin_function_t function) {
    switch (function) {
    case HW_PIN_PWM: return pin->pwm;
    case HW_PIN_CLOCK: return pin->clock;
    case HW_PIN_UART: return pin->uart;
    case HW_PIN_SPI: return pin->spi;
    default: return NONE;
    }
}

void hw_pin_set_function(uint8_t pin, hw_pin_function_t function) {
    const dout_pin_t *p = &dout_pins[pin];
    uint8_t alternate = get_alternate(p, function);
    GPIO_InitTypeDef init = {
        .Pin = p->pin,
        .Mode = alternate == NONE ? GPIO_MODE_OUTPUT_PP : GPIO_MODE_AF_PP,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_LOW,
        .Alternate = alternate == NONE ? 0 : alternate,
    };
    HAL_GPIO_Init(p->port, &init);
}

void dout_drive_low(void) {
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    hw_dout_write(0);
    for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
        hw_pin_set_function(pin, HW_PIN_GPIO);
    }
}

// The input registers also have the pins of UART and SPI
uint8_t hw_din_read(void) {
    uint32_t b = GPIOB->IDR;
    uint32_t h = GPIOH->IDR;
    uint8_t state = 0;
    state |= b & DIN0_UART_RX_Pin ? 1 << 0 : 0;
    state |= b & DIN1_MISO_Pin ? 1 << 1 : 0;
    state |= b & DIN2_Pin ? 1 << 2 : 0;
    state |= b & DIN3_Pin ? 1 << 3 : 0;
    state |= h & DIN4_Pin ? 1 << 4 : 0;
    state |= b & DIN5_Pin ? 1 << 5 : 0;
    state |= b & DIN6_Pin ? 1 << 6 : 0;
    state |= b & DIN7_Pin ? 1 << 7 : 0;
    return state;
}

bool hw_is_clamped(void) {
    return HAL_GPIO_ReadPin(CLAMP_FAULT_GPIO_Port, CLAMP_FAULT_Pin) == GPIO_PIN_RESET;
}
