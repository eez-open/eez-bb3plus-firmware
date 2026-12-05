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

#include "usbd_core.h"
#include "usbd_cdc_if.h"

////////////////////////////////////////////////////////////////////////////////
// USB CDC link with BB3+, see "Links with BB3+" in board.h. The runtime
// (bb3-module.c) builds and handles the frames, and
// wraps and unwraps them (SOF, LENGTH, CRC, see "USB CDC" in
// docs/module_protocol.md): bb3_usb_wrap and bb3_usb_receive. This file moves
// the bytes.
//
// on_usb_reset(), on_usb_data_received() and on_usb_transmit_complete() are
// called from the USB interrupt (see usbd_cdc_if.c). Main loop code that
// touches the state shared with them, or calls into the USB stack, does it
// with the USB interrupt disabled (CDC IN and OUT endpoints share the same
// EP1 register, so the main loop and the interrupt must never access it at
// the same time).
//
// RX: received packets are copied into usb_rx_ring and the OUT endpoint is
// re-armed right away, so the host is NAKed only if the ring is full. The main
// loop takes the bytes from the ring, unwraps the frames and handles them.
//
// TX: the main loop builds a new frame when one of the two frame buffers is
// free and the frame is due (usb_frame_due): USB_FRAME_INTERVAL_US after the
// previous one, or right away while there is a backlog or shortly after a
// frame was received from BB3+. While one frame is being sent, the next
// one is built in the other buffer and its transfer is started from
// on_usb_transmit_complete(). A frame that isn't sent in USB_TX_TIMEOUT_MS is
// dropped (usb_tx_check_timeout), so a lost transfer completion doesn't stop
// the sending for good.

USBD_HandleTypeDef hUsbDeviceFS;

static bb3_link_t usb_link;
static uint8_t usb_field_versions[MODULE_NUM_FIELDS];
static bb3_stream_link_state_t usb_stream_states[NUM_STREAMS];

// The largest payload of a sent frame, the capacity of the TX frame buffers.
// The field samples and the asset chunks fill a frame up to it. Frames are not
// padded, each is sent with the exact length of the fields bb3_link_build_frame()
// put in it.
#define USB_TX_PAYLOAD_SIZE 2048

#define USB_RX_RING_SIZE 1024 // must be a power of 2
_Static_assert((USB_RX_RING_SIZE & (USB_RX_RING_SIZE - 1)) == 0, "USB_RX_RING_SIZE must be a power of 2");

// Frames sent back to back as fast as the host reads them were ~9000/s when
// idle (~1 MB/s, a third of the CPU here and as many frames for BB3+ to
// handle), so a frame is built at most every USB_FRAME_INTERVAL_US, except:
// - while there is a backlog: the previous frame was at least half full
//   (field samples or assets that didn't fit), then the next one is built as
//   soon as a buffer is free
// - for USB_RESPONSE_WINDOW_US after a frame was received from BB3+:
//   the response to it (SCPI response, SYNC_ACK, the changed settings and
//   streams) goes out right away. BB3+ sends a frame only when it has
//   something to send.
#define USB_FRAME_INTERVAL_US 1000
#define USB_RESPONSE_WINDOW_US 5000

// The longest time a frame waits, from when it becomes the next one to send
// until its transfer ends. The host takes a frame in a few milliseconds while
// BB3+ reads the port. It stops taking them only while BB3+ doesn't read for
// long or has the port closed (e.g. while it starts), then the frames are stale
// anyway.
#define USB_TX_TIMEOUT_MS 500

////////////////////////////////////////////////////////////////////////////////

static inline void usb_irq_disable(void) {
    HAL_NVIC_DisableIRQ(USB_DRD_FS_IRQn);
}

static inline void usb_irq_enable(void) {
    HAL_NVIC_EnableIRQ(USB_DRD_FS_IRQn);
}

static bool usb_is_configured(void) {
    return hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED && hUsbDeviceFS.pClassData != NULL;
}

////////////////////////////////////////////////////////////////////////////////
// RX

static uint8_t usb_rx_ring[USB_RX_RING_SIZE];
static volatile uint32_t usb_rx_head; // write position, free running, written by USB IRQ
static volatile uint32_t usb_rx_tail; // read position, free running, written by main loop
static volatile bool usb_rx_paused;   // OUT endpoint not re-armed because the ring is full

static uint32_t usb_rx_free(void) {
    return USB_RX_RING_SIZE - (usb_rx_head - usb_rx_tail);
}

// USB IRQ
void on_usb_data_received(uint8_t* Buf, uint32_t* pLen) {
    uint32_t len = *pLen;

    // can't happen, OUT endpoint is re-armed only if a whole packet fits
    uint32_t free = usb_rx_free();
    if (len > free) {
        len = free;
    }

    // copy to the ring, in two parts if it wraps
    uint32_t start = usb_rx_head & (USB_RX_RING_SIZE - 1);
    uint32_t n = USB_RX_RING_SIZE - start;
    if (n > len) {
        n = len;
    }
    memcpy(usb_rx_ring + start, Buf, n);
    memcpy(usb_rx_ring, Buf + n, len - n);

    // data must be in the ring before the main loop sees the new head
    __DMB();
    usb_rx_head += len;

    if (usb_rx_free() >= CDC_DATA_FS_MAX_PACKET_SIZE) {
        USBD_CDC_ReceivePacket(&hUsbDeviceFS);
    } else {
        usb_rx_paused = true;
    }
}

// Unwraps the received frames, the payload goes to usb_rx_frame
static bb3_usb_receiver_t usb_rx;
static uint8_t usb_rx_frame[BB3_USB_MAX_PAYLOAD_SIZE];

// DWT cycle counter when the last frame was received from BB3+, while
// it is within USB_RESPONSE_WINDOW_US (see usb_frame_due)
static uint32_t usb_rx_frame_cycles;
static bool usb_rx_frame_recent;

static void usb_rx_tick(void) {
    uint32_t head = usb_rx_head;
    uint32_t tail = usb_rx_tail;
    if (head == tail) {
        return;
    }

    // see on_usb_data_received()
    __DMB();

    // the bytes up to the end of the ring, then the rest from its start
    while (tail != head) {
        uint32_t start = tail & (USB_RX_RING_SIZE - 1);
        uint32_t n = USB_RX_RING_SIZE - start;
        if (n > head - tail) {
            n = head - tail;
        }
        if (bb3_usb_receive(&usb_rx, &usb_link, usb_rx_ring + start, n) > 0) {
            usb_rx_frame_cycles = DWT->CYCCNT;
            usb_rx_frame_recent = true;
        }
        tail += n;
    }

    // bytes must be read before the USB IRQ can overwrite them
    __DMB();
    usb_rx_tail = tail;

    if (usb_rx_paused) {
        usb_irq_disable();
        if (usb_rx_paused && usb_rx_free() >= CDC_DATA_FS_MAX_PACKET_SIZE) {
            usb_rx_paused = false;
            USBD_CDC_ReceivePacket(&hUsbDeviceFS);
        }
        usb_irq_enable();
    }
}

////////////////////////////////////////////////////////////////////////////////
// TX

static uint8_t usb_tx_frames[2][BB3_USB_HEADER_SIZE + USB_TX_PAYLOAD_SIZE + BB3_USB_CRC_SIZE];
static uint32_t usb_tx_lengths[2];
static volatile uint32_t usb_tx_queued; // frames queued, free running, written by main loop
static volatile uint32_t usb_tx_sent;   // frames sent (or dropped), free running, written by USB IRQ
                                        // (and usb_tx_check_timeout with it disabled)
static volatile bool usb_tx_active;     // IN transfer of frame usb_tx_sent in progress
// HAL tick when the frame usb_tx_sent became the next one to send, written by
// main loop and USB IRQ (see usb_tx_check_timeout)
static volatile uint32_t usb_tx_wait_start;

// Bumped once per frame sent to BB3+, used by update_measurements() to
// report the real measured transfer rate.
static volatile uint32_t usb_tx_frame_count;

// The frames dropped by usb_tx_check_timeout, for DIAG:INFO:CPU?
static volatile uint32_t usb_tx_timeouts;

// CPU cycles spent in the USB interrupt and in building the frames, see
// usb_get_cycles()
static volatile uint32_t usb_isr_cycles;
static uint32_t usb_build_cycles;

// Starts the transfer of the next queued frame if idle. Called from the USB
// IRQ or with the USB IRQ disabled.
static void usb_tx_start(void) {
    if (usb_tx_active || usb_tx_sent == usb_tx_queued || !usb_is_configured()) {
        return;
    }

    uint32_t i = usb_tx_sent & 1;
    if (TEMPLATE_Transmit(usb_tx_frames[i], (uint16_t)usb_tx_lengths[i]) == USBD_OK) {
        usb_tx_active = true;
    }
}

// USB IRQ
void on_usb_transmit_complete(void) {
    if (!usb_tx_active) {
        return;
    }

    usb_tx_active = false;
    usb_tx_sent++;
    usb_tx_wait_start = HAL_GetTick();
    usb_tx_frame_count++;

    usb_tx_start();
}

// Drops the frame usb_tx_sent if it isn't sent USB_TX_TIMEOUT_MS after it
// became the next one: its transfer didn't start (the CDC class stayed busy)
// or didn't end (the completion of the IN transfer was lost, or the host
// stopped taking it). Without this a lost completion stops the sending for
// good, while the main loop goes on (ISSUES DCP-13). The IN endpoint is set to
// NAK, so the host gets nothing more of the frame, and the CDC class is free
// for the next one. A part of the frame the host already has fails the CRC in
// BB3+, which then looks for the next frame. Called with the USB IRQ disabled.
static void usb_tx_check_timeout(void) {
    if (usb_tx_sent == usb_tx_queued || HAL_GetTick() - usb_tx_wait_start < USB_TX_TIMEOUT_MS) {
        return;
    }

    if (usb_is_configured()) {
        (void)HAL_PCD_EP_Abort((PCD_HandleTypeDef *)hUsbDeviceFS.pData, CDC_IN_EP);
        USBD_CDC_HandleTypeDef *hcdc = (USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;
        hcdc->TxState = 0;
        // no ZLP for the dropped frame (USBD_CDC_DataIn)
        hUsbDeviceFS.ep_in[CDC_IN_EP & 0xFU].total_length = 0;
    }

    usb_tx_active = false;
    usb_tx_sent++;
    usb_tx_wait_start = HAL_GetTick();
    usb_tx_timeouts++;
}

// DWT cycle counter when the previous frame was built and its payload length
static uint32_t usb_last_frame_cycles;
static uint32_t usb_last_frame_length;

// The next frame is to be built now, see USB_FRAME_INTERVAL_US. The cycle
// counter wraps around every ~17 s, then a frame can wait one interval more.
static bool usb_frame_due(void) {
    uint32_t cycles_per_us = SystemCoreClock / 1000000U;
    uint32_t now = DWT->CYCCNT;

    if (usb_rx_frame_recent) {
        if (now - usb_rx_frame_cycles < USB_RESPONSE_WINDOW_US * cycles_per_us) {
            return true;
        }
        usb_rx_frame_recent = false;
    }

    if (usb_last_frame_length >= USB_TX_PAYLOAD_SIZE / 2) {
        return true;
    }

    return now - usb_last_frame_cycles >= USB_FRAME_INTERVAL_US * cycles_per_us;
}

static void usb_tx_tick(void) {
    if (usb_is_configured() && usb_tx_queued - usb_tx_sent < 2 && usb_frame_due()) {
        uint32_t i = usb_tx_queued & 1;
        uint8_t *frame = usb_tx_frames[i];

        uint32_t start = DWT->CYCCNT;
        usb_last_frame_cycles = start;

        uint32_t length = bb3_link_build_frame(&usb_link, frame + BB3_USB_HEADER_SIZE, USB_TX_PAYLOAD_SIZE);
        usb_last_frame_length = length;

        usb_tx_lengths[i] = bb3_usb_wrap(frame, length);

        // also the interrupts meanwhile, see update_measurements()
        usb_build_cycles += DWT->CYCCNT - start;

        usb_irq_disable();
        if (usb_tx_queued == usb_tx_sent) {
            usb_tx_wait_start = HAL_GetTick();
        }
        usb_tx_queued++;
        usb_irq_enable();
    }

    // Also when nothing was queued now: frames queued while USB was not
    // configured (e.g. suspended) are started here once it is again, if they
    // aren't dropped by the timeout before.
    usb_irq_disable();
    usb_tx_check_timeout();
    usb_tx_start();
    usb_irq_enable();
}

////////////////////////////////////////////////////////////////////////////////

// USB IRQ, CDC interface (re)initialized or deinitialized (configuration set,
// USB reset, cable unplugged). Transfer in progress (if any) is aborted and
// queued frames are dropped. Bytes left in the RX ring are still handled by
// the main loop, the frame receiver resynchronizes on the next SOF if needed.
void on_usb_reset(void) {
    usb_tx_active = false;
    usb_tx_sent = usb_tx_queued;
    usb_rx_paused = false;
}

void usb_init(void) {
    bb3_link_init(&usb_link, usb_field_versions, MODULE_NUM_FIELDS, usb_stream_states, NUM_STREAMS);
    bb3_usb_receiver_init(&usb_rx, usb_rx_frame, sizeof(usb_rx_frame));
}

void usb_tick(void) {
    usb_rx_tick();
    usb_tx_tick();
}

uint32_t usb_get_frame_count(void) {
    return usb_tx_frame_count;
}

uint32_t usb_get_tx_timeouts(void) {
    return usb_tx_timeouts;
}

// USB_DRD_FS_IRQHandler, the cycles spent in HAL_PCD_IRQHandler
void usb_on_irq_cycles(uint32_t cycles) {
    usb_isr_cycles += cycles;
}

void usb_get_cycles(uint32_t *isr_cycles, uint32_t *build_cycles) {
    *isr_cycles = usb_isr_cycles;
    *build_cycles = usb_build_cycles;
}
