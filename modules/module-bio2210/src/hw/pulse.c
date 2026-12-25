/*
 * EEZ DIB BIO2210 firmware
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

#include <stm32h5xx_ll_dma.h>
#include <stm32h5xx_ll_tim.h>

#include "board.h"

////////////////////////////////////////////////////////////////////////////////
// The pulses of the digital outputs. Each pin has a timer that makes them:
//
//   DOUT1 TIM12_CH1   DOUT4 TIM1_CH3
//   DOUT2 TIM3_CH4    DOUT5 TIM1_CH2
//   DOUT3 TIM8_CH4N   DOUT6 TIM1_CH1
//                     DOUT7 TIM5_CH4
//
// DOUT4, DOUT5 and DOUT6 have only TIM1, and a timer has one period for all its
// channels. So TIM1 has the pins with the same period and start, and another pin gets a
// helper, TIM2 or TIM4, which is not connected to it: at the start of the period and at
// the end of the pulse the helper requests a DMA transfer that sets or resets the pin.
// Three pins never need more than TIM1 and the two helpers. The DMA takes a few cycles
// more or less for each edge, so these pulses have a jitter of ~50 ns.

typedef struct {
    TIM_TypeDef *timer;
    uint32_t channel; // LL_TIM_CHANNEL_...
    volatile uint32_t *compare;
    // the function of the pin
    uint8_t alternate;
} timer_channel_t;

static const timer_channel_t timer_channels[NUM_DOUT] = {
    { TIM12, LL_TIM_CHANNEL_CH1, &TIM12->CCR1, GPIO_AF2_TIM12 },
    { TIM3, LL_TIM_CHANNEL_CH4, &TIM3->CCR4, GPIO_AF2_TIM3 },
    { TIM8, LL_TIM_CHANNEL_CH4N, &TIM8->CCR4, GPIO_AF3_TIM8 },
    { TIM1, LL_TIM_CHANNEL_CH3, &TIM1->CCR3, GPIO_AF1_TIM1 },
    { TIM1, LL_TIM_CHANNEL_CH2, &TIM1->CCR2, GPIO_AF1_TIM1 },
    { TIM1, LL_TIM_CHANNEL_CH1, &TIM1->CCR1, GPIO_AF1_TIM1 },
    { TIM5, LL_TIM_CHANNEL_CH4, &TIM5->CCR4, GPIO_AF2_TIM5 },
};

// A helper: the timer and two channels of GPDMA2 (CubeMX doesn't know about them)
typedef struct {
    TIM_TypeDef *timer;
    uint32_t set_channel;
    uint32_t set_request;
    uint32_t reset_channel;
    uint32_t reset_request;
} helper_t;

#define NUM_HELPERS 2
static const helper_t helpers[NUM_HELPERS] = {
    { TIM2, LL_DMA_CHANNEL_0, LL_GPDMA2_REQUEST_TIM2_UP, LL_DMA_CHANNEL_1, LL_GPDMA2_REQUEST_TIM2_CH1 },
    { TIM4, LL_DMA_CHANNEL_2, LL_GPDMA2_REQUEST_TIM4_UP, LL_DMA_CHANNEL_3, LL_GPDMA2_REQUEST_TIM4_CH1 },
};

// The set and the reset must not come closer to each other than the DMA can do them:
// 100 ns
#define HELPER_MIN_CYCLES (HW_CLOCK / 10000000U)

// what the pins have
typedef struct {
    bool is_running;
    // the pin has HW_PIN_PULSE
    bool is_connected;
    // NULL: its own timer
    const helper_t *helper;
    hw_pulse_t pulse;
    uint64_t origin;
} output_t;
static output_t outputs[NUM_DOUT];

////////////////////////////////////////////////////////////////////////////////
// The timers

static void enable_clocks(void) {
    static bool enabled;
    if (enabled) {
        return;
    }
    enabled = true;
    __HAL_RCC_TIM1_CLK_ENABLE();
    __HAL_RCC_TIM2_CLK_ENABLE();
    __HAL_RCC_TIM3_CLK_ENABLE();
    __HAL_RCC_TIM4_CLK_ENABLE();
    __HAL_RCC_TIM5_CLK_ENABLE();
    __HAL_RCC_TIM8_CLK_ENABLE();
    __HAL_RCC_TIM12_CLK_ENABLE();
    __HAL_RCC_GPDMA2_CLK_ENABLE();

    for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
        const timer_channel_t *t = &timer_channels[pin];
        uint32_t channel = t->channel == LL_TIM_CHANNEL_CH4N ? LL_TIM_CHANNEL_CH4 : t->channel;
        LL_TIM_OC_SetMode(t->timer, channel, LL_TIM_OCMODE_PWM1);
        LL_TIM_OC_EnablePreload(t->timer, channel);
        LL_TIM_CC_EnableChannel(t->timer, t->channel);
    }
    LL_TIM_EnableAllOutputs(TIM1);
    LL_TIM_EnableAllOutputs(TIM8);

    for (uint8_t i = 0; i < NUM_HELPERS; i++) {
        LL_TIM_OC_SetMode(helpers[i].timer, LL_TIM_CHANNEL_CH1, LL_TIM_OCMODE_PWM1);
        LL_TIM_OC_EnablePreload(helpers[i].timer, LL_TIM_CHANNEL_CH1);
    }
}

static TIM_TypeDef *get_timer(uint8_t pin) {
    return outputs[pin].helper ? outputs[pin].helper->timer : timer_channels[pin].timer;
}

static volatile uint32_t *get_compare(uint8_t pin) {
    return outputs[pin].helper ? &outputs[pin].helper->timer->CCR1 : timer_channels[pin].compare;
}

// The tick of the period at the time, which can also be before the origin.
static uint32_t get_position(const hw_pulse_t *pulse, uint64_t time, uint64_t origin) {
    if (time >= origin) {
        return (uint32_t)(((time - origin) / pulse->prescaler + pulse->start) % pulse->period);
    }
    uint32_t before = (uint32_t)((origin - time) / pulse->prescaler % pulse->period);
    return (pulse->start + pulse->period - before) % pulse->period;
}

// the time from the calculation of the position to the start of the timer
#define START_CYCLES 600U

// The timer from the position it would have if it ran since the origin. With a prescaler
// the position is a tick late or early at most, that is less than 1/32000 of the period.
static void start_timer(TIM_TypeDef *timer, const hw_pulse_t *pulse, uint64_t origin) {
    LL_TIM_DisableCounter(timer);
    LL_TIM_EnableARRPreload(timer);
    LL_TIM_SetPrescaler(timer, pulse->prescaler - 1);
    LL_TIM_SetAutoReload(timer, pulse->period - 1);
    // takes over the prescaler, the period and the pulses
    LL_TIM_GenerateEvent_UPDATE(timer);
    // the end of the period: low until the start
    LL_TIM_SetCounter(timer, pulse->period - 1);

    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    uint64_t start = hw_get_cycles() + START_CYCLES;
    uint32_t position = get_position(pulse, start, origin);
    board_wait_until(start);
    LL_TIM_SetCounter(timer, position);
    LL_TIM_EnableCounter(timer);
    __set_PRIMASK(primask);
}

////////////////////////////////////////////////////////////////////////////////
// The DMA of the helpers. A channel writes the same word at each request. A block has
// many of them, the node that follows is the same block again.

// the transfers of a block, 16 bits of bytes
#define DMA_BLOCK_BYTES 65532U

typedef struct {
    uint32_t cbr1;
    uint32_t cllr;
} dma_node_t;
#define DMA_NODE_REGISTERS (LL_DMA_UPDATE_CBR1 | LL_DMA_UPDATE_CLLR)

// a node and a word for each of the channels 0 .. 3
#define NUM_DMA_CHANNELS (2 * NUM_HELPERS)
static dma_node_t dma_nodes[NUM_DMA_CHANNELS] __attribute__((aligned(32)));
static uint32_t dma_words[NUM_DMA_CHANNELS];

static void dma_start(uint32_t channel, uint32_t request, uint32_t word) {
    dma_node_t *node = &dma_nodes[channel];
    uint32_t link = DMA_NODE_REGISTERS | ((uint32_t)node & DMA_CLLR_LA);
    node->cbr1 = DMA_BLOCK_BYTES;
    node->cllr = link;
    dma_words[channel] = word;

    LL_DMA_ConfigTransfer(GPDMA2, channel, LL_DMA_SRC_FIXED | LL_DMA_SRC_DATAWIDTH_WORD | LL_DMA_DEST_FIXED | LL_DMA_DEST_DATAWIDTH_WORD);
    LL_DMA_SetDataTransferDirection(GPDMA2, channel, LL_DMA_DIRECTION_MEMORY_TO_PERIPH);
    LL_DMA_SetPeriphRequest(GPDMA2, channel, request);
    LL_DMA_SetChannelPriorityLevel(GPDMA2, channel, LL_DMA_HIGH_PRIORITY);
    LL_DMA_SetBlkDataLength(GPDMA2, channel, DMA_BLOCK_BYTES);
    LL_DMA_SetSrcAddress(GPDMA2, channel, (uint32_t)&dma_words[channel]);
    // DOUT4, DOUT5 and DOUT6 are on the port A
    LL_DMA_SetDestAddress(GPDMA2, channel, (uint32_t)&GPIOA->BSRR);
    LL_DMA_SetLinkedListBaseAddr(GPDMA2, channel, (uint32_t)node);
    LL_DMA_ConfigLinkUpdate(GPDMA2, channel, DMA_NODE_REGISTERS, (uint32_t)node);
    LL_DMA_EnableChannel(GPDMA2, channel);
}

static void start_helper_dma(uint8_t pin) {
    const helper_t *helper = outputs[pin].helper;
    uint32_t mask = dout_get_pin_mask(pin);
    dma_start(helper->set_channel, helper->set_request, mask);
    dma_start(helper->reset_channel, helper->reset_request, mask << 16);
}

// The requests of the helper, only with the pin connected, and the level the pin has
// until the next edge. A pin that is always low or high has no edges.
static void connect_helper(uint8_t pin) {
    const output_t *output = &outputs[pin];
    const hw_pulse_t *pulse = &output->pulse;
    TIM_TypeDef *timer = output->helper->timer;

    if (!output->is_connected || pulse->high == 0 || pulse->high == pulse->period) {
        timer->DIER = 0;
        // the last transfer
        hw_delay_us(1);
        if (output->is_connected) {
            dout_write_pin(pin, pulse->high != 0);
        }
    } else if (!timer->DIER) {
        uint32_t primask = __get_PRIMASK();
        __disable_irq();
        dout_write_pin(pin, timer->CNT < timer->CCR1);
        timer->DIER = TIM_DIER_UDE | TIM_DIER_CC1DE;
        __set_PRIMASK(primask);
    }
}

////////////////////////////////////////////////////////////////////////////////

// Gives the pin its pulses, or its state as a digital output. The function of the pin is
// set only when it changes: it stays with the edges of the timer.
static void connect(uint8_t pin) {
    const output_t *output = &outputs[pin];
    if (!output->is_running || !output->is_connected) {
        return;
    }
    dout_set_dma(pin, output->helper != NULL);
    dout_set_alternate(pin, output->helper ? DOUT_NO_ALTERNATE : timer_channels[pin].alternate);
    if (output->helper) {
        connect_helper(pin);
    }
}

void pulse_connect(uint8_t pin, bool on) {
    output_t *output = &outputs[pin];
    if (output->is_connected == on) {
        return;
    }
    output->is_connected = on;
    if (on) {
        connect(pin);
    } else {
        if (output->helper) {
            connect_helper(pin);
        }
        dout_set_dma(pin, false);
    }
}

static bool is_same_period(const output_t *output, const hw_pulse_t *pulse, uint64_t origin) {
    return output->is_running && output->pulse.prescaler == pulse->prescaler && output->pulse.period == pulse->period &&
        output->pulse.start == pulse->start && output->origin == origin;
}

static bool is_helper_free(const helper_t *helper) {
    for (uint8_t pin = 0; pin < NUM_DOUT; pin++) {
        if (outputs[pin].is_running && outputs[pin].helper == helper) {
            return false;
        }
    }
    return true;
}

// NULL if the pin can have its own timer: no other pin has it, or one with the same
// period.
static const helper_t *find_helper(uint8_t pin, const hw_pulse_t *pulse, uint64_t origin, bool *is_timer_running) {
    *is_timer_running = false;
    for (uint8_t other = 0; other < NUM_DOUT; other++) {
        const output_t *output = &outputs[other];
        if (other == pin || timer_channels[other].timer != timer_channels[pin].timer || !output->is_running || output->helper) {
            continue;
        }
        if (is_same_period(output, pulse, origin)) {
            *is_timer_running = true;
            return NULL;
        }
        // the one it has already, or the first one that is free
        for (uint8_t i = 0; i < NUM_HELPERS && !outputs[pin].helper; i++) {
            if (is_helper_free(&helpers[i])) {
                return &helpers[i];
            }
        }
        return outputs[pin].helper;
    }
    return NULL;
}

static uint32_t get_high(const output_t *output) {
    uint32_t high = output->pulse.high;
    if (output->helper && high > 0 && high < output->pulse.period) {
        uint32_t min = (HELPER_MIN_CYCLES + output->pulse.prescaler - 1) / output->pulse.prescaler;
        high = high < min ? min : high > output->pulse.period - min ? output->pulse.period - min : high;
    }
    return high;
}

void hw_pulse_write(uint8_t pin, const hw_pulse_t *pulse, uint64_t origin) {
    enable_clocks();
    output_t *output = &outputs[pin];

    if (is_same_period(output, pulse, origin)) {
        output->pulse.high = pulse->high;
        *get_compare(pin) = get_high(output);
        if (output->helper && output->is_connected) {
            connect_helper(pin);
        }
        return;
    }

    bool is_timer_running;
    const helper_t *helper = find_helper(pin, pulse, origin, &is_timer_running);
    bool is_moved = !output->is_running || helper != output->helper;
    if (is_moved) {
        // the old timer goes on only for the other pins
        hw_pulse_stop(pin);
    }

    output->is_running = true;
    output->helper = helper;
    output->pulse = *pulse;
    output->origin = origin;
    *get_compare(pin) = get_high(output);
    // with the timer running for another pin the pulse comes with its next period
    if (!is_timer_running) {
        if (helper) {
            // no requests during the start
            helper->timer->DIER = 0;
            if (is_moved) {
                start_helper_dma(pin);
            }
        }
        start_timer(get_timer(pin), pulse, origin);
    }
    if (is_moved || helper) {
        connect(pin);
    }
}

void hw_pulse_stop(uint8_t pin) {
    output_t *output = &outputs[pin];
    if (!output->is_running) {
        return;
    }
    output->is_running = false;

    if (output->helper) {
        output->helper->timer->DIER = 0;
        LL_TIM_DisableCounter(output->helper->timer);
        board_stop_gpdma2(output->helper->set_channel);
        board_stop_gpdma2(output->helper->reset_channel);
        output->helper = NULL;
        return;
    }

    *get_compare(pin) = 0;
    for (uint8_t other = 0; other < NUM_DOUT; other++) {
        if (outputs[other].is_running && !outputs[other].helper && timer_channels[other].timer == timer_channels[pin].timer) {
            return;
        }
    }
    LL_TIM_DisableCounter(timer_channels[pin].timer);
}

////////////////////////////////////////////////////////////////////////////////
// The clock output: MCO1 of the MCU, the 10 MHz clock of BB3+ and the divider

void hw_clock_output_write(uint8_t divider) {
    MODIFY_REG(RCC->CFGR1, RCC_CFGR1_MCO1SEL | RCC_CFGR1_MCO1PRE, RCC_MCO1SOURCE_HSE | (uint32_t)divider << RCC_CFGR1_MCO1PRE_Pos);
}
