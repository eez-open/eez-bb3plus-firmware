#include <eez/conf-internal.h>

#include <memory.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/persist_conf.h>
#include <bb3/mcu/encoder.h>
#include <bb3/tasks.h>

#include <bb3/STM32G071_USB_test.h>

using namespace eez;

int g_spiDoneSYSMCU = 1;

bool g_persistConfReady = false;

// user sw
bool g_user_sw1;
bool g_user_sw2;
bool g_user_sw3;
bool g_user_sw4;

// encoder
int32_t g_encoder_value;
bool g_encoder_sw;
uint32_t g_encoder_sel;

bool g_touch_irq;

uint32_t g_debugSysmcuSpiSuccess;
uint32_t g_debugSysmcuSpiError;

static char g_testSysmcuProgReport[2048];
static int g_testSysmcuBootloaderResult;
static volatile bool g_testSysmcuBootloaderFinished;
static int g_testSysmcuProgResult;
static volatile bool g_testSysmcuProgFinished;

const char *test_sysmcu_prog_report() {
    return g_testSysmcuProgReport;
}

#ifdef EEZ_PLATFORM_STM32
#include "main.h"
#include "i2c.h"
#include "spi.h"
#include "usart.h"

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// TCA9554A I/O Expander

// TCA9554A IO Expander on hi2c2 (A0, A1, A2 tied to GND)
#define TCA9554A_I2C_ADDR (0x39 << 1) // 7-bit address 0x38, shifted for HAL
#define TCA9554A_INPUT_REG 0x00
#define TCA9554A_OUTPUT_REG 0x01
#define TCA9554A_CONFIG_REG 0x03

// TCA9554A initialization - configure pins and enable pull-ups
uint8_t tca9554a_init(void)
{
    // Configuration register (0x03): set pins 0-5 as inputs with integrated pull-ups
    // Bit 0-3: Key inputs (with pull-up)
    // Bit 4: Not used (set as input)
    // Bit 5: Touch IRQ input (with pull-up)
    // Bit 6: Capacitive Touch WAKE output
	// Bit 7: Resistive Touch Enable output (not used)
    uint8_t config = 0x3F; // 0011 1111

    if (HAL_I2C_Mem_Write(&hi2c2, TCA9554A_I2C_ADDR, TCA9554A_CONFIG_REG,
                          I2C_MEMADD_SIZE_8BIT, &config, 1, HAL_MAX_DELAY) != HAL_OK)
    {
        return 1; // Error
    }
    return 0; // Success
}

// TCA9554A test function - reads IO expander inputs
uint8_t tca9554a_read_inputs(uint8_t *inputs)
{
    // Read input port register (register 0x00)
    if (HAL_I2C_Mem_Read(&hi2c2, TCA9554A_I2C_ADDR, TCA9554A_INPUT_REG,
                         I2C_MEMADD_SIZE_8BIT, inputs, 1, HAL_MAX_DELAY) != HAL_OK)
    {
        return 1; // Error
    }
    return 0; // Success
}

uint8_t tca9554a_write_outputs(uint8_t outputs)
{
    // Read input port register (register 0x00)
    if (HAL_I2C_Mem_Write(&hi2c2, TCA9554A_I2C_ADDR, TCA9554A_OUTPUT_REG,
                         I2C_MEMADD_SIZE_8BIT, &outputs, 1, HAL_MAX_DELAY) != HAL_OK)
    {
        return 1; // Error
    }
    return 0; // Success
}

////////////////////////////////////////////////////////////////////////////////

#define SYSMCU_TAG 0xA2EF1780

typedef struct {
    uint32_t tag;

	// output
	int32_t encoder_value_delta;
	uint32_t encoder_sw;

	// input & output
	uint8_t persist_conf[512 - 8];
} SYSMCU_Data;

EXTRAM_DATA SYSMCU_Data sysmcu_data_tx;
EXTRAM_DATA SYSMCU_Data sysmcu_data_rx;

extern "C" void MX_SPI5_Init(void);
extern "C" void MX_UART7_Init(void);

static bool g_sysmcuProgMode;
static bool g_sysmcuProgSuspendSpi;
static uint32_t g_sysmcuProgDeadlineTick;

typedef struct {
    uint32_t bytesTransferred;
    uint32_t totalBytes;
    uint32_t lastAddress;
    uint32_t lastChunkSize;
    uint32_t lastRetry;
    uint32_t lastSpiError;
    uint8_t lastRx;
    int lastError;
    const char *lastStage;
} SYSMCU_ProgStatus;

static const uint8_t SYSMCU_BL_CMD_WRITE_MEMORY = 0x31;
static const uint8_t SYSMCU_BL_CMD_EXTENDED_ERASE = 0x44;
static const uint8_t SYSMCU_BL_SPI_SOF = 0x5A;
static const uint8_t SYSMCU_BL_ACK = 0x79;
static const uint8_t SYSMCU_BL_BUSY = 0xA5;
static const uint32_t SYSMCU_BL_FLASH_START_ADDRESS = 0x08000000;
static const uint32_t SYSMCU_BL_ACK_TIMEOUT_MS = 10000;
static const uint32_t SYSMCU_BL_WRITE_CMD_ACK_TIMEOUT_MS = 60000;
static const uint32_t SYSMCU_BL_ERASE_TIMEOUT_MS = 60000;
static const uint32_t SYSMCU_BL_CHUNK_SIZE = 256;
static const uint32_t SYSMCU_BL_SPI_TIMEOUT_MS = 1000;
static const uint32_t SYSMCU_BL_CHUNK_RETRIES = 3;
static const uint32_t SYSMCU_BL_SEND_CMD_RETRIES = 2;
static const uint32_t SYSMCU_BL_ERASE_RETRIES = 3;
static const uint32_t SYSMCU_PROG_MAX_DURATION_MS = 120000;
static const uint32_t SYSMCU_PROG_WAIT_MAX_MS = 130000;
static const uint32_t SYSMCU_PSU_MSG_SEND_TIMEOUT_MS = 1000;

static int sysmcu_prog_is_timed_out(void) {
    if (g_sysmcuProgDeadlineTick == 0) {
        return 0;
    }

    return (int32_t)(HAL_GetTick() - g_sysmcuProgDeadlineTick) >= 0;
}

static void sysmcu_bl_set_error(SYSMCU_ProgStatus *status, int error, const char *stage) {
    if (!status) {
        return;
    }

    status->lastError = error;
    status->lastStage = stage;
    status->lastSpiError = hspi5.ErrorCode;
}

static void sysmcu_prog_report_reset(void) {
    g_testSysmcuProgReport[0] = 0;
}

static void sysmcu_prog_report_append(const char *fmt, ...) {
    size_t len = strlen(g_testSysmcuProgReport);
    if (len >= sizeof(g_testSysmcuProgReport) - 1) {
        return;
    }

    va_list args;
    va_start(args, fmt);
    vsnprintf(g_testSysmcuProgReport + len, sizeof(g_testSysmcuProgReport) - len, fmt, args);
    va_end(args);
}

static void sysmcu_bl_select() {
    HAL_GPIO_WritePin(SYSMCU_CS_GPIO_Port, SYSMCU_CS_Pin, GPIO_PIN_RESET);
}

static void sysmcu_bl_unselect() {
    HAL_GPIO_WritePin(SYSMCU_CS_GPIO_Port, SYSMCU_CS_Pin, GPIO_PIN_SET);
}

static void sysmcu_prog_release_spi5(void) {
    HAL_GPIO_WritePin(SYSMCU_CS_GPIO_Port, SYSMCU_CS_Pin, GPIO_PIN_SET);

    if (g_spiDoneSYSMCU == 0) {
        HAL_SPI_Abort(&hspi5);
    }

    g_spiDoneSYSMCU = 1;
}

static void sysmcu_prog_init_uart_tx_pin_as_gpio(void) {
    //HAL_UART_DeInit(&huart7);
    HAL_GPIO_DeInit(UART_TX_DOUT1_GPIO_Port, UART_TX_DOUT1_Pin);

    GPIO_InitTypeDef GPIO_InitStruct = { 0 };
    GPIO_InitStruct.Pin = UART_TX_DOUT1_Pin;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(UART_TX_DOUT1_GPIO_Port, &GPIO_InitStruct);
}

static void sysmcu_prog_restore_runtime_peripherals(void) {
    //MX_UART7_Init();
    MX_SPI5_Init();

    MODIFY_REG(hspi5.Instance->CFG1, SPI_CFG1_MBR_Msk, SPI_BAUDRATEPRESCALER_64);
    HAL_GPIO_WritePin(SYSMCU_CS_GPIO_Port, SYSMCU_CS_Pin, GPIO_PIN_SET);
}

static int sysmcu_bl_tx(const uint8_t *data, uint16_t size) {
    return HAL_SPI_Transmit(&hspi5, (uint8_t *)data, size, SYSMCU_BL_SPI_TIMEOUT_MS) == HAL_OK;
}

static int sysmcu_bl_txrx(const uint8_t *tx, uint8_t *rx, uint16_t size) {
    return HAL_SPI_TransmitReceive(&hspi5, (uint8_t *)tx, rx, size, SYSMCU_BL_SPI_TIMEOUT_MS) == HAL_OK;
}

static int sysmcu_bl_wait_for_ack(SYSMCU_ProgStatus *status, const char *stage, uint32_t timeoutMs = SYSMCU_BL_ACK_TIMEOUT_MS) {
    uint32_t startTick = HAL_GetTick();

    while (HAL_GetTick() - startTick <= timeoutMs) {
        if (sysmcu_prog_is_timed_out()) {
            sysmcu_bl_set_error(status, -70, "overall-timeout");
            return 0;
        }

        sysmcu_bl_select();
        uint8_t tx2 = 0;
        if (!sysmcu_bl_tx(&tx2, 1)) {
            sysmcu_bl_unselect();
            sysmcu_bl_set_error(status, -10, stage);
            return 0;
        }
        sysmcu_bl_unselect();

        sysmcu_bl_select();
        uint8_t tx3 = 0;
        uint8_t rx3 = 0;
        if (!sysmcu_bl_txrx(&tx3, &rx3, 1)) {
            sysmcu_bl_unselect();
            sysmcu_bl_set_error(status, -11, stage);
            return 0;
        }
        sysmcu_bl_unselect();

        if (status) {
            status->lastRx = rx3;
        }

        if (rx3 == 0x79) {
            sysmcu_bl_select();
            uint8_t tx4 = 0x79;
            if (!sysmcu_bl_tx(&tx4, 1)) {
                sysmcu_bl_unselect();
                sysmcu_bl_set_error(status, -12, stage);
                return 0;
            }
            sysmcu_bl_unselect();

            return 1;
        }

        if (rx3 == 0x1F) {
            sysmcu_bl_set_error(status, -13, stage);
            return 0;
        }

        if (rx3 == SYSMCU_BL_BUSY) {
            // Mirror ACK handshake behavior for BUSY to keep protocol state aligned.
            sysmcu_bl_select();
            uint8_t txBusy = SYSMCU_BL_BUSY;
            if (!sysmcu_bl_tx(&txBusy, 1)) {
                sysmcu_bl_unselect();
                sysmcu_bl_set_error(status, -15, stage);
                return 0;
            }
            sysmcu_bl_unselect();
            osDelay(1);
        }
    }

    sysmcu_bl_set_error(status, -14, stage);

    return 0;
}

static int sysmcu_bl_sync(SYSMCU_ProgStatus *status) {
    for (int i = 0; i < 10; i++) {
        if (sysmcu_prog_is_timed_out()) {
            sysmcu_bl_set_error(status, -70, "overall-timeout");
            return 0;
        }

        sysmcu_bl_select();
        uint8_t tx1 = SYSMCU_BL_SPI_SOF;
        if (!sysmcu_bl_tx(&tx1, 1)) {
            sysmcu_bl_unselect();
            sysmcu_bl_set_error(status, -20, "sync");
            return 0;
        }
        sysmcu_bl_unselect();

        if (sysmcu_bl_wait_for_ack(status, "sync")) {
            return 1;
        }
    }

    sysmcu_bl_set_error(status, -21, "sync");

    return 0;
}

static void sysmcu_prog_reset_lines(void) {
    // For now, disable this
#if 0
    HAL_GPIO_WritePin(DIB1_CSA_GPIO_Port, DIB1_CSA_Pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(SYSMCU_CS_GPIO_Port, SYSMCU_CS_Pin, GPIO_PIN_SET);
#endif
}

static int sysmcu_bl_send_cmd(SYSMCU_ProgStatus *status, const char *stage, uint8_t cmd, uint32_t ackTimeoutMs = SYSMCU_BL_ACK_TIMEOUT_MS) {
    for (uint32_t attempt = 0; attempt < SYSMCU_BL_SEND_CMD_RETRIES; attempt++) {
        uint8_t tx[3] = { SYSMCU_BL_SPI_SOF, cmd, (uint8_t)(cmd ^ 0xFF) };

        sysmcu_bl_select();
        if (!sysmcu_bl_tx(tx, 3)) {
            sysmcu_bl_unselect();
            sysmcu_bl_set_error(status, -60, stage);
            return 0;
        }
        sysmcu_bl_unselect();

        if (sysmcu_bl_wait_for_ack(status, stage, ackTimeoutMs)) {
            return 1;
        }

        if (attempt + 1 < SYSMCU_BL_SEND_CMD_RETRIES) {
            // Retry command after re-sync if ACK timed out or NACKed.
            sysmcu_bl_sync(status);
            osDelay(1);
        }
    }

    return 0;
}

static int sysmcu_bl_erase_all(SYSMCU_ProgStatus *status) {
    uint8_t erasePayload[3] = { 0xFF, 0xFF, 0x00 };

    for (uint32_t attempt = 0; attempt < SYSMCU_BL_ERASE_RETRIES; attempt++) {
        if (sysmcu_prog_is_timed_out()) {
            sysmcu_bl_set_error(status, -70, "overall-timeout");
            return 0;
        }

        if (!sysmcu_bl_send_cmd(status, "erase-cmd", SYSMCU_BL_CMD_EXTENDED_ERASE)) {
            if (attempt + 1 < SYSMCU_BL_ERASE_RETRIES) {
                sysmcu_bl_sync(status);
                osDelay(2);
                continue;
            }
            return 0;
        }

        sysmcu_bl_select();
        if (!sysmcu_bl_tx(erasePayload, sizeof(erasePayload))) {
            sysmcu_bl_unselect();
            sysmcu_bl_set_error(status, -31, "erase-payload");
            return 0;
        }
        sysmcu_bl_unselect();

        uint32_t startTick = HAL_GetTick();
        while (HAL_GetTick() - startTick <= SYSMCU_BL_ERASE_TIMEOUT_MS) {
            if (sysmcu_prog_is_timed_out()) {
                sysmcu_bl_set_error(status, -70, "overall-timeout");
                return 0;
            }

            // Check frequently instead of one long wait-for-ack block.
            if (sysmcu_bl_wait_for_ack(status, "erase-ack", 250)) {
                return 1;
            }

            // Some targets keep returning BUSY without a final ACK.
            // Probe readiness by attempting a fresh sync; once sync succeeds,
            // we can continue with write commands.
            if (status && status->lastRx == SYSMCU_BL_BUSY) {
                if (sysmcu_bl_sync(status)) {
                    return 1;
                }
            }

            osDelay(2);
        }

        if (attempt + 1 < SYSMCU_BL_ERASE_RETRIES) {
            sysmcu_bl_set_error(status, -32, "erase-timeout-retry");
            sysmcu_bl_sync(status);
            osDelay(2);
            continue;
        }

        sysmcu_bl_set_error(status, -32, "erase-timeout");
        return 0;
    }

    return 0;
}

static int sysmcu_bl_write_memory(SYSMCU_ProgStatus *status, uint32_t address, const uint8_t *data, uint32_t dataLen) {
    if (status) {
        status->lastAddress = address;
        status->lastChunkSize = dataLen;
    }

    if (dataLen == 0 || dataLen > SYSMCU_BL_CHUNK_SIZE) {
        sysmcu_bl_set_error(status, -40, "write-arg");
        return 0;
    }

    uint8_t addrAndCrc[5] = {
        (uint8_t)(address >> 24),
        (uint8_t)((address >> 16) & 0xFF),
        (uint8_t)((address >> 8) & 0xFF),
        (uint8_t)(address & 0xFF),
        0
    };
    addrAndCrc[4] = addrAndCrc[0] ^ addrAndCrc[1] ^ addrAndCrc[2] ^ addrAndCrc[3];

    uint8_t numBytes = (uint8_t)(dataLen - 1);
    uint8_t crc = numBytes;
    for (uint32_t i = 0; i < dataLen; i++) {
        crc ^= data[i];
    }

    if (!sysmcu_bl_send_cmd(status, "write-cmd", SYSMCU_BL_CMD_WRITE_MEMORY, SYSMCU_BL_WRITE_CMD_ACK_TIMEOUT_MS)) {
        return 0;
    }

    sysmcu_bl_select();
    if (!sysmcu_bl_tx(addrAndCrc, sizeof(addrAndCrc))) {
        sysmcu_bl_unselect();
        sysmcu_bl_set_error(status, -42, "write-address");
        return 0;
    }
    sysmcu_bl_unselect();

    if (!sysmcu_bl_wait_for_ack(status, "write-address-ack")) {
        return 0;
    }

    sysmcu_bl_select();
    if (!sysmcu_bl_tx(&numBytes, 1)) {
        sysmcu_bl_unselect();
        sysmcu_bl_set_error(status, -43, "write-size");
        return 0;
    }
    if (!sysmcu_bl_tx(data, (uint16_t)dataLen)) {
        sysmcu_bl_unselect();
        sysmcu_bl_set_error(status, -44, "write-data");
        return 0;
    }
    if (!sysmcu_bl_tx(&crc, 1)) {
        sysmcu_bl_unselect();
        sysmcu_bl_set_error(status, -45, "write-crc");
        return 0;
    }
    sysmcu_bl_unselect();

    if (!sysmcu_bl_wait_for_ack(status, "write-data-ack")) {
        return 0;
    }

    if (status) {
        status->bytesTransferred += dataLen;
        status->lastError = 0;
        status->lastStage = "write-ok";
    }

    return 1;
}

static int sysmcu_bl_upload_firmware(SYSMCU_ProgStatus *status, const uint8_t *firmware, uint32_t firmwareLen) {
    if (!firmware || firmwareLen == 0) {
        sysmcu_bl_set_error(status, -50, "upload-arg");
        return 0;
    }

    if (!sysmcu_bl_erase_all(status)) {
        return 0;
    }

    uint32_t address = SYSMCU_BL_FLASH_START_ADDRESS;
    uint32_t offset = 0;

    while (offset < firmwareLen) {
        if (sysmcu_prog_is_timed_out()) {
            sysmcu_bl_set_error(status, -70, "overall-timeout");
            return 0;
        }

        uint32_t remaining = firmwareLen - offset;
        uint32_t chunkSize = remaining > SYSMCU_BL_CHUNK_SIZE ? SYSMCU_BL_CHUNK_SIZE : remaining;

        int writeOk = 0;
        for (uint32_t retry = 0; retry < SYSMCU_BL_CHUNK_RETRIES; retry++) {
            if (status) {
                status->lastRetry = retry + 1;
            }

            if (retry > 0) {
                // Re-sync before retrying the same chunk to recover from framing loss.
                sysmcu_bl_sync(status);
                osDelay(1);
            }

            if (sysmcu_bl_write_memory(status, address, firmware + offset, chunkSize)) {
                writeOk = 1;
                break;
            }
        }

        if (!writeOk) {
            return 0;
        }

        address += chunkSize;
        offset += chunkSize;

        // Give the target bootloader a short gap between write commands.
        osDelay(1);
    }

    return 1;
}

void spi_tick(void) {
	if (g_sysmcuProgSuspendSpi) {
		return;
	}

	if (g_spiDoneSYSMCU) {
        if (g_spiDoneSYSMCU == 2) {
            g_debugSysmcuSpiSuccess++;

	        HAL_GPIO_WritePin(SYSMCU_CS_GPIO_Port, SYSMCU_CS_Pin, GPIO_PIN_SET); // deselect SYSMCU

            if (sysmcu_data_rx.tag == SYSMCU_TAG) {
                if (!g_persistConfReady) {
                    g_persistConfReady = true;
                    eez::psu::persist_conf::setPersistConf(sysmcu_data_rx.persist_conf, sizeof(sysmcu_data_rx.persist_conf));
                }

                g_encoder_value += sysmcu_data_rx.encoder_value_delta;

#if defined(EEZ_PLATFORM_STM32)
                eez::mcu::encoder::write(sysmcu_data_rx.encoder_value_delta);
#endif

                g_encoder_sw = sysmcu_data_rx.encoder_sw;
            }

            g_spiDoneSYSMCU = 1;
        } else if (g_spiDoneSYSMCU == 3) {
            g_debugSysmcuSpiError++;

	        HAL_GPIO_WritePin(SYSMCU_CS_GPIO_Port, SYSMCU_CS_Pin, GPIO_PIN_SET); // deselect SYSMCU
            HAL_SPI_Abort(&hspi5);
            g_spiDoneSYSMCU = 1;
        }

        // Is slave ready?
        if (HAL_GPIO_ReadPin(SYSMCU_IRQ_GPIO_Port, SYSMCU_IRQ_Pin) == GPIO_PIN_RESET) {
            sysmcu_data_tx = sysmcu_data_rx;
            eez::psu::persist_conf::getPersistConf(sysmcu_data_tx.persist_conf, sizeof(sysmcu_data_tx.persist_conf));

            g_spiDoneSYSMCU = 0;
            HAL_GPIO_WritePin(SYSMCU_CS_GPIO_Port, SYSMCU_CS_Pin, GPIO_PIN_RESET); // select SYSMCU
            HAL_SPI_TransmitReceive_DMA(&hspi5, (uint8_t *)&sysmcu_data_tx, (uint8_t *)&sysmcu_data_rx, sizeof(SYSMCU_Data));
        }
    }
}

void sysmcu_init() {
   // Initialize TCA9554A IO Expander with pull-ups on input pins
    tca9554a_init();
    tca9554a_write_outputs(0xFF); // Capacitive Touch WAKE output

    // Change baud rate prescaler (SPI5 300 Mhz): 
    //  128: 2.34375 MBit/s 
    //  64:  4.6875  MBit/s   -> works reliably when SYSMCU firmware is compiled with the -O2
    //  32:  9.375   MBit/s
    //  16:  18.75   MBit/s
    //  8:   37.5    MBit/s
    //  4:   75      MBit/s
    //  2:   150     MBit/s
    MODIFY_REG(hspi5.Instance->CFG1, SPI_CFG1_MBR_Msk, SPI_BAUDRATEPRESCALER_64);
}

void sysmcu_tick() {
    // Read inputs from TCA9554A IO Expander
    uint8_t io_inputs;
    if (tca9554a_read_inputs(&io_inputs) == 0) {
        g_user_sw1 = (io_inputs >> 0) & 1 ? false : true;
        g_user_sw2 = (io_inputs >> 1) & 1 ? false : true;
        g_user_sw3 = (io_inputs >> 2) & 1 ? false : true;
        g_user_sw4 = (io_inputs >> 3) & 1 ? false : true;
        g_touch_irq = (io_inputs >> 5) & 1 ? true : false;
    }

    spi_tick();
}

static int do_test_sysmcu_bootloader(void) {
    // Enter bootloader on SYSMCU

    // - UART_TX/DOUT1 (PF7) -> LOW
    // - DIB_SYNC (PG3) -> LOW
    // - DIB1_CSA (PB4) and SYSMCU_CS (PG14) -> LOW
    // - Short pulse (< 1ms) on DIB_SYNC (PG3)
    // - Pulse (200 ms) on UART_TX/DOUT1 (PF7)

    // Now, bootloader is ready.

    // For now, just try to connect with the Bootloader using SPI. Which means that normal SPI communication (see above) must be suspended.

    sysmcu_prog_init_uart_tx_pin_as_gpio();

    HAL_GPIO_WritePin(UART_TX_DOUT1_GPIO_Port, UART_TX_DOUT1_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(DIB_SYNC_GPIO_Port, DIB_SYNC_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(DIB1_CSA_GPIO_Port, DIB1_CSA_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(SYSMCU_CS_GPIO_Port, SYSMCU_CS_Pin, GPIO_PIN_RESET);

    HAL_GPIO_WritePin(DIB_SYNC_GPIO_Port, DIB_SYNC_Pin, GPIO_PIN_SET);
    HAL_Delay(1);
    HAL_GPIO_WritePin(DIB_SYNC_GPIO_Port, DIB_SYNC_Pin, GPIO_PIN_RESET);

    HAL_GPIO_WritePin(UART_TX_DOUT1_GPIO_Port, UART_TX_DOUT1_Pin, GPIO_PIN_SET);
    HAL_Delay(200);
    HAL_GPIO_WritePin(UART_TX_DOUT1_GPIO_Port, UART_TX_DOUT1_Pin, GPIO_PIN_RESET);

    HAL_Delay(50);

    return 1;
}

int test_sysmcu_bootloader(void) {
    if (!isPsuThread()) {
        g_testSysmcuBootloaderFinished = false;

        sendMessageToPsu(PSU_MESSAGE_SYSMCU_BOOTLOADER_TEST, 0, SYSMCU_PSU_MSG_SEND_TIMEOUT_MS);

        uint32_t waitStartTick = HAL_GetTick();
        while (!g_testSysmcuBootloaderFinished) {
            if (HAL_GetTick() - waitStartTick > SYSMCU_PROG_WAIT_MAX_MS) {
                return 50000;
            }
            osDelay(1);
        }

        return g_testSysmcuBootloaderResult;
    }

    g_testSysmcuBootloaderResult = do_test_sysmcu_bootloader();
    g_testSysmcuBootloaderFinished = true;
    return g_testSysmcuBootloaderResult;
}

static int do_test_sysmcu_prog() {
    int result = 30000;
    SYSMCU_ProgStatus status = { 0 };
    status.totalBytes = STM32G071_USB_test_len;
    status.lastStage = "start";

    g_sysmcuProgDeadlineTick = HAL_GetTick() + SYSMCU_PROG_MAX_DURATION_MS;

    sysmcu_prog_report_reset();
    sysmcu_prog_report_append("sysmcu_prog:start total=%lu bytes\n", (unsigned long)status.totalBytes);

#if 0
    do_test_sysmcu_bootloader();
    sysmcu_prog_report_append("sysmcu_prog:bootloader-sequence done\n");
#endif

    g_sysmcuProgSuspendSpi = true;
    sysmcu_prog_release_spi5();

    // HAL_GPIO_WritePin(DIB1_CSA_GPIO_Port, DIB1_CSA_Pin, GPIO_PIN_SET);
    // HAL_GPIO_WritePin(SYSMCU_CS_GPIO_Port, SYSMCU_CS_Pin, GPIO_PIN_SET);

    MX_SPI5_Init();

    hspi5.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_256;
    hspi5.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    hspi5.Init.NSSPMode = SPI_NSS_PULSE_DISABLE;
    hspi5.Init.MasterKeepIOState = SPI_MASTER_KEEP_IO_STATE_ENABLE;

    if (HAL_SPI_Init(&hspi5) != HAL_OK) {
        status.lastError = -1;
        status.lastStage = "spi-init";
        result = 10000;
        goto Exit;
    }

    sysmcu_prog_report_append("sysmcu_prog:spi-init ok\n");

    if (!sysmcu_bl_sync(&status)) {
        result = 30000;
        goto Exit;
    }

    sysmcu_prog_report_append("sysmcu_prog:sync ok\n");

    sysmcu_prog_report_append("sysmcu_prog:erase+write start\n");
    if (!sysmcu_bl_upload_firmware(&status, STM32G071_USB_test, STM32G071_USB_test_len)) {
        result = 40000;
        goto Exit;
    }
    sysmcu_prog_report_append("sysmcu_prog:erase+write ok\n");

    status.lastStage = "done";
    g_sysmcuProgMode = true;
    result = 20000;

Exit:
    g_sysmcuProgDeadlineTick = 0;
    sysmcu_prog_reset_lines();
    sysmcu_prog_restore_runtime_peripherals();
    g_sysmcuProgSuspendSpi = false;

    if (result == 20000) {
        sysmcu_prog_report_append(
            "sysmcu_prog:ok result=%d transferred=%lu/%lu last_addr=0x%08lX last_chunk=%lu retries=%lu last_rx=0x%02X spi_err=0x%08lX\n",
            result,
            (unsigned long)status.bytesTransferred,
            (unsigned long)status.totalBytes,
            (unsigned long)status.lastAddress,
            (unsigned long)status.lastChunkSize,
            (unsigned long)status.lastRetry,
            status.lastRx,
            (unsigned long)status.lastSpiError
        );
    } else {
        sysmcu_prog_report_append(
            "sysmcu_prog:fail result=%d stage=%s err=%d transferred=%lu/%lu last_addr=0x%08lX last_chunk=%lu retry=%lu last_rx=0x%02X spi_err=0x%08lX\n",
            result,
            status.lastStage ? status.lastStage : "unknown",
            status.lastError,
            (unsigned long)status.bytesTransferred,
            (unsigned long)status.totalBytes,
            (unsigned long)status.lastAddress,
            (unsigned long)status.lastChunkSize,
            (unsigned long)status.lastRetry,
            status.lastRx,
            (unsigned long)status.lastSpiError
        );
    }

    return result;

}

int test_sysmcu_prog() {
    if (!isPsuThread()) {
        g_testSysmcuProgFinished = false;

        sendMessageToPsu(PSU_MESSAGE_SYSMCU_PROG_TEST, 0, SYSMCU_PSU_MSG_SEND_TIMEOUT_MS);

        uint32_t waitStartTick = HAL_GetTick();
        while (!g_testSysmcuProgFinished) {
            if (HAL_GetTick() - waitStartTick > SYSMCU_PROG_WAIT_MAX_MS) {
                g_testSysmcuProgResult = 50000;
                sysmcu_prog_report_reset();
                sysmcu_prog_report_append("sysmcu_prog:fail result=%d stage=scpi-wait-timeout err=-80\n", g_testSysmcuProgResult);
                return g_testSysmcuProgResult;
            }
            osDelay(1);
        }

        return g_testSysmcuProgResult;
    }

    g_testSysmcuProgResult = do_test_sysmcu_prog();
    g_testSysmcuProgFinished = true;
    return g_testSysmcuProgResult;
}

#else

void sysmcu_init() {
}

void sysmcu_tick() {
    g_persistConfReady = true;
}

#endif
