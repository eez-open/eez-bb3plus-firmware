#include "mio168.h"

////////////////////////////////////////////////////////////////////////////////
// Chip selects of the SPI3 and SPI4 devices are decoded from CS_A2..A0 by one
// decoder shared by both buses, see CS_CODE_NONE.

void delay_init(void) {
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

void delay_us(uint32_t us) {
    uint32_t start = DWT->CYCCNT;
    uint32_t cycles = us * (SystemCoreClock / 1000000U);
    while (DWT->CYCCNT - start < cycles) {
    }
}

// CS_A2..A0 are all on the same port (GPIOA)
void cs_set_code(uint8_t code) {
    uint32_t set = 0;
    uint32_t reset = 0;
    if (code & 0b001) set |= CS_A0_Pin; else reset |= CS_A0_Pin;
    if (code & 0b010) set |= CS_A1_Pin; else reset |= CS_A1_Pin;
    if (code & 0b100) set |= CS_A2_Pin; else reset |= CS_A2_Pin;

    // all three address lines change at once, otherwise the decoder could
    // shortly select some other device in between
    CS_A0_GPIO_Port->BSRR = set | (reset << 16);
}
