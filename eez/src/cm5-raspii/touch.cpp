#include <eez/conf-internal.h>

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <eez/core/os.h>

#include <errno.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "../platform/stm32/CM5-H7.h"
#include "../platform/stm32/touch-gslX680_311_5_F.h"

extern void add_touch_point();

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

static int g_i2c_fd = -1;
bool g_touch_initialized = false;

static int select_address(int fd, unsigned int address) {
    if (ioctl(fd, I2C_SLAVE, address) < 0) {
        return -1;
    }
    return 0;
}

static int write_register(int fd, unsigned int address, uint8_t reg, const uint8_t *data, size_t length) {
    uint8_t buffer[129];

    if (length > sizeof(buffer) - 1 || select_address(fd, address) < 0) {
        return -1;
    }
    buffer[0] = reg;
    memcpy(buffer + 1, data, length);
    if (write(fd, buffer, length + 1) != (ssize_t)(length + 1)) {
        return -1;
    }
    return 0;
}

static int read_register(int fd, unsigned int address, uint8_t reg, uint8_t *data, size_t length) {
    if (select_address(fd, address) < 0 || write(fd, &reg, 1) != 1) {
        return -1;
    }
    if (read(fd, data, length) != (ssize_t)length) {
        return -1;
    }
    return 0;
}

static int tca9554_init(int fd) {
    const uint8_t config = 0x3f;
    const uint8_t outputs = 0xff;

    if (write_register(fd, TCA9554A_ADDRESS, TCA9554A_CONFIG_REG, &config, 1) < 0) {
        return -1;
    }
    return write_register(fd, TCA9554A_ADDRESS, TCA9554A_OUTPUT_REG, &outputs, 1);
}

static int tca9554_touch_irq(int fd, int *active) {
    uint8_t inputs;

    if (read_register(fd, TCA9554A_ADDRESS, TCA9554A_INPUT_REG, &inputs, 1) < 0) {
        return -1;
    }
    *active = (inputs & (1u << 5)) != 0;
    return 0;
}

static int gsl_write(int fd, uint8_t reg, const uint8_t *data, size_t length) {
    return write_register(fd, GSL1680_ADDRESS, reg, data, length);
}

static int gsl_read(int fd, uint8_t reg, uint8_t *data, size_t length) {
    return read_register(fd, GSL1680_ADDRESS, reg, data, length);
}

static int gsl_clear_registers(int fd) {
    uint8_t value;

    value = 0x88;
    if (gsl_write(fd, GSL_RESET_REG, &value, 1) < 0) return -1;
    osDelay(2);
    value = 0x01;
    if (gsl_write(fd, GSL_CLEAR_REG, &value, 1) < 0) return -1;
    osDelay(1);
    value = 0x04;
    if (gsl_write(fd, GSL_CLEAR_REG_2, &value, 1) < 0) return -1;
    osDelay(1);
    value = 0x00;
    if (gsl_write(fd, GSL_RESET_REG, &value, 1) < 0) return -1;
    osDelay(2);
    return 0;
}

static int gsl_reset(int fd) {
    uint8_t value[4] = {0, 0, 0, 0};
    uint8_t one;

    one = 0x88;
    if (gsl_write(fd, GSL_RESET_REG, &one, 1) < 0) return -1;
    osDelay(1);
    one = 0x04;
    if (gsl_write(fd, GSL_CLEAR_REG_2, &one, 1) < 0) return -1;
    if (gsl_write(fd, GSL_STATUS_REG, value, sizeof(value)) < 0) return -1;
    osDelay(2);
    return 0;
}

static int gsl_load_firmware(int fd) {
    uint8_t data[128];
    size_t data_length = 0;
    uint8_t batch_start = 0;
    size_t i;

    for (i = 0; i < sizeof(GSLX680_FW) / sizeof(GSLX680_FW[0]); i++) {
        uint8_t offset = GSLX680_FW[i].offset;
        uint32_t value = (uint32_t)GSLX680_FW[i].val;

        if (offset == GSL_PAGE_REG) {
            if (data_length > 0 && gsl_write(fd, batch_start, data, data_length) < 0) return -1;
            data_length = 0;
            data[0] = (uint8_t)value;
            if (gsl_write(fd, GSL_PAGE_REG, data, 1) < 0) return -1;
            continue;
        }
        if (data_length == 0) batch_start = offset;
        if (offset != (uint8_t)(batch_start + data_length) ||
            data_length + 4 > sizeof(data)) {
            if (data_length > 0 && gsl_write(fd, batch_start, data, data_length) < 0) return -1;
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

static int gsl_start(int fd) {
    const uint8_t value[4] = {0, 0, 0, 1};

    if (gsl_write(fd, GSL_RESET_REG, value, sizeof(value)) < 0) return -1;
    osDelay(3);
    return 0;
}

static int gsl_init(int fd) {
    if (gsl_clear_registers(fd) < 0 || gsl_reset(fd) < 0 ||
        gsl_load_firmware(fd) < 0 || gsl_start(fd) < 0) return -1;
    return 0;
}

static int gsl_read_touch_data(int fd, struct touch_point *points, unsigned int *count) {
    uint8_t data[TOUCH_DATA_SIZE];
    unsigned int i;

    if (gsl_read(fd, GSL_TOUCH_DATA_REG, data, sizeof(data)) < 0) return -1;
    *count = data[0] & 0x0f;
    if (*count > MAX_TOUCHES) *count = MAX_TOUCHES;
    for (i = 0; i < *count; i++) {
        unsigned int offset = 4 + i * 4;
        points[i].id = data[offset + 3] >> 4;
        points[i].x = (((unsigned int)data[offset + 1] << 8) | data[offset]) & 0x0fff;
        points[i].y = (((unsigned int)data[offset + 3] << 8) | data[offset + 2]) & 0x0fff;
    }
    return 0;
}

uint8_t gsl1680_touch_init(void) {
    const char *device = getenv("EEZ_I2C_DEVICE");
    if (!device) {
        device = DEFAULT_I2C_DEVICE;
    }

    g_i2c_fd = open(device, O_RDWR);
    if (g_i2c_fd < 0) {
        fprintf(stderr, "cannot open %s: %s\n", device, strerror(errno));
        return 1;
    }

    fprintf(stderr, "initializing TCA9554A at 0x%02x on %s\n", TCA9554A_ADDRESS, device);
    if (tca9554_init(g_i2c_fd) < 0) {
        fprintf(stderr, "TCA9554A init failed\n");
        close(g_i2c_fd);
        g_i2c_fd = -1;
        return 1;
    }

    osDelay(20);

    fprintf(stderr, "initializing GSL1680 at 0x%02x\n", GSL1680_ADDRESS);
    if (gsl_init(g_i2c_fd) < 0) {
        fprintf(stderr, "GSL1680 init failed\n");
        close(g_i2c_fd);
        g_i2c_fd = -1;
        return 1;
    }

    g_touch_initialized = true;
    fprintf(stderr, "GSL1680 touch initialized successfully\n");
    return 0;
}

void gsl1680_touch_tick() {
    if (!g_touch_initialized || g_i2c_fd < 0) {
        return;
    }

    int irq_active = 0;
    if (tca9554_touch_irq(g_i2c_fd, &irq_active) < 0) {
        return;
    }

    struct touch_point points[MAX_TOUCHES];
    unsigned int count = 0;

    if (/* irq_active && */ gsl_read_touch_data(g_i2c_fd, points, &count) == 0 && count > 0) {
        g_last_touch_x = points[0].x;
        g_last_touch_y = points[0].y;
        g_last_touch_pressed = 1;
    } else {
        g_last_touch_x = 0;
        g_last_touch_y = 0;
        g_last_touch_pressed = 0;
    }
}

extern "C" void eez_stm32_touch_measure_callback(int *x, int *y, int *pressed) {
    if (g_touch_initialized) {
        gsl1680_touch_tick();
        add_touch_point();
    }
    *x = g_last_touch_x;
    *y = g_last_touch_y;
    *pressed = g_last_touch_pressed;
}

static void StartAuxTask(void *) {
    gsl1680_touch_init();
}

void touch_init() {
    osThreadNew(StartAuxTask, NULL, NULL);
}
