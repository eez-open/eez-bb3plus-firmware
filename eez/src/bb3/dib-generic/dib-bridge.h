/*
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include <stdint.h>

typedef struct {
    // Fixed frame size bridge: size of every frame exchanged with the module.
    // Variable frame size bridge: maximum size of a frame.
    uint32_t FRAME_SIZE;

    // If false, frames are exchanged with transmit: BB3+ sends a frame of
    // FRAME_SIZE bytes and gets a frame of FRAME_SIZE bytes back.
    // If true, frames are exchanged with send and receive: each side sends a
    // frame, of any size up to FRAME_SIZE, only when it has something to send.
    bool VARIABLE_FRAME_SIZE;

    // Returns bridge context or nullptr if module is not available.
    void *(*init)(uint8_t slotIndex, uint16_t moduleType);

    // Exchanges one frame of data_length bytes with the module: in_data is sent
    // to the module and out_data is filled with the module's response.
    // Returns 0 on success.
    int (*transmit)(void *context, uint8_t *in_data, uint8_t *out_data, int data_length);

    // Sends one frame of data_length bytes to the module. Returns 0 on success.
    int (*send)(void *context, const uint8_t *data, int data_length);

    // Receives one frame from the module into data (max_length bytes at most),
    // waiting for it at most timeout_ms (0 for no wait). Returns the frame
    // length, 0 if no frame was received or -1 on error. Empty frames are
    // skipped.
    int (*receive)(void *context, uint8_t *data, int max_length, uint32_t timeout_ms);
} DibBridge;