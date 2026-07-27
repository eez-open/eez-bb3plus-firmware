#include "afe3.h"

////////////////////////////////////////////////////////////////////////////////
// ADS131E04 (same commands and registers as ADS1294 in the old MIO168, see
// adc.cpp in dib-mio168-fw) on SPI3, SPI mode 1 (CPOL 0, CPHA 1). Chip select
// is decoded from CS_A2..A0, ADC is selected with code 0b001 (also the idle
// code, see CS_CODE_NONE).
//
// Simple implementation: ADC converts continuously, adc_tick() polls DRDY and
// if new data is ready reads it with RDATA command (blocking, no DMA) and
// passes it to ain_on_samples() (afe3/ain.c).

extern SPI_HandleTypeDef hspi3;

// CS_A2..A0 code that selects the ADC
#define ADC_CS_CODE 0b001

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
// 4 tCLK)
#define T_DECODE_US 3

////////////////////////////////////////////////////////////////////////////////

static int32_t ain_raw[NUM_CHANNELS];

// PGA gain of each channel, CHnSET GAIN bits
static uint8_t channel_gain[NUM_CHANNELS] = { 1, 1, 1, 1 };

// registers can be written after the power-on reset, adc_start()
static bool adc_started;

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

// Reads the last conversion result, returns false if the data is invalid.
static bool read_data(void) {
    static const uint8_t tx[DATA_SIZE];
    uint8_t rx[DATA_SIZE];

    cs_select();
    spi_transfer_byte(CMD_RDATA);
    delay_us(T_DECODE_US);
    HAL_StatusTypeDef status = HAL_SPI_TransmitReceive(&hspi3, (uint8_t *)tx, rx, DATA_SIZE, SPI_TIMEOUT);
    cs_deselect();

    // status word starts with 1100
    if (status != HAL_OK || (rx[0] & 0xF0) != 0xC0) {
        return false;
    }

    for (int i = 0; i < NUM_CHANNELS; i++) {
        const uint8_t *p = rx + STATUS_SIZE + i * SAMPLE_SIZE;
        ain_raw[i] = ((int32_t)(((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8))) >> 8;
    }

    return true;
}

////////////////////////////////////////////////////////////////////////////////

// time without new data after which the ADC is considered stuck (DRDY stays
// high) and is initialized again, data period is 1 ms
#define DATA_TIMEOUT_MS 1000

static uint32_t read_data_time;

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

    ok &= write_reg(REG_CONFIG1, 0b11110110); // 1 kSPS (AIN_SAMPLE_RATE)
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

    read_data_time = HAL_GetTick();
    adc_started = true;

    return ok;
}

bool adc_init(void) {
    adc_started = false;

    // wait for the ADC power-on reset (tPOR = 2^18 tCLK, 128 ms with 2.048 MHz
    // clock), the main initialization before this is much shorter
    uint32_t start_time = HAL_GetTick();
    while ((HAL_GetTick() - start_time) < 150) {
    }

    return adc_start();
}

void adc_tick(void) {
    // DRDY is low while new data is ready
    if (HAL_GPIO_ReadPin(AFE_DRDY_GPIO_Port, AFE_DRDY_Pin) != GPIO_PIN_RESET || !read_data()) {
        if (HAL_GetTick() - read_data_time > DATA_TIMEOUT_MS) {
            // ADC stopped converting (reset by a glitch, lost configuration,
            // ...): reset all the IO devices and initialize them again, the
            // ADC included. Only once per timeout: START command restarts the
            // conversion, so sending it repeatedly would keep DRDY high
            // forever.
            mio168_io_reset();
        }
        return;
    }

    read_data_time = HAL_GetTick();

    ain_on_samples(ain_raw);
}
