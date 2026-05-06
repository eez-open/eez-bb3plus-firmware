#include <eez/conf-internal.h>

#ifdef EEZ_PLATFORM_STM32
#include "main.h"
#include "i2c.h"
#include "touch-gslX680_311_5_F.h"
#endif

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <eez/core/os.h>

#include "CM5-H7.h"

// touch
int g_last_touch_x;
int g_last_touch_y;
int g_last_touch_pressed;
EXTRAM_DATA TouchPoint g_touchPoints[NUM_TOUCH_POINTS];

uint32_t g_touch_cnt_rate;

void add_touch_point() {
    static uint32_t cnt;
    cnt++;
    static uint32_t last_tick;
    uint32_t tick = eez::millis();
    if (tick - last_tick >= 1000) {
        last_tick = tick;
        g_touch_cnt_rate = cnt;
        cnt = 0;
    }

    for (int i = NUM_TOUCH_POINTS - 1; i > 0; i--) {
        g_touchPoints[i] = g_touchPoints[i-1];
    }
    g_touchPoints[0].x = g_last_touch_x;
    g_touchPoints[0].y = g_last_touch_y;
    g_touchPoints[0].pressed = g_last_touch_pressed;
    g_touchPoints[0].tick = eez::millis();
}

#ifdef EEZ_PLATFORM_STM32

bool g_touch_initialized;

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// GSL1680/1688 Capacitive Touchscreen Controller
// Communication: I2C Bus (hi2c2)
// Interrupt: Touch IRQ from TCA9554A IO Expander (Pin 5)
// Firmware: Loaded from gslX680_311_5_F.h

#define GSL1680_I2C_ADDR (0x40 << 1)  // 8-bit shifted address for HAL (7-bit: 0x40)

// GSL1680 Display Resolution (from firmware)
#define GSL1680_SCREEN_MAX_X  800    // X range: 0-799
#define GSL1680_SCREEN_MAX_Y  480    // Y range: 0-479

// GSL1680 Register Addresses
#define GSL1680_TOUCH_DATA_REG       0x80  // Touch data and status register
#define GSL1680_PAGE_REG             0xF0  // Page register for memory paging
#define GSL1680_RESET_REG            0xE0  // Reset/control register
#define GSL1680_CLR_REG1             0x80  // Clear register 1
#define GSL1680_CLR_REG2             0xE4  // Clear register 2
#define GSL1680_STAT_REG             0xBC  // Status register

// Touch data structure for storing touch points
typedef struct {
    uint8_t id;        // Touch point ID (0-9)
    uint16_t x;        // X coordinate (12-bit)
    uint16_t y;        // Y coordinate (12-bit)
    uint8_t pressure;  // Pressure/confidence level
} gsl_touch_point_t;

// GSL1680 device state
typedef struct {
    uint8_t num_touches;
    gsl_touch_point_t touches[10];  // Support up to 10 touch points
    uint8_t is_initialized;
} gsl1680_device_t;

static gsl1680_device_t gsl1680_dev = {0};

// ============================================================
// GSL1680 I2C Helper Functions
// ============================================================
static uint8_t gsl1680_i2c_write(uint8_t reg, uint8_t *buf, uint8_t len) {
    vTaskSuspendAll();
    if (HAL_I2C_Mem_Write(&hi2c2, GSL1680_I2C_ADDR, reg, I2C_MEMADD_SIZE_8BIT, buf, len, HAL_MAX_DELAY) != HAL_OK) {
        xTaskResumeAll();
        return 1;  // Error
    }
    xTaskResumeAll();
    return 0;  // Success
}

static uint8_t gsl1680_i2c_read(uint8_t reg, uint8_t *buf, uint8_t len) {
    vTaskSuspendAll();
    if (HAL_I2C_Mem_Read(&hi2c2, GSL1680_I2C_ADDR, reg, I2C_MEMADD_SIZE_8BIT, buf, len, HAL_MAX_DELAY) != HAL_OK) {
        xTaskResumeAll();
        return 1;  // Error
    }
    xTaskResumeAll();
    return 0;  // Success
}

// ============================================================
// GSL1680 Control Sequence Functions
// ============================================================
static void gsl1680_clr_reg(void) {
    uint8_t val;

    val = 0x88;
    gsl1680_i2c_write(0xE0, &val, 1);
    HAL_Delay(10);

    val = 0x01;
    gsl1680_i2c_write(0x80, &val, 1);
    HAL_Delay(1);

    val = 0x04;
    gsl1680_i2c_write(0xE4, &val, 1);
    HAL_Delay(1);

    val = 0x00;
    gsl1680_i2c_write(0xE0, &val, 1);
    HAL_Delay(10);
}

static void gsl1680_reset_chip(void) {
    uint8_t buf[4];

    buf[0] = 0x88;
    gsl1680_i2c_write(0xE0, buf, 1);
    HAL_Delay(1);

    buf[0] = 0x04;
    gsl1680_i2c_write(0xE4, buf, 1);
    HAL_Delay(1);

    buf[0] = 0x00;
    buf[1] = 0x00;
    buf[2] = 0x00;
    buf[3] = 0x00;
    gsl1680_i2c_write(0xBC, buf, 4);
    HAL_Delay(5);
}

static void gsl1680_load_fw(void) {
    struct fw_data *ptr_fw;
    uint8_t buf[128];  // Larger buffer for batched writes
    uint16_t source_len;
    uint16_t i;
    uint8_t batch_offset;
    uint8_t batch_len = 0;

    ptr_fw = (struct fw_data *)GSLX680_FW;
    source_len = sizeof(GSLX680_FW) / sizeof(struct fw_data);

    for (i = 0; i < source_len; i++) {
        if (0xF0 == ptr_fw[i].offset) {
            // Page register - flush any pending batch, then write page
            if (batch_len > 0) {
                gsl1680_i2c_write(batch_offset, buf, batch_len);
                batch_len = 0;
            }

            buf[0] = (uint8_t)(ptr_fw[i].val & 0x000000FF);
            gsl1680_i2c_write(0xF0, buf, 1);
        } else {
            // Data registers - batch consecutive writes
            uint8_t offset = ptr_fw[i].offset;
            uint8_t bytes[4];

            // Convert 32-bit value to 4 bytes (little-endian)
            bytes[0] = (uint8_t)(ptr_fw[i].val & 0x000000FF);
            bytes[1] = (uint8_t)((ptr_fw[i].val & 0x0000FF00) >> 8);
            bytes[2] = (uint8_t)((ptr_fw[i].val & 0x00FF0000) >> 16);
            bytes[3] = (uint8_t)((ptr_fw[i].val & 0xFF000000) >> 24);

            // Check if we can batch this write with the previous one
            if (batch_len == 0) {
                // Start new batch
                batch_offset = offset;
                batch_len = 4;
                buf[0] = bytes[0];
                buf[1] = bytes[1];
                buf[2] = bytes[2];
                buf[3] = bytes[3];
            } else if ((batch_offset + batch_len == offset) && (batch_len + 4 <= sizeof(buf))) {
                // Consecutive offset - append to batch
                buf[batch_len + 0] = bytes[0];
                buf[batch_len + 1] = bytes[1];
                buf[batch_len + 2] = bytes[2];
                buf[batch_len + 3] = bytes[3];
                batch_len += 4;
            } else {
                // Non-consecutive offset or buffer full - flush batch and start new one
                gsl1680_i2c_write(batch_offset, buf, batch_len);

                batch_offset = offset;
                batch_len = 4;
                buf[0] = bytes[0];
                buf[1] = bytes[1];
                buf[2] = bytes[2];
                buf[3] = bytes[3];
            }
        }
    }

    // Flush any remaining batch
    if (batch_len > 0) {
        gsl1680_i2c_write(batch_offset, buf, batch_len);
    }
}

static void gsl1680_startup_chip(void) {
    uint8_t buf[4];

    buf[0] = 0x00;
    buf[1] = 0x00;
    buf[2] = 0x00;
    buf[3] = 0x01;

    gsl1680_i2c_write(0xE0, buf, 4);
    HAL_Delay(10);
}

// ============================================================
// GSL1680 Read Touch Data
// ============================================================
uint8_t gsl1680_read_touch_data(void) {
    uint8_t touch_data[24];  // Read 24 bytes of touch data
    uint8_t num_touches;

    // Read touch data starting at register 0x80
    if (gsl1680_i2c_read(0x80, touch_data, 24) != 0)
    {
        return 1;  // Error
    }

    // Extract number of contacts from first byte (bits 0-3)
    num_touches = touch_data[0] & 0x0F;
    gsl1680_dev.num_touches = (num_touches > 10) ? 10 : num_touches;

    // Parse touch points
    // GSL1680 format: Byte 0 = status, Bytes 1-3 = padding, Bytes 4+ = touch data
    // Each touch: [X_LSB, X_MSB, Y_LSB, Y_MSB] (12-bit coordinates, little-endian)
    // Finger ID is in upper 4 bits of Y_MSB
    for (uint8_t i = 0; i < gsl1680_dev.num_touches; i++)
    {
        uint8_t offset = 4 + (i * 4);  // Touch data starts at byte 4

        if (offset + 3 < 24)
        {
            // Extract 12-bit X coordinate (little-endian)
            uint16_t x = (((uint16_t)touch_data[offset + 1] << 8) | touch_data[offset]) & 0x0FFF;

            // Extract 12-bit Y coordinate (little-endian)
            uint16_t y = (((uint16_t)touch_data[offset + 3] << 8) | touch_data[offset + 2]) & 0x0FFF;

            // Extract finger ID from upper 4 bits of Y MSB
            uint8_t finger_id = touch_data[offset + 3] >> 4;

            gsl1680_dev.touches[i].id = finger_id;
            gsl1680_dev.touches[i].x = x;
            gsl1680_dev.touches[i].y = y;
            gsl1680_dev.touches[i].pressure = 0xFF;  // GSL1680 doesn't report pressure
        }
    }

    return 0;  // Success
}

// ============================================================
// GSL1680 Test Function
// ============================================================
uint8_t gsl1680_read(void) {
    if (!gsl1680_dev.is_initialized) {
        return 1;  // Not initialized
    }

    if (gsl1680_read_touch_data() != 0) {
        return 1;  // Error reading touch data
    }

    return 0;  // Success
}

// ============================================================
// GSL1680 Initialization
// ============================================================
uint8_t gsl1680_touch_init(void) {
    // Complete initialization sequence:
    // 1. Clear registers
    // 2. Reset chip
    // 3. Load firmware
    // 4. Startup chip
    // 5. Reset and startup again for stability

    gsl1680_clr_reg();
    gsl1680_reset_chip();
    gsl1680_load_fw();
    gsl1680_startup_chip();

    // Second cycle for stability
    gsl1680_reset_chip();
    gsl1680_startup_chip();

    gsl1680_dev.is_initialized = 1;
    return 0;  // Success
}

void gsl1680_touch_tick() {
    // GSL1680/1688 Capacitive Touchscreen Controller Test
    // Read and process touch data
    if (gsl1680_read() == 0) {
        // Check if any touches are detected
        if (gsl1680_dev.num_touches > 0) {
            // Touch data successfully read
            g_last_touch_x = gsl1680_dev.touches[0].x;
            g_last_touch_y = gsl1680_dev.touches[0].y;
            g_last_touch_pressed = gsl1680_dev.touches[0].pressure;
        } else {
            g_last_touch_x = 0;
            g_last_touch_y = 0;
            g_last_touch_pressed = 0;
        }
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

osThreadId_t auxTaskHandle;
const osThreadAttr_t aux_attributes = {
  .name = "auxTask",
  .stack_size = 512 * 2,
  .priority = (osPriority_t) osPriorityBelowNormal,
};

void StartAuxTask(void *argument) {
    // Initialize GSL1680/1688 Capacitive Touchscreen Controller
    gsl1680_touch_init();
    g_touch_initialized = true;

    vTaskDelete(NULL);
}

void touch_init() {
    auxTaskHandle = osThreadNew(StartAuxTask, NULL, &aux_attributes);
}

#elif defined(EEZ_PLATFORM_CM5_RASPI)

#include <errno.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "touch-gslX680_311_5_F.h"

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

#else

void touch_init() {
}

#endif
