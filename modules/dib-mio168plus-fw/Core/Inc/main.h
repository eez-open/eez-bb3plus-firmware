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
#include "stm32f4xx_hal.h"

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
#define USB_RESET_Pin GPIO_PIN_3
#define USB_RESET_GPIO_Port GPIOE
#define DIB_IRQ_Pin GPIO_PIN_10
#define DIB_IRQ_GPIO_Port GPIOF
#define DIB_MOSI_Pin GPIO_PIN_1
#define DIB_MOSI_GPIO_Port GPIOC
#define TEST1_Pin GPIO_PIN_2
#define TEST1_GPIO_Port GPIOA
#define DIB_MISO_Pin GPIO_PIN_14
#define DIB_MISO_GPIO_Port GPIOB
#define PWM1_Pin GPIO_PIN_12
#define PWM1_GPIO_Port GPIOD
#define PWM2_Pin GPIO_PIN_13
#define PWM2_GPIO_Port GPIOD
#define DIB_SCK_Pin GPIO_PIN_7
#define DIB_SCK_GPIO_Port GPIOC
#define USB_CLK_Pin GPIO_PIN_9
#define USB_CLK_GPIO_Port GPIOC
#define AFE_EXT_CLK_Pin GPIO_PIN_8
#define AFE_EXT_CLK_GPIO_Port GPIOA
#define AFE_DRDY_Pin GPIO_PIN_9
#define AFE_DRDY_GPIO_Port GPIOA
#define CS_A2_Pin GPIO_PIN_10
#define CS_A2_GPIO_Port GPIOA
#define CS_A1_Pin GPIO_PIN_11
#define CS_A1_GPIO_Port GPIOA
#define CS_A0_Pin GPIO_PIN_12
#define CS_A0_GPIO_Port GPIOA
#define IOEXP1_INT_Pin GPIO_PIN_2
#define IOEXP1_INT_GPIO_Port GPIOD
#define IOEXP2_INT_Pin GPIO_PIN_3
#define IOEXP2_INT_GPIO_Port GPIOD
#define DIB_FAULT_Pin GPIO_PIN_11
#define DIB_FAULT_GPIO_Port GPIOG
#define IO_RESET_Pin GPIO_PIN_12
#define IO_RESET_GPIO_Port GPIOG
#define DIB_CSA_Pin GPIO_PIN_4
#define DIB_CSA_GPIO_Port GPIOB
#define DIB_OE_SYNC_Pin GPIO_PIN_8
#define DIB_OE_SYNC_GPIO_Port GPIOB

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
