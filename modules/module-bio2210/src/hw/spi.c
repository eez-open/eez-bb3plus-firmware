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

// Starts the next transfer, returns false if it can't be started now.
static bool spi_start_transfer(void) {
    // The SPI master (BB3+) is in the middle of a transfer (e.g. the previous
    // one ended with an error before the master finished it), wait until it
    // ends, otherwise the frames would be misaligned.
    if (HAL_GPIO_ReadPin(DIB_CSA_GPIO_Port, DIB_CSA_Pin) == GPIO_PIN_RESET) {
        return false;
    }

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
