/*
 * EEZ Modular Firmware
 * Copyright (C) 2020-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <eez/conf-internal.h>

#include <memory.h>

#if defined(EEZ_PLATFORM_STM32)
#include <main.h>
#include <crc.h>
#include <bb3/platform/stm32/spi.h>
#include <stdlib.h>
#endif

#include <eez/core/debug.h>
#include <bb3/index.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/system.h>
#include <bb3/tasks.h>

#include <bb3/bp3c/comm.h>

#include "scpi/scpi.h"

#define SPI_SLAVE_SYNBYTE         0x53
#define SPI_MASTER_SYNBYTE        0xAC

#define CONF_MASTER_SYNC_TIMEOUT_MS 1000

namespace eez {
namespace bp3c {
namespace comm {

bool masterSynchro(int slotIndex) {
#if defined(EEZ_PLATFORM_STM32) && defined(EEZ_BB3_PLUS_PORTING)
    uint32_t start = millis();

    auto moduleRevision = psu::channel_dispatcher::getModuleRevision(slotIndex);
    uint8_t txBuffer[15] = { SPI_MASTER_SYNBYTE, (uint8_t)(moduleRevision >> 8), (uint8_t)(moduleRevision & 0xFF) };
    uint8_t rxBuffer[15];

    while (true) {
        WATCHDOG_RESET(WATCHDOG_LONG_OPERATION);

        if (HAL_GPIO_ReadPin(spi::IRQ_GPIO_Port[slotIndex], spi::IRQ_Pin[slotIndex]) == GPIO_PIN_RESET) {
            spi::select(slotIndex, spi::CHIP_SLAVE_MCU);
            auto result = spi::transfer(slotIndex, txBuffer, rxBuffer, sizeof(rxBuffer));
            spi::deselect(slotIndex);

            if (result == HAL_OK && rxBuffer[0] == SPI_SLAVE_SYNBYTE) {
				psu::channel_dispatcher::setFirmwareVersionAcquired(slotIndex, true);
				psu::channel_dispatcher::setFirmwareMajorVersion(slotIndex, rxBuffer[1]);
				psu::channel_dispatcher::setFirmwareMinorVersion(slotIndex, rxBuffer[2]);
				uint32_t idw0 = (rxBuffer[3] << 24) | (rxBuffer[4] << 16) | (rxBuffer[5] << 8) | rxBuffer[6];
				uint32_t idw1 = (rxBuffer[7] << 24) | (rxBuffer[8] << 16) | (rxBuffer[9] << 8) | rxBuffer[10];
				uint32_t idw2 = (rxBuffer[11] << 24) | (rxBuffer[12] << 16) | (rxBuffer[13] << 8) | rxBuffer[14];
				psu::channel_dispatcher::setIdw(slotIndex, idw0, idw1, idw2);
				return true;
            }
        }

        int32_t diff = millis() - start;
        if (diff > CONF_MASTER_SYNC_TIMEOUT_MS) {
            break;
        }

        osDelay(1);
    }

    psu::channel_dispatcher::setFirmwareVersionAcquired(slotIndex, true);
    psu::channel_dispatcher::setFirmwareMajorVersion(slotIndex, 0);
    psu::channel_dispatcher::setFirmwareMinorVersion(slotIndex, 0);
    psu::channel_dispatcher::setIdw(slotIndex, 0, 0, 0);
    return false;
#endif

#if defined(EEZ_PLATFORM_SIMULATOR) || !defined(EEZ_BB3_PLUS_PORTING)
    psu::channel_dispatcher::setFirmwareVersionAcquired(slotIndex, true);
    psu::channel_dispatcher::setFirmwareMajorVersion(slotIndex, 1);
    psu::channel_dispatcher::setFirmwareMinorVersion(slotIndex, 0);
    psu::channel_dispatcher::setIdw(slotIndex, 0, 0, 0);
    return true;
#endif
}

TransferResult transfer(int slotIndex, uint8_t *output, uint8_t *input, uint32_t bufferSize) {

#if defined(EEZ_PLATFORM_STM32)
#ifdef EEZ_BB3_PLUS_PORTING
    spi::handle[slotIndex]->ErrorCode = 0;

    spi::select(slotIndex, spi::CHIP_SLAVE_MCU);
    auto result = spi::transfer(slotIndex, output, input, bufferSize);
    spi::deselect(slotIndex);

    if (psu::channel_dispatcher::isSpiCrcCalculationEnabled(slotIndex)) {
        if (spi::handle[slotIndex]->ErrorCode == HAL_SPI_ERROR_CRC) {
            return TRANSFER_STATUS_CRC_ERROR;
        } else {
            return (TransferResult)result;
        }
    } else {
        if (result == HAL_OK) {
            uint32_t crc = HAL_CRC_Calculate(&hcrc, (uint32_t *)input, bufferSize - 4);
            return crc == *((uint32_t *)(input + bufferSize - 4)) ? TRANSFER_STATUS_OK : TRANSFER_STATUS_CRC_ERROR;
        } else {
            return (TransferResult)result;
        }
    }
#else
    return TRANSFER_STATUS_OK;
#endif
#endif

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)
    return TRANSFER_STATUS_OK;
#endif
}

TransferResult transferDMA(int slotIndex, uint8_t *output, uint8_t *input, uint32_t bufferSize) {
#if defined(EEZ_PLATFORM_STM32)
#ifdef EEZ_BB3_PLUS_PORTING
    spi::handle[slotIndex]->ErrorCode = 0;

    spi::select(slotIndex, spi::CHIP_SLAVE_MCU);
    auto result = spi::transferDMA(slotIndex, output, input, bufferSize);
    return (TransferResult)result;
#else
    return TRANSFER_STATUS_OK;
#endif
#endif

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)
    return TRANSFER_STATUS_OK;
#endif
}

void abortTransfer(int slotIndex) {
#if defined(EEZ_PLATFORM_STM32)
	spi::abortTransfer(slotIndex);
    spi::deselect(slotIndex);
#endif
}

void updateParamsStart() {
    if (isLowPriorityThread()) {
#if defined(EEZ_PLATFORM_STM32)        
        taskENTER_CRITICAL();
#endif
    }
}

bool updateParamsFinish(const void *updateParams, const void *lastTransferedParams, size_t paramsSize, uint32_t timeout, int *err) {
    if (isLowPriorityThread()) {
#if defined(EEZ_PLATFORM_STM32)        
        taskEXIT_CRITICAL();
#endif

        uint32_t start = millis();
        while (true) {
            if (memcmp(updateParams, lastTransferedParams, paramsSize) == 0) {
                return true;
            }
            if (millis() - start > timeout) {
                if (err) {
                    *err = SCPI_ERROR_TIME_OUT;
                }
                return false;
            }
        }
    }

    return true;
}

} // namespace comm
} // namespace bp3c
} // namespace eez
