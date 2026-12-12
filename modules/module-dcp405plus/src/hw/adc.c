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

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// Continuous ADC capture
//
// The ADS131A04 free-runs once WAKEUP is sent (end of ADS131_Init): DRDY
// (ADC_IRQ, PB2/EXTI2) pulses low every time a fresh frame is ready (every
// 1 ms at the default 1 kSPS, 7.8 us at 128 kSPS), independently of anything
// the main loop or the links with BB3+ (spi.c, usb.c) are doing.
//
// The data rate follows the field reading streams (adc_rate_switch_begin, the
// lower the rate the better the resolution): the time from the last frame at
// the old rate to the first one at the new rate counts as lost frames at the
// new rate (adc_resync), so the frame numbers stay the time base of the
// streams. The lost frames and the ones from the settling digital filter are
// invalid (adc_get_reading, not in adc_read_mon).
//
// The frame is read at register level and the CPU doesn't wait while it is on
// the wire (~6 us, the blocking HAL transfer used before took most of the CPU
// at 128 kSPS and left too little for the main loop): on the DRDY falling
// edge adc_drdy_irq() (called from EXTI2_IRQHandler) pulls CS low, puts the
// NULL command frame in the SPI2 TX FIFO (ADC_FRAME_WORDS 24-bit SPI frames,
// one per ADC word, 12 of the 16 FIFO bytes) and starts the transfer. The
// SPI2 end of transfer interrupt (adc_spi_irq(), called from SPI2_IRQHandler)
// raises CS, takes U_mon and I_mon from the RX FIFO into adc_reading_ring and
// bumps adc_write_seq. The main loop never touches SPI2 or waits on DRDY.
//
// At 128 kSPS the two interrupts and the ~6 us on the wire must fit in the
// 7.8 us of a frame: if the end of transfer interrupt still runs at the next
// DRDY, the next frame starts later, more so with each frame, until a
// conversion is lost (ADC_BUSY, or lost silently while CS is low). So both
// interrupts do as little as possible.
//
// The HAL SPI2 functions are used only by the driver (ADS131_Init,
// ADS131_SetSps), with the capture interrupts disabled.
//
// The ADC is on the isolated side, which has power only while the module has
// AC power (analog.c): adc_power_up brings it up whenever the power comes.
// Without power adc_tick stores invalid readings at the data rate, as for the
// lost frames of a rate change.

// All captured U_mon/I_mon values for adc_get_reading() (the raw readings of
// the field reading streams, streams.c): signed 24-bit little endian U_mon,
// followed by I_mon (ADC_READING_SIZE bytes per reading). 1024 readings is 1 s
// at 1 kSPS, 8 ms at 128 kSPS.
#define ADC_READING_RING_SIZE 1024 // power of two
_Static_assert((ADC_READING_RING_SIZE & (ADC_READING_RING_SIZE - 1)) == 0, "ADC_READING_RING_SIZE must be a power of 2");

// U_mon of an invalid reading in the ring (lost or not settled frame), the ADC
// gives it only at the negative full scale, such a value is stored as the
// next one
#define ADC_INVALID_VALUE (-(1 << 23))

// The oldest readings still in the ring are not read, they could be
// overwritten by the ADC interrupt while being read.
#define ADC_READING_READ_MARGIN 32

#define ADC_SPI SPI2

// The 24-bit SPI frames (ADC words) of a capture: only the status word, U_mon
// and I_mon of the 6 words, the rest doesn't fit in the FIFOs and would take
// too long at 128 kSPS. CS high resets the frame, the ADC only flags it
// (F_FRAME in STAT_S, the status word isn't used).
#define ADC_FRAME_WORDS 3

// SPI2 flags of a failed transfer (none of them is expected: the RX FIFO holds
// the whole frame and NSS is managed by software)
#define ADC_SPI_ERRORS (SPI_SR_OVR | SPI_SR_UDR | SPI_SR_MODF | SPI_SR_TIFRE)

#define ADC_SPI_ALL_FLAGS (SPI_IFCR_EOTC | SPI_IFCR_TXTFC | SPI_IFCR_UDRC | SPI_IFCR_OVRC | \
    SPI_IFCR_CRCEC | SPI_IFCR_TIFREC | SPI_IFCR_MODFC | SPI_IFCR_SUSPC)

// The capture is restarted if no frame was captured for this long (adc_tick),
// e.g. if the end of transfer interrupt didn't come.
#define ADC_STALL_MS 10

static uint8_t adc_reading_ring[ADC_READING_RING_SIZE][ADC_READING_SIZE];

static ADS131_Handle adc = {
    .hspi       = &hspi2,
    .cs_port    = ADC_CS_GPIO_Port,
    .cs_pin     = ADC_CS_Pin,
};

// Bumped by adc_capture_finish() (interrupt context) only after a reading has
// been fully written into adc_reading_ring, so any code that reads
// adc_write_seq and then a reading below it sees a complete one (see
// adc_get_reading).
static volatile uint32_t adc_write_seq;

// a frame transfer is in progress (CS low, SPI2 enabled)
static volatile bool adc_capture_busy;

// the data rate (ADS131_Sps value)
static uint32_t adc_rate;

// the device has power and captures (adc_power_up, adc_power_down)
static bool adc_powered;

// DWT->CYCCNT at the DRDY of the frame on the wire (or the last one)
static uint32_t adc_frame_cycles;

// After WAKEUP: adc_settle_left frames from the settling digital filter (the
// only thing the end of transfer interrupt checks for all this), the first
// one after a rate change is placed by the time since the DRDY of the last
// frame before (adc_resync_cycles).
static volatile uint32_t adc_settle_left;
static volatile bool adc_resync_pending;
static uint32_t adc_resync_cycles;
_Static_assert(ADS131_SETTLE_FRAMES > 0, "adc_resync is done in the settling frames");

// Sums of the valid U_mon and I_mon values captured since the last
// adc_read_mon(), for the measurement of the power channel core (channel.c).
static int64_t adc_mon_sum[2];
static uint32_t adc_mon_count;

// see adc_get_diag() and adc_get_rate_diag()
static volatile uint32_t adc_busy_count;
static volatile uint32_t adc_error_count;
static volatile uint32_t adc_stall_count;
static volatile uint32_t adc_isr_cycles;
static uint32_t adc_rate_switch_count;
static uint32_t adc_rate_error_count;

static void adc_capture_reset(void) {
    adc_write_seq = 0;
    adc_settle_left = ADS131_SETTLE_FRAMES;
    adc_resync_pending = false;
}

// After ADS131_Init() or ADS131_SetSps(): the capture with the 24-bit SPI
// frames.
static void adc_capture_setup(void) {
    adc_capture_busy = false;

    // 24-bit SPI frames (ADS131_Init used 8-bit ones): at 12.5 MHz (the
    // kernel clock / 2, see adc_spi_clock_init) each SPI frame costs a few
    // more SCLK periods than its bits and each TXDR/RXDR access is slower, 9
    // byte frames made the transfer close to the 7.8 us between conversions
    // (DRDY while still on the wire, conversions lost)
    MODIFY_REG(ADC_SPI->CFG1, SPI_CFG1_DSIZE, SPI_DATASIZE_24BIT);

    // the HAL transfers of ADS131_Init leave SPI2 disabled and its interrupts
    // disabled (SPI_CloseTransfer)
    ADC_SPI->IER = 0;
    ADC_SPI->IFCR = ADC_SPI_ALL_FLAGS;
    HAL_NVIC_ClearPendingIRQ(SPI2_IRQn);
}

// SPI2 clock: 25 MHz HSE (PER_CK) / 2 = 12.5 MHz, set here (not in CubeMX,
// where SPI2 is PLL2P / 4 = 18 MHz). SCLK goes to the ADC and DOUT comes back
// through the isolator (ISO6762F, ~11 ns each way) and the ADC drives DOUT up
// to 15 ns after the SCLK rising edge, all within the half SCLK period until
// the MCU samples DOUT on the falling edge: 27.8 ns at 18 MHz was too short,
// slow 1 -> 0 transitions were sometimes read as 1 (single bit errors, +2^n
// steps in U and I). 40 ns at 12.5 MHz, the frame (ADC_FRAME_WORDS x 24 bits)
// takes ~6 us of the 7.8 us at 128 kSPS.
static void adc_spi_clock_init(void) {
    RCC_PeriphCLKInitTypeDef clk = { 0 };
    clk.PeriphClockSelection = RCC_PERIPHCLK_CKPER | RCC_PERIPHCLK_SPI2;
    clk.CkperClockSelection = RCC_CLKPSOURCE_HSE;
    clk.Spi2ClockSelection = RCC_SPI2CLKSOURCE_CLKP;
    if (HAL_RCCEx_PeriphCLKConfig(&clk) != HAL_OK) {
        Error_Handler();
    }

    // the handle is initialized: only the configuration registers are
    // written (SPI2 disabled)
    hspi2.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_2;
    if (HAL_SPI_Init(&hspi2) != HAL_OK) {
        Error_Handler();
    }
}

static inline void put_i24(uint8_t *p, int32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
}

static void adc_store_invalid_reading(uint32_t seq) {
    uint8_t *reading = adc_reading_ring[seq % ADC_READING_RING_SIZE];
    put_i24(reading, ADC_INVALID_VALUE);
    put_i24(reading + 3, 0);
}

// The frames at the new rate that would have come from the last frame before
// the rate change (adc_resync_cycles) to the frame of the DRDY at
// frame_cycles, without that frame.
static uint32_t adc_frames_lost(uint32_t frame_cycles) {
    uint32_t elapsed = frame_cycles - adc_resync_cycles;
    uint32_t frames = (uint32_t)(((uint64_t)elapsed * adc_rate + SystemCoreClock / 2) / SystemCoreClock);
    return frames > 0 ? frames - 1 : 0;
}

// The first frame after a rate change: the frames at the new rate that would
// have come since the last frame before the change are lost (invalid).
static void adc_resync(void) {
    adc_resync_pending = false;

    uint32_t lost = adc_frames_lost(adc_frame_cycles);

    // only the ones still in the ring
    uint32_t n = lost < ADC_READING_RING_SIZE ? lost : ADC_READING_RING_SIZE;
    for (uint32_t i = lost - n; i < lost; i++) {
        adc_store_invalid_reading(adc_write_seq + i);
    }

    __DMB();
    adc_write_seq += lost;
}

// A frame while the digital filter settles (adc_settle_left), kept out of
// the way of the other frames: invalid, the first one after a rate change
// placed by adc_resync. Returns the number of the frame.
static uint32_t __attribute__((noinline)) adc_settling_frame(void) {
    if (adc_resync_pending) {
        adc_resync();
    }
    adc_settle_left--;
    uint32_t seq = adc_write_seq;
    adc_store_invalid_reading(seq);
    return seq;
}

// Ends the transfer in progress: SPI2 disabled, CS high. The RX FIFO is
// emptied if the transfer was not complete (error, adc_tick), so the next
// frame starts at its first byte.
static void adc_spi_stop(void) {
    ADC_SPI->IER = 0;
    for (uint32_t i = 0; i < 16 && (ADC_SPI->SR & SPI_SR_RXP); i++) {
        (void)ADC_SPI->RXDR;
    }
    ADC_SPI->IFCR = ADC_SPI_ALL_FLAGS;
    ADC_SPI->CR1 &= ~SPI_CR1_SPE;
    ADC_CS_GPIO_Port->BSRR = ADC_CS_Pin;
    adc_capture_busy = false;
}

// The transfer is complete (SPI2 EOT), the whole frame is in the RX FIFO.
static void adc_capture_finish(void) {
    // the frame is over for the ADC
    ADC_CS_GPIO_Port->BSRR = ADC_CS_Pin;

    // the status word, U_mon and I_mon, one 24-bit SPI frame (ADC word) per
    // 32-bit read
    (void)ADC_SPI->RXDR;
    uint32_t u_word = ADC_SPI->RXDR;
    uint32_t i_word = ADC_SPI->RXDR;

    // nothing else in the RX FIFO (ADC_FRAME_WORDS)
    adc_spi_stop();

    uint32_t seq;
    if (adc_settle_left) {
        seq = adc_settling_frame();
    } else {
        seq = adc_write_seq;

        // signed 24-bit
        int32_t u_mon = (int32_t)(u_word << 8) >> 8;
        int32_t i_mon = (int32_t)(i_word << 8) >> 8;

        uint8_t *reading = adc_reading_ring[seq % ADC_READING_RING_SIZE];
        put_i24(reading, u_mon != ADC_INVALID_VALUE ? u_mon : u_mon + 1);
        put_i24(reading + 3, i_mon);

        adc_mon_sum[0] += u_mon;
        adc_mon_sum[1] += i_mon;
        adc_mon_count++;
    }

    // the reading must be stored before adc_write_seq is bumped
    __DMB();
    adc_write_seq = seq + 1;
}

// DRDY falling edge (at DWT->CYCCNT cycles): starts the transfer of the new
// frame.
static void adc_capture_start(uint32_t cycles) {
    if (adc_capture_busy) {
        if (!(ADC_SPI->SR & SPI_SR_EOT)) {
            // the previous frame is still on the wire, this one is lost
            adc_busy_count++;
            return;
        }
        // The end of transfer interrupt of the previous frame is pending:
        // both interrupts have the same priority and EXTI2 is served first.
        // The pending SPI2 interrupt then finds no EOT (adc_spi_irq).
        adc_capture_finish();
    }

    adc_capture_busy = true;
    adc_frame_cycles = cycles;

    // SPI2 drives SCK (idle low) once enabled, before CS goes low
    ADC_SPI->CR2 = ADC_FRAME_WORDS; // TSIZE, can be written only while SPI2 is disabled
    ADC_SPI->CR1 |= SPI_CR1_SPE;

    ADC_CS_GPIO_Port->BRR = ADC_CS_Pin;

    // NULL command frame, one 24-bit SPI frame per 32-bit write
    for (uint32_t i = 0; i < ADC_FRAME_WORDS; i++) {
        ADC_SPI->TXDR = 0;
    }

    ADC_SPI->IER = SPI_IER_EOTIE | SPI_IER_OVRIE | SPI_IER_UDRIE | SPI_IER_MODFIE | SPI_IER_TIFREIE;
    ADC_SPI->CR1 |= SPI_CR1_CSTART;
}

// SPI2 interrupt (SPI2_IRQHandler, instead of HAL_SPI_IRQHandler).
void adc_spi_irq(void) {
    uint32_t start = DWT->CYCCNT;

    uint32_t sr = ADC_SPI->SR;
    if (adc_capture_busy) {
        if (sr & ADC_SPI_ERRORS) {
            adc_spi_stop();
            adc_error_count++;
        } else if (sr & SPI_SR_EOT) {
            adc_capture_finish();
        }
    } else {
        // not expected, the interrupts are enabled only during a transfer
        ADC_SPI->IER = 0;
        ADC_SPI->IFCR = ADC_SPI_ALL_FLAGS;
    }

    adc_isr_cycles += DWT->CYCCNT - start;
}

// Without power, the capture is stopped: the device isn't touched and
// adc_tick counts the frames by the time (adc_count_frames_without_power).
static void adc_capture_stop(void) {
    HAL_NVIC_DisableIRQ(ADC_IRQ_EXTI_IRQn);
    HAL_NVIC_DisableIRQ(SPI2_IRQn);
    __DSB();
    __ISB();

    if (adc_capture_busy) {
        adc_spi_stop();
    }
    __HAL_GPIO_EXTI_CLEAR_IT(ADC_IRQ_Pin);
    HAL_NVIC_ClearPendingIRQ(ADC_IRQ_EXTI_IRQn);
    HAL_NVIC_ClearPendingIRQ(SPI2_IRQn);
}

void adc_init(uint32_t sps) {
    adc_spi_clock_init();

    adc_capture_stop();

    adc_rate = sps;
    adc_capture_reset();
    adc_frame_cycles = DWT->CYCCNT;
}

// The ADC has power (analog.c): it is brought up at adc_rate and the capture
// starts. The DRDY (ADC_IRQ) interrupt stays disabled while ADS131_Init()
// brings the ADC up: it does its own blocking, polled SPI2 transfers
// (including its own wait on DRDY), and the WAKEUP command it sends near the
// end starts the ADC free-running. A device that kept its power (PWRGOOD was
// low only for a while) doesn't answer the init after a power-up: it is reset
// first then. The first frame is placed by the time since the last frame
// (adc_resync), the frames counted without power included.
bool adc_power_up(void) {
    adc_capture_stop();

    // the HAL transfers of the driver are in 8-bit SPI frames
    MODIFY_REG(ADC_SPI->CFG1, SPI_CFG1_DSIZE, SPI_DATASIZE_8BIT);

    bool ok = ADS131_Init(&adc, (ADS131_Sps)adc_rate) == HAL_OK ||
        (ADS131_Reset(&adc) == HAL_OK && ADS131_Init(&adc, (ADS131_Sps)adc_rate) == HAL_OK);
    if (!ok) {
        return false;
    }

    adc_capture_setup();

    adc_resync_cycles = adc_frame_cycles;
    adc_resync_pending = true;
    adc_settle_left = ADS131_SETTLE_FRAMES;
    adc_powered = true;

    __HAL_GPIO_EXTI_CLEAR_IT(ADC_IRQ_Pin);
    HAL_NVIC_ClearPendingIRQ(ADC_IRQ_EXTI_IRQn);
    HAL_NVIC_EnableIRQ(SPI2_IRQn);
    HAL_NVIC_EnableIRQ(ADC_IRQ_EXTI_IRQn);
    return true;
}

// The ADC lost its power (analog.c): the frame on the wire is dropped (an
// invalid reading), the next ones are counted by the time from its DRDY.
void adc_power_down(void) {
    bool dropped = adc_capture_busy;
    adc_capture_stop();
    if (dropped) {
        if (adc_resync_pending) {
            adc_resync();
        }
        adc_store_invalid_reading(adc_write_seq);
        __DMB();
        adc_write_seq++;
    }
    adc_powered = false;
    adc_resync_pending = false;
    adc_settle_left = 0;
}

// Without power: the frames that the ADC would have made since the last one
// are stored as invalid readings, so the reading numbers stay the time base
// of the streams. Called often (adc_tick), the DWT cycle counter wraps after
// 17 s.
static void adc_count_frames_without_power(void) {
    uint32_t elapsed = DWT->CYCCNT - adc_frame_cycles;
    uint32_t frames = (uint32_t)((uint64_t)elapsed * adc_rate / SystemCoreClock);
    if (frames == 0) {
        return;
    }

    // only the ones the ring can hold
    uint32_t n = frames < ADC_READING_RING_SIZE ? frames : ADC_READING_RING_SIZE;
    for (uint32_t i = frames - n; i < frames; i++) {
        adc_store_invalid_reading(adc_write_seq + i);
    }

    // the DIB_SYNC interrupt reads both (adc_get_sync_position)
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    __DMB();
    adc_write_seq += frames;
    adc_frame_cycles += (uint32_t)((uint64_t)frames * SystemCoreClock / adc_rate);
    __set_PRIMASK(primask);
}

// Main loop: restarts the capture if no frame was captured for ADC_STALL_MS.
// Uses only the sequence number written by the interrupts, the main loop
// itself can be late any time. Without power it counts the frames.
void adc_tick(void) {
    static uint32_t last_seq;
    static uint32_t last_change_tick;

    if (!adc_powered) {
        adc_count_frames_without_power();
        return;
    }

    uint32_t seq = adc_write_seq;
    uint32_t tick = HAL_GetTick();
    if (seq != last_seq) {
        last_seq = seq;
        last_change_tick = tick;
        return;
    }
    if (tick - last_change_tick < ADC_STALL_MS) {
        return;
    }
    last_change_tick = tick;

    HAL_NVIC_DisableIRQ(ADC_IRQ_EXTI_IRQn);
    HAL_NVIC_DisableIRQ(SPI2_IRQn);
    if (adc_capture_busy) {
        adc_spi_stop();
    }
    __HAL_GPIO_EXTI_CLEAR_IT(ADC_IRQ_Pin);
    HAL_NVIC_ClearPendingIRQ(SPI2_IRQn);
    HAL_NVIC_EnableIRQ(SPI2_IRQn);
    HAL_NVIC_EnableIRQ(ADC_IRQ_EXTI_IRQn);

    adc_stall_count++;
}

// The oldest reading still kept in the ring.
uint32_t adc_get_oldest_reading(void) {
    return adc_write_seq - (ADC_READING_RING_SIZE - ADC_READING_READ_MARGIN);
}

static int32_t get_i24(const uint8_t *p) {
    return (int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 8;
}

// U_mon and I_mon values of the reading seq, false if it is not captured yet
// or not kept any more.
bool adc_get_reading(uint32_t seq, int32_t *u_mon, int32_t *i_mon) {
    uint32_t write_seq = adc_write_seq;

    // see adc_capture_finish()
    __DMB();

    if (write_seq - seq - 1 >= ADC_READING_RING_SIZE - ADC_READING_READ_MARGIN) {
        return false;
    }

    const uint8_t *reading = adc_reading_ring[seq % ADC_READING_RING_SIZE];
    *u_mon = get_i24(reading);
    *i_mon = get_i24(reading + 3);
    return *u_mon != ADC_INVALID_VALUE;
}

// Average of the valid U_mon and I_mon values captured since the last call,
// returns false if there are no valid values.
bool adc_read_mon(float *u_mon, float *i_mon) {
    // the sums are updated by both capture interrupts (adc_capture_finish)
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    int64_t u_sum = adc_mon_sum[0];
    int64_t i_sum = adc_mon_sum[1];
    uint32_t n = adc_mon_count;
    adc_mon_sum[0] = 0;
    adc_mon_sum[1] = 0;
    adc_mon_count = 0;
    __set_PRIMASK(primask);

    if (n == 0) {
        return false;
    }

    *u_mon = (float)u_sum / n;
    *i_mon = (float)i_sum / n;
    return true;
}

// Number of frames captured so far (wraps around), used for the ADC reading
// rate measurement.
uint32_t adc_get_readings_taken(void) {
    return adc_write_seq;
}

// The DIB_SYNC interrupt (hw_mon_sync_position): the number of the conversion
// in progress (the number its frame gets) and the part of it done since the
// DRDY at its start. The capture interrupts have the same priority, neither
// runs meanwhile.
uint32_t adc_get_sync_position(float *fraction) {
    uint32_t now = DWT->CYCCNT;
    uint32_t reading = adc_write_seq;

    if (adc_capture_busy) {
        // the frame of the last DRDY is on the wire, it gets the number
        // adc_write_seq, after a rate change the lost frames come first (see
        // adc_resync)
        reading += 1 + (adc_resync_pending ? adc_frames_lost(adc_frame_cycles) : 0);
    } else if (adc_resync_pending) {
        // no frame at the new rate yet: the conversions at the new rate count
        // from the last frame before the change, as adc_resync counts them
        uint64_t done = (uint64_t)(now - adc_resync_cycles) * adc_rate;
        *fraction = (float)(done % SystemCoreClock) / SystemCoreClock;
        return reading + (uint32_t)(done / SystemCoreClock);
    }

    float done = (float)(now - adc_frame_cycles) * adc_rate / SystemCoreClock;
    // e.g. the DRDY interrupt is pending, the conversion has just ended
    *fraction = done < 0.999f ? done : 0.999f;
    return reading;
}

// Counters since the start: DRDY while the previous frame was still on the
// wire (frame lost), SPI2 errors, capture restarts (adc_tick) and the CPU
// cycles spent in the capture interrupts.
void adc_get_diag(uint32_t *busy, uint32_t *errors, uint32_t *stalls, uint32_t *isr_cycles) {
    *busy = adc_busy_count;
    *errors = adc_error_count;
    *stalls = adc_stall_count;
    *isr_cycles = adc_isr_cycles;
}

uint32_t adc_get_rate(void) {
    return adc_rate;
}

// The rate changes since the start and the ones the device didn't confirm
// (then it was initialized again).
void adc_get_rate_diag(uint32_t *switches, uint32_t *errors) {
    *switches = adc_rate_switch_count;
    *errors = adc_rate_error_count;
}

// Main loop. The capture stops (after the frame on the wire), *reading is the
// number of the frames captured so far (all at the old rate), the ADC is
// switched to the new rate (an ADS131_Sps value) and its frames are captured
// from adc_rate_switch_end() on. If the device doesn't confirm the new rate
// it is reset and initialized at the new rate. If that fails too, the result
// is false: the capture runs again (adc_rate_switch_end is called here) and
// the rate is the old one as far as the module knows, the caller doesn't call
// adc_rate_switch_end. Without power only the rate changes, adc_power_up
// brings the device up at it.
bool adc_rate_switch_begin(uint32_t sps, uint32_t *reading) {
    if (!adc_powered) {
        adc_count_frames_without_power();
        *reading = adc_write_seq;
        adc_rate = sps;
        adc_rate_switch_count++;
        return true;
    }

    HAL_NVIC_DisableIRQ(ADC_IRQ_EXTI_IRQn);
    HAL_NVIC_DisableIRQ(SPI2_IRQn);
    __DSB();
    __ISB();

    if (adc_capture_busy) {
        // a few us
        uint32_t start = DWT->CYCCNT;
        while (!(ADC_SPI->SR & (SPI_SR_EOT | ADC_SPI_ERRORS)) && DWT->CYCCNT - start < SystemCoreClock / 1000U) {
        }
        if ((ADC_SPI->SR & (SPI_SR_EOT | ADC_SPI_ERRORS)) == SPI_SR_EOT) {
            adc_capture_finish();
        } else {
            adc_spi_stop();
            adc_error_count++;
        }
    }
    HAL_NVIC_ClearPendingIRQ(SPI2_IRQn);

    *reading = adc_write_seq;

    // the HAL transfers of the driver are in 8-bit SPI frames
    MODIFY_REG(ADC_SPI->CFG1, SPI_CFG1_DSIZE, SPI_DATASIZE_8BIT);

    bool ok = ADS131_SetSps(&adc, (ADS131_Sps)sps) == HAL_OK;
    if (!ok) {
        adc_rate_error_count++;
        ok = ADS131_Reset(&adc) == HAL_OK && ADS131_Init(&adc, (ADS131_Sps)sps) == HAL_OK;
    }
    if (ok) {
        adc_rate = sps;
        adc_rate_switch_count++;
    }

    adc_capture_setup();

    // the conversions stopped (or the frames were not read) since the last
    // frame
    adc_resync_cycles = adc_frame_cycles;
    adc_resync_pending = true;
    adc_settle_left = ADS131_SETTLE_FRAMES;

    if (!ok) {
        adc_rate_switch_end();
    }
    return ok;
}

void adc_rate_switch_end(void) {
    if (!adc_powered) {
        return;
    }

    // the DRDY edges while the capture was stopped are not read
    __HAL_GPIO_EXTI_CLEAR_IT(ADC_IRQ_Pin);
    HAL_NVIC_ClearPendingIRQ(ADC_IRQ_EXTI_IRQn);
    HAL_NVIC_EnableIRQ(SPI2_IRQn);
    HAL_NVIC_EnableIRQ(ADC_IRQ_EXTI_IRQn);
}

// EXTI2 interrupt (EXTI2_IRQHandler, instead of HAL_GPIO_EXTI_IRQHandler): the
// DRDY falling edge (the only edge of ADC_IRQ_Pin that interrupts).
void adc_drdy_irq(void) {
    uint32_t start = DWT->CYCCNT;
    __HAL_GPIO_EXTI_CLEAR_FALLING_IT(ADC_IRQ_Pin);
    adc_capture_start(start);
    adc_isr_cycles += DWT->CYCCNT - start;
}
