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
#include "stm32h5xx_hal.h"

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
#define ACT_LED_Pin GPIO_PIN_13
#define ACT_LED_GPIO_Port GPIOC
#define TYPE_ID_Pin GPIO_PIN_15
#define TYPE_ID_GPIO_Port GPIOC
#define DIB_MISO_Pin GPIO_PIN_0
#define DIB_MISO_GPIO_Port GPIOA
#define DIB_CSA_Pin GPIO_PIN_1
#define DIB_CSA_GPIO_Port GPIOA
#define DIB_CLK_Pin GPIO_PIN_2
#define DIB_CLK_GPIO_Port GPIOA
#define MOSI1_Pin GPIO_PIN_3
#define MOSI1_GPIO_Port GPIOA
#define DIB_MOSI_Pin GPIO_PIN_4
#define DIB_MOSI_GPIO_Port GPIOA
#define ADC_SCLK_Pin GPIO_PIN_5
#define ADC_SCLK_GPIO_Port GPIOA
#define IOEXP_IRQ_Pin GPIO_PIN_6
#define IOEXP_IRQ_GPIO_Port GPIOA
#define IOEXP_IRQ_EXTI_IRQn EXTI6_IRQn
#define ADC_MISO_Pin GPIO_PIN_7
#define ADC_MISO_GPIO_Port GPIOA
#define DIB_IRQ_Pin GPIO_PIN_0
#define DIB_IRQ_GPIO_Port GPIOB
#define ADC_MOSI_Pin GPIO_PIN_1
#define ADC_MOSI_GPIO_Port GPIOB
#define ADC_IRQ_Pin GPIO_PIN_2
#define ADC_IRQ_GPIO_Port GPIOB
#define ADC_IRQ_EXTI_IRQn EXTI2_IRQn
#define DIB_SDA_Pin GPIO_PIN_10
#define DIB_SDA_GPIO_Port GPIOB
#define IOEXP_CS_Pin GPIO_PIN_12
#define IOEXP_CS_GPIO_Port GPIOB
#define DIB_ALERT_Pin GPIO_PIN_13
#define DIB_ALERT_GPIO_Port GPIOB
#define MISO1_Pin GPIO_PIN_15
#define MISO1_GPIO_Port GPIOB
#define ADC_CS_Pin GPIO_PIN_8
#define ADC_CS_GPIO_Port GPIOA
#define DAC_CS_Pin GPIO_PIN_9
#define DAC_CS_GPIO_Port GPIOA
#define DIB_FAULT_Pin GPIO_PIN_10
#define DIB_FAULT_GPIO_Port GPIOA
#define JTAG_DIO_Pin GPIO_PIN_13
#define JTAG_DIO_GPIO_Port GPIOA
#define JTAG_CLK_Pin GPIO_PIN_14
#define JTAG_CLK_GPIO_Port GPIOA
#define SCLK1_Pin GPIO_PIN_15
#define SCLK1_GPIO_Port GPIOA
#define JTAG_SWO_Pin GPIO_PIN_3
#define JTAG_SWO_GPIO_Port GPIOB
#define AC_FREQ_Pin GPIO_PIN_4
#define AC_FREQ_GPIO_Port GPIOB
#define DIB_SCL_Pin GPIO_PIN_6
#define DIB_SCL_GPIO_Port GPIOB
#define TEMP_CS_Pin GPIO_PIN_8
#define TEMP_CS_GPIO_Port GPIOB

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
