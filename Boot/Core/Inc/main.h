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
#include "stm32h7rsxx_hal.h"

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

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define SYSMCU_IRQ_Pin GPIO_PIN_0
#define SYSMCU_IRQ_GPIO_Port GPIOE
#define DIB3_IRQ_Pin GPIO_PIN_3
#define DIB3_IRQ_GPIO_Port GPIOF
#define DIB2_IRQ_Pin GPIO_PIN_2
#define DIB2_IRQ_GPIO_Port GPIOF
#define DIB_SYNC_Pin GPIO_PIN_3
#define DIB_SYNC_GPIO_Port GPIOG
#define DIB3_CSA_Pin GPIO_PIN_3
#define DIB3_CSA_GPIO_Port GPIOM
#define DIB2_DIB5_MOSI_Pin GPIO_PIN_14
#define DIB2_DIB5_MOSI_GPIO_Port GPIOE
#define DIB2_DIB5_SCK_Pin GPIO_PIN_2
#define DIB2_DIB5_SCK_GPIO_Port GPIOE
#define DIB4_IRQ_Pin GPIO_PIN_4
#define DIB4_IRQ_GPIO_Port GPIOF
#define SDA_Pin GPIO_PIN_0
#define SDA_GPIO_Port GPIOF
#define DIN2_Pin GPIO_PIN_2
#define DIN2_GPIO_Port GPIOM
#define DIB2_DIB5_MISO_Pin GPIO_PIN_13
#define DIB2_DIB5_MISO_GPIO_Port GPIOE
#define RS485_TX_DOUT3_Pin GPIO_PIN_1
#define RS485_TX_DOUT3_GPIO_Port GPIOD
#define SCL_Pin GPIO_PIN_1
#define SCL_GPIO_Port GPIOF
#define DIB4_MOSI_Pin GPIO_PIN_13
#define DIB4_MOSI_GPIO_Port GPIOM
#define DIB4_MISO_Pin GPIO_PIN_14
#define DIB4_MISO_GPIO_Port GPIOM
#define RS485_RX_DIN3_Pin GPIO_PIN_0
#define RS485_RX_DIN3_GPIO_Port GPIOD
#define DIB1_DIB3_SCK_Pin GPIO_PIN_12
#define DIB1_DIB3_SCK_GPIO_Port GPIOA
#define ETH_RESET_Pin GPIO_PIN_15
#define ETH_RESET_GPIO_Port GPIOC
#define DIB1_CSA_Pin GPIO_PIN_4
#define DIB1_CSA_GPIO_Port GPIOB
#define DIB5_IRQ_Pin GPIO_PIN_5
#define DIB5_IRQ_GPIO_Port GPIOD
#define SD_DETECT_Pin GPIO_PIN_0
#define SD_DETECT_GPIO_Port GPIOM
#define LED_PWR_Pin GPIO_PIN_15
#define LED_PWR_GPIO_Port GPIOE
#define SWCLK_Pin GPIO_PIN_14
#define SWCLK_GPIO_Port GPIOA
#define DIB5_CSA_Pin GPIO_PIN_6
#define DIB5_CSA_GPIO_Port GPIOE
#define DIB2_CSA_Pin GPIO_PIN_4
#define DIB2_CSA_GPIO_Port GPIOE
#define DVID_CEC_Pin GPIO_PIN_6
#define DVID_CEC_GPIO_Port GPIOB
#define DVID_HPD_Pin GPIO_PIN_12
#define DVID_HPD_GPIO_Port GPIOE
#define SWDIO_Pin GPIO_PIN_13
#define SWDIO_GPIO_Port GPIOA
#define SYSMCU_CS_Pin GPIO_PIN_14
#define SYSMCU_CS_GPIO_Port GPIOG
#define UART_TX_DOUT1_Pin GPIO_PIN_7
#define UART_TX_DOUT1_GPIO_Port GPIOF
#define DIB4_CSA_Pin GPIO_PIN_6
#define DIB4_CSA_GPIO_Port GPIOF
#define DIB1_DIB3_MISO_Pin GPIO_PIN_2
#define DIB1_DIB3_MISO_GPIO_Port GPIOC
#define DIB1_DIB3_MOSI_Pin GPIO_PIN_3
#define DIB1_DIB3_MOSI_GPIO_Port GPIOC
#define CM5_ID2_Pin GPIO_PIN_15
#define CM5_ID2_GPIO_Port GPIOD
#define USB_HS_SEL_Pin GPIO_PIN_14
#define USB_HS_SEL_GPIO_Port GPIOD
#define UART_RX_DIN1_Pin GPIO_PIN_7
#define UART_RX_DIN1_GPIO_Port GPIOE
#define RS485_TX_EN_DOUT2_Pin GPIO_PIN_14
#define RS485_TX_EN_DOUT2_GPIO_Port GPIOB
#define DIB4_SCK_Pin GPIO_PIN_15
#define DIB4_SCK_GPIO_Port GPIOF
#define CM5_ID0_Pin GPIO_PIN_12
#define CM5_ID0_GPIO_Port GPIOD
#define VMUX_EN_Pin GPIO_PIN_0
#define VMUX_EN_GPIO_Port GPIOB
#define VMUX_SEL_Pin GPIO_PIN_13
#define VMUX_SEL_GPIO_Port GPIOF
#define CM5_ID1_Pin GPIO_PIN_13
#define CM5_ID1_GPIO_Port GPIOD
#define DIB1_IRQ_Pin GPIO_PIN_1
#define DIB1_IRQ_GPIO_Port GPIOB
#define TFT_IRQ_Pin GPIO_PIN_8
#define TFT_IRQ_GPIO_Port GPIOE
#define LED_nACT_Pin GPIO_PIN_10
#define LED_nACT_GPIO_Port GPIOE

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
