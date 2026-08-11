/*
 * Copyright (C) 2026-present, Envox d.o.o.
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

#include "dib-bridge-spi.h"

uint32_t g_debugDIBTick[NUM_DIB_DEBUG_SLOTS];
uint32_t g_debugDIBWaitForIrq[NUM_DIB_DEBUG_SLOTS];
uint32_t g_debugDIBSpiSuccess[NUM_DIB_DEBUG_SLOTS];
uint32_t g_debugDIBSpiError[NUM_DIB_DEBUG_SLOTS];

uint32_t g_debug_dib_adc_sps_rate[NUM_DIB_DEBUG_SLOTS];
uint32_t g_debug_dib_adc_sps_rx_rate[NUM_DIB_DEBUG_SLOTS];
uint32_t g_debug_dib_transfer_rate[NUM_DIB_DEBUG_SLOTS];
uint32_t g_debug_dib_adc_samples_skipped[NUM_DIB_DEBUG_SLOTS];

#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// SPI transfer is one frame followed by CRC8 of the frame. Before each
// transfer BB3+ waits for the module to be ready (IRQ line low). The module
// raises IRQ while it is processing the received frame.

#define FRAME_SIZE 1024
#define TRANSFER_SIZE (FRAME_SIZE + 1)

// delay of the next transfer after CRC error
#define CRC_ERROR_DELAY_MS 10U

// how long to wait for the m to become ready for the next transfer
#define IRQ_TIMEOUT_MS 100U

#include <array>
#include <cstddef>
#include <cstdint>

static constexpr std::array<uint8_t, 256> makeCrc8Table() {
    std::array<uint8_t, 256> table{};
    for (unsigned i = 0; i < 256; ++i) {
        uint8_t crc = (uint8_t)i;
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80U) ? (uint8_t)((crc << 1U) ^ 0x07U) : (uint8_t)(crc << 1U);
        }
        table[i] = crc;
    }
    return table;
}

static constexpr auto CRC8_TABLE = makeCrc8Table();

static uint8_t crc8(const uint8_t *data, size_t size) {
    uint8_t crc = 0;
    while (size--) {
        crc = CRC8_TABLE[crc ^ *data++];
    }
    return crc;
}

#endif

#if defined(EEZ_PLATFORM_CM5_RASPI)

#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <linux/spi/spidev.h>
#include <poll.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

#include <bb3/tasks.h>

// Each slot has its own worker thread which does the blocking part of the
// exchange (waiting for the module IRQ and SPI transfer), so slots are not
// waiting for each other. Slots on the same SPI bus (DIB1 and DIB3, DIB2 and
// DIB5) are serialized by the kernel only for the duration of SPI transfer.

static const struct {
    const char *SPI_DEVICE;
    const char *GPIO_CHIP;
    unsigned IRQ_OFFSET;
} DIB_RESOURCES[] = {
    { "/dev/spidev5.0", "/dev/gpiochip0", 19U }, // DIB1
    { "/dev/spidev0.0", "/dev/gpiochip0", 20U }, // DIB2
    { "/dev/spidev5.1", "/dev/gpiochip0", 21U }, // DIB3
    { "/dev/spidev3.1", "/dev/gpiochip0", 22U }, // DIB4
    { "/dev/spidev0.1", "/dev/gpiochip0", 23U }, // DIB5
};

static const unsigned NUM_DIB_RESOURCES = sizeof(DIB_RESOURCES) / sizeof(DIB_RESOURCES[0]);

#define SPI_SPEED_HZ (16000000U)
#define RETRY_INTERVAL_MS 1000U

enum TransmitState {
    // no exchange in progress, txBuffer and rxBuffer are owned by the caller
    TRANSMIT_IDLE,
    // exchange requested, txBuffer and rxBuffer are owned by the worker
    TRANSMIT_REQUESTED,
    // exchange finished, rxBuffer is owned by the caller
    TRANSMIT_DONE_OK,
    TRANSMIT_DONE_ERROR
};

struct DibBridgeSpiContext {
    uint8_t slotIndex;

    std::atomic<int> transmitState;
    std::mutex workerMutex;
    std::condition_variable workerCondition;

    // fields below are used by the worker thread only

    int spiFd;
    int irqFd;

    // set after each transfer, module has to raise IRQ before it is ready again
    bool waitForIrqHigh;

    // set when the module didn't raise IRQ after the previous transfer, until
    // the next transfer
    bool irqTimedOut;

    unsigned consecutiveErrors;
    uint64_t nextOpenAttemptMs;

    // set after CRC error, next transfer is not started before this time
    uint64_t crcErrorDelayUntilMs;

    // frame followed by CRC8
    uint8_t txBuffer[TRANSFER_SIZE];
    uint8_t rxBuffer[TRANSFER_SIZE];
};

static uint64_t monotonicMilliseconds() {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000U + (uint64_t)now.tv_nsec / 1000000U;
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

// Requests IRQ input line with edge events (non blocking reads).
static int openIrqLine(const char *chipPath, unsigned offset, const char *consumer) {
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
    request.config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING | GPIO_V2_LINE_FLAG_EDGE_FALLING;
    snprintf(request.consumer, sizeof(request.consumer), "%s", consumer);

    if (ioctl(chipFd, GPIO_V2_GET_LINE_IOCTL, &request) < 0) {
        close(chipFd);
        return -1;
    }
    close(chipFd);

    int fdFlags = fcntl(request.fd, F_GETFL);
    if (fdFlags < 0 || fcntl(request.fd, F_SETFL, fdFlags | O_NONBLOCK) < 0) {
        close(request.fd);
        return -1;
    }

    return request.fd;
}

static void closeDevices(DibBridgeSpiContext *context) {
    if (context->irqFd >= 0) {
        close(context->irqFd);
        context->irqFd = -1;
    }
    if (context->spiFd >= 0) {
        close(context->spiFd);
        context->spiFd = -1;
    }
    context->waitForIrqHigh = false;
    context->irqTimedOut = false;
}

static bool openDevices(DibBridgeSpiContext *context) {
    const char *spiDevice = DIB_RESOURCES[context->slotIndex].SPI_DEVICE;
    const char *gpioChip = DIB_RESOURCES[context->slotIndex].GPIO_CHIP;
    unsigned irqOffset = DIB_RESOURCES[context->slotIndex].IRQ_OFFSET;

    context->spiFd = openSpi(spiDevice);
    if (context->spiFd < 0) {
        fprintf(stderr, "DIB%d: cannot open %s: %s\n", context->slotIndex + 1, spiDevice, strerror(errno));
        return false;
    }

    context->irqFd = openIrqLine(gpioChip, irqOffset, "bb3-plus-dib-irq");
    if (context->irqFd < 0) {
        fprintf(stderr, "DIB%d: cannot request IRQ %s:%u: %s\n", context->slotIndex + 1, gpioChip, irqOffset, strerror(errno));
        closeDevices(context);
        return false;
    }

    fprintf(stderr, "DIB%d: using %s at %.4f MHz, IRQ %s:%u\n",
        context->slotIndex + 1, spiDevice, SPI_SPEED_HZ / 1000000.0, gpioChip, irqOffset);

    context->consecutiveErrors = 0;
    return true;
}

static bool isAllZeros(const uint8_t *data, size_t size) {
    while (size--) {
        if (*data++ != 0) {
            return false;
        }
    }
    return true;
}

static int readIrq(DibBridgeSpiContext *context) {
    struct gpio_v2_line_values values = {};
    values.mask = 1;
    if (ioctl(context->irqFd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) {
        return -1;
    }
    return (values.bits & 1U) != 0U;
}

// Reads all pending IRQ edge events. Returns 1 if there was any edge, 0 if not
// and -1 on error.
static int consumeIrqEdges(DibBridgeSpiContext *context) {
    bool sawEdge = false;
    for (;;) {
        struct gpio_v2_line_event events[16];
        ssize_t size = read(context->irqFd, events, sizeof(events));
        if (size >= (ssize_t)sizeof(events[0])) {
            sawEdge = true;
            continue;
        }
        if (size < 0 && errno == EINTR) {
            continue;
        }
        if (size < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            return sawEdge ? 1 : 0;
        }
        errno = EIO;
        return -1;
    }
}

// Waits until the module is ready for the next transfer, i.e. IRQ is low and,
// after previous transfer, it was raised in the meantime. Returns false on
// error or timeout (errno is ETIMEDOUT).
static bool waitForModuleReady(DibBridgeSpiContext *context) {
    uint64_t deadline = monotonicMilliseconds() + IRQ_TIMEOUT_MS;

    for (;;) {
        int edge = consumeIrqEdges(context);
        if (edge < 0) {
            return false;
        }

        int irq = readIrq(context);
        if (irq < 0) {
            return false;
        }

        // IRQ was low after previous transfer, so any edge since then means
        // the module raised it
        if (context->waitForIrqHigh && (irq != 0 || edge != 0)) {
            context->waitForIrqHigh = false;
        }

        if (!context->waitForIrqHigh && irq == 0) {
            // drop falling edge that could arrive between consumeIrqEdges and
            // readIrq, otherwise it would be taken as a module response to the
            // next transfer
            if (consumeIrqEdges(context) < 0) {
                return false;
            }
            return true;
        }

        ++g_debugDIBWaitForIrq[context->slotIndex];

        uint64_t now = monotonicMilliseconds();
        if (now >= deadline) {
            // The rising edge could have been missed (module IRQ is low and it
            // waits for the next transfer), don't wait for it again, otherwise
            // this would never recover.
            if (context->waitForIrqHigh) {
                context->waitForIrqHigh = false;
                context->irqTimedOut = true;
            }
            errno = ETIMEDOUT;
            return false;
        }

        struct pollfd pollFd = {};
        pollFd.fd = context->irqFd;
        pollFd.events = POLLIN;
        if (poll(&pollFd, 1, (int)(deadline - now)) < 0 && errno != EINTR) {
            return false;
        }
    }
}

static void reportError(DibBridgeSpiContext *context, const char *operation, bool closeTransport) {
    ++g_debugDIBSpiError[context->slotIndex];
    ++context->consecutiveErrors;
    if (context->consecutiveErrors == 1 || context->consecutiveErrors % 100 == 0) {
        fprintf(stderr, "DIB%d: %s failed (%u consecutive): %s\n",
            context->slotIndex + 1, operation, context->consecutiveErrors, strerror(errno));
    }
    if (closeTransport) {
        closeDevices(context);
        context->nextOpenAttemptMs = monotonicMilliseconds() + RETRY_INTERVAL_MS;
    }
}

// Exchanges txBuffer, prepared by transmit_start, with the module into
// rxBuffer. Called from the worker thread. Returns 0 on success.
static int transferFrame(DibBridgeSpiContext *context) {
    ++g_debugDIBTick[context->slotIndex];

    if (context->crcErrorDelayUntilMs) {
        uint64_t now = monotonicMilliseconds();
        if (now < context->crcErrorDelayUntilMs) {
            usleep((useconds_t)(context->crcErrorDelayUntilMs - now) * 1000U);
        }
        context->crcErrorDelayUntilMs = 0;
    }

    if (context->spiFd < 0 || context->irqFd < 0) {
        uint64_t now = monotonicMilliseconds();
        if (now < context->nextOpenAttemptMs) {
            return -1;
        }
        context->nextOpenAttemptMs = now + RETRY_INTERVAL_MS;
        if (!openDevices(context)) {
            return -1;
        }
    }

    if (!waitForModuleReady(context)) {
        // on timeout keep the devices open, module is just not responding
        reportError(context, "IRQ wait", errno != ETIMEDOUT);
        return -1;
    }

    struct spi_ioc_transfer transfer = {};
    transfer.tx_buf = reinterpret_cast<uintptr_t>(context->txBuffer);
    transfer.rx_buf = reinterpret_cast<uintptr_t>(context->rxBuffer);
    transfer.len = TRANSFER_SIZE;
    transfer.speed_hz = SPI_SPEED_HZ;
    transfer.bits_per_word = 8;

    int result = ioctl(context->spiFd, SPI_IOC_MESSAGE(1), &transfer);
    if (result < 0 || (size_t)result != TRANSFER_SIZE) {
        if (result >= 0) {
            errno = EIO;
        }
        reportError(context, "SPI transfer", true);
        return -1;
    }

    context->waitForIrqHigh = true;

    // Without a module IRQ line stays low and MISO reads all zeros, which is
    // a frame with a valid CRC. So after IRQ timeout an all-zero frame is
    // taken as no response, otherwise IRQ timeout and successful transfer
    // would alternate.
    bool irqTimedOut = context->irqTimedOut;
    context->irqTimedOut = false;
    if (irqTimedOut && isAllZeros(context->rxBuffer, TRANSFER_SIZE)) {
        errno = ENODEV;
        reportError(context, "SPI transfer", false);
        return -1;
    }

    if (crc8(context->rxBuffer, FRAME_SIZE) != context->rxBuffer[FRAME_SIZE]) {
        errno = EBADMSG;
        reportError(context, "SPI transfer", false);
        context->crcErrorDelayUntilMs = monotonicMilliseconds() + CRC_ERROR_DELAY_MS;
        return -1;
    }

    ++g_debugDIBSpiSuccess[context->slotIndex];
    context->consecutiveErrors = 0;
    return 0;
}

static void workerThread(DibBridgeSpiContext *context) {
    // shown by profilers, debuggers and top -H
    char name[16];
    snprintf(name, sizeof(name), "dib%d-spi", context->slotIndex + 1);
    pthread_setname_np(pthread_self(), name);

    for (;;) {
        {
            std::unique_lock<std::mutex> lock(context->workerMutex);
            context->workerCondition.wait(lock, [context] {
                return context->transmitState.load(std::memory_order_acquire) == TRANSMIT_REQUESTED;
            });
        }

        int result = transferFrame(context);

        // release: rxBuffer is written before the caller sees the done state
        context->transmitState.store(result == 0 ? TRANSMIT_DONE_OK : TRANSMIT_DONE_ERROR, std::memory_order_release);

        // PSU thread handles the received frame and starts the next exchange
        eez::wakeUpPsuThread();
    }
}

static void *dib_bridge_spi_init(uint8_t slotIndex, uint16_t moduleType) {
    (void)moduleType;

    if (slotIndex >= NUM_DIB_RESOURCES) {
        return nullptr;
    }

    DibBridgeSpiContext *context = new DibBridgeSpiContext();

    context->slotIndex = slotIndex;
    context->transmitState = TRANSMIT_IDLE;
    context->spiFd = -1;
    context->irqFd = -1;

    if (!openDevices(context)) {
        delete context;
        return nullptr;
    }

    // context is never freed, so the thread runs until the program exits
    std::thread(workerThread, context).detach();

    return context;
}

static int dib_bridge_spi_transmit_start(void *context_, const uint8_t *in_data, int data_length) {
    DibBridgeSpiContext *context = (DibBridgeSpiContext *)context_;

    if (data_length <= 0 || data_length > FRAME_SIZE) {
        return -1;
    }

    if (context->transmitState.load(std::memory_order_acquire) != TRANSMIT_IDLE) {
        // previous exchange is not finished or its result was not taken
        return -1;
    }

    // frame shorter than FRAME_SIZE is zero filled
    memset(context->txBuffer, 0, FRAME_SIZE);
    memcpy(context->txBuffer, in_data, data_length);
    context->txBuffer[FRAME_SIZE] = crc8(context->txBuffer, FRAME_SIZE);

    {
        std::lock_guard<std::mutex> lock(context->workerMutex);
        context->transmitState.store(TRANSMIT_REQUESTED, std::memory_order_release);
    }
    context->workerCondition.notify_one();

    return 0;
}

static int dib_bridge_spi_transmit_poll(void *context_, uint8_t *out_data, int data_length) {
    DibBridgeSpiContext *context = (DibBridgeSpiContext *)context_;

    if (data_length <= 0 || data_length > FRAME_SIZE) {
        return -1;
    }

    int state = context->transmitState.load(std::memory_order_acquire);
    if (state == TRANSMIT_REQUESTED) {
        return 0;
    }
    if (state == TRANSMIT_IDLE) {
        // not started
        return -1;
    }

    if (state == TRANSMIT_DONE_OK) {
        memcpy(out_data, context->rxBuffer, data_length);
    }

    context->transmitState.store(TRANSMIT_IDLE, std::memory_order_release);

    return state == TRANSMIT_DONE_OK ? 1 : -1;
}

#elif defined(EEZ_PLATFORM_STM32)

#include <main.h>
#include <spi.h>

// Exchange is started with transmit_start and done in transmit_poll, when
// the module is ready (IRQ is low). SPI transfer itself is blocking.

struct DibBridgeSpiContext {
    bool transmitStarted;
    uint32_t transmitStartTick;

    // frame followed by CRC8
    uint8_t txBuffer[TRANSFER_SIZE];
    uint8_t rxBuffer[TRANSFER_SIZE];
};

static void *dib_bridge_spi_init(uint8_t slotIndex, uint16_t moduleType) {
    (void)moduleType;

    if (slotIndex != 0) {
        return nullptr;
    }

    return calloc(1, sizeof(DibBridgeSpiContext));
}

static int dib_bridge_spi_transmit_start(void *context_, const uint8_t *in_data, int data_length) {
    DibBridgeSpiContext *context = (DibBridgeSpiContext *)context_;

    if (context->transmitStarted || data_length <= 0 || data_length > FRAME_SIZE) {
        ++g_debugDIBSpiError[0];
        return -1;
    }

    // frame shorter than FRAME_SIZE is zero filled
    memset(context->txBuffer, 0, FRAME_SIZE);
    memcpy(context->txBuffer, in_data, data_length);
    context->txBuffer[FRAME_SIZE] = crc8(context->txBuffer, FRAME_SIZE);

    context->transmitStarted = true;
    context->transmitStartTick = HAL_GetTick();

    return 0;
}

static int dib_bridge_spi_transmit_poll(void *context_, uint8_t *out_data, int data_length) {
    DibBridgeSpiContext *context = (DibBridgeSpiContext *)context_;

    if (!context->transmitStarted || data_length <= 0 || data_length > FRAME_SIZE) {
        ++g_debugDIBSpiError[0];
        return -1;
    }

    // wait for the module to be ready
    if (HAL_GPIO_ReadPin(DIB1_IRQ_GPIO_Port, DIB1_IRQ_Pin) != GPIO_PIN_RESET) {
        ++g_debugDIBWaitForIrq[0];
        if (HAL_GetTick() - context->transmitStartTick >= IRQ_TIMEOUT_MS) {
            context->transmitStarted = false;
            ++g_debugDIBSpiError[0];
            return -1;
        }
        return 0;
    }

    context->transmitStarted = false;

    ++g_debugDIBTick[0];

    HAL_GPIO_WritePin(DIB1_CSA_GPIO_Port, DIB1_CSA_Pin, GPIO_PIN_RESET); // select DIB1
    HAL_StatusTypeDef status = HAL_SPI_TransmitReceive(&hspi2, context->txBuffer, context->rxBuffer, TRANSFER_SIZE, IRQ_TIMEOUT_MS);
    HAL_GPIO_WritePin(DIB1_CSA_GPIO_Port, DIB1_CSA_Pin, GPIO_PIN_SET); // deselect DIB1

    if (status != HAL_OK) {
        ++g_debugDIBSpiError[0];
        HAL_SPI_Abort(&hspi2);
        return -1;
    }

    if (crc8(context->rxBuffer, FRAME_SIZE) != context->rxBuffer[FRAME_SIZE]) {
        ++g_debugDIBSpiError[0];
        return -1;
    }

    memcpy(out_data, context->rxBuffer, data_length);

    ++g_debugDIBSpiSuccess[0];
    return 1;
}

#endif

#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)

DibBridge g_dibBridgeSPI = {
    FRAME_SIZE,
    false,
    dib_bridge_spi_init,
    dib_bridge_spi_transmit_start,
    dib_bridge_spi_transmit_poll,
    nullptr,
    nullptr,
    nullptr
};

#endif
