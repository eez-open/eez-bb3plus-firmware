/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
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

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32g0xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

void HAL_TIM_MspPostInit(TIM_HandleTypeDef *htim);

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define DIB4_BOOT0_Pin GPIO_PIN_11
#define DIB4_BOOT0_GPIO_Port GPIOC
#define DIB5_BOOT0_Pin GPIO_PIN_12
#define DIB5_BOOT0_GPIO_Port GPIOC
#define DIB1_CSB_Pin GPIO_PIN_13
#define DIB1_CSB_GPIO_Port GPIOC
#define SYSMCU_CLK_Pin GPIO_PIN_0
#define SYSMCU_CLK_GPIO_Port GPIOF
#define CM5_LED_PWR_Pin GPIO_PIN_1
#define CM5_LED_PWR_GPIO_Port GPIOF
#define DIB4_CSB_Pin GPIO_PIN_0
#define DIB4_CSB_GPIO_Port GPIOC
#define DIB5_CSB_Pin GPIO_PIN_1
#define DIB5_CSB_GPIO_Port GPIOC
#define SOFT_PWR_Pin GPIO_PIN_2
#define SOFT_PWR_GPIO_Port GPIOC
#define SYSMCU_MOSI_Pin GPIO_PIN_3
#define SYSMCU_MOSI_GPIO_Port GPIOC
#define SYSMCU_SCLK_Pin GPIO_PIN_0
#define SYSMCU_SCLK_GPIO_Port GPIOA
#define FAN_FAULT_Pin GPIO_PIN_1
#define FAN_FAULT_GPIO_Port GPIOA
#define MON_5V_Pin GPIO_PIN_2
#define MON_5V_GPIO_Port GPIOA
#define CM5_PWR_ON_Pin GPIO_PIN_3
#define CM5_PWR_ON_GPIO_Port GPIOA
#define SPKR_OUT_Pin GPIO_PIN_4
#define SPKR_OUT_GPIO_Port GPIOA
#define DIB4_SCLK_Pin GPIO_PIN_5
#define DIB4_SCLK_GPIO_Port GPIOA
#define DIB4_MISO_Pin GPIO_PIN_6
#define DIB4_MISO_GPIO_Port GPIOA
#define DIB4_MOSI_Pin GPIO_PIN_7
#define DIB4_MOSI_GPIO_Port GPIOA
#define SYSMCU_IRQ_Pin GPIO_PIN_4
#define SYSMCU_IRQ_GPIO_Port GPIOC
#define WDG_OUT_Pin GPIO_PIN_5
#define WDG_OUT_GPIO_Port GPIOC
#define REAR_USB_TOP_FAULT_Pin GPIO_PIN_0
#define REAR_USB_TOP_FAULT_GPIO_Port GPIOB
#define DIB_SHUTDOWN_Pin GPIO_PIN_1
#define DIB_SHUTDOWN_GPIO_Port GPIOB
#define SYSMCU_MISO_Pin GPIO_PIN_2
#define SYSMCU_MISO_GPIO_Port GPIOB
#define SMBUS_ALERT_Pin GPIO_PIN_10
#define SMBUS_ALERT_GPIO_Port GPIOB
#define DIB_FAULT_Pin GPIO_PIN_11
#define DIB_FAULT_GPIO_Port GPIOB
#define USBC_CONN_DET_Pin GPIO_PIN_12
#define USBC_CONN_DET_GPIO_Port GPIOB
#define RELAY_CS_Pin GPIO_PIN_13
#define RELAY_CS_GPIO_Port GPIOB
#define CM5_BOOT0_Pin GPIO_PIN_14
#define CM5_BOOT0_GPIO_Port GPIOB
#define AC_FREQ_Pin GPIO_PIN_15
#define AC_FREQ_GPIO_Port GPIOB
#define RTC_OUT_Pin GPIO_PIN_8
#define RTC_OUT_GPIO_Port GPIOA
#define ENC_SW_Pin GPIO_PIN_9
#define ENC_SW_GPIO_Port GPIOA
#define ENC_A_Pin GPIO_PIN_6
#define ENC_A_GPIO_Port GPIOC
#define ENC_B_Pin GPIO_PIN_7
#define ENC_B_GPIO_Port GPIOC
#define DVID_PWR_FAULT_Pin GPIO_PIN_8
#define DVID_PWR_FAULT_GPIO_Port GPIOD
#define SYSMCU_CS_Pin GPIO_PIN_9
#define SYSMCU_CS_GPIO_Port GPIOD
#define WDG_SET_Pin GPIO_PIN_10
#define WDG_SET_GPIO_Port GPIOA
#define DIB2_RESET_Pin GPIO_PIN_11
#define DIB2_RESET_GPIO_Port GPIOA
#define DIB3_RESET_Pin GPIO_PIN_12
#define DIB3_RESET_GPIO_Port GPIOA
#define DIB4_RESET_Pin GPIO_PIN_15
#define DIB4_RESET_GPIO_Port GPIOA
#define DIB5_RESET_Pin GPIO_PIN_8
#define DIB5_RESET_GPIO_Port GPIOC
#define TFT_BRIGHTNESS_Pin GPIO_PIN_9
#define TFT_BRIGHTNESS_GPIO_Port GPIOC
#define FLEX_CMD_Pin GPIO_PIN_0
#define FLEX_CMD_GPIO_Port GPIOD
#define USBC_ID_Pin GPIO_PIN_1
#define USBC_ID_GPIO_Port GPIOD
#define FLEX_STATE_Pin GPIO_PIN_2
#define FLEX_STATE_GPIO_Port GPIOD
#define DVID_PWR_ON_Pin GPIO_PIN_3
#define DVID_PWR_ON_GPIO_Port GPIOD
#define POWER_SW_Pin GPIO_PIN_4
#define POWER_SW_GPIO_Port GPIOD
#define DIB1_RESET_Pin GPIO_PIN_5
#define DIB1_RESET_GPIO_Port GPIOD
#define TEST_LED_Pin GPIO_PIN_6
#define TEST_LED_GPIO_Port GPIOD
#define DIB2_CSB_Pin GPIO_PIN_3
#define DIB2_CSB_GPIO_Port GPIOB
#define DIB3_CSB_Pin GPIO_PIN_4
#define DIB3_CSB_GPIO_Port GPIOB
#define USBC_IRQ_Pin GPIO_PIN_5
#define USBC_IRQ_GPIO_Port GPIOB
#define SYS_SCL_Pin GPIO_PIN_6
#define SYS_SCL_GPIO_Port GPIOB
#define SYS_SDA_Pin GPIO_PIN_7
#define SYS_SDA_GPIO_Port GPIOB
#define DIB1_BOOT0_Pin GPIO_PIN_8
#define DIB1_BOOT0_GPIO_Port GPIOB
#define DIB2_BOOT0_Pin GPIO_PIN_9
#define DIB2_BOOT0_GPIO_Port GPIOB
#define DIB3_BOOT0_Pin GPIO_PIN_10
#define DIB3_BOOT0_GPIO_Port GPIOC

/* USER CODE BEGIN Private defines */

// R1B2 positions of the pins which moved, or were removed, in R1B3. The defines
// above are for R1B3, see board_rev.h.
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

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
