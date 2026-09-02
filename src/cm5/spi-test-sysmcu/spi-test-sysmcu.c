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

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <linux/gpio.h>
#include <linux/spi/spidev.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define SYSMCU_TAG 0xA2EF1780U
#define PERSIST_CONF_SIZE (512U - 8U)
#define DEFAULT_SPI_DEVICE "/dev/spidev3.0"
#define DEFAULT_GPIO_CHIP "/dev/gpiochip0"
#define DEFAULT_IRQ_OFFSET 24U
#define SPI_SPEED_HZ 4687500U
#define READY_POLL_NS 1000000L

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

_Static_assert(sizeof(SysmcuData) == 516, "SYSMCU packet layout changed");
_Static_assert(offsetof(SysmcuData, persist_conf) == 12, "SYSMCU packet is not packed as expected");

static volatile sig_atomic_t keep_running = 1;

static void handle_signal(int signal_number) {
    (void)signal_number;
    keep_running = 0;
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

static int parse_irq_offset(const char *text, unsigned *offset) {
    char *end;
    errno = 0;
    unsigned long value = strtoul(text, &end, 0);
    if (errno != 0 || *text == '\0' || *end != '\0' || value > UINT32_MAX) {
        return -1;
    }

    *offset = (unsigned)value;
    return 0;
}

static int open_spi(const char *device) {
    int fd = open(device, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        fprintf(stderr, "Cannot open SPI device %s: %s\n", device, strerror(errno));
        return -1;
    }

    uint32_t mode = SPI_MODE_0;
    uint8_t bits_per_word = 8;
    uint32_t speed_hz = SPI_SPEED_HZ;
    if (ioctl(fd, SPI_IOC_WR_MODE32, &mode) < 0 ||
        ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits_per_word) < 0 ||
        ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed_hz) < 0) {
        fprintf(stderr, "Cannot configure SPI device %s: %s\n", device, strerror(errno));
        close(fd);
        return -1;
    }

    return fd;
}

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
    request.config.flags = GPIO_V2_LINE_FLAG_INPUT;
    snprintf(request.consumer, sizeof(request.consumer), "sysmcu-spi-test");

    if (ioctl(chip_fd, GPIO_V2_GET_LINE_IOCTL, &request) < 0) {
        fprintf(stderr, "Cannot request GPIO %u from %s: %s\n", offset, chip_path, strerror(errno));
        close(chip_fd);
        return -1;
    }

    close(chip_fd);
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

static int transfer_packet(int spi_fd, const SysmcuData *tx_data, SysmcuData *rx_data) {
    uint8_t tx_buffer[SPI_TRANSFER_SIZE] = {0};
    uint8_t rx_buffer[SPI_TRANSFER_SIZE] = {0};
    memcpy(tx_buffer, tx_data, sizeof(*tx_data));
    tx_buffer[SYSMCU_DATA_SIZE] = crc8_stm32(tx_buffer, SYSMCU_DATA_SIZE);

    struct spi_ioc_transfer transfer = {
        .tx_buf = (uintptr_t)tx_buffer,
        .rx_buf = (uintptr_t)rx_buffer,
        .len = sizeof(tx_buffer),
        .speed_hz = SPI_SPEED_HZ,
        .bits_per_word = 8,
    };

    int result = ioctl(spi_fd, SPI_IOC_MESSAGE(1), &transfer);
    if (result < 0) {
        return -1;
    }
    if ((size_t)result != sizeof(tx_buffer)) {
        errno = EIO;
        return -1;
    }
    if (crc8_stm32(rx_buffer, SYSMCU_DATA_SIZE) != rx_buffer[SYSMCU_DATA_SIZE]) {
        errno = EBADMSG;
        return -1;
    }

    memcpy(rx_data, rx_buffer, sizeof(*rx_data));
    return 0;
}

static void print_usage(const char *program) {
    fprintf(stderr, "Usage: %s [SPI_DEVICE [GPIO_CHIP [IRQ_OFFSET]]]\n", program);
    fprintf(stderr, "Defaults: %s %s %u\n", DEFAULT_SPI_DEVICE, DEFAULT_GPIO_CHIP, DEFAULT_IRQ_OFFSET);
}

int main(int argc, char **argv) {
    if (argc > 4 || (argc > 1 && strcmp(argv[1], "--help") == 0)) {
        print_usage(argv[0]);
        return argc > 4 ? EXIT_FAILURE : EXIT_SUCCESS;
    }

    const char *spi_device = argc > 1 ? argv[1] : DEFAULT_SPI_DEVICE;
    const char *gpio_chip = argc > 2 ? argv[2] : DEFAULT_GPIO_CHIP;
    unsigned irq_offset = DEFAULT_IRQ_OFFSET;
    if (argc > 3 && parse_irq_offset(argv[3], &irq_offset) < 0) {
        fprintf(stderr, "Invalid IRQ offset: %s\n", argv[3]);
        print_usage(argv[0]);
        return EXIT_FAILURE;
    }

    int spi_fd = open_spi(spi_device);
    if (spi_fd < 0) {
        return EXIT_FAILURE;
    }
    int irq_fd = open_irq_line(gpio_chip, irq_offset);
    if (irq_fd < 0) {
        close(spi_fd);
        return EXIT_FAILURE;
    }

    struct sigaction action = {0};
    action.sa_handler = handle_signal;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);

    printf("Polling SYSMCU on %s at %.4f MHz (IRQ %s:%u); press Ctrl-C to stop.\n",
           spi_device, SPI_SPEED_HZ / 1000000.0, gpio_chip, irq_offset);

    SysmcuData tx_data = {0};
    SysmcuData rx_data = {0};
    bool have_switch_state = false;
    uint32_t switch_state = 0;
    unsigned consecutive_errors = 0;
    const struct timespec poll_delay = {
        .tv_sec = 0,
        .tv_nsec = READY_POLL_NS,
    };

    while (keep_running) {
        int irq_value = read_irq(irq_fd);
        if (irq_value < 0) {
            fprintf(stderr, "Cannot read SYSMCU IRQ: %s\n", strerror(errno));
            break;
        }
        if (irq_value != 0) {
            nanosleep(&poll_delay, NULL);
            continue;
        }

        if (transfer_packet(spi_fd, &tx_data, &rx_data) < 0) {
            ++consecutive_errors;
            if (consecutive_errors == 1 || consecutive_errors % 100 == 0) {
                fprintf(stderr, "SPI transfer failed (%u consecutive): %s\n",
                        consecutive_errors, strerror(errno));
            }
            nanosleep(&poll_delay, NULL);
            continue;
        }
        if (rx_data.tag != SYSMCU_TAG) {
            ++consecutive_errors;
            if (consecutive_errors == 1 || consecutive_errors % 100 == 0) {
                fprintf(stderr, "Invalid SYSMCU tag 0x%08" PRIx32 " (%u consecutive)\n",
                        rx_data.tag, consecutive_errors);
            }
            nanosleep(&poll_delay, NULL);
            continue;
        }

        if (consecutive_errors != 0) {
            fprintf(stderr, "SPI communication recovered after %u error(s).\n", consecutive_errors);
            consecutive_errors = 0;
        }

        tx_data = rx_data;
        if (rx_data.encoder_value_delta != 0) {
            printf("encoder_value_delta: %" PRId32 "\n", rx_data.encoder_value_delta);
        }
        if (!have_switch_state || rx_data.encoder_sw != switch_state) {
            switch_state = rx_data.encoder_sw;
            have_switch_state = true;
            printf("encoder_sw: %" PRIu32 "\n", switch_state);
        }
        fflush(stdout);
    }

    close(irq_fd);
    close(spi_fd);
    return EXIT_SUCCESS;
}