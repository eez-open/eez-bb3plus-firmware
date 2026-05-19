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

#include <bb3/index.h>
#include <bb3/platform/stm32/CM5-H7.h>
#include <bb3/psu/psu.h>
#include <bb3/psu/channel.h>
#include <eez/core/util.h>

#define DCP405_PLUS_TAG 0x43A2D57CU
#define DEFAULT_SPI_DEVICE "/dev/spidev5.0"
#define DEFAULT_GPIO_CHIP "/dev/gpiochip0"
#define DEFAULT_IRQ_OFFSET 19U
#define DEFAULT_SYNC_OFFSET 27U
#define SPI_SPEED_HZ (4687500U*2)
#define RETRY_INTERVAL_MS 1000U

#define DCP_FLAG_OE (1U << 0)
#define DCP_FLAG_CURR_RANGE (1U << 1)
#define DCP_FLAG_OVP_EN (1U << 2)
#define DCP_FLAG_RSENSE_ERR (1U << 3)
#define DCP_FLAG_PWRGOOD (1U << 4)
#define DCP_FLAG_CC_ACTIVE (1U << 5)
#define DCP_FLAG_CV_ACTIVE (1U << 6)
#define DCP_FLAG_OVP_FAULT (1U << 7)

typedef struct {
	uint32_t tag;
	uint32_t flags;
	uint32_t u_dac;
	uint32_t i_dac;
	int32_t u_mon;
	int32_t i_mon;
	int32_t u_set;
	int32_t i_set;
	uint8_t ioexp_diag_flags;
	uint8_t ioexp_spi_error_count;
	uint8_t ioexp_diag_expected;
	uint8_t ioexp_diag_actual;
	//eez::CalibrationConfiguration cal_conf;
} __attribute__((packed)) DcpSpiPacket;

enum {
	DCP_PACKET_SIZE = sizeof(DcpSpiPacket),
	SPI_TRANSFER_SIZE = sizeof(DcpSpiPacket) + 1
};

static_assert(sizeof(DcpSpiPacket) == 36, "DCP SPI packet layout changed");
static_assert(offsetof(DcpSpiPacket, u_dac) == 8, "Unexpected DCP SPI flags layout");
//static_assert(offsetof(DcpSpiPacket, cal_conf) == 36, "Unexpected DCP calibration layout");

static int g_spiFd = -1;
static int g_irqFd = -1;
static int g_syncFd = -1;
static DcpSpiPacket g_txData;
static DcpSpiPacket g_rxData;
static uint64_t g_nextOpenAttemptMs;
static unsigned g_consecutiveErrors;
static bool g_waitForIrqHigh;
static bool g_syncPending;
static bool g_forceOeTransfer;
static bool g_calConfLoaded;

static uint64_t monotonicMilliseconds() {
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (uint64_t)now.tv_sec * 1000U + (uint64_t)now.tv_nsec / 1000000U;
}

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

static int openGpioLine(const char *chipPath, unsigned offset, uint64_t flags, const char *consumer) {
	int chipFd = open(chipPath, O_RDONLY | O_CLOEXEC);
	if (chipFd < 0) {
		return -1;
	}

	struct gpiochip_info chipInfo = {};
	if (ioctl(chipFd, GPIO_GET_CHIPINFO_IOCTL, &chipInfo) < 0 || offset >= chipInfo.lines) {
		if (offset >= chipInfo.lines) {
			errno = EINVAL;
		}
		close(chipFd);
		return -1;
	}

	struct gpio_v2_line_request request = {};
	request.offsets[0] = offset;
	request.num_lines = 1;
	request.config.flags = flags;
	if ((flags & GPIO_V2_LINE_FLAG_OUTPUT) != 0U) {
		request.config.num_attrs = 1;
		request.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
		request.config.attrs[0].attr.values = 0;
		request.config.attrs[0].mask = 1;
	}
	snprintf(request.consumer, sizeof(request.consumer), "%s", consumer);

	if (ioctl(chipFd, GPIO_V2_GET_LINE_IOCTL, &request) < 0) {
		close(chipFd);
		return -1;
	}
	close(chipFd);

	if ((flags & (GPIO_V2_LINE_FLAG_EDGE_RISING | GPIO_V2_LINE_FLAG_EDGE_FALLING)) != 0U) {
		int fdFlags = fcntl(request.fd, F_GETFL);
		if (fdFlags < 0 || fcntl(request.fd, F_SETFL, fdFlags | O_NONBLOCK) < 0) {
			close(request.fd);
			return -1;
		}
	}
	return request.fd;
}

static void closeDevices() {
	if (g_syncFd >= 0) {
		struct gpio_v2_line_values values = {};
		values.mask = 1;
		ioctl(g_syncFd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values);
		close(g_syncFd);
		g_syncFd = -1;
	}
	if (g_irqFd >= 0) {
		close(g_irqFd);
		g_irqFd = -1;
	}
	if (g_spiFd >= 0) {
		close(g_spiFd);
		g_spiFd = -1;
	}
	g_waitForIrqHigh = false;
	g_forceOeTransfer = true;
}

static bool openDevices() {
	const char *spiDevice = DEFAULT_SPI_DEVICE;
	const char *gpioChip = DEFAULT_GPIO_CHIP;
	unsigned irqOffset = DEFAULT_IRQ_OFFSET;
	unsigned syncOffset = DEFAULT_SYNC_OFFSET;

	g_spiFd = openSpi(spiDevice);
	if (g_spiFd < 0) {
		fprintf(stderr, "DCP405+: cannot open %s: %s\n", spiDevice, strerror(errno));
		return false;
	}
	g_irqFd = openGpioLine(gpioChip, irqOffset,
		GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING, "bb3-plus-dcp405-irq");
	if (g_irqFd < 0) {
		fprintf(stderr, "DCP405+: cannot request IRQ %s:%u: %s\n", gpioChip, irqOffset, strerror(errno));
		closeDevices();
		return false;
	}
	g_syncFd = openGpioLine(gpioChip, syncOffset, GPIO_V2_LINE_FLAG_OUTPUT, "bb3-plus-dcp405-sync");
	if (g_syncFd < 0) {
		fprintf(stderr, "DCP405+: cannot request sync %s:%u: %s\n", gpioChip, syncOffset, strerror(errno));
		closeDevices();
		return false;
	}

	fprintf(stderr, "DCP405+: using %s at %.4f MHz, IRQ %s:%u, sync %s:%u\n",
		spiDevice, SPI_SPEED_HZ / 1000000.0, gpioChip, irqOffset, gpioChip, syncOffset);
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

static int consumeIrqRisingEdge() {
	bool sawRisingEdge = false;
	for (;;) {
		struct gpio_v2_line_event event;
		ssize_t size = read(g_irqFd, &event, sizeof(event));
		if (size == (ssize_t)sizeof(event)) {
			sawRisingEdge = sawRisingEdge || event.id == GPIO_V2_LINE_EVENT_RISING_EDGE;
			continue;
		}
		if (size < 0 && errno == EINTR) {
			continue;
		}
		if (size < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			return sawRisingEdge ? 1 : 0;
		}
		errno = EIO;
		return -1;
	}
}

static bool pulseSync() {
	struct gpio_v2_line_values values = {};
	values.mask = 1;
	values.bits = 1;
	if (ioctl(g_syncFd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values) < 0) {
		return false;
	}

	const struct timespec duration = { 0, 1000000L };
	nanosleep(&duration, nullptr);
	values.bits = 0;
	return ioctl(g_syncFd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values) >= 0;
}

static bool transferPacket() {
	uint8_t txBuffer[SPI_TRANSFER_SIZE] = {};
	uint8_t rxBuffer[SPI_TRANSFER_SIZE] = {};
	memcpy(txBuffer, &g_txData, sizeof(g_txData));
	txBuffer[DCP_PACKET_SIZE] = crc8(txBuffer, DCP_PACKET_SIZE);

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
	if (crc8(rxBuffer, DCP_PACKET_SIZE) != rxBuffer[DCP_PACKET_SIZE]) {
		errno = EBADMSG;
		return false;
	}

	memcpy(&g_rxData, rxBuffer, sizeof(g_rxData));
	if (g_rxData.tag != DCP405_PLUS_TAG) {
		errno = EPROTO;
		return false;
	}
	return true;
}

static void reportError(const char *operation, bool closeTransport) {
	++g_debugDIB1SpiError;
	++g_consecutiveErrors;
	if (g_consecutiveErrors == 1 || g_consecutiveErrors % 100 == 0) {
		fprintf(stderr, "DCP405+: %s failed (%u consecutive): %s\n",
			operation, g_consecutiveErrors, strerror(errno));
	}
	if (closeTransport) {
		closeDevices();
		g_nextOpenAttemptMs = monotonicMilliseconds() + RETRY_INTERVAL_MS;
	}
}

void cm5_dib1_init() {
	memset(&g_txData, 0, sizeof(g_txData));
	memset(&g_rxData, 0, sizeof(g_rxData));
	g_txData.tag = DCP405_PLUS_TAG;
	g_syncPending = false;
	g_forceOeTransfer = true;
	g_calConfLoaded = false;
	if (!openDevices()) {
		g_nextOpenAttemptMs = monotonicMilliseconds() + RETRY_INTERVAL_MS;
	}
}

void cm5_dib1_tick() {
	++g_debugDIB1Tick;

	if (g_spiFd < 0 || g_irqFd < 0 || g_syncFd < 0) {
		uint64_t now = monotonicMilliseconds();
		if (now < g_nextOpenAttemptMs) {
			return;
		}
		g_nextOpenAttemptMs = now + RETRY_INTERVAL_MS;
		if (!openDevices()) {
			return;
		}
	}
	if (eez::psu::CH_NUM == 0) {
		return;
	}

	int irqEvent = consumeIrqRisingEdge();
	if (irqEvent < 0) {
		reportError("IRQ event read", true);
		return;
	}
	int irq = readIrq();
	if (irq < 0) {
		reportError("IRQ read", true);
		return;
	}
	if (g_waitForIrqHigh) {
		if (irq == 0 && irqEvent == 0) {
			++g_debugDIB1WaitForIrq;
			return;
		}
		g_waitForIrqHigh = false;
		if (irq != 0) {
			return;
		}
	}
	if (irq != 0) {
		return;
	}

	if (g_syncPending) {
		if (!pulseSync()) {
			reportError("sync pulse", true);
			return;
		}
		g_syncPending = false;
	}

	bool oeTransfer = g_forceOeTransfer || ((g_txData.flags & DCP_FLAG_OE) != 0U) != g_ch1_on;
	if (oeTransfer) {
		if (g_ch1_on) {
			g_txData.flags |= DCP_FLAG_OE;
		} else {
			g_txData.flags &= ~DCP_FLAG_OE;
		}
	}
	
	g_txData.flags &= ~DCP_FLAG_CURR_RANGE; // 0: high range
	g_txData.flags &= ~DCP_FLAG_OVP_EN; // 0: disable OVP

	g_txData.u_dac = g_ch1_u_set;
	g_txData.i_dac = g_ch1_i_set;
	//memcpy(&g_txData.cal_conf, &eez::psu::Channel::get(0).cal_conf, sizeof(g_txData.cal_conf));

	if (!transferPacket()) {
		g_forceOeTransfer = g_forceOeTransfer || oeTransfer;
		reportError("SPI transfer", true);
		return;
	}
	if (oeTransfer) {
		g_syncPending = true;
		g_forceOeTransfer = false;
	}
	g_waitForIrqHigh = true;
	++g_debugDIB1SpiSuccess;
	g_consecutiveErrors = 0;

	g_ch1_u_mon_dac = g_rxData.u_mon;
	g_ch1_i_mon_dac = g_rxData.i_mon;
	g_ch1_u_set_dac = g_rxData.u_set;
	g_ch1_i_set_dac = g_rxData.i_set;
	g_CV_ACTIVE = (g_rxData.flags & DCP_FLAG_CV_ACTIVE) != 0U;
	g_CC_ACTIVE = (g_rxData.flags & DCP_FLAG_CC_ACTIVE) != 0U;
	g_debugDIB1IoexpDiagFlags = g_rxData.ioexp_diag_flags;
	g_debugDIB1IoexpSpiErrorCount = g_rxData.ioexp_spi_error_count;
	g_debugDIB1IoexpDiagExpected = g_rxData.ioexp_diag_expected;
	g_debugDIB1IoexpDiagActual = g_rxData.ioexp_diag_actual;

	// if (!g_calConfLoaded) {
	// 	uint32_t checksum = eez::crc32(
	// 		reinterpret_cast<const uint8_t *>(&g_rxData.cal_conf) + sizeof(uint32_t),
	// 		sizeof(g_rxData.cal_conf) - sizeof(uint32_t));
	// 	if (checksum == g_rxData.cal_conf.header.checksum) {
	// 		memcpy(&eez::psu::Channel::get(0).cal_conf, &g_rxData.cal_conf, sizeof(g_rxData.cal_conf));
	// 		g_calConfLoaded = true;
	// 	}
	// }
}

#endif
