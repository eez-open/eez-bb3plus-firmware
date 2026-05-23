#include <eez/conf-internal.h>

#include <eez/core/util.h>

#include <bb3/index.h>
#include <bb3/platform/stm32/CM5-H7.h>
#include <bb3/psu/psu.h>
#include <bb3/psu/channel.h>
#include <bb3/psu/channel_dispatcher.h>

#include <bb3/dib-dcp405/dib-dcp405.h>
#include "sync.h"

//
uint32_t g_debugDIB1Tick;
uint32_t g_debugDIB1WaitForIrq;
uint32_t g_debugDIB1SpiSuccess;
uint32_t g_debugDIB1SpiError;
uint8_t g_debugDIB1IoexpDiagFlags;
uint8_t g_debugDIB1IoexpSpiErrorCount;
uint8_t g_debugDIB1IoexpDiagExpected;
uint8_t g_debugDIB1IoexpDiagActual;

#if defined(EEZ_PLATFORM_SIMULATOR)
extern float g_uSet[CH_MAX];
extern float g_iSet[CH_MAX];
#endif

void Sync::setVoltage(float value) {
	using eez::psu::Channel;
    Channel &channel = Channel::get(channelIndex);

#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
    m_u_set = (uint32_t)eez::remap(value, channel.params.U_MIN, (float)DAC_MIN, channel.params.U_MAX, (float)DAC_MAX);
    m_txData.u_out.mode = OUTPUT_VALUE_MODE_FIXED;
    m_txData.u_out.fixed.value_dac = m_u_set;
#endif

#if defined(EEZ_PLATFORM_SIMULATOR)
    g_uSet[channel.channelIndex] = value;
#endif
}

void Sync::setDacVoltage(uint16_t value) {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
    m_u_set = value;
    m_txData.u_out.mode = OUTPUT_VALUE_MODE_FIXED;
    m_txData.u_out.fixed.value_dac = m_u_set;
#endif

#if defined(EEZ_PLATFORM_SIMULATOR)
	using eez::psu::Channel;
    Channel &channel = Channel::get(channelIndex);
    g_uSet[channel.channelIndex] = eez::remap(value, (float)DAC_MIN, channel.params.U_MIN, (float)DAC_MAX, channel.params.U_MAX);
#endif
}

void Sync::setCurrent(float value) {
	using eez::psu::Channel;
	Channel &channel = Channel::get(channelIndex);

#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
    m_i_set = (uint32_t)eez::remap(value, channel.params.I_MIN, (float)DAC_MIN, channel.getDualRangeMax(), (float)DAC_MAX);
    m_txData.i_out.mode = OUTPUT_VALUE_MODE_FIXED;
    m_txData.i_out.fixed.value_dac = m_i_set;
#endif

#if defined(EEZ_PLATFORM_SIMULATOR)
    g_iSet[channel.channelIndex] = value;
#endif
}

void Sync::setDacCurrent(uint16_t value) {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
    m_i_set = value;
    m_txData.i_out.mode = OUTPUT_VALUE_MODE_FIXED;
    m_txData.i_out.fixed.value_dac = m_i_set;
#endif

#if defined(EEZ_PLATFORM_SIMULATOR)
    Channel &channel = Channel::get(channelIndex);
    g_iSet[channel.channelIndex] = eez::remap(value, (float)DAC_MIN, channel.params.I_MIN, (float)DAC_MAX, channel.getDualRangeMax());
#endif
}

void Sync::setVoltageRamp(float delay, float duration, float triggerLevel) {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
	using eez::psu::Channel;
	Channel &channel = Channel::get(channelIndex);

	m_txData.u_out.mode = OUTPUT_VALUE_MODE_RAMP;
	m_txData.u_out.ramp.delay = delay;
	m_txData.u_out.ramp.duration = duration;
	m_txData.u_out.ramp.value_dac = (uint32_t)eez::remap(triggerLevel, channel.params.U_MIN, (float)DAC_MIN, channel.params.U_MAX, (float)DAC_MAX);
#endif
}

void Sync::setCurrentRamp(float delay, float duration, float triggerLevel) {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
	using eez::psu::Channel;
	Channel &channel = Channel::get(channelIndex);

	m_txData.i_out.mode = OUTPUT_VALUE_MODE_RAMP;
	m_txData.i_out.ramp.delay = delay;
	m_txData.i_out.ramp.duration = duration;
	m_txData.i_out.ramp.value_dac = (uint32_t)eez::remap(triggerLevel, channel.params.I_MIN, (float)DAC_MIN, channel.getDualRangeMax(), (float)DAC_MAX);
#endif
}

void Sync::setVoltageWaveform(eez::function_generator::Waveform waveform, float frequency, float phaseShift, float amplitude, float offset, float dutyCycle) {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
	using eez::psu::Channel;
	Channel &channel = Channel::get(channelIndex);

	// DCP405+ (like the BB3+ software function generator) evaluates every
	// waveform as offset_dac + amplitude_dac * f(phi) / 2. DC has f(phi) == 0,
	// so its absolute level (passed in "amplitude", see WaveformParameters/
	// initWaveformParameters) has to travel as the offset with amplitude 0,
	// otherwise it would evaluate to 0 instead of the requested level.
	bool isDc = waveform == eez::function_generator::WAVEFORM_DC;
	float effectiveAmplitude = isDc ? 0.0f : amplitude;
	float effectiveOffset = isDc ? amplitude : offset;

	m_txData.u_out.mode = OUTPUT_VALUE_MODE_WAVEFORM;
	m_txData.u_out.waveform.waveform = waveform;
	m_txData.u_out.waveform.frequency = frequency;
	m_txData.u_out.waveform.phaseShift = phaseShift;
	m_txData.u_out.waveform.amplitude_dac = (uint32_t)(effectiveAmplitude * ((float)DAC_MAX - (float)DAC_MIN) / (channel.params.U_MAX - channel.params.U_MIN));
	m_txData.u_out.waveform.offset_dac = (uint32_t)eez::remap(effectiveOffset, channel.params.U_MIN, (float)DAC_MIN, channel.params.U_MAX, (float)DAC_MAX);
	m_txData.u_out.waveform.dutyCycle = dutyCycle;
#endif
}

void Sync::setCurrentWaveform(eez::function_generator::Waveform waveform, float frequency, float phaseShift, float amplitude, float offset, float dutyCycle) {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
	using eez::psu::Channel;
	Channel &channel = Channel::get(channelIndex);

	// See the comment in setVoltageWaveform: DC's absolute level travels as
	// the offset (with amplitude 0), matching how the formula is evaluated.
	bool isDc = waveform == eez::function_generator::WAVEFORM_DC;
	float effectiveAmplitude = isDc ? 0.0f : amplitude;
	float effectiveOffset = isDc ? amplitude : offset;

	m_txData.i_out.mode = OUTPUT_VALUE_MODE_WAVEFORM;
	m_txData.i_out.waveform.waveform = waveform;
	m_txData.i_out.waveform.frequency = frequency;
	m_txData.i_out.waveform.phaseShift = phaseShift;
	m_txData.i_out.waveform.amplitude_dac = (uint32_t)(effectiveAmplitude * ((float)DAC_MAX - (float)DAC_MIN) / (channel.getDualRangeMax() - channel.params.I_MIN));
	m_txData.i_out.waveform.offset_dac = (uint32_t)eez::remap(effectiveOffset, channel.params.I_MIN, (float)DAC_MIN, channel.getDualRangeMax(), (float)DAC_MAX);
	m_txData.i_out.waveform.dutyCycle = dutyCycle;
#endif
}

bool Sync::isVoltageWaveformActive() {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
	return m_txData.u_out.mode == OUTPUT_VALUE_MODE_WAVEFORM;
#else
	return false;
#endif
}

bool Sync::isCurrentWaveformActive() {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
	return m_txData.i_out.mode == OUTPUT_VALUE_MODE_WAVEFORM;
#else
	return false;
#endif
}

bool Sync::isVoltageRampActive() {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
	return m_txData.u_out.mode == OUTPUT_VALUE_MODE_RAMP;
#else
	return false;
#endif
}

bool Sync::isCurrentRampActive() {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
	return m_txData.i_out.mode == OUTPUT_VALUE_MODE_RAMP;
#else
	return false;
#endif
}

bool Sync::isRampActive() {
	return isVoltageRampActive() || isCurrentRampActive();
}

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

static const struct {
	const char *SPI_DEVICE;
	const char *GPIO_CHIP;
	unsigned IRQ_OFFSET;
	unsigned SYNC_OFFSET;
} DIB1_RESOURCES[] = {
	{ "/dev/spidev5.0", "/dev/gpiochip0", 19U, 27U }
};

#define SPI_SPEED_HZ (4687500U*2)
#define RETRY_INTERVAL_MS 1000U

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

int Sync::openSpi(const char *device) {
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

int Sync::openGpioLine(const char *chipPath, unsigned offset, uint64_t flags, const char *consumer) {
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

void Sync::closeDevices() {
	if (m_syncFd >= 0) {
		struct gpio_v2_line_values values = {};
		values.mask = 1;
		ioctl(m_syncFd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values);
		close(m_syncFd);
		m_syncFd = -1;
	}
	if (m_irqFd >= 0) {
		close(m_irqFd);
		m_irqFd = -1;
	}
	if (m_spiFd >= 0) {
		close(m_spiFd);
		m_spiFd = -1;
	}
	m_waitForIrqHigh = false;
	m_forceOeTransfer = true;
}

bool Sync::openDevices() {
	const char *spiDevice = DIB1_RESOURCES[channelIndex].SPI_DEVICE;
	const char *gpioChip = DIB1_RESOURCES[channelIndex].GPIO_CHIP;
	unsigned irqOffset = DIB1_RESOURCES[channelIndex].IRQ_OFFSET;
	unsigned syncOffset = DIB1_RESOURCES[channelIndex].SYNC_OFFSET;

	m_spiFd = openSpi(spiDevice);
	if (m_spiFd < 0) {
		fprintf(stderr, "DCP405+: cannot open %s: %s\n", spiDevice, strerror(errno));
		return false;
	}
	m_irqFd = openGpioLine(gpioChip, irqOffset,
		GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING, "bb3-plus-dcp405-irq");
	if (m_irqFd < 0) {
		fprintf(stderr, "DCP405+: cannot request IRQ %s:%u: %s\n", gpioChip, irqOffset, strerror(errno));
		closeDevices();
		return false;
	}
	m_syncFd = openGpioLine(gpioChip, syncOffset, GPIO_V2_LINE_FLAG_OUTPUT, "bb3-plus-dcp405-sync");
	if (m_syncFd < 0) {
		fprintf(stderr, "DCP405+: cannot request sync %s:%u: %s\n", gpioChip, syncOffset, strerror(errno));
		closeDevices();
		return false;
	}

	fprintf(stderr, "DCP405+: using %s at %.4f MHz, IRQ %s:%u, sync %s:%u\n",
		spiDevice, SPI_SPEED_HZ / 1000000.0, gpioChip, irqOffset, gpioChip, syncOffset);
	m_consecutiveErrors = 0;
	return true;
}

int Sync::readIrq() {
	struct gpio_v2_line_values values = {};
	values.mask = 1;
	if (ioctl(m_irqFd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) {
		return -1;
	}
	return (values.bits & 1U) != 0U;
}

int Sync::consumeIrqRisingEdge() {
	bool sawRisingEdge = false;
	for (;;) {
		struct gpio_v2_line_event event;
		ssize_t size = read(m_irqFd, &event, sizeof(event));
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

bool Sync::pulseSync() {
	struct gpio_v2_line_values values = {};
	values.mask = 1;
	values.bits = 1;
	if (ioctl(m_syncFd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values) < 0) {
		return false;
	}

	const struct timespec duration = { 0, 1000000L };
	nanosleep(&duration, nullptr);
	values.bits = 0;
	return ioctl(m_syncFd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values) >= 0;
}

bool Sync::transferPacket() {
	uint8_t txBuffer[SPI_TRANSFER_SIZE] = {};
	uint8_t rxBuffer[SPI_TRANSFER_SIZE] = {};
	memcpy(txBuffer, &m_txData, sizeof(m_txData));
	txBuffer[DCP_PACKET_SIZE] = crc8(txBuffer, DCP_PACKET_SIZE);

	struct spi_ioc_transfer transfer = {};
	transfer.tx_buf = reinterpret_cast<uintptr_t>(txBuffer);
	transfer.rx_buf = reinterpret_cast<uintptr_t>(rxBuffer);
	transfer.len = sizeof(txBuffer);
	transfer.speed_hz = SPI_SPEED_HZ;
	transfer.bits_per_word = 8;

	int result = ioctl(m_spiFd, SPI_IOC_MESSAGE(1), &transfer);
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

	memcpy(&m_rxData, rxBuffer, sizeof(m_rxData));
	if (m_rxData.tag != DCP405_PLUS_TAG) {
		errno = EPROTO;
		return false;
	}
	return true;
}

void Sync::reportError(const char *operation, bool closeTransport) {
	++g_debugDIB1SpiError;
	++m_consecutiveErrors;
	if (m_consecutiveErrors == 1 || m_consecutiveErrors % 100 == 0) {
		fprintf(stderr, "DCP405+: %s failed (%u consecutive): %s\n",
			operation, m_consecutiveErrors, strerror(errno));
	}
	if (closeTransport) {
		closeDevices();
		m_nextOpenAttemptMs = monotonicMilliseconds() + RETRY_INTERVAL_MS;
	}
}

#elif defined(EEZ_PLATFORM_STM32)

#include <main.h>
#include <spi.h>

#include <bb3/platform/stm32/CM5-H7.h>

#else

static float g_uMon[CH_MAX];
static float g_iMon[CH_MAX];

float g_uSet[CH_MAX];
float g_iSet[CH_MAX];

void updateValues(uint8_t channelIndex) {
    bool series = false;
    bool parallel = false;
    Channel &channel0 = Channel::get(0);
    Channel &channel1 = Channel::get(1);
    if (channelIndex == 0 || channelIndex == 1) {
        if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
            series = true;
        } else if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
            parallel = true;
        }
    }

    if (series || parallel) {
        if (channelIndex == 1) {
            return;
        }
    }

    auto &channel = Channel::get(channelIndex);

    if (channel.simulator.getLoadEnabled()) {
        float u_set_v;
        if (series) {
            u_set_v = channel.isRemoteProgrammingEnabled()
                ? remap(channel0.simulator.voltProgExt + channel1.simulator.voltProgExt, 0, 0, 2.5, channel.u.max)
                : g_uSet[0] + g_uSet[1];
        } else {
            u_set_v = channel.isRemoteProgrammingEnabled()
                ? remap(channel.simulator.voltProgExt, 0, 0, 2.5, channel.u.max)
                : g_uSet[channelIndex];
        }

        float i_set_a;
        if (parallel) {
            i_set_a = g_iSet[0] + g_iSet[1];
        } else {
            i_set_a = g_iSet[channelIndex];
        }

        float u_mon_v = i_set_a * channel.simulator.load;
        float i_mon_a = i_set_a;
        if (u_mon_v > u_set_v) {
            u_mon_v = u_set_v;
            i_mon_a = u_set_v / channel.simulator.load;

            simulator::setCV(channelIndex, true);
            simulator::setCC(channelIndex, false);
        } else {
            simulator::setCV(channelIndex, false);
            simulator::setCC(channelIndex, true);
        }

        if (series) {
            g_uMon[0] = u_mon_v / 2;
            g_uMon[1] = u_mon_v / 2;
        } else {
            g_uMon[channelIndex] = u_mon_v;
        }

        if (parallel) {
            g_iMon[0] = i_mon_a / 2;
            g_iMon[1] = i_mon_a / 2;
        } else {
            g_iMon[channelIndex] = i_mon_a;
        }

        return;
    } else {
        if (channel.isOutputEnabled()) {
            if (series) {
                g_uMon[0] = g_uSet[0];
                g_uMon[1] = g_uSet[1];
            } else {
                g_uMon[channelIndex] = g_uSet[channelIndex];
            }

            if (series) {
                g_iMon[0] = 0;
                g_iMon[1] = 0;
            } else {
                g_iMon[channelIndex] = 0;
            }

            if (g_uSet[channelIndex] > 0 && g_iSet[channelIndex] > 0) {
                simulator::setCV(channelIndex, true);
                simulator::setCC(channelIndex, false);
            } else {
                simulator::setCV(channelIndex, false);
                simulator::setCC(channelIndex, true);
            }
            return;
        }
    }

    g_uMon[channelIndex] = 0;
    g_iMon[channelIndex] = 0;
    simulator::setCV(channelIndex, true);
    simulator::setCC(channelIndex, false);
}

#endif

void Sync::init() {
	m_CV_ACTIVE = false;
	m_CC_ACTIVE = false;
	m_PWRGOOD = true;
	m_RPOL = false;

	m_calConfLoaded = false;

	memset(&m_txData, 0, sizeof(m_txData));
	memset(&m_rxData, 0, sizeof(m_rxData));
	m_txData.tag = DCP405_PLUS_TAG;

#if defined(EEZ_PLATFORM_CM5_RASPI)
    m_spiFd = -1;
    m_irqFd = -1;
    m_syncFd = -1;

	m_syncPending = false;
	m_forceOeTransfer = true;
	if (!openDevices()) {
		m_nextOpenAttemptMs = monotonicMilliseconds() + RETRY_INTERVAL_MS;
	}
#endif

#if defined(EEZ_PLATFORM_STM32)
	m_sync = 0;
#endif
}

void Sync::tick() {
#if defined(EEZ_PLATFORM_CM5_RASPI) 
	++g_debugDIB1Tick;

	if (m_spiFd < 0 || m_irqFd < 0 || m_syncFd < 0) {
		uint64_t now = monotonicMilliseconds();
		if (now < m_nextOpenAttemptMs) {
			return;
		}
		m_nextOpenAttemptMs = now + RETRY_INTERVAL_MS;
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
	if (m_waitForIrqHigh) {
		if (irq == 0 && irqEvent == 0) {
			++g_debugDIB1WaitForIrq;
			return;
		}
		m_waitForIrqHigh = false;
		if (irq != 0) {
			return;
		}
	}
	if (irq != 0) {
		return;
	}

	if (m_syncPending) {
		if (!pulseSync()) {
			reportError("sync pulse", true);
			return;
		}
		m_syncPending = false;
	}

	bool oeTransfer = m_forceOeTransfer || ((m_txData.flags & DCP_FLAG_OE) != 0U) != m_is_on;
	if (oeTransfer) {
		if (m_is_on) {
			m_txData.flags |= DCP_FLAG_OE;
		} else {
			m_txData.flags &= ~DCP_FLAG_OE;
		}
	}
	
	m_txData.flags &= ~DCP_FLAG_CURR_RANGE; // 0: high range
	m_txData.flags &= ~DCP_FLAG_OVP_EN; // 0: disable OVP

	// m_txData.u_out / m_txData.i_out (mode + value) are kept up to date by
	// setVoltage/setDacVoltage/setCurrent/setDacCurrent (FIXED), setVoltageRamp/
	// setCurrentRamp (RAMP) and setVoltageWaveform/setCurrentWaveform (WAVEFORM),
	// so there's nothing to fill in here.

	//memcpy(&m_txData.cal_conf, &eez::psu::Channel::get(0).cal_conf, sizeof(m_txData.cal_conf));

	if (!transferPacket()) {
		m_forceOeTransfer = m_forceOeTransfer || oeTransfer;
		reportError("SPI transfer", true);
		return;
	}
	if (oeTransfer) {
		m_syncPending = true;
		m_forceOeTransfer = false;
	}
	m_waitForIrqHigh = true;
	++g_debugDIB1SpiSuccess;
	m_consecutiveErrors = 0;

	m_u_mon_dac = m_rxData.u_mon;
	m_i_mon_dac = m_rxData.i_mon;
	m_u_set_dac = m_rxData.u_set;
	m_i_set_dac = m_rxData.i_set;

	m_CV_ACTIVE = (m_rxData.flags & DCP_FLAG_CV_ACTIVE) != 0U;
	m_CC_ACTIVE = (m_rxData.flags & DCP_FLAG_CC_ACTIVE) != 0U;
	m_PWRGOOD = (m_rxData.flags & DCP_FLAG_PWRGOOD) != 0U;
	
	g_debugDIB1IoexpDiagFlags = m_rxData.ioexp_diag_flags;
	g_debugDIB1IoexpSpiErrorCount = m_rxData.ioexp_spi_error_count;
	g_debugDIB1IoexpDiagExpected = m_rxData.ioexp_diag_expected;
	g_debugDIB1IoexpDiagActual = m_rxData.ioexp_diag_actual;

	// if (!m_calConfLoaded) {
	// 	uint32_t checksum = eez::crc32(
	// 		reinterpret_cast<const uint8_t *>(&m_rxData.cal_conf) + sizeof(uint32_t),
	// 		sizeof(m_rxData.cal_conf) - sizeof(uint32_t));
	// 	if (checksum == m_rxData.cal_conf.header.checksum) {
	// 		memcpy(&eez::psu::Channel::get(0).cal_conf, &m_rxData.cal_conf, sizeof(m_rxData.cal_conf));
	// 		m_calConfLoaded = true;
	// 	}
	// }
#endif

#if defined(EEZ_PLATFORM_STM32)
	if (g_spiDoneDIB1) {
        if (g_spiDoneDIB1 == 2) {
            g_debugDIB1SpiSuccess++;

	        HAL_GPIO_WritePin(DIB1_CSA_GPIO_Port, DIB1_CSA_Pin, GPIO_PIN_SET); // deselect DIB1
            m_u_mon_dac = m_rxData.u_mon;
            m_i_mon_dac = m_rxData.i_mon;
            m_u_set_dac = m_rxData.u_set;
            m_i_set_dac = m_rxData.i_set;

            m_CV_ACTIVE = (m_rxData.flags & DCP_FLAG_CV_ACTIVE) != 0U;
            m_CC_ACTIVE = (m_rxData.flags & DCP_FLAG_CC_ACTIVE) != 0U;
			m_PWRGOOD = (m_rxData.flags & DCP_FLAG_PWRGOOD) != 0U;
			m_RPOL = (m_rxData.flags & DCP_FLAG_RSENSE_ERR) == 0U;

            g_debugDIB1IoexpDiagFlags = m_rxData.ioexp_diag_flags;
            g_debugDIB1IoexpSpiErrorCount = m_rxData.ioexp_spi_error_count;
            g_debugDIB1IoexpDiagExpected = m_rxData.ioexp_diag_expected;
            g_debugDIB1IoexpDiagActual = m_rxData.ioexp_diag_actual;

            // if (!m_calConfLoaded) {
            //     m_calConfLoaded = true;

            //     uint32_t crc = crc32(((const uint8_t *)&m_rxData.cal_conf) + sizeof(uint32_t), sizeof(m_rxData.cal_conf) - sizeof(uint32_t));

            //     if (crc == m_rxData.cal_conf.header.checksum) {
            //         auto &channel = eez::psu::Channel::get(0);
            //         memcpy(&channel.cal_conf, &m_rxData.cal_conf, sizeof(m_rxData.cal_conf));
            //     }
            // }

            g_spiDoneDIB1 = 1;
        } else if (g_spiDoneDIB1 == 3) {
            g_debugDIB1SpiError++;
	        HAL_GPIO_WritePin(DIB1_CSA_GPIO_Port, DIB1_CSA_Pin, GPIO_PIN_SET); // deselect DIB1
            HAL_SPI_Abort(&hspi2);
            g_spiDoneDIB1 = 1;
        }

        // Is slave ready?
        if (HAL_GPIO_ReadPin(DIB1_IRQ_GPIO_Port, DIB1_IRQ_Pin) == GPIO_PIN_RESET) {
            if (m_sync == 0) {
                if (m_txData.OE != m_is_on) {
                    if (m_is_on) {
                        m_txData.flags |= DCP_FLAG_OE;
                    } else {
                        m_txData.flags &= ~DCP_FLAG_OE;
                    }
                    m_sync = 1;
                }
            } else if (m_sync == 1) {
                HAL_GPIO_WritePin(DIB_SYNC_GPIO_Port, DIB_SYNC_Pin, GPIO_PIN_SET);
                HAL_Delay(1);
                HAL_GPIO_WritePin(DIB_SYNC_GPIO_Port, DIB_SYNC_Pin, GPIO_PIN_RESET);
                m_sync = 0;
            }

            m_txData.u_dac = m_u_set;
            m_txData.i_dac = m_i_set;

            // auto &channel = eez::psu::Channel::get(0);
            // memcpy(&m_txData.cal_conf, &channel.cal_conf, sizeof(m_txData.cal_conf));

            g_spiDoneDIB1 = 0;
            HAL_GPIO_WritePin(DIB1_CSA_GPIO_Port, DIB1_CSA_Pin, GPIO_PIN_RESET); // select DIB1
            HAL_SPI_TransmitReceive_DMA(&hspi2, (uint8_t *)&m_txData, (uint8_t *)&m_rxData, sizeof(DCP_SPI_Comm_Packet));
        }
    }
#endif

#if defined(EEZ_PLATFORM_SIMULATOR)	
    updateValues(channelIndex);

    m_u_mon_dac = g_uMon[channelIndex];
    m_i_mon_dac = g_iMon[channelIndex];
    m_u_set_dac = g_uSet[channelIndex];
    m_i_set_dac = g_iSet[channelIndex];

	m_CV_ACTIVE = simulator::getCV(channelIndex);
	m_CC_ACTIVE = simulator::getCC(channelIndex);
	m_PWRGOOD = simulator::getPwrgood(channel.channelIndex);
	m_RPOL = simulator::getRPol(channelIndex);
#endif
}
