#ifndef DCP405_H
#define DCP405_H

// The main header of the DCP405+ firmware. The other files get the module
// runtime (bb3-module.h) and its options through this header.
//
// DCP405_SIMULATOR: built as a dynamic library for the BB3+ simulator, without
// the STM32 HAL: src/ without src/hw/, which src/simulator/module.c replaces.
#ifndef DCP405_SIMULATOR
#include "main.h"
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef DCP405_SIMULATOR
#include "hw/ADS131A04/ADS131A04.h"
#endif

// sampled fields u.mon and i.mon (streams.c)
#define DCP405_NUM_STREAMS 2
// DCP405+ has one module channel (the power channel)
#define DCP405_NUM_CHANNELS 1
#define CHANNEL_POWER 0

// module runtime and generated module fields
#include <bb3-module.h>
#include "module_fields.h"

////////////////////////////////////////////////////////////////////////////////
// Configuration

// timeout for the blocking SPI3 transfers (IOEXP and DAC)
#define SPI_TIMEOUT 10

////////////////////////////////////////////////////////////////////////////////
// HAL handles (main.c)

#ifndef DCP405_SIMULATOR
extern SPI_HandleTypeDef hspi1;
extern SPI_HandleTypeDef hspi2;
extern SPI_HandleTypeDef hspi3;

extern I2C_HandleTypeDef hi2c1;

extern TIM_HandleTypeDef htim6;
#endif

////////////////////////////////////////////////////////////////////////////////
// Links with BB3+: SPI1 (spi.c) and USB CDC (usb.c). The wire format is in
// "Links" ("SPI", "USB CDC") and "Frames" in docs/module_protocol.md. The
// runtime builds and handles the frames (protocol.c), spi.c and usb.c only
// move them.

// SPI frame size. The CRC-8 byte after the frame is appended and checked by
// the SPI1 hardware CRC unit (polynomial 0x107, all zero init, see
// MX_SPI1_Init), so the DMA transfer length is FRAME_SIZE.
#define FRAME_SIZE 1024

////////////////////////////////////////////////////////////////////////////////
// IOEXP PCAL9722 pins

// output port 0
#define OUTPUT_AUX_ISET_SW   (1 << 0)
#define OUTPUT_AUX_USET_SW   (1 << 1)
#define OUTPUT_CC_LED_OUT    (1 << 2)
#define OUTPUT_CV_LED_OUT    (1 << 3)
#define OUTPUT_SET_DP        (1 << 4)
#define OUTPUT_RSENSE        (1 << 5)
#define OUTPUT_CURR_HI       (1 << 6)
#define OUTPUT_CURR_LO       (1 << 7)

// output port 1
#define OUTPUT_OE_TRIG       (1 << 0)
#define OUTPUT_TEMP_CS       (1 << 1)
#define OUTPUT_OE_LED_RED    (1 << 2)
#define OUTPUT_OE_LED_GREEN  (1 << 3)
#define OUTPUT_DUTY_100      (1 << 4)
#define OUTPUT_PREG_OE       (1 << 5)
#define OUTPUT_RESERVED_1    (1 << 6)
#define OUTPUT_OVP_EN        (1 << 7)

// input port 2
#define INPUT_RSENSE_ERR     (1 << 0)
#define INPUT_PWRGOOD        (1 << 1)
#define INPUT_CC_ACTIVE      (1 << 2)
#define INPUT_CV_ACTIVE      (1 << 3)
#define INPUT_OVP_FAULT      (1 << 4)
#define INPUT_RESERVED_1     (1 << 5)

////////////////////////////////////////////////////////////////////////////////
// The state shared by the files (defined in dcp405.c)

typedef struct {
    // the codes the DACs output (dac.c, the simulator)
    uint16_t u_dac;
    uint16_t i_dac;

    // measured ADC readings per second, for DIAG:INFO:ADC? (the runtime
    // measures the rate for BB3+ by itself)
    uint32_t measured_reading_rate;

    // CPU load in the last second (permille of the CPU cycles) and the ADC
    // capture counters, see update_measurements(), DIAG:INFO:CPU? and ADC? (not
    // measured in the simulator)
    struct {
        uint16_t adc_isr;
        uint16_t usb_isr;
        uint16_t usb_build;
        uint32_t loops_per_second;
        uint32_t usb_frames_per_second;
        uint32_t adc_busy;
        uint32_t adc_errors;
        uint32_t adc_stalls;
    } diag;
} dcp405_global_vars_t;

extern dcp405_global_vars_t global_vars;

////////////////////////////////////////////////////////////////////////////////
// dcp405.c, called from main.c

void dcp405_init(void);
void dcp405_tick(void);

////////////////////////////////////////////////////////////////////////////////
// hw.c, besides the hw_... functions of channel.h

// From the main loop, after ioexp_tick: the LEDs.
void hw_tick(void);

////////////////////////////////////////////////////////////////////////////////
// protocol.c

// Comm protocol with BB3+ (bb3-module.h): the frames received over a link go
// to bb3_link_on_frame_received, the frames to send are built by bb3_link_build_frame.
// Call before the links are used. Returns false if the runtime refused its
// configuration (bb3_init).
bool protocol_init(void);

////////////////////////////////////////////////////////////////////////////////
// spi.c

void spi_init(void);
void spi_tick(void);

////////////////////////////////////////////////////////////////////////////////
// usb.c

void usb_init(void);
void usb_tick(void);
// the frames sent over USB so far, for DIAG:INFO:CPU?
uint32_t usb_get_frame_count(void);
#ifndef DCP405_SIMULATOR
// CPU cycles spent in the USB interrupt and in building the frames so far
void usb_get_cycles(uint32_t *isr_cycles, uint32_t *build_cycles);
void usb_on_irq_cycles(uint32_t cycles);
#endif

////////////////////////////////////////////////////////////////////////////////
// adc.c

// Size of one reading in the ring of the captured readings: U_mon and I_mon,
// each signed 24-bit little endian
#define ADC_READING_SIZE (2 * 3)

// sps: the data rate, an ADS131_Sps value
void adc_init(uint32_t sps);
uint32_t adc_get_readings_taken(void);
uint32_t adc_get_oldest_reading(void);
bool adc_get_reading(uint32_t seq, int32_t *u_mon, int32_t *i_mon);
// average of the valid ADC values (signed 24-bit full scale) since the last
// call
bool adc_read_mon(float *u_mon, float *i_mon);
#ifndef DCP405_SIMULATOR
// the position of the DIB_SYNC pulse in the readings, called from its
// interrupt (hw_mon_sync_position)
uint32_t adc_get_sync_position(float *fraction);
uint32_t adc_get_rate(void);
bool adc_rate_switch_begin(uint32_t sps, uint32_t *reading);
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

// The DAC values the outputs should have in this tick, then the ramps and the
// waveforms advance by one tick. What the DACs output is set with the hw_...
// functions in channel.h.
void dac_compute_values(uint16_t *u_dac, uint16_t *i_dac);
// The DAC value of the resource (CH_RESOURCE_...) in this tick, nothing
// advances
uint16_t dac_get_value(uint8_t resource);

////////////////////////////////////////////////////////////////////////////////
// ioexp.c

void ioexp_init(void);
// From the main loop: reads the inputs, writes the outputs again after a
// failed write.
void ioexp_tick(void);
// the IOEXP answered at init: its configuration read back as written
bool ioexp_is_ok(void);
// IOEXP=OK|NOT_FOUND CONF=<read back> IN=<input port> OUT=<output ports>
// (DIAGnostic:INFOrmation:REGS?)
void ioexp_diag_line(char *buffer, size_t size);
// Output port 0 or 1: the bits in mask get the values in bits, the port is
// written if it changed.
void ioexp_set_outputs(uint8_t port, uint8_t mask, uint8_t bits);
// input port 2, as read by the last ioexp_tick
uint8_t ioexp_get_inputs(void);
// OVP_FAULT (latched) was low at a read of the input port since the last call
bool ioexp_take_ovp_fault(void);

////////////////////////////////////////////////////////////////////////////////
// spi3.c: SPI3 is shared by the IOEXP and the DAC, each sets it up for itself
// before a transfer.

void spi3_select_ioexp(void);
void spi3_select_temp_sensor(void);
void spi3_select_dac(void);

#endif // DCP405_H
