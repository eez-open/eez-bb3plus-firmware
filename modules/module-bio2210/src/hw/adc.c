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

#include <math.h>

#include <stm32h5xx_ll_dma.h>
#include <stm32h5xx_ll_tim.h>

#include "board.h"
#include "../din.h"
#include "../readings.h"

////////////////////////////////////////////////////////////////////////////////
// The analog inputs: TIM6 starts the conversions of ADC2. When one ends, its interrupt
// switches the multiplexer to the next input that is on, and puts the readings to
// readings.c. With the Fast ADC there is no interrupt for the readings, the DMA puts them
// in the memory.
//
//   rate of the conversions   samples  sampling   a conversion  the period
//   HW_ADC_SCAN_RATE     3200      32      0.76 us    30.7 us       312.5 us
//   HW_ADC_SINGLE_RATE 125000       8      0.76 us     7.7 us         8 us
//   HW_ADC_FAST_RATE_1 250000       8      0.20 us     3.2 us         4 us
//   HW_ADC_FAST_RATE_2 500000       4      0.20 us     1.6 us         2 us
//
// ADC1 measures the supply and the temperature of the MCU, only it has these channels.

// TIM6 counts at 2 MHz (MX_TIM6_Init)
#define TIMER_CLOCK 2000000U
#define SCAN_PERIOD (TIMER_CLOCK / HW_ADC_SCAN_RATE)
_Static_assert(
    TIMER_CLOCK % HW_ADC_SCAN_RATE == 0 && TIMER_CLOCK % HW_ADC_SINGLE_RATE == 0 &&
    TIMER_CLOCK % HW_ADC_FAST_RATE_1 == 0 && TIMER_CLOCK % HW_ADC_FAST_RATE_2 == 0,
    "the timer has whole periods");

#define ADC_INPUT_CHANNEL LL_ADC_CHANNEL_1

// the multiplexer: MUX0 .. MUX2 are the pins 13 .. 15 of the port C
#define MUX_PORT GPIOC
#define MUX_SHIFT 13
_Static_assert(MUX0_Pin == 1 << MUX_SHIFT && MUX1_Pin == 2 << MUX_SHIFT && MUX2_Pin == 4 << MUX_SHIFT, "the pins of the multiplexer changed");

// conversions per second
static uint32_t conversion_rate;

// The inputs that are on, in the order they are converted. With none of them on there
// are still readings, without values: the digital inputs are read with them.
static uint8_t sequence[NUM_AIN];
static uint8_t num_inputs;
static uint8_t conversions_per_reading;

// The raw values of the reading in progress, and its next conversion
static uint16_t raw_values[NUM_AIN];
static volatile uint8_t position;
// DWT cycle counter at the end of the last conversion
static volatile uint32_t conversion_cycles;

static void select_input(uint8_t i) {
    MUX_PORT->BSRR = (uint32_t)i << MUX_SHIFT | (uint32_t)(~i & 7) << (MUX_SHIFT + 16);
}

static bool is_fast(void) {
    return conversion_rate == HW_ADC_FAST_RATE_1 || conversion_rate == HW_ADC_FAST_RATE_2;
}

// Waits for the hardware, a few us
#define WAIT_WHILE(condition) \
    do { \
        uint32_t start = DWT->CYCCNT; \
        while (condition) { \
            if (DWT->CYCCNT - start > SystemCoreClock / 1000U) { \
                Error_Handler(); \
                break; \
            } \
        } \
    } while (0)

////////////////////////////////////////////////////////////////////////////////
// The supply of the MCU, which is also the reference of the ADC, from the internal
// reference (VREFINT), and the temperature.

// the raw values measured in the factory, with the reference of 3.3 V
static struct {
    float vrefint;
    float temperature1;
    float temperature2;
} factory;

static bool is_started;

static void read_factory_values(void) {
    // the same read-only area as the UID (hw_get_unique_id)
    HAL_ICACHE_Disable();
    factory.vrefint = *VREFINT_CAL_ADDR;
    factory.temperature1 = *TEMPSENSOR_CAL1_ADDR;
    factory.temperature2 = *TEMPSENSOR_CAL2_ADDR;
    HAL_ICACHE_Enable();
}

void adc_get_diag(hw_diag_t *diag) {
    diag->vdda = NAN;
    diag->temperature = NAN;
    if (!is_started) {
        return;
    }

    // the second conversion waits until the first one is read (LowPowerAutoWait)
    uint32_t raw[2] = { 0, 0 };
    if (HAL_ADC_Start(&hadc1) != HAL_OK) {
        return;
    }
    for (uint32_t i = 0; i < 2; i++) {
        if (HAL_ADC_PollForConversion(&hadc1, 2) != HAL_OK) {
            HAL_ADC_Stop(&hadc1);
            return;
        }
        raw[i] = HAL_ADC_GetValue(&hadc1);
    }
    if (raw[0] == 0) {
        return;
    }

    const float factory_vdda = VREFINT_CAL_VREF / 1000.0f;
    diag->vdda = factory_vdda * factory.vrefint / raw[0];
    if (factory.temperature2 != factory.temperature1) {
        float temperature = raw[1] * diag->vdda / factory_vdda;
        diag->temperature = TEMPSENSOR_CAL1_TEMP + (temperature - factory.temperature1) * (TEMPSENSOR_CAL2_TEMP - TEMPSENSOR_CAL1_TEMP) / (factory.temperature2 - factory.temperature1);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The interrupt

// It has the priority of the sync pulse (hw_adc_get_sync_position), so neither comes
// during the other.
void adc_on_conversion(void) {
    uint32_t now = DWT->CYCCNT;
    bool is_missed = LL_ADC_IsActiveFlag_OVR(ADC2);
    uint8_t i = position;
    // this also clears the flag of the interrupt
    uint16_t raw = (uint16_t)LL_ADC_REG_ReadConversionData32(ADC2);
    if (num_inputs > 0) {
        raw_values[sequence[i]] = raw;
    }

    uint8_t next = i + 1 == conversions_per_reading ? 0 : i + 1;
    if (num_inputs > 1) {
        select_input(sequence[next]);
    }

    if (next == 0) {
        uint8_t din = din_mask(hw_din_read());
        readings_put(raw_values, din);
        if (is_missed && num_inputs <= 1) {
            // the interrupt was late and the reading before this one is lost: this one
            // also in its place, the next ones stay at their time
            readings_put(raw_values, din);
        }
    }
    if (is_missed) {
        LL_ADC_ClearFlag_OVR(ADC2);
    }
    position = next;
    conversion_cycles = now;
}

////////////////////////////////////////////////////////////////////////////////
// The DMA of the Fast ADC: the channel 2 of GPDMA1 (CubeMX doesn't know about it, the
// channels 0 and 1 are of SPI1). The memory is a ring of nodes, an interrupt at the end of
// each one counts them.

#define DMA_CHANNEL LL_DMA_CHANNEL_2
#define DMA_NUM_NODES 4U
#define DMA_NODE_READINGS (READINGS_MEMORY_SIZE / DMA_NUM_NODES)
#define DMA_NODE_BYTES (DMA_NODE_READINGS * sizeof(uint16_t))
_Static_assert(DMA_NODE_BYTES <= 0xFFFFU, "the DMA block size has 16 bits");

// The registers the DMA loads for a node, in its order. All the nodes in the same 64 KB.
typedef struct {
    uint32_t cbr1;
    uint32_t cdar;
    uint32_t cllr;
} dma_node_t;
static dma_node_t dma_nodes[DMA_NUM_NODES] __attribute__((aligned(64)));
_Static_assert(sizeof(dma_nodes) <= 64, "dma_nodes");
#define DMA_NODE_REGISTERS (LL_DMA_UPDATE_CBR1 | LL_DMA_UPDATE_CDAR | LL_DMA_UPDATE_CLLR)

// the number of the first reading
static uint32_t dma_first_reading;
// The nodes that are full, and DWT cycle counter at the end of the last one
static volatile uint32_t dma_full_nodes;
static volatile uint32_t dma_node_cycles;

static uint32_t get_node_address(uint32_t node) {
    return (uint32_t)(readings_get_memory() + node * DMA_NODE_READINGS);
}

// has the priority of the sync pulse too
void GPDMA1_Channel2_IRQHandler(void) {
    dma_node_cycles = DWT->CYCCNT;
    LL_DMA_ClearFlag_TC(GPDMA1, DMA_CHANNEL);
    dma_full_nodes = dma_full_nodes + 1;
}

// The readings in the memory since the start of the DMA
static uint32_t dma_get_count(void) {
    uint32_t readings = dma_full_nodes * DMA_NODE_READINGS;
    uint32_t place = (LL_DMA_GetDestAddress(GPDMA1, DMA_CHANNEL) - get_node_address(0)) / sizeof(uint16_t);
    // the interrupt of the last node can still be pending
    return readings + ((place - readings) & (READINGS_MEMORY_SIZE - 1));
}

static void dma_start(void) {
    dma_first_reading = readings_get_taken();
    dma_full_nodes = 0;

    for (uint32_t i = 0; i < DMA_NUM_NODES; i++) {
        uint32_t next = (uint32_t)&dma_nodes[(i + 1) % DMA_NUM_NODES];
        dma_nodes[i].cbr1 = DMA_NODE_BYTES;
        dma_nodes[i].cdar = get_node_address(i);
        dma_nodes[i].cllr = DMA_NODE_REGISTERS | (next & DMA_CLLR_LA);
    }

    LL_DMA_ConfigTransfer(GPDMA1, DMA_CHANNEL, LL_DMA_SRC_FIXED | LL_DMA_SRC_DATAWIDTH_HALFWORD | LL_DMA_DEST_INCREMENT | LL_DMA_DEST_DATAWIDTH_HALFWORD);
    LL_DMA_SetDataTransferDirection(GPDMA1, DMA_CHANNEL, LL_DMA_DIRECTION_PERIPH_TO_MEMORY);
    LL_DMA_SetPeriphRequest(GPDMA1, DMA_CHANNEL, LL_GPDMA1_REQUEST_ADC2);
    LL_DMA_SetTransferEventMode(GPDMA1, DMA_CHANNEL, LL_DMA_TCEM_BLK_TRANSFER);
    LL_DMA_SetChannelPriorityLevel(GPDMA1, DMA_CHANNEL, LL_DMA_HIGH_PRIORITY);
    LL_DMA_SetBlkDataLength(GPDMA1, DMA_CHANNEL, DMA_NODE_BYTES);
    LL_DMA_SetSrcAddress(GPDMA1, DMA_CHANNEL, LL_ADC_DMA_GetRegAddr(ADC2, LL_ADC_DMA_REG_REGULAR_DATA));
    LL_DMA_SetDestAddress(GPDMA1, DMA_CHANNEL, get_node_address(0));
    LL_DMA_SetLinkedListBaseAddr(GPDMA1, DMA_CHANNEL, (uint32_t)dma_nodes);
    LL_DMA_ConfigLinkUpdate(GPDMA1, DMA_CHANNEL, DMA_NODE_REGISTERS, (uint32_t)&dma_nodes[1]);
    LL_DMA_EnableIT_TC(GPDMA1, DMA_CHANNEL);

    HAL_NVIC_SetPriority(GPDMA1_Channel2_IRQn, 0, 0);
    HAL_NVIC_EnableIRQ(GPDMA1_Channel2_IRQn);
    LL_DMA_EnableChannel(GPDMA1, DMA_CHANNEL);
}

// ADC2 is stopped
static void dma_stop(void) {
    LL_DMA_SuspendChannel(GPDMA1, DMA_CHANNEL);
    WAIT_WHILE(!LL_DMA_IsActiveFlag_SUSP(GPDMA1, DMA_CHANNEL));
    readings_set_taken(dma_first_reading + dma_get_count());
    HAL_NVIC_DisableIRQ(GPDMA1_Channel2_IRQn);
    LL_DMA_ResetChannel(GPDMA1, DMA_CHANNEL);
    LL_DMA_ClearFlag_SUSP(GPDMA1, DMA_CHANNEL);
    LL_DMA_ClearFlag_TC(GPDMA1, DMA_CHANNEL);
    HAL_NVIC_ClearPendingIRQ(GPDMA1_Channel2_IRQn);
}

void hw_adc_tick(void) {
    if (is_fast()) {
        readings_set_taken(dma_first_reading + dma_get_count());
    }
}

////////////////////////////////////////////////////////////////////////////////

static void set_inputs(uint8_t inputs) {
    uint8_t num = 0;
    for (uint8_t ain = 0; ain < NUM_AIN; ain++) {
        raw_values[ain] = 0;
        if ((inputs >> ain) & 1) {
            sequence[num++] = ain;
        }
    }
    if (num > 0) {
        select_input(sequence[0]);
    }

    num_inputs = num;
    conversions_per_reading = num > 1 ? num : 1;
    position = 0;
}

// The raw values are the same at each rate (HW_ADC_GET_RAW_SHIFT)
static void set_conversions(void) {
    uint32_t ratio = LL_ADC_OVS_RATIO_8;
    uint32_t shift = LL_ADC_OVS_SHIFT_NONE;
    if (conversion_rate == HW_ADC_SCAN_RATE) {
        ratio = LL_ADC_OVS_RATIO_32;
        shift = LL_ADC_OVS_SHIFT_RIGHT_2;
    } else if (conversion_rate == HW_ADC_FAST_RATE_2) {
        ratio = LL_ADC_OVS_RATIO_4;
    }
    LL_ADC_ConfigOverSamplingRatioShift(ADC2, ratio, shift);
    LL_ADC_SetChannelSamplingTime(ADC2, ADC_INPUT_CHANNEL, is_fast() ? LL_ADC_SAMPLINGTIME_12CYCLES_5 : LL_ADC_SAMPLINGTIME_47CYCLES_5);
    LL_ADC_REG_SetDMATransfer(ADC2, is_fast() ? LL_ADC_REG_DMA_TRANSFER_UNLIMITED : LL_ADC_REG_DMA_TRANSFER_NONE);
}

// The first conversion comes after a whole SCAN_PERIOD, so the multiplexer settles, also
// if the next ones come sooner.
static void start_timer(void) {
    uint32_t period = TIMER_CLOCK / conversion_rate;
    LL_TIM_DisableARRPreload(TIM6);
    LL_TIM_SetCounter(TIM6, 0);
    LL_TIM_SetAutoReload(TIM6, SCAN_PERIOD - 1);
    LL_TIM_EnableARRPreload(TIM6);
    LL_TIM_SetAutoReload(TIM6, period - 1);
    // as if there was a conversion before the first one
    uint32_t cycles = DWT->CYCCNT + (SCAN_PERIOD - period) * (SystemCoreClock / TIMER_CLOCK);
    conversion_cycles = cycles;
    dma_node_cycles = cycles;
    LL_TIM_EnableCounter(TIM6);
}

void hw_adc_start(uint8_t inputs, uint32_t rate) {
    read_factory_values();
    if (HAL_ADCEx_Calibration_Start(&hadc1, ADC_SINGLE_ENDED) != HAL_OK || HAL_ADCEx_Calibration_Start(&hadc2, ADC_SINGLE_ENDED) != HAL_OK) {
        Error_Handler();
    }
    is_started = true;

    // there are no conversions before the timer starts
    if (HAL_ADC_Start_IT(&hadc2) != HAL_OK) {
        Error_Handler();
    }
    hw_adc_change_inputs_begin();
    hw_adc_change_inputs_end(inputs, rate);
}

uint32_t hw_adc_change_inputs_begin(void) {
    LL_TIM_DisableCounter(TIM6);
    HAL_NVIC_DisableIRQ(ADC2_IRQn);

    // a conversion that runs is not used, it ends in a few us
    if (LL_ADC_REG_IsConversionOngoing(ADC2)) {
        LL_ADC_REG_StopConversion(ADC2);
    }
    WAIT_WHILE(LL_ADC_REG_IsConversionOngoing(ADC2));
    if (is_fast()) {
        dma_stop();
    }
    LL_ADC_ClearFlag_EOC(ADC2);
    LL_ADC_ClearFlag_EOS(ADC2);
    LL_ADC_ClearFlag_OVR(ADC2);
    HAL_NVIC_ClearPendingIRQ(ADC2_IRQn);

    return readings_get_taken();
}

void hw_adc_change_inputs_end(uint8_t inputs, uint32_t rate) {
    conversion_rate = rate;
    set_inputs(inputs);
    set_conversions();
    if (is_fast()) {
        dma_start();
    } else {
        HAL_NVIC_EnableIRQ(ADC2_IRQn);
    }
    LL_ADC_REG_StartConversion(ADC2);
    start_timer();
}

uint32_t hw_adc_get_sync_position(float *fraction) {
    float cycles_per_conversion = (float)SystemCoreClock / conversion_rate;
    if (is_fast()) {
        // from the end of the last node, the readings since then are at regular times
        int32_t cycles = (int32_t)(DWT->CYCCNT - dma_node_cycles);
        float readings = cycles > 0 ? cycles / cycles_per_conversion : 0;
        uint32_t whole = (uint32_t)readings;
        *fraction = readings - whole;
        return dma_first_reading + dma_full_nodes * DMA_NODE_READINGS + whole;
    }

    int32_t cycles = (int32_t)(DWT->CYCCNT - conversion_cycles);
    float done = cycles > 0 ? cycles / cycles_per_conversion : 0;
    // e.g. the interrupt is pending, the conversion has just ended
    if (done > 0.999f) {
        done = 0.999f;
    }
    *fraction = (position + done) / conversions_per_reading;
    return readings_get_taken();
}
