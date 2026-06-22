#include "dcp405.h"

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// SPI3 is shared between IOEXP and DAC, which need different clock phase and
// speed.

static bool SPI3_initialized_for_IOEXP = true;

// Disabled since it didn't work reliably
#if 0
    static void SPI3_SetClockPhase(uint32_t clkPhase)
    {
        __HAL_SPI_DISABLE(&hspi3);
        MODIFY_REG(hspi3.Instance->CFG2, SPI_CFG2_CPHA, clkPhase);
        hspi3.Init.CLKPhase = clkPhase;
        __HAL_SPI_ENABLE(&hspi3);
    }
#endif

static void SPI3_Init_For_IOEXP(void) {
    if (SPI3_initialized_for_IOEXP) {
        return;
    }

#if 0
    SPI3_SetClockPhase(SPI_PHASE_1EDGE);
#else
    HAL_SPI_DeInit(&hspi3);
    hspi3.Init.CLKPhase = SPI_PHASE_1EDGE;
    hspi3.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_16;
    if (HAL_SPI_Init(&hspi3) != HAL_OK) {
        Error_Handler();
    }
#endif

    SPI3_initialized_for_IOEXP = true;
}

void SPI3_Init_For_DAC(void) {
    if (!SPI3_initialized_for_IOEXP) {
        return;
    }

#if 0
    SPI3_SetClockPhase(SPI_PHASE_2EDGE);
#else
    HAL_SPI_DeInit(&hspi3);
    hspi3.Init.CLKPhase = SPI_PHASE_2EDGE;
    hspi3.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_4;
    if (HAL_SPI_Init(&hspi3) != HAL_OK) {
        Error_Handler();
    }
#endif

    SPI3_initialized_for_IOEXP = false;
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// IOEXP PCAL9722

#define REG_INPUT_PORT_0     0x00
#define REG_INPUT_PORT_1     0x01
#define REG_INPUT_PORT_2     0x02

#define REG_OUTPUT_PORT_0    0x04
#define REG_OUTPUT_PORT_1    0x05
#define REG_OUTPUT_PORT_2    0x06

#define REG_CONF_PORT_0      0x0C
#define REG_CONF_PORT_1      0x0D
#define REG_CONF_PORT_2      0x0E

#define REG_INTERRUPT_MASK_0 0x54
#define REG_INTERRUPT_MASK_1 0x55
#define REG_INTERRUPT_MASK_2 0x56

#define IOEXP_READ 1
#define IOEXP_WRITE 0

#define IOEXP_DIAG_SPI_ERROR       (1U << 0)
#define IOEXP_DIAG_OUTPUT_0        (1U << 1)
#define IOEXP_DIAG_OUTPUT_1        (1U << 2)
#define IOEXP_DIAG_CONF_0          (1U << 3)
#define IOEXP_DIAG_CONF_1          (1U << 4)
#define IOEXP_DIAG_CONF_2          (1U << 5)
#define IOEXP_DIAG_INTERRUPT_MASK  (1U << 6)

#if IOEXP_DIAG
static void ioexp_record_spi_error(void) {
    global_vars.ioexp_diag_flags |= IOEXP_DIAG_SPI_ERROR;
    if (global_vars.ioexp_spi_error_count != UINT8_MAX) {
        global_vars.ioexp_spi_error_count++;
    } else {
        global_vars.ioexp_spi_error_count = 1;
    }
}
#endif

#if IOEXP_DIAG
static void ioexp_record_mismatch(uint8_t flag, uint8_t expected, uint8_t actual) {
    global_vars.ioexp_diag_flags |= flag;
    global_vars.ioexp_diag_expected = expected;
    global_vars.ioexp_diag_actual = actual;
}
#endif

static HAL_StatusTypeDef transmit_ioexp(int rw, uint8_t* data, uint16_t size) {
	HAL_NVIC_DisableIRQ(TIM6_IRQn);

    SPI3_Init_For_IOEXP();

	// CS low
    HAL_GPIO_WritePin(IOEXP_CS_GPIO_Port, IOEXP_CS_Pin, GPIO_PIN_RESET);

    data[0] = 0x40; // target address
    data[0] |= (rw == IOEXP_READ) ? 0x01 : 0x00; // set read/write bit

    HAL_StatusTypeDef returnValue = HAL_SPI_Transmit(&hspi3, data, size, SPI_TIMEOUT);

    // CS high
    HAL_GPIO_WritePin(IOEXP_CS_GPIO_Port, IOEXP_CS_Pin, GPIO_PIN_SET);

    HAL_NVIC_EnableIRQ(TIM6_IRQn);

#if IOEXP_DIAG
    if (returnValue != HAL_OK) {
        ioexp_record_spi_error();
    }
#endif

    return returnValue;
}

static HAL_StatusTypeDef transmit_receive_ioexp(int rw, uint8_t* data, uint8_t* result, uint16_t size) {
	HAL_NVIC_DisableIRQ(TIM6_IRQn);

    SPI3_Init_For_IOEXP();

	// CS low
    HAL_GPIO_WritePin(IOEXP_CS_GPIO_Port, IOEXP_CS_Pin, GPIO_PIN_RESET);

    data[0] = 0x40; // target address
    data[0] |= (rw == IOEXP_READ) ? 0x01 : 0x00; // set read/write bit

    HAL_StatusTypeDef returnValue = HAL_SPI_TransmitReceive(&hspi3, data, result, size, SPI_TIMEOUT);

    // CS high
    HAL_GPIO_WritePin(IOEXP_CS_GPIO_Port, IOEXP_CS_Pin, GPIO_PIN_SET);

    HAL_NVIC_EnableIRQ(TIM6_IRQn);

#if IOEXP_DIAG
    if (returnValue != HAL_OK) {
        ioexp_record_spi_error();
    }
#endif

    return returnValue;
}

#if IOEXP_DIAG
static void ioexp_check(void);
#endif

void ioexp_init(void) {
	global_vars.last_ioexp_outputs_0 = 0xFF;
	global_vars.ioexp_outputs_0 = OUTPUT_SET_DP | OUTPUT_CURR_HI;

	global_vars.last_ioexp_outputs_1 = 0xFF;


	uint8_t data[] = {
		0,
		REG_CONF_PORT_0,
		0x00, // all outputs
		0x00, // all outputs
		0x3F  // all inputs
	};

	if (transmit_ioexp(IOEXP_WRITE, data, sizeof(data)) != HAL_OK) {
		return;
	}

	uint8_t data3[] = {
		0,
		REG_INTERRUPT_MASK_0,
		0x00,
		0x00,
		0x00
	};
	if (transmit_ioexp(IOEXP_WRITE, data3, sizeof(data3)) != HAL_OK) {
		return;
	}

	global_vars.testResult_ioexp = true;

	ioexp_read();
	ioexp_update();
#if IOEXP_DIAG
    ioexp_check();
#endif
}

void ioexp_read(void) {
    if (!global_vars.testResult_ioexp) {
        return;
    }

    uint8_t data[] = {
        0,
        REG_INPUT_PORT_2,
        0x00
    };

    uint8_t result[3] = {};

    if (transmit_receive_ioexp(IOEXP_READ, data, result, sizeof(data)) == HAL_OK) {
    	global_vars.ioexp_inputs_2 = result[2];
    }
}

void ioexp_update(void) {
    if (!global_vars.testResult_ioexp) {
        return;
    }

    if (global_vars.last_ioexp_outputs_0 != global_vars.ioexp_outputs_0) {
        uint8_t data[] = {
          0,
          REG_OUTPUT_PORT_0,
          global_vars.ioexp_outputs_0
        };

        if (transmit_ioexp(IOEXP_WRITE, data, sizeof(data)) == HAL_OK) {
        	global_vars.last_ioexp_outputs_0 = global_vars.ioexp_outputs_0;
        }
    }

    if (global_vars.last_ioexp_outputs_1 != global_vars.ioexp_outputs_1) {
        uint8_t data[] = {
          0,
          REG_OUTPUT_PORT_1,
		  global_vars.ioexp_outputs_1
        };

        if (transmit_ioexp(IOEXP_WRITE, data, sizeof(data)) == HAL_OK) {
        	global_vars.last_ioexp_outputs_1 = global_vars.ioexp_outputs_1;
        }
    }
}

#if IOEXP_DIAG
static void ioexp_check(void) {
    uint8_t output_data[] = {
        0,
        REG_OUTPUT_PORT_0,
        0,
        0
    };
    uint8_t output_result[sizeof(output_data)] = {};

    if (transmit_receive_ioexp(IOEXP_READ, output_data, output_result, sizeof(output_data)) == HAL_OK) {
        if (output_result[2] != global_vars.ioexp_outputs_0) {
            ioexp_record_mismatch(IOEXP_DIAG_OUTPUT_0, global_vars.ioexp_outputs_0, output_result[2]);
        }
        if (output_result[3] != global_vars.ioexp_outputs_1) {
            ioexp_record_mismatch(IOEXP_DIAG_OUTPUT_1, global_vars.ioexp_outputs_1, output_result[3]);
        }
    }

    static const uint8_t expected_config[] = { 0x00, 0x00, 0x3F };
    static const uint8_t config_flags[] = {
        IOEXP_DIAG_CONF_0,
        IOEXP_DIAG_CONF_1,
        IOEXP_DIAG_CONF_2
    };
    uint8_t config_data[] = {
        0,
        REG_CONF_PORT_0,
        0,
        0,
        0
    };
    uint8_t config_result[sizeof(config_data)] = {};

    if (transmit_receive_ioexp(IOEXP_READ, config_data, config_result, sizeof(config_data)) == HAL_OK) {
        for (size_t i = 0; i < sizeof(expected_config); i++) {
            if (config_result[i + 2] != expected_config[i]) {
                ioexp_record_mismatch(config_flags[i], expected_config[i], config_result[i + 2]);
            }
        }
    }

    uint8_t mask_data[] = {
        0,
        REG_INTERRUPT_MASK_0,
        0,
        0,
        0
    };
    uint8_t mask_result[sizeof(mask_data)] = {};

    if (transmit_receive_ioexp(IOEXP_READ, mask_data, mask_result, sizeof(mask_data)) == HAL_OK) {
        for (size_t i = 2; i < sizeof(mask_result); i++) {
            if (mask_result[i] != 0) {
                ioexp_record_mismatch(IOEXP_DIAG_INTERRUPT_MASK, 0, mask_result[i]);
            }
        }
    }

    global_vars.ioexp_last_check_tick = HAL_GetTick();
}
#endif

void ioexp_tick(void) {
	ioexp_read();

	if ((global_vars.ioexp_inputs_2 & INPUT_CC_ACTIVE) && global_vars.oe_enabled) {
		global_vars.ioexp_outputs_0 |= OUTPUT_CC_LED_OUT;
	} else {
		global_vars.ioexp_outputs_0 &= ~OUTPUT_CC_LED_OUT;
	}

	if ((global_vars.ioexp_inputs_2 & INPUT_CV_ACTIVE) && global_vars.oe_enabled) {
		global_vars.ioexp_outputs_0 |= OUTPUT_CV_LED_OUT;
	} else {
		global_vars.ioexp_outputs_0 &= ~OUTPUT_CV_LED_OUT;
	}

	ioexp_update();

#if IOEXP_DIAG
    if (HAL_GetTick() - global_vars.ioexp_last_check_tick >= IOEXP_DIAG_INTERVAL) {
        ioexp_check();
    }
#endif
}
