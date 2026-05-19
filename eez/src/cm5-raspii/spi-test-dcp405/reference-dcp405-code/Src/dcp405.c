#include "main.h"

#include <stdbool.h>
#include <stddef.h>
#include <memory.h>

#include "ADS131A04/ADS131A04.h"

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

extern CRC_HandleTypeDef hcrc;

extern SPI_HandleTypeDef hspi1;
extern SPI_HandleTypeDef hspi2;
extern SPI_HandleTypeDef hspi3;

extern I2C_HandleTypeDef hi2c1;

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

/// Header of the every block stored in EEPROM. It contains checksum and version.
typedef struct {
    uint32_t checksum;
    uint16_t version;
} BlockHeader;

/// Calibration parameters for the single point.
typedef struct {
    /// Value set on DAC by the calibration module.
    float dac;
    /// Real value, in volts, set by the user who reads it on the instrument (voltmeter and ampermeter).
    float value;
    /// Value read from ADC.
    float adc;
} CalibrationValuePointConfiguration;

#define MAX_CALIBRATION_POINTS 20
/// Calibration remark maximum length.
#define CALIBRATION_REMARK_MAX_LENGTH 32

/// Calibration parameters for the voltage and current.
/// There are three points defined: `min`, `mid` and `max`.
/// Only `min` and `max` are used in actual calculations -
/// `mid` is only used for the validity checking.
/// Here is how `DAC` value is calculated from the `real_value` set by user:
/// `DAC = min.dac + (real_value - min.val) * (max.dac - min.dac) / (max.val - min.val);`
/// And here is how `real_value` is calculated from the `ADC` value:
/// `real_value = min.val + (ADC - min.adc) * (max.val - min.val) / (max.adc - min.adc);`
typedef struct {
    unsigned int numPoints;
    CalibrationValuePointConfiguration points[MAX_CALIBRATION_POINTS];
} CalibrationValueConfiguration ;

/// A structure where calibration parameters for the channel are stored.
typedef struct {
    /// Used by the persist_conf.
    BlockHeader header;

    /// Calibration parameters for the voltage.
    CalibrationValueConfiguration u;

    /// Calibration parameters for the currents in both ranges.
    CalibrationValueConfiguration i[2];

    /// Date when calibration is saved.
    uint32_t calibrationDate;

    /// Remark about calibration set by user.
    char calibrationRemark[CALIBRATION_REMARK_MAX_LENGTH + 1];
} CalibrationConfiguration;

#define CAL_CONF_SIZE sizeof(CalibrationConfiguration)

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

#define DCP405_PLUS_TAG 0x43A2D57CU

typedef struct {
    uint32_t tag;

    // these are set by master
    unsigned OE: 1;
    unsigned CURR_RANGE: 1; // 0 - HI, 1 - LO
    unsigned OVP_EN: 1;

    // these are reported by DCP
    unsigned RSENSE_ERR: 1;
    unsigned PWRGOOD: 1;
    unsigned CC_ACTIVE: 1;
    unsigned CV_ACTIVE: 1;
    unsigned OVP_FAULT: 1;
    unsigned I2C_ERR: 1;

    // these are set by master
    uint32_t u_dac;
    uint32_t i_dac;

    // these are reported by DCP
    int32_t u_mon;
    int32_t i_mon;
    int32_t u_set;
    int32_t i_set;

    uint8_t ioexp_diag_flags;
    uint8_t ioexp_spi_error_count;
    uint8_t ioexp_diag_expected;
    uint8_t ioexp_diag_actual;

    //
    //CalibrationConfiguration cal_conf;
} DCP_SPI_Comm_Packet;

_Static_assert(sizeof(DCP_SPI_Comm_Packet) == 36, "DCP SPI packet size changed");
_Static_assert(offsetof(DCP_SPI_Comm_Packet, u_dac) == 8, "DCP SPI flags offset changed");
//_Static_assert(offsetof(DCP_SPI_Comm_Packet, cal_conf) == 36, "DCP SPI calibration offset changed");

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// GLOBAL VARIABLES

static struct {
    // IOEXP
    bool testResult_ioexp;
    uint8_t last_ioexp_outputs_0;
    uint8_t ioexp_outputs_0;
    uint8_t last_ioexp_outputs_1;
    uint8_t ioexp_outputs_1;
    uint8_t ioexp_inputs_2;
    uint32_t ioexp_last_check_tick;

    // OE and DP handling
    bool oe_enabled;
    uint32_t switch_dp_off_start_tick;

    // channel flags
    unsigned curr_range;
    bool ovp_enabled;

    // DAC
    uint16_t u_dac;
    uint16_t i_dac;

    // LED
    int led_state;

    // SPI comm with the master
    int spiDone;
    DCP_SPI_Comm_Packet dcp_data_tx;
    DCP_SPI_Comm_Packet dcp_data_rx;
} global_vars;

static ADS131_Handle adc = {
    .hspi       = &hspi2,
    .cs_port    = ADC_CS_GPIO_Port,
    .cs_pin     = ADC_CS_Pin,
    .drdy_port  = ADC_IRQ_GPIO_Port,
    .drdy_pin   = ADC_IRQ_Pin,
};

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// IOEXP PCAL9722

#define SPI_TIMEOUT 10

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

// output port 0
#define OUTPUT_AUX_ISET_SW   (1 << 0)
#define OUTPUT_AUX_USET_SW   (1 << 1)
#define OUTPUT_CC_LED_OUT    (1 << 2)
#define OUTPUT_CV_LED_OUT    (1 << 3)
#define OUTPUT_SET_DP        (1 << 4)
#define OUTPUT_RSENSE        (1 << 5)
#define OUTPUT_CURR_HI       (1 << 6)
#define OUTPUT_CURR_LO       (1 << 7)

// output port 1
#define OUTPUT_OE_TRIG       (1 << 0)
#define OUTPUT_TEMP_CS       (1 << 1)
#define OUTPUT_OE_LED_RED    (1 << 2)
#define OUTPUT_OE_LED_GREEN  (1 << 3)
#define OUTPUT_DUTY_100      (1 << 4)
#define OUTPUT_PREG_OE       (1 << 5)
#define OUTPUT_RESERVED_1    (1 << 6)
#define OUTPUT_OVP_EN        (1 << 7)

// input port 2
#define INPUT_RSENSE_ERR     (1 << 0)
#define INPUT_PWRGOOD        (1 << 1)
#define INPUT_CC_ACTIVE      (1 << 2)
#define INPUT_CV_ACTIVE      (1 << 3)
#define INPUT_OVP_FAULT      (1 << 4)
#define INPUT_RESERVED_1     (1 << 5)

#define IOEXP_READ 1
#define IOEXP_WRITE 0

#define IOEXP_DIAG_SPI_ERROR       (1U << 0)
#define IOEXP_DIAG_OUTPUT_0        (1U << 1)
#define IOEXP_DIAG_OUTPUT_1        (1U << 2)
#define IOEXP_DIAG_CONF_0          (1U << 3)
#define IOEXP_DIAG_CONF_1          (1U << 4)
#define IOEXP_DIAG_CONF_2          (1U << 5)
#define IOEXP_DIAG_INTERRUPT_MASK  (1U << 6)

#define IOEXP_DIAG_INTERVAL 1000U

static void ioexp_record_spi_error(void) {
    global_vars.dcp_data_tx.ioexp_diag_flags |= IOEXP_DIAG_SPI_ERROR;
    if (global_vars.dcp_data_tx.ioexp_spi_error_count != UINT8_MAX) {
        global_vars.dcp_data_tx.ioexp_spi_error_count++;
    }
}

static void ioexp_record_mismatch(uint8_t flag, uint8_t expected, uint8_t actual) {
    global_vars.dcp_data_tx.ioexp_diag_flags |= flag;
    global_vars.dcp_data_tx.ioexp_diag_expected = expected;
    global_vars.dcp_data_tx.ioexp_diag_actual = actual;
}

HAL_StatusTypeDef transmit_ioexp(int rw, uint8_t* data, uint16_t size) {
	// CS low
    HAL_GPIO_WritePin(IOEXP_CS_GPIO_Port, IOEXP_CS_Pin, GPIO_PIN_RESET);

    data[0] = 0x40; // target address
    data[0] |= (rw == IOEXP_READ) ? 0x01 : 0x00; // set read/write bit

    HAL_StatusTypeDef returnValue = HAL_SPI_Transmit(&hspi3, data, size, SPI_TIMEOUT);

    // CS high
    HAL_GPIO_WritePin(IOEXP_CS_GPIO_Port, IOEXP_CS_Pin, GPIO_PIN_SET);

    if (returnValue != HAL_OK) {
        ioexp_record_spi_error();
    }

    return returnValue;
}

HAL_StatusTypeDef transmit_receive_ioexp(int rw, uint8_t* data, uint8_t* result, uint16_t size) {
	// CS low
    HAL_GPIO_WritePin(IOEXP_CS_GPIO_Port, IOEXP_CS_Pin, GPIO_PIN_RESET);

    data[0] = 0x40; // target address
    data[0] |= (rw == IOEXP_READ) ? 0x01 : 0x00; // set read/write bit

    HAL_StatusTypeDef returnValue = HAL_SPI_TransmitReceive(&hspi3, data, result, size, SPI_TIMEOUT);

    // CS high
    HAL_GPIO_WritePin(IOEXP_CS_GPIO_Port, IOEXP_CS_Pin, GPIO_PIN_SET);

    if (returnValue != HAL_OK) {
        ioexp_record_spi_error();
    }

    return returnValue;
}

void ioexp_read(void);
void ioexp_update(void);
void ioexp_check(void);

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
    ioexp_check();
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

void ioexp_check(void) {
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

    if (HAL_GetTick() - global_vars.ioexp_last_check_tick >= IOEXP_DIAG_INTERVAL) {
        ioexp_check();
    }
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// OE and DP handling

void oe_on(void) {
	global_vars.ioexp_outputs_0 &= ~OUTPUT_SET_DP;
	global_vars.switch_dp_off_start_tick = 0;
	global_vars.ioexp_outputs_1 |= OUTPUT_OE_TRIG | OUTPUT_PREG_OE | OUTPUT_OE_LED_GREEN;
	ioexp_update();
	global_vars.oe_enabled = true;
}

void oe_off(void) {
	global_vars.ioexp_outputs_1 &= ~(OUTPUT_OE_TRIG | OUTPUT_PREG_OE | OUTPUT_OE_LED_GREEN);
	ioexp_update();
	global_vars.oe_enabled = false;

	global_vars.switch_dp_off_start_tick = HAL_GetTick();
	if (global_vars.switch_dp_off_start_tick == 0) global_vars.switch_dp_off_start_tick = 1;
}

void DP_tick(void) {
	if (global_vars.switch_dp_off_start_tick != 0) {
		static const uint32_t SWITCH_DP_OFF_TIMEOUT = 1000;
		if (HAL_GetTick() - global_vars.switch_dp_off_start_tick >= SWITCH_DP_OFF_TIMEOUT) {
			global_vars.ioexp_outputs_0 |= OUTPUT_SET_DP;
			ioexp_update();
			global_vars.switch_dp_off_start_tick = 0;
		}
	}
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

void set_curr_range_high() {
	global_vars.ioexp_outputs_0 |= OUTPUT_CURR_HI;
	global_vars.ioexp_outputs_0 &= ~OUTPUT_CURR_LO;
    ioexp_update();
    global_vars.curr_range = 0;
}

void set_curr_range_low() {
	global_vars.ioexp_outputs_0 &= ~OUTPUT_CURR_HI;
	global_vars.ioexp_outputs_0 |= OUTPUT_CURR_LO;
    ioexp_update();
    global_vars.curr_range = 1;
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

void ovp_enable() {
	global_vars.ioexp_outputs_1 |= OUTPUT_OVP_EN;
    ioexp_update();
    global_vars.ovp_enabled = true;
}

void ovp_disable() {
	global_vars.ioexp_outputs_1 &= ~OUTPUT_OVP_EN;
    ioexp_update();
    global_vars.ovp_enabled = true;
}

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

// defined in main.c
extern void SPI3_Init(void);

static void SPI3_Init_For_DAC(void)
{
    hspi3.Instance = SPI3;
    hspi3.Init.Mode = SPI_MODE_MASTER;
    hspi3.Init.Direction = SPI_DIRECTION_2LINES;
    hspi3.Init.DataSize = SPI_DATASIZE_8BIT;
    hspi3.Init.CLKPolarity = SPI_POLARITY_LOW;
    hspi3.Init.CLKPhase = SPI_PHASE_2EDGE;
    hspi3.Init.NSS = SPI_NSS_SOFT;
    hspi3.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_32;
    hspi3.Init.FirstBit = SPI_FIRSTBIT_MSB;
    hspi3.Init.TIMode = SPI_TIMODE_DISABLE;
    hspi3.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    hspi3.Init.CRCPolynomial = 0x7;
    hspi3.Init.NSSPMode = SPI_NSS_PULSE_ENABLE;
    hspi3.Init.NSSPolarity = SPI_NSS_POLARITY_LOW;
    hspi3.Init.FifoThreshold = SPI_FIFO_THRESHOLD_01DATA;
    hspi3.Init.MasterSSIdleness = SPI_MASTER_SS_IDLENESS_00CYCLE;
    hspi3.Init.MasterInterDataIdleness = SPI_MASTER_INTERDATA_IDLENESS_00CYCLE;
    hspi3.Init.MasterReceiverAutoSusp = SPI_MASTER_RX_AUTOSUSP_DISABLE;
    hspi3.Init.MasterKeepIOState = SPI_MASTER_KEEP_IO_STATE_DISABLE;
    hspi3.Init.IOSwap = SPI_IO_SWAP_DISABLE;
    hspi3.Init.ReadyMasterManagement = SPI_RDY_MASTER_MANAGEMENT_INTERNALLY;
    hspi3.Init.ReadyPolarity = SPI_RDY_POLARITY_HIGH;
    if (HAL_SPI_Init(&hspi3) != HAL_OK) {
        Error_Handler();
    }
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// LED

enum {
  LED_AUTO,
  LED_ON,
  LED_OFF
};

void active_led_init(void) {
	global_vars.led_state = LED_AUTO;
}

void active_led_tick(void) {
	if (global_vars.led_state == LED_AUTO) {
		if (HAL_GetTick() % 1000 < 500 && (global_vars.ioexp_inputs_2 & INPUT_PWRGOOD)) {
			// blink ACT_LED
			HAL_GPIO_WritePin(ACT_LED_GPIO_Port, ACT_LED_Pin, GPIO_PIN_SET);
		} else {
			// blink ACT_LED
			HAL_GPIO_WritePin(ACT_LED_GPIO_Port, ACT_LED_Pin, GPIO_PIN_RESET);
		}
	} else if (global_vars.led_state == LED_ON) {
    	HAL_GPIO_WritePin(ACT_LED_GPIO_Port, ACT_LED_Pin, GPIO_PIN_SET);
    } else if (global_vars.led_state == LED_OFF) {
    	HAL_GPIO_WritePin(ACT_LED_GPIO_Port, ACT_LED_Pin, GPIO_PIN_RESET);
    }
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// EEPROM

#define EEPROM_ADDRESS 0b10100000 // 0xA0
#define EEPROM_PAGE_SIZE 32
#define NRETRIES 10

bool eeprom_write(uint16_t mem_address, uint8_t *buffer, uint16_t buffer_size) {
	for (int i = 0; i < NRETRIES; i++) {
		if (HAL_I2C_Mem_Write(&hi2c1, EEPROM_ADDRESS, mem_address, I2C_MEMADD_SIZE_16BIT, buffer, buffer_size, HAL_MAX_DELAY) == HAL_OK) {
			return true;
		}
		HAL_Delay(1);
	}
	return false;
}

bool eeprom_read(uint16_t mem_address, uint8_t *buffer, uint16_t buffer_size) {
	for (int i = 0; i < NRETRIES; i++) {
		if (HAL_I2C_Mem_Read(&hi2c1, EEPROM_ADDRESS, mem_address, I2C_MEMADD_SIZE_16BIT, buffer, buffer_size, HAL_MAX_DELAY) == HAL_OK) {
			return true;
		}
		HAL_Delay(1);
	}
	return false;
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// SPI comm with the master

void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi) {
    if (hspi == &hspi1) {
        HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
        global_vars.spiDone = 2;
    }
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi) {
    if (hspi == &hspi1) {
        HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
        global_vars.spiDone = 3;
    }
}

#define DCP_DATA_FLAG_OE (1 << 0)

#define DCP_DATA_STATE_CV (1 << 0)
#define DCP_DATA_STATE_CC (1 << 1)

#define CAL_CONF_START_ADDRESS 128

void spi_init(void) {
	global_vars.spiDone = 1;

//	for (size_t address = 0; address < CAL_CONF_SIZE; address += EEPROM_PAGE_SIZE) {
//		size_t remains = CAL_CONF_SIZE - address;
//		size_t size = remains > EEPROM_PAGE_SIZE ? EEPROM_PAGE_SIZE : remains;
//		eeprom_read(CAL_CONF_START_ADDRESS + address, ((uint8_t *)&global_vars.dcp_data_tx.cal_conf) + address, size);
//	}
}

void spi_tick(void) {
	if (global_vars.spiDone) {
        if (global_vars.spiDone == 2) {
            // OE
            if ((global_vars.oe_enabled ? 1 : 0) != global_vars.dcp_data_rx.OE) {
                if (global_vars.dcp_data_rx.OE) {
                    oe_on();
                } else {
                    oe_off();
                }
            }

            // CURR_RANGE
            if (global_vars.curr_range != global_vars.dcp_data_rx.CURR_RANGE) {
                if (global_vars.dcp_data_rx.CURR_RANGE == 0) {
                    set_curr_range_high();
                } else {
                    set_curr_range_low();
                }
            }

            // OVP_EN
            if ((global_vars.ovp_enabled ? 1 : 0) != global_vars.dcp_data_rx.OVP_EN) {
                if (global_vars.dcp_data_rx.OVP_EN) {
                    ovp_enable();
                } else {
                    ovp_disable();
                }
            }

            // DAC
            if (global_vars.u_dac != global_vars.dcp_data_rx.u_dac || global_vars.i_dac != global_vars.dcp_data_rx.i_dac) {
                HAL_SPI_DeInit(&hspi3);
                SPI3_Init_For_DAC();

                if (global_vars.u_dac != global_vars.dcp_data_rx.u_dac) {
                    set_voltage(global_vars.dcp_data_rx.u_dac);
                }
                if (global_vars.i_dac != global_vars.dcp_data_rx.i_dac) {
                    set_current(global_vars.dcp_data_rx.i_dac);
                }

                HAL_SPI_DeInit(&hspi3);
                SPI3_Init();
            }

//            uint32_t crc = HAL_CRC_Calculate(&hcrc, (uint32_t *)((uint8_t *)&global_vars.dcp_data_rx.cal_conf + sizeof(uint32_t)), CAL_CONF_SIZE - sizeof(uint32_t));
//        	if (crc == global_vars.dcp_data_rx.cal_conf.header.checksum) {
//        		if (memcmp(&global_vars.dcp_data_tx.cal_conf, &global_vars.dcp_data_rx.cal_conf, CAL_CONF_SIZE) != 0) {
//					for (size_t address = 0; address < CAL_CONF_SIZE; address += EEPROM_PAGE_SIZE) {
//						size_t remains = sizeof(global_vars.dcp_data_rx.cal_conf) - address;
//						size_t size = remains > EEPROM_PAGE_SIZE ? EEPROM_PAGE_SIZE : remains;
//						eeprom_write(CAL_CONF_START_ADDRESS + address, (uint8_t *)&global_vars.dcp_data_rx.cal_conf + address, size);
//					}
//					memcpy(&global_vars.dcp_data_tx.cal_conf, &global_vars.dcp_data_rx.cal_conf, CAL_CONF_SIZE);
//        		}
//        	}

            global_vars.spiDone = 1;
        }

        global_vars.dcp_data_tx.tag = DCP405_PLUS_TAG;
        global_vars.dcp_data_tx.OE = global_vars.oe_enabled ? 1 : 0;
        global_vars.dcp_data_tx.CURR_RANGE = global_vars.curr_range;
        global_vars.dcp_data_tx.OVP_EN = global_vars.ovp_enabled ? 1 : 0;

        global_vars.dcp_data_tx.RSENSE_ERR = global_vars.ioexp_inputs_2 & INPUT_RSENSE_ERR ? 0 : 1; // active low
        global_vars.dcp_data_tx.PWRGOOD = global_vars.ioexp_inputs_2 & INPUT_PWRGOOD ? 1 : 0;
        global_vars.dcp_data_tx.CC_ACTIVE = global_vars.ioexp_outputs_0 & OUTPUT_CC_LED_OUT ? 1 : 0;
        global_vars.dcp_data_tx.CV_ACTIVE = global_vars.ioexp_outputs_0 & OUTPUT_CV_LED_OUT ? 1 : 0;
        global_vars.dcp_data_tx.OVP_FAULT = global_vars.ioexp_inputs_2 & INPUT_OVP_FAULT ? 0 : 1; // active low

        global_vars.dcp_data_tx.u_dac = global_vars.u_dac;
        global_vars.dcp_data_tx.i_dac = global_vars.i_dac;
        
        global_vars.dcp_data_tx.I2C_ERR = global_vars.dcp_data_tx.ioexp_diag_flags != 0;

		// ADC
        ADS131_Frame adc_frame;
		if (ADS131_ReadFrame(&adc, &adc_frame, 100) == HAL_OK) {
			global_vars.dcp_data_tx.u_mon = adc_frame.ch[0];
			global_vars.dcp_data_tx.i_mon = adc_frame.ch[1];
			global_vars.dcp_data_tx.u_set = adc_frame.ch[2];
			global_vars.dcp_data_tx.i_set = adc_frame.ch[3];
		}

		global_vars.spiDone = 0;
        if (HAL_SPI_TransmitReceive_DMA(&hspi1, (uint8_t *)&global_vars.dcp_data_tx, (uint8_t *)&global_vars.dcp_data_rx, sizeof(DCP_SPI_Comm_Packet)) == HAL_OK) {
            HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_RESET);
        } else {
            global_vars.spiDone = 3;
            HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
        }
	}
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

void dcp405_init(void) {
	active_led_init();

    ioexp_init();

    // ADC init
    if (ADS131_Init(&adc) != HAL_OK) {
        Error_Handler();
    }

    oe_off();
    set_current(0);
    set_voltage(0);

    spi_init();
}

void dcp405_tick(void) {
    active_led_tick();

    ioexp_tick();

    spi_tick();

    DP_tick();
}
