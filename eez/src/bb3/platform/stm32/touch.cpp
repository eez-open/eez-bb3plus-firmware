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
#endif

void touch_init() {
#ifdef EEZ_PLATFORM_STM32
    auxTaskHandle = osThreadNew(StartAuxTask, NULL, &aux_attributes);
#endif
}
