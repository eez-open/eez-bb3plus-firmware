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

#ifdef EEZ_PLATFORM_CM5_RASPI
void cm5_dib1_init();
void cm5_dib1_tick();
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

//
bool g_ch1_on;
uint32_t g_ch1_u_set = 0;
uint32_t g_ch1_i_set = 0;
int32_t g_ch1_u_mon_dac;
int32_t g_ch1_i_mon_dac;
int32_t g_ch1_u_set_dac;
int32_t g_ch1_i_set_dac;

bool g_CV_ACTIVE;
bool g_CC_ACTIVE;

//
static int g_sync;

//
uint32_t g_debugDIB1Tick;
uint32_t g_debugDIB1WaitForIrq;
uint32_t g_debugDIB1SpiSuccess;
uint32_t g_debugDIB1SpiError;
uint8_t g_debugDIB1IoexpDiagFlags;
uint8_t g_debugDIB1IoexpSpiErrorCount;
uint8_t g_debugDIB1IoexpDiagExpected;
uint8_t g_debugDIB1IoexpDiagActual;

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

static int g_spiDoneDIB1 = 1;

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

#define DCP405_PLUS_TAG 0x43A2D57C

#define DCP_DATA_FLAG_OE (1 << 0)

#define DCP_DATA_STATE_CV (1 << 0)
#define DCP_DATA_STATE_CC (1 << 1)

typedef struct {
    uint32_t tag;

    // these are set by master
    unsigned OE: 1;
    unsigned CURR_RANGE: 1; // 0 - HI, 1 - LO
    unsigned OVP_EN: 1;

    // these are reported by DCP
    unsigned RSENSE_ERR: 1;
    unsigned PWRGOOD: 1;
    unsigned CC_ACTIVE: 1;
    unsigned CV_ACTIVE: 1;
    unsigned OVP_FAULT: 1;

    // these are set by master
    uint32_t u_dac;
    uint32_t i_dac;

    // these are reported by DCP
    int32_t u_mon;
    int32_t i_mon;
    int32_t u_set;
    int32_t i_set;

    uint8_t ioexp_diag_flags;
    uint8_t ioexp_spi_error_count;
    uint8_t ioexp_diag_expected;
    uint8_t ioexp_diag_actual;

    //
    CalibrationConfiguration cal_conf;
} DCP_SPI_Comm_Packet;

static_assert(sizeof(DcpSpiPacket) == 816, "DCP SPI packet layout changed");
static_assert(offsetof(DcpSpiPacket, u_dac) == 8, "Unexpected DCP SPI flags layout");
static_assert(offsetof(DcpSpiPacket, cal_conf) == 36, "Unexpected DCP calibration layout");

DCP_SPI_Comm_Packet dcp_data_tx;
DCP_SPI_Comm_Packet dcp_data_rx;
static bool g_calConfLoaded;

void dib1_tick(void) {
	if (g_spiDoneDIB1) {
        if (g_spiDoneDIB1 == 2) {
            g_debugDIB1SpiSuccess++;

	        HAL_GPIO_WritePin(DIB1_CSA_GPIO_Port, DIB1_CSA_Pin, GPIO_PIN_SET); // deselect DIB1
            g_ch1_u_mon_dac = dcp_data_rx.u_mon;
            g_ch1_i_mon_dac = dcp_data_rx.i_mon;
            g_ch1_u_set_dac = dcp_data_rx.u_set;
            g_ch1_i_set_dac = dcp_data_rx.i_set;

            g_CV_ACTIVE = dcp_data_rx.CV_ACTIVE;
            g_CC_ACTIVE = dcp_data_rx.CC_ACTIVE;

            g_debugDIB1IoexpDiagFlags = dcp_data_rx.ioexp_diag_flags;
            g_debugDIB1IoexpSpiErrorCount = dcp_data_rx.ioexp_spi_error_count;
            g_debugDIB1IoexpDiagExpected = dcp_data_rx.ioexp_diag_expected;
            g_debugDIB1IoexpDiagActual = dcp_data_rx.ioexp_diag_actual;

            if (!g_calConfLoaded) {
                g_calConfLoaded = true;

                uint32_t crc = crc32(((const uint8_t *)&dcp_data_rx.cal_conf) + sizeof(uint32_t), sizeof(dcp_data_rx.cal_conf) - sizeof(uint32_t));

                if (crc == dcp_data_rx.cal_conf.header.checksum) {
                    auto &channel = eez::psu::Channel::get(0);
                    memcpy(&channel.cal_conf, &dcp_data_rx.cal_conf, sizeof(dcp_data_rx.cal_conf));
                }
            }

            g_spiDoneDIB1 = 1;
        } else if (g_spiDoneDIB1 == 3) {
            g_debugDIB1SpiError++;
	        HAL_GPIO_WritePin(DIB1_CSA_GPIO_Port, DIB1_CSA_Pin, GPIO_PIN_SET); // deselect DIB1
            HAL_SPI_Abort(&hspi2);
            g_spiDoneDIB1 = 1;
        }

        // Is slave ready?
        if (HAL_GPIO_ReadPin(DIB1_IRQ_GPIO_Port, DIB1_IRQ_Pin) == GPIO_PIN_RESET) {
            if (g_sync == 0) {
                if (dcp_data_tx.OE != g_ch1_on) {
                    if (g_ch1_on) {
                        dcp_data_tx.OE = 1;
                    } else {
                        dcp_data_tx.OE = 0;
                    }
                    g_sync = 1;
                }
            } else if (g_sync == 1) {
                HAL_GPIO_WritePin(DIB_SYNC_GPIO_Port, DIB_SYNC_Pin, GPIO_PIN_SET);
                HAL_Delay(1);
                HAL_GPIO_WritePin(DIB_SYNC_GPIO_Port, DIB_SYNC_Pin, GPIO_PIN_RESET);
                g_sync = 0;
            }

            dcp_data_tx.u_dac = g_ch1_u_set;
            dcp_data_tx.i_dac = g_ch1_i_set;

            auto &channel = eez::psu::Channel::get(0);
            memcpy(&dcp_data_tx.cal_conf, &channel.cal_conf, sizeof(dcp_data_tx.cal_conf));

            g_spiDoneDIB1 = 0;
            HAL_GPIO_WritePin(DIB1_CSA_GPIO_Port, DIB1_CSA_Pin, GPIO_PIN_RESET); // select DIB1
            HAL_SPI_TransmitReceive_DMA(&hspi2, (uint8_t *)&dcp_data_tx, (uint8_t *)&dcp_data_rx, sizeof(DCP_SPI_Comm_Packet));
        }
    }
}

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

#ifdef EEZ_PLATFORM_CM5_RASPI
    cm5_dib1_init();
#endif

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

#ifdef EEZ_PLATFORM_STM32
    dib1_tick();
#elif defined(EEZ_PLATFORM_CM5_RASPI)
    cm5_dib1_tick();
#endif
}

extern "C" int gettimeofday(struct timeval *tv, struct timezone *_tz) {
	return 0;
}
