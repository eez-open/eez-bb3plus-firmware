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
    uint32_t FRAME_SIZE;

    // Returns bridge context or nullptr if module is not available.
    void *(*init)(uint8_t slotIndex, uint16_t moduleType);

    // Exchanges one frame of data_length bytes with the module: in_data is sent
    // to the module and out_data is filled with the module's response.
    // Returns 0 on success.
    int (*transmit)(void *context, uint8_t *in_data, uint8_t *out_data, int data_length);
} DibBridge;