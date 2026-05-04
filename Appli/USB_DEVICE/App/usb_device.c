/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           usb_device.c
  * @author         MCD Application Team
  * @brief          This file implements the USB Device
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

#include "usb_device.h"
#include "usbd_core.h"
#include "usbd_desc.h"
#include "usbd_cdc.h"
#include "usbd_cdc_if.h"

/* USER CODE BEGIN Includes */
/* USER CODE END Includes */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* USB Device Core handle declaration. */
USBD_HandleTypeDef hUsbDeviceHS;

/*
 * -- Insert your variables declaration here --
 */
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/*
 * -- Insert your external function declaration here --
 */
/* USER CODE BEGIN 1 */

int g_mxUsbDeviceOperationUsbResult;
int g_mxUsbDeviceOperationResult;

extern int g_usbDeviceClass;

void MX_USB_DEVICE_DeInit(void) {
  g_mxUsbDeviceOperationUsbResult = USBD_Stop(&hUsbDeviceHS);
  if (g_mxUsbDeviceOperationUsbResult != USBD_OK){
    g_mxUsbDeviceOperationResult = -1;
  }

  g_mxUsbDeviceOperationUsbResult = USBD_DeInit(&hUsbDeviceHS);
  if (g_mxUsbDeviceOperationUsbResult != USBD_OK){
    g_mxUsbDeviceOperationResult = -2;
  }

  g_mxUsbDeviceOperationUsbResult = USBD_OK;
  g_mxUsbDeviceOperationResult = 0;
}

/* USER CODE END 1 */

/**
  * Init USB device Library, add supported class and start the library
  * @retval None
  */
void MX_USB_DEVICE_Init(void)
{
  /* USER CODE BEGIN USB_DEVICE_Init_PreTreatment */
  if (g_usbDeviceClass == 0) {
    /* Init Device Library, add supported class and start the library. */
    g_mxUsbDeviceOperationUsbResult = USBD_Init(&hUsbDeviceHS, &CDC_Desc, DEVICE_HS);
    if (g_mxUsbDeviceOperationUsbResult != USBD_OK) {
      g_mxUsbDeviceOperationResult = -1;
      return;
    }

    g_mxUsbDeviceOperationUsbResult = USBD_RegisterClass(&hUsbDeviceHS, &USBD_CDC);
    if (g_mxUsbDeviceOperationUsbResult != USBD_OK) {
      g_mxUsbDeviceOperationResult = -2;
      return;
    }

    g_mxUsbDeviceOperationUsbResult = USBD_CDC_RegisterInterface(&hUsbDeviceHS, &USBD_Interface_fops_HS);
    if (g_mxUsbDeviceOperationUsbResult != USBD_OK) {
      g_mxUsbDeviceOperationResult = -3;
      return;
    }

    g_mxUsbDeviceOperationUsbResult = USBD_Start(&hUsbDeviceHS);
    if (g_mxUsbDeviceOperationUsbResult != USBD_OK) {
      g_mxUsbDeviceOperationResult = -4;
      return;
    }
  } else {
    // TODO: MSC
  }
#if 0    
  /* USER CODE END USB_DEVICE_Init_PreTreatment */

  /* Init Device Library, add supported class and start the library. */
  if (USBD_Init(&hUsbDeviceHS, &CDC_Desc, DEVICE_HS) != USBD_OK)
  {
    Error_Handler();
  }
  if (USBD_RegisterClass(&hUsbDeviceHS, &USBD_CDC) != USBD_OK)
  {
    Error_Handler();
  }
  if (USBD_CDC_RegisterInterface(&hUsbDeviceHS, &USBD_Interface_fops_HS) != USBD_OK)
  {
    Error_Handler();
  }
  if (USBD_Start(&hUsbDeviceHS) != USBD_OK)
  {
    Error_Handler();
  }

  /* USER CODE BEGIN USB_DEVICE_Init_PostTreatment */
#endif

  g_mxUsbDeviceOperationUsbResult = USBD_OK;
  g_mxUsbDeviceOperationResult = 0;

  /* USER CODE END USB_DEVICE_Init_PostTreatment */
}

/**
  * @}
  */

/**
  * @}
  */

