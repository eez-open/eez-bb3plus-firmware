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

#include <bb3/firmware.h>
#include <bb3/sysmcu.h>
#include <bb3/platform/button.h>
#include <bb3/platform/touch.h>
#include <bb3/module/dib-bridge-spi.h>

#include <bb3/gui/app_context.h>

#include <bb3/gui/document.h>

// The debug info (data item debug_info) of the debug info and system info
// pages: the touch, user switch, encoder, SYSMCU, DIB and GUI counters as a
// structure of the project (FLOW_STRUCTURE_DEBUG_INFO), and the rates per
// second of the counters.

namespace eez {
namespace gui {

static uint32_t last_debugSysmcuSpiSuccess;

static uint32_t rate_debugSysmcuSpiSuccess;

static uint32_t last_debugDIBSpiSuccess[NUM_DIB_DEBUG_SLOTS];

static uint32_t rate_debugDIBSpiSuccess[NUM_DIB_DEBUG_SLOTS];

static uint32_t last_debugDIBTick[NUM_DIB_DEBUG_SLOTS];

static uint32_t rate_debugDIBTick[NUM_DIB_DEBUG_SLOTS];

static uint32_t last_debugDIBWaitForIrq[NUM_DIB_DEBUG_SLOTS];

static uint32_t rate_debugDIBWaitForIrq[NUM_DIB_DEBUG_SLOTS];

static uint32_t first_debug_dib_adc_samples_skipped[NUM_DIB_DEBUG_SLOTS];

static uint32_t last_debug_dib_adc_samples_skipped[NUM_DIB_DEBUG_SLOTS];

static uint32_t rate_debug_dib_adc_samples_skipped[NUM_DIB_DEBUG_SLOTS];

static void updateDebugInfoRates() {
    static bool first_time = true;
    static uint32_t last_tick;
    uint32_t tick = millis();
    if (tick - last_tick >= 1000) {
        last_tick = tick;

        rate_debugSysmcuSpiSuccess = g_debugSysmcuSpiSuccess - last_debugSysmcuSpiSuccess;
        last_debugSysmcuSpiSuccess = g_debugSysmcuSpiSuccess;

        for (int i = 0; i < NUM_DIB_DEBUG_SLOTS; i++) {
            rate_debugDIBSpiSuccess[i] = g_debugDIBSpiSuccess[i] - last_debugDIBSpiSuccess[i];
            last_debugDIBSpiSuccess[i] = g_debugDIBSpiSuccess[i];

            rate_debugDIBTick[i] = g_debugDIBTick[i] - last_debugDIBTick[i];
            last_debugDIBTick[i] = g_debugDIBTick[i];

            rate_debugDIBWaitForIrq[i] = g_debugDIBWaitForIrq[i] - last_debugDIBWaitForIrq[i];
            last_debugDIBWaitForIrq[i] = g_debugDIBWaitForIrq[i];

            if (first_time) {
                first_debug_dib_adc_samples_skipped[i] = g_debug_dib_adc_samples_skipped[i];
            }
            // module sends total number of skipped samples, which wraps around
            rate_debug_dib_adc_samples_skipped[i] = g_debug_dib_adc_samples_skipped[i] - last_debug_dib_adc_samples_skipped[i] - first_debug_dib_adc_samples_skipped[i];
            last_debug_dib_adc_samples_skipped[i] = g_debug_dib_adc_samples_skipped[i] - first_debug_dib_adc_samples_skipped[i];
        }

        first_time = false;
    }
}

static Value debugInfoModuleField(uint32_t slot, uint32_t field) {
    switch (field) {
    case FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_SPI_SUCCESS: return Value((int)g_debugDIBSpiSuccess[slot]);
    case FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_SPI_SUCCESS_RATE: return Value((int)rate_debugDIBSpiSuccess[slot]);
    case FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_SPI_ERROR: return Value((int)g_debugDIBSpiError[slot]);
    case FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_TICK_RATE: return Value((int)rate_debugDIBTick[slot]);
    case FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_WAIT_FOR_IRQ_RATE: return Value((int)rate_debugDIBWaitForIrq[slot]);
    case FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_ADC_SPS_RATE: return Value((int)g_debug_dib_adc_sps_rate[slot]);
    case FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_ADC_SPS_RX_RATE: return Value((int)g_debug_dib_adc_sps_rx_rate[slot]);
    case FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_TRANSFER_RATE: return Value((int)g_debug_dib_transfer_rate[slot]);
    case FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_DIB_ADC_SAMPLES_SKIPPED_RATE: return Value((int)rate_debug_dib_adc_samples_skipped[slot]);
    case FLOW_STRUCTURE_DIB_DEBUG_INFO_FIELD_DIB_ADC_SAMPLES_SKIPPED: return Value((int)(g_debug_dib_adc_samples_skipped[slot] - first_debug_dib_adc_samples_skipped[slot]));
    }
    return Value();
}

template<int SLOT>
static Value getDibDebugInfoElement(uint32_t field) {
    return debugInfoModuleField(SLOT, field);
}

static_assert(NUM_DIB_DEBUG_SLOTS == 5, "g_dibDebugInfo must have an entry per DIB debug slot");

static const DynamicArrayValue g_dibDebugInfo[NUM_DIB_DEBUG_SLOTS] = {
    { FLOW_STRUCTURE_DIB_DEBUG_INFO_NUM_FIELDS, FLOW_STRUCTURE_DIB_DEBUG_INFO, getDibDebugInfoElement<0>, nullptr },
    { FLOW_STRUCTURE_DIB_DEBUG_INFO_NUM_FIELDS, FLOW_STRUCTURE_DIB_DEBUG_INFO, getDibDebugInfoElement<1>, nullptr },
    { FLOW_STRUCTURE_DIB_DEBUG_INFO_NUM_FIELDS, FLOW_STRUCTURE_DIB_DEBUG_INFO, getDibDebugInfoElement<2>, nullptr },
    { FLOW_STRUCTURE_DIB_DEBUG_INFO_NUM_FIELDS, FLOW_STRUCTURE_DIB_DEBUG_INFO, getDibDebugInfoElement<3>, nullptr },
    { FLOW_STRUCTURE_DIB_DEBUG_INFO_NUM_FIELDS, FLOW_STRUCTURE_DIB_DEBUG_INFO, getDibDebugInfoElement<4>, nullptr },
};

static Value getDibDebugInfoArrayElement(uint32_t slot) {
    return Value::makeDynamicArray(&g_dibDebugInfo[slot]);
}

static const DynamicArrayValue g_dibArrayDebugInfo = {
    NUM_DIB_DEBUG_SLOTS, FLOW_ARRAY_OF_STRUCTURE_DIB_DEBUG_INFO, getDibDebugInfoArrayElement, nullptr
};

static Value getTouchDebugInfoElement(uint32_t field) {
    switch (field) {
    case FLOW_STRUCTURE_TOUCH_DEBUG_INFO_FIELD_X: return Value((int)g_last_touch_x);
    case FLOW_STRUCTURE_TOUCH_DEBUG_INFO_FIELD_Y: return Value((int)g_last_touch_y);
    case FLOW_STRUCTURE_TOUCH_DEBUG_INFO_FIELD_PRESSED: return Value((int)g_last_touch_pressed);
    case FLOW_STRUCTURE_TOUCH_DEBUG_INFO_FIELD_RATE: return Value((int)g_touch_cnt_rate);
    }
    return Value();
}

static const DynamicArrayValue g_touchDebugInfo = {
    FLOW_STRUCTURE_TOUCH_DEBUG_INFO_NUM_FIELDS, FLOW_STRUCTURE_TOUCH_DEBUG_INFO, getTouchDebugInfoElement, nullptr
};

static Value getUserSwDebugInfoElement(uint32_t field) {
    switch (field) {
    case FLOW_STRUCTURE_USER_SW_DEBUG_INFO_FIELD_SW1: return Value(platform::g_userSwitchPressed[0], VALUE_TYPE_BOOLEAN);
    case FLOW_STRUCTURE_USER_SW_DEBUG_INFO_FIELD_SW2: return Value(platform::g_userSwitchPressed[1], VALUE_TYPE_BOOLEAN);
    case FLOW_STRUCTURE_USER_SW_DEBUG_INFO_FIELD_SW3: return Value(platform::g_userSwitchPressed[2], VALUE_TYPE_BOOLEAN);
    case FLOW_STRUCTURE_USER_SW_DEBUG_INFO_FIELD_SW4: return Value(platform::g_userSwitchPressed[3], VALUE_TYPE_BOOLEAN);
    }
    return Value();
}

static const DynamicArrayValue g_userSwDebugInfo = {
    FLOW_STRUCTURE_USER_SW_DEBUG_INFO_NUM_FIELDS, FLOW_STRUCTURE_USER_SW_DEBUG_INFO, getUserSwDebugInfoElement, nullptr
};

static Value getEncoderDebugInfoElement(uint32_t field) {
    switch (field) {
    case FLOW_STRUCTURE_ENCODER_DEBUG_INFO_FIELD_VALUE: return Value((int)g_encoder_value);
    case FLOW_STRUCTURE_ENCODER_DEBUG_INFO_FIELD_SW: return Value(g_encoder_sw, VALUE_TYPE_BOOLEAN);
    }
    return Value();
}

static const DynamicArrayValue g_encoderDebugInfo = {
    FLOW_STRUCTURE_ENCODER_DEBUG_INFO_NUM_FIELDS, FLOW_STRUCTURE_ENCODER_DEBUG_INFO, getEncoderDebugInfoElement, nullptr
};

static Value getSysMcuDebugInfoElement(uint32_t field) {
    switch (field) {
    case FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO_FIELD_SPI_SUCCESS: return Value((int)g_debugSysmcuSpiSuccess);
    case FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO_FIELD_SPI_SUCCESS_RATE: return Value((int)rate_debugSysmcuSpiSuccess);
    case FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO_FIELD_SPI_ERROR: return Value((int)g_debugSysmcuSpiError);
    }
    return Value();
}

static const DynamicArrayValue g_sysMcuDebugInfo = {
    FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO_NUM_FIELDS, FLOW_STRUCTURE_SYS_MCU_DEBUG_INFO, getSysMcuDebugInfoElement, nullptr
};

static Value getGuiDebugInfoElement(uint32_t field) {
    switch (field) {
    case FLOW_STRUCTURE_GUI_DEBUG_INFO_FIELD_STATE_SIZE: return Value((int)g_maxGuiStateSize);
    }
    return Value();
}

static const DynamicArrayValue g_guiDebugInfo = {
    FLOW_STRUCTURE_GUI_DEBUG_INFO_NUM_FIELDS, FLOW_STRUCTURE_GUI_DEBUG_INFO, getGuiDebugInfoElement, nullptr
};

static Value getDebugInfoElement(uint32_t field) {
    switch (field) {
    case FLOW_STRUCTURE_DEBUG_INFO_FIELD_TOUCH: return Value::makeDynamicArray(&g_touchDebugInfo);
    case FLOW_STRUCTURE_DEBUG_INFO_FIELD_USER_SW: return Value::makeDynamicArray(&g_userSwDebugInfo);
    case FLOW_STRUCTURE_DEBUG_INFO_FIELD_ENCODER: return Value::makeDynamicArray(&g_encoderDebugInfo);
    case FLOW_STRUCTURE_DEBUG_INFO_FIELD_SYSMCU: return Value::makeDynamicArray(&g_sysMcuDebugInfo);
    case FLOW_STRUCTURE_DEBUG_INFO_FIELD_DIB: return Value::makeDynamicArray(&g_dibArrayDebugInfo);
    case FLOW_STRUCTURE_DEBUG_INFO_FIELD_GUI: return Value::makeDynamicArray(&g_guiDebugInfo);
    }
    return Value();
}

static const DynamicArrayValue g_debugInfo = {
    FLOW_STRUCTURE_DEBUG_INFO_NUM_FIELDS, FLOW_STRUCTURE_DEBUG_INFO, getDebugInfoElement, nullptr
};

void data_debug_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        updateDebugInfoRates();
        value = Value::makeDynamicArray(&g_debugInfo);
    }
}

} // namespace gui
} // namespace eez
