#include <time.h>

#ifdef EEZ_PLATFORM_STM32
#include <main.h>
#include <i2c.h>
#include <spi.h>
#endif

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <bb3/index.h>
#include <bb3/sysmcu.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/channel.h>

#include "CM5-H7.h"

using namespace eez;

extern "C" void eez_boot(void);
void touch_init(void);

#ifdef EEZ_PLATFORM_STM32
void rgb_to_hdmi_init(void);
#endif

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)
bool g_mouse_pressed;
int g_mouse_x;
int g_mouse_y;

// eth
bool eth_link_up;
bool eth_dhcp_done;
uint32_t eth_ip_addr;
#endif

//
int g_spi_sysmcu_activity;
bool g_restart_spi_sysmcu;

#ifdef EEZ_PLATFORM_STM32

// ============================================================
// STM32G071 Bootloader Communication Test (AN4286 SPI protocol)
// ============================================================

#if 0

void bl_select()
{
    HAL_GPIO_WritePin(SYSMCU_CS_GPIO_Port, SYSMCU_CS_Pin, GPIO_PIN_RESET);
}

void bl_unselect()
{
    HAL_GPIO_WritePin(SYSMCU_CS_GPIO_Port, SYSMCU_CS_Pin, GPIO_PIN_SET);
}

static int bl_wait_for_ack()
{
    // wait for ack
    uint32_t start = HAL_GetTick();
    while (HAL_GetTick() - start <= 1000)
    {
        // 2.
        bl_select();
        uint8_t tx2 = 0;
        HAL_SPI_Transmit(&hspi5, &tx2, 1, 100);
        bl_unselect();

        // 3.
        bl_select();
        uint8_t tx3 = 0;
        uint8_t rx3;
        HAL_SPI_TransmitReceive(&hspi5, &tx3, &rx3, 1, 100);
        bl_unselect();
        if (rx3 == 0x79)
        {
            // 4
            bl_select();
            uint8_t tx4 = 0x79;
            HAL_SPI_Transmit(&hspi5, &tx4, 1, 100);
            bl_unselect();

            return 1;
        }

        if (rx3 == 0x1F)
        {
            return 0;
        }
    }
    return 0;
}

static int g071_bootloader_sync(void)
{
    for (int i = 0; i < 10; i++)
    {
        // 1.
        bl_select();
        uint8_t tx1 = 0x5a;
        HAL_SPI_Transmit(&hspi5, &tx1, 1, 100);
        bl_unselect();

        if (bl_wait_for_ack())
        {
            return 1;
        }
    }

    return 0;
}

static int g071_bootloader_command(void)
{
    uint8_t tx[15];
    uint8_t rx[15];

    // get command
    tx[0] = 0x5a;
    tx[1] = 0x00;
    tx[2] = 0xff;
    HAL_SPI_Transmit(&hspi5, tx, 3, 100);

    if (!bl_wait_for_ack())
    {
        return 0;
    }

    //
    tx[0] = 0xFF;
    tx[1] = 0xFF;
    tx[2] = 0x00;
    HAL_SPI_TransmitReceive(&hspi5, tx, rx, 15, 100);

    return bl_wait_for_ack();
}

#endif

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

int g_spiDoneDIB1 = 1;

void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi) {
    if (hspi == &hspi5) {
	    g_spiDoneSYSMCU = 2;
    } else if (hspi == &hspi2) {
	    g_spiDoneDIB1 = 2;
    }
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi) {
    if (hspi == &hspi5) {
	    g_spiDoneSYSMCU = 3;
    } else if (hspi == &hspi2) {
	    g_spiDoneDIB1 = 3;
    }
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////


////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

#endif // EEZ_PLATFORM_STM32

extern "C" void firmware_init(void)
{
#ifdef EEZ_PLATFORM_STM32
    rgb_to_hdmi_init();
#endif

    sysmcu_init();

#if !defined(EEZ_PLATFORM_SIMULATOR)
    touch_init();
#endif

#if defined(EEZ_PLATFORM_STM32)
    // Change baud rate prescaler (SPI2 600 Mhz):
    //  128:  4.6875  MBit/s
    //  64:  9.375   MBit/s -> works reliably when DCP405+ firmware is compiled with the -O2
    //  32:  18.75   MBit/s
    //  16:   37.5    MBit/s
    //  8:   75      MBit/s
    //  4:   150     MBit/s
    MODIFY_REG(hspi2.Instance->CFG1, SPI_CFG1_MBR_Msk, SPI_BAUDRATEPRESCALER_32);
#endif
}

extern "C" void firmware_tick(void)
{
#ifdef EEZ_PLATFORM_STM32
    HAL_GPIO_WritePin(LED_nACT_GPIO_Port, LED_nACT_Pin, HAL_GetTick() % 500 < 250 ? GPIO_PIN_SET : GPIO_PIN_RESET);
#endif

    //HAL_GPIO_WritePin(USB_FS_SEL_GPIO_Port, USB_FS_SEL_Pin, GPIO_PIN_SET);

    sysmcu_tick();
}

extern "C" int gettimeofday(struct timeval *tv, struct timezone *_tz) {
	return 0;
}
