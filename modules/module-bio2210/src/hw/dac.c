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

#include <stm32h5xx_ll_dac.h>
#include <stm32h5xx_ll_dma.h>
#include <stm32h5xx_ll_tim.h>

#include "board.h"
#include "../funcgen.h"

////////////////////////////////////////////////////////////////////////////////
// The analog outputs: DAC1 of the MCU, without its output buffers (MX_DAC1_Init),
// and the op-amp of each output.
//
// The function generator: TIM15 triggers the DAC, which outputs the code it has and
// requests the next one from the DMA. The memory of the DMA is a ring of two nodes, the
// interrupt at the end of each one makes the codes for the next time.

typedef struct {
    uint32_t dac_channel;
    volatile uint32_t *data;
    uint32_t dma_channel;
    uint32_t dma_request;
    IRQn_Type irq;
} dac_channel_t;

// GPDMA2 (CubeMX doesn't know about it), its channels 0 .. 3 are in pulse.c
static const dac_channel_t channels[NUM_AOUT] = {
    { LL_DAC_CHANNEL_1, &DAC1->DHR12R1, LL_DMA_CHANNEL_4, LL_GPDMA2_REQUEST_DAC1_CH1, GPDMA2_Channel4_IRQn },
    { LL_DAC_CHANNEL_2, &DAC1->DHR12R2, LL_DMA_CHANNEL_5, LL_GPDMA2_REQUEST_DAC1_CH2, GPDMA2_Channel5_IRQn },
};

#define CYCLES_PER_CODE (HW_CLOCK / HW_DAC_RATE)
_Static_assert(HW_CLOCK % HW_DAC_RATE == 0, "the timer has whole periods");

// 256 us for the interrupt
#define NODE_CODES 256U
#define NUM_NODES 2U
#define RING_CODES (NODE_CODES * NUM_NODES)
#define NODE_BYTES (NODE_CODES * sizeof(uint16_t))

// The registers the DMA loads for a node, in its order. All the nodes in the same 64 KB.
typedef struct {
    uint32_t cbr1;
    uint32_t csar;
    uint32_t cllr;
} dma_node_t;
#define NODE_REGISTERS (LL_DMA_UPDATE_CBR1 | LL_DMA_UPDATE_CSAR | LL_DMA_UPDATE_CLLR)

static dma_node_t nodes[NUM_AOUT][NUM_NODES] __attribute__((aligned(64)));
_Static_assert(sizeof(nodes) <= 64, "nodes");
static uint16_t codes[NUM_AOUT][RING_CODES] __attribute__((aligned(4)));

// the node that ends next, and the number of the first code it gets then
static struct {
    uint32_t node;
    uint64_t next;
} streams[NUM_AOUT];

// the outputs that run and their time origin
static uint8_t running;
static uint64_t running_origin;

void dac_init(void) {
    __HAL_RCC_TIM15_CLK_ENABLE();
    __HAL_RCC_GPDMA2_CLK_ENABLE();
    LL_TIM_SetPrescaler(TIM15, 0);
    LL_TIM_SetAutoReload(TIM15, CYCLES_PER_CODE - 1);
    LL_TIM_SetTriggerOutput(TIM15, LL_TIM_TRGO_UPDATE);

    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        hw_dac_write(aout, 0);
        // only with the channel off, it has no effect until the trigger is enabled
        LL_DAC_SetTriggerSource(DAC1, channels[aout].dac_channel, LL_DAC_TRIG_EXT_TIM15_TRGO);
        HAL_NVIC_SetPriority(channels[aout].irq, 2, 0);
    }
    if (HAL_DAC_Start(&hdac1, DAC_CHANNEL_1) != HAL_OK || HAL_DAC_Start(&hdac1, DAC_CHANNEL_2) != HAL_OK) {
        Error_Handler();
    }
}

void hw_dac_write(uint8_t aout, uint16_t code) {
    *channels[aout].data = code;
}

////////////////////////////////////////////////////////////////////////////////
// The function generator

static void on_node(uint8_t aout) {
    LL_DMA_ClearFlag_TC(GPDMA2, channels[aout].dma_channel);
    funcgen_get_codes(aout, streams[aout].next, &codes[aout][streams[aout].node * NODE_CODES], NODE_CODES);
    streams[aout].next += NODE_CODES;
    streams[aout].node = (streams[aout].node + 1) % NUM_NODES;
}

void GPDMA2_Channel4_IRQHandler(void) {
    on_node(0);
}

void GPDMA2_Channel5_IRQHandler(void) {
    on_node(1);
}

static void stop(void) {
    LL_TIM_DisableCounter(TIM15);
    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        const dac_channel_t *channel = &channels[aout];
        if (running & (1 << aout)) {
            LL_DAC_DisableDMAReq(DAC1, channel->dac_channel);
            LL_DAC_DisableTrigger(DAC1, channel->dac_channel);
            HAL_NVIC_DisableIRQ(channel->irq);
            board_stop_gpdma2(channel->dma_channel);
            HAL_NVIC_ClearPendingIRQ(channel->irq);
        }
    }
    running = 0;
}

static void dma_start(uint8_t aout) {
    const dac_channel_t *channel = &channels[aout];
    for (uint32_t i = 0; i < NUM_NODES; i++) {
        uint32_t next = (uint32_t)&nodes[aout][(i + 1) % NUM_NODES];
        nodes[aout][i].cbr1 = NODE_BYTES;
        nodes[aout][i].csar = (uint32_t)&codes[aout][i * NODE_CODES];
        nodes[aout][i].cllr = NODE_REGISTERS | (next & DMA_CLLR_LA);
    }

    // the registers of the DAC take words
    LL_DMA_ConfigTransfer(GPDMA2, channel->dma_channel, LL_DMA_SRC_INCREMENT | LL_DMA_SRC_DATAWIDTH_HALFWORD | LL_DMA_DEST_FIXED | LL_DMA_DEST_DATAWIDTH_WORD);
    LL_DMA_SetDataAlignment(GPDMA2, channel->dma_channel, LL_DMA_DATA_ALIGN_ZEROPADD);
    LL_DMA_SetDataTransferDirection(GPDMA2, channel->dma_channel, LL_DMA_DIRECTION_MEMORY_TO_PERIPH);
    LL_DMA_SetPeriphRequest(GPDMA2, channel->dma_channel, channel->dma_request);
    LL_DMA_SetTransferEventMode(GPDMA2, channel->dma_channel, LL_DMA_TCEM_BLK_TRANSFER);
    LL_DMA_SetChannelPriorityLevel(GPDMA2, channel->dma_channel, LL_DMA_LOW_PRIORITY_HIGH_WEIGHT);
    LL_DMA_SetBlkDataLength(GPDMA2, channel->dma_channel, NODE_BYTES);
    LL_DMA_SetSrcAddress(GPDMA2, channel->dma_channel, (uint32_t)codes[aout]);
    LL_DMA_SetDestAddress(GPDMA2, channel->dma_channel, (uint32_t)channel->data);
    LL_DMA_SetLinkedListBaseAddr(GPDMA2, channel->dma_channel, (uint32_t)nodes);
    LL_DMA_ConfigLinkUpdate(GPDMA2, channel->dma_channel, NODE_REGISTERS, (uint32_t)&nodes[aout][1]);
    LL_DMA_EnableIT_TC(GPDMA2, channel->dma_channel);
    HAL_NVIC_EnableIRQ(channel->irq);
    LL_DMA_EnableChannel(GPDMA2, channel->dma_channel);
}

// The time for the first codes, less than the caller leaves
#define START_CYCLES (HW_DAC_START_CYCLES * 3U / 4U)

static void start(uint8_t aouts, uint64_t origin) {
    uint16_t first_codes[NUM_AOUT];
    uint64_t start_time;
    // the build for debugging makes the codes slower
    for (uint32_t cycles = START_CYCLES;; cycles *= 2) {
        uint64_t earliest = hw_get_cycles() + cycles;
        uint64_t first = earliest > origin ? (earliest - origin + CYCLES_PER_CODE - 1) / CYCLES_PER_CODE : 0;
        for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
            if (aouts & (1 << aout)) {
                funcgen_get_codes(aout, first, &first_codes[aout], 1);
                funcgen_get_codes(aout, first + 1, codes[aout], RING_CODES);
                streams[aout].node = 0;
                streams[aout].next = first + 1 + RING_CODES;
            }
        }
        start_time = origin + first * CYCLES_PER_CODE;
        if (hw_get_cycles() + CYCLES_PER_CODE * 20U < start_time) {
            break;
        }
    }

    LL_DAC_ClearFlag_DMAUDR1(DAC1);
    LL_DAC_ClearFlag_DMAUDR2(DAC1);
    for (uint8_t aout = 0; aout < NUM_AOUT; aout++) {
        if (aouts & (1 << aout)) {
            // the first trigger outputs this code and requests the first one of the ring
            LL_DAC_EnableTrigger(DAC1, channels[aout].dac_channel);
            hw_dac_write(aout, first_codes[aout]);
            dma_start(aout);
            LL_DAC_EnableDMAReq(DAC1, channels[aout].dac_channel);
        }
    }

    // the first trigger one cycle after the start
    LL_TIM_SetCounter(TIM15, CYCLES_PER_CODE - 1);
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    board_wait_until(start_time);
    LL_TIM_EnableCounter(TIM15);
    __set_PRIMASK(primask);

    running = aouts;
    running_origin = origin;
}

void hw_dac_run(uint8_t aouts, uint64_t origin) {
    stop();
    if (aouts) {
        start(aouts, origin);
    }
}

// The DAC stops its requests if the DMA was late with a code, then the outputs start
// again.
void dac_tick(void) {
    if (running && (LL_DAC_IsActiveFlag_DMAUDR1(DAC1) || LL_DAC_IsActiveFlag_DMAUDR2(DAC1))) {
        hw_dac_run(running, running_origin);
    }
}
