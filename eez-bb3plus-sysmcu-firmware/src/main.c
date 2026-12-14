/*
 * EEZ BB3+ Application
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

// The SYSMCU application: everything of main.c that STM32CubeMX doesn't
// generate. Core/Src/main.c initializes the peripherals and calls app_*() of
// app.h.

#include "main.h"

#include <stdbool.h>
#include <assert.h>
#include <memory.h>

#include "board_rev.h"
#include "fw_layout.h"
#include "fw_update.h"
#include "sysmcu_protocol.h"
#include "coupling_relays.h"
#include "ac_power.h"
#include "backlight.h"
#include "buzzer.h"
#include "fan.h"
#include "firmware_info.h"
#include "fxl6408.h"
#include "mcu_temp.h"
#include "supervisor.h"
#include "version.h"
#include "app.h"

// the peripherals of Core/Src/main.c
extern I2C_HandleTypeDef hi2c1;
extern SPI_HandleTypeDef hspi1;
extern SPI_HandleTypeDef hspi2;
extern TIM_HandleTypeDef htim3;

// R1B2 positions of the pins which moved, or were removed, in R1B3. The defines
// of main.h are for R1B3, see board_rev.h.
#define R1B2_CM5_LED_PWR_Pin GPIO_PIN_0
#define R1B2_CM5_LED_PWR_GPIO_Port GPIOF
#define R1B2_USBC_CONN_DET_Pin GPIO_PIN_2
#define R1B2_USBC_CONN_DET_GPIO_Port GPIOC
#define R1B2_REAR_USB_TOP_EN_Pin GPIO_PIN_0
#define R1B2_REAR_USB_TOP_EN_GPIO_Port GPIOB
#define R1B2_USBC_PORT_ROLE_Pin GPIO_PIN_1
#define R1B2_USBC_PORT_ROLE_GPIO_Port GPIOB
#define R1B2_SOFT_PWR_Pin GPIO_PIN_12
#define R1B2_SOFT_PWR_GPIO_Port GPIOB
#define R1B2_HUB_VBUS_EN_Pin GPIO_PIN_8
#define R1B2_HUB_VBUS_EN_GPIO_Port GPIOD
#define R1B2_USBC_IRQ_Pin GPIO_PIN_3
#define R1B2_USBC_IRQ_GPIO_Port GPIOD
#define R1B2_DIB1_RESET_Pin GPIO_PIN_4
#define R1B2_DIB1_RESET_GPIO_Port GPIOD
#define R1B2_POWER_SW_Pin GPIO_PIN_5
#define R1B2_POWER_SW_GPIO_Port GPIOD
#define R1B2_DIB_SD_SYSMCU_Pin GPIO_PIN_5
#define R1B2_DIB_SD_SYSMCU_GPIO_Port GPIOB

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

// detected at startup, see board_rev.h
static uint8_t board_revision = BOARD_REV_DEFAULT;
static bool board_revision_known;

// the modules are reset 500 ms after the start
static uint32_t start_time;
static bool dib_reset_called;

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

// The sounds of BB3+ (buzzer.h). The beeps of SYSMCU above stop the main loop
// while they sound, the buzzer continues its pattern after them.
static buzzer_t buzzer;

static void buzzer_main_tick(void) {
	bool on = buzzer_tick(&buzzer, HAL_GetTick());
	HAL_GPIO_WritePin(SPKR_OUT_GPIO_Port, SPKR_OUT_Pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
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
static_assert(AC_POWER_SSTART == TLE75008_PWR_SSTART && AC_POWER_DIRECT == TLE75008_PWR_DIRECT,
	"the AC power relays of ac_power.h are not the bits of the relay driver");

// the relay driver answered at the start
static bool relays_ok;
// TLE75008_PWR_* (and TLE75008_OUT7)
static uint8_t relays_power;
// the AC power relays (TLE75008_PWR_*)
static ac_power_t ac_power;
// TLE75008_OUT7, CM5_CTRL of R1B2: while it is high CM5_PWR_BTN is blocked
static bool cm5_ctrl;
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

// the AC power relays and CM5_CTRL, the coupling relays stay as they are
static void power_relays_write(void) {
	relays_power = ac_power.output | (cm5_ctrl ? TLE75008_OUT7 : 0);
	relays_write();
}

static void cm5_ctrl_write(bool on) {
	cm5_ctrl = on;
	power_relays_write();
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

// Called with I2C1 initialized, before the GPIO initialization, which depends
// on the revision.
void app_detect_board_revision(void) {
	int i = probe_eeprom();

	if (i >= 0) {
		board_revision = board_revs[i].revision;
		board_revision_known = true;
	}
}

bool app_board_is_r1b2(void) {
	return board_revision == BOARD_REV_R1B2;
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

// The start of the CM5 and its USB boot. The GPIO initialization drives
// CM5_BOOT0 (nRPIBOOT of the CM5) low, so a CM5 that starts with the power sees
// it low. Right after it SYSMCU looks at the encoder switch: pressed at a
// power-on reset, the CM5 stays in its USB boot mode and FLEX_CMD goes high
// (the FlexConnect of the USB hub). Otherwise CM5_BOOT0 is uninitialized at
// once (reset state, the pull-up of the CM5 makes it high): the normal boot.
// Then, at every power-on reset, the CM5 is started with a press of its power
// button (CM5_PWR_ON, low is pressed). Not at any other reset (the firmware
// update of SYSMCU, restart() from the standby, which an encoder press starts,
// the watchdog): the CM5 runs or has been started already.

// the encoder switch must be pressed so long at the start
#define CM5_USB_BOOT_PRESS_MS 50

static bool power_on_reset;
static bool cm5_usb_boot;

// ENC_SW (active low) for CM5_USB_BOOT_PRESS_MS without a release
static bool encoder_sw_pressed_at_start(void) {
	for (uint32_t i = 0; i < CM5_USB_BOOT_PRESS_MS; i++) {
		if (HAL_GPIO_ReadPin(ENC_SW_GPIO_Port, ENC_SW_Pin) != GPIO_PIN_RESET) {
			return false;
		}
		HAL_Delay(1);
	}
	return true;
}

void app_gpio_init_done(void) {
	power_on_reset = __HAL_RCC_GET_FLAG(RCC_FLAG_PWRRST) != 0;
	// the flags stay set until they are cleared, also through later resets
	__HAL_RCC_CLEAR_RESET_FLAGS();

	cm5_usb_boot = power_on_reset && encoder_sw_pressed_at_start();

	if (cm5_usb_boot) {
		HAL_GPIO_WritePin(FLEX_CMD_GPIO_Port, FLEX_CMD_Pin, GPIO_PIN_SET);
	} else {
		HAL_GPIO_DeInit(CM5_BOOT0_GPIO_Port, CM5_BOOT0_Pin);
	}
}

// after cm5_ctrl_write(true), which blocks the power button of the CM5 on R1B2
static void cm5_start(void) {
	if (!power_on_reset) {
		return;
	}

	if (board_revision == BOARD_REV_R1B2) {
		cm5_ctrl_write(false);
	}
	HAL_GPIO_WritePin(CM5_PWR_ON_GPIO_Port, CM5_PWR_ON_Pin, GPIO_PIN_RESET);
	HAL_Delay(CM5_BUTTON_PRESS_MS);
	HAL_GPIO_WritePin(CM5_PWR_ON_GPIO_Port, CM5_PWR_ON_Pin, GPIO_PIN_SET);
	if (board_revision == BOARD_REV_R1B2) {
		cm5_ctrl_write(true);
	}
}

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
// The AC power of the modules (ac_power.h): on while the host asks for it in
// every frame (SYSMCU_HOST_AC_POWER), off without it, in the standby and when
// the host is lost. Off at the start: BB3+ switches it on when it runs and has
// a power channel.

static void ac_power_main_tick(void) {
	uint32_t now = HAL_GetTick();
	if (!relays_written()) {
		// the relays may still be at the step before
		ac_power_hold(&ac_power, now);
		return;
	}

	if (ac_power_tick(&ac_power, now)) {
		power_relays_write();
	}
}

static uint32_t ac_power_status(void) {
	return (ac_power_is_on(&ac_power) ? SYSMCU_STATUS_AC_POWER : 0) |
		(ac_power_busy(&ac_power) ? SYSMCU_STATUS_AC_POWER_BUSY : 0);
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
	ac_power_request(&ac_power, false);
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
		ac_power_request(&ac_power, false);
		beep(3);
	}

	if ((actions & SUPERVISOR_ACTION_PRESS_CM5_BUTTON) != 0) {
		if (board_revision == BOARD_REV_R1B2) {
			cm5_ctrl_write(false);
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
	ac_power_request(&ac_power, (rx->host_flags & SYSMCU_HOST_AC_POWER) != 0);
	backlight_on_request((rx->backlight & SYSMCU_BACKLIGHT_ON) != 0, rx->backlight & SYSMCU_BACKLIGHT_BRIGHTNESS);
	buzzer_request(&buzzer, rx->buzzer_seq, rx->buzzer_pattern, HAL_GetTick());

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
				backlight_on_frame();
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
			sysmcu_data_tx.data.status = fan_status() | ac_power_status() |
				(mcu_temp_valid() ? SYSMCU_STATUS_TEMPERATURE_VALID : 0) |
				(supervisor_is_power_off(&supervisor) ? SYSMCU_STATUS_POWER_OFF : 0);
			sysmcu_data_tx.data.fan_level = fan_level();
			sysmcu_data_tx.data.fan_rpm = fan_rpm();
			sysmcu_data_tx.data.temperature = mcu_temp_get();
			sysmcu_data_tx.data.firmware_version = SYSMCU_VERSION;
			sysmcu_data_tx.data.board_revision = get_board_revision();
			sysmcu_data_tx.data.host_flags = 0;
			sysmcu_data_tx.data.host_lost_count = supervisor.host_lost_count;
			sysmcu_data_tx.data.backlight = 0;
		}

		g_spiDone = 0;
		HAL_SPI_TransmitReceive_DMA(&hspi1, sysmcu_data_tx.raw, sysmcu_data_rx.raw, SYSMCU_FRAME_SIZE);
		HAL_GPIO_WritePin(SYSMCU_IRQ_GPIO_Port, SYSMCU_IRQ_Pin, GPIO_PIN_RESET);
	}
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
void app_start(void) {
  // application is started by the bootloader, vector table is at FW_APP_ADDR
  SCB->VTOR = FW_APP_ADDR;
}

void app_init(void) {
  relays_init();

  // the AC power of the modules stays off until BB3+ asks for it
  ac_power_init(&ac_power);
  cm5_ctrl_write(true);

  cm5_start();

  start_time = HAL_GetTick();

  // R1B2 only, removed in R1B3
  if (board_revision == BOARD_REV_R1B2) {
    HAL_GPIO_WritePin(R1B2_HUB_VBUS_EN_GPIO_Port, R1B2_HUB_VBUS_EN_Pin, GPIO_PIN_SET);
  }

  // the backlight stays off until BB3+ asks for it
  backlight_init();

  buzzer_init(&buzzer);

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
}

void app_tick(void) {
  if (!dib_reset_called && HAL_GetTick() - start_time >= 500) {
    dib_reset();
    beep(2);
    dib_reset_called = true;
  }

  supervisor_main_tick();

  HAL_GPIO_WritePin(TEST_LED_GPIO_Port, TEST_LED_Pin, HAL_GetTick() % 700 < 350 ? GPIO_PIN_SET : GPIO_PIN_RESET);

  encoder_tick();

  usbc_conn_det_tick();

  fxl6408_tick();

  ac_power_main_tick();

  coupling_tick();

  fan_tick();

  backlight_tick();

  mcu_temp_tick();

  spi_tick();

  buzzer_main_tick();

  fw_update_tick();
}

/**
  * @brief GPIO Initialization Function for R1B2. This is MX_GPIO_Init() as it
  *        was generated for R1B2, with CM5_BOOT0 as output low. Only the pins
  *        which moved in R1B3 use the R1B2_* defines.
  * @param None
  * @retval None
  */
void MX_GPIO_Init_R1B2(void)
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
  HAL_GPIO_WritePin(GPIOB, R1B2_REAR_USB_TOP_EN_Pin|RELAY_CS_Pin|CM5_BOOT0_Pin|DIB2_CSB_Pin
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
                           CM5_BOOT0_Pin DIB2_CSB_Pin DIB3_CSB_Pin DIB_SD_SYSMCU_Pin */
  GPIO_InitStruct.Pin = R1B2_REAR_USB_TOP_EN_Pin|R1B2_SOFT_PWR_Pin|RELAY_CS_Pin
                          |CM5_BOOT0_Pin|DIB2_CSB_Pin|DIB3_CSB_Pin|R1B2_DIB_SD_SYSMCU_Pin;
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
