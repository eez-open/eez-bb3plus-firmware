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

#include "../board.h"
#include "../../afe3/ain.h"
#include "../../readings.h"

////////////////////////////////////////////////////////////////////////////////
// ADS131E04 (same commands and registers as ADS1294 in the old MIO168, see
// adc.cpp in dib-mio168-fw) on SPI3, SPI mode 1 (CPOL 0, CPHA 1). Chip select
// is decoded from CS_A2..A0, ADC is selected with code 0b001 (also the idle
// code, see CS_CODE_NONE).
//
// The ADC converts continuously at AIN_READINGS_PER_SECOND (16 kSPS, 24-bit),
// or at 32 or 64 kSPS (16-bit) while the field sample streams need it
// (hw_adc_rate_switch_begin). The DRDY interrupt (falling edge) reads each
// conversion with a SPI3 DMA transfer into the readings (readings.c), and at
// the end of each window the DIN state. At 16 and 32 kSPS the conversion is
// read with the RDATA command, at 64 kSPS in RDATAC mode (no command, there is
// no time for its decode wait). The reading is done with the SPI3 and DMA
// registers, without HAL. The chip select decoder is shared with SPI4: while a
// transfer runs, the function generator timer interrupt (the same priority as
// DRDY, it can't preempt it) is masked and hw_io_lock() waits for it. While the
// main loop has the IO locked, the conversion is read when it unlocks
// (adc_on_io_unlock), if no newer conversion came meanwhile (and not in RDATAC
// mode), otherwise it is lost (an invalid reading). At 64 kSPS SPI4 takes
// longer than the time between the readings, so DIN is not read
// (adc_is_din_paused) and each SPI4 transfer (e.g. a range change) costs a
// reading or two. A reading that ends after the ADC updated its output
// register for the next conversion is invalid too (is_read_late): the
// interrupt came too late, e.g. the function generator interrupt ran.

extern SPI_HandleTypeDef hspi3;

// CS_A2..A0 code that selects the ADC
#define ADC_CS_CODE 0b001

// SPI3 DMA streams, configured by HAL_DMA_Init (stm32f4xx_hal_msp.c), the
// transfers are started and ended with the registers
#define ADC_DMA_RX DMA1_Stream0
#define ADC_DMA_TX DMA1_Stream5
#define ADC_DMA_RX_IRQn DMA1_Stream0_IRQn
#define ADC_DMA_TX_IRQn DMA1_Stream5_IRQn
#define ADC_DMA_RX_FLAGS (DMA_LIFCR_CTCIF0 | DMA_LIFCR_CHTIF0 | DMA_LIFCR_CTEIF0 | DMA_LIFCR_CDMEIF0 | DMA_LIFCR_CFEIF0)
#define ADC_DMA_TX_FLAGS (DMA_HIFCR_CTCIF5 | DMA_HIFCR_CHTIF5 | DMA_HIFCR_CTEIF5 | DMA_HIFCR_CDMEIF5 | DMA_HIFCR_CFEIF5)

#define SPI_TIMEOUT 10

// ADS131E04 commands
#define CMD_WAKEUP    0x02
#define CMD_RESET     0x06
#define CMD_START     0x08
#define CMD_RDATAC    0x10
#define CMD_SDATAC    0x11
#define CMD_RDATA     0x12
#define CMD_OFFSETCAL 0x1A
#define CMD_RREG      0x20
#define CMD_WREG      0x40

// ADS131E04 registers
#define REG_CONFIG1 0x01
#define REG_CONFIG2 0x02
#define REG_CONFIG3 0x03
#define REG_LOFF    0x04
#define REG_CH1SET  0x05


// RDATA response: 24-bit status (1100 + LOFF_STATP + LOFF_STATN + GPIO) and
// two's complement value for each channel (24-bit, 16-bit at 32 and 64 kSPS),
// MSB first
#define STATUS_SIZE 3
#define MAX_SAMPLE_SIZE 3
#define MAX_DATA_SIZE (STATUS_SIZE + AIN_NUM_CHANNELS * MAX_SAMPLE_SIZE)

// Internal reference (CONFIG3 VREF_4V = 0) 2.4 V, ADC full scale is +-VREF /
// gain. Values are converted to V or A in afe3/ain.c.

// Delay between the bytes of a multi-byte command (tSDECODE = 4 tCLK, 1.96 us
// with 2.048 MHz clock) and before CS goes high after the last byte (tSCCS =
// 4 tCLK), the interrupt uses the shortest one
#define T_DECODE_US 3
#define T_DECODE_ISR_US 2

// SPI3 status polls while one byte is transferred (0.7 us), then it is a
// timeout
#define SPI3_BYTE_POLLS 2000

// tSCCS (4 tCLK) before another device is selected after the last SCLK of the
// ADC (cs_set_code), and the keep out zone of the RDATAC command around DRDY
// (4 tCLK, with the time to send it)
#define T_SCCS_US 2
#define RDATAC_KEEP_OUT_US 3
#define RDATAC_SEND_US 8

////////////////////////////////////////////////////////////////////////////////

// ADC data rates: CONFIG1 DR bits, the size of a channel value in the
// response and whether the conversions are read in RDATAC mode
typedef struct {
    uint32_t rate;
    uint8_t dr;
    uint8_t sample_size;
    bool rdatac;
} rate_def_t;

static const rate_def_t rate_defs[] = {
    { AIN_READINGS_PER_SECOND, 0b010, 3, false },   // 16 kSPS, the fastest with 24-bit samples
    { AIN_MID_READINGS_PER_SECOND, 0b001, 2, false },
    { AIN_MAX_READINGS_PER_SECOND, 0b000, 2, true },
};

// the rate the ADC converts at (changed with the DRDY interrupt masked)
static const rate_def_t *rate_def = &rate_defs[0];
static volatile uint32_t adc_rate = AIN_READINGS_PER_SECOND;

// the response size at the rate
static uint32_t data_size(void) {
    return STATUS_SIZE + AIN_NUM_CHANNELS * rate_def->sample_size;
}

// CONFIG1: DAISY_IN 1, CLK_EN 0, DR. The CLKSEL pin selects the clock (JP1 on
// the AFE board: +3V3, the internal oscillator). CLK_EN 1 would drive the
// oscillator out on the CLK pin, which JP2 ties to GND.
static uint8_t config1_value(const rate_def_t *def) {
    return (uint8_t)(0b11010000 | def->dr);
}

// in RDATAC mode (the RDATAC command was sent): the SDATAC command is needed
// before any other command
static bool rdatac;

// PGA gain of each channel, CHnSET GAIN bits
static uint8_t channel_gain[AIN_NUM_CHANNELS] = { 1, 1, 1, 1 };

// The start of the ADC, in steps with a wait after each one (start_tick): the main
// loop goes on while the ADC starts again, BB3+ waits only 100 ms for a frame.
typedef enum {
    ADC_STATE_OFF,          // no adc_init (the AFE is missing)
    ADC_STATE_POWER_ON,     // the power-on reset
    ADC_STATE_RESET,        // after the RESET command
    ADC_STATE_WAKEUP,       // after the WAKEUP command
    ADC_STATE_CALIBRATION,  // the registers are written, the offset calibration
    ADC_STATE_STARTED,      // the ADC converts, the registers can be written
    ADC_STATE_STOPPED       // a register couldn't be written, adc_tick starts it again
} adc_state_t;

static volatile adc_state_t adc_state;
// a gain or the rate was set since the registers were written, before the ADC is
// started: they are written again
static bool config_changed;
// the registers couldn't be written at the last start
static bool adc_failed;

static bool get_gain_bits(uint8_t gain, uint8_t *bits) {
    switch (gain) {
    case 1: *bits = 0b001; return true;
    case 2: *bits = 0b010; return true;
    case 4: *bits = 0b100; return true;
    case 8: *bits = 0b101; return true;
    case 12: *bits = 0b110; return true;
    }
    return false;
}

// CHnSET: normal input (MUX 000), GAIN bits 6:4
static uint8_t get_chnset(uint8_t channel) {
    uint8_t bits = 0b001;
    get_gain_bits(channel_gain[channel], &bits);
    return (uint8_t)(bits << 4);
}

static bool write_reg(uint8_t reg, uint8_t value);

bool hw_adc_set_gain(uint8_t channel, uint8_t gain) {
    uint8_t bits;
    if (channel >= AIN_NUM_CHANNELS || !get_gain_bits(gain, &bits)) {
        return false;
    }
    if (channel_gain[channel] == gain) {
        return true;
    }
    channel_gain[channel] = gain;
    if (adc_state != ADC_STATE_STARTED) {
        config_changed = true;
    } else if (!write_reg(REG_CH1SET + channel, get_chnset(channel))) {
        // The ADC was reset (it takes no registers then) and adc_tick doesn't
        // know it yet. The gain is written when it starts again, no readings
        // until then.
        adc_state = ADC_STATE_STOPPED;
    }
    return true;
}

////////////////////////////////////////////////////////////////////////////////

// The IO is locked from cs_select to cs_deselect: the function generator
// interrupt changes the chip select code, which would end the ADC command.
static void cs_select(void) {
    hw_io_lock();
    cs_set_code(ADC_CS_CODE);
    delay_us(1);
}

static void cs_deselect(void) {
    delay_us(T_DECODE_US);
    cs_set_code(CS_CODE_NONE);
    delay_us(1);
    hw_io_unlock();
}

static uint8_t spi_transfer_byte(uint8_t tx) {
    uint8_t rx = 0;
    HAL_SPI_TransmitReceive(&hspi3, &tx, &rx, 1, SPI_TIMEOUT);
    return rx;
}

// One byte to SPI3 with the registers (in the interrupt, the transfer of the
// RDATA command), the received byte is dropped. Returns false on timeout.
static void spi3_flush(void);

static bool spi3_send_byte(uint8_t tx) {
    SPI_TypeDef *spi = SPI3;
    spi3_flush();

    *(volatile uint8_t *)&spi->DR = tx;
    for (uint32_t n = 0; !(spi->SR & SPI_SR_RXNE); n++) {
        if (n == SPI3_BYTE_POLLS) {
            return false;
        }
    }
    (void)*(volatile uint8_t *)&spi->DR;
    return true;
}

// The bytes received by SPI3 before (and the overrun flag) would be taken as
// the response.
static void spi3_flush(void) {
    SPI_TypeDef *spi = SPI3;
    spi->CR1 |= SPI_CR1_SPE;
    while (spi->SR & SPI_SR_RXNE) {
        (void)*(volatile uint8_t *)&spi->DR;
    }
    (void)spi->SR;
}

// RDATA response: the status word starts with 1100, then the channels, MSB
// first, 24-bit or 16-bit (to the 24-bit scale, the 16 bits are the top ones
// of the 24-bit value). Returns false if the data is invalid.
static bool parse_data(const uint8_t *rx, uint8_t sample_size, int32_t raw[AIN_NUM_CHANNELS]) {
    if ((rx[0] & 0xF0) != 0xC0) {
        return false;
    }
    for (int i = 0; i < AIN_NUM_CHANNELS; i++) {
        const uint8_t *p = rx + STATUS_SIZE + i * sample_size;
        if (sample_size == 3) {
            raw[i] = ((int32_t)(((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8))) >> 8;
        } else {
            raw[i] = (int32_t)(int16_t)(((uint32_t)p[0] << 8) | p[1]) * 256;
        }
    }
    return true;
}

////////////////////////////////////////////////////////////////////////////////

static void send_command(uint8_t cmd) {
    cs_select();
    spi_transfer_byte(cmd);
    cs_deselect();
}

static uint8_t read_reg(uint8_t reg) {
    cs_select();
    spi_transfer_byte(CMD_RREG | (reg & 0x1F));
    delay_us(T_DECODE_US);
    spi_transfer_byte(0); // read 1 register
    delay_us(T_DECODE_US);
    uint8_t value = spi_transfer_byte(0);
    cs_deselect();
    return value;
}

// Writes register (not in RDATAC mode) and verifies it by reading it back,
// returns false if the register value is still wrong after a few retries.
static bool write_reg_verified(uint8_t reg, uint8_t value) {
    // CONFIG3 bit 0 (RLD_STAT) is read only
    uint8_t mask = reg == REG_CONFIG3 ? 0xFE : 0xFF;

    for (int i = 0; i < 10; i++) {
        cs_select();
        spi_transfer_byte(CMD_WREG | (reg & 0x1F));
        delay_us(T_DECODE_US);
        spi_transfer_byte(0); // write 1 register
        delay_us(T_DECODE_US);
        spi_transfer_byte(value);
        cs_deselect();

        if ((read_reg(reg) & mask) == (value & mask)) {
            return true;
        }
    }

    return false;
}

// Reads the last conversion with the IO already locked (or in the interrupt),
// returns false if the data is invalid, *end_cycles is the cycle counter (DWT)
// at the end of the transfer. Not in RDATAC mode: the conversion can be read
// only right after its DRDY then (before the output register updates), this
// is later.
static bool read_data_unlocked(int32_t raw[AIN_NUM_CHANNELS], uint32_t *end_cycles) {
    if (rdatac) {
        return false;
    }

    static const uint8_t tx[MAX_DATA_SIZE];
    uint8_t rx[MAX_DATA_SIZE];

    cs_set_code(ADC_CS_CODE);
    spi_transfer_byte(CMD_RDATA);
    delay_us(T_DECODE_US);
    HAL_StatusTypeDef status = HAL_SPI_TransmitReceive(&hspi3, (uint8_t *)tx, rx, (uint16_t)data_size(), SPI_TIMEOUT);
    *end_cycles = DWT->CYCCNT;
    delay_us(T_DECODE_US);
    cs_set_code(CS_CODE_NONE);

    return status == HAL_OK && parse_data(rx, rate_def->sample_size, raw);
}

////////////////////////////////////////////////////////////////////////////////
// Reading the conversions

// time without new data after which the ADC is considered stuck (DRDY stays
// high) and is initialized again, also between two tries if it doesn't start
#define DATA_TIMEOUT_MS 1000

static volatile uint32_t read_data_time;

// conversions so far (DRDY falling edges), the reading numbers, and the
// cycle counter (DWT) at the DRDY edge of the last one (count_conversion),
// not known before the first one after the ADC start
static volatile uint32_t conversion_count;
static volatile uint32_t conversion_cycles;
static volatile bool conversion_cycles_known;

// DRDY edges missed (the interrupt waited longer than a conversion) up to
// this many in a row are counted as the lost conversions
#define MAX_MISSED_CONVERSIONS 64

// The DRDY edges are periodic (the ADC clock), the interrupt can only come
// later, e.g. while the function generator interrupt (the same priority)
// runs. The edge of a conversion is the time of its interrupt if it came
// before the edge predicted from the last one, otherwise the predicted one:
// the DRDY grid. An interrupt at most DRDY_ON_TIME_NS after the predicted
// edge is on time. Not known after a register write (e.g. CONFIG1 at a rate
// switch restarts the conversions), it starts again at the next DRDY then.
#define DRDY_ON_TIME_NS 500
static volatile bool drdy_grid_known;

// The period of the DRDY edges (cycles * 256). The ADC clock is its internal
// oscillator (+-0.5 % at 25 C, +-2.5 % over the temperature range): nominal
// at the ADC start, then it follows the interrupts on time in a row
// (1 / DRDY_PERIOD_ADAPT of the difference each time) and the late ones
// (MAX_LATE_DRDY), within 1 / 32 of nominal. A rate switch keeps the clock
// error.
#define DRDY_PERIOD_ADAPT 64
static volatile uint32_t drdy_period_q8;
static uint32_t drdy_min_period_q8;
static uint32_t drdy_max_period_q8;

// The last conversion was counted on time: its interrupt came at most
// DRDY_ON_TIME_NS after the predicted edge, or before it. An interrupt before
// the next edge is its own DRDY then: the one counted was a late interrupt of
// the conversion before, it came after the ADC loaded this conversion
// (tUPDATE before DRDY).
static bool drdy_on_time;

// Late DRDY interrupts in a row, the edges they were for and the least late
// of them: after MAX_LATE_DRDY the grid fell behind (e.g. the ADC clock is
// slower than the period), it moves to the least late one and the period
// gets a quarter of the difference per edge.
#define MAX_LATE_DRDY 16
static uint32_t late_drdy_count;
static uint32_t late_drdy_edges;
static uint32_t late_drdy_min;

// The ADC updates its output register tUPDATE (4 tCLK, 1.96 us) before the
// next DRDY: a reading still running then gets bits of the next conversion
// (is_read_late). With 1 us for the latency of the interrupts the times are
// taken in.
#define T_UPDATE_US 3

// DRDY_ON_TIME_NS, T_UPDATE_US and T_SCCS_US in cycles, set by adc_restart (the
// interrupts don't compute them)
static uint32_t drdy_on_time_cycles;
static uint32_t t_update_cycles;
static uint32_t t_sccs_cycles;

// Diagnostics (adc_get_diag), also read with the debugger (SWD) while the module
// runs: the conversions that were not read and why.
volatile struct {
    uint32_t missed;  // DRDY edge missed, the interrupt came too late
    uint32_t late;    // the reading ended after the output register update
    uint32_t busy;    // the transfer of the previous one was not done
    uint32_t locked;  // the IO was locked (read later if no newer one)
    uint32_t invalid; // invalid data (status word) or the transfer failed
    uint32_t aborts;  // transfers that didn't complete in time
    uint32_t resets;  // the IO and the ADC initialized again (no DRDY)
} adc_diag;

// time after which the transfer that didn't complete is aborted, it takes
// about 15 us
#define TRANSFER_TIMEOUT_MS 10

// the transfer in progress, the reading it is for and its DRDY edge
static volatile bool transfer_busy;
static volatile uint32_t transfer_time;
static uint32_t transfer_seq;
static uint32_t transfer_edge_cycles;
static uint8_t transfer_tx[MAX_DATA_SIZE];
static uint8_t transfer_rx[MAX_DATA_SIZE];

// the cycle counter (DWT) at the end of the last transfer, for tSCCS
// (adc_wait_cs_hold)
static volatile uint32_t transfer_end_cycles;

// the conversion (and the DIN state of the window it ends) not read yet
// because the IO was locked
static volatile bool pending;
static volatile uint32_t pending_seq;
static volatile bool din_pending;
static volatile uint32_t din_pending_window;

// The DMA streams of the readings: the SPI3 data register and the buffers,
// the interrupt at the end of the RX transfer (or on its error). The rest is
// set by HAL_DMA_Init.
static void dma_init(void) {
    ADC_DMA_RX->CR &= ~DMA_SxCR_EN;
    ADC_DMA_TX->CR &= ~DMA_SxCR_EN;
    while ((ADC_DMA_RX->CR | ADC_DMA_TX->CR) & DMA_SxCR_EN) {
    }

    ADC_DMA_RX->PAR = (uint32_t)&SPI3->DR;
    ADC_DMA_RX->M0AR = (uint32_t)transfer_rx;
    ADC_DMA_TX->PAR = (uint32_t)&SPI3->DR;
    ADC_DMA_TX->M0AR = (uint32_t)transfer_tx;

    ADC_DMA_RX->CR = (ADC_DMA_RX->CR & ~(DMA_SxCR_HTIE | DMA_SxCR_DMEIE)) | DMA_SxCR_TCIE | DMA_SxCR_TEIE;
    ADC_DMA_TX->CR &= ~(DMA_SxCR_TCIE | DMA_SxCR_HTIE | DMA_SxCR_TEIE | DMA_SxCR_DMEIE);

    DMA1->LIFCR = ADC_DMA_RX_FLAGS;
    DMA1->HIFCR = ADC_DMA_TX_FLAGS;
}

// data_size() bytes from SPI3 into transfer_rx, in the order of the reference
// manual (RX request before TX).
static void dma_start(void) {
    uint32_t size = data_size();
    DMA1->LIFCR = ADC_DMA_RX_FLAGS;
    DMA1->HIFCR = ADC_DMA_TX_FLAGS;
    ADC_DMA_RX->NDTR = size;
    ADC_DMA_TX->NDTR = size;
    ADC_DMA_RX->CR |= DMA_SxCR_EN;
    SPI3->CR2 |= SPI_CR2_RXDMAEN;
    ADC_DMA_TX->CR |= DMA_SxCR_EN;
    SPI3->CR2 |= SPI_CR2_TXDMAEN;
}

// The streams are disabled by the hardware at the end of the transfer (and
// on error), also here for the aborted transfer.
static void dma_stop(void) {
    SPI3->CR2 &= ~(SPI_CR2_RXDMAEN | SPI_CR2_TXDMAEN);
    ADC_DMA_RX->CR &= ~DMA_SxCR_EN;
    ADC_DMA_TX->CR &= ~DMA_SxCR_EN;
    while ((ADC_DMA_RX->CR | ADC_DMA_TX->CR) & DMA_SxCR_EN) {
    }
    DMA1->LIFCR = ADC_DMA_RX_FLAGS;
    DMA1->HIFCR = ADC_DMA_TX_FLAGS;
}

// The DIN state at the end of the window the reading ends, with the IO free.
static void read_window_din(uint32_t seq) {
    if (!adc_is_din_paused() && readings_is_window_end(seq)) {
        uint8_t din;
        if (din_read_unlocked(&din)) {
            readings_set_din(readings_get_window(seq), din);
        }
    }
}

// The reading of the conversion with the DRDY edge at edge_cycles ended at
// end_cycles, after the ADC updated its output register for the next
// conversion: it can have bits of the next one.
static bool is_read_late(uint32_t edge_cycles, uint32_t end_cycles) {
    return end_cycles - edge_cycles > (drdy_period_q8 >> 8) - t_update_cycles;
}

// The limits of the DRDY period at the rate (within 1 / 32 of nominal),
// returns the nominal period (cycles * 256).
static uint32_t set_drdy_rate(uint32_t rate) {
    uint32_t nominal_q8 = (uint32_t)(((uint64_t)SystemCoreClock << 8) / rate);
    drdy_min_period_q8 = nominal_q8 - nominal_q8 / 32;
    drdy_max_period_q8 = nominal_q8 + nominal_q8 / 32;
    return nominal_q8;
}

// the DRDY period changed by the difference (cycles * 256)
static void adapt_drdy_period(int32_t difference_q8) {
    int32_t period_q8 = (int32_t)drdy_period_q8 + difference_q8;
    if (period_q8 > (int32_t)drdy_max_period_q8) {
        period_q8 = (int32_t)drdy_max_period_q8;
    } else if (period_q8 < (int32_t)drdy_min_period_q8) {
        period_q8 = (int32_t)drdy_min_period_q8;
    }
    drdy_period_q8 = (uint32_t)period_q8;
}

static void transfer_end(bool ok) {
    transfer_end_cycles = DWT->CYCCNT;

    int32_t raw[AIN_NUM_CHANNELS] = { 0 };
    ok = ok && parse_data(transfer_rx, rate_def->sample_size, raw);
    if (!ok) {
        adc_diag.invalid++;
    } else if (is_read_late(transfer_edge_cycles, transfer_end_cycles)) {
        ok = false;
        adc_diag.late++;
    }
    readings_set(transfer_seq, raw, ok);

    // tSCCS before another device is selected, in RDATAC mode (no time to
    // wait here) by cs_set_code (adc_wait_cs_hold)
    if (!rdatac) {
        delay_us(T_DECODE_ISR_US);
    }

    read_window_din(transfer_seq);

    transfer_busy = false;

    // also the conversions lost meanwhile (invalid)
    readings_publish(conversion_count);

    if (!io_is_locked()) {
        NVIC_EnableIRQ(TIM7_IRQn);
    }
}

// Counts the conversion whose DRDY interrupt came at cycles, conversion_cycles
// is its edge (see drdy_grid_known). The DRDY edges missed since the last one
// (the interrupt was blocked for longer than a conversion): the conversions
// are lost, but counted, the reading numbers are the time base of the field
// sample streams. Returns false if the interrupt is for the conversion counted
// last (drdy_on_time).
static bool count_conversion(uint32_t cycles) {
    uint32_t last_cycles = conversion_cycles;
    uint32_t period_q8 = drdy_period_q8;
    uint32_t elapsed = cycles - last_cycles;
    if (!conversion_cycles_known || elapsed >= MAX_MISSED_CONVERSIONS * (period_q8 >> 8)) {
        conversion_cycles_known = true;
        drdy_grid_known = true;
        drdy_on_time = false;
        late_drdy_count = 0;
        late_drdy_edges = 0;
        conversion_cycles = cycles;
        return true;
    }

    // The edges since the last one. On the grid the interrupt comes after
    // its edge: from 2 * on_time before the predicted one on (the grid can be
    // a bit late, e.g. the period a bit long), otherwise (e.g. the first one
    // at a new rate) the time since the last edge is the nearest number of
    // readings.
    uint32_t on_time = drdy_on_time_cycles;
    bool grid_known = drdy_grid_known;
    uint32_t edges;
    if (grid_known) {
        uint32_t window_q8 = (elapsed + 2 * on_time) << 8;
        edges = window_q8 < period_q8 ? 0 : window_q8 < 2 * period_q8 ? 1 : window_q8 / period_q8;
    } else {
        edges = ((elapsed << 8) + period_q8 / 2) / period_q8;
    }
    if (edges == 0) {
        if (grid_known && drdy_on_time) {
            // the DRDY interrupt of the conversion counted last: the grid
            // continues from it
            drdy_on_time = false;
            conversion_cycles = cycles;
            late_drdy_count = 0;
            late_drdy_edges = 0;
            return false;
        }
        // earlier than predicted, e.g. the grid started at a late interrupt
        edges = 1;
    }

    int32_t raw[AIN_NUM_CHANNELS] = { 0 };
    for (uint32_t i = 1; i < edges; i++) {
        readings_set(conversion_count++, raw, false);
    }
    adc_diag.missed += edges - 1;

    uint32_t edge = last_cycles + ((edges * period_q8) >> 8);
    int32_t late = (int32_t)(cycles - edge);
    if (grid_known && late > (int32_t)on_time) {
        // late: the predicted edge
        if (late_drdy_count == 0 || (uint32_t)late < late_drdy_min) {
            late_drdy_min = (uint32_t)late;
        }
        late_drdy_edges += edges;
        if (++late_drdy_count >= MAX_LATE_DRDY) {
            edge += late_drdy_min;
            adapt_drdy_period((int32_t)((late_drdy_min << 8) / (4 * late_drdy_edges)));
            late_drdy_count = 0;
            late_drdy_edges = 0;
        }
        drdy_on_time = false;
        conversion_cycles = edge;
        return true;
    }

    if (grid_known && drdy_on_time && edges == 1 && late >= -(int32_t)on_time && late != 0) {
        // on time in a row: the period follows
        adapt_drdy_period(late * (256 / DRDY_PERIOD_ADAPT));
    }
    // the grid moves only to an interrupt before the predicted edge, a later
    // one can be a bit late (e.g. a little more each time)
    conversion_cycles = !grid_known || late < 0 ? cycles : edge;
    drdy_on_time = grid_known;
    drdy_grid_known = true;
    late_drdy_count = 0;
    late_drdy_edges = 0;
    return true;
}

void adc_on_drdy(void) {
    if (adc_state != ADC_STATE_STARTED) {
        return;
    }
    uint32_t tick = HAL_GetTick();
    read_data_time = tick;

    if (!count_conversion(DWT->CYCCNT)) {
        return;
    }
    uint32_t seq = conversion_count++;

    if (transfer_busy) {
        // the previous transfer isn't done, this conversion is lost
        int32_t raw[AIN_NUM_CHANNELS];
        readings_set(seq, raw, false);
        adc_diag.busy++;
        return;
    }

    if (io_is_locked()) {
        // read when the IO is unlocked, the previous pending one is lost
        int32_t raw[AIN_NUM_CHANNELS];
        readings_set(seq, raw, false);
        adc_diag.locked++;
        readings_publish(seq);
        pending_seq = seq;
        pending = true;
        if (!adc_is_din_paused() && readings_is_window_end(seq)) {
            din_pending_window = readings_get_window(seq);
            din_pending = true;
        }
        return;
    }

    readings_publish(seq);

    transfer_busy = true;
    transfer_time = tick;
    transfer_seq = seq;
    transfer_edge_cycles = conversion_cycles;

    // the function generator interrupt changes the chip select code
    NVIC_DisableIRQ(TIM7_IRQn);
    __DSB();
    __ISB();

    cs_set_code(ADC_CS_CODE);
    if (rdatac) {
        // the conversion is shifted out without a command
        spi3_flush();
    } else {
        if (!spi3_send_byte(CMD_RDATA)) {
            transfer_end(false);
            return;
        }
        delay_us(T_DECODE_ISR_US);
    }
    dma_start();
}

void adc_dma_rx_irq(void) {
    uint32_t isr = DMA1->LISR;
    DMA1->LIFCR = ADC_DMA_RX_FLAGS;
    if (!(isr & (DMA_LISR_TCIF0 | DMA_LISR_TEIF0))) {
        return;
    }
    dma_stop();
    if (transfer_busy) {
        transfer_end((isr & DMA_LISR_TCIF0) && !(isr & DMA_LISR_TEIF0));
    }
}

void adc_wait_transfer(void) {
    // with the IO locked the DRDY interrupt doesn't start a new transfer, the
    // transfer takes about 15 us
    uint32_t start = HAL_GetTick();
    while (transfer_busy && HAL_GetTick() - start < 2) {
    }
}

// Called by hw_io_unlock() with the DRDY interrupt and the function generator
// interrupt masked.
void adc_on_io_unlock(void) {
    if (pending) {
        pending = false;
        // still the last conversion, no DRDY since
        if (conversion_count == pending_seq + 1) {
            int32_t raw[AIN_NUM_CHANNELS];
            uint32_t end_cycles;
            if (read_data_unlocked(raw, &end_cycles)) {
                if (is_read_late(conversion_cycles, end_cycles)) {
                    adc_diag.late++;
                } else {
                    readings_set(pending_seq, raw, true);
                }
            }
        }
        readings_publish(conversion_count);
    }

    if (din_pending) {
        din_pending = false;
        uint8_t din;
        if (din_read_unlocked(&din)) {
            readings_set_din(din_pending_window, din);
        }
    }
}

uint32_t hw_adc_get_conversion_count(void) {
    return conversion_count;
}

float hw_adc_get_conversion_fraction(void) {
    float fraction = (float)(DWT->CYCCNT - conversion_cycles) / (SystemCoreClock / adc_rate);
    // e.g. the DRDY interrupt is pending, the conversion has just ended
    return fraction < 0.999f ? fraction : 0.999f;
}

// The SDATAC command, the other commands can be sent after it.
static void stop_continuous(void) {
    send_command(CMD_SDATAC);
    rdatac = false;
}

// The RDATAC command, not in its keep out zone around DRDY: right after a
// DRDY (the interrupt keeps the time of the last one also while the IO is
// locked), or right away if no DRDY comes now (wait_drdy false: the
// conversions don't run or the filter settles after the CONFIG1 write).
static void start_continuous(bool wait_drdy) {
    if (wait_drdy) {
        uint32_t cycles_per_us = SystemCoreClock / 1000000U;
        uint32_t period = SystemCoreClock / adc_rate;
        uint32_t start = DWT->CYCCNT;
        while (DWT->CYCCNT - start < 4 * period) {
            uint32_t since = DWT->CYCCNT - conversion_cycles;
            if (since >= RDATAC_KEEP_OUT_US * cycles_per_us && since + RDATAC_SEND_US * cycles_per_us < period) {
                break;
            }
        }
    }
    send_command(CMD_RDATAC);
    rdatac = true;
}

// Writes register and verifies it, in RDATAC mode with the SDATAC command
// before and RDATAC after. The whole sequence with the IO locked, the
// conversions meanwhile are lost in RDATAC mode (read_data_unlocked).
static bool write_reg(uint8_t reg, uint8_t value) {
    hw_io_lock();
    bool continuous = rdatac;
    if (continuous) {
        stop_continuous();
    }
    bool ok = write_reg_verified(reg, value);
    drdy_grid_known = false;
    if (continuous) {
        start_continuous(true);
    }
    hw_io_unlock();
    return ok;
}

// The power-on reset of the ADC (tPOR = 2^18 tCLK, 128 ms with 2.048 MHz clock)
#define POWER_ON_TIME_MS 150
// after the RESET and the WAKEUP command
#define COMMAND_TIME_MS 1
// the offset calibration, 77 = 19 * 4 + 1
#define CALIBRATION_TIME_MS 77

static uint32_t state_time;
static uint32_t state_wait_ms;

// the next step of the start comes after wait_ms
static void set_state(adc_state_t state, uint32_t wait_ms) {
    state_time = HAL_GetTick();
    state_wait_ms = wait_ms;
    adc_state = state;
}

// Writes the registers, at the current rate and gains, returns false if they
// couldn't be written.
static bool write_config(void) {
    bool ok = true;
    config_changed = false;

    ok &= write_reg(REG_CONFIG1, config1_value(rate_def));
    ok &= write_reg(REG_CONFIG2, 0b11110010);
    ok &= write_reg(REG_CONFIG3, 0b11000000); // internal 2.4 V reference
    ok &= write_reg(REG_LOFF, 0b00000000);

    for (uint8_t i = 0; i < AIN_NUM_CHANNELS; i++) {
        ok &= write_reg(REG_CH1SET + i, get_chnset(i));
    }

    return ok;
}

static void start_conversions(void) {
    // the conversions are read in RDATAC mode at 64 kSPS, it can be entered
    // before they start
    if (rate_def->rdatac) {
        start_continuous(false);
    }

    // start continuous conversion
    send_command(CMD_START);
    readings_on_adc_start();
    drdy_period_q8 = set_drdy_rate(adc_rate);
    conversion_cycles_known = false;

    read_data_time = HAL_GetTick();
    adc_state = ADC_STATE_STARTED;
}

// The next step of the start, if the wait after the last one is over.
static void start_tick(void) {
    if (HAL_GetTick() - state_time <= state_wait_ms) {
        return;
    }

    switch (adc_state) {
    case ADC_STATE_OFF:
    case ADC_STATE_STARTED:
    case ADC_STATE_STOPPED:
        return;

    case ADC_STATE_POWER_ON:
        send_command(CMD_RESET);
        set_state(ADC_STATE_RESET, COMMAND_TIME_MS);
        return;

    case ADC_STATE_RESET:
        send_command(CMD_WAKEUP);
        set_state(ADC_STATE_WAKEUP, COMMAND_TIME_MS);
        return;

    case ADC_STATE_WAKEUP:
        // stop read data continuous mode (on after the reset), registers can be
        // accessed only in this mode
        send_command(CMD_SDATAC);
        rdatac = false;
        break;

    case ADC_STATE_CALIBRATION:
        if (!config_changed) {
            start_conversions();
            return;
        }
        break;
    }

    adc_failed = !write_config();
    if (adc_failed) {
        // the readings would be at another gain or rate
        read_data_time = HAL_GetTick();
        adc_state = ADC_STATE_STOPPED;
        return;
    }
    send_command(CMD_OFFSETCAL);
    set_state(ADC_STATE_CALIBRATION, CALIBRATION_TIME_MS);
}

static const rate_def_t *find_rate(uint32_t rate) {
    for (uint32_t i = 0; i < sizeof(rate_defs) / sizeof(rate_defs[0]); i++) {
        if (rate_defs[i].rate == rate) {
            return &rate_defs[i];
        }
    }
    return NULL;
}

bool hw_adc_rate_switch_begin(uint32_t rate, uint32_t *reading) {
    const rate_def_t *def = find_rate(rate);
    if (!def || adc_state == ADC_STATE_OFF) {
        return false;
    }

    // no reading starts (the transfer in progress is done by now) and no DRDY
    // is handled until hw_adc_rate_switch_end
    hw_io_lock();
    HAL_NVIC_DisableIRQ(AFE_DRDY_EXTI_IRQn);
    __DSB();
    __ISB();

    // the conversion and the DIN state left for the unlock are not read
    pending = false;
    din_pending = false;

    if (adc_state != ADC_STATE_STARTED) {
        // the ADC starts at the new rate
        config_changed = true;
    } else {
        if (rdatac) {
            stop_continuous();
        }
        drdy_grid_known = false;

        // A new CONFIG1 value resets the digital filter: the next DRDY is at the
        // new rate, after the settling time (74 us at 64 kSPS, 285 us at 16 kSPS).
        if (write_reg_verified(REG_CONFIG1, config1_value(def))) {
            // the same clock error at the new rate
            drdy_period_q8 = (uint32_t)((uint64_t)drdy_period_q8 * rate_def->rate / def->rate);
            set_drdy_rate(def->rate);
            if (def->rdatac) {
                // no DRDY while the filter settles
                start_continuous(false);
            }
        } else {
            // it starts again at the new rate, as in hw_adc_set_gain
            adc_state = ADC_STATE_STOPPED;
        }
    }

    rate_def = def;
    adc_rate = def->rate;

    // The readings below seq are final. The time from the last DRDY at the
    // old rate to the first one at the new rate is lost readings at the new
    // rate (adc_on_drdy), so the time base continues.
    *reading = conversion_count;
    readings_publish(conversion_count);
    return true;
}

void hw_adc_rate_switch_end(void) {
    // the DRDY edges while masked: at the old rate, or the first one at the
    // new rate (then a lost reading, adc_on_drdy counts it)
    __HAL_GPIO_EXTI_CLEAR_IT(AFE_DRDY_Pin);
    HAL_NVIC_EnableIRQ(AFE_DRDY_EXTI_IRQn);
    hw_io_unlock();
}

bool adc_is_started(void) {
    return adc_state == ADC_STATE_STARTED;
}

uint32_t adc_get_rate(void) {
    return adc_rate;
}

void adc_get_diag(hw_diag_t *diag) {
    diag->adc_failed = adc_failed;
    // not locked: these are read at the unlock
    diag->adc_lost = adc_diag.missed + adc_diag.late + adc_diag.busy + adc_diag.invalid + adc_diag.aborts;
    diag->adc_restarts = adc_diag.resets;
}

bb3_sample_format_t hw_adc_get_raw_format(uint32_t rate) {
    for (size_t i = 0; i < sizeof(rate_defs) / sizeof(rate_defs[0]); i++) {
        if (rate_defs[i].rate == rate) {
            return rate_defs[i].sample_size == 2 ? BB3_SAMPLE_FORMAT_INT16 : BB3_SAMPLE_FORMAT_INT24;
        }
    }
    return BB3_SAMPLE_FORMAT_INT24;
}

bool adc_is_din_paused(void) {
    return adc_rate >= AIN_MAX_READINGS_PER_SECOND;
}

void adc_wait_cs_hold(void) {
    while (DWT->CYCCNT - transfer_end_cycles < t_sccs_cycles) {
    }
}

void adc_restart(void) {
    set_state(ADC_STATE_POWER_ON, POWER_ON_TIME_MS);

    uint32_t cycles_per_us = SystemCoreClock / 1000000U;
    drdy_on_time_cycles = DRDY_ON_TIME_NS * cycles_per_us / 1000U;
    t_update_cycles = T_UPDATE_US * cycles_per_us;
    t_sccs_cycles = T_SCCS_US * cycles_per_us;

    dma_init();
}

bool adc_init(void) {
    adc_restart();
    while (adc_state != ADC_STATE_STARTED && adc_state != ADC_STATE_STOPPED) {
        start_tick();
    }
    return adc_is_started();
}

// Milliseconds since the time the interrupt stored. It is read before the
// tick: read after, it could be newer than the tick (the interrupt came in
// between) and the difference would wrap around to a huge value.
static uint32_t ms_since(const volatile uint32_t *time) {
    uint32_t t = *time;
    return HAL_GetTick() - t;
}

// Ends the transfer that didn't complete, e.g. the DMA stopped without an
// error interrupt.
static void abort_transfer(void) {
    // the interrupts that start and end the transfer wait
    HAL_NVIC_DisableIRQ(AFE_DRDY_EXTI_IRQn);
    HAL_NVIC_DisableIRQ(ADC_DMA_RX_IRQn);
    HAL_NVIC_DisableIRQ(ADC_DMA_TX_IRQn);
    __DSB();
    __ISB();

    if (transfer_busy && ms_since(&transfer_time) > TRANSFER_TIMEOUT_MS) {
        dma_stop();
        transfer_end(false);
        adc_diag.aborts++;
    }

    HAL_NVIC_EnableIRQ(ADC_DMA_TX_IRQn);
    HAL_NVIC_EnableIRQ(ADC_DMA_RX_IRQn);
    HAL_NVIC_EnableIRQ(AFE_DRDY_EXTI_IRQn);
}

void adc_tick(void) {
    if (transfer_busy && ms_since(&transfer_time) > TRANSFER_TIMEOUT_MS) {
        abort_transfer();
    }

    if (adc_state != ADC_STATE_STARTED && adc_state != ADC_STATE_STOPPED) {
        start_tick();
    } else if (ms_since(&read_data_time) > DATA_TIMEOUT_MS) {
        // ADC stopped converting (reset by a glitch, lost configuration,
        // ...): reset all the IO devices and initialize them again, the ADC
        // included. Only once per timeout: START command restarts the
        // conversion, so sending it repeatedly would keep DRDY high forever,
        // and the cause (e.g. the AC power was switched on) is over by then.
        adc_diag.resets++;
        board_io_reset();
    }
}
