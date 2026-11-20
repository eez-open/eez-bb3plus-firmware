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

// The IO port on the CM5 GPIOs (platform.h: readPin, writePin, isPinAvailable,
// uart*). Each pin is its own line request of /dev/gpiochip0 (RP1), so a pin
// can be reconfigured without touching the others.
//
// The UART on DIN1 (RX) and DOUT1 (TX) is bit-banged (uart_bitbang.h):
//  - TX: a thread sets the DOUT1 line for each bit (a write to the RP1 RIO
//    registers, see mapRio) and busy-waits until the end of the bit, on a
//    timeline that starts again with each frame;
//  - RX: DIN1 is requested with edge events, a thread decodes the frames from
//    the kernel timestamps of the edges, so it runs only when the line moves.
// The RP1 PIO UART (rp1-pio-uart overlay) isn't used: while the overlay is
// loaded the GPIO2/GPIO3 lines belong to it and DIN1/DOUT1 are unavailable.

#include <eez/conf-internal.h>

#if defined(EEZ_PLATFORM_CM5_RASPI)

#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#include <bb3/debug_log.h>
#include <bb3/io_pins.h>
#include <bb3/platform/platform.h>
#include <bb3/sysmcu.h>
#include <bb3/uart.h>

#include "io_port.h"
#include <eez-bb3plus-sysmcu-firmware/Core/Inc/sysmcu_protocol.h>
#include "uart_bitbang.h"

namespace eez {
namespace platform {

static const char *GPIO_CHIP = "/dev/gpiochip0";

// The RP1 GPIO of each pin, in the order of io_pins.h, by the revision of the
// mainboard. GPIO0 is ID_SD and GPIO1 ID_SC: config.txt needs
// force_eeprom_read=0, GPIO34 is CAM_GPIO0: config.txt needs
// dtparam=cam0_reg=off.
//
// An output of one revision is an input of another one: on r1B3 GPIO34 is DIN2,
// driven by the isolator, on r1B2 it is DOUT3. So when the revision isn't known,
// only the pins are used that are the same in all revisions. (r1B1 is as r1B2,
// SYSMCU can't tell them apart. r1B3 is the manufactured one, tag mb_r1b3 of
// eez-bb3plus.)
static const unsigned PIN_OFFSETS_R1B2[NUM_IO_PINS] = { 2, 1, 35, 3, 16, 34 };
static const unsigned PIN_OFFSETS_R1B3[NUM_IO_PINS] = { 2, 34, 1, 3, 16, 0 };
static const unsigned PIN_OFFSETS_R1B4[NUM_IO_PINS] = { 2, 34, 1, 3, 16, 0 };
static const unsigned PIN_OFFSETS_UNKNOWN[NUM_IO_PINS] = { 2, NO_GPIO, NO_GPIO, 3, 16, NO_GPIO };
// set by io_port_init
static const unsigned *PIN_OFFSETS = PIN_OFFSETS_UNKNOWN;
static const char *PIN_NAMES[NUM_IO_PINS] = { "DIN1", "DIN2", "DIN3", "DOUT1", "DOUT2", "DOUT3" };

// the kernel event buffer of the RX line, the maximum (16 per line, 64 lines)
static const unsigned RX_EVENT_BUFFER_SIZE = 1024;

// what the TX queue can hold
static const size_t TX_QUEUE_MAX_SIZE = 64 * 1024;

// the line request of each pin, -1 if the line can't be used
static int g_pinFds[NUM_IO_PINS] = { -1, -1, -1, -1, -1, -1 };

// the line requests (the UART reconfigures DIN1) and the UART state
static std::mutex g_mutex;

static uint64_t nowNs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static int requestLine(unsigned offset, bool output, int value, bool edges) {
    int chipFd = open(GPIO_CHIP, O_RDONLY | O_CLOEXEC);
    if (chipFd < 0) {
        return -1;
    }

    struct gpio_v2_line_request request = {};
    request.offsets[0] = offset;
    request.num_lines = 1;
    snprintf(request.consumer, sizeof(request.consumer), "bb3-plus-io");
    if (output) {
        request.config.flags = GPIO_V2_LINE_FLAG_OUTPUT;
        request.config.num_attrs = 1;
        request.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
        request.config.attrs[0].attr.values = value ? 1 : 0;
        request.config.attrs[0].mask = 1;
    } else {
        request.config.flags = GPIO_V2_LINE_FLAG_INPUT;
        if (edges) {
            request.config.flags |= GPIO_V2_LINE_FLAG_EDGE_RISING | GPIO_V2_LINE_FLAG_EDGE_FALLING;
            request.event_buffer_size = RX_EVENT_BUFFER_SIZE;
        }
    }

    int result = ioctl(chipFd, GPIO_V2_GET_LINE_IOCTL, &request);
    int savedErrno = errno;
    close(chipFd);
    if (result < 0) {
        errno = savedErrno;
        return -1;
    }
    return request.fd;
}

static int getLineValue(int fd) {
    struct gpio_v2_line_values values = {};
    values.mask = 1;
    if (ioctl(fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) {
        return 0;
    }
    return (values.bits & 1) ? 1 : 0;
}

static void setLineValue(int fd, int state) {
    struct gpio_v2_line_values values = {};
    values.mask = 1;
    values.bits = state ? 1 : 0;
    ioctl(fd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values);
}

// The RIO registers of the RP1 GPIO bank 0 (GPIO0 .. GPIO27) in
// /dev/gpiomem0, for the UART TX: a write to the SET or CLR alias of the
// output register changes the pin without a system call. With the ioctl
// (about 0.6 us each) about one frame in six had a bit late by more than a
// quarter of a bit at 38400 baud, with the register writes about one in 60
// (measured on the reference unit). The line stays requested through
// /dev/gpiochip0 (direction, owner), only its level is written here. nullptr
// if the mapping failed: the TX uses the ioctl then.
static volatile uint32_t *g_rioBank0;
static const size_t GPIOMEM0_SIZE = 0x30000;
static const size_t RIO_BANK0_OFFSET = 0x10000;
static const size_t RIO_SET_ALIAS = 0x2000;
static const size_t RIO_CLR_ALIAS = 0x3000;

static void mapRio() {
    int fd = open("/dev/gpiomem0", O_RDWR | O_SYNC | O_CLOEXEC);
    if (fd < 0) {
        debug_log::report("warning", "platform", -1, "IO port: cannot open /dev/gpiomem0: %s, the UART TX uses the ioctl", strerror(errno));
        return;
    }
    void *base = mmap(nullptr, GPIOMEM0_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (base == MAP_FAILED) {
        debug_log::report("warning", "platform", -1, "IO port: cannot map /dev/gpiomem0: %s, the UART TX uses the ioctl", strerror(errno));
        return;
    }
    g_rioBank0 = (volatile uint32_t *)((uint8_t *)base + RIO_BANK0_OFFSET);
}

static void setTxLevel(int fd, unsigned offset, int state) {
    if (g_rioBank0 && offset < 28) {
        g_rioBank0[(state ? RIO_SET_ALIAS : RIO_CLR_ALIAS) / 4] = 1u << offset;
    } else {
        setLineValue(fd, state);
    }
}

////////////////////////////////////////////////////////////////////////////////
// UART

static struct {
    bool open;
    uart_bitbang::Format format;

    int stopFd; // eventfd, wakes up the RX thread to stop
    std::thread rxThread;

    std::thread txThread;
    std::mutex txMutex;
    std::condition_variable txCondition;
    std::deque<uint8_t> txQueue;
    bool txRunning; // guarded by txMutex: uartTransmit queues only while true
} g_uart = { false, {}, -1, {}, {}, {}, {}, {}, false };

static void rxThread(int lineFd, int stopFd, uart_bitbang::Format format) {
    pthread_setname_np(pthread_self(), "uart-rx");

    uart_bitbang::Decoder decoder;
    decoder.reset(format);

    struct gpio_v2_line_event events[64];
    uint8_t received[256];
    uint32_t lastSeqno = 0;
    bool overflowReported = false;

    for (;;) {
        int timeoutMs = -1;
        uint64_t deadline = decoder.getDeadline();
        if (deadline) {
            uint64_t now = nowNs();
            timeoutMs = deadline > now ? (int)((deadline - now + 999999) / 1000000) : 0;
        }

        struct pollfd fds[2] = { { lineFd, POLLIN, 0 }, { stopFd, POLLIN, 0 } };
        int result = poll(fds, 2, timeoutMs);
        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }
            debug_log::report("error", "platform", -1, "UART: poll failed: %s", strerror(errno));
            break;
        }
        if (fds[1].revents) {
            break;
        }

        if (fds[0].revents & POLLIN) {
            ssize_t size = read(lineFd, events, sizeof(events));
            int n = size > 0 ? (int)(size / sizeof(events[0])) : 0;
            for (int i = 0; i < n; i++) {
                if (lastSeqno != 0 && events[i].line_seqno != lastSeqno + 1 && !overflowReported) {
                    // the kernel buffer was full, the thread didn't run for too long
                    debug_log::report("warning", "platform", -1, "UART: RX edges lost (kernel event buffer full)");
                    overflowReported = true;
                }
                lastSeqno = events[i].line_seqno;
                decoder.onEdge(events[i].timestamp_ns, events[i].id == GPIO_V2_LINE_EVENT_RISING_EDGE);
            }
        }

        size_t n = decoder.poll(nowNs(), received, sizeof(received));
        if (n > 0) {
            uart::onReceived(received, n);
        }
    }

    if (decoder.framingErrors || decoder.parityErrors) {
        DebugLogInfo(debug_log::LEVEL_BASIC, "platform", "UART: RX framing errors %u, parity errors %u",
            (unsigned)decoder.framingErrors, (unsigned)decoder.parityErrors);
    }
}

static void txThread(int lineFd, uart_bitbang::Format format) {
    pthread_setname_np(pthread_self(), "uart-tx");

    // a real-time priority makes late bits rarer (not gone: interrupts and
    // the IRQ threads of the modules still delay it); works only if the user
    // may (ulimit -r)
    struct sched_param param = {};
    param.sched_priority = 50;
    int err = pthread_setschedparam(pthread_self(), SCHED_FIFO, &param);
    static bool g_priorityReported;
    if (err != 0 && !g_priorityReported) {
        g_priorityReported = true;
        DebugLogInfo(debug_log::LEVEL_BASIC, "platform", "UART: TX without a real-time priority: %s", strerror(err));
    }

    uint64_t bitNs = uart_bitbang::getBitTimeNs(format);
    uint8_t chunk[64];

    // frames with a bit late by more than half a bit time: the thread didn't
    // run (an interrupt, another task), the receiver likely got a wrong byte
    uint32_t lateFrames = 0;
    uint32_t frames = 0;

    for (;;) {
        size_t n = 0;
        {
            std::unique_lock<std::mutex> lock(g_uart.txMutex);
            g_uart.txCondition.wait(lock, [] { return !g_uart.txRunning || !g_uart.txQueue.empty(); });
            if (!g_uart.txRunning) {
                break;
            }
            while (n < sizeof(chunk) && !g_uart.txQueue.empty()) {
                chunk[n++] = g_uart.txQueue.front();
                g_uart.txQueue.pop_front();
            }
        }

        uint64_t t = nowNs();
        for (size_t i = 0; i < n; i++) {
            uint8_t bits[uart_bitbang::MAX_FRAME_BITS];
            int numBits = uart_bitbang::encodeFrame(format, chunk[i], bits);

            // the timeline starts again with each frame: after a delay only
            // this frame is wrong, the next ones don't catch up (a longer
            // stop bit is only a longer idle line)
            uint64_t now = nowNs();
            if (now > t) {
                t = now;
            }

            bool late = false;
            for (int b = 0; b < numBits; b++) {
                setTxLevel(lineFd, PIN_OFFSETS[DOUT1], bits[b]);
                if (nowNs() > t + bitNs / 2) {
                    late = true;
                }
                t += bitNs;
                while (nowNs() < t) {
                }
            }

            frames++;
            if (late) {
                lateFrames++;
            }
        }
    }

    if (lateFrames) {
        DebugLogInfo(debug_log::LEVEL_BASIC, "platform", "UART: TX %u of %u frames late by more than half a bit", (unsigned)lateFrames, (unsigned)frames);
    }
}

// with g_mutex locked
static void closeUart() {
    if (!g_uart.open) {
        return;
    }

    uint64_t one = 1;
    if (write(g_uart.stopFd, &one, sizeof(one)) < 0) {
        // the thread isn't waiting for it then
    }
    g_uart.rxThread.join();
    close(g_uart.stopFd);
    g_uart.stopFd = -1;

    {
        std::lock_guard<std::mutex> lock(g_uart.txMutex);
        g_uart.txRunning = false;
        g_uart.txQueue.clear();
    }
    g_uart.txCondition.notify_all();
    g_uart.txThread.join();

    g_uart.open = false;

    // DIN1 back to a plain input
    close(g_pinFds[DIN1]);
    g_pinFds[DIN1] = requestLine(PIN_OFFSETS[DIN1], false, 0, false);
    if (g_pinFds[DIN1] < 0) {
        debug_log::report("error", "platform", -1, "IO port: cannot request GPIO%u for DIN1: %s", PIN_OFFSETS[DIN1], strerror(errno));
    }
}

bool uartOpen(const UartFormat &format) {
    std::lock_guard<std::mutex> lock(g_mutex);

    closeUart();

    if (g_pinFds[DIN1] < 0 || g_pinFds[DOUT1] < 0) {
        return false;
    }

    // DIN1 with edge events
    close(g_pinFds[DIN1]);
    int rxFd = requestLine(PIN_OFFSETS[DIN1], false, 0, true);
    if (rxFd < 0) {
        debug_log::report("error", "platform", -1, "UART: cannot request edge events of GPIO%u (DIN1): %s", PIN_OFFSETS[DIN1], strerror(errno));
        g_pinFds[DIN1] = requestLine(PIN_OFFSETS[DIN1], false, 0, false);
        return false;
    }
    g_pinFds[DIN1] = rxFd;

    g_uart.stopFd = eventfd(0, EFD_CLOEXEC);
    if (g_uart.stopFd < 0) {
        debug_log::report("error", "platform", -1, "UART: eventfd failed: %s", strerror(errno));
        close(g_pinFds[DIN1]);
        g_pinFds[DIN1] = requestLine(PIN_OFFSETS[DIN1], false, 0, false);
        return false;
    }

    g_uart.format.baudRate = format.baudRate;
    g_uart.format.dataBits = format.dataBits;
    g_uart.format.parity = format.parity;
    g_uart.format.stopBits = format.stopBits;

    // TX idles high
    setLineValue(g_pinFds[DOUT1], 1);

    {
        std::lock_guard<std::mutex> txLock(g_uart.txMutex);
        g_uart.txRunning = true;
        g_uart.txQueue.clear();
    }
    g_uart.rxThread = std::thread(rxThread, rxFd, g_uart.stopFd, g_uart.format);
    g_uart.txThread = std::thread(txThread, g_pinFds[DOUT1], g_uart.format);
    g_uart.open = true;

    DebugLogInfo(debug_log::LEVEL_BASIC, "platform", "UART: %u baud, %u data bits, parity %u, %u stop bits",
        (unsigned)format.baudRate, (unsigned)format.dataBits, (unsigned)format.parity, (unsigned)format.stopBits);
    return true;
}

void uartClose() {
    std::lock_guard<std::mutex> lock(g_mutex);
    closeUart();
}

bool uartTransmit(const uint8_t *data, size_t size) {
    {
        std::lock_guard<std::mutex> lock(g_uart.txMutex);
        if (!g_uart.txRunning) {
            return false;
        }
        if (g_uart.txQueue.size() + size > TX_QUEUE_MAX_SIZE) {
            return false;
        }
        g_uart.txQueue.insert(g_uart.txQueue.end(), data, data + size);
    }
    g_uart.txCondition.notify_one();
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// pins

void io_port_init() {
    std::lock_guard<std::mutex> lock(g_mutex);

    switch (g_sysmcuBoardRevision) {
    case SYSMCU_BOARD_REVISION_R1B2:
        PIN_OFFSETS = PIN_OFFSETS_R1B2;
        break;
    case SYSMCU_BOARD_REVISION_R1B3:
        PIN_OFFSETS = PIN_OFFSETS_R1B3;
        break;
    case SYSMCU_BOARD_REVISION_R1B4:
        PIN_OFFSETS = PIN_OFFSETS_R1B4;
        break;
    }

    mapRio();

    for (int pin = 0; pin < NUM_IO_PINS; pin++) {
        if (PIN_OFFSETS[pin] == NO_GPIO) {
            debug_log::report("warning", "platform", -1, "IO port: %s is not used, the revision of the mainboard is not known (update the SYSMCU firmware)", PIN_NAMES[pin]);
            continue;
        }
        bool output = pin >= DOUT1;
        g_pinFds[pin] = requestLine(PIN_OFFSETS[pin], output, 0, false);
        if (g_pinFds[pin] < 0) {
            int err = errno;
            debug_log::report("error", "platform", -1, "IO port: cannot request GPIO%u for %s: %s%s", PIN_OFFSETS[pin],
                PIN_NAMES[pin], strerror(err),
                err == EBUSY && (pin == DIN1 || pin == DOUT1) ? " (remove dtoverlay=rp1-pio-uart from config.txt)" : "");
        }
    }
}

unsigned io_port_getGpio(int pin) {
    if (pin < 0 || pin >= NUM_IO_PINS) {
        return NO_GPIO;
    }
    return PIN_OFFSETS[pin];
}

bool isPinAvailable(int pin) {
    std::lock_guard<std::mutex> lock(g_mutex);
    return pin >= 0 && pin < NUM_IO_PINS && g_pinFds[pin] >= 0;
}

int readPin(int pin) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (pin < 0 || pin >= NUM_IO_PINS || g_pinFds[pin] < 0) {
        return 0;
    }
    return getLineValue(g_pinFds[pin]);
}

void writePin(int pin, int state) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (pin < DOUT1 || pin >= NUM_IO_PINS || g_pinFds[pin] < 0) {
        return;
    }
    // the TX thread drives DOUT1 while the UART is open
    if (pin == DOUT1 && g_uart.open) {
        return;
    }
    setLineValue(g_pinFds[pin], state);
}

} // namespace platform
} // namespace eez

#endif
