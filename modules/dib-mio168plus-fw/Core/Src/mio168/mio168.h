#ifndef MIO168_H
#define MIO168_H

// MIO168_SIMULATOR: built as a dynamic library for the BB3+ simulator (see
// simulator/), only the comm protocol with the master (protocol.c) is compiled,
// without the STM32 HAL.
#ifndef MIO168_SIMULATOR
#include "main.h"
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../../../../eez-bb3plus-cm5-firmware/bb3-plus-dib-interface/bb3p-dib-module.h"

////////////////////////////////////////////////////////////////////////////////
// HAL handles (main.c)

#ifndef MIO168_SIMULATOR
extern SPI_HandleTypeDef hspi2;
#endif

////////////////////////////////////////////////////////////////////////////////
// SPI comm protocol with the master (BB3+ GenericModule, see bb3p-dib-module.h
// and dib-generic/dib-bridge-spi.cpp in eez-bb3plus-cm5-firmware).
//
// Every SPI transfer is one FRAME_SIZE frame followed by CRC8 of the frame, in
// both directions. The CRC8 byte is appended and checked by the SPI2 hardware
// CRC unit (polynomial 0x107, CRCPR = 0x07, all zero init - see MX_SPI2_Init),
// so the DMA transfer length is just FRAME_SIZE. A frame contains fields (u16
// tag, u32 length, data) until BB3P_FIELD_TAG_NONE or the end of the frame.
//
// DIB_IRQ: low - ready for the next transfer, high - busy (handling the
// received frame and building the next one).

#define FRAME_SIZE 1024

////////////////////////////////////////////////////////////////////////////////
// USB CDC comm protocol with the master. Frames contain the same fields as
// SPI frames, but USB CDC is a byte stream, so each frame is wrapped as:
//
//   SOF     2 bytes    0xEE 0xB3
//   LENGTH  uint32_t   payload length, little endian, at most USB_FRAME_SIZE
//   PAYLOAD LENGTH     fields
//   CRC     uint16_t   CRC-16/CCITT-FALSE of LENGTH and PAYLOAD, little endian
//
// Both sides send a frame only when they have something to send. Receiver
// resynchronizes by searching for the next SOF after invalid frame.

#define USB_FRAME_SIZE (4 * 1024)

////////////////////////////////////////////////////////////////////////////////
// GLOBAL VARIABLES (defined in mio168.c)

// State of one comm link with the master (SPI2 or USB CDC)
typedef struct {
    // assets are being sent to the master, assets_pos is the number of bytes
    // already put in the frames
    bool assets_sending;
    uint32_t assets_pos;

    // measured frames sent per second, see update_measurements()
    uint32_t transfer_rate;

    // DIB_SYNC received, DIB_SYNC_ACK with dib_sync_seq is to be sent in the
    // next frame
    bool dib_sync_ack_pending;
    uint32_t dib_sync_seq;
} mio168_link_t;

typedef struct {
    // SPI comm with the master, spi_done: 0 - transfer in progress, 1 - idle
    // (start the next transfer), 2 - transfer complete, 3 - transfer error
    volatile int spi_done;
    uint8_t spi_tx_frame[FRAME_SIZE];
    uint8_t spi_rx_frame[FRAME_SIZE];

    mio168_link_t spi_link;
    mio168_link_t usb_link;
} mio168_global_vars_t;

extern mio168_global_vars_t global_vars;

////////////////////////////////////////////////////////////////////////////////
// mio168.c

void mio168_init(void);
void mio168_tick(void);

////////////////////////////////////////////////////////////////////////////////
// protocol.c

// Handles fields received from the master over the link.
void on_frame_received(mio168_link_t *link, const uint8_t *frame, uint32_t frame_size);
// Puts the fields to be sent to the master over the link in the frame, returns
// the number of bytes used (at most frame_size).
uint32_t build_frame(mio168_link_t *link, uint8_t *frame, uint32_t frame_size);

////////////////////////////////////////////////////////////////////////////////
// spi.c

void spi_init(void);
void spi_tick(void);
uint32_t spi_get_transfer_count(void);

////////////////////////////////////////////////////////////////////////////////
// usb.c

void usb_tick(void);
uint32_t usb_get_transfer_count(void);

////////////////////////////////////////////////////////////////////////////////
// cs.c

// Chip selects of the SPI3 and SPI4 devices are decoded from CS_A2..A0 by one
// decoder shared by both buses. Device codes: 000 - AFE3 relay driver (SPI4),
// 001 - ADC (SPI3), 101 - DOUT TLE75008 (SPI4), 110 - DIN IOEXP (SPI4),
// 111 - AFE3 IOEXP (SPI4).

// CS_A2..A0 code when nothing is selected, must be a code no device uses
#define CS_CODE_NONE 0b100

void cs_set_code(uint8_t code);

// Busy wait delay (DWT cycle counter), delay_init() must be called first.
void delay_init(void);
void delay_us(uint32_t us);

////////////////////////////////////////////////////////////////////////////////
// afe3/adc.c

extern float ain1_value;
extern float ain2_value;
extern float ain3_value;
extern float ain4_value;

// Initializes the ADC and starts the conversion, returns false if the ADC
// registers couldn't be written.
bool adc_init(void);
// Reads the last conversion result into ain1_value .. ain4_value if a new one
// is ready.
void adc_tick(void);
// Sets the range of the channel (0 .. 3), see the table at the top of
// afe3/adc.c. Returns false if the channel or range is invalid or the AFE
// outputs couldn't be set.
bool adc_set_range(uint8_t channel, uint8_t range);
// Returns the range of the channel, 0xFF if not set.
uint8_t adc_get_range(uint8_t channel);

// ain1_value .. ain4_value are moving averages of the last N ADC values, N is
// set per channel (1 - no averaging)
#define ADC_MOVING_AVERAGE_MAX_SIZE 64
#define ADC_MOVING_AVERAGE_DEFAULT_SIZE 16
// Sets the moving average window size (1 .. ADC_MOVING_AVERAGE_MAX_SIZE) of
// the channel (0 .. 3), returns false if invalid. Average is restarted.
bool adc_set_average_size(uint8_t channel, uint32_t size);

////////////////////////////////////////////////////////////////////////////////
// din.c - digital inputs, IO Expander PCAL9714 on SPI4

// Configures port 0 as inputs, returns false if the IOEXP doesn't respond.
bool din_ioexp_init(void);
// Reads all eight inputs (bit 0 - DIN1), returns false on SPI error.
bool read_din(uint8_t *state);

////////////////////////////////////////////////////////////////////////////////
// dout.c - digital outputs, High-Side Switch TLE75008 on SPI4

// Resets the TLE75008 (all outputs off), returns false if it doesn't
// respond.
bool dout_ioexp_init(void);
// Sets all eight outputs (bit 0 - DOUT1), returns false on SPI error.
bool write_dout(uint8_t state);
uint8_t get_dout(void);

#endif // MIO168_H
