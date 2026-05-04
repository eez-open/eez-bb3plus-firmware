#ifdef EEZ_PLATFORM_STM32

#include "main.h"
#include "i2c.h"

#define USE_TFT 1

////////////////////////////////////////////////////////////////////////////////

#define TFP410_I2C_ADDR (0x38 << 1) // 8-bit shifted address for HAL
#define CTL_1_MODE_SUBADDR 0x08
#define CTL_2_MODE_SUBADDR 0x09
#define CTL_3_MODE_SUBADDR 0x0A
#define DE_CTL_SUBADDR 0x33

uint8_t tfp410_power_up(void) {
    uint8_t modified_val;

    // Set PD bit to 1
    modified_val = 0xBF;

    // Write back
    if (HAL_I2C_Mem_Write(&hi2c2, TFP410_I2C_ADDR, CTL_1_MODE_SUBADDR, I2C_MEMADD_SIZE_8BIT, &modified_val, 1, HAL_MAX_DELAY) != HAL_OK) {
        return 1; // Error
    }

    HAL_Delay(10);

    // Set BSEL=1 (bit 2) for 24-bit single-edge input mode
    // EDGE=0 (bit 1) kept clear: latch on falling edge, compatible with LTDC_PCPOLARITY_IPC
    modified_val = 0x06;
    if (HAL_I2C_Mem_Write(&hi2c2, TFP410_I2C_ADDR, CTL_2_MODE_SUBADDR, I2C_MEMADD_SIZE_8BIT, &modified_val, 1, HAL_MAX_DELAY) != HAL_OK) {
        return 1; // Error
    }

    return 0; // Success
}

////////////////////////////////////////////////////////////////////////////////

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin) {
    if (GPIO_Pin == DVID_HPD_Pin) {
        __NOP();
    } else {
        __NOP();
    }
}

////////////////////////////////////////////////////////////////////////////////

void rgb_to_hdmi_init() {
    tfp410_power_up();

    // Video MUX
    HAL_GPIO_WritePin(VMUX_EN_GPIO_Port, VMUX_EN_Pin, GPIO_PIN_SET);
#if USE_TFT
    HAL_GPIO_WritePin(VMUX_SEL_GPIO_Port, VMUX_SEL_Pin, GPIO_PIN_RESET);
#else
    HAL_GPIO_WritePin(VMUX_SEL_GPIO_Port, VMUX_SEL_Pin, GPIO_PIN_SET);
#endif
}

#endif
