#include <math.h>

#include "afe3.h"

////////////////////////////////////////////////////////////////////////////////
// ADS1294 (as in the old MIO168, see adc.cpp in dib-mio168-fw) on SPI3, SPI
// mode 1 (CPOL 0, CPHA 1). Chip select is decoded from CS_A2..A0, ADC is
// selected with code 0b010.
//
// Simple implementation: ADC converts continuously, adc_tick() polls DRDY and
// if new data is ready reads it with RDATA command (blocking, no DMA).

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

// Internal reference (CONFIG3 VREF_4V = 0) and PGA gain (CHnSET = 0x10)
#define VREF 2.4f
#define PGA_GAIN 1.0f

// Delay between the bytes of a multi-byte command (tSDECODE = 4 tCLK, 1.96 us
// with 2.048 MHz clock) and before CS goes high after the last byte (tSCCS =
// 4 tCLK)
#define T_DECODE_US 3

////////////////////////////////////////////////////////////////////////////////

float ain1_value;
float ain2_value;
float ain3_value;
float ain4_value;

static int32_t ain_raw[NUM_CHANNELS];

////////////////////////////////////////////////////////////////////////////////
// Moving average of the last size ADC values of each channel

typedef struct {
    int32_t values[ADC_MOVING_AVERAGE_MAX_SIZE];
    int64_t sum;
    uint32_t size;  // window size
    uint32_t count; // number of values in the window, at most size
    uint32_t index; // where the next value goes
} moving_average_t;

static moving_average_t ain_average[NUM_CHANNELS];

static void moving_average_reset(moving_average_t *average) {
    average->sum = 0;
    average->count = 0;
    average->index = 0;
}

// Adds the value and returns the average of the values in the window.
static int32_t moving_average_add(moving_average_t *average, int32_t value) {
    if (average->count == average->size) {
        // window full, the oldest value drops out
        average->sum -= average->values[average->index];
    } else {
        average->count++;
    }

    average->values[average->index] = value;
    average->sum += value;
    if (++average->index == average->size) {
        average->index = 0;
    }

    return (int32_t)(average->sum / (int64_t)average->count);
}

bool adc_set_average_size(uint8_t channel, uint32_t size) {
    if (channel >= NUM_CHANNELS || size < 1 || size > ADC_MOVING_AVERAGE_MAX_SIZE) {
        return false;
    }
    ain_average[channel].size = size;
    moving_average_reset(&ain_average[channel]);
    return true;
}

uint32_t adc_get_average_size(uint8_t channel) {
    return channel < NUM_CHANNELS ? ain_average[channel].size : 0;
}

////////////////////////////////////////////////////////////////////////////////
// Ranges, see the table at the top. Full scale of each range is assumed to be
// mapped by AFE to the ADC full scale (+-VREF / PGA_GAIN), values are not
// calibrated.

typedef struct {
    float full_scale;
    uint8_t ioexp_outputs;
    uint8_t relay_outputs;
} range_t;

typedef struct {
    // IOEXP and relay driver outputs used by this channel
    uint8_t ioexp_mask;
    uint8_t relay_mask;
    // switch the new range on before the old one off (current channels, so
    // the current path is never interrupted)
    bool make_before_break;
    uint8_t num_ranges;
    range_t ranges[3];
} channel_ranges_t;

/*
AIN1
    +-50V  USEL#1=0
    +-450V USEL#1=1

AIN2
    +-1A   ISEL5#2=0, ISEL#2=1
    +-5A   ISEL5#2=1, ISEL#2=0

AIN3
    +-2.4V USEL1#3=1, USEL20#3=0, USEL100#3=0
    +-48V  USEL1#3=0, USEL20#3=1, USEL100#3=0
    +-240V USEL1#3=0, USEL20#3=0, USEL100#3=1

AIN4
    +-24mA ISEL5#4=0, ISEL#4=1, ISEL_LOW#4=1, ISEL_MID#4=0
    +-1A   ISEL5#4=0, ISEL#4=1, ISEL_LOW#4=0, ISEL_MID#4=1
    +-5A   ISEL5#4=1, ISEL#4=0, ISEL_LOW#4=1, ISEL_MID#4=0
*/

static const channel_ranges_t channel_ranges[NUM_CHANNELS] = {
    // AIN1
    {
        AFE3_IOEXP_USEL_1,
        0,
        false,
        2,
        {
            { 66.655f, 0,                 0 },
            { 580.94f, AFE3_IOEXP_USEL_1, 0 },
        }
    },
    // AIN2
    {
        0,
        AFE3_RELAY_ISEL5_2 | AFE3_RELAY_ISEL_2,
        true,
        2,
        {
            { 1.4634f, 0, AFE3_RELAY_ISEL_2 },
            { 13.303f, 0, AFE3_RELAY_ISEL5_2 }, // todo use ADC gain 2, and 13.303 * 2
        }
    },
    // AIN3
    {
        AFE3_IOEXP_USEL1_3 | AFE3_IOEXP_USEL20_3 | AFE3_IOEXP_USEL100_3,
        0,
        false,
        3,
        {
            { 2.4f,   AFE3_IOEXP_USEL1_3,   0 },
            { 48.0f,  AFE3_IOEXP_USEL20_3,  0 },
            { 240.0f, AFE3_IOEXP_USEL100_3, 0 },
        }
    },
    // AIN4
    {
        AFE3_IOEXP_ISEL_LOW_4 | AFE3_IOEXP_ISEL_MID_4,
        AFE3_RELAY_ISEL5_4 | AFE3_RELAY_ISEL_4,
        true,
        3,
        {
            { 0.07272f, AFE3_IOEXP_ISEL_LOW_4, AFE3_RELAY_ISEL_4 },
            { 12.0f,    AFE3_IOEXP_ISEL_MID_4, AFE3_RELAY_ISEL_4 },
            { 240.0f,   AFE3_IOEXP_ISEL_MID_4, AFE3_RELAY_ISEL5_4 },
        }
    },
};

// time for the relays to switch when changing the range of the current
// channel (make before break)
#define RELAY_SWITCH_TIME_MS 10

// selected range of each channel, RANGE_NOT_SET until adc_set_range() is
// called (all AFE outputs are off after the init)
#define RANGE_NOT_SET 0xFF
static uint8_t channel_range[NUM_CHANNELS] = { RANGE_NOT_SET, RANGE_NOT_SET, RANGE_NOT_SET, RANGE_NOT_SET };

static bool set_afe_outputs(uint8_t ioexp_outputs, uint8_t relay_outputs) {
    bool ok = true;
    if (ioexp_outputs != afe3_ioexp_get_outputs()) {
        ok &= afe3_ioexp_set_outputs(ioexp_outputs);
    }
    if (relay_outputs != afe3_relay_get_outputs()) {
        ok &= afe3_relay_set_outputs(relay_outputs);
    }
    return ok;
}

bool adc_set_range(uint8_t channel, uint8_t range) {
    if (channel >= NUM_CHANNELS || range >= channel_ranges[channel].num_ranges) {
        return false;
    }

    const channel_ranges_t *ranges = &channel_ranges[channel];
    const range_t *new_range = &ranges->ranges[range];

    // outputs of the other channels are not changed
    uint8_t ioexp_outputs = (afe3_ioexp_get_outputs() & ~ranges->ioexp_mask) | new_range->ioexp_outputs;
    uint8_t relay_outputs = (afe3_relay_get_outputs() & ~ranges->relay_mask) | new_range->relay_outputs;

    if (ranges->make_before_break && channel_range[channel] != RANGE_NOT_SET) {
        // both the old and the new range on, then the old one off
        if (!set_afe_outputs(afe3_ioexp_get_outputs() | new_range->ioexp_outputs, afe3_relay_get_outputs() | new_range->relay_outputs)) {
            return false;
        }
        HAL_Delay(RELAY_SWITCH_TIME_MS);
    }

    if (!set_afe_outputs(ioexp_outputs, relay_outputs)) {
        return false;
    }

    channel_range[channel] = range;

    // values measured in the old range are not valid anymore
    moving_average_reset(&ain_average[channel]);
    return true;
}

uint8_t adc_get_range(uint8_t channel) {
    return channel < NUM_CHANNELS ? channel_range[channel] : RANGE_NOT_SET;
}

uint8_t adc_get_num_ranges(uint8_t channel) {
    return channel < NUM_CHANNELS ? channel_ranges[channel].num_ranges : 0;
}

////////////////////////////////////////////////////////////////////////////////

static void cs_select(void) {
    cs_set_code(ADC_CS_CODE);
    delay_us(1);
}

static void cs_deselect(void) {
    delay_us(T_DECODE_US);
    cs_set_code(CS_CODE_NONE);
    delay_us(1);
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

// Converts ADC value to the channel value (V or A) in the selected range, NAN
// if the range is not set.
static float raw_to_value(uint8_t channel, int32_t raw) {
    uint8_t range = channel_range[channel];
    if (range == RANGE_NOT_SET) {
        return NAN;
    }
    return raw * channel_ranges[channel].ranges[range].full_scale / (float)(1 << 23);
}

////////////////////////////////////////////////////////////////////////////////

// time without new data after which the ADC is considered stuck (DRDY stays
// high) and is initialized again, data period is 2 ms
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

    ok &= write_reg(REG_CONFIG1, 0b11110110); // HR mode, lowest data rate
    ok &= write_reg(REG_CONFIG2, 0b11110010);
    ok &= write_reg(REG_CONFIG3, 0b11000000); // internal 2.4 V reference
    ok &= write_reg(REG_LOFF, 0b00000000);

    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        ok &= write_reg(REG_CH1SET + i, 0b00010000); // normal input, PGA x1
    }

    send_command(CMD_OFFSETCAL);
    HAL_Delay(77); // 77 = 19 * 4 + 1

    // start continuous conversion
    send_command(CMD_START);

    read_data_time = HAL_GetTick();

    return ok;
}

bool adc_init(void) {
    bool ok = true;

    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
        adc_set_average_size(i, ADC_MOVING_AVERAGE_DEFAULT_SIZE);
    }

    // AFE: all outputs off
    ok &= afe3_ioexp_init();
    ok &= afe3_relay_init();

    // wait for the ADC power-on reset (tPOR = 2^18 tCLK, 128 ms with 2.048 MHz
    // clock), the main initialization before this is much shorter
    uint32_t start_time = HAL_GetTick();
    while ((HAL_GetTick() - start_time) < 150) {
    }

    ok &= adc_start();

    return ok;
}

void adc_tick(void) {
    // DRDY is low while new data is ready
    if (HAL_GPIO_ReadPin(AFE_DRDY_GPIO_Port, AFE_DRDY_Pin) != GPIO_PIN_RESET || !read_data()) {
        if (HAL_GetTick() - read_data_time > DATA_TIMEOUT_MS) {
            // ADC stopped converting (reset by a glitch, lost configuration,
            // ...), start it again. Only once per timeout: START command
            // restarts the conversion, so sending it repeatedly would keep
            // DRDY high forever.

        	HAL_GPIO_WritePin(IO_RESET_GPIO_Port, IO_RESET_Pin, GPIO_PIN_RESET);
        	HAL_Delay(10);
        	HAL_GPIO_WritePin(IO_RESET_GPIO_Port, IO_RESET_Pin, GPIO_PIN_SET);
        	HAL_Delay(10);

        	adc_init();

        	for (int i = 0; i < 4; i++) {
        		adc_set_range(i, adc_get_range(i));
        	}
        }
        return;
    }

    read_data_time = HAL_GetTick();

    // ain1_value = raw_to_value(0, moving_average_add(&ain_average[0], ain_raw[0]));
    // ain2_value = raw_to_value(1, moving_average_add(&ain_average[1], ain_raw[1]));
    // ain3_value = raw_to_value(2, moving_average_add(&ain_average[2], ain_raw[2]));
    // ain4_value = raw_to_value(3, moving_average_add(&ain_average[3], ain_raw[3]));

    ain1_value = raw_to_value(0, ain_raw[0]);
    ain2_value = raw_to_value(1, ain_raw[1]);
    ain3_value = raw_to_value(2, ain_raw[2]);
    ain4_value = raw_to_value(3, ain_raw[3]);
}
