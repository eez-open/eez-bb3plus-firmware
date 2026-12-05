/*
 * EEZ DIB MIO168+ firmware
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
// USB CDC link with BB3+, see "USB CDC link with BB3+" in board.h. The
// frames are built, wrapped, unwrapped and handled by the module runtime
// (bb3_link_build_frame, bb3_usb_wrap, bb3_usb_receive and bb3_link_on_frame_received
// in bb3-module.c).
//
// on_usb_reset(), on_usb_data_received() and on_usb_transmit_complete() are
// called from the USB interrupt (see usbd_cdc_if.c). Main loop code that
// touches the state shared with them, or calls into the USB stack, does it
// with the USB interrupt disabled (the USB device stack is not reentrant, so
// the main loop and the interrupt must never be inside it at the same time).
//
// RX: received packets are copied into usb_rx_ring and the OUT endpoint is
// re-armed right away, so the host is NAKed only if the ring is full. The main
// loop takes the bytes from the ring, the runtime unwraps the frames and
// handles them (bb3_usb_receive).
//
// TX: the main loop builds a new frame as soon as one of the two frame
// buffers is free, i.e. frames are sent continuously as fast as the host reads
// them. While one frame is being sent, the next one is built in the other
// buffer and its transfer is started from on_usb_transmit_complete(). A frame
// that isn't sent in USB_TX_TIMEOUT_MS is dropped (usb_tx_check_timeout), so a
// lost transfer completion doesn't stop the sending for good.

// USB device handle (usb_device.c), USB OTG HS with the external ULPI PHY
extern USBD_HandleTypeDef hUsbDeviceHS;

// the state of the link in the runtime (bb3-module.h)
static bb3_link_t usb_link;
static uint8_t usb_field_versions[MODULE_NUM_FIELDS];
static bb3_stream_link_state_t usb_stream_states[NUM_STREAMS];

// Capacity of the TX frame buffers, smaller than BB3_USB_MAX_PAYLOAD_SIZE (the
// limit of the protocol). The assets are sent in several frames. Frames are
// not padded, each is sent with the length of the fields bb3_link_build_frame() put
// in it.
#define USB_TX_PAYLOAD_SIZE 2048

// OUT endpoint max packet size, high speed (CDC class uses the full speed size
// if enumerated at full speed, which is smaller)
#define USB_RX_PACKET_SIZE CDC_DATA_HS_MAX_PACKET_SIZE

#define USB_RX_RING_SIZE 2048 // must be a power of 2
_Static_assert((USB_RX_RING_SIZE & (USB_RX_RING_SIZE - 1)) == 0, "USB_RX_RING_SIZE must be a power of 2");
_Static_assert(USB_RX_RING_SIZE >= 2 * USB_RX_PACKET_SIZE, "USB_RX_RING_SIZE too small");

// The longest time a frame waits, from when it becomes the next one to send
// until its transfer ends. The host takes a frame in a few milliseconds while
// BB3+ reads the port. It stops taking them only while BB3+ doesn't read for
// long or has the port closed (e.g. while it starts), then the frames are stale
// anyway.
#define USB_TX_TIMEOUT_MS 500

////////////////////////////////////////////////////////////////////////////////

static inline void usb_irq_disable(void) {
    HAL_NVIC_DisableIRQ(OTG_HS_IRQn);
}

static inline void usb_irq_enable(void) {
    HAL_NVIC_EnableIRQ(OTG_HS_IRQn);
}

static bool usb_is_configured(void) {
    return hUsbDeviceHS.dev_state == USBD_STATE_CONFIGURED && hUsbDeviceHS.pClassData != NULL;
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

    if (usb_rx_free() >= USB_RX_PACKET_SIZE) {
        USBD_CDC_ReceivePacket(&hUsbDeviceHS);
    } else {
        usb_rx_paused = true;
    }
}

// unwraps the received frames, see usb_init()
static bb3_usb_receiver_t usb_receiver;
static uint8_t usb_rx_payload[BB3_USB_MAX_PAYLOAD_SIZE];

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
        bb3_usb_receive(&usb_receiver, &usb_link, usb_rx_ring + start, n);
        tail += n;
    }

    // bytes must be read before the USB IRQ can overwrite them
    __DMB();
    usb_rx_tail = tail;

    if (usb_rx_paused) {
        usb_irq_disable();
        if (usb_rx_paused && usb_rx_free() >= USB_RX_PACKET_SIZE) {
            usb_rx_paused = false;
            USBD_CDC_ReceivePacket(&hUsbDeviceHS);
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

// The frames dropped by usb_tx_check_timeout. No SCPI query reports it, read
// it with a debugger.
static volatile uint32_t usb_tx_timeouts;

// Starts the transfer of the next queued frame if idle. Called from the USB
// IRQ or with the USB IRQ disabled.
static void usb_tx_start(void) {
    if (usb_tx_active || usb_tx_sent == usb_tx_queued || !usb_is_configured()) {
        return;
    }

    uint32_t i = usb_tx_sent & 1;
    if (CDC_Transmit_HS(usb_tx_frames[i], (uint16_t)usb_tx_lengths[i]) == USBD_OK) {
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

    usb_tx_start();
}

// Drops the frame usb_tx_sent if it isn't sent USB_TX_TIMEOUT_MS after it
// became the next one: its transfer didn't start (the CDC class stayed busy)
// or didn't end (the completion of the IN transfer was lost, or the host
// stopped taking it). Without this a lost completion stops the sending for
// good, while the main loop goes on (ISSUES MIO-12). The IN endpoint is set to
// NAK and disabled, so the host gets nothing more of the frame, the packets
// already in its TX FIFO are flushed, and the CDC class is free for the next
// one. A part of the frame the host already has fails the CRC in BB3+, which
// then looks for the next frame. Called with the USB IRQ disabled.
static void usb_tx_check_timeout(void) {
    if (usb_tx_sent == usb_tx_queued || HAL_GetTick() - usb_tx_wait_start < USB_TX_TIMEOUT_MS) {
        return;
    }

    if (usb_is_configured()) {
        PCD_HandleTypeDef *hpcd = (PCD_HandleTypeDef *)hUsbDeviceHS.pData;
        uint32_t USBx_BASE = (uint32_t)hpcd->Instance;
        uint32_t epnum = CDC_IN_EP & 0xFU;

        // SNAK and EPDIS, waits until the core disabled the endpoint
        (void)HAL_PCD_EP_Abort(hpcd, CDC_IN_EP);
        // the TX FIFO empty interrupt would go on writing the dropped frame
        USBx_DEVICE->DIEPEMPMSK &= ~(1UL << epnum);
        (void)USB_FlushTxFifo(hpcd->Instance, epnum);
        // flushed now, not by the endpoint disabled interrupt, which could
        // come after the next frame is in the FIFO
        USBx_INEP(epnum)->DIEPINT = USB_OTG_DIEPINT_EPDISD;

        USBD_CDC_HandleTypeDef *hcdc = (USBD_CDC_HandleTypeDef *)hUsbDeviceHS.pClassData;
        hcdc->TxState = 0;
        // no ZLP for the dropped frame (USBD_CDC_DataIn)
        hUsbDeviceHS.ep_in[epnum].total_length = 0;
    }

    usb_tx_active = false;
    usb_tx_sent++;
    usb_tx_wait_start = HAL_GetTick();
    usb_tx_timeouts++;
}

static void usb_tx_tick(void) {
    if (usb_is_configured() && usb_tx_queued - usb_tx_sent < 2) {
        uint32_t i = usb_tx_queued & 1;
        uint8_t *frame = usb_tx_frames[i];

        uint32_t length = bb3_link_build_frame(&usb_link, frame + BB3_USB_HEADER_SIZE, USB_TX_PAYLOAD_SIZE);
        usb_tx_lengths[i] = bb3_usb_wrap(frame, length);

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
    bb3_usb_receiver_init(&usb_receiver, usb_rx_payload, sizeof(usb_rx_payload));
}

void usb_tick(void) {
    usb_rx_tick();
    usb_tx_tick();
}
