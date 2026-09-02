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
#include <linux/i2c-dev.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "../touch-gslX680_311_5_F.h"

#define DEFAULT_I2C_DEVICE "/dev/i2c-8"
#define TCA9554A_ADDRESS 0x39
#define GSL1680_ADDRESS 0x40

#define TCA9554A_INPUT_REG 0x00
#define TCA9554A_OUTPUT_REG 0x01
#define TCA9554A_CONFIG_REG 0x03

#define GSL_TOUCH_DATA_REG 0x80
#define GSL_PAGE_REG 0xf0
#define GSL_RESET_REG 0xe0
#define GSL_CLEAR_REG 0x80
#define GSL_CLEAR_REG_2 0xe4
#define GSL_STATUS_REG 0xbc

#define MAX_TOUCHES 10
#define TOUCH_DATA_SIZE (4 + MAX_TOUCHES * 4)

struct touch_point {
    unsigned int id;
    unsigned int x;
    unsigned int y;
};

static void delay_ms(unsigned int milliseconds)
{
    struct timespec delay = {
        .tv_sec = milliseconds / 1000,
        .tv_nsec = (long)(milliseconds % 1000) * 1000000L
    };

    while (nanosleep(&delay, &delay) < 0 && errno == EINTR) {
    }
}

static int select_address(int fd, unsigned int address)
{
    if (ioctl(fd, I2C_SLAVE, address) < 0) {
        fprintf(stderr, "cannot select I2C address 0x%02x: %s\n",
                address, strerror(errno));
        return -1;
    }
    return 0;
}

static int write_register(int fd, unsigned int address, uint8_t reg,
                          const uint8_t *data, size_t length)
{
    uint8_t buffer[129];

    if (length > sizeof(buffer) - 1 || select_address(fd, address) < 0) {
        return -1;
    }
    buffer[0] = reg;
    memcpy(buffer + 1, data, length);
    if (write(fd, buffer, length + 1) != (ssize_t)(length + 1)) {
        fprintf(stderr, "I2C write to 0x%02x register 0x%02x failed: %s\n",
                address, reg, strerror(errno));
        return -1;
    }
    return 0;
}

static int read_register(int fd, unsigned int address, uint8_t reg,
                         uint8_t *data, size_t length)
{
    if (select_address(fd, address) < 0 || write(fd, &reg, 1) != 1) {
        fprintf(stderr, "I2C register select at 0x%02x failed: %s\n",
                address, strerror(errno));
        return -1;
    }
    if (read(fd, data, length) != (ssize_t)length) {
        fprintf(stderr, "I2C read from 0x%02x register 0x%02x failed: %s\n",
                address, reg, strerror(errno));
        return -1;
    }
    return 0;
}

static int tca9554_init(int fd)
{
    const uint8_t config = 0x3f;
    const uint8_t outputs = 0xff;

    if (write_register(fd, TCA9554A_ADDRESS, TCA9554A_CONFIG_REG,
                       &config, 1) < 0) {
        return -1;
    }
    return write_register(fd, TCA9554A_ADDRESS, TCA9554A_OUTPUT_REG,
                          &outputs, 1);
}

static int tca9554_touch_irq(int fd, int *active)
{
    uint8_t inputs;

    if (read_register(fd, TCA9554A_ADDRESS, TCA9554A_INPUT_REG,
                      &inputs, 1) < 0) {
        return -1;
    }
    *active = (inputs & (1u << 5)) != 0;
    return 0;
}

static int gsl_write(int fd, uint8_t reg, const uint8_t *data, size_t length)
{
    return write_register(fd, GSL1680_ADDRESS, reg, data, length);
}

static int gsl_read(int fd, uint8_t reg, uint8_t *data, size_t length)
{
    return read_register(fd, GSL1680_ADDRESS, reg, data, length);
}

static int gsl_clear_registers(int fd)
{
    uint8_t value;

    value = 0x88;
    if (gsl_write(fd, GSL_RESET_REG, &value, 1) < 0) return -1;
    delay_ms(2);
    value = 0x01;
    if (gsl_write(fd, GSL_CLEAR_REG, &value, 1) < 0) return -1;
    delay_ms(1);
    value = 0x04;
    if (gsl_write(fd, GSL_CLEAR_REG_2, &value, 1) < 0) return -1;
    delay_ms(1);
    value = 0x00;
    if (gsl_write(fd, GSL_RESET_REG, &value, 1) < 0) return -1;
    delay_ms(2);
    return 0;
}

static int gsl_reset(int fd)
{
    uint8_t value[4] = {0, 0, 0, 0};
    uint8_t one;

    one = 0x88;
    if (gsl_write(fd, GSL_RESET_REG, &one, 1) < 0) return -1;
    delay_ms(1);
    one = 0x04;
    if (gsl_write(fd, GSL_CLEAR_REG_2, &one, 1) < 0) return -1;
    if (gsl_write(fd, GSL_STATUS_REG, value, sizeof(value)) < 0) return -1;
    delay_ms(2);
    return 0;
}

static int gsl_load_firmware(int fd)
{
    uint8_t data[128];
    size_t data_length = 0;
    uint8_t batch_start = 0;
    size_t i;

    for (i = 0; i < sizeof(GSLX680_FW) / sizeof(GSLX680_FW[0]); i++) {
        uint8_t offset = GSLX680_FW[i].offset;
        uint32_t value = (uint32_t)GSLX680_FW[i].val;

        if (offset == GSL_PAGE_REG) {
            if (data_length > 0 && gsl_write(fd, batch_start, data,
                                             data_length) < 0) return -1;
            data_length = 0;
            data[0] = (uint8_t)value;
            if (gsl_write(fd, GSL_PAGE_REG, data, 1) < 0) return -1;
            continue;
        }
        if (data_length == 0) batch_start = offset;
        if (offset != (uint8_t)(batch_start + data_length) ||
            data_length + 4 > sizeof(data)) {
            if (data_length > 0 && gsl_write(fd, batch_start, data,
                                             data_length) < 0) return -1;
            batch_start = offset;
            data_length = 0;
        }
        data[data_length++] = (uint8_t)(value & 0xff);
        data[data_length++] = (uint8_t)((value >> 8) & 0xff);
        data[data_length++] = (uint8_t)((value >> 16) & 0xff);
        data[data_length++] = (uint8_t)((value >> 24) & 0xff);
    }
    if (data_length > 0 && gsl_write(fd, batch_start, data, data_length) < 0) {
        return -1;
    }
    return 0;
}

static int gsl_start(int fd)
{
    const uint8_t value[4] = {0, 0, 0, 1};

    if (gsl_write(fd, GSL_RESET_REG, value, sizeof(value)) < 0) return -1;
    delay_ms(3);
    return 0;
}

static int gsl_init(int fd)
{
    if (gsl_clear_registers(fd) < 0 || gsl_reset(fd) < 0 ||
        gsl_load_firmware(fd) < 0 || gsl_start(fd) < 0) return -1;
    return 0;
}

static int gsl_read_touch_data(int fd, struct touch_point *points,
                               unsigned int *count)
{
    uint8_t data[TOUCH_DATA_SIZE];
    unsigned int i;

    if (gsl_read(fd, GSL_TOUCH_DATA_REG, data, sizeof(data)) < 0) return -1;
    *count = data[0] & 0x0f;
    if (*count > MAX_TOUCHES) *count = MAX_TOUCHES;
    for (i = 0; i < *count; i++) {
        unsigned int offset = 4 + i * 4;
        points[i].id = data[offset + 3] >> 4;
        points[i].x = (((unsigned int)data[offset + 1] << 8) |
                       data[offset]) & 0x0fff;
        points[i].y = (((unsigned int)data[offset + 3] << 8) |
                       data[offset + 2]) & 0x0fff;
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *device = argc > 1 ? argv[1] : DEFAULT_I2C_DEVICE;
    struct touch_point points[MAX_TOUCHES];
    unsigned int count;
    int fd;
    int irq_active;
    int was_pressed = 0;
    struct timespec start, end;
    long ioexp_ms = 0;
    long touch_ms = 0;

    fd = open(device, O_RDWR);
    if (fd < 0) {
        fprintf(stderr, "cannot open %s: %s\n", device, strerror(errno));
        return EXIT_FAILURE;
    }
    fprintf(stderr, "initializing TCA9554A at 0x%02x\n", TCA9554A_ADDRESS);
    clock_gettime(CLOCK_MONOTONIC, &start);
    if (tca9554_init(fd) < 0) goto fail;
    clock_gettime(CLOCK_MONOTONIC, &end);
    ioexp_ms = (end.tv_sec - start.tv_sec) * 1000L +
              (end.tv_nsec - start.tv_nsec) / 1000000L;
    fprintf(stderr, "TCA9554A init took %ld ms\n", ioexp_ms);
    delay_ms(20);
    fprintf(stderr, "initializing GSL1680 at 0x%02x\n", GSL1680_ADDRESS);
    clock_gettime(CLOCK_MONOTONIC, &start);
    if (gsl_init(fd) < 0) goto fail;
    clock_gettime(CLOCK_MONOTONIC, &end);
    touch_ms = (end.tv_sec - start.tv_sec) * 1000L +
               (end.tv_nsec - start.tv_nsec) / 1000000L;
    fprintf(stderr, "GSL1680 init took %ld ms\n", touch_ms);
    fprintf(stderr, "touch ready; press Ctrl-C to stop\n");

    for (;;) {
        if (tca9554_touch_irq(fd, &irq_active) < 0) goto fail;
        if (irq_active && gsl_read_touch_data(fd, points, &count) < 0) goto fail;
        if (irq_active && count > 0) {
            unsigned int i;
            if (!was_pressed) {
                printf("pressed=1\n");
                fflush(stdout);
                was_pressed = 1;
            }
            for (i = 0; i < count; i++) {
                printf("touch id=%u x=%u y=%u\n",
                       points[i].id, points[i].x, points[i].y);
            }
            fflush(stdout);
        } else if (was_pressed) {
            printf("pressed=0\n");
            fflush(stdout);
            was_pressed = 0;
        }
        delay_ms(10);
    }

fail:
    close(fd);
    return EXIT_FAILURE;
}