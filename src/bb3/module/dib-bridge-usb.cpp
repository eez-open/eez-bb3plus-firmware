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

#include "dib-bridge-usb.h"

#if defined(EEZ_PLATFORM_CM5_RASPI)

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include <array>

#include <bb3/system.h>
#include <bb3/debug_log.h>

// USB comm port (CDC ACM) is a byte stream, so each frame is wrapped as:
//
//   SOF     2 bytes    0xEE 0xB3
//   LENGTH  uint32_t   payload length, little endian, at most FRAME_SIZE
//   PAYLOAD LENGTH     fields
//   CRC     uint16_t   CRC-16/CCITT-FALSE of LENGTH and PAYLOAD, little endian
//
// Both sides send a frame only when they have something to send. Receiver
// resynchronizes by searching for the next SOF after invalid frame.

#define FRAME_SIZE (4 * 1024)

#define SOF_0 0xEEU
#define SOF_1 0xB3U

#define FRAME_HEADER_SIZE (2 + sizeof(uint32_t))
#define FRAME_CRC_SIZE sizeof(uint16_t)
#define FRAME_OVERHEAD (FRAME_HEADER_SIZE + FRAME_CRC_SIZE)

// how long to wait for the module to accept the frame
#define SEND_TIMEOUT_MS 100U

#define RETRY_INTERVAL_MS 1000U

// The USB CDC device of each slot, by the slot index. Only slot 1 uses the USB
// link, see getBridge in module.cpp. The device is named by the hub port of the
// slot (the ttyACM numbers follow the enumeration order): DIB1 is on port 6,
// DIB2 on 7, DIB3 on 5, DIB4 on 4 and DIB5 on 3.
static const struct {
    const char *DEVICE;
} DIB_RESOURCES[] = {
    { "/dev/serial/by-path/platform-xhci-hcd.1-usb-0:1.6:1.0" },
};

static const unsigned NUM_DIB_RESOURCES = sizeof(DIB_RESOURCES) / sizeof(DIB_RESOURCES[0]);

static constexpr std::array<uint16_t, 256> makeCrc16Table() {
    std::array<uint16_t, 256> table{};
    for (unsigned i = 0; i < 256; ++i) {
        uint16_t crc = (uint16_t)(i << 8U);
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x8000U) ? (uint16_t)((crc << 1U) ^ 0x1021U) : (uint16_t)(crc << 1U);
        }
        table[i] = crc;
    }
    return table;
}

static constexpr auto CRC16_TABLE = makeCrc16Table();

static uint16_t crc16(uint16_t crc, const uint8_t *data, size_t size) {
    while (size--) {
        crc = (uint16_t)((crc << 8U) ^ CRC16_TABLE[(uint8_t)((crc >> 8U) ^ *data++)]);
    }
    return crc;
}

struct DibBridgeUsbContext {
    uint8_t slotIndex;

    int fd;

    unsigned consecutiveErrors;
    uint64_t nextOpenAttemptMs;

    uint8_t txBuffer[FRAME_OVERHEAD + FRAME_SIZE];

    // received bytes not yet consumed as frames
    uint8_t rxBuffer[FRAME_OVERHEAD + FRAME_SIZE];
    size_t rxBufferLength;
};

static int openSerial(const char *device) {
    int fd = open(device, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        return -1;
    }

    struct termios tty;
    if (tcgetattr(fd, &tty) < 0) {
        close(fd);
        return -1;
    }

    // raw 8-bit transfer, baud rate is ignored by CDC ACM
    cfmakeraw(&tty);
    tty.c_cflag |= CLOCAL | CREAD;
    tty.c_cflag &= ~CRTSCTS;
    cfsetispeed(&tty, B115200);
    cfsetospeed(&tty, B115200);

    if (tcsetattr(fd, TCSANOW, &tty) < 0) {
        close(fd);
        return -1;
    }

    // drop anything left from the previous session
    tcflush(fd, TCIOFLUSH);

    return fd;
}

static void closeDevice(DibBridgeUsbContext *context) {
    if (context->fd >= 0) {
        close(context->fd);
        context->fd = -1;
    }
    context->rxBufferLength = 0;
}

static bool openDevice(DibBridgeUsbContext *context) {
    const char *device = DIB_RESOURCES[context->slotIndex].DEVICE;

    context->fd = openSerial(device);
    if (context->fd < 0) {
        return false;
    }

    DebugLogInfo(eez::debug_log::LEVEL_BASIC, "module", "DIB%d: using %s", context->slotIndex + 1, device);

    context->rxBufferLength = 0;
    context->consecutiveErrors = 0;
    return true;
}

static void reportError(DibBridgeUsbContext *context, const char *operation, bool closeTransport) {
    ++context->consecutiveErrors;
    if (context->consecutiveErrors == 1 || context->consecutiveErrors % 100 == 0) {
        eez::debug_log::report("error", "module", context->slotIndex, "DIB%d: USB %s failed (%u consecutive): %s",
            context->slotIndex + 1, operation, context->consecutiveErrors, strerror(errno));
    }
    if (closeTransport) {
        closeDevice(context);
        context->nextOpenAttemptMs = eez::monotonicMilliseconds() + RETRY_INTERVAL_MS;
    }
}

// Reopens the device, not more often than RETRY_INTERVAL_MS, if it was closed
// because of an error (e.g. module was disconnected).
static bool ensureDeviceOpen(DibBridgeUsbContext *context) {
    if (context->fd >= 0) {
        return true;
    }
    uint64_t now = eez::monotonicMilliseconds();
    if (now < context->nextOpenAttemptMs) {
        return false;
    }
    context->nextOpenAttemptMs = now + RETRY_INTERVAL_MS;
    return openDevice(context);
}

static void consumeRxBytes(DibBridgeUsbContext *context, size_t n) {
    context->rxBufferLength -= n;
    memmove(context->rxBuffer, context->rxBuffer + n, context->rxBufferLength);
}

// Takes the next valid frame from rxBuffer. Returns payload length (copied to
// data), 0 if there is no complete frame in rxBuffer or -1 if frame doesn't
// fit in data.
static int parseFrame(DibBridgeUsbContext *context, uint8_t *data, int max_length) {
    for (;;) {
        // skip to SOF
        size_t i = 0;
        while (i < context->rxBufferLength &&
               !(context->rxBuffer[i] == SOF_0 && (i + 1 == context->rxBufferLength || context->rxBuffer[i + 1] == SOF_1))) {
            ++i;
        }
        if (i > 0) {
            consumeRxBytes(context, i);
        }

        if (context->rxBufferLength < FRAME_HEADER_SIZE) {
            return 0;
        }

        uint32_t length;
        memcpy(&length, context->rxBuffer + 2, sizeof(length));
        if (length > FRAME_SIZE) {
            // not a real SOF, continue searching after it
            consumeRxBytes(context, 1);
            continue;
        }

        size_t frameSize = FRAME_OVERHEAD + length;
        if (context->rxBufferLength < frameSize) {
            return 0;
        }

        uint16_t crc;
        memcpy(&crc, context->rxBuffer + FRAME_HEADER_SIZE + length, sizeof(crc));
        if (crc16(0xFFFFU, context->rxBuffer + 2, sizeof(uint32_t) + length) != crc) {
            errno = EBADMSG;
            reportError(context, "receive", false);
            consumeRxBytes(context, 1);
            continue;
        }

        if (length > (uint32_t)max_length) {
            consumeRxBytes(context, frameSize);
            errno = EMSGSIZE;
            reportError(context, "receive", false);
            return -1;
        }

        memcpy(data, context->rxBuffer + FRAME_HEADER_SIZE, length);
        consumeRxBytes(context, frameSize);

        if (length == 0) {
            // empty frame carries nothing, look for the next one
            continue;
        }

        context->consecutiveErrors = 0;
        return (int)length;
    }
}

// comm port is present only if the firmware of the module is running
static bool dib_bridge_usb_is_firmware_installed(uint8_t slotIndex, uint16_t moduleType) {
    (void)moduleType;

    return slotIndex < NUM_DIB_RESOURCES && DIB_RESOURCES[slotIndex].DEVICE &&
        access(DIB_RESOURCES[slotIndex].DEVICE, F_OK) == 0;
}

static void *dib_bridge_usb_init(uint8_t slotIndex, uint16_t moduleType) {
    (void)moduleType;

    if (slotIndex >= NUM_DIB_RESOURCES) {
        return nullptr;
    }

    DibBridgeUsbContext *context = (DibBridgeUsbContext *)calloc(1, sizeof(DibBridgeUsbContext));
    if (!context) {
        return nullptr;
    }

    context->slotIndex = slotIndex;
    context->fd = -1;

    if (!openDevice(context)) {
        free(context);
        return nullptr;
    }

    return context;
}

static int dib_bridge_usb_send(void *context_, const uint8_t *data, int data_length) {
    DibBridgeUsbContext *context = (DibBridgeUsbContext *)context_;

    if (data_length < 0 || data_length > FRAME_SIZE) {
        errno = EINVAL;
        reportError(context, "send", false);
        return -1;
    }

    if (!ensureDeviceOpen(context)) {
        return -1;
    }

    uint32_t length = (uint32_t)data_length;
    uint8_t *p = context->txBuffer;
    *p++ = SOF_0;
    *p++ = SOF_1;
    memcpy(p, &length, sizeof(length));
    p += sizeof(length);
    memcpy(p, data, length);
    p += length;
    uint16_t crc = crc16(0xFFFFU, context->txBuffer + 2, sizeof(uint32_t) + length);
    memcpy(p, &crc, sizeof(crc));
    p += sizeof(crc);

    size_t frameSize = p - context->txBuffer;
    size_t written = 0;
    uint64_t deadline = eez::monotonicMilliseconds() + SEND_TIMEOUT_MS;

    while (written < frameSize) {
        ssize_t result = write(context->fd, context->txBuffer + written, frameSize - written);
        if (result > 0) {
            written += result;
            continue;
        }

        if (result < 0 && errno == EINTR) {
            continue;
        }

        if (result < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            uint64_t now = eez::monotonicMilliseconds();
            if (now >= deadline) {
                // Module is not reading. If frame is partially sent the
                // module will resync on the next SOF.
                errno = ETIMEDOUT;
                reportError(context, "send", false);
                return -1;
            }

            struct pollfd pollFd = {};
            pollFd.fd = context->fd;
            pollFd.events = POLLOUT;
            if (poll(&pollFd, 1, (int)(deadline - now)) < 0 && errno != EINTR) {
                reportError(context, "send", true);
                return -1;
            }
            continue;
        }

        // module disconnected
        if (result == 0) {
            errno = EIO;
        }
        reportError(context, "send", true);
        return -1;
    }

    context->consecutiveErrors = 0;
    return 0;
}

static int dib_bridge_usb_receive(void *context_, uint8_t *data, int max_length, uint32_t timeout_ms) {
    DibBridgeUsbContext *context = (DibBridgeUsbContext *)context_;

    if (!ensureDeviceOpen(context)) {
        return -1;
    }

    uint64_t deadline = eez::monotonicMilliseconds() + timeout_ms;

    for (;;) {
        int length = parseFrame(context, data, max_length);
        if (length != 0) {
            return length;
        }

        // rxBuffer can hold the largest frame, so there is always space here
        ssize_t result = read(context->fd, context->rxBuffer + context->rxBufferLength,
            sizeof(context->rxBuffer) - context->rxBufferLength);
        if (result > 0) {
            context->rxBufferLength += result;
            continue;
        }

        if (result < 0 && errno == EINTR) {
            continue;
        }

        if (result < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            uint64_t now = eez::monotonicMilliseconds();
            if (now >= deadline) {
                return 0;
            }

            struct pollfd pollFd = {};
            pollFd.fd = context->fd;
            pollFd.events = POLLIN;
            if (poll(&pollFd, 1, (int)(deadline - now)) < 0 && errno != EINTR) {
                reportError(context, "receive", true);
                return -1;
            }
            continue;
        }

        // module disconnected
        if (result == 0) {
            errno = EIO;
        }
        reportError(context, "receive", true);
        return -1;
    }
}

// The comm port goes away while the module is in its bootloader, after the
// firmware update it is opened again by the next send or receive.
static void dib_bridge_usb_close(void *context_) {
    DibBridgeUsbContext *context = (DibBridgeUsbContext *)context_;
    closeDevice(context);
    context->nextOpenAttemptMs = 0;
}

ModuleBridge g_dibBridgeUSB = {
    FRAME_SIZE,
    true,
    dib_bridge_usb_is_firmware_installed,
    dib_bridge_usb_init,
    nullptr,
    nullptr,
    dib_bridge_usb_send,
    dib_bridge_usb_receive,
    nullptr,
    dib_bridge_usb_close
};

#endif
