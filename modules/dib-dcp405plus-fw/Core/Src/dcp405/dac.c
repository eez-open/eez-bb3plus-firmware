#include "dcp405.h"

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// DAC

static const uint8_t DATA_BUFFER_A = 0B00010000;
static const uint8_t DATA_BUFFER_B = 0B00100100;

void set_voltage(uint16_t value) {
    uint8_t data[3];

    data[0] = DATA_BUFFER_B;
    data[1] = value >> 8;
    data[2] = value & 0xFF;

    HAL_GPIO_WritePin(DAC_CS_GPIO_Port, DAC_CS_Pin, GPIO_PIN_RESET);
    HAL_SPI_Transmit(&hspi3, data, sizeof(data) / sizeof(data[0]), SPI_TIMEOUT);
    HAL_GPIO_WritePin(DAC_CS_GPIO_Port, DAC_CS_Pin, GPIO_PIN_SET);

    global_vars.u_dac = value;
}

void set_current(uint16_t value) {
    uint8_t data[3];

    data[0] = DATA_BUFFER_A;
    data[1] = value >> 8;
    data[2] = value & 0xFF;

    HAL_GPIO_WritePin(DAC_CS_GPIO_Port, DAC_CS_Pin, GPIO_PIN_RESET);
    HAL_SPI_Transmit(&hspi3, data, sizeof(data) / sizeof(data[0]), SPI_TIMEOUT);
    HAL_GPIO_WritePin(DAC_CS_GPIO_Port, DAC_CS_Pin, GPIO_PIN_SET);

    global_vars.i_dac = value;
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// DAC output execution (FIXED / RAMP / WAVEFORM), driven by TIM6 every 250 us.
// The commands are recorded and the ramp/waveform computed in dac_output.c,
// dac_tick() only writes the computed values to the DAC.

// TIM6 period-elapsed callback (every 250 us, see HAL_TIM_PeriodElapsedCallback).
static void dac_tick(void) {
    uint16_t newUDac = dac_compute_u_value();
    uint16_t newIDac = dac_compute_i_value();

    if (newUDac == global_vars.u_dac && newIDac == global_vars.i_dac) {
        return;
    }

    SPI3_Init_For_DAC();

    if (newUDac != global_vars.u_dac) {
        set_voltage(newUDac);
    }
    if (newIDac != global_vars.i_dac) {
        set_current(newIDac);
    }
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim) {
    if (htim->Instance == TIM6) {
        dac_tick();
    }
}

void dac_init(void) {
    SPI3_Init_For_DAC();
    set_current(0);
    set_voltage(0);
}

// g_uDacState/g_iDacState start out zero-initialized (BB3P_OUTPUT_VALUE_MODE_FIXED,
// value_dac == 0), matching the set_voltage(0)/set_current(0) in dac_init(), so
// starting the timer won't cause a spurious first DAC write.
void dac_start(void) {
    HAL_TIM_Base_Start_IT(&htim6);
}
