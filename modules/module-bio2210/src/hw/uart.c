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
// USART1, with its FIFOs. The interrupt moves the bytes between them and the two
// rings.

#define IRQ_PRIORITY 1

// Free running positions: the head is written by the one that puts the bytes, the
// tail by the one that takes them
static uint8_t tx_ring[HW_UART_TX_SIZE];
static volatile uint32_t tx_head;
static volatile uint32_t tx_tail;
static uint8_t rx_ring[HW_UART_RX_SIZE];
static volatile uint32_t rx_head;
static volatile uint32_t rx_tail;
_Static_assert((HW_UART_TX_SIZE & (HW_UART_TX_SIZE - 1)) == 0 && (HW_UART_RX_SIZE & (HW_UART_RX_SIZE - 1)) == 0, "the sizes of the rings must be powers of 2");

static volatile hw_uart_errors_t uart_errors;

static void receive(void) {
    uint32_t isr;
    while ((isr = USART1->ISR) & USART_ISR_RXNE_RXFNE) {
        // the errors are of the byte that is read next
        if (isr & USART_ISR_FE) {
            uart_errors.framing_errors++;
        }
        if (isr & USART_ISR_PE) {
            uart_errors.parity_errors++;
        }
        USART1->ICR = USART_ICR_FECF | USART_ICR_PECF | USART_ICR_NECF;
        // without the parity bit
        uint8_t byte = (uint8_t)USART1->RDR;
        if (rx_head - rx_tail == HW_UART_RX_SIZE) {
            uart_errors.lost++;
        } else {
            rx_ring[rx_head % HW_UART_RX_SIZE] = byte;
            rx_head++;
        }
    }
    if (isr & USART_ISR_ORE) {
        uart_errors.lost++;
        USART1->ICR = USART_ICR_ORECF;
    }
}

static void transmit(void) {
    while (USART1->ISR & USART_ISR_TXE_TXFNF) {
        if (tx_tail == tx_head) {
            USART1->CR1 &= ~USART_CR1_TXEIE_TXFNFIE;
            return;
        }
        USART1->TDR = tx_ring[tx_tail % HW_UART_TX_SIZE];
        tx_tail++;
    }
}

void USART1_IRQHandler(void) {
    receive();
    if (USART1->CR1 & USART_CR1_TXEIE_TXFNFIE) {
        transmit();
    }
}

////////////////////////////////////////////////////////////////////////////////

// The smallest prescaler with which the divider for the baud rate fits in 16 bits
static uint32_t get_prescaler(uint32_t baud) {
    static const struct {
        uint32_t divider;
        uint32_t prescaler;
    } prescalers[] = {
        { 1, UART_PRESCALER_DIV1 },
        { 2, UART_PRESCALER_DIV2 },
        { 4, UART_PRESCALER_DIV4 },
        { 8, UART_PRESCALER_DIV8 },
        { 16, UART_PRESCALER_DIV16 },
    };
    uint32_t i = 0;
    while (i < sizeof(prescalers) / sizeof(prescalers[0]) - 1 && SystemCoreClock / prescalers[i].divider / baud > 0xFFFF) {
        i++;
    }
    return prescalers[i].prescaler;
}

bool hw_uart_start(uint32_t baud, hw_uart_parity_t parity, uint8_t stop_bits) {
    hw_uart_stop();

    huart1.Init.BaudRate = baud;
    huart1.Init.ClockPrescaler = get_prescaler(baud);
    // with the parity bit
    huart1.Init.WordLength = parity == HW_UART_PARITY_NONE ? UART_WORDLENGTH_8B : UART_WORDLENGTH_9B;
    huart1.Init.Parity = parity == HW_UART_PARITY_EVEN ? UART_PARITY_EVEN : parity == HW_UART_PARITY_ODD ? UART_PARITY_ODD : UART_PARITY_NONE;
    huart1.Init.StopBits = stop_bits == 2 ? UART_STOPBITS_2 : UART_STOPBITS_1;
    if (HAL_UART_Init(&huart1) != HAL_OK || HAL_UARTEx_EnableFifoMode(&huart1) != HAL_OK) {
        return false;
    }

    tx_head = tx_tail = 0;
    rx_head = rx_tail = 0;
    uart_errors.framing_errors = 0;
    uart_errors.parity_errors = 0;
    uart_errors.lost = 0;

    USART1->RQR = USART_RQR_RXFRQ;
    USART1->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_PECF | USART_ICR_NECF;
    USART1->CR1 |= USART_CR1_RXNEIE_RXFNEIE;
    HAL_NVIC_SetPriority(USART1_IRQn, IRQ_PRIORITY, 0);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
    return true;
}

void hw_uart_stop(void) {
    HAL_NVIC_DisableIRQ(USART1_IRQn);
    USART1->CR1 &= ~(USART_CR1_RXNEIE_RXFNEIE | USART_CR1_TXEIE_TXFNFIE | USART_CR1_UE);
}

bool hw_uart_write(const uint8_t *data, uint16_t size) {
    if (size > HW_UART_TX_SIZE - (tx_head - tx_tail)) {
        return false;
    }
    for (uint16_t i = 0; i < size; i++) {
        tx_ring[(tx_head + i) % HW_UART_TX_SIZE] = data[i];
    }
    // the bytes must be in the ring before the interrupt sees the new head
    __DMB();
    tx_head += size;
    USART1->CR1 |= USART_CR1_TXEIE_TXFNFIE;
    return true;
}

uint16_t hw_uart_get_received(void) {
    return (uint16_t)(rx_head - rx_tail);
}

uint16_t hw_uart_read(uint8_t *data, uint16_t size) {
    uint16_t count = hw_uart_get_received();
    if (count > size) {
        count = size;
    }
    for (uint16_t i = 0; i < count; i++) {
        data[i] = rx_ring[(rx_tail + i) % HW_UART_RX_SIZE];
    }
    // the bytes must be read before the interrupt can overwrite them
    __DMB();
    rx_tail += count;
    return count;
}

void hw_uart_get_errors(hw_uart_errors_t *errors) {
    *errors = uart_errors;
}
