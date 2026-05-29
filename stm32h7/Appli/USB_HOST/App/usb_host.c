/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file            : usb_host.c
  * @version         : v1.1_Cube
  * @brief           : This file implements the USB Host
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

#include "usb_host.h"
#include "usbh_core.h"
#include "usbh_audio.h"
#include "usbh_cdc.h"
#include "usbh_msc.h"
#include "usbh_hid.h"
#include "usbh_mtp.h"

/* USER CODE BEGIN Includes */
#include <stdbool.h>


#include "usbh_hub.h"
/* USER CODE END Includes */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN PV */
typedef enum {
  HID_APP_IDLE = 0,
  HID_APP_WAIT,
  HID_APP_MOUSE,
  HID_APP_KEYBOARD,
}HID_APP_State;
__IO HID_APP_State hid_app_state;
extern HID_MOUSE_Info_TypeDef mouse_info;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN PFP */
void HID_KEYBRD_App(USBH_HandleTypeDef *phost);
void HID_MOUSE_App(USBH_HandleTypeDef *phost);
static void HID_MOUSE_ProcessData(HID_MOUSE_Info_TypeDef *data);
/* USER CODE END PFP */

/* USB Host core handle declaration */
USBH_HandleTypeDef hUsbHostFS;
ApplicationTypeDef Appli_state = APPLICATION_IDLE;

/*
 * -- Insert your variables declaration here --
 */
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/*
 * user callback declaration
 */
static void USBH_UserProcess(USBH_HandleTypeDef *phost, uint8_t id);

/*
 * -- Insert your external function declaration here --
 */
/* USER CODE BEGIN 1 */
#define hUsbHost hUsbHostFS


void MX_USB_HOST_DeInit(void) {
  USBH_Stop(&hUsbHost);

  USBH_DeInit(&hUsbHost);

  if (hUsbHost.thread) {
    osThreadTerminate(hUsbHost.thread);
    hUsbHost.thread = 0;
  }

  if (hUsbHost.os_event != 0) {
    osMessageQueueDelete(hUsbHost.os_event);
    hUsbHost.os_event = 0;
  }
}

/* USER CODE END 1 */

/**
  * Init USB host library, add supported class and start the library
  * @retval None
  */
void MX_USB_HOST_Init(void)
{
  /* USER CODE BEGIN USB_HOST_Init_PreTreatment */

  /* USER CODE END USB_HOST_Init_PreTreatment */

  /* Init host Library, add supported class and start the library. */
  if (USBH_Init(&hUsbHostFS, USBH_UserProcess, HOST_FS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostFS, USBH_AUDIO_CLASS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostFS, USBH_CDC_CLASS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostFS, USBH_MSC_CLASS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostFS, USBH_HID_CLASS) != USBH_OK)
  {
    Error_Handler();
  }
  if (USBH_RegisterClass(&hUsbHostFS, USBH_MTP_CLASS) != USBH_OK)
  {
    Error_Handler();
  }


  // mvladic: DO NOT REMOVE
  if (USBH_RegisterClass(&hUsbHostFS, USBH_HUB_CLASS) != USBH_OK)
  {
    Error_Handler();
  }



  if (USBH_Start(&hUsbHostFS) != USBH_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USB_HOST_Init_PostTreatment */
  hid_app_state = HID_APP_WAIT;
  /* USER CODE END USB_HOST_Init_PostTreatment */
}

/*
 * user callback definition
 */
static void USBH_UserProcess  (USBH_HandleTypeDef *phost, uint8_t id)
{
  /* USER CODE BEGIN CALL_BACK_1 */
  switch(id)
  {
  case HOST_USER_SELECT_CONFIGURATION:
  break;

  case HOST_USER_DISCONNECTION:
  Appli_state = APPLICATION_DISCONNECT;
  break;

  case HOST_USER_CLASS_ACTIVE:
  Appli_state = APPLICATION_READY;
  break;

  case HOST_USER_CONNECTION:
  Appli_state = APPLICATION_START;
  break;

  default:
  break;
  }
  /* USER CODE END CALL_BACK_1 */
}

/* USER CODE BEGIN 2 */

/**
  * @brief  Manages USB HOST Process.
  * @param  None
  * @retval None
  */
void MX_USB_HOST_Process(void)
{
  /* USB Host Background task */
  USBH_Process(&hUsbHost);
}

/**
  * @brief  Manages HID Menu Process.
  * @param  None
  * @retval None
  */
void HID_Process(void)
{
  switch(hid_app_state)
  {
  case HID_APP_WAIT:
    if(Appli_state == APPLICATION_READY)
    {
      if(USBH_HID_GetDeviceType(&hUsbHost) == HID_KEYBOARD)
      {
        hid_app_state = HID_APP_KEYBOARD;
        //USBH_UsrLog("Use Keyboard to tape characters:");
        HAL_Delay(1);
      }

      else if(USBH_HID_GetDeviceType(&hUsbHost) == HID_MOUSE)
      {
        hid_app_state = HID_APP_MOUSE;
        //USBH_UsrLog("USB HID Host Mouse App...");
        HAL_Delay(1);
      }
    }
    break;

  case HID_APP_MOUSE:
    if(Appli_state == APPLICATION_READY)
    {
      //HID_MOUSE_App(&hUsbHost);
      USBH_HID_EventCallback(&hUsbHost);
    }
    break;

  case HID_APP_KEYBOARD:
    if(Appli_state == APPLICATION_READY)
    {
      //HID_KEYBRD_App(&hUsbHost);
      USBH_HID_EventCallback(&hUsbHost);
    }
    break;

  default:
    break;
  }

  if(Appli_state == APPLICATION_DISCONNECT)
  {
    Appli_state = APPLICATION_IDLE;
    //USBH_ErrLog("USB device disconnected !!! \n");
    HAL_Delay(1);
    hid_app_state = HID_APP_WAIT;
  } 
}

bool g_mouse_pressed;
int g_mouse_x = 400;
int g_mouse_y = 240;

/**
  * @brief  Main routine for Mouse application
  * @param  phost: Host handle
  * @retval None
  */
void HID_MOUSE_App(USBH_HandleTypeDef *phost)
{
  HID_MOUSE_Info_TypeDef *m_pinfo;

  m_pinfo = USBH_HID_GetMouseInfo(phost);

  if(m_pinfo != NULL)
  {
    /* Handle Mouse data position */
    HID_MOUSE_ProcessData(&mouse_info);

    if(m_pinfo->buttons[0])
    {
      //USBH_UsrLog("Left Button Pressed");
      g_mouse_pressed = true;
    } else {
      g_mouse_pressed = false;
    }


    if(m_pinfo->buttons[1])
    {
      //USBH_UsrLog("Right Button Pressed");
      HAL_Delay(1);
    }
    if(m_pinfo->buttons[2])
    {
      //USBH_UsrLog("Middle Button Pressed");
      HAL_Delay(1);
    }
  }
}

/**
  * @brief  Processes Mouse data.
  * @param  data: Mouse data to be displayed
  * @retval None
  */
static void HID_MOUSE_ProcessData(HID_MOUSE_Info_TypeDef *data)
{
  #if 0
    g_mouse_x += data->x;
    if (g_mouse_x < 0) {
      g_mouse_x = 0;
    } else if (g_mouse_x >= 800) {
      g_mouse_x = 799;
    }
    g_mouse_y += data->y;
    if (g_mouse_y < 0) {
      g_mouse_y = 0;
    } else if (g_mouse_y >= 480) {
      g_mouse_y = 479;
    }
  #else
    g_mouse_x = (int8_t)data->x;
    g_mouse_y = (int8_t)data->y;
  #endif
}

/**
  * @brief  Main routine for Keyboard application
  * @param  phost: Host handle
  * @retval None
  */
void HID_KEYBRD_App(USBH_HandleTypeDef *phost)
{
  HID_KEYBD_Info_TypeDef *k_pinfo;
  char c;
  k_pinfo = USBH_HID_GetKeybdInfo(phost);

  if(k_pinfo != NULL)
  {
    c = USBH_HID_GetASCIICode(k_pinfo);
    if(c != 0)
    {
      //USBH_UsrLog("%c", c);
      HAL_Delay(1);
    }
  }
}


/* USER CODE END 2 */

/**
  * @}
  */

/**
  * @}
  */

