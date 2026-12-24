/*
 * EEZ BB3+ Application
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

#pragma once

#include <stdint.h>

typedef struct {
    // Fixed frame size bridge: size of every frame exchanged with the module.
    // Variable frame size bridge: maximum size of a frame.
    uint32_t frameSize;

    // If false, frames are exchanged with transmit_start and transmit_poll:
    // BB3+ sends a frame of frameSize bytes and gets a frame of frameSize
    // bytes back.
    // If true, frames are exchanged with send and receive: each side sends a
    // frame, of any size up to frameSize, only when it has something to send.
    bool variableFrameSize;

    // Called for a slot with a module, before init: returns true if the module
    // has firmware. If not, init is not called and Resync can ask again, while
    // the other modules are running.
    bool (*is_firmware_installed)(uint8_t slotIndex, uint16_t moduleType);

    // Returns bridge context or nullptr if module is not available.
    void *(*init)(uint8_t slotIndex, uint16_t moduleType);

    // Starts the exchange of one frame of data_length bytes with the module,
    // without waiting for it to finish. in_data is copied, so it can be reused
    // right away. Only one exchange can be in progress. Returns 0 on success.
    int (*transmit_start)(void *context, const uint8_t *in_data, int data_length);

    // Checks the exchange started with transmit_start, without waiting.
    // Returns 0 while it is in progress. When it is finished returns 1 and
    // out_data (data_length bytes) is filled with the module's response or -1
    // on error. After it returned 1 or -1 the next exchange can be started.
    int (*transmit_poll)(void *context, uint8_t *out_data, int data_length);

    // Sends one frame of data_length bytes to the module. Returns 0 on success.
    int (*send)(void *context, const uint8_t *data, int data_length);

    // Receives one frame from the module into data (max_length bytes at most),
    // waiting for it at most timeout_ms (0 for no wait). Returns the frame
    // length, 0 if no frame was received or -1 on error. Empty frames are
    // skipped.
    int (*receive)(void *context, uint8_t *data, int max_length, uint32_t timeout_ms);

    // Sync pulse (rising edge) for the modules without the sync line
    // (simulator), nullptr if the bridge doesn't need it.
    void (*sync_pulse)(void *context);

    // Closes the devices of the link (e.g. for a firmware update of the
    // module, system_update.h), the next exchange opens them again. Called
    // only while no exchange is in progress. nullptr if the bridge has
    // nothing to close.
    void (*close)(void *context);

    // The module is taken out of the slot: the bridge context is deleted, the
    // next init starts the module from its power on state. Called only while no
    // exchange is in progress. nullptr if the bridge doesn't support it (the
    // modules of the hardware are changed with the power off).
    void (*destroy)(void *context);
} ModuleBridge;