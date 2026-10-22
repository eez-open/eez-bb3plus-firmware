/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <eez/conf-internal.h>

#if defined(EEZ_PLATFORM_CM5_RASPI)

#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <linux/spi/spidev.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include <bb3/platform/encoder.h>
#include <bb3/firmware.h>
#include <bb3/sysmcu.h>
#include <bb3/system.h>
#include <bb3/debug_log.h>

#include "sysmcu_protocol.h"
#include "sysmcu_spi.h"

#define SPI_DEVICE "/dev/spidev3.0"
#define GPIO_CHIP "/dev/gpiochip0"
#define IRQ_OFFSET 24U
#define SPI_SPEED_HZ 4687500U
#define RETRY_INTERVAL_MS 1000U
// ceil(1000 / 60): limits SPI transfers to at most 60 per second
#define MIN_TRANSFER_INTERVAL_MS 17U
#define FIRST_FRAME_TIMEOUT_MS 1000U

// the frame and its CRC8, SYSMCU_Data is at the start of the frame
enum {
	SPI_TRANSFER_SIZE = SYSMCU_FRAME_SIZE + 1
};

static int g_spiFd = -1;
static int g_irqFd = -1;
static SYSMCU_Data g_txData;
static SYSMCU_Data g_rxData;
static uint64_t g_nextOpenAttemptMs;
static uint64_t g_lastTransferMs;
static unsigned g_consecutiveErrors;

//
// SPI comm
//

static uint8_t crc8(const uint8_t *data, size_t size) {
	uint8_t crc = 0;

	for (size_t index = 0; index < size; ++index) {
		crc ^= data[index];
		for (unsigned bit = 0; bit < 8; ++bit) {
			crc = (crc & 0x80U) != 0U ? (uint8_t)((crc << 1U) ^ 0x07U) : (uint8_t)(crc << 1U);
		}
	}

	return crc;
}

static int openSpi(const char *device) {
	int fd = open(device, O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		return -1;
	}

	uint32_t mode = SPI_MODE_0;
	uint8_t bitsPerWord = 8;
	uint32_t speedHz = SPI_SPEED_HZ;
	if (ioctl(fd, SPI_IOC_WR_MODE32, &mode) < 0 ||
		ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bitsPerWord) < 0 ||
		ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &speedHz) < 0) {
		close(fd);
		return -1;
	}

	return fd;
}

static int openIrq(const char *chipPath, unsigned offset) {
	int chipFd = open(chipPath, O_RDONLY | O_CLOEXEC);
	if (chipFd < 0) {
		return -1;
	}

	struct gpiochip_info chipInfo = {};
	if (ioctl(chipFd, GPIO_GET_CHIPINFO_IOCTL, &chipInfo) < 0) {
		close(chipFd);
		return -1;
	}
	if (offset >= chipInfo.lines) {
		close(chipFd);
		errno = EINVAL;
		return -1;
	}

	struct gpio_v2_line_request request = {};
	request.offsets[0] = offset;
	request.num_lines = 1;
	request.config.flags = GPIO_V2_LINE_FLAG_INPUT;
	snprintf(request.consumer, sizeof(request.consumer), "bb3-plus-sysmcu");

	if (ioctl(chipFd, GPIO_V2_GET_LINE_IOCTL, &request) < 0) {
		close(chipFd);
		return -1;
	}

	close(chipFd);
	return request.fd;
}

static void closeDevices() {
	if (g_irqFd >= 0) {
		close(g_irqFd);
		g_irqFd = -1;
	}
	if (g_spiFd >= 0) {
		close(g_spiFd);
		g_spiFd = -1;
	}
}

static bool openDevices() {
	g_spiFd = openSpi(SPI_DEVICE);
	if (g_spiFd < 0) {
		eez::debug_log::report("error", "platform", -1, "SYSMCU: cannot open %s: %s", SPI_DEVICE, strerror(errno));
		return false;
	}

	g_irqFd = openIrq(GPIO_CHIP, IRQ_OFFSET);
	if (g_irqFd < 0) {
		eez::debug_log::report("error", "platform", -1, "SYSMCU: cannot request %s GPIO %u: %s", GPIO_CHIP, IRQ_OFFSET, strerror(errno));
		closeDevices();
		return false;
	}

	DebugLogInfo(eez::debug_log::LEVEL_BASIC, "platform", "SYSMCU: using %s at %.4f MHz, IRQ %s:%u",
			SPI_DEVICE, SPI_SPEED_HZ / 1000000.0, GPIO_CHIP, IRQ_OFFSET);
	g_consecutiveErrors = 0;
	return true;
}

static int readIrq() {
	struct gpio_v2_line_values values = {};
	values.mask = 1;
	if (ioctl(g_irqFd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) {
		return -1;
	}
	return (values.bits & 1U) != 0U;
}

static bool transferPacket() {
	uint8_t txBuffer[SPI_TRANSFER_SIZE] = {};
	uint8_t rxBuffer[SPI_TRANSFER_SIZE] = {};
	memcpy(txBuffer, &g_txData, sizeof(g_txData));
	txBuffer[SYSMCU_FRAME_SIZE] = crc8(txBuffer, SYSMCU_FRAME_SIZE);

	struct spi_ioc_transfer transfer = {};
	transfer.tx_buf = reinterpret_cast<uintptr_t>(txBuffer);
	transfer.rx_buf = reinterpret_cast<uintptr_t>(rxBuffer);
	transfer.len = sizeof(txBuffer);
	transfer.speed_hz = SPI_SPEED_HZ;
	transfer.bits_per_word = 8;

	int result = ioctl(g_spiFd, SPI_IOC_MESSAGE(1), &transfer);
	if (result < 0 || (size_t)result != sizeof(txBuffer)) {
		if (result >= 0) {
			errno = EIO;
		}
		return false;
	}
	if (crc8(rxBuffer, SYSMCU_FRAME_SIZE) != rxBuffer[SYSMCU_FRAME_SIZE]) {
		errno = EBADMSG;
		return false;
	}

	memcpy(&g_rxData, rxBuffer, sizeof(g_rxData));
	return true;
}

static void reportError(const char *operation) {
	++g_debugSysmcuSpiError;
	++g_consecutiveErrors;
	if (g_consecutiveErrors == 1 || g_consecutiveErrors % 100 == 0) {
		eez::debug_log::report("error", "platform", -1, "SYSMCU: %s failed (%u consecutive): %s",
				operation, g_consecutiveErrors, strerror(errno));
	}
}

void sysmcu_tick() {
	uint64_t now = eez::monotonicMilliseconds();

	if (g_spiFd < 0 || g_irqFd < 0) {
		if (now < g_nextOpenAttemptMs) {
			return;
		}
		g_nextOpenAttemptMs = now + RETRY_INTERVAL_MS;
		if (!openDevices()) {
			return;
		}
	}

	if (g_lastTransferMs != 0 && now - g_lastTransferMs < MIN_TRANSFER_INTERVAL_MS) {
		return;
	}

	int irq = readIrq();
	if (irq < 0) {
		reportError("IRQ read");
		closeDevices();
		g_nextOpenAttemptMs = eez::monotonicMilliseconds() + RETRY_INTERVAL_MS;
		return;
	}
	if (irq != 0) {
		return;
	}

	g_lastTransferMs = now;
	g_txData.coupling_relays_request = g_sysmcuCouplingRequest;
	if (!transferPacket()) {
		reportError("SPI transfer");
		return;
	}
	if (g_rxData.tag != SYSMCU_TAG) {
		errno = EPROTO;
		reportError("tag validation");
		return;
	}

	++g_debugSysmcuSpiSuccess;
	g_consecutiveErrors = 0;

	g_emptyDibSlots = g_rxData.dib_empty_slots;

	g_sysmcuCouplingRelays = g_rxData.coupling_relays;
	g_sysmcuCouplingStatus = g_rxData.coupling_status;

	g_encoder_value += g_rxData.encoder_value_delta;
	g_encoder_sw = g_rxData.encoder_sw != 0;
	eez::platform::encoder::write(g_rxData.encoder_value_delta);
	eez::platform::encoder::setButtonState(g_encoder_sw);

	// the reply echoes the frame
	g_txData = g_rxData;
}

// Modules are booted after this: the first frame says which slots are empty.
// Without it all slots are taken as occupied.
static void waitForFirstFrame() {
	uint64_t endMs = eez::monotonicMilliseconds() + FIRST_FRAME_TIMEOUT_MS;
	while (g_rxData.tag != SYSMCU_TAG) {
		if (eez::monotonicMilliseconds() >= endMs) {
			eez::debug_log::report("warning", "platform", -1, "SYSMCU: no frame received, empty slots are not known");
			return;
		}
		sysmcu_tick();
		usleep(1000);
	}
}

void sysmcu_init() {
	memset(&g_txData, 0, sizeof(g_txData));
	memset(&g_rxData, 0, sizeof(g_rxData));

	if (!openDevices()) {
		g_nextOpenAttemptMs = eez::monotonicMilliseconds() + RETRY_INTERVAL_MS;
	}

	waitForFirstFrame();
}

#endif
