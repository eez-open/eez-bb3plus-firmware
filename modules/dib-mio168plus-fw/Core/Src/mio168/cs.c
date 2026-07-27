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

////////////////////////////////////////////////////////////////////////////////
// IO lock: masks the function generator sample interrupt (funcgen_tim7.c)

static volatile uint32_t io_lock_count;

static bool is_in_interrupt(void) {
    return __get_IPSR() != 0;
}

void io_lock(void) {
    if (is_in_interrupt()) {
        return;
    }
    // masked before the count is incremented, so the interrupt can't see the
    // count changing
    NVIC_DisableIRQ(TIM7_IRQn);
    __DSB();
    __ISB();
    io_lock_count++;
}

void io_unlock(void) {
    if (is_in_interrupt()) {
        return;
    }
    if (io_lock_count > 0 && --io_lock_count == 0) {
        NVIC_EnableIRQ(TIM7_IRQn);
    }
}
