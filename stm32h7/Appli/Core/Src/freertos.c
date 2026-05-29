/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : freertos.c
  * Description        : Code for freertos applications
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
#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "FreeRTOS.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "cmsis_os2.h"

#include "lwip.h"
#include "lwip/err.h"
#include "lwip/netifapi.h"
#include "lwip/ip4_addr.h"
#include "lwip/etharp.h"
#include "lan8742.h"

#include <stdbool.h>

// #include "usb_device.h"
// #include "usbd_cdc_if.h"

void eez_boot(void);

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

#define ETH_STATIC_IP_MODE 0
#define ETH_STATIC_IP_ADDR0 192
#define ETH_STATIC_IP_ADDR1 168
#define ETH_STATIC_IP_ADDR2 1
#define ETH_STATIC_IP_ADDR3 222
#define ETH_STATIC_IP_MASK0 255
#define ETH_STATIC_IP_MASK1 255
#define ETH_STATIC_IP_MASK2 255
#define ETH_STATIC_IP_MASK3 0
#define ETH_STATIC_IP_GW0 192
#define ETH_STATIC_IP_GW1 168
#define ETH_STATIC_IP_GW2 1
#define ETH_STATIC_IP_GW3 1
#define ETH_PHY_RESET_ASSERT_MS 20
#define ETH_PHY_RESET_DEASSERT_MS 200
#define ETH_DHCP_RETRY_PERIOD_MS 2000U
#define ETH_ARP_ANNOUNCE_PERIOD_MS 2000U

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */
osThreadId_t ethernetTaskHandle;
const osThreadAttr_t ethernetTask_attributes = {
  .name = "ethernetTask",
  .stack_size = 512 * 2,
  .priority = (osPriority_t) osPriorityBelowNormal,
};

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN Variables */
/* USER CODE END Variables */
/* Definitions for defaultTask */
osThreadId_t defaultTaskHandle;
const osThreadAttr_t defaultTask_attributes = {
  .name = "defaultTask",
  .stack_size = 1024 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN FunctionPrototypes */
void StartEthernetTask(void *argument);
/* USER CODE END FunctionPrototypes */

void StartDefaultTask(void *argument);

void MX_FREERTOS_Init(void); /* (MISRA C 2004 rule 8.1) */

/**
  * @brief  FreeRTOS initialization
  * @param  None
  * @retval None
  */
void MX_FREERTOS_Init(void) {
  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* USER CODE BEGIN RTOS_MUTEX */
  /* add mutexes, ... */
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* USER CODE BEGIN RTOS_QUEUES */
  /* add queues, ... */
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of defaultTask */
  defaultTaskHandle = osThreadNew(StartDefaultTask, NULL, &defaultTask_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  /* add threads, ... */
  ethernetTaskHandle = osThreadNew(StartEthernetTask, NULL, &ethernetTask_attributes);
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  /* USER CODE END RTOS_EVENTS */

}

/* USER CODE BEGIN Header_StartDefaultTask */
/**
  * @brief  Function implementing the defaultTask thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartDefaultTask */
void StartDefaultTask(void *argument)
{
  /* USER CODE BEGIN StartDefaultTask */
  eez_boot();
  vTaskDelete(NULL);
  /* USER CODE END StartDefaultTask */
}

/* Private application code --------------------------------------------------*/
/* USER CODE BEGIN Application */

extern struct netif gnetif;
extern lan8742_Object_t LAN8742;

bool eth_link_up = false;
bool eth_dhcp_done = false;
uint32_t eth_ip_addr;
volatile uint32_t g_eth_dbg_dhcp_start_count;
volatile uint32_t g_eth_dbg_dhcp_start_ok_count;
volatile uint32_t g_eth_dbg_dhcp_start_err_count;
volatile int32_t g_eth_dbg_dhcp_start_last_err;
volatile uint32_t g_eth_dbg_dhcp_bound_count;
volatile uint32_t g_eth_dbg_dhcp_last_supplied;
volatile uint32_t g_eth_dbg_arp_announce_count;
volatile uint32_t g_eth_dbg_arp_announce_ok_count;
volatile uint32_t g_eth_dbg_arp_announce_err_count;
volatile int32_t g_eth_dbg_arp_announce_last_err;
volatile uint32_t g_eth_dbg_phy_reg_bmcr;
volatile uint32_t g_eth_dbg_phy_reg_bsr;
volatile uint32_t g_eth_dbg_phy_reg_scsr;
volatile uint32_t g_eth_dbg_phy_reg_read_count;
volatile uint32_t g_eth_dbg_phy_reg_read_err_count;

static void eth_restart_dhcp(void) {
  err_t dhcp_start_err;

  netifapi_dhcp_stop(&gnetif);
  g_eth_dbg_dhcp_start_count++;
  dhcp_start_err = netifapi_dhcp_start(&gnetif);
  g_eth_dbg_dhcp_start_last_err = (int32_t)dhcp_start_err;
  if (dhcp_start_err == ERR_OK) {
    g_eth_dbg_dhcp_start_ok_count++;
  } else {
    g_eth_dbg_dhcp_start_err_count++;
  }
}

static err_t eth_send_gratuitous_arp_netif_fn(struct netif *netif) {
  return etharp_request(netif, netif_ip4_addr(netif));
}

static void eth_send_gratuitous_arp(void) {
  err_t arp_err;

  g_eth_dbg_arp_announce_count++;
  arp_err = netifapi_netif_common(&gnetif, NULL, eth_send_gratuitous_arp_netif_fn);
  g_eth_dbg_arp_announce_last_err = (int32_t)arp_err;
  if (arp_err == ERR_OK) {
    g_eth_dbg_arp_announce_ok_count++;
  } else {
    g_eth_dbg_arp_announce_err_count++;
  }
}

static void eth_read_phy_diag_regs(void) {
  uint32_t reg_val;
  int32_t read_err;

  g_eth_dbg_phy_reg_read_count++;

  read_err = LAN8742.IO.ReadReg(LAN8742.DevAddr, LAN8742_BCR, &reg_val);
  if (read_err == 0) {
    g_eth_dbg_phy_reg_bmcr = reg_val;
  } else {
    g_eth_dbg_phy_reg_read_err_count++;
  }

  read_err = LAN8742.IO.ReadReg(LAN8742.DevAddr, LAN8742_BSR, &reg_val);
  if (read_err == 0) {
    g_eth_dbg_phy_reg_bsr = reg_val;
  } else {
    g_eth_dbg_phy_reg_read_err_count++;
  }

  read_err = LAN8742.IO.ReadReg(LAN8742.DevAddr, LAN8742_PHYSCSR, &reg_val);
  if (read_err == 0) {
    g_eth_dbg_phy_reg_scsr = reg_val;
  } else {
    g_eth_dbg_phy_reg_read_err_count++;
  }
}

void ethernet_init(void) {
#if 0
  HAL_GPIO_WritePin(ETH_RESET_GPIO_Port, ETH_RESET_Pin, GPIO_PIN_RESET);
  osDelay(ETH_PHY_RESET_ASSERT_MS);
  HAL_GPIO_WritePin(ETH_RESET_GPIO_Port, ETH_RESET_Pin, GPIO_PIN_SET);
  osDelay(ETH_PHY_RESET_DEASSERT_MS);
  MX_LWIP_Init();
#endif
}

void ethernet_tick(void) {
  static uint32_t last_dhcp_retry_tick = 0;
  static uint32_t last_arp_announce_tick = 0;
  static uint32_t last_phy_diag_tick = 0;

  if (eth_link_up) {
#if ETH_STATIC_IP_MODE
    eth_dhcp_done = true;
    eth_ip_addr = gnetif.ip_addr.addr;
    g_eth_dbg_dhcp_last_supplied = 1U;
#else
    bool supplied = dhcp_supplied_address(&gnetif);
    uint32_t now = HAL_GetTick();

    if ((now - last_phy_diag_tick) >= 1000U) {
      last_phy_diag_tick = now;
      eth_read_phy_diag_regs();
    }

    if ((now - last_arp_announce_tick) >= ETH_ARP_ANNOUNCE_PERIOD_MS) {
      last_arp_announce_tick = now;
      eth_send_gratuitous_arp();
    }

    g_eth_dbg_dhcp_last_supplied = supplied ? 1U : 0U;
    if (supplied) {
      if (!eth_dhcp_done) {
        g_eth_dbg_dhcp_bound_count++;
      }
      eth_dhcp_done = true;
      eth_ip_addr = gnetif.ip_addr.addr;
    } else {
      if ((now - last_dhcp_retry_tick) >= ETH_DHCP_RETRY_PERIOD_MS) {
        last_dhcp_retry_tick = now;
        eth_restart_dhcp();
      }
      eth_dhcp_done = false;
    }
#endif
  } else {
    last_dhcp_retry_tick = HAL_GetTick();
    last_arp_announce_tick = HAL_GetTick();
    last_phy_diag_tick = HAL_GetTick();
    eth_dhcp_done = false;
  }
}

void on_eth_link_up(void) {
  eth_link_up = true;

#if ETH_STATIC_IP_MODE
  ip4_addr_t ipaddr;
  ip4_addr_t netmask;
  ip4_addr_t gw;

  IP4_ADDR(&ipaddr, ETH_STATIC_IP_ADDR0, ETH_STATIC_IP_ADDR1, ETH_STATIC_IP_ADDR2, ETH_STATIC_IP_ADDR3);
  IP4_ADDR(&netmask, ETH_STATIC_IP_MASK0, ETH_STATIC_IP_MASK1, ETH_STATIC_IP_MASK2, ETH_STATIC_IP_MASK3);
  IP4_ADDR(&gw, ETH_STATIC_IP_GW0, ETH_STATIC_IP_GW1, ETH_STATIC_IP_GW2, ETH_STATIC_IP_GW3);

  netifapi_dhcp_stop(&gnetif);
  netifapi_netif_set_addr(&gnetif, &ipaddr, &netmask, &gw);
  eth_ip_addr = gnetif.ip_addr.addr;
  eth_dhcp_done = true;
  g_eth_dbg_dhcp_last_supplied = 1U;
#else
  eth_restart_dhcp();
  eth_send_gratuitous_arp();
#endif
}

void on_eth_link_down(void) {
    eth_link_up = false;
}

void StartEthernetTask(void *argument) {
    ethernet_init();
    while (true) {
        ethernet_tick();
        HAL_Delay(100);
    }
}

/* USER CODE END Application */

