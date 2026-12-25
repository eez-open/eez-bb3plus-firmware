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

void HAL_TIM_MspPostInit(TIM_HandleTypeDef *htim);

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define MUX0_Pin GPIO_PIN_13
#define MUX0_GPIO_Port GPIOC
#define MUX1_Pin GPIO_PIN_14
#define MUX1_GPIO_Port GPIOC
#define MUX2_Pin GPIO_PIN_15
#define MUX2_GPIO_Port GPIOC
#define DIB_CLK_IN_Pin GPIO_PIN_0
#define DIB_CLK_IN_GPIO_Port GPIOH
#define DIN4_Pin GPIO_PIN_1
#define DIN4_GPIO_Port GPIOH
#define DIB_TIN_Pin GPIO_PIN_0
#define DIB_TIN_GPIO_Port GPIOA
#define DIB_TIN_EXTI_IRQn EXTI0_IRQn
#define ADC_IN_Pin GPIO_PIN_1
#define ADC_IN_GPIO_Port GPIOA
#define DIB_TOUT_Pin GPIO_PIN_2
#define DIB_TOUT_GPIO_Port GPIOA
#define DOUT6_PWM4_Pin GPIO_PIN_3
#define DOUT6_PWM4_GPIO_Port GPIOA
#define DAC1_Pin GPIO_PIN_4
#define DAC1_GPIO_Port GPIOA
#define DAC2_Pin GPIO_PIN_5
#define DAC2_GPIO_Port GPIOA
#define DIB_MISO_Pin GPIO_PIN_6
#define DIB_MISO_GPIO_Port GPIOA
#define DIB_MOSI_Pin GPIO_PIN_7
#define DIB_MOSI_GPIO_Port GPIOA
#define DIN1_MISO_Pin GPIO_PIN_0
#define DIN1_MISO_GPIO_Port GPIOB
#define DOUT1_SCK_Pin GPIO_PIN_1
#define DOUT1_SCK_GPIO_Port GPIOB
#define DOUT2_MOSI_Pin GPIO_PIN_2
#define DOUT2_MOSI_GPIO_Port GPIOB
#define DIN6_Pin GPIO_PIN_10
#define DIN6_GPIO_Port GPIOB
#define DIN2_Pin GPIO_PIN_12
#define DIN2_GPIO_Port GPIOB
#define DIN3_Pin GPIO_PIN_13
#define DIN3_GPIO_Port GPIOB
#define DOUT0_UART_TX_Pin GPIO_PIN_14
#define DOUT0_UART_TX_GPIO_Port GPIOB
#define DIN0_UART_RX_Pin GPIO_PIN_15
#define DIN0_UART_RX_GPIO_Port GPIOB
#define DOUT5_PWM3_OSC_OUT_Pin GPIO_PIN_8
#define DOUT5_PWM3_OSC_OUT_GPIO_Port GPIOA
#define DOUT4_PWM2_Pin GPIO_PIN_9
#define DOUT4_PWM2_GPIO_Port GPIOA
#define DOUT3_PWM1_Pin GPIO_PIN_10
#define DOUT3_PWM1_GPIO_Port GPIOA
#define USB_D__Pin GPIO_PIN_11
#define USB_D__GPIO_Port GPIOA
#define USB_D_A12_Pin GPIO_PIN_12
#define USB_D_A12_GPIO_Port GPIOA
#define DIB_IRQ_Pin GPIO_PIN_13
#define DIB_IRQ_GPIO_Port GPIOA
#define CLAMP_FAULT_Pin GPIO_PIN_14
#define CLAMP_FAULT_GPIO_Port GPIOA
#define DIB_CSA_Pin GPIO_PIN_15
#define DIB_CSA_GPIO_Port GPIOA
#define DIB_SCK_Pin GPIO_PIN_3
#define DIB_SCK_GPIO_Port GPIOB
#define DIN7_Pin GPIO_PIN_4
#define DIN7_GPIO_Port GPIOB
#define I2C_SMBA_Pin GPIO_PIN_5
#define I2C_SMBA_GPIO_Port GPIOB
#define DIN5_Pin GPIO_PIN_6
#define DIN5_GPIO_Port GPIOB
#define I2C_SDA_Pin GPIO_PIN_7
#define I2C_SDA_GPIO_Port GPIOB
#define I2C_SCL_Pin GPIO_PIN_8
#define I2C_SCL_GPIO_Port GPIOB

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
