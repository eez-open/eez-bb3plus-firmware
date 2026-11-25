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

#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// SPI1 link with BB3+ (BB3+ is the SPI master, the module the slave), see
// "Links with BB3+" in module.h. The frames are built and handled by the
// runtime (bb3-module.c).
//
// The reference for a new module is spi.c of MIO168+, whose order
// "SPI" in docs/module_protocol.md describes: handle the received frame,
// build the next one, start the transfer. This one is double-buffered for
// the throughput of the 128 kSPS streams: the next transfer starts at once
// with a frame built before the received frame is handled, so its replies
// come one exchange later. It doesn't check the CSA line before a transfer,
// as MIO168+ does.

typedef enum {
    SPI_STATE_IDLE,     // no transfer started yet
    SPI_STATE_BUSY,     // a transfer is in flight
    SPI_STATE_RECEIVED, // the last transfer is complete
    SPI_STATE_ERROR     // the last transfer failed, or didn't start
} spi_state_t;

// set by the main loop (spi_tick) and the SPI1 callbacks
static volatile spi_state_t spi_state;

// Two buffer sets, so spi_tick() can start the next transfer before it
// handles the last received frame.
static uint8_t spi_tx_frame[2][FRAME_SIZE] __attribute__((aligned(4)));
static uint8_t spi_rx_frame[2][FRAME_SIZE] __attribute__((aligned(4)));

// Buffer set used by the next DMA transfer. The other set holds the previous
// transfer, which is either complete or in error when spi_tick() runs.
static uint8_t spi_cur;

static bb3_link_t spi_link;
static uint8_t spi_field_versions[MODULE_NUM_FIELDS];
static bb3_stream_link_state_t spi_stream_states[DCP405_NUM_STREAMS];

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

// Builds a frame into the given tx buffer. The rest of the frame after the
// records is zero filled (BB3_RECORD_TAG_NONE).
static void spi_build_tx(uint8_t idx) {
    memset(spi_tx_frame[idx], 0, FRAME_SIZE);
    bb3_link_build_frame(&spi_link, spi_tx_frame[idx], FRAME_SIZE);
}

void spi_init(void) {
    bb3_link_init(&spi_link, spi_field_versions, MODULE_NUM_FIELDS, spi_stream_states, DCP405_NUM_STREAMS);
    spi_state = SPI_STATE_IDLE;
    spi_cur = 0;
    // The first transfer goes out with a frame built here, every later one is
    // built by spi_tick() while the previous transfer is in flight.
    spi_build_tx(spi_cur);
}

void spi_tick(void) {
    if (spi_state == SPI_STATE_BUSY) {
        return;
    }

    uint8_t cur = spi_cur;
    uint8_t prev = cur ^ 1;
    bool prev_received = spi_state == SPI_STATE_RECEIVED;

    // Start the transfer with the frame built on the previous tick. This
    // must happen before the completion callback can fire, so the state is
    // set first.
    spi_state = SPI_STATE_BUSY;
    if (HAL_SPI_TransmitReceive_DMA(&hspi1, spi_tx_frame[cur], spi_rx_frame[cur], FRAME_SIZE) == HAL_OK) {
        HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_RESET);
    } else {
        spi_state = SPI_STATE_ERROR;
        HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
    }

    // The previous transfer is finished, handle what it received while the
    // new transfer runs on the other buffer set.
    if (prev_received) {
        bb3_link_on_frame_received(&spi_link, spi_rx_frame[prev], FRAME_SIZE);
    }

    // Prepare the frame for the transfer after the one just started. The
    // previous buffer set is free: its transfer is complete.
    spi_build_tx(prev);
    spi_cur = prev;
}
