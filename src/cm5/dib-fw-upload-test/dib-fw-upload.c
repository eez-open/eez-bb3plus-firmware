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

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <inttypes.h>
#include <linux/gpio.h>
#include <linux/spi/spidev.h>
#include <linux/usbdevice_fs.h>
#include <misc/rp1_pio_if.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

////////////////////////////////////////////////////////////////////////////////
// SYSMCU

#define SYSMCU_FRAME_SIZE 528U
#define SYSMCU_TAG 0xA2EF1780U
#define PERSIST_CONF_SIZE (512U - 16U)
#define DEFAULT_SYSMCU_SPI_DEVICE "/dev/spidev3.0"
#define DEFAULT_GPIO_CHIP "/dev/gpiochip0"
#define DEFAULT_SYSMCU_IRQ_OFFSET 24U
#define SYSMCU_SPI_SPEED_HZ 4687500U

// how long to wait for SYSMCU to become ready (IRQ low) for the next transfer
#define SYSMCU_READY_TIMEOUT_MS 1000U
// how long to wait for SYSMCU to raise IRQ after transfer (start of processing)
#define SYSMCU_BUSY_TIMEOUT_MS 20U
#define SYSMCU_ACTION_RETRIES 5U

// SYSMCU action bits, 4 bits per DIB slot starting with bit 1 for DIB1
// (see SYMCU_ACTION_DIBx_* in ../sysmcu.cpp). Bit is set only in the frame
// which requests the pin change.
enum {
    ACTION_RESET_HIGH = 0,
    ACTION_RESET_LOW = 1,
    ACTION_BOOT0_HIGH = 2,
    ACTION_BOOT0_LOW = 3
};

#define SYSMCU_ACTION(slot_index, action) (1U << (1U + 4U * (unsigned)(slot_index) + (unsigned)(action)))

typedef struct {
    uint32_t tag;
    int32_t encoder_value_delta;
    uint32_t encoder_sw;
    uint32_t action;
    uint8_t persist_conf[PERSIST_CONF_SIZE];
    uint8_t reserved[SYSMCU_FRAME_SIZE - 16U - PERSIST_CONF_SIZE];
} SysmcuData;

// frame + CRC8
#define SYSMCU_TRANSFER_SIZE (SYSMCU_FRAME_SIZE + 1U)

_Static_assert(sizeof(SysmcuData) == SYSMCU_FRAME_SIZE, "SYSMCU packet layout changed");
_Static_assert(offsetof(SysmcuData, persist_conf) == 16, "SYSMCU packet is not packed as expected");

typedef struct {
    int spi_fd;
    int irq_fd;
    SysmcuData rx_data;
    bool have_rx_data;
} Sysmcu;

////////////////////////////////////////////////////////////////////////////////
// DIB module STM32 system bootloader

#define NUM_DIB_SLOTS 5

static const char *const DIB_SPI_DEVICES[NUM_DIB_SLOTS] = {
    "/dev/spidev5.0", // DIB1
    "/dev/spidev0.0", // DIB2
    "/dev/spidev5.1", // DIB3
    "/dev/spidev3.1", // DIB4
    "/dev/spidev0.1", // DIB5
};

#define DEFAULT_BL_SPI_SPEED_HZ 1000000U
#define BL_MAX_SPI_SPEED_HZ 8000000U

#define BL_SPI_SOF 0x5A
#define BL_UART_SYNC 0x7F
#define BL_ACK 0x79
#define BL_NACK 0x1F

#define BL_CMD_GET_ID 0x02
#define BL_CMD_READ_MEMORY 0x11
#define BL_CMD_WRITE_MEMORY 0x31
#define BL_CMD_EXTENDED_ERASE 0x44
#define BL_CMD_GO 0x21

#define BL_FLASH_START_ADDRESS 0x08000000U
#define BL_CHUNK_SIZE 256U

#define BL_SYNC_RETRIES 10U
#define BL_CONNECT_RETRIES 3U

// Over SPI the bootloader ACKs before the flash operation is finished. While
// flash is erased or programmed the target CPU stalls, so bytes of the next
// command would be lost (SPI receive FIFO overrun) and the bootloader would
// wait for them forever. So wait for the flash operation to finish.
// STM32G0 page erase is 22 ms typical, but a command 50 ms after page erase
// ACK was still lost
#define BL_SPI_ERASE_SETTLE_MS 100U
#define BL_SPI_WRITE_SETTLE_MS 5U  // 256 bytes = 32 double words, ~3 ms
#define BL_SYNC_ACK_TIMEOUT_MS 200U
#define BL_ACK_TIMEOUT_MS 1000U
#define BL_ERASE_TIMEOUT_MS 60000U
#define BL_CHUNK_RETRIES 3U

// reset pulse width and time for the bootloader to start after reset
#define RESET_PULSE_MS 20U
#define BOOT0_SETUP_MS 10U
#define BOOTLOADER_STARTUP_MS 100U

////////////////////////////////////////////////////////////////////////////////
// UART (8E1) on RP1 PIO
//
// STM32 USART bootloader requires 8 data bits, even parity and 1 stop bit.
// The kernel rp1-pio-uart driver (/dev/ttyPIO0) supports only 8N1, so this
// program runs its own TX and RX state machines on RP1 PIO with 9-bit frames
// (8 data bits + parity bit). Programs are pico-examples uart_tx and uart_rx
// changed from 8 to 9 bits, 8 PIO cycles per bit. They can run next to
// rp1-pio-uart (which is idle while bb3-plus is stopped), there is enough PIO
// instruction memory and state machines for both.
//
// All DIB modules share UART_TX/UART_RX (CM5 GPIO3/GPIO2), so all other DIB
// modules are held in reset while the bootloader is used over UART.

#define PIO_DEVICE "/dev/pio0"
#define PIO_CLOCK_HZ 200000000U
#define UART_TX_GPIO 3U
#define UART_RX_GPIO 2U
#define DEFAULT_UART_BAUD 57600U
#define MAX_UART_BAUD 115200U

static const uint16_t UART_TX_PROGRAM[] = {
    0x9fa0, // 0: pull   block           side 1 [7]
    0xf728, // 1: set    x, 8            side 0 [7]
    0x6001, // 2: out    pins, 1
    0x0642, // 3: jmp    x--, 2                 [6]
};

static const uint16_t UART_RX_PROGRAM[] = {
    0x2020, // 0: wait   0 pin, 0
    0xea28, // 1: set    x, 8                   [10]
    0x4001, // 2: in     pins, 1
    0x0642, // 3: jmp    x--, 2                 [6]
    0x00c7, // 4: jmp    pin, 7
    0x20a0, // 5: wait   1 pin, 0  (framing error, wait for idle line)
    0x0000, // 6: jmp    0
    0x8020, // 7: push   block
};

#define NUM_INSTRUCTIONS(program) (sizeof(program) / sizeof(program[0]))

// PIO state machine register fields (same as RP2040)
#define PIO_EXECCTRL_SIDE_EN (1U << 30)
#define PIO_EXECCTRL_JMP_PIN_LSB 24
#define PIO_EXECCTRL_WRAP_TOP_LSB 12
#define PIO_EXECCTRL_WRAP_BOTTOM_LSB 7
#define PIO_SHIFTCTRL_FJOIN_RX (1U << 31)
#define PIO_SHIFTCTRL_FJOIN_TX (1U << 30)
#define PIO_SHIFTCTRL_OUT_SHIFTDIR_RIGHT (1U << 19)
#define PIO_SHIFTCTRL_IN_SHIFTDIR_RIGHT (1U << 18)
#define PIO_PINCTRL_SIDESET_COUNT_LSB 29
#define PIO_PINCTRL_OUT_COUNT_LSB 20
#define PIO_PINCTRL_IN_BASE_LSB 15
#define PIO_PINCTRL_SIDESET_BASE_LSB 10
#define PIO_PINCTRL_OUT_BASE_LSB 0

typedef struct {
    int fd;
    int tx_sm;
    int rx_sm;
    int tx_offset;
    int rx_offset;
} PioUart;

typedef enum {
    INTERFACE_SPI,
    INTERFACE_UART,
    INTERFACE_USB
} Interface;

typedef struct {
    Interface interface;
    int spi_fd;
    uint32_t spi_speed_hz;
    PioUart uart;
    uint8_t last_rx;
    // product ID, set by bl_connect
    uint16_t pid;
    // optional chip select driven around each SPI transfer, when the SPI
    // device's own chip select isn't connected to the target (SYSMCU)
    void (*spi_select)(void *context, bool selected);
    void *spi_select_context;
} Bootloader;

////////////////////////////////////////////////////////////////////////////////
// Firmware image

#define MAX_IMAGE_SIZE (4U * 1024U * 1024U)

typedef struct {
    // padded to flash programming granularity
    uint32_t base;
    uint32_t size;
    uint8_t *data;
    // exact range of the loaded file
    uint32_t start;
    uint32_t length;
} Image;

////////////////////////////////////////////////////////////////////////////////

static volatile sig_atomic_t g_interrupted;
static bool g_verbose;

static void handle_signal(int signal_number) {
    (void)signal_number;
    g_interrupted = 1;
}

static uint64_t now_ms(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000U + (uint64_t)now.tv_nsec / 1000000U;
}

static void sleep_us(unsigned us) {
    struct timespec delay = {
        .tv_sec = us / 1000000U,
        .tv_nsec = (long)(us % 1000000U) * 1000L,
    };
    while (nanosleep(&delay, &delay) < 0 && errno == EINTR && !g_interrupted) {
    }
}

static void sleep_ms(unsigned ms) {
    sleep_us(ms * 1000U);
}

static uint8_t crc8_stm32(const uint8_t *data, size_t size) {
    uint8_t crc = 0;

    for (size_t index = 0; index < size; ++index) {
        crc ^= data[index];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80U) != 0U ? (uint8_t)((crc << 1U) ^ 0x07U) : (uint8_t)(crc << 1U);
        }
    }

    return crc;
}

static int open_spi(const char *device, uint32_t speed_hz) {
    int fd = open(device, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        fprintf(stderr, "Cannot open SPI device %s: %s\n", device, strerror(errno));
        return -1;
    }

    uint32_t mode = SPI_MODE_0;
    uint8_t bits_per_word = 8;
    if (ioctl(fd, SPI_IOC_WR_MODE32, &mode) < 0 ||
        ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits_per_word) < 0 ||
        ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed_hz) < 0) {
        fprintf(stderr, "Cannot configure SPI device %s: %s\n", device, strerror(errno));
        close(fd);
        return -1;
    }

    return fd;
}

// Requests IRQ input line with rising edge events (non blocking reads).
static int open_irq_line(const char *chip_path, unsigned offset) {
    int chip_fd = open(chip_path, O_RDONLY | O_CLOEXEC);
    if (chip_fd < 0) {
        fprintf(stderr, "Cannot open GPIO chip %s: %s\n", chip_path, strerror(errno));
        return -1;
    }

    struct gpiochip_info chip_info = {0};
    if (ioctl(chip_fd, GPIO_GET_CHIPINFO_IOCTL, &chip_info) < 0) {
        fprintf(stderr, "Cannot inspect GPIO chip %s: %s\n", chip_path, strerror(errno));
        close(chip_fd);
        return -1;
    }
    if (offset >= chip_info.lines) {
        fprintf(stderr, "GPIO offset %u is outside %s (%u lines)\n", offset, chip_path, chip_info.lines);
        close(chip_fd);
        return -1;
    }

    struct gpio_v2_line_request request = {0};
    request.offsets[0] = offset;
    request.num_lines = 1;
    request.config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING;
    snprintf(request.consumer, sizeof(request.consumer), "dib-fw-upload");

    if (ioctl(chip_fd, GPIO_V2_GET_LINE_IOCTL, &request) < 0) {
        int error = errno;
        fprintf(stderr, "Cannot request GPIO %u from %s: %s\n", offset, chip_path, strerror(error));
        if (error == EBUSY) {
            fprintf(stderr, "The line is used by another process, stop bb3-plus before running this program.\n");
        }
        close(chip_fd);
        return -1;
    }
    close(chip_fd);

    int fd_flags = fcntl(request.fd, F_GETFL);
    if (fd_flags < 0 || fcntl(request.fd, F_SETFL, fd_flags | O_NONBLOCK) < 0) {
        fprintf(stderr, "Cannot configure GPIO %u: %s\n", offset, strerror(errno));
        close(request.fd);
        return -1;
    }

    return request.fd;
}

static int read_irq(int irq_fd) {
    struct gpio_v2_line_values values = {
        .mask = 1,
    };

    if (ioctl(irq_fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) {
        return -1;
    }

    return (values.bits & 1U) != 0U;
}

static void drain_irq_events(int irq_fd) {
    struct gpio_v2_line_event events[16];
    while (read(irq_fd, events, sizeof(events)) > 0) {
    }
}

////////////////////////////////////////////////////////////////////////////////
// SYSMCU communication

static int sysmcu_open(Sysmcu *sysmcu, const char *spi_device, const char *gpio_chip, unsigned irq_offset) {
    memset(sysmcu, 0, sizeof(*sysmcu));

    sysmcu->irq_fd = open_irq_line(gpio_chip, irq_offset);
    if (sysmcu->irq_fd < 0) {
        return -1;
    }

    sysmcu->spi_fd = open_spi(spi_device, SYSMCU_SPI_SPEED_HZ);
    if (sysmcu->spi_fd < 0) {
        close(sysmcu->irq_fd);
        return -1;
    }

    return 0;
}

static void sysmcu_close(Sysmcu *sysmcu) {
    close(sysmcu->spi_fd);
    close(sysmcu->irq_fd);
}

// Waits for SYSMCU to be ready for the next transfer (IRQ low).
static int sysmcu_wait_ready(Sysmcu *sysmcu) {
    uint64_t deadline = now_ms() + SYSMCU_READY_TIMEOUT_MS;
    for (;;) {
        int irq = read_irq(sysmcu->irq_fd);
        if (irq < 0) {
            return -1;
        }
        if (irq == 0) {
            return 0;
        }
        if (g_interrupted) {
            errno = EINTR;
            return -1;
        }
        if (now_ms() >= deadline) {
            errno = ETIMEDOUT;
            return -1;
        }
        sleep_us(200);
    }
}

// One SYSMCU frame transfer (SYSMCU_FRAME_SIZE bytes + CRC8). Returns -1
// with errno EBADMSG if received frame has wrong CRC.
static int sysmcu_transfer(Sysmcu *sysmcu, const void *tx_frame, void *rx_frame) {
    if (sysmcu_wait_ready(sysmcu) < 0) {
        return -1;
    }

    uint8_t tx_buffer[SYSMCU_TRANSFER_SIZE];
    uint8_t rx_buffer[SYSMCU_TRANSFER_SIZE] = {0};
    memcpy(tx_buffer, tx_frame, SYSMCU_FRAME_SIZE);
    tx_buffer[SYSMCU_FRAME_SIZE] = crc8_stm32(tx_buffer, SYSMCU_FRAME_SIZE);

    struct spi_ioc_transfer transfer = {
        .tx_buf = (uintptr_t)tx_buffer,
        .rx_buf = (uintptr_t)rx_buffer,
        .len = sizeof(tx_buffer),
        .speed_hz = SYSMCU_SPI_SPEED_HZ,
        .bits_per_word = 8,
    };

    drain_irq_events(sysmcu->irq_fd);

    int result = ioctl(sysmcu->spi_fd, SPI_IOC_MESSAGE(1), &transfer);

    // SYSMCU raises IRQ while it is processing the received frame. Wait for
    // that, so the next ready check doesn't see IRQ which is still low from
    // before the transfer. Timeout is not an error, rising edge could have
    // been missed.
    struct pollfd poll_fd = {
        .fd = sysmcu->irq_fd,
        .events = POLLIN,
    };
    if (poll(&poll_fd, 1, SYSMCU_BUSY_TIMEOUT_MS) > 0) {
        drain_irq_events(sysmcu->irq_fd);
    }

    if (result < 0) {
        return -1;
    }
    if ((size_t)result != sizeof(tx_buffer)) {
        errno = EIO;
        return -1;
    }
    if (crc8_stm32(rx_buffer, SYSMCU_FRAME_SIZE) != rx_buffer[SYSMCU_FRAME_SIZE]) {
        errno = EBADMSG;
        return -1;
    }

    memcpy(rx_frame, rx_buffer, SYSMCU_FRAME_SIZE);
    return 0;
}

// One SYSMCU data frame exchange. Received data is sent back (same as BB3+
// firmware does) with the action field replaced. Until valid data is
// received, frames with tag 0 are sent, which SYSMCU ignores.
static int sysmcu_exchange(Sysmcu *sysmcu, uint32_t action) {
    SysmcuData tx_data;
    if (sysmcu->have_rx_data) {
        tx_data = sysmcu->rx_data;
        tx_data.tag = SYSMCU_TAG;
        tx_data.action = action;
    } else {
        memset(&tx_data, 0, sizeof(tx_data));
    }

    SysmcuData rx_data;
    if (sysmcu_transfer(sysmcu, &tx_data, &rx_data) < 0) {
        return -1;
    }
    if (rx_data.tag != SYSMCU_TAG) {
        errno = EPROTO;
        return -1;
    }

    sysmcu->rx_data = rx_data;
    sysmcu->have_rx_data = true;
    return 0;
}

// Sends action to SYSMCU and waits until SYSMCU has processed it.
static int sysmcu_action(Sysmcu *sysmcu, uint32_t action, const char *description) {
    for (unsigned attempt = 1; attempt <= SYSMCU_ACTION_RETRIES && !g_interrupted; ++attempt) {
        // first get valid data from SYSMCU, so it is sent back unchanged
        if (!sysmcu->have_rx_data && sysmcu_exchange(sysmcu, 0) < 0) {
            fprintf(stderr, "SYSMCU: transfer failed (attempt %u/%u): %s\n",
                    attempt, SYSMCU_ACTION_RETRIES, strerror(errno));
            continue;
        }

        // Repeating the action after a failed transfer is harmless, it only
        // sets pin level.
        if (sysmcu_exchange(sysmcu, action) < 0 || sysmcu_wait_ready(sysmcu) < 0) {
            fprintf(stderr, "SYSMCU: %s failed (attempt %u/%u): %s\n",
                    description, attempt, SYSMCU_ACTION_RETRIES, strerror(errno));
            continue;
        }

        return 0;
    }

    if (g_interrupted) {
        errno = EINTR;
    }
    fprintf(stderr, "SYSMCU: %s failed\n", description);
    return -1;
}

static int dib_set_pin(Sysmcu *sysmcu, int slot_index, int action) {
    static const char *const ACTION_NAMES[] = {
        "RESET high",
        "RESET low",
        "BOOT0 high",
        "BOOT0 low",
    };

    char description[64];
    snprintf(description, sizeof(description), "DIB%d %s", slot_index + 1, ACTION_NAMES[action]);
    return sysmcu_action(sysmcu, SYSMCU_ACTION(slot_index, action), description);
}

static int dib_enter_bootloader(Sysmcu *sysmcu, int slot_index) {
    printf("Resetting DIB%d into bootloader...\n", slot_index + 1);
    if (dib_set_pin(sysmcu, slot_index, ACTION_RESET_LOW) < 0) {
        return -1;
    }
    sleep_ms(BOOT0_SETUP_MS);
    if (dib_set_pin(sysmcu, slot_index, ACTION_BOOT0_HIGH) < 0) {
        return -1;
    }
    sleep_ms(RESET_PULSE_MS);
    if (dib_set_pin(sysmcu, slot_index, ACTION_RESET_HIGH) < 0) {
        return -1;
    }
    sleep_ms(BOOTLOADER_STARTUP_MS);
    return 0;
}

static int dib_start_application(Sysmcu *sysmcu, int slot_index) {
    printf("Resetting DIB%d into application...\n", slot_index + 1);
    // try all steps even if some fails, so the module is left running if possible
    int result = dib_set_pin(sysmcu, slot_index, ACTION_BOOT0_LOW);
    sleep_ms(BOOT0_SETUP_MS);
    if (dib_set_pin(sysmcu, slot_index, ACTION_RESET_LOW) < 0) {
        result = -1;
    }
    sleep_ms(RESET_PULSE_MS);
    if (dib_set_pin(sysmcu, slot_index, ACTION_RESET_HIGH) < 0) {
        result = -1;
    }
    return result;
}

// All DIB modules share UART lines, so when UART is used other modules are
// held in reset.
static int dib_hold_other_slots_in_reset(Sysmcu *sysmcu, int slot_index, bool hold) {
    printf(hold ? "Holding other DIB modules in reset...\n" : "Releasing other DIB modules from reset...\n");
    // try all slots even if some fails
    int result = 0;
    for (int other_index = 0; other_index < NUM_DIB_SLOTS; ++other_index) {
        if (other_index != slot_index &&
            dib_set_pin(sysmcu, other_index, hold ? ACTION_RESET_LOW : ACTION_RESET_HIGH) < 0) {
            result = -1;
        }
    }
    return result;
}

////////////////////////////////////////////////////////////////////////////////
// PIO UART

static int pio_add_program(int fd, const uint16_t *instructions, size_t count) {
    struct rp1_pio_add_program_args args = {0};
    args.num_instrs = (uint16_t)count;
    args.origin = RP1_PIO_ORIGIN_ANY;
    memcpy(args.instrs, instructions, count * sizeof(instructions[0]));
    return ioctl(fd, PIO_IOC_ADD_PROGRAM, &args);
}

static void pio_remove_program(int fd, size_t count, int offset) {
    struct rp1_pio_remove_program_args args = {
        .num_instrs = (uint16_t)count,
        .origin = (uint16_t)offset,
    };
    ioctl(fd, PIO_IOC_REMOVE_PROGRAM, &args);
}

static int pio_claim_unused_sm(int fd) {
    struct rp1_pio_sm_claim_args args = { .mask = 0 };
    return ioctl(fd, PIO_IOC_SM_CLAIM, &args);
}

static void pio_release_sm(int fd, int sm) {
    struct rp1_pio_sm_set_enabled_args enable = { .mask = (uint16_t)(1U << sm), .enable = 0 };
    ioctl(fd, PIO_IOC_SM_SET_ENABLED, &enable);
    struct rp1_pio_sm_claim_args claim = { .mask = (uint16_t)(1U << sm) };
    ioctl(fd, PIO_IOC_SM_UNCLAIM, &claim);
}

// 8 PIO cycles per bit, 16.8 fixed point divider
static uint32_t pio_uart_clkdiv(uint32_t baud) {
    uint64_t div256 = ((uint64_t)PIO_CLOCK_HZ * 256U + 4U * baud) / (8U * baud);
    return (uint32_t)(((div256 >> 8) << 16) | ((div256 & 0xFFU) << 8));
}

static void uart_close(PioUart *uart) {
    if (uart->fd < 0) {
        return;
    }
    if (uart->tx_sm >= 0) {
        pio_release_sm(uart->fd, uart->tx_sm);
    }
    if (uart->rx_sm >= 0) {
        pio_release_sm(uart->fd, uart->rx_sm);
    }
    if (uart->tx_offset >= 0) {
        pio_remove_program(uart->fd, NUM_INSTRUCTIONS(UART_TX_PROGRAM), uart->tx_offset);
    }
    if (uart->rx_offset >= 0) {
        pio_remove_program(uart->fd, NUM_INSTRUCTIONS(UART_RX_PROGRAM), uart->rx_offset);
    }
    close(uart->fd);
    uart->fd = -1;
}

static int uart_open(PioUart *uart, uint32_t baud) {
    uart->tx_sm = uart->rx_sm = uart->tx_offset = uart->rx_offset = -1;

    uart->fd = open(PIO_DEVICE, O_RDWR | O_CLOEXEC);
    if (uart->fd < 0) {
        fprintf(stderr, "Cannot open %s: %s\n", PIO_DEVICE, strerror(errno));
        return -1;
    }

    uart->tx_offset = pio_add_program(uart->fd, UART_TX_PROGRAM, NUM_INSTRUCTIONS(UART_TX_PROGRAM));
    if (uart->tx_offset >= 0) {
        uart->rx_offset = pio_add_program(uart->fd, UART_RX_PROGRAM, NUM_INSTRUCTIONS(UART_RX_PROGRAM));
    }
    if (uart->tx_offset < 0 || uart->rx_offset < 0) {
        fprintf(stderr, "Cannot load PIO program: %s\n", strerror(errno));
        fprintf(stderr, "PIO instruction memory may be used by other drivers (try: sudo modprobe -r rp1_pio_uart).\n");
        uart_close(uart);
        return -1;
    }

    uart->tx_sm = pio_claim_unused_sm(uart->fd);
    if (uart->tx_sm >= 0) {
        uart->rx_sm = pio_claim_unused_sm(uart->fd);
    }
    if (uart->tx_sm < 0 || uart->rx_sm < 0) {
        fprintf(stderr, "Cannot claim PIO state machine: %s\n", strerror(errno));
        fprintf(stderr, "PIO state machines may be used by other drivers (try: sudo modprobe -r rp1_pio_uart).\n");
        uart_close(uart);
        return -1;
    }

    if (g_verbose) {
        printf("  PIO UART: TX SM %d at %d, RX SM %d at %d\n",
               uart->tx_sm, uart->tx_offset, uart->rx_sm, uart->rx_offset);
    }

    uint32_t clkdiv = pio_uart_clkdiv(baud);

    // TX: line idles high, out and side-set (optional) on TX pin
    struct rp1_pio_sm_set_pins_args tx_pins = {
        .sm = (uint16_t)uart->tx_sm,
        .values = 1U << UART_TX_GPIO,
        .mask = 1U << UART_TX_GPIO,
    };
    struct rp1_pio_sm_set_pindirs_args tx_pindirs = {
        .sm = (uint16_t)uart->tx_sm,
        .dirs = 1U << UART_TX_GPIO,
        .mask = 1U << UART_TX_GPIO,
    };
    struct rp1_gpio_init_args tx_gpio = { .gpio = UART_TX_GPIO };
    struct rp1_pio_sm_init_args tx_init = {
        .sm = (uint16_t)uart->tx_sm,
        .initial_pc = (uint16_t)uart->tx_offset,
        .config = {
            .clkdiv = clkdiv,
            .execctrl = PIO_EXECCTRL_SIDE_EN |
                        (uint32_t)(uart->tx_offset + 3) << PIO_EXECCTRL_WRAP_TOP_LSB |
                        (uint32_t)uart->tx_offset << PIO_EXECCTRL_WRAP_BOTTOM_LSB,
            .shiftctrl = PIO_SHIFTCTRL_FJOIN_TX | PIO_SHIFTCTRL_OUT_SHIFTDIR_RIGHT | PIO_SHIFTCTRL_IN_SHIFTDIR_RIGHT,
            .pinctrl = 2U << PIO_PINCTRL_SIDESET_COUNT_LSB |
                       1U << PIO_PINCTRL_OUT_COUNT_LSB |
                       UART_TX_GPIO << PIO_PINCTRL_SIDESET_BASE_LSB |
                       UART_TX_GPIO << PIO_PINCTRL_OUT_BASE_LSB,
        },
    };

    // RX: in and jmp pin on RX pin
    struct rp1_pio_sm_set_pindirs_args rx_pindirs = {
        .sm = (uint16_t)uart->rx_sm,
        .dirs = 0,
        .mask = 1U << UART_RX_GPIO,
    };
    struct rp1_gpio_init_args rx_gpio = { .gpio = UART_RX_GPIO };
    struct rp1_gpio_set_pulls_args rx_pulls = { .gpio = UART_RX_GPIO, .up = 1, .down = 0 };
    struct rp1_pio_sm_init_args rx_init = {
        .sm = (uint16_t)uart->rx_sm,
        .initial_pc = (uint16_t)uart->rx_offset,
        .config = {
            .clkdiv = clkdiv,
            .execctrl = UART_RX_GPIO << PIO_EXECCTRL_JMP_PIN_LSB |
                        (uint32_t)(uart->rx_offset + 7) << PIO_EXECCTRL_WRAP_TOP_LSB |
                        (uint32_t)uart->rx_offset << PIO_EXECCTRL_WRAP_BOTTOM_LSB,
            .shiftctrl = PIO_SHIFTCTRL_FJOIN_RX | PIO_SHIFTCTRL_OUT_SHIFTDIR_RIGHT | PIO_SHIFTCTRL_IN_SHIFTDIR_RIGHT,
            .pinctrl = UART_RX_GPIO << PIO_PINCTRL_IN_BASE_LSB,
        },
    };

    struct rp1_pio_sm_set_enabled_args enable = {
        .mask = (uint16_t)((1U << uart->tx_sm) | (1U << uart->rx_sm)),
        .enable = 1,
    };

    if (ioctl(uart->fd, PIO_IOC_SM_SET_PINS, &tx_pins) < 0 ||
        ioctl(uart->fd, PIO_IOC_SM_SET_PINDIRS, &tx_pindirs) < 0 ||
        ioctl(uart->fd, PIO_IOC_GPIO_INIT, &tx_gpio) < 0 ||
        ioctl(uart->fd, PIO_IOC_SM_INIT, &tx_init) < 0 ||
        ioctl(uart->fd, PIO_IOC_SM_SET_PINDIRS, &rx_pindirs) < 0 ||
        ioctl(uart->fd, PIO_IOC_GPIO_INIT, &rx_gpio) < 0 ||
        ioctl(uart->fd, PIO_IOC_GPIO_SET_PULLS, &rx_pulls) < 0 ||
        ioctl(uart->fd, PIO_IOC_SM_INIT, &rx_init) < 0 ||
        ioctl(uart->fd, PIO_IOC_SM_SET_ENABLED, &enable) < 0) {
        fprintf(stderr, "Cannot configure PIO UART: %s\n", strerror(errno));
        uart_close(uart);
        return -1;
    }

    return 0;
}

static int uart_write_byte(PioUart *uart, uint8_t value) {
    struct rp1_pio_sm_put_args args = {
        .sm = (uint16_t)uart->tx_sm,
        .blocking = 1,
        .data = value | (uint32_t)__builtin_parity(value) << 8,
    };
    return ioctl(uart->fd, PIO_IOC_SM_PUT, &args) < 0 ? -1 : 0;
}

static int uart_read_byte(PioUart *uart, uint8_t *value, unsigned timeout_ms) {
    uint64_t deadline = now_ms() + timeout_ms;
    for (;;) {
        struct rp1_pio_sm_fifo_state_args state = {
            .sm = (uint16_t)uart->rx_sm,
            .tx = 0,
        };
        if (ioctl(uart->fd, PIO_IOC_SM_FIFO_STATE, &state) < 0) {
            return -1;
        }

        if (!state.empty) {
            struct rp1_pio_sm_get_args args = {
                .sm = (uint16_t)uart->rx_sm,
                .blocking = 0,
            };
            if (ioctl(uart->fd, PIO_IOC_SM_GET, &args) < 0) {
                return -1;
            }

            // 9 bits shifted in from the left
            uint32_t frame = args.data >> 23;
            *value = (uint8_t)frame;
            if (((frame >> 8) & 1U) != (uint32_t)__builtin_parity(*value)) {
                errno = EBADMSG;
                return -1;
            }
            return 0;
        }

        if (g_interrupted) {
            errno = EINTR;
            return -1;
        }
        if (now_ms() > deadline) {
            errno = ETIMEDOUT;
            return -1;
        }
        sleep_us(50);
    }
}

static void uart_flush_rx(PioUart *uart) {
    struct rp1_pio_sm_clear_fifos_args args = { .sm = (uint16_t)uart->rx_sm };
    ioctl(uart->fd, PIO_IOC_SM_CLEAR_FIFOS, &args);
}

////////////////////////////////////////////////////////////////////////////////
// STM32 bootloader protocol, SPI (ST AN4286) and USART (ST AN3155)

static void trace_bytes(const char *label, const uint8_t *data, size_t size) {
    printf("  %s", label);
    for (size_t index = 0; index < size && index < 16; ++index) {
        printf(" %02X", data[index]);
    }
    if (size > 16) {
        printf(" ... (%zu bytes)", size);
    }
    printf("\n");
}

static int spi_transfer_quiet(Bootloader *bl, const uint8_t *tx, uint8_t *rx, size_t size) {
    struct spi_ioc_transfer transfer = {
        .tx_buf = (uintptr_t)tx,
        .rx_buf = (uintptr_t)rx,
        .len = (uint32_t)size,
        .speed_hz = bl->spi_speed_hz,
        .bits_per_word = 8,
    };

    if (bl->spi_select) {
        bl->spi_select(bl->spi_select_context, true);
    }
    int result = ioctl(bl->spi_fd, SPI_IOC_MESSAGE(1), &transfer);
    if (bl->spi_select) {
        bl->spi_select(bl->spi_select_context, false);
    }
    if (result < 0) {
        return -1;
    }
    if ((size_t)result != size) {
        errno = EIO;
        return -1;
    }
    return 0;
}

static int spi_transfer(Bootloader *bl, const uint8_t *tx, uint8_t *rx, size_t size) {
    if (spi_transfer_quiet(bl, tx, rx, size) < 0) {
        return -1;
    }
    if (g_verbose) {
        trace_bytes("TX:", tx, size);
        if (rx) {
            trace_bytes("RX:", rx, size);
        }
    }
    return 0;
}

// Prints all bytes, 16 per line.
static void trace_all_bytes(const char *label, const uint8_t *data, size_t size) {
    printf("  %s (%zu bytes)\n", label, size);
    for (size_t offset = 0; offset < size; offset += 16) {
        printf("    %04zX:", offset);
        for (size_t index = offset; index < size && index < offset + 16; ++index) {
            printf(" %02X", data[index]);
        }
        printf("\n");
    }
}

static void trace_polls(uint8_t rx, unsigned count) {
    if (g_verbose && count > 0) {
        printf("  poll: received %02X x%u\n", rx, count);
    }
}

// Sends one frame (one SPI chip select cycle).
static int bl_send(Bootloader *bl, const uint8_t *data, size_t size) {
    if (bl->interface == INTERFACE_SPI) {
        return spi_transfer(bl, data, NULL, size);
    }

    for (size_t index = 0; index < size; ++index) {
        if (uart_write_byte(&bl->uart, data[index]) < 0) {
            return -1;
        }
    }
    if (g_verbose) {
        trace_bytes("TX:", data, size);
    }
    return 0;
}

static int bl_send_byte(Bootloader *bl, uint8_t value) {
    return bl_send(bl, &value, 1);
}

// SPI ACK procedure: clock out one byte at a time (sending dummy 0x00) until
// ACK or NACK is received, then confirm with ACK. Every received byte is
// checked: the bootloader sends the next byte of its reply with each clocked
// byte, so a byte which isn't read (e.g. separate dummy transfer) may be the
// ACK. Other received bytes (e.g. idle/BUSY 0xA5) are ignored.
static int spi_wait_ack(Bootloader *bl, unsigned timeout_ms) {
    uint64_t deadline = now_ms() + timeout_ms;
    unsigned polls = 0;

    // for the trace, repeated received bytes are counted instead of printed
    uint8_t repeated_rx = 0;
    unsigned repeated_count = 0;

    for (;;) {
        if (g_interrupted) {
            trace_polls(repeated_rx, repeated_count);
            errno = EINTR;
            return -1;
        }

        uint8_t tx[1] = {0};
        uint8_t rx = 0;
        if (spi_transfer_quiet(bl, tx, &rx, 1) < 0) {
            trace_polls(repeated_rx, repeated_count);
            return -1;
        }
        bl->last_rx = rx;

        if (rx != repeated_rx) {
            trace_polls(repeated_rx, repeated_count);
            repeated_rx = rx;
            repeated_count = 0;
        }
        ++repeated_count;

        if (rx == BL_ACK || rx == BL_NACK) {
            trace_polls(repeated_rx, repeated_count);
            uint8_t confirm = BL_ACK;
            uint8_t confirm_rx = 0;
            if (spi_transfer_quiet(bl, &confirm, &confirm_rx, 1) < 0) {
                return -1;
            }
            if (g_verbose) {
                printf("  TX: 79 (confirm), RX: %02X\n", confirm_rx);
            }
            if (rx == BL_NACK) {
                errno = EPROTO;
                return -1;
            }
            return 0;
        }

        if (now_ms() > deadline) {
            trace_polls(repeated_rx, repeated_count);
            errno = ETIMEDOUT;
            return -1;
        }

        // poll fast at first, then slow down (erase can take seconds)
        if (++polls > 100) {
            sleep_ms(1);
        }
    }
}

// UART: read bytes until ACK or NACK is received, other bytes are ignored.
static int uart_wait_ack(Bootloader *bl, unsigned timeout_ms) {
    uint64_t deadline = now_ms() + timeout_ms;
    for (;;) {
        uint64_t now = now_ms();
        uint8_t rx;
        if (uart_read_byte(&bl->uart, &rx, now < deadline ? (unsigned)(deadline - now) : 0U) < 0) {
            return -1;
        }
        bl->last_rx = rx;
        if (g_verbose) {
            trace_bytes("RX:", &rx, 1);
        }

        if (rx == BL_ACK) {
            return 0;
        }
        if (rx == BL_NACK) {
            errno = EPROTO;
            return -1;
        }
    }
}

// Returns 0 on ACK, -1 with errno EPROTO on NACK, ETIMEDOUT on timeout.
static int bl_wait_ack(Bootloader *bl, unsigned timeout_ms) {
    return bl->interface == INTERFACE_SPI ? spi_wait_ack(bl, timeout_ms) : uart_wait_ack(bl, timeout_ms);
}

// Reads data frame. Over SPI bootloader sends dummy byte first.
static int bl_receive(Bootloader *bl, uint8_t *data, size_t size) {
    if (bl->interface == INTERFACE_SPI) {
        uint8_t tx[1 + BL_CHUNK_SIZE] = {0};
        uint8_t rx[1 + BL_CHUNK_SIZE];
        if (spi_transfer_quiet(bl, tx, rx, size + 1) < 0) {
            return -1;
        }
        if (g_verbose) {
            trace_all_bytes("RX data", rx, size + 1);
        }
        memcpy(data, rx + 1, size);
        return 0;
    }

    for (size_t index = 0; index < size; ++index) {
        if (uart_read_byte(&bl->uart, &data[index], BL_ACK_TIMEOUT_MS) < 0) {
            return -1;
        }
        bl->last_rx = data[index];
    }
    if (g_verbose) {
        trace_bytes("RX:", data, size);
    }
    return 0;
}

static int bl_sync(Bootloader *bl) {
    for (unsigned attempt = 0; attempt < BL_SYNC_RETRIES; ++attempt) {
        if (bl->interface == INTERFACE_UART) {
            uart_flush_rx(&bl->uart);
        }
        if (bl_send_byte(bl, bl->interface == INTERFACE_SPI ? BL_SPI_SOF : BL_UART_SYNC) < 0) {
            return -1;
        }
        if (bl_wait_ack(bl, BL_SYNC_ACK_TIMEOUT_MS) == 0) {
            return 0;
        }
        // NACK means bootloader is already synchronized (e.g. second run
        // without reset)
        if (errno == EPROTO) {
            return 0;
        }
        if (errno != ETIMEDOUT && errno != EPROTO && errno != EBADMSG) {
            return -1;
        }
    }
    return -1;
}

static int bl_command(Bootloader *bl, uint8_t command) {
    uint8_t frame[3] = { BL_SPI_SOF, command, (uint8_t)(command ^ 0xFFU) };
    // UART command has no start of frame byte
    size_t offset = bl->interface == INTERFACE_SPI ? 0 : 1;
    if (bl->interface == INTERFACE_UART) {
        uart_flush_rx(&bl->uart);
    }
    if (bl_send(bl, frame + offset, sizeof(frame) - offset) < 0) {
        return -1;
    }
    return bl_wait_ack(bl, BL_ACK_TIMEOUT_MS);
}

static int bl_send_address(Bootloader *bl, uint32_t address) {
    uint8_t frame[5] = {
        (uint8_t)(address >> 24),
        (uint8_t)(address >> 16),
        (uint8_t)(address >> 8),
        (uint8_t)address,
        0,
    };
    frame[4] = frame[0] ^ frame[1] ^ frame[2] ^ frame[3];
    if (bl_send(bl, frame, sizeof(frame)) < 0) {
        return -1;
    }
    return bl_wait_ack(bl, BL_ACK_TIMEOUT_MS);
}

static int bl_get_id(Bootloader *bl, uint16_t *pid) {
    uint8_t response[3];
    if (bl_command(bl, BL_CMD_GET_ID) < 0 ||
        bl_receive(bl, response, sizeof(response)) < 0 ||
        bl_wait_ack(bl, BL_ACK_TIMEOUT_MS) < 0) {
        return -1;
    }
    *pid = (uint16_t)((response[1] << 8) | response[2]);
    return 0;
}

// Erases one page (sector) with Extended Erase. Over SPI the number of pages
// and the page numbers are sent in separate frames, each with its own
// checksum. Over UART they are one frame with one checksum.
static int bl_erase_page(Bootloader *bl, uint16_t page) {
    uint8_t page_high = (uint8_t)(page >> 8);
    uint8_t page_low = (uint8_t)page;
    if (bl_command(bl, BL_CMD_EXTENDED_ERASE) < 0) {
        return -1;
    }
    if (bl->interface == INTERFACE_SPI) {
        static const uint8_t count[3] = { 0x00, 0x00, 0x00 };
        uint8_t pages[3] = { page_high, page_low, (uint8_t)(page_high ^ page_low) };
        if (bl_send(bl, count, sizeof(count)) < 0 ||
            bl_wait_ack(bl, BL_ACK_TIMEOUT_MS) < 0 ||
            bl_send(bl, pages, sizeof(pages)) < 0) {
            return -1;
        }
    } else {
        uint8_t frame[5] = { 0x00, 0x00, page_high, page_low, (uint8_t)(page_high ^ page_low) };
        if (bl_send(bl, frame, sizeof(frame)) < 0) {
            return -1;
        }
    }
    if (bl_wait_ack(bl, BL_ERASE_TIMEOUT_MS) < 0) {
        return -1;
    }
    if (bl->interface == INTERFACE_SPI) {
        sleep_ms(BL_SPI_ERASE_SETTLE_MS);
    }
    return 0;
}

static int bl_mass_erase(Bootloader *bl) {
    static const uint8_t frame[3] = { 0xFF, 0xFF, 0x00 };
    if (bl_command(bl, BL_CMD_EXTENDED_ERASE) < 0 || bl_send(bl, frame, sizeof(frame)) < 0) {
        return -1;
    }
    return bl_wait_ack(bl, BL_ERASE_TIMEOUT_MS);
}

static int bl_write_memory(Bootloader *bl, uint32_t address, const uint8_t *data, size_t size) {
    uint8_t frame[1 + BL_CHUNK_SIZE + 1];
    frame[0] = (uint8_t)(size - 1);
    memcpy(frame + 1, data, size);
    uint8_t checksum = frame[0];
    for (size_t index = 0; index < size; ++index) {
        checksum ^= data[index];
    }
    frame[1 + size] = checksum;

    if (bl_command(bl, BL_CMD_WRITE_MEMORY) < 0 ||
        bl_send_address(bl, address) < 0 ||
        bl_send(bl, frame, size + 2) < 0 ||
        bl_wait_ack(bl, BL_ACK_TIMEOUT_MS) < 0) {
        return -1;
    }
    if (bl->interface == INTERFACE_SPI) {
        sleep_ms(BL_SPI_WRITE_SETTLE_MS);
    }
    return 0;
}

static int bl_read_memory(Bootloader *bl, uint32_t address, uint8_t *data, size_t size) {
    uint8_t count[2] = { (uint8_t)(size - 1), (uint8_t)((size - 1) ^ 0xFFU) };
    if (bl_command(bl, BL_CMD_READ_MEMORY) < 0 ||
        bl_send_address(bl, address) < 0 ||
        bl_send(bl, count, sizeof(count)) < 0 ||
        bl_wait_ack(bl, BL_ACK_TIMEOUT_MS) < 0) {
        return -1;
    }
    return bl_receive(bl, data, size);
}

// After ACK of the address the bootloader jumps to the application.
static int bl_go(Bootloader *bl, uint32_t address) {
    if (bl_command(bl, BL_CMD_GO) < 0) {
        return -1;
    }
    return bl_send_address(bl, address);
}

static void bl_report_error(Bootloader *bl, const char *operation) {
    fprintf(stderr, "Bootloader: %s failed: %s (last received byte 0x%02X)\n",
            operation, errno == EPROTO ? "NACK" : strerror(errno), bl->last_rx);
}

typedef struct {
    uint16_t pid;
    const char *name;
    // erase page (sector) size, 0 if sectors are not uniform
    uint32_t page_size;
} Device;

static const Device *find_device(uint16_t pid) {
    static const Device DEVICES[] = {
        { 0x413, "STM32F405/407/415/417", 0 },
        { 0x419, "STM32F42x/43x", 0 },
        { 0x423, "STM32F401xB/C", 0 },
        { 0x431, "STM32F411", 0 },
        { 0x433, "STM32F401xD/E", 0 },
        { 0x441, "STM32F412", 0 },
        { 0x456, "STM32G05x/06x", 2048 },
        { 0x460, "STM32G07x/08x", 2048 },
        { 0x466, "STM32G03x/04x", 2048 },
        { 0x467, "STM32G0Bx/0Cx", 2048 },
        { 0x468, "STM32G431/441", 2048 },
        { 0x469, "STM32G47x/48x", 2048 },
        { 0x479, "STM32G491/4A1", 2048 },
        { 0x435, "STM32L43x/44x", 2048 },
        { 0x462, "STM32L45x/46x", 2048 },
        { 0x415, "STM32L47x/48x", 2048 },
        { 0x450, "STM32H74x/75x", 131072 },
        { 0x483, "STM32H72x/73x", 131072 },
        { 0x474, "STM32H503", 8192 },
        { 0x484, "STM32H562/563/573", 8192 },
    };

    for (size_t index = 0; index < sizeof(DEVICES) / sizeof(DEVICES[0]); ++index) {
        if (DEVICES[index].pid == pid) {
            return &DEVICES[index];
        }
    }
    return NULL;
}

static const char *device_name(uint16_t pid) {
    const Device *device = find_device(pid);
    return device ? device->name : "unknown";
}

// Sync is confirmed with Get ID: NACK to the sync byte is accepted (already
// synchronized bootloader), but bootloader in an unknown state (e.g. after
// stray SPI clocks) can NACK too, then Get ID fails and sync is repeated.
static int bl_connect(Bootloader *bl) {
    for (unsigned attempt = 1; attempt <= BL_CONNECT_RETRIES; ++attempt) {
        if (bl_sync(bl) < 0) {
            bl_report_error(bl, "synchronization");
        } else if (bl_get_id(bl, &bl->pid) < 0) {
            bl_report_error(bl, "Get ID");
        } else {
            printf("Bootloader connected, product ID 0x%03X (%s)\n", bl->pid, device_name(bl->pid));
            return 0;
        }
        if (g_interrupted) {
            return -1;
        }
        if (attempt < BL_CONNECT_RETRIES) {
            printf("Retrying connection (%u/%u)...\n", attempt + 1, BL_CONNECT_RETRIES);
        }
    }
    return -1;
}

////////////////////////////////////////////////////////////////////////////////
// Firmware image loading

static uint8_t *read_file(const char *path, size_t *size) {
    FILE *file = fopen(path, "rb");
    if (!file) {
        fprintf(stderr, "Cannot open %s: %s\n", path, strerror(errno));
        return NULL;
    }

    uint8_t *data = NULL;
    size_t capacity = 0;
    *size = 0;
    for (;;) {
        if (*size == capacity) {
            capacity = capacity ? capacity * 2 : 65536;
            uint8_t *new_data = realloc(data, capacity + 1);
            if (!new_data) {
                fprintf(stderr, "Out of memory\n");
                free(data);
                fclose(file);
                return NULL;
            }
            data = new_data;
        }
        size_t count = fread(data + *size, 1, capacity - *size, file);
        *size += count;
        if (count == 0) {
            break;
        }
    }

    if (ferror(file)) {
        fprintf(stderr, "Cannot read %s\n", path);
        free(data);
        fclose(file);
        return NULL;
    }
    fclose(file);

    data[*size] = 0;
    return data;
}

static int image_allocate(Image *image, uint32_t start, uint32_t end) {
    // flash is programmed in multiples of 16 bytes (quad word on STM32H5)
    image->start = start;
    image->length = end - start;
    image->base = start & ~15U;
    image->size = ((end - image->base) + 15U) & ~15U;
    if (image->size == 0 || image->size > MAX_IMAGE_SIZE) {
        fprintf(stderr, "Invalid firmware image size %" PRIu32 " bytes\n", image->size);
        return -1;
    }
    image->data = malloc(image->size);
    if (!image->data) {
        fprintf(stderr, "Out of memory\n");
        return -1;
    }
    memset(image->data, 0xFF, image->size);
    return 0;
}

static int load_bin(const char *path, uint32_t address, Image *image) {
    size_t size;
    uint8_t *data = read_file(path, &size);
    if (!data) {
        return -1;
    }
    if (size == 0 || size > MAX_IMAGE_SIZE || (address & 15U) != 0) {
        fprintf(stderr, "Invalid firmware file %s (size %zu, address 0x%08" PRIX32 ")\n", path, size, address);
        free(data);
        return -1;
    }
    if (image_allocate(image, address, address + (uint32_t)size) < 0) {
        free(data);
        return -1;
    }
    memcpy(image->data, data, size);
    free(data);
    return 0;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

// Parses Intel HEX. In the first pass (image == NULL) it computes the address
// range, in the second pass it fills the image.
static int parse_hex(const char *path, const char *text, Image *image, uint32_t *start, uint32_t *end) {
    uint32_t upper_address = 0;
    unsigned line_number = 0;
    const char *p = text;

    *start = UINT32_MAX;
    *end = 0;

    while (*p) {
        ++line_number;
        while (*p == ' ' || *p == '\t' || *p == '\r') {
            ++p;
        }
        if (*p == '\n') {
            ++p;
            continue;
        }
        if (*p != ':') {
            fprintf(stderr, "%s:%u: record doesn't start with ':'\n", path, line_number);
            return -1;
        }
        ++p;

        uint8_t record[5 + 255];
        size_t length = 0;
        while (hex_digit(p[0]) >= 0) {
            if (hex_digit(p[1]) < 0 || length == sizeof(record)) {
                fprintf(stderr, "%s:%u: invalid record\n", path, line_number);
                return -1;
            }
            record[length++] = (uint8_t)((hex_digit(p[0]) << 4) | hex_digit(p[1]));
            p += 2;
        }
        while (*p == ' ' || *p == '\t' || *p == '\r') {
            ++p;
        }
        if (*p != '\n' && *p != 0) {
            fprintf(stderr, "%s:%u: invalid character in record\n", path, line_number);
            return -1;
        }

        if (length < 5 || length != (size_t)record[0] + 5) {
            fprintf(stderr, "%s:%u: invalid record length\n", path, line_number);
            return -1;
        }
        uint8_t sum = 0;
        for (size_t index = 0; index < length; ++index) {
            sum = (uint8_t)(sum + record[index]);
        }
        if (sum != 0) {
            fprintf(stderr, "%s:%u: checksum error\n", path, line_number);
            return -1;
        }

        uint8_t count = record[0];
        uint16_t offset = (uint16_t)((record[1] << 8) | record[2]);
        uint8_t type = record[3];
        const uint8_t *data = record + 4;

        if (type == 0x00) {
            uint32_t address = upper_address + offset;
            if (count != 0) {
                if (image) {
                    memcpy(image->data + (address - image->base), data, count);
                } else {
                    if (address < *start) {
                        *start = address;
                    }
                    if (address + count > *end) {
                        *end = address + count;
                    }
                }
            }
        } else if (type == 0x01) {
            return 0;
        } else if (type == 0x02 && count == 2) {
            upper_address = (uint32_t)((data[0] << 8) | data[1]) << 4;
        } else if (type == 0x04 && count == 2) {
            upper_address = (uint32_t)((data[0] << 8) | data[1]) << 16;
        } else if (type == 0x03 || type == 0x05) {
            // start address, not needed
        } else {
            fprintf(stderr, "%s:%u: unsupported record type %02X\n", path, line_number, type);
            return -1;
        }
    }

    fprintf(stderr, "%s: missing end of file record\n", path);
    return -1;
}

static int load_hex(const char *path, Image *image) {
    size_t size;
    char *text = (char *)read_file(path, &size);
    if (!text) {
        return -1;
    }

    uint32_t start, end;
    int result = parse_hex(path, text, NULL, &start, &end);
    if (result == 0 && start >= end) {
        fprintf(stderr, "%s: no data\n", path);
        result = -1;
    }
    if (result == 0) {
        result = image_allocate(image, start, end);
    }
    if (result == 0) {
        result = parse_hex(path, text, image, &start, &end);
    }

    free(text);
    return result;
}

static bool has_extension(const char *path, const char *extension) {
    size_t path_length = strlen(path);
    size_t extension_length = strlen(extension);
    return path_length >= extension_length && strcasecmp(path + path_length - extension_length, extension) == 0;
}

////////////////////////////////////////////////////////////////////////////////
// Programming

static bool is_erased(const uint8_t *data, size_t size) {
    for (size_t index = 0; index < size; ++index) {
        if (data[index] != 0xFF) {
            return false;
        }
    }
    return true;
}

static void print_progress(const char *operation, uint32_t done, uint32_t total, int *last_percent) {
    int percent = total ? (int)((uint64_t)done * 100U / total) : 100;
    if (percent != *last_percent) {
        *last_percent = percent;
        printf("\r%s: %3d%% (%" PRIu32 "/%" PRIu32 " bytes)", operation, percent, done, total);
        if (done == total) {
            printf("\n");
        }
        fflush(stdout);
    }
}

static int write_image(Bootloader *bl, const Image *image) {
    int last_percent = -1;
    for (uint32_t offset = 0; offset < image->size; offset += BL_CHUNK_SIZE) {
        uint32_t size = image->size - offset;
        if (size > BL_CHUNK_SIZE) {
            size = BL_CHUNK_SIZE;
        }
        uint32_t address = image->base + offset;

        // flash is already erased
        if (!is_erased(image->data + offset, size)) {
            unsigned attempt = 1;
            while (bl_write_memory(bl, address, image->data + offset, size) < 0) {
                if (g_interrupted || attempt == BL_CHUNK_RETRIES) {
                    printf("\n");
                    fprintf(stderr, "Write at 0x%08" PRIX32 ": ", address);
                    bl_report_error(bl, "Write Memory");
                    return -1;
                }
                ++attempt;
            }
        }

        print_progress("Writing", offset + size, image->size, &last_percent);
    }
    return 0;
}

static int verify_image(Bootloader *bl, const Image *image) {
    int last_percent = -1;
    uint8_t data[BL_CHUNK_SIZE];
    for (uint32_t offset = 0; offset < image->size; offset += BL_CHUNK_SIZE) {
        uint32_t size = image->size - offset;
        if (size > BL_CHUNK_SIZE) {
            size = BL_CHUNK_SIZE;
        }
        uint32_t address = image->base + offset;

        unsigned attempt = 1;
        while (bl_read_memory(bl, address, data, size) < 0) {
            if (g_interrupted || attempt == BL_CHUNK_RETRIES) {
                printf("\n");
                fprintf(stderr, "Read at 0x%08" PRIX32 ": ", address);
                bl_report_error(bl, "Read Memory");
                return -1;
            }
            ++attempt;
        }

        for (uint32_t index = 0; index < size; ++index) {
            if (data[index] != image->data[offset + index]) {
                printf("\n");
                fprintf(stderr, "Verify failed at 0x%08" PRIX32 ": expected 0x%02X, read 0x%02X\n",
                        address + index, image->data[offset + index], data[index]);
                return -1;
            }
        }

        print_progress("Verifying", offset + size, image->size, &last_percent);
    }
    return 0;
}

// Erases only pages covered by the image, so other flash contents (e.g. a
// bootloader programmed before) are kept. If page size isn't known, whole
// flash is erased, which is allowed only for image at the flash start.
static int erase_image_pages(Bootloader *bl, const Image *image) {
    const Device *device = find_device(bl->pid);
    if (!device || device->page_size == 0) {
        if (image->base != BL_FLASH_START_ADDRESS) {
            fprintf(stderr, "Unknown page size for product ID 0x%03X, can't erase only image pages\n", bl->pid);
            return -1;
        }
        printf("Erasing whole flash...\n");
        if (bl_mass_erase(bl) < 0) {
            bl_report_error(bl, "Extended Erase");
            return -1;
        }
        return 0;
    }

    if (image->base < BL_FLASH_START_ADDRESS) {
        fprintf(stderr, "Image address 0x%08" PRIX32 " is below flash start\n", image->base);
        return -1;
    }
    uint32_t first_page = (image->base - BL_FLASH_START_ADDRESS) / device->page_size;
    uint32_t last_page = (image->base + image->size - 1U - BL_FLASH_START_ADDRESS) / device->page_size;
    if (image->base % device->page_size != 0) {
        printf("Warning: image doesn't start at page boundary, page %" PRIu32 " is erased whole\n", first_page);
    }

    int last_percent = -1;
    uint32_t page_count = last_page - first_page + 1U;
    for (uint32_t page = first_page; page <= last_page; ++page) {
        unsigned attempt = 1;
        while (bl_erase_page(bl, (uint16_t)page) < 0) {
            if (g_interrupted || attempt == BL_CHUNK_RETRIES) {
                printf("\n");
                fprintf(stderr, "Erase page %" PRIu32 ": ", page);
                bl_report_error(bl, "Extended Erase");
                return -1;
            }
            ++attempt;
        }
        print_progress("Erasing", (page - first_page + 1U) * device->page_size, page_count * device->page_size,
                       &last_percent);
    }
    return 0;
}

static int program(Bootloader *bl, const Image *image, bool verify) {
    if (bl_connect(bl) < 0) {
        return -1;
    }

    uint64_t erase_start = now_ms();
    if (erase_image_pages(bl, image) < 0) {
        return -1;
    }
    printf("Erased in %.1f s\n", (now_ms() - erase_start) / 1000.0);

    uint64_t write_start = now_ms();
    if (write_image(bl, image) < 0) {
        return -1;
    }
    printf("Written in %.1f s\n", (now_ms() - write_start) / 1000.0);

    if (verify && verify_image(bl, image) < 0) {
        return -1;
    }

    return 0;
}

////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////////
// USB DFU (STM32 DfuSe, ST AN3156)
//
// Uses Linux usbfs directly (/dev/bus/usb), the device is found in sysfs.

#define USB_SYSFS_DEVICES "/sys/bus/usb/devices"
#define DFU_VID 0x0483U
#define DFU_PID 0xDF11U
#define DFU_MAX_DEVICES 16
#define DFU_MAX_TRANSFER_SIZE 4096U

#define DFU_ENUMERATION_TIMEOUT_MS 5000U
#define DFU_CONTROL_TIMEOUT_MS 5000U
#define DFU_COMMAND_TIMEOUT_MS 5000U
#define DFU_ERASE_TIMEOUT_MS 60000U

#define DFU_REQUEST_OUT 0x21
#define DFU_REQUEST_IN 0xA1

#define DFU_DNLOAD 1
#define DFU_UPLOAD 2
#define DFU_GETSTATUS 3
#define DFU_CLRSTATUS 4
#define DFU_ABORT 6

#define DFU_STATE_IDLE 2
#define DFU_STATE_DNLOAD_SYNC 3
#define DFU_STATE_DNBUSY 4
#define DFU_STATE_ERROR 10

#define DFUSE_SET_ADDRESS 0x21
#define DFUSE_ERASE 0x41

// DfuSe data blocks start with block number 2, address is set before each
// block so block number is always 2
#define DFUSE_DATA_BLOCK 2

typedef struct {
    char name[256]; // sysfs name, e.g. 4-1.6
    unsigned busnum;
    unsigned devnum;
} UsbDevice;

typedef struct {
    int fd;
    unsigned interface;
    unsigned transfer_size;
    // alternate setting 0 name, memory layout, e.g. "@Internal Flash /0x08000000/16*08Kg"
    char layout[256];
} Dfu;

static int read_sysfs_uint(const char *device, const char *attribute, int base, unsigned *value) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s/%s", USB_SYSFS_DEVICES, device, attribute);
    FILE *file = fopen(path, "r");
    if (!file) {
        return -1;
    }
    char text[32];
    bool ok = fgets(text, sizeof(text), file) != NULL;
    fclose(file);
    if (!ok) {
        return -1;
    }

    char *end;
    errno = 0;
    unsigned long result = strtoul(text, &end, base);
    if (errno != 0 || end == text) {
        return -1;
    }
    *value = (unsigned)result;
    return 0;
}

static int find_dfu_devices(UsbDevice *devices, int max_count) {
    DIR *dir = opendir(USB_SYSFS_DEVICES);
    if (!dir) {
        return 0;
    }

    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL && count < max_count) {
        // skip interfaces (e.g. 4-1.6:1.0)
        if (entry->d_name[0] == '.' || strchr(entry->d_name, ':')) {
            continue;
        }

        UsbDevice device;
        unsigned vid, pid;
        if (read_sysfs_uint(entry->d_name, "idVendor", 16, &vid) == 0 && vid == DFU_VID &&
            read_sysfs_uint(entry->d_name, "idProduct", 16, &pid) == 0 && pid == DFU_PID &&
            read_sysfs_uint(entry->d_name, "busnum", 10, &device.busnum) == 0 &&
            read_sysfs_uint(entry->d_name, "devnum", 10, &device.devnum) == 0) {
            snprintf(device.name, sizeof(device.name), "%s", entry->d_name);
            devices[count++] = device;
        }
    }

    closedir(dir);
    return count;
}

static bool contains_usb_device(const UsbDevice *devices, int count, const UsbDevice *device) {
    for (int index = 0; index < count; ++index) {
        if (strcmp(devices[index].name, device->name) == 0 && devices[index].busnum == device->busnum &&
            devices[index].devnum == device->devnum) {
            return true;
        }
    }
    return false;
}

// Waits for DFU device which was not present before the module was reset
// (re-enumerated device gets new device number).
static int wait_for_dfu_device(const UsbDevice *before, int before_count, const char *usb_path, UsbDevice *found) {
    uint64_t deadline = now_ms() + DFU_ENUMERATION_TIMEOUT_MS;
    for (;;) {
        UsbDevice devices[DFU_MAX_DEVICES];
        int count = find_dfu_devices(devices, DFU_MAX_DEVICES);

        int matches = 0;
        for (int index = 0; index < count; ++index) {
            if (!contains_usb_device(before, before_count, &devices[index]) &&
                (!usb_path || strcmp(devices[index].name, usb_path) == 0)) {
                *found = devices[index];
                ++matches;
            }
        }

        if (matches == 1) {
            return 0;
        }
        if (matches > 1) {
            fprintf(stderr, "More than one new DFU device found, select one with --usb-path:\n");
            for (int index = 0; index < count; ++index) {
                if (!contains_usb_device(before, before_count, &devices[index])) {
                    fprintf(stderr, "  %s\n", devices[index].name);
                }
            }
            return -1;
        }

        if (g_interrupted) {
            errno = EINTR;
            return -1;
        }
        if (now_ms() > deadline) {
            fprintf(stderr, "No new DFU device (USB %04X:%04X%s%s) found in %u ms\n",
                    DFU_VID, DFU_PID, usb_path ? " at " : "", usb_path ? usb_path : "", DFU_ENUMERATION_TIMEOUT_MS);
            return -1;
        }
        sleep_ms(100);
    }
}

static int usb_control(int fd, uint8_t request_type, uint8_t request, uint16_t value, uint16_t index,
                       void *data, uint16_t length) {
    struct usbdevfs_ctrltransfer transfer = {
        .bRequestType = request_type,
        .bRequest = request,
        .wValue = value,
        .wIndex = index,
        .wLength = length,
        .timeout = DFU_CONTROL_TIMEOUT_MS,
        .data = data,
    };
    return ioctl(fd, USBDEVFS_CONTROL, &transfer);
}

static void usb_get_string(int fd, uint8_t string_index, char *text, size_t size) {
    text[0] = 0;
    if (string_index == 0) {
        return;
    }

    uint8_t buffer[255];
    int length = usb_control(fd, 0x80, 6 /* GET_DESCRIPTOR */, (uint16_t)(0x0300U | string_index), 0x0409,
                             buffer, sizeof(buffer));
    if (length > buffer[0]) {
        length = buffer[0];
    }

    // UTF-16LE to ASCII
    size_t text_length = 0;
    for (int offset = 2; offset + 1 < length && text_length + 1 < size; offset += 2) {
        text[text_length++] = buffer[offset + 1] == 0 ? (char)buffer[offset] : '?';
    }
    text[text_length] = 0;
}

// Finds DFU interface, its alternate setting 0 name and transfer size in the
// device configuration descriptors.
static int dfu_parse_descriptors(Dfu *dfu, const UsbDevice *device, uint8_t *string_index) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s/descriptors", USB_SYSFS_DEVICES, device->name);
    size_t size;
    uint8_t *data = read_file(path, &size);
    if (!data) {
        return -1;
    }

    bool found_interface = false;
    bool in_dfu_interface = false;
    for (size_t offset = 0; offset + 2 <= size;) {
        uint8_t length = data[offset];
        uint8_t type = data[offset + 1];
        if (length < 2 || offset + length > size) {
            break;
        }

        if (type == 4 /* INTERFACE */ && length >= 9) {
            // application specific class, DFU subclass
            in_dfu_interface = data[offset + 5] == 0xFE && data[offset + 6] == 0x01;
            if (in_dfu_interface && !found_interface) {
                found_interface = true;
                dfu->interface = data[offset + 2];
            }
            if (in_dfu_interface && data[offset + 2] == dfu->interface && data[offset + 3] == 0) {
                *string_index = data[offset + 8];
            }
        } else if (type == 0x21 /* DFU FUNCTIONAL */ && length >= 7 && in_dfu_interface) {
            dfu->transfer_size = (unsigned)(data[offset + 5] | (data[offset + 6] << 8));
        }

        offset += length;
    }

    free(data);

    if (!found_interface) {
        fprintf(stderr, "DFU: no DFU interface in %s\n", path);
        return -1;
    }
    if (dfu->transfer_size == 0 || dfu->transfer_size > DFU_MAX_TRANSFER_SIZE) {
        fprintf(stderr, "DFU: unsupported transfer size %u\n", dfu->transfer_size);
        return -1;
    }
    return 0;
}

static void dfu_close(Dfu *dfu) {
    if (dfu->fd >= 0) {
        unsigned interface = dfu->interface;
        ioctl(dfu->fd, USBDEVFS_RELEASEINTERFACE, &interface);
        close(dfu->fd);
        dfu->fd = -1;
    }
}

static int dfu_open(Dfu *dfu, const UsbDevice *device) {
    memset(dfu, 0, sizeof(*dfu));
    dfu->fd = -1;

    uint8_t string_index = 0;
    if (dfu_parse_descriptors(dfu, device, &string_index) < 0) {
        return -1;
    }

    char path[64];
    snprintf(path, sizeof(path), "/dev/bus/usb/%03u/%03u", device->busnum, device->devnum);
    dfu->fd = open(path, O_RDWR | O_CLOEXEC);
    if (dfu->fd < 0) {
        fprintf(stderr, "Cannot open %s: %s\n", path, strerror(errno));
        if (errno == EACCES) {
            fprintf(stderr, "Run with sudo or add udev rule for USB %04X:%04X (see README.md).\n", DFU_VID, DFU_PID);
        }
        return -1;
    }

    // detach kernel driver if there is one, error is expected if there isn't
    struct usbdevfs_ioctl disconnect = {
        .ifno = (int)dfu->interface,
        .ioctl_code = USBDEVFS_DISCONNECT,
        .data = NULL,
    };
    ioctl(dfu->fd, USBDEVFS_IOCTL, &disconnect);

    unsigned interface = dfu->interface;
    struct usbdevfs_setinterface alternate_setting = {
        .interface = dfu->interface,
        .altsetting = 0,
    };
    if (ioctl(dfu->fd, USBDEVFS_CLAIMINTERFACE, &interface) < 0 ||
        ioctl(dfu->fd, USBDEVFS_SETINTERFACE, &alternate_setting) < 0) {
        fprintf(stderr, "Cannot claim DFU interface %u: %s\n", dfu->interface, strerror(errno));
        dfu_close(dfu);
        return -1;
    }

    usb_get_string(dfu->fd, string_index, dfu->layout, sizeof(dfu->layout));
    return 0;
}

static int dfu_request_out(Dfu *dfu, uint8_t request, uint16_t value, void *data, uint16_t length) {
    int result = usb_control(dfu->fd, DFU_REQUEST_OUT, request, value, (uint16_t)dfu->interface, data, length);
    if (result >= 0 && result != length) {
        errno = EIO;
        return -1;
    }
    return result < 0 ? -1 : 0;
}

static int dfu_request_in(Dfu *dfu, uint8_t request, uint16_t value, void *data, uint16_t length) {
    int result = usb_control(dfu->fd, DFU_REQUEST_IN, request, value, (uint16_t)dfu->interface, data, length);
    if (result >= 0 && result != length) {
        errno = EIO;
        return -1;
    }
    return result < 0 ? -1 : 0;
}

static int dfu_get_status(Dfu *dfu, uint8_t *status, uint8_t *state, unsigned *poll_timeout_ms) {
    uint8_t response[6];
    if (dfu_request_in(dfu, DFU_GETSTATUS, 0, response, sizeof(response)) < 0) {
        return -1;
    }
    *status = response[0];
    *poll_timeout_ms = (unsigned)(response[1] | (response[2] << 8) | (response[3] << 16));
    *state = response[4];
    return 0;
}

// Polls status until download (command or data) is finished.
static int dfu_wait(Dfu *dfu, unsigned timeout_ms) {
    uint64_t deadline = now_ms() + timeout_ms;
    for (;;) {
        uint8_t status, state;
        unsigned poll_timeout_ms;
        if (dfu_get_status(dfu, &status, &state, &poll_timeout_ms) < 0) {
            return -1;
        }
        if (g_verbose) {
            printf("  status %u, state %u, poll %u ms\n", status, state, poll_timeout_ms);
        }

        if (status != 0) {
            fprintf(stderr, "DFU: error status 0x%02X in state %u\n", status, state);
            dfu_request_out(dfu, DFU_CLRSTATUS, 0, NULL, 0);
            errno = EPROTO;
            return -1;
        }
        if (state != DFU_STATE_DNBUSY && state != DFU_STATE_DNLOAD_SYNC) {
            return 0;
        }

        if (g_interrupted) {
            errno = EINTR;
            return -1;
        }
        if (now_ms() > deadline) {
            errno = ETIMEDOUT;
            return -1;
        }
        sleep_ms(poll_timeout_ms > 0 ? poll_timeout_ms : 1);
    }
}

static int dfu_download(Dfu *dfu, uint16_t block, const uint8_t *data, size_t size, unsigned timeout_ms) {
    if (g_verbose) {
        printf("  DNLOAD block %u:", block);
        trace_bytes("", data, size);
    }
    if (dfu_request_out(dfu, DFU_DNLOAD, block, (void *)data, (uint16_t)size) < 0) {
        return -1;
    }
    return dfu_wait(dfu, timeout_ms);
}

static int dfuse_command(Dfu *dfu, uint8_t command, uint32_t address, bool with_address, unsigned timeout_ms) {
    uint8_t frame[5] = {
        command,
        (uint8_t)address,
        (uint8_t)(address >> 8),
        (uint8_t)(address >> 16),
        (uint8_t)(address >> 24),
    };
    return dfu_download(dfu, 0, frame, with_address ? 5 : 1, timeout_ms);
}

// Brings the device to dfuIDLE state.
static int dfu_abort(Dfu *dfu) {
    return dfu_request_out(dfu, DFU_ABORT, 0, NULL, 0);
}

static int dfu_reset_state(Dfu *dfu) {
    uint8_t status, state;
    unsigned poll_timeout_ms;
    if (dfu_get_status(dfu, &status, &state, &poll_timeout_ms) < 0) {
        return -1;
    }
    if (state == DFU_STATE_ERROR && dfu_request_out(dfu, DFU_CLRSTATUS, 0, NULL, 0) < 0) {
        return -1;
    }
    if (dfu_abort(dfu) < 0 || dfu_get_status(dfu, &status, &state, &poll_timeout_ms) < 0) {
        return -1;
    }
    if (state != DFU_STATE_IDLE) {
        fprintf(stderr, "DFU: unexpected state %u (status 0x%02X)\n", state, status);
        errno = EPROTO;
        return -1;
    }
    return 0;
}

static void dfu_report_error(const char *operation, uint32_t address) {
    fprintf(stderr, "DFU: %s at 0x%08" PRIX32 " failed: %s\n", operation, address, strerror(errno));
}

// Erases sectors covered by the image, using memory layout from the
// alternate setting name, e.g. "@Internal Flash /0x08000000/16*08Kg" (16
// sectors of 8 KB, type g = readable, erasable, writable). Returns 1 if the
// layout cannot be parsed.
static int dfu_erase_sectors(Dfu *dfu, const Image *image) {
    const char *p = strchr(dfu->layout, '/');
    if (!p) {
        return 1;
    }
    char *end;
    uint32_t address = (uint32_t)strtoul(p + 1, &end, 0);
    if (end == p + 1 || *end != '/') {
        return 1;
    }
    p = end + 1;

    uint32_t start = image->base;
    uint32_t stop = image->base + image->size;
    int last_percent = -1;
    // set when the sector containing the image end was erased
    bool covered = false;

    for (;;) {
        unsigned long count = strtoul(p, &end, 10);
        if (end == p || *end != '*') {
            return 1;
        }
        p = end + 1;
        unsigned long size = strtoul(p, &end, 10);
        if (end == p) {
            return 1;
        }
        p = end;
        if (*p == 'K') {
            size *= 1024U;
            ++p;
        } else if (*p == 'M') {
            size *= 1024U * 1024U;
            ++p;
        } else if (*p == 'B' || *p == ' ') {
            ++p;
        }
        if (*p >= 'a' && *p <= 'g') {
            ++p;
        }

        for (unsigned long index = 0; index < count; ++index, address += (uint32_t)size) {
            if (address >= stop || address + size <= start) {
                continue;
            }
            if (dfuse_command(dfu, DFUSE_ERASE, address, true, DFU_ERASE_TIMEOUT_MS) < 0) {
                printf("\n");
                dfu_report_error("Erase", address);
                return -1;
            }
            uint32_t done = (address + size < stop ? address + (uint32_t)size : stop) - start;
            print_progress("Erasing", done, image->size, &last_percent);
            if (address + size >= stop) {
                covered = true;
            }
        }

        if (*p != ',') {
            break;
        }
        ++p;
    }

    if (!covered) {
        fprintf(stderr, "DFU: image 0x%08" PRIX32 "-0x%08" PRIX32 " is outside flash layout \"%s\"\n",
                start, stop, dfu->layout);
        return -1;
    }
    return 0;
}

static int dfu_erase(Dfu *dfu, const Image *image) {
    uint64_t erase_start = now_ms();
    int result = dfu_erase_sectors(dfu, image);
    if (result > 0) {
        printf("Unknown flash layout \"%s\", mass erase...\n", dfu->layout);
        result = dfuse_command(dfu, DFUSE_ERASE, 0, false, DFU_ERASE_TIMEOUT_MS);
        if (result < 0) {
            dfu_report_error("Mass erase", 0);
        }
    }
    if (result == 0) {
        printf("Erased in %.1f s\n", (now_ms() - erase_start) / 1000.0);
    }
    return result;
}

static int dfu_write_image(Dfu *dfu, const Image *image) {
    int last_percent = -1;
    for (uint32_t offset = 0; offset < image->size; offset += dfu->transfer_size) {
        uint32_t size = image->size - offset;
        if (size > dfu->transfer_size) {
            size = dfu->transfer_size;
        }
        uint32_t address = image->base + offset;

        // flash is already erased
        if (!is_erased(image->data + offset, size)) {
            if (dfuse_command(dfu, DFUSE_SET_ADDRESS, address, true, DFU_COMMAND_TIMEOUT_MS) < 0 ||
                dfu_download(dfu, DFUSE_DATA_BLOCK, image->data + offset, size, DFU_COMMAND_TIMEOUT_MS) < 0) {
                printf("\n");
                dfu_report_error("Write", address);
                return -1;
            }
        }

        print_progress("Writing", offset + size, image->size, &last_percent);
    }
    return 0;
}

static int dfu_verify_image(Dfu *dfu, const Image *image) {
    int last_percent = -1;
    uint8_t data[DFU_MAX_TRANSFER_SIZE];
    for (uint32_t offset = 0; offset < image->size; offset += dfu->transfer_size) {
        uint32_t size = image->size - offset;
        if (size > dfu->transfer_size) {
            size = dfu->transfer_size;
        }
        uint32_t address = image->base + offset;

        // upload is possible only from dfuIDLE state
        if (dfu_abort(dfu) < 0 ||
            dfuse_command(dfu, DFUSE_SET_ADDRESS, address, true, DFU_COMMAND_TIMEOUT_MS) < 0 ||
            dfu_abort(dfu) < 0 ||
            dfu_request_in(dfu, DFU_UPLOAD, DFUSE_DATA_BLOCK, data, (uint16_t)size) < 0) {
            printf("\n");
            dfu_report_error("Read", address);
            return -1;
        }

        for (uint32_t index = 0; index < size; ++index) {
            if (data[index] != image->data[offset + index]) {
                printf("\n");
                fprintf(stderr, "Verify failed at 0x%08" PRIX32 ": expected 0x%02X, read 0x%02X\n",
                        address + index, image->data[offset + index], data[index]);
                return -1;
            }
        }

        print_progress("Verifying", offset + size, image->size, &last_percent);
    }
    return 0;
}

static int dfu_program(Dfu *dfu, const Image *image, bool verify) {
    if (dfu_erase(dfu, image) < 0) {
        return -1;
    }

    uint64_t write_start = now_ms();
    if (dfu_write_image(dfu, image) < 0) {
        return -1;
    }
    printf("Written in %.1f s\n", (now_ms() - write_start) / 1000.0);

    if (verify && dfu_verify_image(dfu, image) < 0) {
        return -1;
    }

    dfu_abort(dfu);
    return 0;
}

// Resets the module into the bootloader, waits for its DFU device and then
// programs the image (or only prints device info if image is NULL).
static int dfu_session(Sysmcu *sysmcu, int slot_index, const char *usb_path, const Image *image, bool verify) {
    UsbDevice before[DFU_MAX_DEVICES];
    int before_count = find_dfu_devices(before, DFU_MAX_DEVICES);

    if (dib_enter_bootloader(sysmcu, slot_index) < 0) {
        return -1;
    }

    UsbDevice device;
    if (wait_for_dfu_device(before, before_count, usb_path, &device) < 0) {
        return -1;
    }

    Dfu dfu;
    if (dfu_open(&dfu, &device) < 0) {
        return -1;
    }
    printf("DIB%d: USB DFU device %s (bus %u, device %u), interface %u, transfer size %u\n",
           slot_index + 1, device.name, device.busnum, device.devnum, dfu.interface, dfu.transfer_size);
    printf("Memory: %s\n", dfu.layout[0] ? dfu.layout : "unknown");

    int result = dfu_reset_state(&dfu);
    if (result < 0) {
        fprintf(stderr, "DFU: cannot reset state: %s\n", strerror(errno));
    } else if (image) {
        result = dfu_program(&dfu, image, verify);
    }

    dfu_close(&dfu);
    return result;
}

////////////////////////////////////////////////////////////////////////////////
// SYSMCU programming through the STM32 system bootloader
//
// SYSMCU_CS is driven low only during each bootloader SPI transfer, like the
// BB3+ H7 implementation does.
//
// Used only for the first installation: with empty flash SYSMCU already runs
// its system bootloader, so by default it isn't reset. With --reset it is
// reset into the system bootloader after SPI is opened (UART_TX/DOUT1,
// DIB_OE_SYNC, DIB1_CSA and SYSMCU_CS low, < 1 ms pulse on DIB_OE_SYNC, 200 ms
// pulse on UART_TX/DOUT1), so the bootloader starts in a known state even if
// SPI3 clocks were seen before (SYSMCU or DIB4 traffic). It is programmed
// with the SPI bootloader protocol over /dev/spidev3.1 (SPI3 shared with
// DIB4) while DIB1_CSA is held low. At the end the application is started
// with the bootloader Go command and DIB1_CSA and SYSMCU_CS are set high.
//
// DIB1_CSA and SYSMCU_CS are SPI chip selects owned by the kernel, so they
// can't be requested through the GPIO character device. They are driven
// directly through RP1 registers (/dev/gpiomem0, like pinctrl does) and
// restored to their previous state at the end.

#define SYSMCU_BL_SPI_DEVICE "/dev/spidev3.1"

#define CM5_UART_TX_DOUT1_GPIO 3U
#define CM5_DIB1_CSA_GPIO 12U
#define CM5_SYSMCU_CS_GPIO 26U
#define CM5_DIB_OE_SYNC_GPIO 27U

// --reset: reset SYSMCU into its system bootloader
#define SYSMCU_SYNC_PULSE_US 500U
#define SYSMCU_RESET_PULSE_MS 200U
#define SYSMCU_BOOTLOADER_STARTUP_MS 50U

// RP1 GPIO bank 0 registers in /dev/gpiomem0
#define GPIOMEM_DEVICE "/dev/gpiomem0"
#define GPIOMEM_SIZE 0x30000U
#define RP1_IO_BANK0_CTRL(gpio) ((gpio) * 8U + 4U)
#define RP1_SYS_RIO0_OUT 0x10000U
#define RP1_SYS_RIO0_OE 0x10004U
#define RP1_SET_OFFSET 0x2000U
#define RP1_CLR_OFFSET 0x3000U
#define RP1_CTRL_FUNCSEL_MASK 0x1FU
#define RP1_FUNCSEL_SYS_RIO 5U

typedef struct {
    int fd;
    volatile uint32_t *registers;
} Rp1Gpio;

typedef struct {
    unsigned gpio;
    uint32_t ctrl;
    bool oe;
    bool out;
} PinState;

static uint32_t rp1_read(Rp1Gpio *gpio, uint32_t offset) {
    return gpio->registers[offset / 4U];
}

static void rp1_write(Rp1Gpio *gpio, uint32_t offset, uint32_t value) {
    gpio->registers[offset / 4U] = value;
}

static int rp1_gpio_open(Rp1Gpio *gpio) {
    gpio->fd = open(GPIOMEM_DEVICE, O_RDWR | O_SYNC | O_CLOEXEC);
    if (gpio->fd < 0) {
        fprintf(stderr, "Cannot open %s: %s\n", GPIOMEM_DEVICE, strerror(errno));
        return -1;
    }
    void *registers = mmap(NULL, GPIOMEM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, gpio->fd, 0);
    if (registers == MAP_FAILED) {
        fprintf(stderr, "Cannot map %s: %s\n", GPIOMEM_DEVICE, strerror(errno));
        close(gpio->fd);
        return -1;
    }
    gpio->registers = registers;
    return 0;
}

static void rp1_gpio_close(Rp1Gpio *gpio) {
    munmap((void *)gpio->registers, GPIOMEM_SIZE);
    close(gpio->fd);
}

static void rp1_gpio_write(Rp1Gpio *gpio, unsigned pin, bool value) {
    rp1_write(gpio, RP1_SYS_RIO0_OUT + (value ? RP1_SET_OFFSET : RP1_CLR_OFFSET), 1U << pin);
}

// Makes pin a GPIO output (SYS_RIO function) with the given level.
static void rp1_gpio_output(Rp1Gpio *gpio, unsigned pin, bool value) {
    rp1_gpio_write(gpio, pin, value);
    rp1_write(gpio, RP1_SYS_RIO0_OE + RP1_SET_OFFSET, 1U << pin);
    uint32_t ctrl = rp1_read(gpio, RP1_IO_BANK0_CTRL(pin));
    rp1_write(gpio, RP1_IO_BANK0_CTRL(pin), (ctrl & ~RP1_CTRL_FUNCSEL_MASK) | RP1_FUNCSEL_SYS_RIO);
}

static PinState rp1_gpio_save(Rp1Gpio *gpio, unsigned pin) {
    PinState state = {
        .gpio = pin,
        .ctrl = rp1_read(gpio, RP1_IO_BANK0_CTRL(pin)),
        .oe = (rp1_read(gpio, RP1_SYS_RIO0_OE) >> pin) & 1U,
        .out = (rp1_read(gpio, RP1_SYS_RIO0_OUT) >> pin) & 1U,
    };
    return state;
}

static void rp1_gpio_restore(Rp1Gpio *gpio, const PinState *state) {
    rp1_gpio_write(gpio, state->gpio, state->out);
    rp1_write(gpio, RP1_SYS_RIO0_OE + (state->oe ? RP1_SET_OFFSET : RP1_CLR_OFFSET), 1U << state->gpio);
    rp1_write(gpio, RP1_IO_BANK0_CTRL(state->gpio), state->ctrl);
}

static void sysmcu_reset_into_bootloader(Rp1Gpio *gpio) {
    printf("Resetting SYSMCU into bootloader...\n");

    rp1_gpio_output(gpio, CM5_UART_TX_DOUT1_GPIO, false);
    rp1_gpio_output(gpio, CM5_DIB_OE_SYNC_GPIO, false);

    rp1_gpio_write(gpio, CM5_DIB_OE_SYNC_GPIO, true);
    sleep_us(SYSMCU_SYNC_PULSE_US);
    rp1_gpio_write(gpio, CM5_DIB_OE_SYNC_GPIO, false);

    rp1_gpio_write(gpio, CM5_UART_TX_DOUT1_GPIO, true);
    sleep_ms(SYSMCU_RESET_PULSE_MS);
    rp1_gpio_write(gpio, CM5_UART_TX_DOUT1_GPIO, false);

    sleep_ms(SYSMCU_BOOTLOADER_STARTUP_MS);
}

static void sysmcu_select(void *context, bool selected) {
    rp1_gpio_write((Rp1Gpio *)context, CM5_SYSMCU_CS_GPIO, !selected);
}

// Diagnostic for -v info: checks that bootloader replies are real (not a
// replay of old bytes): Get ID must return the product ID again and a command
// with a wrong checksum must be NACKed.
static void bl_self_test(Bootloader *bl) {
    printf("Self test: Get ID again\n");
    uint16_t pid;
    if (bl_get_id(bl, &pid) < 0) {
        bl_report_error(bl, "Get ID");
    } else {
        printf("Self test: product ID 0x%03X%s\n", pid, pid == bl->pid ? " (OK)" : " (MISMATCH)");
    }

    printf("Self test: Get ID with wrong checksum, NACK expected\n");
    uint8_t frame[3] = { BL_SPI_SOF, BL_CMD_GET_ID, BL_CMD_GET_ID };
    if (bl_send(bl, frame, sizeof(frame)) == 0) {
        int result = bl_wait_ack(bl, BL_ACK_TIMEOUT_MS);
        if (result == 0) {
            printf("Self test: ACK received, bootloader replies are NOT real\n");
        } else if (errno == EPROTO) {
            printf("Self test: NACK received (OK)\n");
        } else {
            printf("Self test: %s\n", strerror(errno));
        }
    }

    printf("Self test: Get ID after NACK\n");
    if (bl_get_id(bl, &pid) < 0) {
        bl_report_error(bl, "Get ID");
    } else {
        printf("Self test: product ID 0x%03X%s\n", pid, pid == bl->pid ? " (OK)" : " (MISMATCH)");
    }
}

static int sysmcu_bootloader_session(const char *spi_device, uint32_t speed_hz, const Image *image, bool verify,
                                     bool reset, bool start_application) {
    Rp1Gpio gpio;
    if (rp1_gpio_open(&gpio) < 0) {
        return -1;
    }

    static const unsigned PINS[] = {
        CM5_UART_TX_DOUT1_GPIO,
        CM5_DIB_OE_SYNC_GPIO,
        CM5_DIB1_CSA_GPIO,
        CM5_SYSMCU_CS_GPIO,
    };
    PinState saved[sizeof(PINS) / sizeof(PINS[0])];
    for (size_t index = 0; index < sizeof(PINS) / sizeof(PINS[0]); ++index) {
        saved[index] = rp1_gpio_save(&gpio, PINS[index]);
    }

    Bootloader bl = {
        .interface = INTERFACE_SPI,
        .spi_fd = open_spi(spi_device, speed_hz),
        .spi_speed_hz = speed_hz,
        .uart = { .fd = -1 },
    };
    int result = bl.spi_fd < 0 ? -1 : 0;

    if (result == 0) {
        printf("SYSMCU: SPI %s at %.3f MHz\n", spi_device, speed_hz / 1000000.0);

        rp1_gpio_output(&gpio, CM5_DIB1_CSA_GPIO, false);
        rp1_gpio_output(&gpio, CM5_SYSMCU_CS_GPIO, false);

        if (reset) {
            sysmcu_reset_into_bootloader(&gpio);
        }

        // SYSMCU_CS is low only during each transfer from now on
        rp1_gpio_write(&gpio, CM5_SYSMCU_CS_GPIO, true);
        bl.spi_select = sysmcu_select;
        bl.spi_select_context = &gpio;

        result = image ? program(&bl, image, verify) : bl_connect(&bl);
        if (result == 0 && !image && g_verbose) {
            bl_self_test(&bl);
        }

        // don't start partially written firmware
        if (result == 0 && !start_application) {
            printf("SYSMCU is left in bootloader.\n");
        } else if (result == 0) {
            printf("Starting application...\n");
            if (bl_go(&bl, BL_FLASH_START_ADDRESS) < 0) {
                bl_report_error(&bl, "Go");
                result = -1;
            }
        }

        close(bl.spi_fd);
    }

    rp1_gpio_write(&gpio, CM5_DIB1_CSA_GPIO, true);
    rp1_gpio_write(&gpio, CM5_SYSMCU_CS_GPIO, true);
    for (size_t index = 0; index < sizeof(PINS) / sizeof(PINS[0]); ++index) {
        rp1_gpio_restore(&gpio, &saved[index]);
    }

    rp1_gpio_close(&gpio);

    if (g_interrupted) {
        fprintf(stderr, "Interrupted\n");
        result = -1;
    }
    return result;
}

////////////////////////////////////////////////////////////////////////////////
// SYSMCU firmware update through the running SYSMCU firmware
//
// Uses firmware update frames (SYSMCU_FW_TAG) over the normal SYSMCU SPI
// link, see SYSMCU_Bootloader.md and sysmcu_protocol.h. The reply to frame N
// arrives in frame N+1, so each command is followed by STATUS frame which
// clocks out its reply (stop-and-wait).

#define SYSMCU_FW_TAG 0xA2EF1781U
#define SYSMCU_FW_REPLY_TAG 0xA2EF1782U

#define SYSMCU_FW_CMD_STATUS 0U
#define SYSMCU_FW_CMD_BEGIN 1U
#define SYSMCU_FW_CMD_DATA 2U
#define SYSMCU_FW_CMD_END 3U
#define SYSMCU_FW_CMD_APPLY 4U

#define SYSMCU_FW_STATUS_OK 0U

#define SYSMCU_FW_PAYLOAD_SIZE 512U
#define SYSMCU_FW_APP_MAX_SIZE 30720U
#define SYSMCU_FW_COMMAND_RETRIES 5U

// After APPLY SYSMCU resets in 100 ms, the bootloader installs the image in
// about 1 s and then the application starts (more than 3 s). Frames are not
// sent before the reset, so the old firmware can't answer.
#define SYSMCU_FW_RESET_DELAY_MS 500U
#define SYSMCU_FW_RESTART_TIMEOUT_MS 10000U

typedef struct {
    uint32_t tag;
    uint32_t cmd;
    uint32_t offset;
    uint32_t param;
    uint8_t data[SYSMCU_FW_PAYLOAD_SIZE];
} SysmcuFwData;

typedef struct {
    uint32_t tag;
    uint32_t cmd;
    uint32_t offset;
    uint32_t status;
} SysmcuFwReply;

_Static_assert(sizeof(SysmcuFwData) == SYSMCU_FRAME_SIZE, "SYSMCU firmware packet layout changed");

static const char *sysmcu_fw_command_name(uint32_t cmd) {
    static const char *const NAMES[] = { "STATUS", "BEGIN", "DATA", "END", "APPLY" };
    return cmd < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[cmd] : "?";
}

static const char *sysmcu_fw_status_name(uint32_t status) {
    static const char *const NAMES[] = { "OK", "ERR_CMD", "ERR_STATE", "ERR_PARAM", "ERR_FLASH", "ERR_CRC" };
    return status < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[status] : "unknown";
}

// zlib CRC32
static uint32_t crc32_zlib(const uint8_t *data, size_t size) {
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t index = 0; index < size; ++index) {
        crc ^= data[index];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc & 1U) != 0U ? (crc >> 1) ^ 0xEDB88320U : crc >> 1;
        }
    }
    return ~crc;
}

static int sysmcu_fw_transfer(Sysmcu *sysmcu, uint32_t cmd, uint32_t offset, uint32_t param,
                              const uint8_t *data, uint32_t length, SysmcuFwReply *reply) {
    SysmcuFwData frame;
    memset(&frame, 0, sizeof(frame));
    frame.tag = SYSMCU_FW_TAG;
    frame.cmd = cmd;
    frame.offset = offset;
    frame.param = param;
    if (data) {
        memcpy(frame.data, data, length);
    }

    uint8_t rx_frame[SYSMCU_FRAME_SIZE];
    if (sysmcu_transfer(sysmcu, &frame, rx_frame) < 0) {
        return -1;
    }
    memcpy(reply, rx_frame, sizeof(*reply));
    return 0;
}

// Sends command and waits for its reply. Returns SYSMCU_FW_STATUS_* or -1 on
// error.
static int sysmcu_fw_command(Sysmcu *sysmcu, uint32_t cmd, uint32_t offset, uint32_t param,
                             const uint8_t *data, uint32_t length) {
    for (unsigned attempt = 1; attempt <= SYSMCU_FW_COMMAND_RETRIES; ++attempt) {
        if (g_interrupted) {
            errno = EINTR;
            return -1;
        }

        if (g_verbose) {
            printf("  %s offset %" PRIu32 " param %" PRIu32 " (attempt %u)\n",
                   sysmcu_fw_command_name(cmd), offset, param, attempt);
        }

        // received frame is the reply to the previous frame, ignore it
        SysmcuFwReply reply;
        if (sysmcu_fw_transfer(sysmcu, cmd, offset, param, data, length, &reply) < 0 && errno == EINTR) {
            return -1;
        }

        if (sysmcu_fw_transfer(sysmcu, SYSMCU_FW_CMD_STATUS, 0, 0, NULL, 0, &reply) < 0) {
            if (errno == EINTR) {
                return -1;
            }
            if (g_verbose) {
                printf("  STATUS transfer failed: %s\n", strerror(errno));
            }
            continue;
        }

        if (reply.tag == SYSMCU_FW_REPLY_TAG && reply.cmd == cmd && reply.offset == offset) {
            if (g_verbose) {
                printf("  reply %s\n", sysmcu_fw_status_name(reply.status));
            }
            return (int)reply.status;
        }

        // command frame was lost, resend it
        if (g_verbose) {
            printf("  no reply (tag 0x%08" PRIX32 ", cmd %" PRIu32 ", offset %" PRIu32 ")\n",
                   reply.tag, reply.cmd, reply.offset);
        }
    }

    errno = ETIMEDOUT;
    return -1;
}

static int sysmcu_fw_command_ok(Sysmcu *sysmcu, uint32_t cmd, uint32_t offset, uint32_t param,
                                const uint8_t *data, uint32_t length) {
    int status = sysmcu_fw_command(sysmcu, cmd, offset, param, data, length);
    if (status == (int)SYSMCU_FW_STATUS_OK) {
        return 0;
    }
    printf("\n");
    if (status < 0) {
        fprintf(stderr, "SYSMCU: %s at offset %" PRIu32 " failed: %s\n",
                sysmcu_fw_command_name(cmd), offset, strerror(errno));
    } else {
        fprintf(stderr, "SYSMCU: %s at offset %" PRIu32 " failed with status %d (%s)\n",
                sysmcu_fw_command_name(cmd), offset, status, sysmcu_fw_status_name((uint32_t)status));
    }
    return -1;
}

// Waits for the new firmware to send regular frames. Frames sent meanwhile
// have tag 0, so the slave ignores them.
static int sysmcu_fw_wait_restart(Sysmcu *sysmcu) {
    sleep_ms(SYSMCU_FW_RESET_DELAY_MS);

    uint64_t start = now_ms();
    uint64_t deadline = start + SYSMCU_FW_RESTART_TIMEOUT_MS;
    while (now_ms() < deadline) {
        if (g_interrupted) {
            errno = EINTR;
            return -1;
        }

        uint8_t tx_frame[SYSMCU_FRAME_SIZE] = {0};
        SysmcuData rx_data;
        if (sysmcu_transfer(sysmcu, tx_frame, &rx_data) == 0 && rx_data.tag == SYSMCU_TAG) {
            printf("SYSMCU restarted in %.1f s\n", (SYSMCU_FW_RESET_DELAY_MS + now_ms() - start) / 1000.0);
            return 0;
        }
        sleep_ms(10);
    }

    errno = ETIMEDOUT;
    return -1;
}

static int sysmcu_fw_update(Sysmcu *sysmcu, const uint8_t *image, uint32_t size) {
    if (size == 0 || size > SYSMCU_FW_APP_MAX_SIZE) {
        fprintf(stderr, "Invalid SYSMCU firmware size %" PRIu32 " bytes (max %u)\n", size, SYSMCU_FW_APP_MAX_SIZE);
        return -1;
    }

    uint32_t crc = crc32_zlib(image, size);
    printf("SYSMCU firmware: %" PRIu32 " bytes, CRC32 0x%08" PRIX32 "\n", size, crc);

    uint64_t start = now_ms();
    if (sysmcu_fw_command_ok(sysmcu, SYSMCU_FW_CMD_BEGIN, 0, size, NULL, 0) < 0) {
        return -1;
    }

    int last_percent = -1;
    for (uint32_t offset = 0; offset < size; offset += SYSMCU_FW_PAYLOAD_SIZE) {
        uint32_t length = size - offset;
        if (length > SYSMCU_FW_PAYLOAD_SIZE) {
            length = SYSMCU_FW_PAYLOAD_SIZE;
        }
        if (sysmcu_fw_command_ok(sysmcu, SYSMCU_FW_CMD_DATA, offset, length, image + offset, length) < 0) {
            return -1;
        }
        print_progress("Uploading", offset + length, size, &last_percent);
    }

    if (sysmcu_fw_command_ok(sysmcu, SYSMCU_FW_CMD_END, 0, crc, NULL, 0) < 0) {
        return -1;
    }
    printf("Uploaded in %.1f s\n", (now_ms() - start) / 1000.0);

    printf("Applying...\n");
    if (sysmcu_fw_command_ok(sysmcu, SYSMCU_FW_CMD_APPLY, 0, 0, NULL, 0) < 0) {
        return -1;
    }

    printf("Waiting for SYSMCU to restart...\n");
    if (sysmcu_fw_wait_restart(sysmcu) < 0) {
        fprintf(stderr, "SYSMCU: no regular frames after update: %s\n", strerror(errno));
        return -1;
    }
    return 0;
}

////////////////////////////////////////////////////////////////////////////////

static void print_usage(const char *program_name) {
    fprintf(stderr,
            "Usage: %s [OPTIONS] TARGET COMMAND [FILE]\n"
            "\n"
            "TARGET is DIB slot number 1-%d or sysmcu. For sysmcu, program and info use\n"
            "the system bootloader which runs when SYSMCU flash is empty (SPI %s),\n"
            "update uses the running SYSMCU firmware.\n"
            "\n"
            "Commands:\n"
            "  program FILE   enter bootloader, erase, write and verify FILE (.hex or .bin),\n"
            "                 then start application\n"
            "  info           enter bootloader, print device ID, then start application\n"
            "  bootloader     enter bootloader and leave module in it\n"
            "  reset          reset module into application (with -i uart also release\n"
            "                 other modules from reset)\n"
            "  update FILE    sysmcu only: upload application FILE (.bin or .hex) through\n"
            "                 the running SYSMCU firmware (SYSMCU SPI link)\n"
            "\n"
            "Options:\n"
            "  -i, --interface IF     bootloader interface: spi, uart or usb (default spi)\n"
            "  -a, --address ADDR     load address for .bin file (default 0x%08X)\n"
            "  -s, --speed HZ         DIB SPI clock in bootloader mode (default %u, max %u)\n"
            "  -b, --baud BAUD        UART baud rate (default %u, max %u)\n"
            "  -d, --spi-device PATH  bootloader SPI device (default depends on target)\n"
            "  -u, --usb-path PATH    USB DFU device sysfs name, e.g. 4-1.6 (default: the\n"
            "                         one which appears after reset)\n"
            "  -n, --no-verify        skip verification after write\n"
            "  -v, --verbose          trace bootloader bytes\n"
            "      --no-start         sysmcu program/info: leave SYSMCU in bootloader (to\n"
            "                         program another image after this one)\n"
            "      --reset            sysmcu program/info: reset SYSMCU first (UART_TX/DOUT1\n"
            "                         and DIB_OE_SYNC pulses), starts the ROM bootloader\n"
            "                         only while SYSMCU flash is empty\n"
            "      --sysmcu-spi PATH  SYSMCU SPI device (default %s)\n"
            "      --gpio-chip PATH   GPIO chip (default %s)\n"
            "      --sysmcu-irq N     SYSMCU IRQ GPIO line offset (default %u)\n"
            "  -h, --help             show this help\n",
            program_name, NUM_DIB_SLOTS, SYSMCU_BL_SPI_DEVICE, BL_FLASH_START_ADDRESS, DEFAULT_BL_SPI_SPEED_HZ, BL_MAX_SPI_SPEED_HZ,
            DEFAULT_UART_BAUD, MAX_UART_BAUD,
            DEFAULT_SYSMCU_SPI_DEVICE, DEFAULT_GPIO_CHIP, DEFAULT_SYSMCU_IRQ_OFFSET);
}

static int parse_uint32(const char *text, uint32_t *value) {
    char *end;
    errno = 0;
    unsigned long result = strtoul(text, &end, 0);
    if (errno != 0 || *text == '\0' || *end != '\0' || result > UINT32_MAX) {
        return -1;
    }
    *value = (uint32_t)result;
    return 0;
}

enum {
    OPTION_SYSMCU_SPI = 256,
    OPTION_GPIO_CHIP,
    OPTION_SYSMCU_IRQ,
    OPTION_NO_START,
    OPTION_RESET
};

int main(int argc, char **argv) {
    uint32_t bin_address = BL_FLASH_START_ADDRESS;
    Interface interface = INTERFACE_SPI;
    uint32_t speed_hz = DEFAULT_BL_SPI_SPEED_HZ;
    uint32_t baud = DEFAULT_UART_BAUD;
    const char *dib_spi_device = NULL;
    const char *usb_path = NULL;
    bool verify = true;
    bool start_application = true;
    bool sysmcu_reset = false;
    const char *sysmcu_spi_device = DEFAULT_SYSMCU_SPI_DEVICE;
    const char *gpio_chip = DEFAULT_GPIO_CHIP;
    uint32_t sysmcu_irq_offset = DEFAULT_SYSMCU_IRQ_OFFSET;

    static const struct option LONG_OPTIONS[] = {
        { "address", required_argument, NULL, 'a' },
        { "interface", required_argument, NULL, 'i' },
        { "speed", required_argument, NULL, 's' },
        { "baud", required_argument, NULL, 'b' },
        { "spi-device", required_argument, NULL, 'd' },
        { "usb-path", required_argument, NULL, 'u' },
        { "no-verify", no_argument, NULL, 'n' },
        { "verbose", no_argument, NULL, 'v' },
        { "no-start", no_argument, NULL, OPTION_NO_START },
        { "reset", no_argument, NULL, OPTION_RESET },
        { "sysmcu-spi", required_argument, NULL, OPTION_SYSMCU_SPI },
        { "gpio-chip", required_argument, NULL, OPTION_GPIO_CHIP },
        { "sysmcu-irq", required_argument, NULL, OPTION_SYSMCU_IRQ },
        { "help", no_argument, NULL, 'h' },
        { NULL, 0, NULL, 0 },
    };

    int option;
    while ((option = getopt_long(argc, argv, "a:i:s:b:d:u:nvh", LONG_OPTIONS, NULL)) != -1) {
        switch (option) {
        case 'a':
            if (parse_uint32(optarg, &bin_address) < 0) {
                fprintf(stderr, "Invalid address: %s\n", optarg);
                return EXIT_FAILURE;
            }
            break;
        case 'i':
            if (strcmp(optarg, "spi") == 0) {
                interface = INTERFACE_SPI;
            } else if (strcmp(optarg, "uart") == 0) {
                interface = INTERFACE_UART;
            } else if (strcmp(optarg, "usb") == 0) {
                interface = INTERFACE_USB;
            } else {
                fprintf(stderr, "Invalid interface (expected spi, uart or usb): %s\n", optarg);
                return EXIT_FAILURE;
            }
            break;
        case 'b':
            if (parse_uint32(optarg, &baud) < 0 || baud < 1200 || baud > MAX_UART_BAUD) {
                fprintf(stderr, "Invalid baud rate: %s\n", optarg);
                return EXIT_FAILURE;
            }
            break;
        case 's':
            if (parse_uint32(optarg, &speed_hz) < 0 || speed_hz == 0 || speed_hz > BL_MAX_SPI_SPEED_HZ) {
                fprintf(stderr, "Invalid SPI speed: %s\n", optarg);
                return EXIT_FAILURE;
            }
            break;
        case 'd':
            dib_spi_device = optarg;
            break;
        case 'u':
            usb_path = optarg;
            break;
        case 'n':
            verify = false;
            break;
        case 'v':
            g_verbose = true;
            break;
        case OPTION_NO_START:
            start_application = false;
            break;
        case OPTION_RESET:
            sysmcu_reset = true;
            break;
        case OPTION_SYSMCU_SPI:
            sysmcu_spi_device = optarg;
            break;
        case OPTION_GPIO_CHIP:
            gpio_chip = optarg;
            break;
        case OPTION_SYSMCU_IRQ:
            if (parse_uint32(optarg, &sysmcu_irq_offset) < 0) {
                fprintf(stderr, "Invalid IRQ offset: %s\n", optarg);
                return EXIT_FAILURE;
            }
            break;
        case 'h':
            print_usage(argv[0]);
            return EXIT_SUCCESS;
        default:
            print_usage(argv[0]);
            return EXIT_FAILURE;
        }
    }

    int positional_count = argc - optind;
    if (positional_count < 2) {
        print_usage(argv[0]);
        return EXIT_FAILURE;
    }

    const char *command = argv[optind + 1];

    bool is_sysmcu = strcmp(argv[optind], "sysmcu") == 0;
    bool is_update = strcmp(command, "update") == 0;
    int slot_index = -1;
    if (is_sysmcu) {
        if (!is_update && (interface != INTERFACE_SPI || strcmp(command, "reset") == 0 ||
                           strcmp(command, "bootloader") == 0)) {
            fprintf(stderr, "SYSMCU supports only SPI interface and program, info and update commands\n");
            return EXIT_FAILURE;
        }
        if (!dib_spi_device) {
            dib_spi_device = SYSMCU_BL_SPI_DEVICE;
        }
    } else {
        if (is_update) {
            fprintf(stderr, "update command is supported only for sysmcu target\n");
            return EXIT_FAILURE;
        }
        uint32_t slot_number;
        if (parse_uint32(argv[optind], &slot_number) < 0 || slot_number < 1 || slot_number > NUM_DIB_SLOTS) {
            fprintf(stderr, "Invalid target: %s\n", argv[optind]);
            return EXIT_FAILURE;
        }
        slot_index = (int)slot_number - 1;
        if (!dib_spi_device) {
            dib_spi_device = DIB_SPI_DEVICES[slot_index];
        }
    }

    bool is_program = strcmp(command, "program") == 0;
    if (is_program || is_update ? positional_count != 3 :
        positional_count != 2 || (strcmp(command, "info") != 0 &&
                                  strcmp(command, "bootloader") != 0 &&
                                  strcmp(command, "reset") != 0)) {
        print_usage(argv[0]);
        return EXIT_FAILURE;
    }

    Image image = {0};
    if (is_program || is_update) {
        const char *path = argv[optind + 2];
        int result;
        if (has_extension(path, ".hex")) {
            result = load_hex(path, &image);
        } else if (has_extension(path, ".bin")) {
            result = load_bin(path, bin_address, &image);
        } else {
            fprintf(stderr, "Unknown firmware file type (expected .hex or .bin): %s\n", path);
            result = -1;
        }
        if (result < 0) {
            return EXIT_FAILURE;
        }
        if (is_program) {
            printf("Firmware %s: %" PRIu32 " bytes at 0x%08" PRIX32 "\n", path, image.size, image.base);
        }
    }

    struct sigaction action = {0};
    action.sa_handler = handle_signal;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);

    if (is_update) {
        Sysmcu sysmcu;
        int result = sysmcu_open(&sysmcu, sysmcu_spi_device, gpio_chip, sysmcu_irq_offset);
        if (result == 0) {
            // exact file contents, without padding
            result = sysmcu_fw_update(&sysmcu, image.data + (image.start - image.base), image.length);
            sysmcu_close(&sysmcu);
        }
        free(image.data);
        if (result == 0) {
            printf("Done.\n");
            return EXIT_SUCCESS;
        }
        return EXIT_FAILURE;
    }

    if (is_sysmcu) {
        int result = sysmcu_bootloader_session(dib_spi_device, speed_hz, is_program ? &image : NULL, verify,
                                               sysmcu_reset, start_application);
        free(image.data);
        if (result == 0) {
            printf("Done.\n");
            return EXIT_SUCCESS;
        }
        return EXIT_FAILURE;
    }

    Sysmcu sysmcu;
    if (sysmcu_open(&sysmcu, sysmcu_spi_device, gpio_chip, sysmcu_irq_offset) < 0) {
        free(image.data);
        return EXIT_FAILURE;
    }

    int result = 0;

    if (strcmp(command, "reset") == 0) {
        result = dib_start_application(&sysmcu, slot_index);
        if (interface == INTERFACE_UART && dib_hold_other_slots_in_reset(&sysmcu, slot_index, false) < 0) {
            result = -1;
        }
    } else if (interface == INTERFACE_USB) {
        result = dfu_session(&sysmcu, slot_index, usb_path, is_program ? &image : NULL, verify);

        if (strcmp(command, "bootloader") != 0) {
            // leave bootloader also after failure, interrupted programs must
            // leave BOOT0 low
            bool interrupted = g_interrupted;
            g_interrupted = 0;
            if (dib_start_application(&sysmcu, slot_index) < 0) {
                result = -1;
            }
            if (interrupted) {
                fprintf(stderr, "Interrupted\n");
                result = -1;
            }
        }
    } else {
        Bootloader bl = {
            .interface = interface,
            .spi_fd = -1,
            .spi_speed_hz = speed_hz,
            .uart = { .fd = -1 },
        };

        // open interface before reset, so the lines are in idle state when
        // the bootloader starts
        if (interface == INTERFACE_SPI) {
            bl.spi_fd = open_spi(dib_spi_device, speed_hz);
            result = bl.spi_fd < 0 ? -1 : 0;
            if (result == 0) {
                printf("DIB%d: SPI %s at %.3f MHz\n", slot_index + 1, dib_spi_device, speed_hz / 1000000.0);
            }
        } else {
            result = uart_open(&bl.uart, baud);
            if (result == 0) {
                printf("DIB%d: UART TX GPIO%u, RX GPIO%u at %" PRIu32 " baud (8E1)\n",
                       slot_index + 1, UART_TX_GPIO, UART_RX_GPIO, baud);
            }
        }

        if (result == 0) {
            bool others_in_reset = false;
            if (interface == INTERFACE_UART) {
                others_in_reset = true;
                result = dib_hold_other_slots_in_reset(&sysmcu, slot_index, true);
            }

            if (result == 0) {
                result = dib_enter_bootloader(&sysmcu, slot_index);
            }
            if (result == 0) {
                if (is_program) {
                    result = program(&bl, &image, verify);
                } else {
                    result = bl_connect(&bl);
                }
            }

            if (strcmp(command, "bootloader") == 0) {
                if (others_in_reset) {
                    printf("Other DIB modules are left in reset, use reset command with -i uart to release them.\n");
                }
            } else {
                // leave bootloader also after failure, interrupted programs must
                // leave BOOT0 low
                bool interrupted = g_interrupted;
                g_interrupted = 0;
                if (dib_start_application(&sysmcu, slot_index) < 0) {
                    result = -1;
                }
                if (others_in_reset && dib_hold_other_slots_in_reset(&sysmcu, slot_index, false) < 0) {
                    result = -1;
                }
                if (interrupted) {
                    fprintf(stderr, "Interrupted\n");
                    result = -1;
                }
            }
        }

        if (bl.spi_fd >= 0) {
            close(bl.spi_fd);
        }
        uart_close(&bl.uart);
    }

    sysmcu_close(&sysmcu);
    free(image.data);

    if (result == 0) {
        printf("Done.\n");
        return EXIT_SUCCESS;
    }
    return EXIT_FAILURE;
}
