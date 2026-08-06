#include "mio168.h"

// Function generator sample timer: TIM7 (basic timer, APB1 timer clock 90 MHz,
// same as TIM4 see PWM_TIMER_CLOCK) update interrupt at FUNCGEN_SAMPLE_RATE.
// Not configured in CubeMX, so the registers are set here.

#define TIM7_CLOCK 90000000U

// the same as the ADC interrupts (DRDY, SPI3 DMA): they share the chip select
// decoder, so they must not preempt each other. Above the SPI2 (BB3+ link) and
// USB interrupts, which would delay the ADC reading (at 64 kSPS the reading
// has to end before the next conversion updates the data).
#define TIM7_IRQ_PRIORITY 0

void funcgen_tim7_init(void) {
    __HAL_RCC_TIM7_CLK_ENABLE();

    TIM7->CR1 = TIM_CR1_ARPE;
    TIM7->PSC = 0;
    TIM7->ARR = TIM7_CLOCK / FUNCGEN_SAMPLE_RATE - 1;
    TIM7->EGR = TIM_EGR_UG;
    TIM7->SR = 0;
    TIM7->DIER = TIM_DIER_UIE;

    HAL_NVIC_SetPriority(TIM7_IRQn, TIM7_IRQ_PRIORITY, 0);
    // enabled in NVIC all the time (masked only by io_lock), the counter is
    // started and stopped
    HAL_NVIC_EnableIRQ(TIM7_IRQn);
}

void funcgen_tim7_enable(bool enable) {
    if (enable) {
        if (!(TIM7->CR1 & TIM_CR1_CEN)) {
            TIM7->CNT = 0;
            TIM7->CR1 |= TIM_CR1_CEN;
        }
    } else {
        TIM7->CR1 &= ~TIM_CR1_CEN;
        TIM7->SR = 0;
    }
}

void TIM7_IRQHandler(void) {
    if (TIM7->SR & TIM_SR_UIF) {
        TIM7->SR = ~TIM_SR_UIF;
        funcgen_on_sample();
    }
}
