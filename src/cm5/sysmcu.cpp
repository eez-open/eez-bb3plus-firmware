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
#include <poll.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <mutex>

#include <eez/core/util.h>

#include <bb3/platform/encoder.h>
#include <bb3/platform/firmware_upload.h>
#include <bb3/firmware.h>
#include <bb3/module/module.h>
#include <bb3/sysmcu.h>
#include <bb3/system.h>
#include <bb3/tasks.h>
#include <bb3/debug_log.h>

#include "command_line.h"
#include <eez-bb3plus-sysmcu-firmware/src/sysmcu_protocol.h>
#include "sysmcu_spi.h"

#define SPI_DEVICE "/dev/spidev3.0"
#define GPIO_CHIP "/dev/gpiochip0"
#define IRQ_OFFSET 24U
#define SPI_SPEED_HZ 4687500U
#define RETRY_INTERVAL_MS 1000U
// ceil(1000 / 60): limits SPI transfers to at most 60 per second
#define MIN_TRANSFER_INTERVAL_MS 17U
#define FIRST_FRAME_TIMEOUT_MS 1000U
// a longer time without a frame is logged (SYSMCU resets the modules after 5 s)
#define FRAME_GAP_WARNING_MS 1000U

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
static bool g_powerOff; // SYSMCU_HOST_POWER_OFF is sent
// SYSMCU prepares a frame after the frame it got, so the first frame was
// prepared maybe long ago: at the start of SYSMCU (the temperature is not
// measured yet) or after the last frame of the BB3+ which ran before. Its
// state is not used, the next frame is prepared after the first one.
static bool g_firstFrameSkipped;

// Held by sysmcu_tick while it exchanges a frame and by
// uploadSysmcuFirmware for the whole upload, sysmcu_tick does nothing then.
static std::mutex g_linkMutex;

// A DIB pin action (sysmcu_dibAction): requested by another thread, sent in
// the next frame (and again after a failed transfer, it only sets the pin
// levels), done when SYSMCU is ready for the next frame (IRQ low again), it
// has processed the frame then.
enum ActionState {
	ACTION_NONE,
	ACTION_REQUESTED,
	ACTION_SENT,
	ACTION_DONE
};
static std::mutex g_actionMutex;
static std::atomic<int> g_actionState{ACTION_NONE};
// SYSMCU_ACTION_DIBx_*, written before g_actionState is ACTION_REQUESTED
static uint32_t g_action;

static const uint32_t ALL_DIB_RESET_LOW = SYSMCU_ACTION_DIB1_RESET_LOW | SYSMCU_ACTION_DIB2_RESET_LOW |
	SYSMCU_ACTION_DIB3_RESET_LOW | SYSMCU_ACTION_DIB4_RESET_LOW | SYSMCU_ACTION_DIB5_RESET_LOW;
static const uint32_t ALL_DIB_RESET_HIGH = SYSMCU_ACTION_DIB1_RESET_HIGH | SYSMCU_ACTION_DIB2_RESET_HIGH |
	SYSMCU_ACTION_DIB3_RESET_HIGH | SYSMCU_ACTION_DIB4_RESET_HIGH | SYSMCU_ACTION_DIB5_RESET_HIGH;
// as long as the reset that SYSMCU makes itself
#define DIB_RESET_PULSE_MS 50U

// The buzzer (sysmcu_playBuzzer): the last pattern and its number, sent in
// every frame; SYSMCU plays a pattern when the number changes.
static std::mutex g_buzzerMutex;
static uint32_t g_buzzerSeq;
static uint16_t g_buzzerPattern[SYSMCU_BUZZER_PATTERN_SIZE];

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

// SYSMCU_HOST_*
static uint32_t getHostFlags() {
	uint32_t flags = 0;
	// not while BB3+ boots the modules: after a crash the new BB3+ ends the
	// watch of the old one with its first frame
	if (eez::platform::getCommandLine().watchdog && eez::g_isBooted && !eez::g_shutdownInProgress) {
		flags |= SYSMCU_HOST_WATCHDOG;
	}
	if (g_powerOff) {
		flags |= SYSMCU_HOST_POWER_OFF;
	}
	if (g_sysmcuAcPowerRequest) {
		flags |= SYSMCU_HOST_AC_POWER;
	}
	return flags;
}

// The frame says what SYSMCU and the mainboard are, and what happened.
static void handleSystemInfo() {
	static bool g_firstFrame = true;
	static uint32_t g_hostLostCount;

	g_sysmcuFirmwareVersion = g_rxData.firmware_version;
	g_sysmcuBoardRevision = g_rxData.board_revision;

	if (g_firstFrame) {
		g_firstFrame = false;
		g_hostLostCount = g_rxData.host_lost_count;
		DebugLogInfo(eez::debug_log::LEVEL_BASIC, "platform", "SYSMCU: firmware %u.%u, mainboard revision %u, modules reset %u times",
				(unsigned)(g_rxData.firmware_version >> 8), (unsigned)(g_rxData.firmware_version & 0xFF),
				(unsigned)g_rxData.board_revision, (unsigned)g_hostLostCount);
	} else if (g_rxData.host_lost_count != g_hostLostCount) {
		g_hostLostCount = g_rxData.host_lost_count;
		eez::debug_log::report("error", "platform", -1, "SYSMCU has reset the modules, no frames came from BB3+");
		eez::modules::onModulesReset();
	}
}

void sysmcu_tick() {
	std::unique_lock<std::mutex> linkLock(g_linkMutex, std::try_to_lock);
	if (!linkLock.owns_lock()) {
		return;
	}

	uint64_t now = eez::monotonicMilliseconds();
	g_sysmcuLastTickMs = now;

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

	// SYSMCU is ready again, so it has processed the frame with the action
	int expected = ACTION_SENT;
	g_actionState.compare_exchange_strong(expected, ACTION_DONE, std::memory_order_acq_rel);

	bool sendAction = g_actionState.load(std::memory_order_acquire) == ACTION_REQUESTED;

	g_lastTransferMs = now;
	g_txData.tag = SYSMCU_TAG;
	g_txData.coupling_relays_request = g_sysmcuCouplingRequest;
	g_txData.fan_request = g_sysmcuFanRequest >= 0 ? SYSMCU_FAN_REQUEST_SET | (uint32_t)g_sysmcuFanRequest : 0;
	g_txData.host_flags = getHostFlags();
	g_txData.backlight = g_sysmcuBacklight;
	{
		std::lock_guard<std::mutex> buzzerLock(g_buzzerMutex);
		g_txData.buzzer_seq = g_buzzerSeq;
		memcpy(g_txData.buzzer_pattern, g_buzzerPattern, sizeof(g_buzzerPattern));
	}
	// an action is set only in the frame which requests the pin change
	g_txData.action = sendAction ? g_action : 0;
	if (!transferPacket()) {
		reportError("SPI transfer");
		return;
	}
	if (g_rxData.tag != SYSMCU_TAG) {
		errno = EPROTO;
		reportError("tag validation");
		return;
	}

	if (sendAction) {
		expected = ACTION_REQUESTED;
		g_actionState.compare_exchange_strong(expected, ACTION_SENT, std::memory_order_acq_rel);
	}

	++g_debugSysmcuSpiSuccess;
	g_consecutiveErrors = 0;

	if (!g_firstFrameSkipped) {
		g_firstFrameSkipped = true;
		g_txData = g_rxData;
		return;
	}

	g_emptyDibSlots = g_rxData.dib_empty_slots;

	g_sysmcuCouplingRelays = g_rxData.coupling_relays;
	g_sysmcuCouplingStatus = g_rxData.coupling_status;

	g_sysmcuStatus = g_rxData.status;
	g_sysmcuFanLevel = g_rxData.fan_level;
	g_sysmcuFanRpm = g_rxData.fan_rpm;
	g_sysmcuTemperature = g_rxData.temperature;
	handleSystemInfo();
	static bool g_wasWatched;
	bool isWatched = (g_txData.host_flags & SYSMCU_HOST_WATCHDOG) != 0;
	if (isWatched && g_wasWatched && now - g_sysmcuLastFrameMs > FRAME_GAP_WARNING_MS) {
		eez::debug_log::report("warning", "platform", -1, "SYSMCU: no frame for %u ms", (unsigned)(now - g_sysmcuLastFrameMs));
	}
	g_wasWatched = isWatched;
	g_sysmcuLastFrameMs = now;

	g_encoder_value += g_rxData.encoder_value_delta;
	g_encoder_sw = g_rxData.encoder_sw != 0;
	eez::platform::encoder::write(g_rxData.encoder_value_delta);
	eez::platform::encoder::setButtonState(g_encoder_sw);

	// the reply echoes the frame
	g_txData = g_rxData;
}

// Modules are booted after this: the first used frame says which slots are
// empty. Without it all slots are taken as occupied. The boot test reads the
// temperature and the fan from it.
static void waitForFirstFrame() {
	uint64_t endMs = eez::monotonicMilliseconds() + FIRST_FRAME_TIMEOUT_MS;
	while (g_sysmcuLastFrameMs == 0) {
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

// inControlThread: the frames are exchanged here while it waits
static bool sendDibAction(uint32_t action, uint32_t timeoutMs, bool inControlThread) {
	// one action at a time
	std::lock_guard<std::mutex> lock(g_actionMutex);

	g_action = action;
	g_actionState.store(ACTION_REQUESTED, std::memory_order_release);
	if (!inControlThread) {
		eez::wakeUpControlThread();
	}

	uint64_t deadline = eez::monotonicMilliseconds() + timeoutMs;
	while (g_actionState.load(std::memory_order_acquire) != ACTION_DONE) {
		if (eez::monotonicMilliseconds() >= deadline) {
			g_actionState.store(ACTION_NONE, std::memory_order_release);
			return false;
		}
		if (inControlThread) {
			sysmcu_tick();
		}
		usleep(1000);
	}

	g_actionState.store(ACTION_NONE, std::memory_order_release);
	return true;
}

bool sysmcu_dibAction(uint32_t action, uint32_t timeoutMs) {
	return sendDibAction(action, timeoutMs, false);
}

bool sysmcu_resetModules(uint32_t timeoutMs) {
	bool isReset = sendDibAction(ALL_DIB_RESET_LOW, timeoutMs, true);
	usleep(DIB_RESET_PULSE_MS * 1000);
	// also after a timeout: SYSMCU can have got the frame, the modules must not stay in reset
	bool isStarted = sendDibAction(ALL_DIB_RESET_HIGH, timeoutMs, true);
	if (!isReset || !isStarted) {
		eez::debug_log::report("error", "platform", -1, "Reset of the modules: no answer from SYSMCU");
		return false;
	}
	return true;
}

void sysmcu_playBuzzer(const uint16_t *steps, int numSteps) {
	std::lock_guard<std::mutex> lock(g_buzzerMutex);
	for (int i = 0; i < SYSMCU_BUZZER_PATTERN_SIZE; i++) {
		g_buzzerPattern[i] = i < numSteps ? steps[i] : 0;
	}
	g_buzzerSeq++;
}

bool sysmcu_sendPowerOff(uint32_t timeoutMs) {
	g_powerOff = true;
	uint32_t frames = g_debugSysmcuSpiSuccess;
	uint64_t deadline = eez::monotonicMilliseconds() + timeoutMs;
	// the reply to a frame comes in the next one
	while (g_debugSysmcuSpiSuccess - frames < 2 || (g_sysmcuStatus & SYSMCU_STATUS_POWER_OFF) == 0) {
		if (eez::monotonicMilliseconds() >= deadline) {
			eez::debug_log::report("error", "platform", -1, "Power off: no answer from SYSMCU");
			return false;
		}
		sysmcu_tick();
		usleep(1000);
	}
	return true;
}

bool sysmcu_switchAcPowerOff(uint32_t timeoutMs) {
	g_sysmcuAcPowerRequest = false;
	uint32_t frames = g_debugSysmcuSpiSuccess;
	uint64_t deadline = eez::monotonicMilliseconds() + timeoutMs;
	// the reply to a frame comes in the next one
	while (g_debugSysmcuSpiSuccess - frames < 2 || (g_sysmcuStatus & (SYSMCU_STATUS_AC_POWER | SYSMCU_STATUS_AC_POWER_BUSY)) != 0) {
		if (eez::monotonicMilliseconds() >= deadline) {
			eez::debug_log::report("error", "platform", -1, "AC power off: no answer from SYSMCU");
			return false;
		}
		sysmcu_tick();
		usleep(1000);
	}
	return true;
}

bool sysmcu_switchBacklightOff(uint32_t timeoutMs) {
	g_sysmcuBacklight = 0;
	uint32_t frames = g_debugSysmcuSpiSuccess;
	uint64_t deadline = eez::monotonicMilliseconds() + timeoutMs;
	// SYSMCU has processed a frame when the next one is exchanged
	while (g_debugSysmcuSpiSuccess - frames < 2) {
		if (eez::monotonicMilliseconds() >= deadline) {
			eez::debug_log::report("error", "platform", -1, "Backlight off: no answer from SYSMCU");
			return false;
		}
		sysmcu_tick();
		usleep(1000);
	}
	return true;
}

////////////////////////////////////////////////////////////////////////////////
// SYSMCU firmware update through the running SYSMCU firmware
//
// Firmware update frames (SYSMCU_FW_TAG) over the SYSMCU link, see
// sysmcu_protocol.h. The reply to frame N arrives in frame N+1, so each
// command is followed by a STATUS frame, which clocks out its reply
// (stop-and-wait). During the upload the link has its own devices: the IRQ
// line with rising edge events, to see when SYSMCU starts to process a frame
// (a page erase keeps IRQ high for up to 40 ms). sysmcu_tick opens its
// devices again afterwards.
//
// APPLY is not sent: the staged image is installed by the SYSMCU bootloader
// at the next power up.

// how long to wait for SYSMCU to become ready (IRQ low) for the next transfer
#define FW_READY_TIMEOUT_MS 1000U
// how long to wait for SYSMCU to raise IRQ after a transfer
#define FW_BUSY_TIMEOUT_MS 20U
#define FW_COMMAND_RETRIES 5U

namespace {

struct FwLink {
	int spiFd = -1;
	int irqFd = -1;

	~FwLink() {
		if (irqFd >= 0) {
			close(irqFd);
		}
		if (spiFd >= 0) {
			close(spiFd);
		}
	}

	bool open(std::string &error) {
		spiFd = openSpi(SPI_DEVICE);
		if (spiFd < 0) {
			error = std::string("Cannot open ") + SPI_DEVICE + ": " + strerror(errno);
			return false;
		}

		int chipFd = ::open(GPIO_CHIP, O_RDONLY | O_CLOEXEC);
		if (chipFd < 0) {
			error = std::string("Cannot open ") + GPIO_CHIP + ": " + strerror(errno);
			return false;
		}
		struct gpio_v2_line_request request = {};
		request.offsets[0] = IRQ_OFFSET;
		request.num_lines = 1;
		request.config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING;
		snprintf(request.consumer, sizeof(request.consumer), "bb3-plus-sysmcu-fw");
		int result = ioctl(chipFd, GPIO_V2_GET_LINE_IOCTL, &request);
		int requestErrno = errno;
		close(chipFd);
		if (result < 0) {
			error = std::string("Cannot request the SYSMCU IRQ line: ") + strerror(requestErrno);
			return false;
		}
		irqFd = request.fd;

		int fdFlags = fcntl(irqFd, F_GETFL);
		if (fdFlags < 0 || fcntl(irqFd, F_SETFL, fdFlags | O_NONBLOCK) < 0) {
			error = std::string("Cannot configure the SYSMCU IRQ line: ") + strerror(errno);
			return false;
		}

		return true;
	}

	int readIrq() {
		struct gpio_v2_line_values values = {};
		values.mask = 1;
		if (ioctl(irqFd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) {
			return -1;
		}
		return (values.bits & 1U) != 0U;
	}

	void drainIrqEvents() {
		struct gpio_v2_line_event events[16];
		while (read(irqFd, events, sizeof(events)) > 0) {
		}
	}

	bool waitReady() {
		uint64_t deadline = eez::monotonicMilliseconds() + FW_READY_TIMEOUT_MS;
		for (;;) {
			int irq = readIrq();
			if (irq < 0) {
				return false;
			}
			if (irq == 0) {
				return true;
			}
			if (eez::monotonicMilliseconds() >= deadline) {
				errno = ETIMEDOUT;
				return false;
			}
			usleep(200);
		}
	}

	// One frame and its CRC8. False with errno EBADMSG if the received frame
	// has a wrong CRC.
	bool transfer(const void *txFrame, void *rxFrame) {
		if (!waitReady()) {
			return false;
		}

		uint8_t txBuffer[SPI_TRANSFER_SIZE];
		uint8_t rxBuffer[SPI_TRANSFER_SIZE] = {};
		memcpy(txBuffer, txFrame, SYSMCU_FRAME_SIZE);
		txBuffer[SYSMCU_FRAME_SIZE] = crc8(txBuffer, SYSMCU_FRAME_SIZE);

		struct spi_ioc_transfer transfer = {};
		transfer.tx_buf = reinterpret_cast<uintptr_t>(txBuffer);
		transfer.rx_buf = reinterpret_cast<uintptr_t>(rxBuffer);
		transfer.len = sizeof(txBuffer);
		transfer.speed_hz = SPI_SPEED_HZ;
		transfer.bits_per_word = 8;

		drainIrqEvents();

		int result = ioctl(spiFd, SPI_IOC_MESSAGE(1), &transfer);

		// SYSMCU raises IRQ while it processes the received frame. Wait for
		// that, so the next ready check doesn't see the IRQ which is still low
		// from before the transfer. A timeout is not an error, the rising edge
		// could have been missed.
		struct pollfd pollFd = {};
		pollFd.fd = irqFd;
		pollFd.events = POLLIN;
		if (poll(&pollFd, 1, FW_BUSY_TIMEOUT_MS) > 0) {
			drainIrqEvents();
		}

		if (result < 0) {
			return false;
		}
		if ((size_t)result != sizeof(txBuffer)) {
			errno = EIO;
			return false;
		}
		if (crc8(rxBuffer, SYSMCU_FRAME_SIZE) != rxBuffer[SYSMCU_FRAME_SIZE]) {
			errno = EBADMSG;
			return false;
		}

		memcpy(rxFrame, rxBuffer, SYSMCU_FRAME_SIZE);
		return true;
	}

	bool fwTransfer(uint32_t cmd, uint32_t offset, uint32_t param, const uint8_t *data, uint32_t length, SYSMCU_FwReply &reply) {
		SYSMCU_Frame frame;
		memset(&frame, 0, sizeof(frame));
		frame.fw.tag = SYSMCU_FW_TAG;
		frame.fw.cmd = cmd;
		frame.fw.offset = offset;
		frame.fw.param = param;
		if (data) {
			memcpy(frame.fw.data, data, length);
		}

		SYSMCU_Frame rxFrame;
		if (!transfer(&frame, &rxFrame)) {
			return false;
		}
		reply = rxFrame.fw_reply;
		return true;
	}

	// Sends the command and waits for its reply. Returns SYSMCU_FW_STATUS_*
	// or -1 if there is no reply.
	int fwCommand(uint32_t cmd, uint32_t offset, uint32_t param, const uint8_t *data, uint32_t length) {
		for (unsigned attempt = 1; attempt <= FW_COMMAND_RETRIES; ++attempt) {
			// the received frame is the reply to the previous frame, ignored
			SYSMCU_FwReply reply;
			fwTransfer(cmd, offset, param, data, length, reply);

			if (!fwTransfer(SYSMCU_FW_CMD_STATUS, 0, 0, nullptr, 0, reply)) {
				continue;
			}

			if (reply.tag == SYSMCU_FW_REPLY_TAG && reply.cmd == cmd && reply.offset == offset) {
				return (int)reply.status;
			}

			// the command frame was lost, it is sent again
		}

		errno = ETIMEDOUT;
		return -1;
	}
};

const char *fwCommandName(uint32_t cmd) {
	static const char *const NAMES[] = { "STATUS", "BEGIN", "DATA", "END", "APPLY" };
	return cmd < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[cmd] : "?";
}

const char *fwStatusName(uint32_t status) {
	static const char *const NAMES[] = { "OK", "ERR_CMD", "ERR_STATE", "ERR_PARAM", "ERR_FLASH", "ERR_CRC" };
	return status < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[status] : "unknown";
}

bool fwCommandOk(FwLink &link, uint32_t cmd, uint32_t offset, uint32_t param, const uint8_t *data, uint32_t length, std::string &error) {
	int status = link.fwCommand(cmd, offset, param, data, length);
	if (status == SYSMCU_FW_STATUS_OK) {
		return true;
	}

	char text[128];
	if (status < 0) {
		snprintf(text, sizeof(text), "SYSMCU: %s at offset %u failed: %s", fwCommandName(cmd), (unsigned)offset, strerror(errno));
	} else {
		snprintf(text, sizeof(text), "SYSMCU: %s at offset %u failed with %s", fwCommandName(cmd), (unsigned)offset, fwStatusName((uint32_t)status));
	}
	error = text;
	return false;
}

} // namespace

namespace eez {
namespace platform {
namespace firmware_upload {

bool uploadSysmcuFirmware(const uint8_t *data, uint32_t size, const Listener &listener, std::string &error) {
	if (size == 0 || size > SYSMCU_APP_MAX_SIZE) {
		error = "Invalid SYSMCU firmware size";
		return false;
	}

	std::lock_guard<std::mutex> lock(g_linkMutex);

	// the devices of sysmcu_tick, opened again by it after the upload
	closeDevices();
	g_nextOpenAttemptMs = 0;
	g_lastTransferMs = 0;

	FwLink link;
	if (!link.open(error)) {
		return false;
	}

	uint32_t crc = eez::crc32(data, size);
	DebugLogInfo(debug_log::LEVEL_BASIC, "update", "SYSMCU firmware: %u bytes, CRC32 0x%08X", (unsigned)size, (unsigned)crc);

	listener.onStep("Uploading");
	if (!fwCommandOk(link, SYSMCU_FW_CMD_BEGIN, 0, size, nullptr, 0, error)) {
		return false;
	}

	for (uint32_t offset = 0; offset < size; offset += SYSMCU_FW_PAYLOAD_SIZE) {
		uint32_t length = size - offset;
		if (length > SYSMCU_FW_PAYLOAD_SIZE) {
			length = SYSMCU_FW_PAYLOAD_SIZE;
		}
		if (!fwCommandOk(link, SYSMCU_FW_CMD_DATA, offset, length, data + offset, length, error)) {
			return false;
		}
		listener.onProgress(offset + length, size);
	}

	// SYSMCU checks the CRC32 of the staged image and marks it valid
	listener.onStep("Verifying");
	if (!fwCommandOk(link, SYSMCU_FW_CMD_END, 0, crc, nullptr, 0, error)) {
		return false;
	}

	return true;
}

} // namespace firmware_upload
} // namespace platform
} // namespace eez

#endif
