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

#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// SPI1 link with BB3+ (BB3+ is the SPI master, the module the slave), see "Links
// with BB3+" in board.h. The frames are built and handled by the runtime
// (bb3-module.c), in the order "SPI" in docs/module_protocol.md describes: handle
// the received frame, build the next one, start the transfer.

typedef enum {
    SPI_STATE_IDLE,     // start the next transfer
    SPI_STATE_BUSY,     // a transfer is in flight
    SPI_STATE_RECEIVED, // the last transfer is complete
    SPI_STATE_ERROR     // the last transfer failed, or didn't start
} spi_state_t;

// set by the main loop (spi_tick) and the SPI1 callbacks
static volatile spi_state_t spi_state;

static uint8_t spi_tx_frame[FRAME_SIZE] __attribute__((aligned(4)));
static uint8_t spi_rx_frame[FRAME_SIZE] __attribute__((aligned(4)));

// the state of the link in the runtime (bb3-module.h)
static bb3_link_t spi_link;
static uint8_t spi_field_versions[MODULE_NUM_FIELDS];
static bb3_stream_link_state_t spi_stream_states[NUM_STREAMS];

void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi) {
    if (hspi == &hspi1) {
        HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
        spi_state = SPI_STATE_RECEIVED;
    }
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi) {
    if (hspi == &hspi1) {
        HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
        spi_state = SPI_STATE_ERROR;
    }
}

// The HAL gives no callback for an error that comes when both DMA channels are
// finished already: the SPI is disabled then and the transfer never ends. The
// state is read last: the interrupt that ends a transfer disables the SPI and
// changes the state together.
static bool spi_is_disabled(void) {
    return !(hspi1.Instance->CR1 & SPI_CR1_SPE) &&
        hspi1.hdmarx->State != HAL_DMA_STATE_ABORT &&
        hspi1.hdmatx->State != HAL_DMA_STATE_ABORT &&
        spi_state == SPI_STATE_BUSY;
}

// The whole frame went over the wire (EOT) and its interrupt doesn't come: DIB_IRQ would
// stay low for good. The interrupts take much less than SPI_END_MS.
#define SPI_END_MS 5

static bool spi_end_seen; // of the transfer in flight, since spi_end_tick
static uint32_t spi_end_tick;

static bool spi_is_end_lost(void) {
    if (!(hspi1.Instance->SR & SPI_SR_EOT) || spi_state != SPI_STATE_BUSY) {
        return false;
    }
    uint32_t now = HAL_GetTick();
    if (!spi_end_seen) {
        spi_end_seen = true;
        spi_end_tick = now;
    }
    return now - spi_end_tick >= SPI_END_MS;
}

// After an error: the SPI and its DMA channels as after the start, returns false if
// that failed. The HAL can leave a DMA channel busy, every next start fails then.
// HAL_SPI_Abort doesn't help: it aborts the channels only while the DMA requests of
// the SPI are enabled, and they are disabled after an error.
static bool spi_reset(void) {
    // an active channel must be suspended before it is reset, this returns an
    // error if the channel isn't active
    (void)HAL_DMA_Abort(hspi1.hdmatx);
    (void)HAL_DMA_Abort(hspi1.hdmarx);

    return HAL_SPI_DeInit(&hspi1) == HAL_OK && HAL_SPI_Init(&hspi1) == HAL_OK;
}

// Starts the next transfer, returns false if it can't be started now.
static bool spi_start_transfer(void) {
    // The SPI master (BB3+) is in the middle of a transfer (e.g. the previous
    // one ended with an error before the master finished it), wait until it
    // ends, otherwise the frames would be misaligned.
    if (HAL_GPIO_ReadPin(DIB_CSA_GPIO_Port, DIB_CSA_Pin) == GPIO_PIN_RESET) {
        return false;
    }

    spi_end_seen = false;
    spi_state = SPI_STATE_BUSY;
    if (HAL_SPI_TransmitReceive_DMA(&hspi1, spi_tx_frame, spi_rx_frame, FRAME_SIZE) != HAL_OK) {
        spi_state = SPI_STATE_ERROR;
        HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
        return false;
    }

    HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_RESET);
    return true;
}

void spi_init(void) {
    bb3_link_init(&spi_link, spi_field_versions, MODULE_NUM_FIELDS, spi_stream_states, NUM_STREAMS);
    // busy until the first transfer is started
    HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
    spi_state = SPI_STATE_IDLE;
}

void spi_tick(void) {
    static bool frame_ready;

    if (spi_is_disabled() || spi_is_end_lost()) {
        HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
        spi_state = SPI_STATE_ERROR;
    }

    if (spi_state == SPI_STATE_ERROR) {
        // not while BB3+ is still in the middle of the frame; a failed reset is
        // repeated at the next tick
        if (HAL_GPIO_ReadPin(DIB_CSA_GPIO_Port, DIB_CSA_Pin) == GPIO_PIN_RESET || !spi_reset()) {
            return;
        }
        spi_state = SPI_STATE_IDLE;
    }

    if (spi_state != SPI_STATE_BUSY) {
        if (spi_state == SPI_STATE_RECEIVED) {
            bb3_link_on_frame_received(&spi_link, spi_rx_frame, FRAME_SIZE);
            spi_state = SPI_STATE_IDLE;
        }

        // Build the next frame (once, the transfer start can be retried): the
        // rest of the frame after the records is zero filled
        // (BB3_RECORD_TAG_NONE).
        if (!frame_ready) {
            memset(spi_tx_frame, 0, FRAME_SIZE);
            bb3_link_build_frame(&spi_link, spi_tx_frame, FRAME_SIZE);
            frame_ready = true;
        }

        if (spi_start_transfer()) {
            frame_ready = false;
        }
    }
}
