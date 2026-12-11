/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

#include <stdbool.h>
#include <assert.h>
#include <memory.h>

#include "board_rev.h"
#include "fw_layout.h"
#include "fw_update.h"
#include "sysmcu_protocol.h"
#include "coupling_relays.h"
#include "fan.h"
#include "firmware_info.h"
#include "fxl6408.h"
#include "mcu_temp.h"
#include "supervisor.h"
#include "version.h"

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

// Pins at different positions on R1B2 and R1B3, use these instead of the main.h
// defines, which are for R1B3. DIB_SHUTDOWN is DIB_SD_SYSMCU on R1B2.
#define DIB1_RESET_PORT (board_revision == BOARD_REV_R1B2 ? R1B2_DIB1_RESET_GPIO_Port : DIB1_RESET_GPIO_Port)
#define DIB1_RESET_PIN (board_revision == BOARD_REV_R1B2 ? R1B2_DIB1_RESET_Pin : DIB1_RESET_Pin)
#define DIB_SHUTDOWN_PORT (board_revision == BOARD_REV_R1B2 ? R1B2_DIB_SD_SYSMCU_GPIO_Port : DIB_SHUTDOWN_GPIO_Port)
#define DIB_SHUTDOWN_PIN (board_revision == BOARD_REV_R1B2 ? R1B2_DIB_SD_SYSMCU_Pin : DIB_SHUTDOWN_Pin)
#define USBC_CONN_DET_PORT (board_revision == BOARD_REV_R1B2 ? R1B2_USBC_CONN_DET_GPIO_Port : USBC_CONN_DET_GPIO_Port)
#define USBC_CONN_DET_PIN (board_revision == BOARD_REV_R1B2 ? R1B2_USBC_CONN_DET_Pin : USBC_CONN_DET_Pin)

// R1B3 power switch: POWER_SW level in OFF position, and how long it must stay
// there
#define POWER_SW_OFF_LEVEL GPIO_PIN_SET
#define POWER_SW_OFF_DEBOUNCE_MS 100

// R1B2 power button: how long it must be pressed
#define POWER_BUTTON_PRESS_MS 1000

// the CM5 power button is pressed twice: without a desktop the first one powers
// off Linux, on the Raspberry Pi desktop the first one opens the shutdown
// dialog and the second one powers off
#define CM5_BUTTON_PRESS_MS 150
#define CM5_BUTTON_PAUSE_MS 2000

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
ADC_HandleTypeDef hadc1;

I2C_HandleTypeDef hi2c1;

RTC_HandleTypeDef hrtc;

SPI_HandleTypeDef hspi1;
SPI_HandleTypeDef hspi2;
DMA_HandleTypeDef hdma_spi1_rx;
DMA_HandleTypeDef hdma_spi1_tx;

TIM_HandleTypeDef htim1;
TIM_HandleTypeDef htim3;

/* USER CODE BEGIN PV */

// detected at startup, see board_rev.h
static uint8_t board_revision = BOARD_REV_DEFAULT;
static bool board_revision_known;

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_RTC_Init(void);
static void MX_ADC1_Init(void);
static void MX_I2C1_Init(void);
static void MX_SPI1_Init(void);
static void MX_TIM1_Init(void);
static void MX_TIM3_Init(void);
static void MX_SPI2_Init(void);
/* USER CODE BEGIN PFP */

static void MX_GPIO_Init_R1B2(void);

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

void beep(int n) {
	for (int i = 0; i < n; i++) {
	  HAL_GPIO_WritePin(SPKR_OUT_GPIO_Port, SPKR_OUT_Pin, GPIO_PIN_SET);
	  HAL_Delay(100);
	  HAL_GPIO_WritePin(SPKR_OUT_GPIO_Port, SPKR_OUT_Pin, GPIO_PIN_RESET);
    if (i < n - 1) {
	    HAL_Delay(100);
    }
	}
}

void long_beep(uint32_t duration) {
  HAL_GPIO_WritePin(SPKR_OUT_GPIO_Port, SPKR_OUT_Pin, GPIO_PIN_SET);
  HAL_Delay(duration);
  HAL_GPIO_WritePin(SPKR_OUT_GPIO_Port, SPKR_OUT_Pin, GPIO_PIN_RESET);
}


////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

void enter_shutdown(void)
{
    /* 1. Choose a wakeup source — PA0 (WKUP1) rising edge */
    //HAL_PWR_EnableWakeUpPin(PWR_WAKEUP_PIN1);

    /* 2. Clear any stale wakeup flags (required before entering) */
    __HAL_PWR_CLEAR_FLAG(PWR_FLAG_WUF1);
    /* If you enabled multiple pins, clear all of them */
    // __HAL_PWR_CLEAR_FLAG(PWR_FLAG_WUF2 | PWR_FLAG_WUF4 | PWR_FLAG_WUF5 | PWR_FLAG_WUF6);

    /* 3. Enter Shutdown — this call does not return */
    HAL_PWREx_EnterSHUTDOWNMode();

    /* Should never reach here */
    while (1);
}

// R1B2: power button (active low), true while it is pressed for 1 s or longer.
// Not for the press that has switched the power on, it must be released first.
static bool power_button_pressed(void) {
	static bool released;
	static uint32_t released_tick;

	if (HAL_GPIO_ReadPin(R1B2_POWER_SW_GPIO_Port, R1B2_POWER_SW_Pin)) {
		released = true;
		released_tick = HAL_GetTick();
		return false;
	}
	return released && HAL_GetTick() - released_tick >= POWER_BUTTON_PRESS_MS;
}

// R1B3: power switch, true while it is in OFF position. Checks the state, not
// the change, so it is also true when the switch is OFF at startup.
static bool power_switch_off(void) {
	static uint32_t on_tick;

	if (HAL_GPIO_ReadPin(POWER_SW_GPIO_Port, POWER_SW_Pin) != POWER_SW_OFF_LEVEL) {
		on_tick = HAL_GetTick();
		return false;
	}
	return HAL_GetTick() - on_tick >= POWER_SW_OFF_DEBOUNCE_MS;
}

// The hardware holds the power while the button is pressed (R1B2, also by its
// test jumper) or the switch is ON (R1B3).
static bool power_can_be_cut(void) {
	if (board_revision == BOARD_REV_R1B2) {
		return HAL_GPIO_ReadPin(R1B2_POWER_SW_GPIO_Port, R1B2_POWER_SW_Pin) == GPIO_PIN_SET;
	}
	return power_switch_off();
}

// SYSMCU no longer holds the power, the switch (or button) still can
static void soft_pwr_off(void) {
	if (board_revision == BOARD_REV_R1B2) {
		HAL_GPIO_WritePin(R1B2_SOFT_PWR_GPIO_Port, R1B2_SOFT_PWR_Pin, GPIO_PIN_RESET);
	} else {
		HAL_GPIO_WritePin(SOFT_PWR_GPIO_Port, SOFT_PWR_Pin, GPIO_PIN_RESET);
	}
}

static void cut_power(void) {
	if (board_revision == BOARD_REV_R1B2) {
		GPIO_InitTypeDef GPIO_InitStruct = {0};

		GPIO_InitStruct.Pin = R1B2_POWER_SW_Pin;
		GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
		GPIO_InitStruct.Pull = GPIO_NOPULL;
		GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
		HAL_GPIO_Init(R1B2_POWER_SW_GPIO_Port, &GPIO_InitStruct);

		HAL_GPIO_WritePin(R1B2_POWER_SW_GPIO_Port, R1B2_POWER_SW_Pin, GPIO_PIN_SET);
	}
	soft_pwr_off();

	enter_shutdown();
}

// The CM5 power button (CM5_PWR_ON, low is pressed).
static int cm5_button_steps;
static uint32_t cm5_button_tick;

static void cm5_button_set_step(int steps) {
	cm5_button_steps = steps;
	cm5_button_tick = HAL_GetTick();
	HAL_GPIO_WritePin(CM5_PWR_ON_GPIO_Port, CM5_PWR_ON_Pin, steps % 2 != 0 ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

static void cm5_button_press(void) {
	// pressed, released, pressed, released
	cm5_button_set_step(3);
}

static void cm5_button_tick_handler(void) {
	if (cm5_button_steps > 0 && HAL_GetTick() - cm5_button_tick >= (cm5_button_steps % 2 != 0 ? CM5_BUTTON_PRESS_MS : CM5_BUTTON_PAUSE_MS)) {
		cm5_button_set_step(cm5_button_steps - 1);
	}
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// TLE75008ESD High-Side Switch Driver
// NOTE: SPI2 must be configured with SPI_DATASIZE_8BIT in CubeMX (currently 4BIT)

#if 1

#define TLE75008_PWR_SSTART  (1 << 2)
#define TLE75008_PWR_DIRECT  (1 << 3)
#define TLE75008_OUT6  (1 << 6)
#define TLE75008_OUT7  (1 << 7)

static uint8_t tle75008_outputs = 0;

void tle75008_write(uint8_t outputs) {
    // TLE75008ESD 16-bit SPI frame: write OUT register
    // Byte0: 0x80 = write(10) + ADDR0(0000) + ADDR1(00)
    // Byte1: output bitmask (bit n = 1 -> OUTn ON)
    uint8_t data[2] = { 0x80, outputs };

    HAL_GPIO_WritePin(RELAY_CS_GPIO_Port, RELAY_CS_Pin, GPIO_PIN_RESET);

    HAL_SPI_Transmit(&hspi2, data, sizeof(data), 10);

    HAL_GPIO_WritePin(RELAY_CS_GPIO_Port, RELAY_CS_Pin, GPIO_PIN_SET);

    tle75008_outputs = outputs;
}

void tle75008_reset(void) {
    // TLE75008ESD 16-bit SPI frame: write HWCR register (ADDR0=0011, ADDR1=00)
    // Byte0: 0x8C = write(10) + ADDR0(0011) + ADDR1(00)
    // Byte1: HWCR.ACT=0, HWCR.RST=1 (bit6, self-clearing), HWCR.PAR=0000
    uint8_t data[2] = { 0x8C, 0x40 };

    HAL_GPIO_WritePin(RELAY_CS_GPIO_Port, RELAY_CS_Pin, GPIO_PIN_RESET);

    HAL_SPI_Transmit(&hspi2, data, sizeof(data), 10);

    HAL_GPIO_WritePin(RELAY_CS_GPIO_Port, RELAY_CS_Pin, GPIO_PIN_SET);

    // Reset also clears the OUT register (all outputs OFF)
    tle75008_outputs = 0;
}

bool tle75008_test_comm(void) {
    // TLE75008ESD 16-bit SPI frame: read INST register (ADDR0=0001, ADDR1=10)
    // Byte0: 0x46 = read(01) + ADDR0(0001) + ADDR1(10), Byte1: don't care
    // The chip answers a read request only with the *next* transmission, so
    // the command is sent twice: the 2nd transfer's response belongs to the 1st.
    // A valid register-content response starts with "10" followed by the
    // echoed address (0001 10), i.e. byte0 == 0x86.
    uint8_t tx[2] = { 0x46, 0x02 };
    uint8_t rx[2] = { 0 };

    HAL_GPIO_WritePin(RELAY_CS_GPIO_Port, RELAY_CS_Pin, GPIO_PIN_RESET);
    HAL_SPI_Transmit(&hspi2, tx, sizeof(tx), 10);
    HAL_GPIO_WritePin(RELAY_CS_GPIO_Port, RELAY_CS_Pin, GPIO_PIN_SET);

    HAL_GPIO_WritePin(RELAY_CS_GPIO_Port, RELAY_CS_Pin, GPIO_PIN_RESET);
    HAL_StatusTypeDef res = HAL_SPI_TransmitReceive(&hspi2, tx, rx, sizeof(tx), 10);
    HAL_GPIO_WritePin(RELAY_CS_GPIO_Port, RELAY_CS_Pin, GPIO_PIN_SET);

    return res == HAL_OK && rx[0] == 0x86;
}

#endif

////////////////////////////////////////////////////////////////////////////////
// The relays of the mainboard: the AC power relays of the modules (soft start
// and direct) and the coupling relays. r1B1, r1B2 and r1B3 drive them with the
// TLE75008 (SPI2), r1B4 with the FXL6408 (I2C1, fxl6408.h). Both have the same
// bits: TLE75008_PWR_* for the power relays, COUPLING_RELAY_* of
// coupling_relays.h for the coupling relays. OUT7 of the TLE75008 is CM5_CTRL
// on R1B2.

static_assert(TLE75008_PWR_SSTART == FXL6408_RELAY_PWR_SSTART && TLE75008_PWR_DIRECT == FXL6408_RELAY_PWR_DIRECT,
	"the power relays are not the same bits of the TLE75008 and the FXL6408");
static_assert((COUPLING_RELAYS_ALL & (TLE75008_PWR_SSTART | TLE75008_PWR_DIRECT | TLE75008_OUT7)) == 0,
	"a coupling relay is on the bit of another output");

// the relay driver answered at the start
static bool relays_ok;
// TLE75008_PWR_* (and TLE75008_OUT7)
static uint8_t relays_power;
// COUPLING_RELAY_*
static uint8_t relays_coupling;

static void relays_init(void) {
	if (board_revision == BOARD_REV_R1B4) {
		relays_ok = fxl6408_init();
	} else {
		// software reset at startup (clears SPI registers / all outputs OFF)
		tle75008_reset();
		relays_ok = tle75008_test_comm();
	}

	// signal failure with 2 extra beeps
	if (!relays_ok) {
		beep(2);
	}
}

static void relays_write(void) {
	if (board_revision == BOARD_REV_R1B4) {
		fxl6408_write(relays_power | relays_coupling);
	} else {
		tle75008_write(relays_power | relays_coupling);
	}
}

// True when the driver has the relays of the last write (the FXL6408 retries
// a failed write).
static bool relays_written(void) {
	return board_revision != BOARD_REV_R1B4 || fxl6408_written();
}

// TLE75008_PWR_* and TLE75008_OUT7, the coupling relays stay as they are
static void power_relays_write(uint8_t outputs) {
	relays_power = outputs & (TLE75008_PWR_SSTART | TLE75008_PWR_DIRECT | TLE75008_OUT7);
	relays_write();
}

// COUPLING_RELAY_*, the power relays stay as they are
static void coupling_relays_write(uint8_t relays) {
	relays_coupling = relays & COUPLING_RELAYS_ALL;
	relays_write();
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// USB HUB programming

#define USB_HUB_ADDRESS (0x2D << 1) // 0x5A

int usb_hub_write(uint8_t *pData, uint16_t Size) {
	return HAL_I2C_Master_Transmit(&hi2c1, USB_HUB_ADDRESS, pData, Size, 100) == HAL_OK ? 1 : 0;
  // return HAL_SMBUS_Master_Transmit_IT(&hsmbus1, USB_HUB_ADDRESS, pData, Size, 100) == HAL_OK ? 1 : 0;

}

int usb_hub_read(uint8_t *pData, uint16_t Size) {
	return HAL_I2C_Master_Receive(&hi2c1, USB_HUB_ADDRESS, pData, Size, 100) == HAL_OK ? 1 : 0;
  // return HAL_SMBUS_Master_Receive_IT(&hsmbus1, USB_HUB_ADDRESS, pData, Size, 100) == HAL_OK ? 1 : 0;
}

int usb_hub_configuration_register_access_command(void) {
	{
		uint8_t data[] = {
		  0x99,
		  0x37,
		  0x00
		};

		return usb_hub_write(data, sizeof(data));
	}
}

int usb_hub_configuration_1(void) {
	{
		uint8_t data[] = {
		  0xAA,
		  0x55,
		  0x00
		};

		return usb_hub_write(data, sizeof(data));
	}
}

int reset_device(void) {
  uint8_t data[] = {
	  0x99,
	  0x36,
	  0x00,
  };
  return usb_hub_write(data, sizeof(data));
}

int flex_connect(bool enable) {
	{
		uint8_t data[] = {
		  0x00, // Memory address 0000h
		  0x00,
		  0x05, // Number of bytes to write to memory
			  0x00, // Write configuration register
			  0x01, // Writing one data byte
			  0x31, // register 0x318E, CONNECT_CFG: FlexConnect Configuration Register
			  0x8E,
			  enable ? 0b00000001 : 0b00000000, // data, set FLEXCONNECT (bit 0)
		};

		if (!usb_hub_write(data, sizeof(data))) {
		  return 0;
		}
	}

	HAL_Delay(100);

	return usb_hub_configuration_register_access_command();
}

int usb_hub_read_register(uint16_t address) {
	{
		uint8_t data[] = {
		  0x00, // Memory address 0000h
		  0x00,
		  0x04, // Number of bytes to write to memory
			  0x01, // Read configuration register
			  0x01, // Reading one data byte
			  address >> 8,
			  address & 0xFF,
		};

		if (!usb_hub_write(data, sizeof(data))) {
		  return -1;
		}
	}

	HAL_Delay(100);

	if (!usb_hub_configuration_register_access_command()) {
		return -2;
	}

	{
		uint8_t data[] = {
		  0x00,
		  0x04,
		};

		if (!usb_hub_write(data, sizeof(data))) {
		  return -3;
		}
	}

	{
		uint8_t data[] = {
				0,
				0
		};

		if (!usb_hub_read(data, sizeof(data))) {
		  return -4;
		}

		return data[1];
	}
}

uint8_t usb_hub_get_flex_connect(void) {
	int result = usb_hub_read_register(0x318E);
	if (result < 0) return 0xFF;
	return (uint8_t)result;
}

uint8_t usb_hub_get_dev_rev(void) {
	int result = usb_hub_read_register(0x0800);
	if (result < 0) return 0xFF;
	return (uint8_t)result;
}

int exit_configuration(void) {
  uint8_t data[] = {
	  0xAA,
	  0x56,
	  0x00,
  };
  return usb_hub_write(data, sizeof(data));
}

bool usb_hub_setup(void) {
	// reset usb hub
	if (reset_device()) beep(1);
	else { beep(2); return false; }

	HAL_Delay(1000);

	// exit configuration
	if (exit_configuration()) beep(1);
	else { beep(2); return false; }

	HAL_Delay(1000);

	//flex_connect(true);

	long_beep(1000);

	return true;
}

bool usb_hub_quick_setup(void) {
	// exit configuration
	if (exit_configuration()) beep(1);
	else { beep(2); return false; }

	HAL_Delay(1000);
	long_beep(1000);
	return true;
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

void flex_cmd_toggle(void) {
	static bool flex_cmd;

	flex_cmd = !flex_cmd;
	HAL_GPIO_WritePin(FLEX_CMD_GPIO_Port, FLEX_CMD_Pin, flex_cmd ? GPIO_PIN_SET : GPIO_PIN_RESET);

#if 0
  // CM5_BOOT0 is an input until FLEX_CMD goes HIGH for the first time, from then
  // on it is an output with the inverse of the FLEX_CMD level.

  static bool cm5_boot0_is_output;

  // level is set first, so the pin doesn't glitch when it becomes an output
	HAL_GPIO_WritePin(CM5_BOOT0_GPIO_Port, CM5_BOOT0_Pin, flex_cmd ? GPIO_PIN_RESET : GPIO_PIN_SET);

	if (!cm5_boot0_is_output) {
		GPIO_InitTypeDef GPIO_InitStruct = {0};

		GPIO_InitStruct.Pin = CM5_BOOT0_Pin;
		GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
		GPIO_InitStruct.Pull = GPIO_NOPULL;
		GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
		HAL_GPIO_Init(CM5_BOOT0_GPIO_Port, &GPIO_InitStruct);

		cm5_boot0_is_output = true;
	}
#endif
}

// The encoder makes a full A/B cycle per detent and TIM3 (encoder mode TI1)
// counts both edges of A.
#define ENCODER_COUNTS_PER_DETENT 2

int32_t encoder_value_delta;
bool encoder_sw;

void encoder_tick(void) {
	  // Encoder switch test with debounce
	  {
		  static uint32_t debounce_tick = 0;
		  static uint8_t last_stable = 1; // assume released (active LOW)

		  uint8_t raw = HAL_GPIO_ReadPin(ENC_SW_GPIO_Port, ENC_SW_Pin);
		  uint32_t now = HAL_GetTick();

		  if (raw != last_stable) {
			  if (debounce_tick == 0) {
				  debounce_tick = now;
			  } else if (now - debounce_tick >= 20) {
				  last_stable = raw;
				  debounce_tick = 0;

          encoder_sw = last_stable ? false : true;

          if (encoder_sw) {
//            flex_cmd_toggle();
//            beep(1);
          }
			  }
		  } else {
			  debounce_tick = 0;
		  }
	  }

	  // Encoder: the delta is sent in detents. A detent counts when the knob
	  // reaches the next detent, a knob stopped between two detents sends nothing.
	  {
		  static int16_t detent_enc = 0; // TIM3 counter at the last detent
		  int16_t enc = (int16_t)__HAL_TIM_GET_COUNTER(&htim3);
		  int16_t detents = (int16_t)(enc - detent_enc) / ENCODER_COUNTS_PER_DETENT;
		  if (detents != 0) {
			  detent_enc += detents * ENCODER_COUNTS_PER_DETENT;
			  encoder_value_delta += detents;
		  }
	  }
}

void usbc_conn_det_tick(void) {
	// USBC_CONN_DET debounce: beep 3 times on change (connect event)
	static uint32_t debounce_tick = 0;
	static uint8_t last_stable = 0;

	uint8_t raw = HAL_GPIO_ReadPin(USBC_CONN_DET_PORT, USBC_CONN_DET_PIN);
	uint32_t now = HAL_GetTick();

	if (raw != last_stable) {
		if (debounce_tick == 0) {
			debounce_tick = now;
		} else if (now - debounce_tick >= 20) {
      beep(3);
			last_stable = raw;
			debounce_tick = 0;
		}
	} else {
		debounce_tick = 0;
	}
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

// DIB RESET
static void dib_reset_pulse(void) {
  HAL_GPIO_WritePin(DIB1_RESET_PORT, DIB1_RESET_PIN, GPIO_PIN_RESET);
	HAL_GPIO_WritePin(DIB2_RESET_GPIO_Port, DIB2_RESET_Pin, GPIO_PIN_RESET);
	HAL_GPIO_WritePin(DIB3_RESET_GPIO_Port, DIB3_RESET_Pin, GPIO_PIN_RESET);
	HAL_GPIO_WritePin(DIB4_RESET_GPIO_Port, DIB4_RESET_Pin, GPIO_PIN_RESET);
	HAL_GPIO_WritePin(DIB5_RESET_GPIO_Port, DIB5_RESET_Pin, GPIO_PIN_RESET);

  HAL_Delay(50);

  HAL_GPIO_WritePin(DIB1_RESET_PORT, DIB1_RESET_PIN, GPIO_PIN_SET);
	HAL_GPIO_WritePin(DIB2_RESET_GPIO_Port, DIB2_RESET_Pin, GPIO_PIN_SET);
	HAL_GPIO_WritePin(DIB3_RESET_GPIO_Port, DIB3_RESET_Pin, GPIO_PIN_SET);
	HAL_GPIO_WritePin(DIB4_RESET_GPIO_Port, DIB4_RESET_Pin, GPIO_PIN_SET);
	HAL_GPIO_WritePin(DIB5_RESET_GPIO_Port, DIB5_RESET_Pin, GPIO_PIN_SET);
}

void dib_reset(void) {
  HAL_GPIO_WritePin(DIB_SHUTDOWN_PORT, DIB_SHUTDOWN_PIN, GPIO_PIN_SET);

  HAL_Delay(50);

  dib_reset_pulse();
}

// DIB BOOT0
static const struct {
	GPIO_TypeDef *port;
	uint16_t pin;
} dib_boot0[] = {
	{ DIB1_BOOT0_GPIO_Port, DIB1_BOOT0_Pin },
	{ DIB2_BOOT0_GPIO_Port, DIB2_BOOT0_Pin },
	{ DIB3_BOOT0_GPIO_Port, DIB3_BOOT0_Pin },
	{ DIB4_BOOT0_GPIO_Port, DIB4_BOOT0_Pin },
	{ DIB5_BOOT0_GPIO_Port, DIB5_BOOT0_Pin },
};

// DIBx_BOOT0 pins are inputs with pull-up after the GPIO initialization. A module
// has 10K pull-down on BOOT0, so the pin is HIGH only if the slot is empty. Must
// be called before dib_reset(): the pull-up against the pull-down is about 0.7 V
// on BOOT0, too high to be a safe LOW for STM32F4 (max. 0.43 V), so it is removed
// from the slots with a module. Returns a bit per slot, set if the slot is empty.
static uint32_t dib_detect_empty_slots(void) {
	uint32_t empty_slots = 0;

	for (size_t i = 0; i < sizeof(dib_boot0) / sizeof(dib_boot0[0]); i++) {
		if (HAL_GPIO_ReadPin(dib_boot0[i].port, dib_boot0[i].pin) == GPIO_PIN_SET) {
			empty_slots |= 1UL << i;
		} else {
			GPIO_InitTypeDef GPIO_InitStruct = {0};

			GPIO_InitStruct.Pin = dib_boot0[i].pin;
			GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
			GPIO_InitStruct.Pull = GPIO_NOPULL;
			HAL_GPIO_Init(dib_boot0[i].port, &GPIO_InitStruct);
		}
	}

	return empty_slots;
}

// DIBx_BOOT0 pin is an input until the first write. Level is set first, so the
// pin doesn't glitch when it becomes an output.
static void dib_boot0_write(size_t slot_index, GPIO_PinState state) {
	GPIO_InitTypeDef GPIO_InitStruct = {0};

	HAL_GPIO_WritePin(dib_boot0[slot_index].port, dib_boot0[slot_index].pin, state);

	GPIO_InitStruct.Pin = dib_boot0[slot_index].pin;
	GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
	GPIO_InitStruct.Pull = GPIO_NOPULL;
	GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
	HAL_GPIO_Init(dib_boot0[slot_index].port, &GPIO_InitStruct);
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// EEPROM

// Returns the board_revs[] index of the revision whose EEPROM answers, or -1.
static int probe_eeprom(void) {
	for (int attempt = 0; attempt < BOARD_DETECT_ATTEMPTS; attempt++) {
		for (size_t i = 0; i < BOARD_REVS_COUNT; i++) {
			if (HAL_I2C_IsDeviceReady(&hi2c1, board_revs[i].eeprom_address << 1, 1, 10) == HAL_OK) {
				return i;
			}
		}
		HAL_Delay(1);
	}
	return -1;
}

// Called before the GPIO initialization, which depends on the revision.
static void detect_board_revision(void) {
	MX_I2C1_Init();
	int i = probe_eeprom();
	// initialized again with the rest of the peripherals
	HAL_I2C_DeInit(&hi2c1);

	if (i >= 0) {
		board_revision = board_revs[i].revision;
		board_revision_known = true;
	}
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////////
// Coupling relays (coupling_relays.h): the CM5 sends the combination it wants
// in every frame (SYSMCU_Data coupling_relays_request), SYSMCU refuses a
// forbidden one and switches through "all off" with a dead time. When the
// relay driver doesn't answer at the start, SYSMCU_COUPLING_STATUS_SUPPORTED
// is not set and BB3+ refuses the couplings.

static bool coupling_relays_supported;
static coupling_relays_t coupling_relays;
static bool coupling_relays_refused;

// after relays_init
static void coupling_init(void) {
	coupling_relays_supported = relays_ok;
	// K3C has the contacts swapped up to r1B3 (pins 21 and 22), fixed in r1B4
	coupling_relays_init(&coupling_relays, board_revision == BOARD_REV_R1B4 ? 0 : COUPLING_BOARD_K3C_SWAPPED);
}

static void coupling_on_request(uint32_t request) {
	if (!coupling_relays_supported || request == coupling_relays.target) {
		return;
	}
	coupling_relays_refused = coupling_relays_request(&coupling_relays, (uint8_t)request, HAL_GetTick()) != COUPLING_RELAYS_OK;
}

static void coupling_tick(void) {
	if (!coupling_relays_supported) {
		return;
	}

	uint32_t now = HAL_GetTick();
	if (!relays_written()) {
		// the relays may still be at the combination before
		coupling_relays_hold(&coupling_relays, now);
		return;
	}

	if (coupling_relays_tick(&coupling_relays, now)) {
		coupling_relays_write(coupling_relays.output);
	}
}

static uint32_t coupling_status(void) {
	return (coupling_relays_supported ? SYSMCU_COUPLING_STATUS_SUPPORTED : 0) |
		(coupling_relays_supported && (coupling_relays.board & COUPLING_BOARD_K3C_SWAPPED) != 0 ? SYSMCU_COUPLING_STATUS_K3C_SWAPPED : 0) |
		(coupling_relays_busy(&coupling_relays) ? SYSMCU_COUPLING_STATUS_BUSY : 0) |
		(coupling_relays_refused ? SYSMCU_COUPLING_STATUS_REFUSED : 0) |
		(HAL_GPIO_ReadPin(DIB_FAULT_GPIO_Port, DIB_FAULT_Pin) == GPIO_PIN_RESET ? SYSMCU_COUPLING_STATUS_DIB_FAULT : 0);
}

////////////////////////////////////////////////////////////////////////////////
// Supervision of the host (supervisor.h)

static supervisor_t supervisor;

static supervisor_inputs_t supervisor_inputs(void) {
	supervisor_inputs_t inputs = {0};

	inputs.power_can_be_cut = power_can_be_cut();
	inputs.encoder_pressed = encoder_sw;

	if (board_revision == BOARD_REV_R1B2) {
		// CM5_LED_PWR of R1B2 can't be read, it is an output
		inputs.power_switch_off = power_button_pressed();
	} else {
		inputs.power_switch_off = power_switch_off();
		inputs.has_cm5_led = true;
		inputs.cm5_led = HAL_GPIO_ReadPin(CM5_LED_PWR_GPIO_Port, CM5_LED_PWR_Pin) == GPIO_PIN_SET;
	}

	return inputs;
}

static void standby(void) {
	// AC power of the modules off
	power_relays_write(0);
	coupling_on_request(0);
	// the CM5 is off: the power goes off as soon as the switch is OFF (the
	// button is released), the restart sets it again (bootloader)
	soft_pwr_off();
	beep(2);
}

// From the standby: starts the CM5 and then SYSMCU again.
static void restart(void) {
	HAL_GPIO_WritePin(CM5_PWR_ON_GPIO_Port, CM5_PWR_ON_Pin, GPIO_PIN_RESET);
	HAL_Delay(CM5_BUTTON_PRESS_MS);
	HAL_GPIO_WritePin(CM5_PWR_ON_GPIO_Port, CM5_PWR_ON_Pin, GPIO_PIN_SET);
	HAL_Delay(CM5_BUTTON_PRESS_MS);
	NVIC_SystemReset();
}

static void supervisor_main_tick(void) {
	supervisor_inputs_t inputs = supervisor_inputs();
	uint32_t actions = supervisor_tick(&supervisor, &inputs, HAL_GetTick());

	if (supervisor.standby) {
		// nothing to cool
		fan_on_request(0);
	}

	if ((actions & SUPERVISOR_ACTION_STANDBY) != 0) {
		standby();
	}

	if ((actions & SUPERVISOR_ACTION_RESTART) != 0) {
		restart();
	}

	if ((actions & SUPERVISOR_ACTION_RESET_MODULES) != 0) {
		dib_reset_pulse();
		coupling_on_request(0);
		beep(3);
	}

	if ((actions & SUPERVISOR_ACTION_PRESS_CM5_BUTTON) != 0) {
		if (board_revision == BOARD_REV_R1B2) {
			// CM5_CTRL (OUT7): while it is high CM5_PWR_BTN is blocked
			power_relays_write(TLE75008_PWR_DIRECT);
		}
		cm5_button_press();
	}

	if ((actions & SUPERVISOR_ACTION_BEEP) != 0) {
		beep(1);
	}

	if ((actions & SUPERVISOR_ACTION_CUT_POWER) != 0) {
		cut_power();
	}

	cm5_button_tick_handler();
}

static uint32_t get_board_revision(void) {
	if (!board_revision_known) {
		return SYSMCU_BOARD_REVISION_UNKNOWN;
	}
	switch (board_revision) {
	case BOARD_REV_R1B2:
		return SYSMCU_BOARD_REVISION_R1B2;
	case BOARD_REV_R1B3:
		return SYSMCU_BOARD_REVISION_R1B3;
	case BOARD_REV_R1B4:
		return SYSMCU_BOARD_REVISION_R1B4;
	default:
		return SYSMCU_BOARD_REVISION_UNKNOWN;
	}
}

////////////////////////////////////////////////////////////////////////////////

static int g_spiDone = 1;

static uint32_t complete_cnt;
static uint32_t error_cnt;

void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi) {
	if (hspi == &hspi1) {
		HAL_GPIO_WritePin(SYSMCU_IRQ_GPIO_Port, SYSMCU_IRQ_Pin, GPIO_PIN_SET);
		g_spiDone = 2;
		complete_cnt++;
	}
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi) {
	if (hspi == &hspi1) {
		HAL_GPIO_WritePin(SYSMCU_IRQ_GPIO_Port, SYSMCU_IRQ_Pin, GPIO_PIN_SET);
		g_spiDone = 3;
		error_cnt++;
	}
}

SYSMCU_Frame sysmcu_data_tx;
SYSMCU_Frame sysmcu_data_rx;

void spi_init(void) {
	sysmcu_data_tx.data.dib_empty_slots = dib_detect_empty_slots();
}

static void handle_data_frame(SYSMCU_Data *rx) {
	coupling_on_request(rx->coupling_relays_request);

	if ((rx->fan_request & SYSMCU_FAN_REQUEST_SET) != 0) {
		fan_on_request(rx->fan_request & SYSMCU_FAN_REQUEST_LEVEL);
	}

	if ((rx->action & SYSMCU_ACTION_DIB1_RESET_HIGH) != 0) {
		HAL_GPIO_WritePin(DIB1_RESET_PORT, DIB1_RESET_PIN, GPIO_PIN_SET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB1_RESET_LOW) != 0) {
		HAL_GPIO_WritePin(DIB1_RESET_PORT, DIB1_RESET_PIN, GPIO_PIN_RESET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB1_BOOT0_HIGH) != 0) {
		dib_boot0_write(0, GPIO_PIN_SET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB1_BOOT0_LOW) != 0) {
		dib_boot0_write(0, GPIO_PIN_RESET);
	}

	if ((rx->action & SYSMCU_ACTION_DIB2_RESET_HIGH) != 0) {
		HAL_GPIO_WritePin(DIB2_RESET_GPIO_Port, DIB2_RESET_Pin, GPIO_PIN_SET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB2_RESET_LOW) != 0) {
		HAL_GPIO_WritePin(DIB2_RESET_GPIO_Port, DIB2_RESET_Pin, GPIO_PIN_RESET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB2_BOOT0_HIGH) != 0) {
		dib_boot0_write(1, GPIO_PIN_SET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB2_BOOT0_LOW) != 0) {
		dib_boot0_write(1, GPIO_PIN_RESET);
	}

	if ((rx->action & SYSMCU_ACTION_DIB3_RESET_HIGH) != 0) {
		HAL_GPIO_WritePin(DIB3_RESET_GPIO_Port, DIB3_RESET_Pin, GPIO_PIN_SET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB3_RESET_LOW) != 0) {
		HAL_GPIO_WritePin(DIB3_RESET_GPIO_Port, DIB3_RESET_Pin, GPIO_PIN_RESET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB3_BOOT0_HIGH) != 0) {
		dib_boot0_write(2, GPIO_PIN_SET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB3_BOOT0_LOW) != 0) {
		dib_boot0_write(2, GPIO_PIN_RESET);
	}

	if ((rx->action & SYSMCU_ACTION_DIB4_RESET_HIGH) != 0) {
		HAL_GPIO_WritePin(DIB4_RESET_GPIO_Port, DIB4_RESET_Pin, GPIO_PIN_SET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB4_RESET_LOW) != 0) {
		HAL_GPIO_WritePin(DIB4_RESET_GPIO_Port, DIB4_RESET_Pin, GPIO_PIN_RESET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB4_BOOT0_HIGH) != 0) {
		dib_boot0_write(3, GPIO_PIN_SET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB4_BOOT0_LOW) != 0) {
		dib_boot0_write(3, GPIO_PIN_RESET);
	}

	if ((rx->action & SYSMCU_ACTION_DIB5_RESET_HIGH) != 0) {
		HAL_GPIO_WritePin(DIB5_RESET_GPIO_Port, DIB5_RESET_Pin, GPIO_PIN_SET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB5_RESET_LOW) != 0) {
		HAL_GPIO_WritePin(DIB5_RESET_GPIO_Port, DIB5_RESET_Pin, GPIO_PIN_RESET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB5_BOOT0_HIGH) != 0) {
		dib_boot0_write(4, GPIO_PIN_SET);
	}
	if ((rx->action & SYSMCU_ACTION_DIB5_BOOT0_LOW) != 0) {
		dib_boot0_write(4, GPIO_PIN_RESET);
	}
}

void spi_tick(void) {
	if (g_spiDone) {
		// set if the next TX frame is a reply to a firmware update command
		bool fw_reply_pending = false;
		SYSMCU_FwReply fw_reply;

		if (g_spiDone == 2) {
			bool is_data_frame = sysmcu_data_rx.data.tag == SYSMCU_TAG;
			if (is_data_frame || sysmcu_data_rx.fw.tag == SYSMCU_FW_TAG) {
				supervisor_inputs_t inputs = supervisor_inputs();
				supervisor_on_frame(&supervisor, is_data_frame, sysmcu_data_rx.data.host_flags, &inputs, HAL_GetTick());
			}

			if (is_data_frame) {
				handle_data_frame(&sysmcu_data_rx.data);
			} else if (sysmcu_data_rx.fw.tag == SYSMCU_FW_TAG) {
				fw_update_handle(&sysmcu_data_rx.fw, &fw_reply);
				fw_reply_pending = true;
			}

			g_spiDone = 1;
		} else if (g_spiDone == 3) {
			HAL_SPI_Abort(&hspi1);
			g_spiDone = 1;
		}

		if (fw_reply_pending) {
			// overwrites only the 16 byte header, the rest of the data frame is preserved
			sysmcu_data_tx.fw_reply = fw_reply;
		} else {
			sysmcu_data_tx.data.tag = SYSMCU_TAG;

			sysmcu_data_tx.data.encoder_value_delta = encoder_value_delta;
			encoder_value_delta = 0;
			sysmcu_data_tx.data.encoder_sw = encoder_sw ? 1 : 0;
			sysmcu_data_tx.data.action = 0;
			sysmcu_data_tx.data.coupling_relays_request = 0;
			sysmcu_data_tx.data.coupling_relays = coupling_relays.output;
			sysmcu_data_tx.data.coupling_status = coupling_status();
			sysmcu_data_tx.data.fan_request = 0;
			sysmcu_data_tx.data.status = fan_status() |
				(mcu_temp_valid() ? SYSMCU_STATUS_TEMPERATURE_VALID : 0) |
				(supervisor_is_power_off(&supervisor) ? SYSMCU_STATUS_POWER_OFF : 0);
			sysmcu_data_tx.data.fan_level = fan_level();
			sysmcu_data_tx.data.fan_rpm = fan_rpm();
			sysmcu_data_tx.data.temperature = mcu_temp_get();
			sysmcu_data_tx.data.firmware_version = SYSMCU_VERSION;
			sysmcu_data_tx.data.board_revision = get_board_revision();
			sysmcu_data_tx.data.host_flags = 0;
			sysmcu_data_tx.data.host_lost_count = supervisor.host_lost_count;
		}

		g_spiDone = 0;
		HAL_SPI_TransmitReceive_DMA(&hspi1, sysmcu_data_tx.raw, sysmcu_data_rx.raw, SYSMCU_FRAME_SIZE);
		HAL_GPIO_WritePin(SYSMCU_IRQ_GPIO_Port, SYSMCU_IRQ_Pin, GPIO_PIN_RESET);
	}
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////


/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  // application is started by the bootloader, vector table is at FW_APP_ADDR
  SCB->VTOR = FW_APP_ADDR;

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  // MX_GPIO_Init() is for R1B3, so the generated code doesn't call it ("Do Not
  // Generate Function Call" in the .ioc)
  detect_board_revision();

  if (board_revision == BOARD_REV_R1B2) {
    MX_GPIO_Init_R1B2();
  } else {
    MX_GPIO_Init();
  }

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  // MX_GPIO_Init();
  MX_DMA_Init();
  MX_RTC_Init();
  MX_ADC1_Init();
  MX_I2C1_Init();
  MX_SPI1_Init();
  MX_TIM1_Init();
  MX_TIM3_Init();
  MX_SPI2_Init();
  /* USER CODE BEGIN 2 */

  relays_init();

  HAL_Delay(100);
  
#if 1
  // Soft start sequence for power relays
  power_relays_write(TLE75008_PWR_SSTART);
  HAL_Delay(700);
  power_relays_write(TLE75008_PWR_SSTART | TLE75008_PWR_DIRECT);
  HAL_Delay(100);
  power_relays_write(TLE75008_PWR_DIRECT | TLE75008_OUT7);
#endif

  uint32_t soft_start_time = HAL_GetTick();

  // R1B2 only, removed in R1B3
  if (board_revision == BOARD_REV_R1B2) {
    HAL_GPIO_WritePin(R1B2_HUB_VBUS_EN_GPIO_Port, R1B2_HUB_VBUS_EN_Pin, GPIO_PIN_SET);
  }

  // 
  HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_2);
  uint32_t max = __HAL_TIM_GET_AUTORELOAD(&htim1);
  __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_2, 80 * max / 100);

  // I2C
#if 0
  uint8_t found_addr = 0;
  for (uint8_t addr = 0x08; addr < 0x78; addr++) {
      if (HAL_I2C_Master_Transmit(&hi2c1, addr << 1, NULL, 0, 10) == HAL_OK) {
          found_addr = addr; /* breakpoint here, check found_addr */
          HAL_Delay(found_addr ? : 0);
      }
  }
#endif

  // SMBus
#if 0
  HAL_StatusTypeDef smbus_status = HAL_SMBUS_IsDeviceReady(&hsmbus1, USB_HUB_ADDRESS, 5, 100);
  if (smbus_status == HAL_OK) {
	  HAL_Delay(1);
  } else {
	  HAL_Delay(2);
  }
#endif

  // USB HUB
#if 0
	while (1) {
		HAL_Delay(1000);
		if (usb_hub_setup()) {
			break;
		}
	}

  uint8_t dev_rev = usb_hub_get_dev_rev();
  HAL_Delay(dev_rev ? 1 : 2);
#endif

  // REAR_USB_TOP_EN is INPUT. R1B2 only, removed in R1B3
  if (board_revision == BOARD_REV_R1B2) {
    HAL_GPIO_WritePin(R1B2_REAR_USB_TOP_EN_GPIO_Port, R1B2_REAR_USB_TOP_EN_Pin, GPIO_PIN_SET);
  }

  // Encoder
  HAL_TIM_Encoder_Start(&htim3, TIM_CHANNEL_ALL);

  fan_init();

  mcu_temp_init();

  coupling_init();

  supervisor_init(&supervisor, HAL_GetTick());

  firmware_info_init();

  spi_init();

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */

  bool dib_reset_called = false;

  while (1)
  {

    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    if (!dib_reset_called && HAL_GetTick() - soft_start_time >= 500) {
      dib_reset();
      beep(2);
      dib_reset_called = true;
    }

    supervisor_main_tick();

    HAL_GPIO_WritePin(TEST_LED_GPIO_Port, TEST_LED_Pin, HAL_GetTick() % 700 < 350 ? GPIO_PIN_SET : GPIO_PIN_RESET);


      encoder_tick();

      usbc_conn_det_tick();

      fxl6408_tick();

      coupling_tick();

      fan_tick();

      mcu_temp_tick();

      spi_tick();

      fw_update_tick();

  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Configure LSE Drive Capability
  */
  HAL_PWR_EnableBkUpAccess();
  __HAL_RCC_LSEDRIVE_CONFIG(RCC_LSEDRIVE_LOW);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI|RCC_OSCILLATORTYPE_LSI
                              |RCC_OSCILLATORTYPE_LSE;
  RCC_OscInitStruct.LSEState = RCC_LSE_ON;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSIDiv = RCC_HSI_DIV1;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.LSIState = RCC_LSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = RCC_PLLM_DIV1;
  RCC_OscInitStruct.PLL.PLLN = 8;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = RCC_PLLQ_DIV4;
  RCC_OscInitStruct.PLL.PLLR = RCC_PLLR_DIV2;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
  HAL_RCC_MCOConfig(RCC_MCO1, RCC_MCO1SOURCE_LSE, RCC_MCODIV_1);
}

/**
  * @brief ADC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC1_Init(void)
{

  /* USER CODE BEGIN ADC1_Init 0 */

  /* USER CODE END ADC1_Init 0 */

  ADC_ChannelConfTypeDef sConfig = {0};

  /* USER CODE BEGIN ADC1_Init 1 */

  /* USER CODE END ADC1_Init 1 */

  /** Configure the global features of the ADC (Clock, Resolution, Data Alignment and number of conversion)
  */
  hadc1.Instance = ADC1;
  hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV2;
  hadc1.Init.Resolution = ADC_RESOLUTION_12B;
  hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  hadc1.Init.ScanConvMode = ADC_SCAN_DISABLE;
  hadc1.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
  hadc1.Init.LowPowerAutoWait = DISABLE;
  hadc1.Init.LowPowerAutoPowerOff = DISABLE;
  hadc1.Init.ContinuousConvMode = DISABLE;
  hadc1.Init.NbrOfConversion = 1;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
  hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
  hadc1.Init.DMAContinuousRequests = DISABLE;
  hadc1.Init.Overrun = ADC_OVR_DATA_PRESERVED;
  hadc1.Init.SamplingTimeCommon1 = ADC_SAMPLETIME_1CYCLE_5;
  hadc1.Init.SamplingTimeCommon2 = ADC_SAMPLETIME_1CYCLE_5;
  hadc1.Init.OversamplingMode = DISABLE;
  hadc1.Init.TriggerFrequencyMode = ADC_TRIGGER_FREQ_HIGH;
  if (HAL_ADC_Init(&hadc1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Regular Channel
  */
  sConfig.Channel = ADC_CHANNEL_TEMPSENSOR;
  sConfig.Rank = ADC_REGULAR_RANK_1;
  sConfig.SamplingTime = ADC_SAMPLINGTIME_COMMON_1;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN ADC1_Init 2 */

  /* USER CODE END ADC1_Init 2 */

}

/**
  * @brief I2C1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C1_Init(void)
{

  /* USER CODE BEGIN I2C1_Init 0 */

  /* USER CODE END I2C1_Init 0 */

  /* USER CODE BEGIN I2C1_Init 1 */

  /* USER CODE END I2C1_Init 1 */
  hi2c1.Instance = I2C1;
  hi2c1.Init.Timing = 0x10B17DB5;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.OwnAddress2Masks = I2C_OA2_NOMASK;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Analogue filter
  */
  if (HAL_I2CEx_ConfigAnalogFilter(&hi2c1, I2C_ANALOGFILTER_ENABLE) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Digital filter
  */
  if (HAL_I2CEx_ConfigDigitalFilter(&hi2c1, 0) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2C1_Init 2 */

  /* USER CODE END I2C1_Init 2 */

}

/**
  * @brief RTC Initialization Function
  * @param None
  * @retval None
  */
static void MX_RTC_Init(void)
{

  /* USER CODE BEGIN RTC_Init 0 */

  /* USER CODE END RTC_Init 0 */

  /* USER CODE BEGIN RTC_Init 1 */

  /* USER CODE END RTC_Init 1 */

  /** Initialize RTC Only
  */
  hrtc.Instance = RTC;
  hrtc.Init.HourFormat = RTC_HOURFORMAT_24;
  hrtc.Init.AsynchPrediv = 127;
  hrtc.Init.SynchPrediv = 255;
  hrtc.Init.OutPut = RTC_OUTPUT_DISABLE;
  hrtc.Init.OutPutRemap = RTC_OUTPUT_REMAP_NONE;
  hrtc.Init.OutPutPolarity = RTC_OUTPUT_POLARITY_HIGH;
  hrtc.Init.OutPutType = RTC_OUTPUT_TYPE_OPENDRAIN;
  hrtc.Init.OutPutPullUp = RTC_OUTPUT_PULLUP_NONE;
  if (HAL_RTC_Init(&hrtc) != HAL_OK)
  {
    Error_Handler();
  }

  /** Enable the reference Clock input
  */
  if (HAL_RTCEx_SetRefClock(&hrtc) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN RTC_Init 2 */

  /* USER CODE END RTC_Init 2 */

}

/**
  * @brief SPI1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI1_Init(void)
{

  /* USER CODE BEGIN SPI1_Init 0 */

  /* USER CODE END SPI1_Init 0 */

  /* USER CODE BEGIN SPI1_Init 1 */

  /* USER CODE END SPI1_Init 1 */
  /* SPI1 parameter configuration*/
  hspi1.Instance = SPI1;
  hspi1.Init.Mode = SPI_MODE_SLAVE;
  hspi1.Init.Direction = SPI_DIRECTION_2LINES;
  hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi1.Init.NSS = SPI_NSS_HARD_INPUT;
  hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi1.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_ENABLE;
  hspi1.Init.CRCPolynomial = 7;
  hspi1.Init.CRCLength = SPI_CRC_LENGTH_DATASIZE;
  hspi1.Init.NSSPMode = SPI_NSS_PULSE_DISABLE;
  if (HAL_SPI_Init(&hspi1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI1_Init 2 */

  /* USER CODE END SPI1_Init 2 */

}

/**
  * @brief SPI2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI2_Init(void)
{

  /* USER CODE BEGIN SPI2_Init 0 */

  /* USER CODE END SPI2_Init 0 */

  /* USER CODE BEGIN SPI2_Init 1 */

  /* USER CODE END SPI2_Init 1 */
  /* SPI2 parameter configuration*/
  hspi2.Instance = SPI2;
  hspi2.Init.Mode = SPI_MODE_MASTER;
  hspi2.Init.Direction = SPI_DIRECTION_2LINES;
  hspi2.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi2.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi2.Init.CLKPhase = SPI_PHASE_2EDGE;
  hspi2.Init.NSS = SPI_NSS_SOFT;
  hspi2.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_64;
  hspi2.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi2.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi2.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi2.Init.CRCPolynomial = 7;
  hspi2.Init.CRCLength = SPI_CRC_LENGTH_DATASIZE;
  hspi2.Init.NSSPMode = SPI_NSS_PULSE_DISABLE;
  if (HAL_SPI_Init(&hspi2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI2_Init 2 */

  /* USER CODE END SPI2_Init 2 */

}

/**
  * @brief TIM1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM1_Init(void)
{

  /* USER CODE BEGIN TIM1_Init 0 */

  /* USER CODE END TIM1_Init 0 */

  TIM_MasterConfigTypeDef sMasterConfig = {0};
  TIM_OC_InitTypeDef sConfigOC = {0};
  TIM_BreakDeadTimeConfigTypeDef sBreakDeadTimeConfig = {0};

  /* USER CODE BEGIN TIM1_Init 1 */

  /* USER CODE END TIM1_Init 1 */
  htim1.Instance = TIM1;
  htim1.Init.Prescaler = 0;
  htim1.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim1.Init.Period = 65535;
  htim1.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim1.Init.RepetitionCounter = 0;
  htim1.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_PWM_Init(&htim1) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterOutputTrigger2 = TIM_TRGO2_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim1, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sConfigOC.OCMode = TIM_OCMODE_PWM1;
  sConfigOC.Pulse = 0;
  sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
  sConfigOC.OCNPolarity = TIM_OCNPOLARITY_HIGH;
  sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
  sConfigOC.OCIdleState = TIM_OCIDLESTATE_RESET;
  sConfigOC.OCNIdleState = TIM_OCNIDLESTATE_RESET;
  if (HAL_TIM_PWM_ConfigChannel(&htim1, &sConfigOC, TIM_CHANNEL_2) != HAL_OK)
  {
    Error_Handler();
  }
  sBreakDeadTimeConfig.OffStateRunMode = TIM_OSSR_DISABLE;
  sBreakDeadTimeConfig.OffStateIDLEMode = TIM_OSSI_DISABLE;
  sBreakDeadTimeConfig.LockLevel = TIM_LOCKLEVEL_OFF;
  sBreakDeadTimeConfig.DeadTime = 0;
  sBreakDeadTimeConfig.BreakState = TIM_BREAK_DISABLE;
  sBreakDeadTimeConfig.BreakPolarity = TIM_BREAKPOLARITY_HIGH;
  sBreakDeadTimeConfig.BreakFilter = 0;
  sBreakDeadTimeConfig.BreakAFMode = TIM_BREAK_AFMODE_INPUT;
  sBreakDeadTimeConfig.Break2State = TIM_BREAK2_DISABLE;
  sBreakDeadTimeConfig.Break2Polarity = TIM_BREAK2POLARITY_HIGH;
  sBreakDeadTimeConfig.Break2Filter = 0;
  sBreakDeadTimeConfig.Break2AFMode = TIM_BREAK_AFMODE_INPUT;
  sBreakDeadTimeConfig.AutomaticOutput = TIM_AUTOMATICOUTPUT_DISABLE;
  if (HAL_TIMEx_ConfigBreakDeadTime(&htim1, &sBreakDeadTimeConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM1_Init 2 */

  /* USER CODE END TIM1_Init 2 */
  HAL_TIM_MspPostInit(&htim1);

}

/**
  * @brief TIM3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM3_Init(void)
{

  /* USER CODE BEGIN TIM3_Init 0 */

  /* USER CODE END TIM3_Init 0 */

  TIM_Encoder_InitTypeDef sConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM3_Init 1 */

  /* USER CODE END TIM3_Init 1 */
  htim3.Instance = TIM3;
  htim3.Init.Prescaler = 0;
  htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim3.Init.Period = 65535;
  htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  sConfig.EncoderMode = TIM_ENCODERMODE_TI1;
  sConfig.IC1Polarity = TIM_ICPOLARITY_RISING;
  sConfig.IC1Selection = TIM_ICSELECTION_DIRECTTI;
  sConfig.IC1Prescaler = TIM_ICPSC_DIV1;
  sConfig.IC1Filter = 0;
  sConfig.IC2Polarity = TIM_ICPOLARITY_RISING;
  sConfig.IC2Selection = TIM_ICSELECTION_DIRECTTI;
  sConfig.IC2Prescaler = TIM_ICPSC_DIV1;
  sConfig.IC2Filter = 0;
  if (HAL_TIM_Encoder_Init(&htim3, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM3_Init 2 */

  /* USER CODE END TIM3_Init 2 */

}

/**
  * Enable DMA controller clock
  */
static void MX_DMA_Init(void)
{

  /* DMA controller clock enable */
  __HAL_RCC_DMA1_CLK_ENABLE();

  /* DMA interrupt init */
  /* DMA1_Channel1_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Channel1_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(DMA1_Channel1_IRQn);
  /* DMA1_Channel2_3_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Channel2_3_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(DMA1_Channel2_3_IRQn);

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOF_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, DIB4_CSB_Pin|DIB5_CSB_Pin|WDG_OUT_Pin|DIB5_RESET_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(DIB1_CSB_GPIO_Port, DIB1_CSB_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(CM5_PWR_ON_GPIO_Port, CM5_PWR_ON_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOA, SPKR_OUT_Pin|WDG_SET_Pin|DIB2_RESET_Pin|DIB3_RESET_Pin
                          |DIB4_RESET_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, SOFT_PWR_Pin|SYSMCU_IRQ_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOB, DIB_SHUTDOWN_Pin|RELAY_CS_Pin|DIB2_CSB_Pin|DIB3_CSB_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOD, FLEX_CMD_Pin|DIB1_RESET_Pin|TEST_LED_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(DVID_PWR_ON_GPIO_Port, DVID_PWR_ON_Pin, GPIO_PIN_SET);

  /*Configure GPIO pins : DIB4_BOOT0_Pin DIB5_BOOT0_Pin DIB3_BOOT0_Pin */
  GPIO_InitStruct.Pin = DIB4_BOOT0_Pin|DIB5_BOOT0_Pin|DIB3_BOOT0_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pins : DIB4_CSB_Pin DIB5_CSB_Pin SOFT_PWR_Pin SYSMCU_IRQ_Pin
                           WDG_OUT_Pin DIB5_RESET_Pin */
  GPIO_InitStruct.Pin = DIB4_CSB_Pin|DIB5_CSB_Pin|SOFT_PWR_Pin|SYSMCU_IRQ_Pin
                          |WDG_OUT_Pin|DIB5_RESET_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pin : CM5_LED_PWR_Pin */
  GPIO_InitStruct.Pin = CM5_LED_PWR_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(CM5_LED_PWR_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : DIB1_CSB_Pin */
  GPIO_InitStruct.Pin = DIB1_CSB_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(DIB1_CSB_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : FAN_FAULT_Pin */
  GPIO_InitStruct.Pin = FAN_FAULT_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(FAN_FAULT_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : CM5_PWR_ON_Pin SPKR_OUT_Pin WDG_SET_Pin DIB2_RESET_Pin
                           DIB3_RESET_Pin DIB4_RESET_Pin */
  GPIO_InitStruct.Pin = CM5_PWR_ON_Pin|SPKR_OUT_Pin|WDG_SET_Pin|DIB2_RESET_Pin
                          |DIB3_RESET_Pin|DIB4_RESET_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : REAR_USB_TOP_FAULT_Pin */
  GPIO_InitStruct.Pin = REAR_USB_TOP_FAULT_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(REAR_USB_TOP_FAULT_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : DIB_SHUTDOWN_Pin RELAY_CS_Pin DIB2_CSB_Pin DIB3_CSB_Pin */
  GPIO_InitStruct.Pin = DIB_SHUTDOWN_Pin|RELAY_CS_Pin|DIB2_CSB_Pin|DIB3_CSB_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pins : DIB1_BOOT0_Pin DIB2_BOOT0_Pin */
  GPIO_InitStruct.Pin = DIB1_BOOT0_Pin|DIB2_BOOT0_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pins : SMBUS_ALERT_Pin DIB_FAULT_Pin USBC_CONN_DET_Pin USBC_IRQ_Pin */
  GPIO_InitStruct.Pin = SMBUS_ALERT_Pin|DIB_FAULT_Pin|USBC_CONN_DET_Pin|USBC_IRQ_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pin : CM5_BOOT0_Pin */
#if 0
  GPIO_InitStruct.Pin = CM5_BOOT0_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(CM5_BOOT0_GPIO_Port, &GPIO_InitStruct);
#endif

  /*Configure GPIO pin : RTC_OUT_Pin */
  GPIO_InitStruct.Pin = RTC_OUT_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  GPIO_InitStruct.Alternate = GPIO_AF0_MCO;
  HAL_GPIO_Init(RTC_OUT_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : ENC_SW_Pin */
  GPIO_InitStruct.Pin = ENC_SW_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(ENC_SW_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : DVID_PWR_FAULT_Pin USBC_ID_Pin FLEX_STATE_Pin */
  GPIO_InitStruct.Pin = DVID_PWR_FAULT_Pin|USBC_ID_Pin|FLEX_STATE_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /*Configure GPIO pin : POWER_SW_Pin */
  GPIO_InitStruct.Pin = POWER_SW_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(POWER_SW_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : FLEX_CMD_Pin DVID_PWR_ON_Pin DIB1_RESET_Pin TEST_LED_Pin */
  GPIO_InitStruct.Pin = FLEX_CMD_Pin|DVID_PWR_ON_Pin|DIB1_RESET_Pin|TEST_LED_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/**
  * @brief GPIO Initialization Function for R1B2. This is MX_GPIO_Init() as it
  *        was generated for R1B2, with CM5_BOOT0 as input. Only the pins
  *        which moved in R1B3 use the R1B2_* defines.
  * @param None
  * @retval None
  */
static void MX_GPIO_Init_R1B2(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOF_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, DIB1_CSB_Pin|DIB4_CSB_Pin|DIB5_CSB_Pin|WDG_OUT_Pin
                          |DIB5_RESET_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(R1B2_CM5_LED_PWR_GPIO_Port, R1B2_CM5_LED_PWR_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(CM5_PWR_ON_GPIO_Port, CM5_PWR_ON_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOA, SPKR_OUT_Pin|WDG_SET_Pin|DIB2_RESET_Pin|DIB3_RESET_Pin
                          |DIB4_RESET_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(SYSMCU_IRQ_GPIO_Port, SYSMCU_IRQ_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOB, R1B2_REAR_USB_TOP_EN_Pin|RELAY_CS_Pin|DIB2_CSB_Pin
                          |DIB3_CSB_Pin|R1B2_DIB_SD_SYSMCU_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(R1B2_SOFT_PWR_GPIO_Port, R1B2_SOFT_PWR_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOD, R1B2_HUB_VBUS_EN_Pin|FLEX_CMD_Pin|R1B2_DIB1_RESET_Pin|TEST_LED_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pins : DIB4_BOOT0_Pin DIB5_BOOT0_Pin DIB3_BOOT0_Pin */
  GPIO_InitStruct.Pin = DIB4_BOOT0_Pin|DIB5_BOOT0_Pin|DIB3_BOOT0_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pins : DIB1_CSB_Pin DIB4_CSB_Pin DIB5_CSB_Pin SYSMCU_IRQ_Pin
                           WDG_OUT_Pin DIB5_RESET_Pin */
  GPIO_InitStruct.Pin = DIB1_CSB_Pin|DIB4_CSB_Pin|DIB5_CSB_Pin|SYSMCU_IRQ_Pin
                          |WDG_OUT_Pin|DIB5_RESET_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pin : CM5_LED_PWR_Pin */
  GPIO_InitStruct.Pin = R1B2_CM5_LED_PWR_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(R1B2_CM5_LED_PWR_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : USBC_CONN_DET_Pin */
  GPIO_InitStruct.Pin = R1B2_USBC_CONN_DET_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(R1B2_USBC_CONN_DET_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : FAN_FAULT_Pin */
  GPIO_InitStruct.Pin = FAN_FAULT_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(FAN_FAULT_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : CM5_PWR_ON_Pin SPKR_OUT_Pin WDG_SET_Pin DIB2_RESET_Pin
                           DIB3_RESET_Pin DIB4_RESET_Pin */
  GPIO_InitStruct.Pin = CM5_PWR_ON_Pin|SPKR_OUT_Pin|WDG_SET_Pin|DIB2_RESET_Pin
                          |DIB3_RESET_Pin|DIB4_RESET_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pins : REAR_USB_TOP_EN_Pin SOFT_PWR_Pin RELAY_CS_Pin
                           DIB2_CSB_Pin DIB3_CSB_Pin DIB_SD_SYSMCU_Pin */
  GPIO_InitStruct.Pin = R1B2_REAR_USB_TOP_EN_Pin|R1B2_SOFT_PWR_Pin|RELAY_CS_Pin
                          |DIB2_CSB_Pin|DIB3_CSB_Pin|R1B2_DIB_SD_SYSMCU_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pins : DIB1_BOOT0_Pin DIB2_BOOT0_Pin */
  GPIO_InitStruct.Pin = DIB1_BOOT0_Pin|DIB2_BOOT0_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pin : USBC_PORT_ROLE_Pin */
  GPIO_InitStruct.Pin = R1B2_USBC_PORT_ROLE_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(R1B2_USBC_PORT_ROLE_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : SMBUS_ALERT_Pin DIB_FAULT_Pin */
  GPIO_InitStruct.Pin = SMBUS_ALERT_Pin|DIB_FAULT_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pin : CM5_BOOT0_Pin */
#if 0
  GPIO_InitStruct.Pin = CM5_BOOT0_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(CM5_BOOT0_GPIO_Port, &GPIO_InitStruct);
#endif

  /*Configure GPIO pin : RTC_OUT_Pin */
  GPIO_InitStruct.Pin = RTC_OUT_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  GPIO_InitStruct.Alternate = GPIO_AF0_MCO;
  HAL_GPIO_Init(RTC_OUT_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : ENC_SW_Pin */
  GPIO_InitStruct.Pin = ENC_SW_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(ENC_SW_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : HUB_VBUS_EN_Pin FLEX_CMD_Pin DIB1_RESET_Pin TEST_LED_Pin */
  GPIO_InitStruct.Pin = R1B2_HUB_VBUS_EN_Pin|FLEX_CMD_Pin|R1B2_DIB1_RESET_Pin|TEST_LED_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /*Configure GPIO pins : USBC_ID_Pin USBC_IRQ_Pin */
  GPIO_InitStruct.Pin = USBC_ID_Pin|R1B2_USBC_IRQ_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /*Configure GPIO pin : FLEX_STATE_Pin */
  GPIO_InitStruct.Pin = FLEX_STATE_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(FLEX_STATE_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pin : POWER_SW_Pin */
  GPIO_InitStruct.Pin = R1B2_POWER_SW_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(R1B2_POWER_SW_GPIO_Port, &GPIO_InitStruct);
}

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
