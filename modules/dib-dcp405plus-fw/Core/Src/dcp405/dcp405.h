#ifndef DCP405_H
#define DCP405_H

// DCP405_SIMULATOR: built as a dynamic library for the BB3+ simulator (see
// simulator/), only the comm protocol with the master (protocol.c) and the DAC
// output execution (dac_output.c) are compiled, without the STM32 HAL.
#ifndef DCP405_SIMULATOR
#include "main.h"
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef DCP405_SIMULATOR
#include "../ADS131A04/ADS131A04.h"
#endif

#include "../../../../eez-bb3plus-cm5-firmware/bb3-plus-dib-interface/bb3p-dib-module.h"

#include "field_stream.h"

////////////////////////////////////////////////////////////////////////////////
// Configuration

#define IOEXP_DIAG 0
#if IOEXP_DIAG
#define IOEXP_DIAG_INTERVAL 1000U
#endif

// ADC channel count: 4 clocks out all four ADS131A04 channels every frame
// (fixed 6-word/18-byte frames); 2 enables only channels 1-2 (u_mon/i_mon,
// the only ones actually consumed, see adc_capture_finish()) and switches the
// ADC into dynamic-frame mode for shorter 3-word/9-byte frames - see
// ADS131_Init(). Changing this requires a rebuild/reflash.
#define ADC_NUM_CHANNELS 2

// timeout for the blocking SPI3 transfers (IOEXP and DAC)
#define SPI_TIMEOUT 10

////////////////////////////////////////////////////////////////////////////////
// HAL handles (main.c)

#ifndef DCP405_SIMULATOR
extern CRC_HandleTypeDef hcrc;

extern SPI_HandleTypeDef hspi1;
extern SPI_HandleTypeDef hspi2;
extern SPI_HandleTypeDef hspi3;

extern I2C_HandleTypeDef hi2c1;

extern TIM_HandleTypeDef htim6;
#endif

////////////////////////////////////////////////////////////////////////////////
// SPI comm protocol with the master (BB3+ GenericModule, see bb3p-dib-module.h
// and dib-generic/dib-bridge-spi.cpp in eez-bb3plus-cm5-firmware).
//
// Every SPI transfer is one FRAME_SIZE frame followed by CRC8 of the frame, in
// both directions. The CRC8 byte is appended and checked by the SPI1 hardware
// CRC unit (polynomial 0x107, all zero init - see MX_SPI1_Init), so the DMA
// transfer length is just FRAME_SIZE. A frame contains fields (u16 tag, u32
// length, data) until BB3P_FIELD_TAG_NONE or the end of the frame. Power
// channel fields have channel index (u8) before the field value.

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
// IOEXP PCAL9722 pins

// output port 0
#define OUTPUT_AUX_ISET_SW   (1 << 0) // implemented
#define OUTPUT_AUX_USET_SW   (1 << 1) // implemented
#define OUTPUT_CC_LED_OUT    (1 << 2) // implemented
#define OUTPUT_CV_LED_OUT    (1 << 3) // implemented
#define OUTPUT_SET_DP        (1 << 4) // implemented
#define OUTPUT_RSENSE        (1 << 5) // implemented
#define OUTPUT_CURR_HI       (1 << 6) // implemented
#define OUTPUT_CURR_LO       (1 << 7) // implemented

// output port 1
#define OUTPUT_OE_TRIG       (1 << 0) // implemented
#define OUTPUT_TEMP_CS       (1 << 1)
#define OUTPUT_OE_LED_RED    (1 << 2) // implemented
#define OUTPUT_OE_LED_GREEN  (1 << 3)
#define OUTPUT_DUTY_100      (1 << 4)
#define OUTPUT_PREG_OE       (1 << 5) // implemented
#define OUTPUT_RESERVED_1    (1 << 6)
#define OUTPUT_OVP_EN        (1 << 7) // implemented

// input port 2
#define INPUT_RSENSE_ERR     (1 << 0)
#define INPUT_PWRGOOD        (1 << 1)
#define INPUT_CC_ACTIVE      (1 << 2)
#define INPUT_CV_ACTIVE      (1 << 3)
#define INPUT_OVP_FAULT      (1 << 4)
#define INPUT_RESERVED_1     (1 << 5)

////////////////////////////////////////////////////////////////////////////////
// GLOBAL VARIABLES (defined in dcp405.c)

// State of one comm link with the master (SPI1 or USB CDC)
typedef struct {
    // assets are being sent to the master, assets_pos is the number of bytes
    // already put in the frames
    bool assets_sending;
    uint32_t assets_pos;

    // measured frames sent per second, see update_measurements()
    uint32_t transfer_rate;

    // field sample streams sent over this link, see field_stream.c
    bb3p_fs_link_t streams;

    // DIB_SYNC received, DIB_SYNC_ACK with dib_sync_seq is to be sent in the
    // next frame
    bool dib_sync_ack_pending;
    uint32_t dib_sync_seq;

    // versions of the custom fields sent over this link, see protocol.c
    uint8_t field_versions[64];
    uint8_t field_round_robin;
} dcp405_link_t;

typedef struct {
    // IOEXP
    bool testResult_ioexp;
    uint8_t last_ioexp_outputs_0;
    uint8_t ioexp_outputs_0;
    uint8_t last_ioexp_outputs_1;
    uint8_t ioexp_outputs_1;
    uint8_t ioexp_inputs_2;
    uint32_t ioexp_last_check_tick;

    // IOEXP diagnostics
    #if IOEXP_DIAG
    uint8_t ioexp_diag_flags;
    uint8_t ioexp_spi_error_count;
    uint8_t ioexp_diag_expected;
    uint8_t ioexp_diag_actual;
    #endif

    // OE and DP handling
    bool oe_enabled;
    uint32_t switch_dp_off_start_tick;

    // DAC
    uint16_t u_dac;
    uint16_t i_dac;

    // LED
    int led_state;

    // SPI comm with the master
    int spiDone;
    // Ping-pong buffers let spi_tick() start DMA before handling the last frame.
    uint8_t spi_tx_frame[2][FRAME_SIZE];
    uint8_t spi_rx_frame[2][FRAME_SIZE];

    dcp405_link_t spi_link;
    dcp405_link_t usb_link;

    // measured ADC sample rate reported to the master
    uint32_t adc_sps_rate;

    // CPU load in the last second (permille of the CPU cycles) and the ADC
    // capture counters, see update_measurements() and DIAG:INFO:ADC? (not
    // measured in the simulator)
    struct {
        uint16_t adc_isr;
        uint16_t usb_isr;
        uint16_t usb_build;
        uint32_t loops_per_second;
        uint32_t adc_busy;
        uint32_t adc_errors;
        uint32_t adc_stalls;
    } diag;
} dcp405_global_vars_t;

extern dcp405_global_vars_t global_vars;

////////////////////////////////////////////////////////////////////////////////
// dcp405.c

// Output enable, the output state is kept in global_vars.oe_enabled.
void oe_on(void);
void oe_off(void);

////////////////////////////////////////////////////////////////////////////////
// protocol.c

// Handles fields received from the master over the link.
void on_frame_received(dcp405_link_t *link, const uint8_t *frame, uint32_t frame_size);
// Puts the fields to be sent to the master over the link in the frame, returns
// the number of bytes used (at most frame_size).
uint32_t build_frame(dcp405_link_t *link, uint8_t *frame, uint32_t frame_size);

////////////////////////////////////////////////////////////////////////////////
// spi.c

void spi_init(void);
void spi_tick(void);
uint32_t spi_get_transfer_count(void);

////////////////////////////////////////////////////////////////////////////////
// usb.c

void usb_tick(void);
uint32_t usb_get_transfer_count(void);
#ifndef DCP405_SIMULATOR
// CPU cycles spent in the USB interrupt and in building the frames so far
void usb_get_cycles(uint32_t *isr_cycles, uint32_t *build_cycles);
void usb_on_irq_cycles(uint32_t cycles);
#endif

////////////////////////////////////////////////////////////////////////////////
// adc.c

// Size of one sample in the ring of the captured samples: U_mon and I_mon,
// each signed 24-bit little endian
#define ADC_SAMPLE_SIZE (2 * 3)

// sps: the data rate, an ADS131_Sps value
void adc_init(uint32_t sps);
uint32_t adc_get_write_seq(void);
uint32_t adc_get_oldest_seq(void);
bool adc_get_sample(uint32_t seq, int32_t *u_mon, int32_t *i_mon);
// average of the valid ADC values (signed 24-bit full scale), the number of
// the values since the last call and the number of the values captured so far
bool adc_read_mon(float *u_mon, float *i_mon, uint32_t *count, uint32_t *end_seq);
#ifndef DCP405_SIMULATOR
uint32_t adc_get_rate(void);
bool adc_rate_switch_begin(uint32_t sps, uint32_t *seq);
void adc_rate_switch_end(void);
void adc_tick(void);
void adc_drdy_irq(void);
void adc_spi_irq(void);
void adc_get_diag(uint32_t *busy, uint32_t *errors, uint32_t *stalls, uint32_t *isr_cycles);
void adc_get_rate_diag(uint32_t *switches, uint32_t *errors);
#endif

////////////////////////////////////////////////////////////////////////////////
// dac.c

void dac_init(void);
void dac_start(void);
void set_voltage(uint16_t value);
void set_current(uint16_t value);

// dac_output.c

// Period of dac_tick(), the ramps and waveforms are computed in these steps.
#define DAC_TICK_PERIOD_SEC (200.0e-6f)

// Keep the DAC tick (TIM6 interrupt) from reading a half-updated command.
#ifndef DCP405_SIMULATOR
#define DAC_COMMAND_LOCK() HAL_NVIC_DisableIRQ(TIM6_IRQn)
#define DAC_COMMAND_UNLOCK() HAL_NVIC_EnableIRQ(TIM6_IRQn)
#else
#define DAC_COMMAND_LOCK()
#define DAC_COMMAND_UNLOCK()
#endif

void dac_apply_u_command(const BB3P_OutputValue *command);
void dac_apply_i_command(const BB3P_OutputValue *command);
// Advance the ramp/waveform by one tick and return the DAC value the output
// should now have.
uint16_t dac_compute_u_value(void);
uint16_t dac_compute_i_value(void);

////////////////////////////////////////////////////////////////////////////////
// ioexp.c

void ioexp_init(void);
void ioexp_read(void);
void ioexp_update(void);
void ioexp_tick(void);

void SPI3_Init_For_DAC(void);

#endif // DCP405_H
