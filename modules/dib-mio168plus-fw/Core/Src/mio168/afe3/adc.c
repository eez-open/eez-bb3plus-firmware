#include "afe3.h"

////////////////////////////////////////////////////////////////////////////////
// ADS131E04 (same commands and registers as ADS1294 in the old MIO168, see
// adc.cpp in dib-mio168-fw) on SPI3, SPI mode 1 (CPOL 0, CPHA 1). Chip select
// is decoded from CS_A2..A0, ADC is selected with code 0b001 (also the idle
// code, see CS_CODE_NONE).
//
// The ADC converts continuously at AIN_READINGS_PER_SECOND (16 kSPS, 24-bit).
// The DRDY interrupt (falling edge) reads each conversion with the RDATA
// command and a SPI3 DMA transfer into the readings (readings.c), and at the
// end of each window the DIN state. The reading is done with the SPI3 and DMA
// registers, without HAL: it is 16000 times per second. The chip select
// decoder is shared with SPI4: while a transfer runs, the function generator
// timer interrupt (the same priority as DRDY, it can't preempt it) is masked
// and io_lock() waits for it. While the main loop has the IO locked, the
// conversion is read when it unlocks (adc_on_io_unlock), if no newer
// conversion came meanwhile, otherwise it is lost (an invalid reading).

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

// ADS1294 commands
#define CMD_WAKEUP    0x02
#define CMD_RESET     0x06
#define CMD_START     0x08
#define CMD_STOP      0x0A
#define CMD_SDATAC    0x11
#define CMD_RDATA     0x12
#define CMD_OFFSETCAL 0x1A
#define CMD_RREG      0x20
#define CMD_WREG      0x40

// ADS1294 registers
#define REG_CONFIG1 0x01
#define REG_CONFIG2 0x02
#define REG_CONFIG3 0x03
#define REG_LOFF    0x04
#define REG_CH1SET  0x05

#define NUM_CHANNELS 4

// RDATA response: 24-bit status (1100 + LOFF_STATP + LOFF_STATN + GPIO) and
// 24-bit two's complement value for each channel, MSB first
#define STATUS_SIZE 3
#define SAMPLE_SIZE 3
#define DATA_SIZE (STATUS_SIZE + NUM_CHANNELS * SAMPLE_SIZE)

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

////////////////////////////////////////////////////////////////////////////////

// CONFIG1: DAISY_IN 1, CLK_EN 1 (internal oscillator), DR 010 - 16 kSPS
// (AIN_READINGS_PER_SECOND, the last data rate with 24-bit samples)
#define CONFIG1_VALUE 0b11110010

// PGA gain of each channel, CHnSET GAIN bits
static uint8_t channel_gain[NUM_CHANNELS] = { 1, 1, 1, 1 };

// registers can be written after the power-on reset, adc_start()
static volatile bool adc_started;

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

bool adc_set_gain(uint8_t channel, uint8_t gain) {
    uint8_t bits;
    if (channel >= NUM_CHANNELS || !get_gain_bits(gain, &bits)) {
        return false;
    }
    if (channel_gain[channel] == gain) {
        return true;
    }
    channel_gain[channel] = gain;
    return !adc_started || write_reg(REG_CH1SET + channel, get_chnset(channel));
}

////////////////////////////////////////////////////////////////////////////////

// The IO is locked from cs_select to cs_deselect: the function generator
// interrupt changes the chip select code, which would end the ADC command.
static void cs_select(void) {
    io_lock();
    cs_set_code(ADC_CS_CODE);
    delay_us(1);
}

static void cs_deselect(void) {
    delay_us(T_DECODE_US);
    cs_set_code(CS_CODE_NONE);
    delay_us(1);
    io_unlock();
}

static uint8_t spi_transfer_byte(uint8_t tx) {
    uint8_t rx = 0;
    HAL_SPI_TransmitReceive(&hspi3, &tx, &rx, 1, SPI_TIMEOUT);
    return rx;
}

// One byte to SPI3 with the registers (in the interrupt, the transfer of the
// RDATA command), the received byte is dropped. Returns false on timeout.
static bool spi3_send_byte(uint8_t tx) {
    SPI_TypeDef *spi = SPI3;
    spi->CR1 |= SPI_CR1_SPE;
    // the byte left from before (and the overrun flag) would be taken as the
    // response
    while (spi->SR & SPI_SR_RXNE) {
        (void)*(volatile uint8_t *)&spi->DR;
    }
    (void)spi->SR;

    *(volatile uint8_t *)&spi->DR = tx;
    for (uint32_t n = 0; !(spi->SR & SPI_SR_RXNE); n++) {
        if (n == SPI3_BYTE_POLLS) {
            return false;
        }
    }
    (void)*(volatile uint8_t *)&spi->DR;
    return true;
}

// RDATA response: the status word starts with 1100, then the channels, 24-bit
// MSB first. Returns false if the data is invalid.
static bool parse_data(const uint8_t *rx, int32_t raw[NUM_CHANNELS]) {
    if ((rx[0] & 0xF0) != 0xC0) {
        return false;
    }
    for (int i = 0; i < NUM_CHANNELS; i++) {
        const uint8_t *p = rx + STATUS_SIZE + i * SAMPLE_SIZE;
        raw[i] = ((int32_t)(((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8))) >> 8;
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

// Writes register and verifies it by reading it back, returns false if the
// register value is still wrong after a few retries.
static bool write_reg(uint8_t reg, uint8_t value) {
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
// returns false if the data is invalid.
static bool read_data_unlocked(int32_t raw[NUM_CHANNELS]) {
    static const uint8_t tx[DATA_SIZE];
    uint8_t rx[DATA_SIZE];

    cs_set_code(ADC_CS_CODE);
    spi_transfer_byte(CMD_RDATA);
    delay_us(T_DECODE_US);
    HAL_StatusTypeDef status = HAL_SPI_TransmitReceive(&hspi3, (uint8_t *)tx, rx, DATA_SIZE, SPI_TIMEOUT);
    delay_us(T_DECODE_US);
    cs_set_code(CS_CODE_NONE);

    return status == HAL_OK && parse_data(rx, raw);
}

////////////////////////////////////////////////////////////////////////////////
// Reading the conversions

// time without new data after which the ADC is considered stuck (DRDY stays
// high) and is initialized again
#define DATA_TIMEOUT_MS 1000

static volatile uint32_t read_data_time;

// conversions so far (DRDY falling edges), the reading numbers, and the
// cycle counter (DWT) at the last one, not known before the first one after
// the ADC start
static volatile uint32_t conversion_count;
static volatile uint32_t conversion_cycles;
static volatile bool conversion_cycles_known;

// DRDY edges missed (the interrupt waited longer than a conversion) up to
// this many in a row are counted as the lost conversions
#define MAX_MISSED_CONVERSIONS 64

// Diagnostics, read with the debugger (SWD) while the module runs: the
// conversions that were not read and why.
volatile struct {
    uint32_t missed;  // DRDY edge missed, the interrupt came too late
    uint32_t busy;    // the transfer of the previous one was not done
    uint32_t locked;  // the IO was locked (read later if no newer one)
    uint32_t invalid; // invalid data (status word) or the transfer failed
    uint32_t aborts;  // transfers that didn't complete in time
    uint32_t resets;  // the IO and the ADC initialized again (no DRDY)
} adc_diag;

// time after which the transfer that didn't complete is aborted, it takes
// about 15 us
#define TRANSFER_TIMEOUT_MS 10

// the transfer in progress and the reading it is for
static volatile bool transfer_busy;
static volatile uint32_t transfer_time;
static uint32_t transfer_seq;
static uint8_t transfer_tx[DATA_SIZE];
static uint8_t transfer_rx[DATA_SIZE];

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

// DATA_SIZE bytes from SPI3 into transfer_rx, in the order of the reference
// manual (RX request before TX).
static void dma_start(void) {
    DMA1->LIFCR = ADC_DMA_RX_FLAGS;
    DMA1->HIFCR = ADC_DMA_TX_FLAGS;
    ADC_DMA_RX->NDTR = DATA_SIZE;
    ADC_DMA_TX->NDTR = DATA_SIZE;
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
    if ((seq + 1) % AIN_WINDOW_READINGS == 0) {
        uint8_t din;
        if (read_din_unlocked(&din)) {
            readings_set_din(seq / AIN_WINDOW_READINGS, din);
        }
    }
}

static void transfer_end(bool ok) {
    int32_t raw[NUM_CHANNELS] = { 0 };
    ok = ok && parse_data(transfer_rx, raw);
    readings_set(transfer_seq, raw, ok);
    if (!ok) {
        adc_diag.invalid++;
    }

    // tSCCS before another device is selected
    delay_us(T_DECODE_ISR_US);

    read_window_din(transfer_seq);

    transfer_busy = false;

    // also the conversions lost meanwhile (invalid)
    readings_publish(conversion_count);

    if (!io_is_locked()) {
        NVIC_EnableIRQ(TIM7_IRQn);
    }
}

void adc_on_drdy(void) {
    if (!adc_started) {
        return;
    }
    read_data_time = HAL_GetTick();

    // The DRDY edges missed since the last one (the interrupt was blocked
    // for longer than a conversion): the conversions are lost, but counted,
    // the reading numbers are the time base of the field sample streams.
    uint32_t cycles = DWT->CYCCNT;
    uint32_t period = SystemCoreClock / AIN_READINGS_PER_SECOND;
    uint32_t elapsed = cycles - conversion_cycles;
    conversion_cycles = cycles;
    if (conversion_cycles_known && elapsed > period + period / 2 && elapsed < MAX_MISSED_CONVERSIONS * period) {
        uint32_t missed = (elapsed + period / 2) / period - 1;
        int32_t raw[NUM_CHANNELS] = { 0 };
        for (uint32_t i = 0; i < missed; i++) {
            readings_set(conversion_count++, raw, false);
        }
        adc_diag.missed += missed;
    }
    conversion_cycles_known = true;

    uint32_t seq = conversion_count++;

    if (transfer_busy) {
        // the previous transfer isn't done, this conversion is lost
        int32_t raw[NUM_CHANNELS];
        readings_set(seq, raw, false);
        adc_diag.busy++;
        return;
    }

    if (io_is_locked()) {
        // read when the IO is unlocked, the previous pending one is lost
        int32_t raw[NUM_CHANNELS];
        readings_set(seq, raw, false);
        adc_diag.locked++;
        readings_publish(seq);
        pending_seq = seq;
        pending = true;
        if ((seq + 1) % AIN_WINDOW_READINGS == 0) {
            din_pending_window = seq / AIN_WINDOW_READINGS;
            din_pending = true;
        }
        return;
    }

    readings_publish(seq);

    transfer_busy = true;
    transfer_time = HAL_GetTick();
    transfer_seq = seq;

    // the function generator interrupt changes the chip select code
    NVIC_DisableIRQ(TIM7_IRQn);
    __DSB();
    __ISB();

    cs_set_code(ADC_CS_CODE);
    if (!spi3_send_byte(CMD_RDATA)) {
        transfer_end(false);
        return;
    }
    delay_us(T_DECODE_ISR_US);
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

// Called by io_unlock() with the DRDY interrupt and the function generator
// interrupt masked.
void adc_on_io_unlock(void) {
    if (pending) {
        pending = false;
        // still the last conversion, no DRDY since
        if (conversion_count == pending_seq + 1) {
            int32_t raw[NUM_CHANNELS];
            if (read_data_unlocked(raw)) {
                readings_set(pending_seq, raw, true);
            }
        }
        readings_publish(conversion_count);
    }

    if (din_pending) {
        din_pending = false;
        uint8_t din;
        if (read_din_unlocked(&din)) {
            readings_set_din(din_pending_window, din);
        }
    }
}

uint32_t adc_get_conversion_count(void) {
    return conversion_count;
}

float adc_get_conversion_fraction(void) {
    float fraction = (float)(DWT->CYCCNT - conversion_cycles) / (SystemCoreClock / AIN_READINGS_PER_SECOND);
    // e.g. the DRDY interrupt is pending, the conversion has just ended
    return fraction < 0.999f ? fraction : 0.999f;
}

// Resets and configures the ADC and starts the continuous conversion, returns
// false if the registers couldn't be written.
static bool adc_start(void) {
    bool ok = true;

    send_command(CMD_RESET);
    HAL_Delay(1);
    send_command(CMD_WAKEUP);
    HAL_Delay(1);
    // stop read data continuous mode, registers can be accessed only in this
    // mode
    send_command(CMD_SDATAC);

    ok &= write_reg(REG_CONFIG1, CONFIG1_VALUE);
    ok &= write_reg(REG_CONFIG2, 0b11110010);
    ok &= write_reg(REG_CONFIG3, 0b11000000); // internal 2.4 V reference
    ok &= write_reg(REG_LOFF, 0b00000000);

    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        ok &= write_reg(REG_CH1SET + i, get_chnset(i));
    }

    send_command(CMD_OFFSETCAL);
    HAL_Delay(77); // 77 = 19 * 4 + 1

    // start continuous conversion
    send_command(CMD_START);
    readings_on_adc_start();
    conversion_cycles_known = false;

    read_data_time = HAL_GetTick();
    adc_started = true;

    return ok;
}

bool adc_init(void) {
    adc_started = false;

    dma_init();

    // wait for the ADC power-on reset (tPOR = 2^18 tCLK, 128 ms with 2.048 MHz
    // clock), the main initialization before this is much shorter
    uint32_t start_time = HAL_GetTick();
    while ((HAL_GetTick() - start_time) < 150) {
    }

    return adc_start();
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

    if (adc_started && ms_since(&read_data_time) > DATA_TIMEOUT_MS) {
        // ADC stopped converting (reset by a glitch, lost configuration,
        // ...): reset all the IO devices and initialize them again, the ADC
        // included. Only once per timeout: START command restarts the
        // conversion, so sending it repeatedly would keep DRDY high forever.
        adc_diag.resets++;
        mio168_io_reset();
    }
}
