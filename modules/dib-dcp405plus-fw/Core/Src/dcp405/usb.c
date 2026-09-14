#include "dcp405.h"

#include <memory.h>

#include "usbd_core.h"
#include "usbd_cdc_if.h"

////////////////////////////////////////////////////////////////////////////////
// USB CDC link with BB3+, see "Links with BB3+" in dcp405.h. The frames are
// built and handled by the runtime (bb3-module.c, included in protocol.c),
// this file wraps and unwraps them (SOF, LENGTH, CRC, see "USB CDC" in
// docs/module_protocol.md).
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
// on_usb_transmit_complete().

USBD_HandleTypeDef hUsbDeviceFS;

#define USB_SOF_0 0xEE
#define USB_SOF_1 0xB3

#define USB_FRAME_HEADER_SIZE (2 + sizeof(uint32_t)) // SOF + LENGTH
#define USB_FRAME_CRC_SIZE sizeof(uint16_t)

// The largest payload of a sent frame, the capacity of the TX frame buffers.
// The field samples and the asset chunks fill a frame up to it. Frames are not
// padded, each is sent with the exact length of the fields bb3_build_frame()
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

////////////////////////////////////////////////////////////////////////////////
// CRC-16/CCITT-FALSE: polynomial 0x1021, init 0xFFFF, not reflected, no final
// XOR ("123456789" -> 0x29B1)

#define CRC16_INIT 0xFFFF

static const uint16_t crc16_table[256] = {
    0x0000, 0x1021, 0x2042, 0x3063, 0x4084, 0x50A5, 0x60C6, 0x70E7,
    0x8108, 0x9129, 0xA14A, 0xB16B, 0xC18C, 0xD1AD, 0xE1CE, 0xF1EF,
    0x1231, 0x0210, 0x3273, 0x2252, 0x52B5, 0x4294, 0x72F7, 0x62D6,
    0x9339, 0x8318, 0xB37B, 0xA35A, 0xD3BD, 0xC39C, 0xF3FF, 0xE3DE,
    0x2462, 0x3443, 0x0420, 0x1401, 0x64E6, 0x74C7, 0x44A4, 0x5485,
    0xA56A, 0xB54B, 0x8528, 0x9509, 0xE5EE, 0xF5CF, 0xC5AC, 0xD58D,
    0x3653, 0x2672, 0x1611, 0x0630, 0x76D7, 0x66F6, 0x5695, 0x46B4,
    0xB75B, 0xA77A, 0x9719, 0x8738, 0xF7DF, 0xE7FE, 0xD79D, 0xC7BC,
    0x48C4, 0x58E5, 0x6886, 0x78A7, 0x0840, 0x1861, 0x2802, 0x3823,
    0xC9CC, 0xD9ED, 0xE98E, 0xF9AF, 0x8948, 0x9969, 0xA90A, 0xB92B,
    0x5AF5, 0x4AD4, 0x7AB7, 0x6A96, 0x1A71, 0x0A50, 0x3A33, 0x2A12,
    0xDBFD, 0xCBDC, 0xFBBF, 0xEB9E, 0x9B79, 0x8B58, 0xBB3B, 0xAB1A,
    0x6CA6, 0x7C87, 0x4CE4, 0x5CC5, 0x2C22, 0x3C03, 0x0C60, 0x1C41,
    0xEDAE, 0xFD8F, 0xCDEC, 0xDDCD, 0xAD2A, 0xBD0B, 0x8D68, 0x9D49,
    0x7E97, 0x6EB6, 0x5ED5, 0x4EF4, 0x3E13, 0x2E32, 0x1E51, 0x0E70,
    0xFF9F, 0xEFBE, 0xDFDD, 0xCFFC, 0xBF1B, 0xAF3A, 0x9F59, 0x8F78,
    0x9188, 0x81A9, 0xB1CA, 0xA1EB, 0xD10C, 0xC12D, 0xF14E, 0xE16F,
    0x1080, 0x00A1, 0x30C2, 0x20E3, 0x5004, 0x4025, 0x7046, 0x6067,
    0x83B9, 0x9398, 0xA3FB, 0xB3DA, 0xC33D, 0xD31C, 0xE37F, 0xF35E,
    0x02B1, 0x1290, 0x22F3, 0x32D2, 0x4235, 0x5214, 0x6277, 0x7256,
    0xB5EA, 0xA5CB, 0x95A8, 0x8589, 0xF56E, 0xE54F, 0xD52C, 0xC50D,
    0x34E2, 0x24C3, 0x14A0, 0x0481, 0x7466, 0x6447, 0x5424, 0x4405,
    0xA7DB, 0xB7FA, 0x8799, 0x97B8, 0xE75F, 0xF77E, 0xC71D, 0xD73C,
    0x26D3, 0x36F2, 0x0691, 0x16B0, 0x6657, 0x7676, 0x4615, 0x5634,
    0xD94C, 0xC96D, 0xF90E, 0xE92F, 0x99C8, 0x89E9, 0xB98A, 0xA9AB,
    0x5844, 0x4865, 0x7806, 0x6827, 0x18C0, 0x08E1, 0x3882, 0x28A3,
    0xCB7D, 0xDB5C, 0xEB3F, 0xFB1E, 0x8BF9, 0x9BD8, 0xABBB, 0xBB9A,
    0x4A75, 0x5A54, 0x6A37, 0x7A16, 0x0AF1, 0x1AD0, 0x2AB3, 0x3A92,
    0xFD2E, 0xED0F, 0xDD6C, 0xCD4D, 0xBDAA, 0xAD8B, 0x9DE8, 0x8DC9,
    0x7C26, 0x6C07, 0x5C64, 0x4C45, 0x3CA2, 0x2C83, 0x1CE0, 0x0CC1,
    0xEF1F, 0xFF3E, 0xCF5D, 0xDF7C, 0xAF9B, 0xBFBA, 0x8FD9, 0x9FF8,
    0x6E17, 0x7E36, 0x4E55, 0x5E74, 0x2E93, 0x3EB2, 0x0ED1, 0x1EF0,
};

static inline uint16_t crc16_byte(uint16_t crc, uint8_t data) {
    return (uint16_t)(crc << 8) ^ crc16_table[(uint8_t)((crc >> 8) ^ data)];
}

static uint16_t crc16(const uint8_t *data, uint32_t length) {
    uint16_t crc = CRC16_INIT;
    while (length--) {
        crc = crc16_byte(crc, *data++);
    }
    return crc;
}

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

// Frame receiver state
typedef enum {
    USB_RX_STATE_SOF_0,
    USB_RX_STATE_SOF_1,
    USB_RX_STATE_LENGTH,
    USB_RX_STATE_PAYLOAD,
    USB_RX_STATE_CRC
} usb_rx_state_t;

static usb_rx_state_t usb_rx_state;
static uint32_t usb_rx_count;  // bytes received in the current state
static uint32_t usb_rx_length; // payload length
static uint16_t usb_rx_crc;    // CRC calculated over LENGTH and PAYLOAD
static uint16_t usb_rx_frame_crc; // CRC received
static uint8_t usb_rx_frame[USB_FRAME_SIZE];

// DWT cycle counter when the last frame was received from BB3+, while
// it is within USB_RESPONSE_WINDOW_US (see usb_frame_due)
static uint32_t usb_rx_frame_cycles;
static bool usb_rx_frame_recent;

// Feeds one received byte to the frame receiver. On invalid frame (too long or
// wrong CRC) it goes back to searching for the next SOF.
static void usb_rx_byte(uint8_t byte) {
    switch (usb_rx_state) {
    case USB_RX_STATE_SOF_0:
        if (byte == USB_SOF_0) {
            usb_rx_state = USB_RX_STATE_SOF_1;
        }
        break;

    case USB_RX_STATE_SOF_1:
        if (byte == USB_SOF_1) {
            usb_rx_state = USB_RX_STATE_LENGTH;
            usb_rx_count = 0;
            usb_rx_length = 0;
            usb_rx_crc = CRC16_INIT;
        } else if (byte != USB_SOF_0) {
            usb_rx_state = USB_RX_STATE_SOF_0;
        }
        break;

    case USB_RX_STATE_LENGTH:
        usb_rx_crc = crc16_byte(usb_rx_crc, byte);
        usb_rx_length |= (uint32_t)byte << (8 * usb_rx_count);
        if (++usb_rx_count == sizeof(uint32_t)) {
            usb_rx_count = 0;
            if (usb_rx_length > USB_FRAME_SIZE) {
                usb_rx_state = USB_RX_STATE_SOF_0;
            } else if (usb_rx_length == 0) {
                usb_rx_frame_crc = 0;
                usb_rx_state = USB_RX_STATE_CRC;
            } else {
                usb_rx_state = USB_RX_STATE_PAYLOAD;
            }
        }
        break;

    case USB_RX_STATE_PAYLOAD:
        usb_rx_crc = crc16_byte(usb_rx_crc, byte);
        usb_rx_frame[usb_rx_count] = byte;
        if (++usb_rx_count == usb_rx_length) {
            usb_rx_count = 0;
            usb_rx_frame_crc = 0;
            usb_rx_state = USB_RX_STATE_CRC;
        }
        break;

    case USB_RX_STATE_CRC:
        usb_rx_frame_crc |= (uint16_t)(byte << (8 * usb_rx_count));
        if (++usb_rx_count == USB_FRAME_CRC_SIZE) {
            if (usb_rx_frame_crc == usb_rx_crc) {
                bb3_on_frame_received(&global_vars.usb_link, usb_rx_frame, usb_rx_length);
                usb_rx_frame_cycles = DWT->CYCCNT;
                usb_rx_frame_recent = true;
            }
            usb_rx_state = USB_RX_STATE_SOF_0;
        }
        break;
    }
}

static void usb_rx_tick(void) {
    uint32_t head = usb_rx_head;
    uint32_t tail = usb_rx_tail;
    if (head == tail) {
        return;
    }

    // see on_usb_data_received()
    __DMB();

    while (tail != head) {
        usb_rx_byte(usb_rx_ring[tail & (USB_RX_RING_SIZE - 1)]);
        tail++;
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

static uint8_t usb_tx_frames[2][USB_FRAME_HEADER_SIZE + USB_TX_PAYLOAD_SIZE + USB_FRAME_CRC_SIZE];
static uint32_t usb_tx_lengths[2];
static volatile uint32_t usb_tx_queued; // frames queued, free running, written by main loop
static volatile uint32_t usb_tx_sent;   // frames sent (or dropped), free running, written by USB IRQ
static volatile bool usb_tx_active;     // IN transfer of frame usb_tx_sent in progress

// Bumped once per frame sent to BB3+, used by update_measurements() to
// report the real measured transfer rate.
static volatile uint32_t usb_tx_frame_count;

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
    usb_tx_frame_count++;

    usb_tx_start();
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

        uint32_t length = bb3_build_frame(&global_vars.usb_link, frame + USB_FRAME_HEADER_SIZE, USB_TX_PAYLOAD_SIZE);
        usb_last_frame_length = length;

        frame[0] = USB_SOF_0;
        frame[1] = USB_SOF_1;
        memcpy(frame + 2, &length, sizeof(length));
        uint16_t crc = crc16(frame + 2, sizeof(length) + length);
        memcpy(frame + USB_FRAME_HEADER_SIZE + length, &crc, sizeof(crc));

        usb_tx_lengths[i] = USB_FRAME_HEADER_SIZE + length + USB_FRAME_CRC_SIZE;

        // also the interrupts meanwhile, see update_measurements()
        usb_build_cycles += DWT->CYCCNT - start;

        usb_irq_disable();
        usb_tx_queued++;
        usb_irq_enable();
    }

    // Also when nothing was queued now: frames queued while USB was not
    // configured (e.g. suspended) are started here once it is again.
    usb_irq_disable();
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

void usb_tick(void) {
    usb_rx_tick();
    usb_tx_tick();
}

uint32_t usb_get_transfer_count(void) {
    return usb_tx_frame_count;
}

// USB_DRD_FS_IRQHandler, the cycles spent in HAL_PCD_IRQHandler
void usb_on_irq_cycles(uint32_t cycles) {
    usb_isr_cycles += cycles;
}

void usb_get_cycles(uint32_t *isr_cycles, uint32_t *build_cycles) {
    *isr_cycles = usb_isr_cycles;
    *build_cycles = usb_build_cycles;
}
