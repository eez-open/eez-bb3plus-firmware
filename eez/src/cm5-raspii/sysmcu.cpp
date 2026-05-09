#include <eez/conf-internal.h>

#if defined(EEZ_PLATFORM_CM5_RASPI)

#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <linux/i2c-dev.h>
#include <linux/spi/spidev.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include <bb3/mcu/encoder.h>
#include <bb3/psu/psu.h>
#include <bb3/psu/persist_conf.h>
#include <bb3/sysmcu.h>
#include <eez/fs/fs.h>

#define SYSMCU_TAG 0xA2EF1780U
#define PERSIST_CONF_SIZE (512U - 8U)
#define PERSIST_CONF_FILE_PATH "/config.txt"
#define PERSIST_CONF_FILE_HEADER "EEZ-BB3-PERSIST-CONF 1\n"
#define DEFAULT_SPI_DEVICE "/dev/spidev3.0"
#define DEFAULT_I2C_DEVICE "/dev/i2c-8"
#define DEFAULT_GPIO_CHIP "/dev/gpiochip0"
#define DEFAULT_IRQ_OFFSET 24U
#define SPI_SPEED_HZ 4687500U
#define RETRY_INTERVAL_MS 1000U

#define TCA9554A_ADDRESS 0x39
#define TCA9554A_INPUT_REG 0x00
#define TCA9554A_OUTPUT_REG 0x01
#define TCA9554A_CONFIG_REG 0x03

typedef struct {
	uint32_t tag;
	int32_t encoder_value_delta;
	uint32_t encoder_sw;
	uint8_t persist_conf[PERSIST_CONF_SIZE];
} SysmcuData;

enum {
	SYSMCU_DATA_SIZE = sizeof(SysmcuData),
	SPI_TRANSFER_SIZE = sizeof(SysmcuData) + 1
};

static_assert(sizeof(SysmcuData) == 516, "SYSMCU packet layout changed");
static_assert(offsetof(SysmcuData, persist_conf) == 12, "Unexpected SYSMCU packet layout");

static int g_spiFd = -1;
static int g_irqFd = -1;
static int g_i2cFd = -1;
static SysmcuData g_txData;
static SysmcuData g_rxData;
static uint64_t g_nextOpenAttemptMs;
static uint64_t g_nextI2cOpenAttemptMs;
static unsigned g_consecutiveErrors;
static uint8_t g_lastPersistConf[PERSIST_CONF_SIZE];
static bool g_lastPersistConfValid;

static int fromHexDigit(int value) {
	if (value >= '0' && value <= '9') {
		return value - '0';
	}
	if (value >= 'a' && value <= 'f') {
		return value - 'a' + 10;
	}
	if (value >= 'A' && value <= 'F') {
		return value - 'A' + 10;
	}
	return -1;
}

static int readHexDigit(eez::File &file) {
	int value;
	do {
		value = file.read();
	} while (value == ' ' || value == '\t' || value == '\r' || value == '\n');
	return fromHexDigit(value);
}

static bool loadPersistConf() {
	eez::File file;
	if (!file.open(PERSIST_CONF_FILE_PATH, FILE_OPEN_EXISTING | FILE_READ)) {
		return false;
	}

	const char *header = PERSIST_CONF_FILE_HEADER;
	for (size_t index = 0; header[index]; ++index) {
		if (file.read() != header[index]) {
			fprintf(stderr, "Persistent configuration: invalid header in %s\n", PERSIST_CONF_FILE_PATH);
			return false;
		}
	}

	uint8_t persistConf[PERSIST_CONF_SIZE];
	for (size_t index = 0; index < sizeof(persistConf); ++index) {
		int high = readHexDigit(file);
		int low = readHexDigit(file);
		if (high < 0 || low < 0) {
			fprintf(stderr, "Persistent configuration: invalid data in %s\n", PERSIST_CONF_FILE_PATH);
			return false;
		}
		persistConf[index] = (uint8_t)((high << 4) | low);
	}

	eez::psu::persist_conf::setPersistConf(persistConf, sizeof(persistConf));
	memcpy(g_lastPersistConf, persistConf, sizeof(g_lastPersistConf));
	g_lastPersistConfValid = true;
	return true;
}

static bool savePersistConf(const uint8_t *persistConf) {
	eez::File file;
	if (!file.open(PERSIST_CONF_FILE_PATH, FILE_CREATE_ALWAYS | FILE_WRITE)) {
		return false;
	}

	static const char hexDigits[] = "0123456789abcdef";
	if (file.write(PERSIST_CONF_FILE_HEADER, strlen(PERSIST_CONF_FILE_HEADER)) != strlen(PERSIST_CONF_FILE_HEADER)) {
		return false;
	}

	char line[64 + 1];
	for (size_t offset = 0; offset < PERSIST_CONF_SIZE; offset += 32) {
		size_t count = PERSIST_CONF_SIZE - offset;
		if (count > 32) {
			count = 32;
		}
		for (size_t index = 0; index < count; ++index) {
			uint8_t value = persistConf[offset + index];
			line[index * 2] = hexDigits[value >> 4];
			line[index * 2 + 1] = hexDigits[value & 0x0f];
		}
		line[count * 2] = '\n';
		if (file.write(line, count * 2 + 1) != count * 2 + 1) {
			return false;
		}
	}

	return file.sync() && file.close();
}

static void tickPersistConf(uint64_t now) {
	static uint64_t nextSaveAttemptMs;
	if (!g_persistConfReady || now < nextSaveAttemptMs) {
		return;
	}

	uint8_t persistConf[PERSIST_CONF_SIZE] = {};
	eez::psu::persist_conf::getPersistConf(persistConf, sizeof(persistConf));
	if (g_lastPersistConfValid && memcmp(g_lastPersistConf, persistConf, sizeof(persistConf)) == 0) {
		return;
	}

	if (!savePersistConf(persistConf)) {
		fprintf(stderr, "Persistent configuration: cannot write %s: %s\n", PERSIST_CONF_FILE_PATH, strerror(errno));
		nextSaveAttemptMs = now + RETRY_INTERVAL_MS;
		return;
	}

	memcpy(g_lastPersistConf, persistConf, sizeof(g_lastPersistConf));
	g_lastPersistConfValid = true;
}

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

static bool selectI2cAddress(int fd, unsigned address) {
	return ioctl(fd, I2C_SLAVE, address) >= 0;
}

static bool writeI2cRegister(int fd, unsigned address, uint8_t reg, uint8_t value) {
	uint8_t buffer[] = { reg, value };
	return selectI2cAddress(fd, address) && write(fd, buffer, sizeof(buffer)) == (ssize_t)sizeof(buffer);
}

static bool readI2cRegister(int fd, unsigned address, uint8_t reg, uint8_t *value) {
	return selectI2cAddress(fd, address) && write(fd, &reg, 1) == 1 && read(fd, value, 1) == 1;
}

static bool openIoExpander() {
	const char *device = getenv("EEZ_I2C_DEVICE");
	if (!device || !*device) {
		device = DEFAULT_I2C_DEVICE;
	}

	g_i2cFd = open(device, O_RDWR | O_CLOEXEC);
	if (g_i2cFd < 0) {
		fprintf(stderr, "TCA9554A: cannot open %s: %s\n", device, strerror(errno));
		return false;
	}

	if (!writeI2cRegister(g_i2cFd, TCA9554A_ADDRESS, TCA9554A_CONFIG_REG, 0x3f) ||
		!writeI2cRegister(g_i2cFd, TCA9554A_ADDRESS, TCA9554A_OUTPUT_REG, 0xff)) {
		fprintf(stderr, "TCA9554A: initialization failed on %s: %s\n", device, strerror(errno));
		close(g_i2cFd);
		g_i2cFd = -1;
		return false;
	}

	fprintf(stderr, "TCA9554A: initialized at 0x%02x on %s\n", TCA9554A_ADDRESS, device);
	return true;
}

static void tickIoExpander(uint64_t now) {
	if (g_i2cFd < 0) {
		if (now < g_nextI2cOpenAttemptMs) {
			return;
		}
		g_nextI2cOpenAttemptMs = now + RETRY_INTERVAL_MS;
		if (!openIoExpander()) {
			return;
		}
	}

	uint8_t inputs;
	if (!readI2cRegister(g_i2cFd, TCA9554A_ADDRESS, TCA9554A_INPUT_REG, &inputs)) {
		fprintf(stderr, "TCA9554A: input read failed: %s\n", strerror(errno));
		close(g_i2cFd);
		g_i2cFd = -1;
		g_nextI2cOpenAttemptMs = now + RETRY_INTERVAL_MS;
		return;
	}

	g_user_sw1 = (inputs & (1U << 0)) == 0;
	g_user_sw2 = (inputs & (1U << 1)) == 0;
	g_user_sw3 = (inputs & (1U << 2)) == 0;
	g_user_sw4 = (inputs & (1U << 3)) == 0;
	g_touch_irq = (inputs & (1U << 5)) != 0;
}

static unsigned getIrqOffset() {
	const char *text = getenv("EEZ_SYSMCU_IRQ_OFFSET");
	if (!text || !*text) {
		return DEFAULT_IRQ_OFFSET;
	}

	char *end;
	errno = 0;
	unsigned long value = strtoul(text, &end, 0);
	if (errno != 0 || *end != '\0' || value > UINT32_MAX) {
		fprintf(stderr, "Ignoring invalid EEZ_SYSMCU_IRQ_OFFSET=%s\n", text);
		return DEFAULT_IRQ_OFFSET;
	}
	return (unsigned)value;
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
	const char *spiDevice = getenv("EEZ_SYSMCU_SPI_DEVICE");
	const char *gpioChip = getenv("EEZ_GPIO_CHIP");
	if (!spiDevice || !*spiDevice) {
		spiDevice = DEFAULT_SPI_DEVICE;
	}
	if (!gpioChip || !*gpioChip) {
		gpioChip = DEFAULT_GPIO_CHIP;
	}
	unsigned irqOffset = getIrqOffset();

	g_spiFd = openSpi(spiDevice);
	if (g_spiFd < 0) {
		fprintf(stderr, "SYSMCU: cannot open %s: %s\n", spiDevice, strerror(errno));
		return false;
	}

	g_irqFd = openIrq(gpioChip, irqOffset);
	if (g_irqFd < 0) {
		fprintf(stderr, "SYSMCU: cannot request %s GPIO %u: %s\n", gpioChip, irqOffset, strerror(errno));
		closeDevices();
		return false;
	}

	fprintf(stderr, "SYSMCU: using %s at %.4f MHz, IRQ %s:%u\n",
			spiDevice, SPI_SPEED_HZ / 1000000.0, gpioChip, irqOffset);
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
	txBuffer[SYSMCU_DATA_SIZE] = crc8(txBuffer, SYSMCU_DATA_SIZE);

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
	if (crc8(rxBuffer, SYSMCU_DATA_SIZE) != rxBuffer[SYSMCU_DATA_SIZE]) {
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
		fprintf(stderr, "SYSMCU: %s failed (%u consecutive): %s\n",
				operation, g_consecutiveErrors, strerror(errno));
	}
}

void cm5_sysmcu_init() {
	memset(&g_txData, 0, sizeof(g_txData));
	memset(&g_rxData, 0, sizeof(g_rxData));
	loadPersistConf();
	if (!openIoExpander()) {
		g_nextI2cOpenAttemptMs = monotonicMilliseconds() + RETRY_INTERVAL_MS;
	}

	if (!openDevices()) {
		g_nextOpenAttemptMs = monotonicMilliseconds() + RETRY_INTERVAL_MS;
	}
}

void cm5_sysmcu_tick() {
	uint64_t now = monotonicMilliseconds();
	tickPersistConf(now);
	tickIoExpander(now);

	if (g_spiFd < 0 || g_irqFd < 0) {
		if (now < g_nextOpenAttemptMs) {
			return;
		}
		g_nextOpenAttemptMs = now + RETRY_INTERVAL_MS;
		if (!openDevices()) {
			return;
		}
	}

	int irq = readIrq();
	if (irq < 0) {
		reportError("IRQ read");
		closeDevices();
		g_nextOpenAttemptMs = monotonicMilliseconds() + RETRY_INTERVAL_MS;
		return;
	}
	if (irq != 0) {
		return;
	}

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

	g_encoder_value += g_rxData.encoder_value_delta;
	g_encoder_sw = g_rxData.encoder_sw != 0;
	eez::mcu::encoder::write(g_rxData.encoder_value_delta);
	eez::mcu::encoder::setButtonState(g_encoder_sw);

	g_txData = g_rxData;
}

#endif
