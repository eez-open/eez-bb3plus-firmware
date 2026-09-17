#include "dcp405.h"

////////////////////////////////////////////////////////////////////////////////
// SPI3 is shared by the IOEXP (ioexp.c) and the DAC (dac.c), which need a
// different clock phase and speed. SPI3 is initialized again when the other
// device uses it next (changing only the clock phase didn't work reliably).

typedef enum {
    SPI3_FOR_IOEXP, // as MX_SPI3_Init sets it up
    SPI3_FOR_DAC
} spi3_device_t;

static spi3_device_t spi3_device = SPI3_FOR_IOEXP;

static void spi3_init(uint32_t clock_phase, uint32_t baud_rate_prescaler) {
    HAL_SPI_DeInit(&hspi3);
    hspi3.Init.CLKPhase = clock_phase;
    hspi3.Init.BaudRatePrescaler = baud_rate_prescaler;
    if (HAL_SPI_Init(&hspi3) != HAL_OK) {
        Error_Handler();
    }
}

void spi3_select_ioexp(void) {
    if (spi3_device != SPI3_FOR_IOEXP) {
        spi3_init(SPI_PHASE_1EDGE, SPI_BAUDRATEPRESCALER_16);
        spi3_device = SPI3_FOR_IOEXP;
    }
}

void spi3_select_dac(void) {
    if (spi3_device != SPI3_FOR_DAC) {
        spi3_init(SPI_PHASE_2EDGE, SPI_BAUDRATEPRESCALER_4);
        spi3_device = SPI3_FOR_DAC;
    }
}
