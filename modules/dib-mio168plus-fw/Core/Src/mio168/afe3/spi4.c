#include "afe3.h"

extern SPI_HandleTypeDef hspi4;

#define SPI_TIMEOUT 10

// 90 MHz (APB2) / 32 = 2.8 MHz, IOEXP and relay driver are both up to 5 MHz
#define SPI4_BAUDRATE_PRESCALER SPI_BAUDRATEPRESCALER_32

static bool spi4_configured;
static uint32_t spi4_clk_phase;

static void spi4_configure(uint32_t clk_phase) {
    if (spi4_configured && spi4_clk_phase == clk_phase) {
        return;
    }

    // HAL_SPI_Init only rewrites the configuration registers (with SPI
    // disabled) when the handle is already initialized, MSP (pins) is not
    // touched. Chip select is decoded from CS_A2..A0, so NSS is not used.
    hspi4.Init.CLKPhase = clk_phase;
    hspi4.Init.NSS = SPI_NSS_SOFT;
    hspi4.Init.BaudRatePrescaler = SPI4_BAUDRATE_PRESCALER;
    if (HAL_SPI_Init(&hspi4) != HAL_OK) {
        Error_Handler();
    }

    spi4_configured = true;
    spi4_clk_phase = clk_phase;
}

HAL_StatusTypeDef afe3_spi4_transfer(uint8_t cs_code, uint32_t clk_phase, const uint8_t *tx, uint8_t *rx, uint16_t size) {
    spi4_configure(clk_phase);

    cs_set_code(cs_code);
    delay_us(1);

    HAL_StatusTypeDef status;
    if (rx) {
        status = HAL_SPI_TransmitReceive(&hspi4, (uint8_t *)tx, rx, size, SPI_TIMEOUT);
    } else {
        status = HAL_SPI_Transmit(&hspi4, (uint8_t *)tx, size, SPI_TIMEOUT);
    }

    delay_us(1);
    cs_set_code(CS_CODE_NONE);
    delay_us(1);

    return status;
}
