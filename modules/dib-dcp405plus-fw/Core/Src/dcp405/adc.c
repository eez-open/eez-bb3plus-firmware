#include "dcp405.h"

#include <memory.h>

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// Continuous ADC capture
//
// The ADS131A04 free-runs once WAKEUP is sent (end of ADS131_Init): DRDY
// (ADC_IRQ, PB2/EXTI2) pulses low every time a fresh frame is ready (every
// 7.8 us at 128 kSPS), independently of anything the main loop or the comm
// with the master (spi.c, usb.c) is doing.
//
// The frame is read at register level and the CPU doesn't wait while it is on
// the wire (~6 us, the blocking HAL transfer used before took most of the CPU
// at 128 kSPS and left too little for the main loop): on the DRDY falling
// edge HAL_GPIO_EXTI_Falling_Callback pulls CS low, puts the NULL command
// frame in the SPI2 TX FIFO (adc_frame_words 24-bit SPI frames, one per ADC
// word, 12 of the 16 FIFO bytes) and starts the transfer. The SPI2 end of
// transfer interrupt
// (adc_spi_irq(), called from SPI2_IRQHandler) takes the received frame from
// the RX FIFO, raises CS, parses the frame into adc_ring and bumps
// adc_write_seq. update_measurements() (dcp405.c) only ever reads the latest
// entry out of adc_ring - it never touches SPI2 or waits on DRDY itself.
//
// The HAL SPI2 functions are used only by ADS131_Init(), with the interrupts
// disabled.

// Only the latest entry is read (adc_get_latest), the ring just keeps the
// entry being read from being overwritten by the next capture.
#define ADC_RING_SIZE 16 // power of two - see the % ADC_RING_SIZE wrapping below

// All captured U_mon/I_mon values for adc_get_sample() (the raw field samples
// above 1 kSPS, field_stream.c): signed 24-bit little endian U_mon, followed
// by I_mon (ADC_SAMPLE_SIZE bytes per sample). 1024 samples is 8 ms at 128
// kSPS.
#define ADC_SAMPLE_RING_SIZE 1024 // power of two
_Static_assert((ADC_SAMPLE_RING_SIZE & (ADC_SAMPLE_RING_SIZE - 1)) == 0, "ADC_SAMPLE_RING_SIZE must be a power of 2");

// The oldest samples still in the ring are not read, they could be
// overwritten by the ADC interrupt while being read.
#define ADC_SAMPLE_READ_MARGIN 32

#define ADC_SPI SPI2

// SPI2 flags of a failed transfer (none of them is expected: the RX FIFO holds
// the whole frame and NSS is managed by software)
#define ADC_SPI_ERRORS (SPI_SR_OVR | SPI_SR_UDR | SPI_SR_MODF | SPI_SR_TIFRE)

#define ADC_SPI_ALL_FLAGS (SPI_IFCR_EOTC | SPI_IFCR_TXTFC | SPI_IFCR_UDRC | SPI_IFCR_OVRC | \
    SPI_IFCR_CRCEC | SPI_IFCR_TIFREC | SPI_IFCR_MODFC | SPI_IFCR_SUSPC)

// The capture is restarted if no frame was captured for this long (adc_tick),
// e.g. if the end of transfer interrupt didn't come.
#define ADC_STALL_MS 10

static uint8_t adc_sample_ring[ADC_SAMPLE_RING_SIZE][ADC_SAMPLE_SIZE];

static ADS131_Handle adc = {
    .hspi       = &hspi2,
    .cs_port    = ADC_CS_GPIO_Port,
    .cs_pin     = ADC_CS_Pin,
    .drdy_port  = ADC_IRQ_GPIO_Port,
    .drdy_pin   = ADC_IRQ_Pin,
};

// adc.frame_bytes after ADS131_Init in the 24-bit SPI frames (ADC words, 3
// with 2 channels)
static uint32_t adc_frame_words;

static ADS131_Frame adc_ring[ADC_RING_SIZE];
static uint8_t adc_rx_raw[ADS_FRAME_BYTES];

// Bumped by adc_capture_finish() (interrupt context) only after a frame has
// been fully written into adc_ring, so any code that reads adc_write_seq and
// then adc_ring[(seq - 1) % ADC_RING_SIZE] is guaranteed to see a complete
// frame - no lock needed, both are plain 32-bit/struct accesses on a single
// core.
static volatile uint32_t adc_write_seq;

// a frame transfer is in progress (CS low, SPI2 enabled)
static volatile bool adc_capture_busy;

// Sums of the U_mon and I_mon values captured since the last adc_read_mon(),
// for the measurement of the power channel core (channel.c).
static int64_t adc_mon_sum[2];
static uint32_t adc_mon_count;

// see adc_get_diag()
static volatile uint32_t adc_busy_count;
static volatile uint32_t adc_error_count;
static volatile uint32_t adc_stall_count;
static volatile uint32_t adc_isr_cycles;

static void adc_capture_init(void) {
    memset(adc_ring, 0, sizeof(adc_ring));
    adc_write_seq = 0;
    adc_capture_busy = false;

    adc_frame_words = adc.frame_bytes / ADS_WORD_BYTES;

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
// steps in U and I). 40 ns at 12.5 MHz, the frame (3 x 24 bits, see
// adc_capture_init) takes ~6 us of the 7.8 us at 128 kSPS.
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

void adc_init(void) {
    adc_spi_clock_init();

    // Keep the DRDY (ADC_IRQ) interrupt disabled while ADS131_Init() brings
    // the ADC up: it does its own blocking, polled SPI2 transfers (including
    // its own wait on DRDY), and the WAKEUP command it sends near the end
    // starts the ADC free-running - DRDY edges would start arriving
    // immediately, before adc_capture_init() below has reset the ring buffer
    // for them, and concurrently with ADS131_Init()'s own SPI2 traffic.
    HAL_NVIC_DisableIRQ(ADC_IRQ_EXTI_IRQn);
    __HAL_GPIO_EXTI_CLEAR_IT(ADC_IRQ_Pin);

    if (ADS131_Init(&adc, ADS131_SPS_128000, ADC_NUM_CHANNELS) != HAL_OK) {
        Error_Handler();
    }

    adc_capture_init();

    __HAL_GPIO_EXTI_CLEAR_IT(ADC_IRQ_Pin);
    HAL_NVIC_EnableIRQ(ADC_IRQ_EXTI_IRQn);
}

// Interrupt context, called once the captured frame is parsed into
// adc_ring[adc_write_seq % ADC_RING_SIZE] and before adc_write_seq is bumped.
static void adc_store_sample(void) {
    const ADS131_Frame *frame = &adc_ring[adc_write_seq % ADC_RING_SIZE];
    uint8_t *sample = adc_sample_ring[adc_write_seq % ADC_SAMPLE_RING_SIZE];

    uint8_t *value;

    value = (uint8_t *)(frame->ch + 0);
    *sample++ = value[0];
    *sample++ = value[1];
    *sample++ = value[2];

    value = (uint8_t *)(frame->ch + 1);
    *sample++ = value[0];
    *sample++ = value[1];
    *sample++ = value[2];

    adc_mon_sum[0] += frame->ch[0];
    adc_mon_sum[1] += frame->ch[1];
    adc_mon_count++;

    // sample must be stored before adc_write_seq is bumped
    __DMB();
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
    // one 24-bit SPI frame (ADC word, MSB first) per 32-bit read
    for (uint32_t i = 0; i < adc_frame_words; i++) {
        uint32_t word = ADC_SPI->RXDR;
        adc_rx_raw[ADS_WORD_BYTES * i] = (uint8_t)(word >> 16);
        adc_rx_raw[ADS_WORD_BYTES * i + 1] = (uint8_t)(word >> 8);
        adc_rx_raw[ADS_WORD_BYTES * i + 2] = (uint8_t)word;
    }

    adc_spi_stop();

    ADS131_ParseFrame(&adc, adc_rx_raw, &adc_ring[adc_write_seq % ADC_RING_SIZE]);
    adc_store_sample();
    adc_write_seq++;
}

// DRDY falling edge: starts the transfer of the new frame.
static void adc_capture_start(void) {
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

    // SPI2 drives SCK (idle low) once enabled, before CS goes low
    ADC_SPI->CR2 = adc_frame_words; // TSIZE, can be written only while SPI2 is disabled
    ADC_SPI->CR1 |= SPI_CR1_SPE;

    ADC_CS_GPIO_Port->BRR = ADC_CS_Pin;

    // NULL command frame, one 24-bit SPI frame per 32-bit write
    for (uint32_t i = 0; i < adc_frame_words; i++) {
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

// Main loop: restarts the capture if no frame was captured for ADC_STALL_MS.
// Uses only the sequence number written by the interrupts, the main loop
// itself can be late any time.
void adc_tick(void) {
    static uint32_t last_seq;
    static uint32_t last_change_tick;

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

// Returns the most recently captured frame, if any frame has been captured
// since the caller's last call (tracked via *seq, e.g.
// global_vars.adc_last_seq). adc_write_seq - *seq is how many frames were
// captured in between, for a future version that walks all of them (as long
// as that count doesn't exceed ADC_RING_SIZE) instead of just the latest.
bool adc_get_latest(ADS131_Frame *out, uint32_t *seq) {
    uint32_t writeSeq = adc_write_seq;
    if (writeSeq == *seq) {
        return false;
    }
    *out = adc_ring[(writeSeq - 1) % ADC_RING_SIZE];
    *seq = writeSeq;
    return true;
}

// The oldest sample still kept in the ring.
uint32_t adc_get_oldest_seq(void) {
    return adc_write_seq - (ADC_SAMPLE_RING_SIZE - ADC_SAMPLE_READ_MARGIN);
}

static int32_t get_i24(const uint8_t *p) {
    return (int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 8;
}

// U_mon and I_mon values of the sample seq, false if it is not captured yet
// or not kept any more.
bool adc_get_sample(uint32_t seq, int32_t *u_mon, int32_t *i_mon) {
    uint32_t write_seq = adc_write_seq;

    // see adc_store_sample()
    __DMB();

    if (write_seq - seq - 1 >= ADC_SAMPLE_RING_SIZE - ADC_SAMPLE_READ_MARGIN) {
        return false;
    }

    const uint8_t *sample = adc_sample_ring[seq % ADC_SAMPLE_RING_SIZE];
    *u_mon = get_i24(sample);
    *i_mon = get_i24(sample + 3);
    return true;
}

// Average of the U_mon and I_mon values captured since the last call, their
// number and the number of the values captured so far, returns false if there
// are none.
bool adc_read_mon(float *u_mon, float *i_mon, uint32_t *count, uint32_t *end_seq) {
    // the sums are updated by both capture interrupts (adc_capture_finish)
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    int64_t u_sum = adc_mon_sum[0];
    int64_t i_sum = adc_mon_sum[1];
    uint32_t n = adc_mon_count;
    uint32_t write_seq = adc_write_seq;
    adc_mon_sum[0] = 0;
    adc_mon_sum[1] = 0;
    adc_mon_count = 0;
    __set_PRIMASK(primask);

    if (n == 0) {
        return false;
    }

    *u_mon = (float)u_sum / n;
    *i_mon = (float)i_sum / n;
    *count = n;
    *end_seq = write_seq;
    return true;
}

// Number of frames captured so far (wraps around), used for the ADC sample
// rate measurement.
uint32_t adc_get_write_seq(void) {
    return adc_write_seq;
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

void HAL_GPIO_EXTI_Falling_Callback(uint16_t GPIO_Pin) {
    if (GPIO_Pin == ADC_IRQ_Pin) {
        uint32_t start = DWT->CYCCNT;
        adc_capture_start();
        adc_isr_cycles += DWT->CYCCNT - start;
    }
}
