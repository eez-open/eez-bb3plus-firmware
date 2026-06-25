/*
* EEZ PSU Firmware
* Copyright (C) 2018-present, Envox d.o.o.
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.

* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.

* You should have received a copy of the GNU General Public License
* along with this program.  If not, see http://www.gnu.org/licenses.
*/

#include <eez/conf-internal.h>

#include <eez/conf-internal.h>

#ifdef EEZ_PLATFORM_STM32
extern "C" volatile uint32_t g_eth_dbg_irq_count;
extern "C" volatile uint32_t g_eth_dbg_rx_cplt_count;
extern "C" volatile uint32_t g_eth_dbg_rx_dma_error_count;
extern "C" volatile uint32_t g_eth_dbg_rx_alloc_ok_count;
extern "C" volatile uint32_t g_eth_dbg_rx_alloc_err_count;
extern "C" volatile uint32_t g_eth_dbg_rx_read_nonnull_count;
extern "C" volatile uint32_t g_eth_dbg_rx_read_null_count;
extern "C" volatile uint32_t g_eth_dbg_rx_link_cb_count;
extern "C" volatile uint32_t g_eth_dbg_tx_cplt_count;
extern "C" volatile uint32_t g_eth_dbg_dma_csr_last;
extern "C" volatile uint32_t g_eth_dbg_dma_cier_last;
extern "C" volatile uint32_t g_eth_dbg_mac_ier_last;
extern "C" volatile uint32_t g_eth_dbg_mac_isr_last;
extern "C" volatile uint32_t g_eth_dbg_nvic_iser_eth;
extern "C" volatile uint32_t g_eth_dbg_nvic_ispr_eth;
extern "C" volatile uint32_t g_eth_dbg_nvic_force_count;
extern "C" volatile uint32_t g_eth_dbg_nvic_iser_readback;
extern "C" volatile uint32_t g_eth_dbg_start_it_dmacier_last;
extern "C" volatile uint32_t g_eth_dbg_start_it_macier_last;
extern "C" volatile uint32_t g_eth_dbg_irq_dmacsr_last;
extern "C" volatile uint32_t g_eth_dbg_irq_dmacier_last;
extern "C" volatile uint32_t g_eth_dbg_irq_macisr_last;
extern "C" volatile uint32_t g_eth_dbg_irq_macier_last;
extern "C" volatile uint32_t g_eth_dbg_tx_attempt_count;
extern "C" volatile uint32_t g_eth_dbg_tx_hal_ok_count;
extern "C" volatile uint32_t g_eth_dbg_tx_hal_busy_count;
extern "C" volatile uint32_t g_eth_dbg_tx_hal_err_count;
extern "C" volatile int32_t g_eth_dbg_phy_link_state_last;
extern "C" volatile uint32_t g_eth_dbg_start_it_count;
extern "C" volatile uint32_t g_eth_dbg_dhcp_start_count;
extern "C" volatile uint32_t g_eth_dbg_dhcp_start_ok_count;
extern "C" volatile uint32_t g_eth_dbg_dhcp_start_err_count;
extern "C" volatile int32_t g_eth_dbg_dhcp_start_last_err;
extern "C" volatile uint32_t g_eth_dbg_dhcp_bound_count;
extern "C" volatile uint32_t g_eth_dbg_dhcp_last_supplied;
extern "C" volatile uint32_t g_eth_dbg_arp_announce_count;
extern "C" volatile uint32_t g_eth_dbg_arp_announce_ok_count;
extern "C" volatile uint32_t g_eth_dbg_arp_announce_err_count;
extern "C" volatile int32_t g_eth_dbg_arp_announce_last_err;
extern "C" volatile uint32_t g_eth_dbg_phy_reg_bmcr;
extern "C" volatile uint32_t g_eth_dbg_phy_reg_bsr;
extern "C" volatile uint32_t g_eth_dbg_phy_reg_scsr;
extern "C" volatile uint32_t g_eth_dbg_phy_reg_read_count;
extern "C" volatile uint32_t g_eth_dbg_phy_reg_read_err_count;
#endif

#if OPTION_DISPLAY

#include <assert.h>
#include <math.h>
#include <stdio.h>

#if defined(EEZ_PLATFORM_STM32) && defined(EEZ_BB3_PLUS_PORTING)
#include <main.h>
#include <iwdg.h>
#endif

#if defined(EEZ_PLATFORM_STM32)
#include <nema_graphics.h>
#include <nema_cmdlist.h>
#include <nema_blender.h>
#include <nema_vg.h>
#include <tsi_malloc.h>
#endif

#include <bb3/system.h>
#include <eez/core/alloc.h>
#include <eez/core/util.h>
#include <bb3/index.h>
#include <bb3/file_type.h>
#include <bb3/scripting/scripting.h>
#include <bb3/memory.h>
#include <bb3/hmi.h>
#include <bb3/uart.h>
#include <bb3/usb.h>
#include <bb3/function_generator.h>

#include <bb3/fs_driver.h>

#include <eez/gui/gui.h>
#include <eez/gui/widgets/containers/container.h>
#include <eez/gui/widgets/yt_graph.h>

#if OPTION_FAN
#include <bb3/aux_ps/fan.h>
#endif

#include <bb3/bp3c/flash_slave.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/calibration.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/dlog_record.h>
#include <bb3/psu/dlog_view.h>
#if OPTION_ENCODER
#include <bb3/mcu/encoder.h>
#endif
#include <bb3/mcu/battery.h>
#if OPTION_ETHERNET
#include <bb3/psu/ethernet_scpi.h>
#include <bb3/mqtt.h>
#endif
#include <bb3/psu/event_queue.h>
#include <bb3/psu/list_program.h>
#include <bb3/psu/ramp.h>
#include <bb3/psu/serial_psu.h>
#include <bb3/psu/temperature.h>
#include <bb3/psu/trigger.h>
#include <bb3/psu/ontime.h>
#include <bb3/psu/sd_card.h>
#include <bb3/psu/ntp.h>

#include <bb3/psu/gui/psu.h>
#include <bb3/psu/gui/edit_mode.h>
#include <bb3/psu/gui/file_manager.h>
#include <bb3/psu/gui/keypad.h>
#include <bb3/psu/gui/page_ch_settings.h>
#include <bb3/psu/gui/page_sys_settings.h>
#include <bb3/psu/gui/page_user_profiles.h>
#include <bb3/psu/gui/channel_calibration.h>

#include <bb3/gui/document.h>

#include <eez/gui/nema_hal_stm32.h>

#include <bb3/sysmcu.h>

#include <bb3/platform/stm32/CM5-H7.h>
#include <bb3/dib-generic/dib-bridge-spi.h>

using namespace eez::psu;
using namespace eez::psu::gui;

#if defined(EEZ_PLATFORM_STM32)
extern uint32_t g_RCC_CSR;
#endif

static const char *RPROG_LABEL = "RP";

namespace eez {
namespace gui {

#define ENUM_DEFINITION(NAME) g_enumDefinition_##NAME,
const EnumItem *g_enumDefinitions[] = { 
	ENUM_DEFINITIONS
};
#undef ENUM_DEFINITION

EnumItem g_enumDefinition_CHANNEL_DISPLAY_VALUE[] = {
    { DISPLAY_VALUE_VOLTAGE, "Voltage (V)" },
    { DISPLAY_VALUE_CURRENT, "Current (A)" },
    { DISPLAY_VALUE_POWER, "Power (W)" },
    { 0, 0 }
};

EnumItem g_enumDefinition_CHANNEL_DISPLAY_VALUE_SCALE[] = {
    { DISPLAY_VALUE_SCALE_MAXIMUM, "Maximum" },
    { DISPLAY_VALUE_SCALE_LIMIT, "Limit" },
    { DISPLAY_VALUE_SCALE_AUTO, "Auto" },
    { DISPLAY_VALUE_SCALE_CUSTOM, "Custom" },
    { 0, 0 }
};

EnumItem g_enumDefinition_CHANNEL_TRIGGER_MODE[] = {
    { TRIGGER_MODE_FIXED, "Fixed" },
    { TRIGGER_MODE_LIST, "List" },
    { TRIGGER_MODE_STEP, "Step" },
    { TRIGGER_MODE_FUNCTION_GENERATOR, "Function generator" },
    { 0, 0 } 
};

EnumItem g_enumDefinition_TRIGGER_SOURCE[] = {
    { trigger::SOURCE_BUS, "Bus" },
    { trigger::SOURCE_IMMEDIATE, "Immediate" },
    { trigger::SOURCE_MANUAL, "Manual" },
    { trigger::SOURCE_PIN1, "Pin1" },
    { trigger::SOURCE_PIN2, "Pin2" },
    { 0, 0 }
};

EnumItem g_enumDefinition_CHANNEL_CURRENT_RANGE_SELECTION_MODE[] = {
    { CURRENT_RANGE_SELECTION_USE_BOTH, "Best" },
    { CURRENT_RANGE_SELECTION_ALWAYS_HIGH, "High (5A)" },
    { CURRENT_RANGE_SELECTION_ALWAYS_LOW, "Low (50mA)" },
    { 0, 0 }
};

EnumItem g_enumDefinition_CHANNEL_CURRENT_RANGE[] = {
    { CURRENT_RANGE_HIGH, "High" },
    { CURRENT_RANGE_LOW, "Low" },
    { CURRENT_RANGE_HIGH + 2, "High*" },
    { CURRENT_RANGE_LOW + 2, "Low*" },
    { 0, 0 }
};

EnumItem g_enumDefinition_CHANNEL_TRIGGER_ON_LIST_STOP[] = {
    { TRIGGER_ON_LIST_STOP_OUTPUT_OFF, "Output OFF" },
    { TRIGGER_ON_LIST_STOP_SET_TO_FIRST_STEP, "Set to first step" },
    { TRIGGER_ON_LIST_STOP_SET_TO_LAST_STEP, "Set to last step" },
    { TRIGGER_ON_LIST_STOP_STANDBY, "Standby" },
    { 0, 0 }
};

EnumItem g_enumDefinition_IO_PINS_POLARITY[] = {
    { io_pins::POLARITY_NEGATIVE, "Negative" },
    { io_pins::POLARITY_POSITIVE, "Positive" },
    { 0, 0 }
};

EnumItem g_enumDefinition_IO_PINS_INPUT1_FUNCTION[] = {
    { io_pins::FUNCTION_NONE, "None" },
    { io_pins::FUNCTION_INPUT, "Input" },
    { io_pins::FUNCTION_INHIBIT, "Inhibit" },
    { io_pins::FUNCTION_SYSTRIG, "System trigger", "SysTrig" },
    { io_pins::FUNCTION_UART, "UART RX" },
    { 0, 0 }
};

EnumItem g_enumDefinition_IO_PINS_INPUT1_FUNCTION_WITH_DLOG_TRIGGER[] = {
    { io_pins::FUNCTION_NONE, "None" },
    { io_pins::FUNCTION_INPUT, "Input" },
    { io_pins::FUNCTION_INHIBIT, "Inhibit" },
    { io_pins::FUNCTION_SYSTRIG, "System trigger", "SysTrig" },
    { io_pins::FUNCTION_UART, "UART RX" },
    { io_pins::FUNCTION_DLOGTRIG, "DLOG trigger", "DlogTrig" },
    { 0, 0 }
};

EnumItem g_enumDefinition_IO_PINS_INPUT2_FUNCTION[] = {
    { io_pins::FUNCTION_NONE, "None" },
    { io_pins::FUNCTION_INPUT, "Input" },
    { io_pins::FUNCTION_INHIBIT, "Inhibit" },
    { io_pins::FUNCTION_SYSTRIG, "System trigger", "SysTrig" },
    { 0, 0 }
};

EnumItem g_enumDefinition_IO_PINS_INPUT2_FUNCTION_WITH_DLOG_TRIGGER[] = {
    { io_pins::FUNCTION_NONE, "None" },
    { io_pins::FUNCTION_INPUT, "Input" },
    { io_pins::FUNCTION_INHIBIT, "Inhibit" },
    { io_pins::FUNCTION_SYSTRIG, "System trigger", "SysTrig" },
    { io_pins::FUNCTION_DLOGTRIG, "DLOG trigger", "DlogTrig" },
    { 0, 0 }
};

EnumItem g_enumDefinition_IO_PINS_OUTPUT1_FUNCTION[] = {
    { io_pins::FUNCTION_NONE, "None" },
    { io_pins::FUNCTION_OUTPUT, "Output" },
    { io_pins::FUNCTION_FAULT, "Fault" },
    { io_pins::FUNCTION_ON_COUPLE, "Channel ON couple", "ONcoup" },
    { io_pins::FUNCTION_TOUTPUT, "Trigger output", "Toutput" },
    { io_pins::FUNCTION_UART, "UART TX" },
    { 0, 0 }
};

EnumItem g_enumDefinition_IO_PINS_OUTPUT2_FUNCTION[] = {
    { io_pins::FUNCTION_NONE, "None" },
    { io_pins::FUNCTION_OUTPUT, "Output" },
    { io_pins::FUNCTION_FAULT, "Fault" },
    { io_pins::FUNCTION_ON_COUPLE, "Channel ON couple", "ONcoup" },
    { io_pins::FUNCTION_TOUTPUT, "Trigger output", "Toutput" },
    { io_pins::FUNCTION_PWM, "PWM" },
    { 0, 0 }
};

EnumItem g_enumDefinition_DST_RULE[] = {
    { datetime::DST_RULE_OFF, "Off" },
    { datetime::DST_RULE_EUROPE, "Europe" },
    { datetime::DST_RULE_USA, "USA" },
    { datetime::DST_RULE_AUSTRALIA, "Australia" },
    { 0, 0 }
};

EnumItem g_enumDefinition_DATE_TIME_FORMAT[] = {
    { datetime::FORMAT_DMY_24, "DD-MM-YY 24H" },
    { datetime::FORMAT_MDY_24, "MM-DD-YY 24H" },
    { datetime::FORMAT_DMY_12, "DD-MM-YY 12H" },
    { datetime::FORMAT_MDY_12, "MM-DD-YY 12H" },
    { 0, 0 }
};

EnumItem g_enumDefinition_USER_SWITCH_ACTION[] = {
	{ persist_conf::USER_SWITCH_ACTION_NONE, "None" },
    { persist_conf::USER_SWITCH_ACTION_ENCODER_STEP, "Encoder Step" },
    { persist_conf::USER_SWITCH_ACTION_SCREENSHOT, "Screenshot" },
    { persist_conf::USER_SWITCH_ACTION_MANUAL_TRIGGER, "Manual Trigger" },
    { persist_conf::USER_SWITCH_ACTION_OUTPUT_ENABLE, "Output Enable" },
    { persist_conf::USER_SWITCH_ACTION_HOME, "Home/Back" },
    { persist_conf::USER_SWITCH_ACTION_INHIBIT, "Inhibit" },
    { persist_conf::USER_SWITCH_ACTION_STANDBY, "Standby" },
    { 0, 0 }
};

EnumItem g_enumDefinition_FILE_MANAGER_SORT_BY[] = {
	{ SORT_FILES_BY_NAME_ASC,  "\xaa Name" },
    { SORT_FILES_BY_NAME_DESC, "\xab Name" },
    { SORT_FILES_BY_SIZE_ASC,  "\xac Size" },
    { SORT_FILES_BY_SIZE_DESC, "\xad Size" },
    { SORT_FILES_BY_TIME_ASC,  "\xae Time" },
    { SORT_FILES_BY_TIME_DESC, "\xaf Time" },
    { 0, 0 }
};

EnumItem g_enumDefinition_QUEUE_FILTER[] = {
	{ event_queue::EVENT_TYPE_DEBUG, "Debug" },
    { event_queue::EVENT_TYPE_INFO, "Info" },
    { event_queue::EVENT_TYPE_WARNING, "Warning" },
    { event_queue::EVENT_TYPE_ERROR, "Error" },
    { 0, 0 }
};

#if defined(EEZ_PLATFORM_SIMULATOR)
EnumItem g_enumDefinition_MODULE_TYPE[] = {
    { MODULE_TYPE_NONE, "None" },
    { MODULE_TYPE_DCP405, "DCP405" },
    { MODULE_TYPE_DCM220, "DCM220" },
    { MODULE_TYPE_DCM224, "DCM224" },
    { MODULE_TYPE_MIO168, "MIO168" },
    { MODULE_TYPE_PREL6, "PREL6" },
    { MODULE_TYPE_SMX46, "SMX46" },
    { MODULE_TYPE_MUX14D, "MUX14D" },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
    { 0, 0 },
};
#else
EnumItem g_enumDefinition_MODULE_TYPE[] = {
    { 0, 0 }
};
#endif

EnumItem g_enumDefinition_DLOG_VIEW_LEGEND_VIEW_OPTION[] = {
    { persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_HIDDEN, "Hidden" },
    { persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_FLOAT, "Float" },
    { persist_conf::DLOG_VIEW_LEGEND_VIEW_OPTION_DOCK, "Dock" },
    { 0, 0 }
};

EnumItem g_enumDefinition_CALIBRATION_VALUE_TYPE_DUAL_RANGE[] = {
    { CALIBRATION_VALUE_U, "Voltage" },
    { CALIBRATION_VALUE_I_LOW_RANGE, "Current [0 - 50 mA]" },
    { CALIBRATION_VALUE_I_HI_RANGE, "Current [0 - 5 A]" },
    { 0, 0 }
};

EnumItem g_enumDefinition_CALIBRATION_VALUE_TYPE[] = {
    { CALIBRATION_VALUE_U, "Voltage" },
    { CALIBRATION_VALUE_I_HI_RANGE, "Current" },
    { 0, 0 }
};

EnumItem g_enumDefinition_USB_MODE[] = {
    { USB_MODE_DISABLED, "Disabled" },
    { USB_MODE_DEVICE, "Device" },
    { USB_MODE_HOST, "Host" },
    { USB_MODE_OTG, "OTG" },
    { 0, 0 }
};

EnumItem g_enumDefinition_USB_DEVICE_CLASS[] = {
    { USB_DEVICE_CLASS_VIRTUAL_COM_PORT, "Virtual COM Port" },
    { USB_DEVICE_CLASS_MASS_STORAGE_CLIENT, "Mass Storage Device" },
    { 0, 0 }
};

EnumItem g_enumDefinition_UART_MODE[] = {
	{ uart::UART_MODE_BUFFER, "Buffer" },
	{ uart::UART_MODE_SCPI, "SCPI" },
	{ uart::UART_MODE_BOOKMARK, "Bookmark" },
	{ 0, 0 }
};

EnumItem g_enumDefinition_UART_BAUD_RATE[] = {
	{ 0, "9600" },
	{ 1, "14400" },
	{ 2, "19200" },
    { 3, "38400" },
    { 4, "57600" },
    { 5, "115200" },
	{ 0, 0 }
};

EnumItem g_enumDefinition_UART_DATA_BITS[] = {
	{ 6, "6" },
	{ 7, "7" },
	{ 8, "8" },
	{ 0, 0 }
};

EnumItem g_enumDefinition_UART_STOP_BITS[] = {
	{ 1, "1" },
	{ 2, "2" },
	{ 0, 0 }
};

EnumItem g_enumDefinition_UART_PARITY[] = {
	{ 0, "None" },
	{ 1, "Even" },
	{ 2, "Odd" },
	{ 0, 0 }
};

////////////////////////////////////////////////////////////////////////////////

Value MakeValue(float value, Unit unit) {
    return Value(value, unit);
}

Value MakeValue(float value, Unit unit, uint16_t options) {
    return Value(value, unit, options);
}

Value MakeStepValuesValue(const StepValues *stepValues) {
    Value value;
    value.type = VALUE_TYPE_STEP_VALUES;
    value.options = 0;
    value.unit = UNIT_UNKNOWN;
    value.pVoidValue = (void *)stepValues;
    return value;
}

Value MakeFloatListValue(float *pFloat) {
    Value value;
    value.type = VALUE_TYPE_FLOAT_LIST;
    value.options = 0;
    value.unit = UNIT_UNKNOWN;
    value.pFloatValue = pFloat;
    return value;
}

Value MakeLessThenMinMessageValue(float float_, const Value &value_) {
    Value value;
    if (value_.getType() == VALUE_TYPE_INT32) {
        value.int32Value = int(float_);
        value.type = VALUE_TYPE_LESS_THEN_MIN_INT;
    } else if (value_.getType() == VALUE_TYPE_TIME_ZONE) {
        value.type = VALUE_TYPE_LESS_THEN_MIN_TIME_ZONE;
    } else {
        value.floatValue = float_;
        value.unit = value_.getUnit();
        value.type = VALUE_TYPE_LESS_THEN_MIN_FLOAT;
    }
    return value;
}

Value MakeGreaterThenMaxMessageValue(float float_, const Value &value_) {
    Value value;
    if (value_.getType() == VALUE_TYPE_INT32) {
        value.int32Value = int(float_);
        value.type = VALUE_TYPE_GREATER_THEN_MAX_INT;
    } else if (value_.getType() == VALUE_TYPE_TIME_ZONE) {
        value.type = VALUE_TYPE_GREATER_THEN_MAX_TIME_ZONE;
    } else {
        value.floatValue = float_;
        value.unit = value_.getUnit();
        value.type = VALUE_TYPE_GREATER_THEN_MAX_FLOAT;
    }
    return value;
}

Value MakeMacAddressValue(uint8_t *macAddress) {
    Value value;
    value.type = VALUE_TYPE_MAC_ADDRESS;
    value.puint8Value = macAddress;
    return value;
}

Value MakeFirmwareVersionValue(uint8_t majorVersion, uint8_t minorVersion) {
    Value value;
    value.type = VALUE_TYPE_FIRMWARE_VERSION;
    value.uint16Value = (majorVersion << 8) | minorVersion;
    return value;
}

Value MakeScpiErrorValue(int16_t errorCode) {
    Value value;
    value.pairOfInt16Value.first = errorCode;
    value.pairOfInt16Value.second = g_errorPowerChannelIndex;
    g_errorPowerChannelIndex = -1;
    value.type = VALUE_TYPE_SCPI_ERROR;
    return value;
}

Value MakeLogEventMessageValue(int16_t eventId, int powerChannelIndex) {
    Value value;
    value.pairOfInt16Value.first = eventId;
    value.pairOfInt16Value.second = powerChannelIndex;
    value.type = VALUE_TYPE_LOG_EVENT_MESSAGE;
    return value;
}

////////////////////////////////////////////////////////////////////////////////

void printTime(double time, char *text, int count) {
    unsigned int d = (unsigned int)floor(time / (24 * 3600));
    time -= d * (24 * 3600);
    
    unsigned int h = (unsigned int)floor(time / 3600);
    time -= h * 3600;
    
    unsigned int m = (unsigned int)floor(time / 60);
    time -= m * 60;
    
    float s = (float)(floor(time * 1000) / 1000);

    if (d > 0) {
        if (h > 0) {
            snprintf(text, count, "%ud %uh", d, h);
        } else if (m > 0) {
            snprintf(text, count, "%ud %um", d, m);
        } else {
            snprintf(text, count, "%ud %ds", d, (unsigned int)floor(s));
        }
    } else if (h > 0) {
        if (m > 0) {
            snprintf(text, count, "%uh %um", h, m);
        } else {
            snprintf(text, count, "%uh %ds", h, (unsigned int)floor(s));
        }
    } else if (m > 0) {
        snprintf(text, count, "%um %us", m, (unsigned int)floor(s));
    } else {
        snprintf(text, count, "%gs", s);
    }
}

void printTime(uint32_t time, char *text, int count) {
    printTime((double)time, text, count);
}

} // gui

////////////////////////////////////////////////////////////////////////////////

bool compare_PASSWORD_value(const Value &a, const Value &b) {
    return strlen(a.getString()) == strlen(b.getString());
}

void PASSWORD_value_to_text(const Value &value, char *text, int count) {
    size_t i;
    size_t end = MIN(strlen(value.getString()), (size_t)count);
    for (i = 0; i < end; i++) {
        text[i] = '*';
    }
    text[i] = 0;
}

const char *PASSWORD_value_type_name(const Value &value) {
    return "internal";
}

bool compare_PERCENTAGE_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void PERCENTAGE_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count - 1, "%d%%", value.getInt());
    text[count - 1] = 0;
}

const char *PERCENTAGE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SIZE_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void SIZE_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count - 1, "%u", (unsigned int)value.getUInt32());
    text[count - 1] = 0;
}

const char *SIZE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_TIME_SECONDS_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void TIME_SECONDS_value_to_text(const Value &value, char *text, int count) {
    uint32_t totalSeconds = (uint32_t)value.getFloat();
    uint32_t hours = totalSeconds / 3600;
    uint32_t totalMinutes = totalSeconds - hours * 3600;
    uint32_t minutes = totalMinutes / 60;
    uint32_t seconds = totalMinutes % 60;
    snprintf(text, count - 1, "%02d:%02d:%02d", (int)hours, (int)minutes, (int)seconds);
    text[count - 1] = 0;
}

const char *TIME_SECONDS_value_type_name(const Value &value) {
    return "internal";
}

bool compare_LESS_THEN_MIN_FLOAT_value(const Value &a, const Value &b) {
    return a.getUnit() == b.getUnit() && a.getFloat() == b.getFloat();
}

void LESS_THEN_MIN_FLOAT_value_to_text(const Value &value, char *text, int count) {
    char valueText[64];
    MakeValue(value.getFloat(), (Unit)value.getUnit()).toText(valueText, sizeof(valueText));
    snprintf(text, count, "Value is less then %s", valueText);
}

const char *LESS_THEN_MIN_FLOAT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_GREATER_THEN_MAX_FLOAT_value(const Value &a, const Value &b) {
    return a.getUnit() == b.getUnit() && a.getFloat() == b.getFloat();
}

void GREATER_THEN_MAX_FLOAT_value_to_text(const Value &value, char *text, int count) {
    char valueText[64];
    MakeValue(value.getFloat(), (Unit)value.getUnit()).toText(valueText, sizeof(valueText));
    snprintf(text, count, "Value is greater then %s", valueText);
}

const char *GREATER_THEN_MAX_FLOAT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_CHANNEL_LABEL_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void CHANNEL_LABEL_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "Channel %d:", value.getUInt8());
}

const char *CHANNEL_LABEL_value_type_name(const Value &value) {
    return "internal";
}

bool compare_CHANNEL_SHORT_LABEL_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void CHANNEL_SHORT_LABEL_value_to_text(const Value &value, char *text, int count) {
    if (value.getUInt8() < CH_NUM) {
        snprintf(text, count, "Ch%d:", value.getUInt8() + 1);
    } else {
        text[0] = 0;
    }
}

const char *CHANNEL_SHORT_LABEL_value_type_name(const Value &value) {
    return "internal";
}

bool compare_CHANNEL_SHORT_LABEL_WITHOUT_COLUMN_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void CHANNEL_SHORT_LABEL_WITHOUT_COLUMN_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "Ch. %d", value.getUInt8() + 1);
}

const char *CHANNEL_SHORT_LABEL_WITHOUT_COLUMN_value_type_name(const Value &value) {
    return "internal";
}

bool compare_CHANNEL_BOARD_INFO_LABEL_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void CHANNEL_BOARD_INFO_LABEL_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "CH%d board:", value.getInt() + 1);
}

const char *CHANNEL_BOARD_INFO_LABEL_value_type_name(const Value &value) {
    return "internal";
}

bool compare_LESS_THEN_MIN_INT_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void LESS_THEN_MIN_INT_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "Value is less then %d", value.getInt());
}

const char *LESS_THEN_MIN_INT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_LESS_THEN_MIN_TIME_ZONE_value(const Value &a, const Value &b) {
    return true;
}

void LESS_THEN_MIN_TIME_ZONE_value_to_text(const Value &value, char *text, int count) {
    stringCopy(text, count, "Value is less then -12:00");
}

const char *LESS_THEN_MIN_TIME_ZONE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_GREATER_THEN_MAX_INT_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void GREATER_THEN_MAX_INT_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "Value is greater then %d", value.getInt());
}

const char *GREATER_THEN_MAX_INT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_GREATER_THEN_MAX_TIME_ZONE_value(const Value &a, const Value &b) {
    return true;
}

void GREATER_THEN_MAX_TIME_ZONE_value_to_text(const Value &value, char *text, int count) {
    stringCopy(text, count, "Value is greater then +14:00");
}

const char *GREATER_THEN_MAX_TIME_ZONE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_LOG_EVENT_value(const Value &a, const Value &b) {
    return compareEventValues(a, b);
}

void LOG_EVENT_value_to_text(const Value &value, char *text, int count) {
    eventValueToText(value, text, count);
}

const char *LOG_EVENT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_LOG_EVENT_MESSAGE_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void LOG_EVENT_MESSAGE_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, event_queue::getEventMessage(value.getFirstInt16()), value.getSecondInt16() + 1);
}

const char *LOG_EVENT_MESSAGE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_ON_TIME_COUNTER_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void ON_TIME_COUNTER_value_to_text(const Value &value, char *text, int count) {
    ontime::counterToString(text, count, value.getUInt32());
}

const char *ON_TIME_COUNTER_value_type_name(const Value &value) {
    return "internal";
}

bool compare_COUNTDOWN_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void COUNTDOWN_value_to_text(const Value &value, char *text, int count) {
    printTime(value.getUInt32(), text, count);
}

const char *COUNTDOWN_value_type_name(const Value &value) {
    return "internal";
}

bool compare_DATE_DMY_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void DATE_DMY_value_to_text(const Value &value, char *text, int count) {
    int year, month, day, hour, minute, second;
    datetime::breakTime(value.getUInt32(), year, month, day, hour, minute, second);
    snprintf(text, count, "%02d - %02d - %d", day, month, year);
}

const char *DATE_DMY_value_type_name(const Value &value) {
    return "internal";
}

bool compare_DATE_MDY_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void DATE_MDY_value_to_text(const Value &value, char *text, int count) {
    int year, month, day, hour, minute, second;
    datetime::breakTime(value.getUInt32(), year, month, day, hour, minute, second);
    snprintf(text, count, "%02d - %02d - %d", month, day, year);
}

const char *DATE_MDY_value_type_name(const Value &value) {
    return "internal";
}

bool compare_YEAR_value(const Value &a, const Value &b) {
    return a.getUInt16() == b.getUInt16();
}

void YEAR_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%d", value.getUInt16());
}

const char *YEAR_value_type_name(const Value &value) {
    return "internal";
}

bool compare_MONTH_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void MONTH_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%02d", value.getUInt8());
}

const char *MONTH_value_type_name(const Value &value) {
    return "internal";
}

bool compare_DAY_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void DAY_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%02d", value.getUInt8());
}

const char *DAY_value_type_name(const Value &value) {
    return "internal";
}

bool compare_TIME_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void TIME_value_to_text(const Value &value, char *text, int count) {
    int year, month, day, hour, minute, second;
    datetime::breakTime(value.getUInt32(), year, month, day, hour, minute, second);
    snprintf(text, count, "%02d : %02d : %02d", hour, minute, second);
}

const char *TIME_value_type_name(const Value &value) {
    return "internal";
}

bool compare_TIME12_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void TIME12_value_to_text(const Value &value, char *text, int count) {
    int year, month, day, hour, minute, second;
    datetime::breakTime(value.getUInt32(), year, month, day, hour, minute, second);
    bool am;
    datetime::convertTime24to12(hour, am);
    snprintf(text, count, "%02d : %02d : %02d %s", hour, minute, second, am ? "AM" : "PM");
}

const char *TIME12_value_type_name(const Value &value) {
    return "internal";
}

bool compare_HOUR_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void HOUR_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%02d", value.getUInt8());
}

const char *HOUR_value_type_name(const Value &value) {
    return "internal";
}

bool compare_MINUTE_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void MINUTE_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%02d", value.getUInt8());
}

const char *MINUTE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SECOND_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void SECOND_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%02d", value.getUInt8());
}

const char *SECOND_value_type_name(const Value &value) {
    return "internal";
}

bool compare_USER_PROFILE_LABEL_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void USER_PROFILE_LABEL_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "[ %d ]", value.getInt());
}

const char *USER_PROFILE_LABEL_value_type_name(const Value &value) {
    return "internal";
}

bool compare_USER_PROFILE_REMARK_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void USER_PROFILE_REMARK_value_to_text(const Value &value, char *text, int count) {
    profile::getName(value.getInt(), text, count);
}

const char *USER_PROFILE_REMARK_value_type_name(const Value &value) {
    return "internal";
}

bool compare_EDIT_INFO_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void EDIT_INFO_value_to_text(const Value &value, char *text, int count) {
    edit_mode::getInfoText(text, count);
}

const char *EDIT_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_MAC_ADDRESS_value(const Value &a, const Value &b) {
    return memcmp(a.getPUint8(), b.getPUint8(), 6) == 0;
}

void MAC_ADDRESS_value_to_text(const Value &value, char *text, int count) {
    macAddressToString(value.getPUint8(), text);
}

const char *MAC_ADDRESS_value_type_name(const Value &value) {
    return "internal";
}

bool compare_PORT_value(const Value &a, const Value &b) {
    return a.getUInt16() == b.getUInt16();
}

void PORT_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%d", value.getUInt16());
}

const char *PORT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_TEXT_MESSAGE_value(const Value &a, const Value &b) {
    return a.getUInt8() == b.getUInt8();
}

void TEXT_MESSAGE_value_to_text(const Value &value, char *text, int count) {
    stringCopy(text, count, getTextMessage());
}

const char *TEXT_MESSAGE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_STEP_VALUES_value(const Value &a, const Value &b) {
    const StepValues *aStepValues = getStepValues(a);
    const StepValues *bStepValues = getStepValues(b);

    if (aStepValues->unit != bStepValues->unit) {
        return false;
    }

    if (aStepValues->count != bStepValues->count) {
        return false;
    }

    for (int i = 0; i < aStepValues->count; i++) {
        if (aStepValues->values[i] != bStepValues->values[i]) {
            return false;
        }
    }

    return true;
}

void STEP_VALUES_value_to_text(const Value &value, char *text, int count) {
}

const char *STEP_VALUES_value_type_name(const Value &value) {
    return "internal";
}

bool compare_FLOAT_LIST_value(const Value &a, const Value &b) {
    return a.getFloatList() == b.getFloatList();
}

void FLOAT_LIST_value_to_text(const Value &value, char *text, int count) {
}

const char *FLOAT_LIST_value_type_name(const Value &value) {
    return "internal";
}

bool compare_CHANNEL_TITLE_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt() && a.getOptions() == b.getOptions();
}

void CHANNEL_TITLE_value_to_text(const Value &value, char *text, int count) {
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(value.getInt(), slotIndex, subchannelIndex);
    if (channel_dispatcher::isTrackingEnabled(ChannelAddress{slotIndex, subchannelIndex})) {
        snprintf(text, count, "\xA2 %s", channel_dispatcher::getChannelLabelOrDefault(ChannelAddress{slotIndex, subchannelIndex}));
    } else {
        snprintf(text, count, "%s", channel_dispatcher::getChannelLabelOrDefault(ChannelAddress{slotIndex, subchannelIndex}));
    }
}

const char *CHANNEL_TITLE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_CHANNEL_SHORT_TITLE_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt() && a.getOptions() == b.getOptions();
}

void CHANNEL_SHORT_TITLE_value_to_text(const Value &value, char *text, int count) {
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(value.getInt(), slotIndex, subchannelIndex);
    if (channel_dispatcher::isTrackingEnabled(ChannelAddress{slotIndex, subchannelIndex})) {
        snprintf(text, count, "\xA2");
    } else {
        snprintf(text, count, "#%d", value.getInt() + 1);
    }
}

const char *CHANNEL_SHORT_TITLE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_CHANNEL_SHORT_TITLE_WITHOUT_TRACKING_ICON_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void CHANNEL_SHORT_TITLE_WITHOUT_TRACKING_ICON_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "#%d", value.getInt() + 1);
}

const char *CHANNEL_SHORT_TITLE_WITHOUT_TRACKING_ICON_value_type_name(const Value &value) {
    return "internal";
}

bool compare_CHANNEL_LONG_TITLE_value(const Value &a, const Value &b) {
    int aSlotIndex, aSubchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(a.getInt(), aSlotIndex, aSubchannelIndex);
    int bSlotIndex, bSubchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(b.getInt(), bSlotIndex, bSubchannelIndex);
    return a.getInt() == b.getInt() && channel_dispatcher::isTrackingEnabled(ChannelAddress{aSlotIndex, aSubchannelIndex}) == channel_dispatcher::isTrackingEnabled(ChannelAddress{bSlotIndex, bSubchannelIndex});
}

void CHANNEL_LONG_TITLE_value_to_text(const Value &value, char *text, int count) {
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(value.getInt(), slotIndex, subchannelIndex);
    auto moduleRevision = channel_dispatcher::getModuleRevision(slotIndex);
    auto channelParams = channel_dispatcher::getChannelParams(ChannelAddress{slotIndex, subchannelIndex});
    if (channel_dispatcher::isTrackingEnabled(ChannelAddress{slotIndex, subchannelIndex})) {
        snprintf(text, count, "\xA2 %s: %dV/%dA, R%dB%d", channel_dispatcher::getChannelLabelOrDefault(ChannelAddress{slotIndex, subchannelIndex}),
            (int)floor(channelParams->U_MAX), (int)floor(channelParams->I_MAX),
            (int)(moduleRevision >> 8), (int)(moduleRevision & 0xFF));
    } else {
        snprintf(text, count, "%s: %dV/%dA, R%dB%d", channel_dispatcher::getChannelLabelOrDefault(ChannelAddress{slotIndex, subchannelIndex}),
            (int)floor(channelParams->U_MAX), (int)floor(channelParams->I_MAX),
            (int)(moduleRevision >> 8), (int)(moduleRevision & 0xFF));
    }
}

const char *CHANNEL_LONG_TITLE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_CHANNEL_ID_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void CHANNEL_ID_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%d%02d", (int)value.getFirstUInt16() + 1, (int)value.getSecondUInt16() + 1);
}

const char *CHANNEL_ID_value_type_name(const Value &value) {
    return "internal";
}

bool compare_DLOG_VALUE_LABEL_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void DLOG_VALUE_LABEL_value_to_text(const Value &value, char *text, int count) {
    dlog_view::getLabel(dlog_view::getRecording(), value.getInt(), text, count);
}

const char *DLOG_VALUE_LABEL_value_type_name(const Value &value) {
    return "internal";
}

bool compare_FIRMWARE_VERSION_value(const Value &a, const Value &b) {
    return a.getUInt16() == b.getUInt16();
}

void FIRMWARE_VERSION_value_to_text(const Value &value, char *text, int count) {
    uint8_t majorVersion = value.getUInt16() >> 8;
    uint8_t minorVersion = value.getUInt16() & 0xFF;
    snprintf(text, count, "%d.%d", (int)majorVersion, (int)minorVersion);
}

const char *FIRMWARE_VERSION_value_type_name(const Value &value) {
    return "internal";
}

static double g_savedCurrentTime;

bool compare_DLOG_CURRENT_TIME_value(const Value &a, const Value &b) {
    double currentTime = dlog_record::getCurrentTime();
    bool result = g_savedCurrentTime == currentTime;
    g_savedCurrentTime = currentTime;
    return result;
}

void DLOG_CURRENT_TIME_value_to_text(const Value &value, char *text, int count) {
    printTime(g_savedCurrentTime, text, count);
}

const char *DLOG_CURRENT_TIME_value_type_name(const Value &value) {
    return "internal";
}

bool compare_FILE_LENGTH_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void FILE_LENGTH_value_to_text(const Value &value, char *text, int count) {
    formatBytes(value.getUInt32(), text, count);
}

const char *FILE_LENGTH_value_type_name(const Value &value) {
    return "internal";
}

bool compare_FILE_DATE_TIME_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void FILE_DATE_TIME_value_to_text(const Value &value, char *text, int count) {
    int year, month, day, hour, minute, second;
    datetime::breakTime(value.getUInt32(), year, month, day, hour, minute, second);

    int yearNow, monthNow, dayNow, hourNow, minuteNow, secondNow;
    datetime::breakTime(datetime::now(), yearNow, monthNow, dayNow, hourNow, minuteNow, secondNow);

    if (yearNow == year && monthNow == month && dayNow == day) {
        if (persist_conf::devConf.dateTimeFormat == datetime::FORMAT_DMY_24 || persist_conf::devConf.dateTimeFormat == datetime::FORMAT_MDY_24) {
            snprintf(text, count, "%02d:%02d:%02d", hour, minute, second);
        } else {
            bool am;
            datetime::convertTime24to12(hour, am);
            snprintf(text, count, "%02d:%02d:%02d %s", hour, minute, second, am ? "AM" : "PM");
        }
    } else {
        if (persist_conf::devConf.dateTimeFormat == datetime::FORMAT_DMY_24 || persist_conf::devConf.dateTimeFormat == datetime::FORMAT_DMY_12) {
            snprintf(text, count, "%02d-%02d-%02d", day, month, year % 100);
        } else {
            snprintf(text, count, "%02d-%02d-%02d", month, day, year % 100);
        }
    }
}

const char *FILE_DATE_TIME_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SLOT_INDEX_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void SLOT_INDEX_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "Slot #%d:", value.getInt() + 1);
}

const char *SLOT_INDEX_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SLOT_INFO_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void SLOT_INFO_value_to_text(const Value &value, char *text, int count) {
    int slotIndex = value.getInt();
    if (channel_dispatcher::getModuleType(slotIndex) != MODULE_TYPE_NONE) {
        auto moduleRevision = channel_dispatcher::getModuleRevision(slotIndex);
        snprintf(text, count, "%s R%dB%d", channel_dispatcher::getModuleName(slotIndex), (int)(moduleRevision >> 8), (int)(moduleRevision & 0xFF));
    } else {
        stringCopy(text, count, "Not installed");
    }
}

const char *SLOT_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SLOT_INFO_WITH_FW_VER_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void SLOT_INFO_WITH_FW_VER_value_to_text(const Value &value, char *text, int count) {
    int slotIndex = value.getInt() & 0xFF;
    if (channel_dispatcher::getModuleType(slotIndex) != MODULE_TYPE_NONE) {
        auto moduleName = channel_dispatcher::getModuleName(slotIndex);
        auto moduleRevision = channel_dispatcher::getModuleRevision(slotIndex);
        auto firmwareMajorVersion = channel_dispatcher::getFirmwareMajorVersion(slotIndex);
        auto firmwareMinorVersion = channel_dispatcher::getFirmwareMinorVersion(slotIndex);
        if (channel_dispatcher::isFirmwareVersionAcquired(slotIndex) && (firmwareMajorVersion != 0 || firmwareMinorVersion != 0)) {
            snprintf(text, count, "%s R%dB%d v%d.%d", moduleName, (int)(moduleRevision >> 8), (int)(moduleRevision & 0xFF), firmwareMajorVersion, firmwareMinorVersion);
        } else if (channel_dispatcher::isFirmwareBasedModule(slotIndex) && channel_dispatcher::isFirmwareVersionAcquired(slotIndex)) {
            snprintf(text, count, "%s R%dB%d ---", moduleName, (int)(moduleRevision >> 8), (int)(moduleRevision & 0xFF));
        } else {
            snprintf(text, count, "%s R%dB%d", moduleName, (int)(moduleRevision >> 8), (int)(moduleRevision & 0xFF));
        }
    } else {
        stringCopy(text, count, "Not installed");
    }
}

const char *SLOT_INFO_WITH_FW_VER_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SLOT_TITLE_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void SLOT_TITLE_value_to_text(const Value &value, char *text, int count) {
    int slotIndex = value.getInt() & 0xFF;
    snprintf(text, count, "%s #%d", channel_dispatcher::getLabelOrDefault(slotIndex), slotIndex + 1);
}

const char *SLOT_TITLE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SLOT_TITLE_DEF_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void SLOT_TITLE_DEF_value_to_text(const Value &value, char *text, int count) {
    int slotIndex = value.getInt();
    snprintf(text, count, "%s", channel_dispatcher::getLabelOrDefault(slotIndex));
}

const char *SLOT_TITLE_DEF_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SLOT_TITLE_MAX_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void SLOT_TITLE_MAX_value_to_text(const Value &value, char *text, int count) {
    int slotIndex = value.getInt();
    snprintf(text, count, "%s #%d", channel_dispatcher::getLabelOrDefault(slotIndex), slotIndex + 1);
}

const char *SLOT_TITLE_MAX_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SLOT_TITLE_SETTINGS_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void SLOT_TITLE_SETTINGS_value_to_text(const Value &value, char *text, int count) {
    int slotIndex = value.getInt() & 0xFF;
    int powerChannelIndex = value.getInt() >> 8;
    if (powerChannelIndex != -1) {
        int chSlotIndex, chSubchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(powerChannelIndex, chSlotIndex, chSubchannelIndex);
        snprintf(text, count, "%s:", channel_dispatcher::getChannelLabelOrDefault(ChannelAddress{chSlotIndex, chSubchannelIndex}));
    } else {
        snprintf(text, count, "%s #%d:", channel_dispatcher::getLabelOrDefault(slotIndex), slotIndex + 1);
    }
}

const char *SLOT_TITLE_SETTINGS_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SLOT_SHORT_TITLE_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void SLOT_SHORT_TITLE_value_to_text(const Value &value, char *text, int count) {
    int slotIndex = value.getInt() & 0xFF;
    snprintf(text, count, "#%d", slotIndex + 1);
}

const char *SLOT_SHORT_TITLE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_MASTER_INFO_value(const Value &a, const Value &b) {
    return true;
}

void MASTER_INFO_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%s R%dB%d", MCU_NAME, 1, 1);
}

const char *MASTER_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_MASTER_INFO_WITH_FW_VER_value(const Value &a, const Value &b) {
    return true;
}

void MASTER_INFO_WITH_FW_VER_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "%s R%dB%d v%s", MCU_NAME, 1, 1, MCU_FIRMWARE);
}

const char *MASTER_INFO_WITH_FW_VER_value_type_name(const Value &value) {
    return "internal";
}

bool compare_TEST_RESULT_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void TEST_RESULT_value_to_text(const Value &value, char *text, int count) {
    TestResult testResult = (TestResult)value.getInt();
    if (testResult == TEST_FAILED) {
        stringCopy(text, count, "Failed");
    } else if (testResult == TEST_OK) {
        stringCopy(text, count, "OK");
    } else if (testResult == TEST_CONNECTING) {
        stringCopy(text, count, "Connecting");
    } else if (testResult == TEST_SKIPPED) {
        stringCopy(text, count, "Skipped");
    } else if (testResult == TEST_WARNING) {
        stringCopy(text, count, "Warning");
    } else {
        stringCopy(text, count, "");
    }
}

const char *TEST_RESULT_value_type_name(const Value &value) {
    return "internal";
}

bool compare_SCPI_ERROR_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void SCPI_ERROR_value_to_text(const Value &value, char *text, int count) {
    const char *scpiErrorMessage = SCPI_ErrorTranslate(value.getFirstInt16());
    if (value.getSecondInt16() != -1) {
        snprintf(text, count, "Ch%d: %s", value.getSecondInt16() + 1, scpiErrorMessage);
    } else {
        snprintf(text, count, "%s", scpiErrorMessage);
    }
}

const char *SCPI_ERROR_value_type_name(const Value &value) {
    return "internal";
}

bool compare_STORAGE_INFO_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void STORAGE_INFO_value_to_text(const Value &value, char *text, int count) {
    int diskDriveIndex = value.getUInt32() & 0xFFFF;

    uint64_t usedSpace;
    uint64_t freeSpace;
    if (sd_card::getInfo(diskDriveIndex, usedSpace, freeSpace, true)) { // "true" means get storage info from cache
        auto totalSpace = usedSpace + freeSpace;

        formatBytes(freeSpace, text, count -1);
        auto n = strlen(text);
        auto countLeft = count - n - 1;
        if (countLeft > 0) {
            auto percent = (int)floor(100.0 * freeSpace / totalSpace);
            snprintf(text + n, countLeft, " (%d%%) free of ", percent);
            text[count - 1] = 0;
            n = strlen(text);
            countLeft = count - n - 1;
            if (countLeft > 0) {
                formatBytes(totalSpace, text + n, countLeft);
            }
        }
    } else {
        stringCopy(text, count, "Calculating storage info...");
    }
}

const char *STORAGE_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_FOLDER_INFO_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void FOLDER_INFO_value_to_text(const Value &value, char *text, int count) {
    if (value.getUInt32() == 1) {
        stringCopy(text, count, "1 item");
    } else {
        snprintf(text, count, "%u items ", (unsigned int)value.getUInt32());
    }
}

const char *FOLDER_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_MODULE_SERIAL_INFO_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void MODULE_SERIAL_INFO_value_to_text(const Value &value, char *text, int count) {
    getModuleSerialInfo(value.getInt(), text);
}

const char *MODULE_SERIAL_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_CALIBRATION_VALUE_TYPE_INFO_value(const Value &a, const Value &b) {
    return true;
}

void CALIBRATION_VALUE_TYPE_INFO_value_to_text(const Value &value, char *text, int count) {
    getCalibrationValueTypeInfo(text, count);
}

const char *CALIBRATION_VALUE_TYPE_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_CALIBRATION_POINT_INFO_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void CALIBRATION_POINT_INFO_value_to_text(const Value &value, char *text, int count) {
    int currentPointIndex = value.getFirstInt16();
    int numPoints = value.getSecondInt16();

    if (currentPointIndex != -1) {
        snprintf(text, count, "%d of %d", currentPointIndex + 1, numPoints);
    } else {
        if (numPoints == 1) {
            stringCopy(text, count, "1 point");
        } else {
            snprintf(text, count, "%d points", numPoints);
        }
    }
}

const char *CALIBRATION_POINT_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_ZOOM_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void ZOOM_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "\xb8 x%d", value.getInt());
}

const char *ZOOM_value_type_name(const Value &value) {
    return "internal";
}

bool compare_NUM_SELECTED_value(const Value &a, const Value &b) {
	return a.getUInt32() == b.getUInt32();
}

void NUM_SELECTED_value_to_text(const Value &value, char *text, int count) {
	snprintf(text, count, "%d of %d selected", (int)value.getFirstUInt16(), (int)value.getSecondUInt16());
}

const char *NUM_SELECTED_value_type_name(const Value &value) {
    return "internal";
}

bool compare_CURRENT_DIRECTORY_TITLE_value(const Value &a, const Value &b) {
    return a.getUInt32() == b.getUInt32();
}

void CURRENT_DIRECTORY_TITLE_value_to_text(const Value &value, char *text, int count) {
	file_manager::getCurrentDirectoryTitle(text, count);
}

const char *CURRENT_DIRECTORY_TITLE_value_type_name(const Value &value) {
    return "internal";
}

bool compare_MASS_STORAGE_DEVICE_LABEL_value(const Value &a, const Value &b) {
    return a.getInt() == b.getInt();
}

void MASS_STORAGE_DEVICE_LABEL_value_to_text(const Value &value, char *text, int count) {
	int massStorageDevice = value.getInt();
	if (massStorageDevice == 0) {
		stringCopy(text, count, "Master (0:)");
	} else {
		int slotIndex = massStorageDevice - 1;
		snprintf(text, count, "%s (%d:)", channel_dispatcher::getLabelOrDefault(slotIndex), massStorageDevice);
	}
}

const char *MASS_STORAGE_DEVICE_LABEL_value_type_name(const Value &value) {
    return "internal";
}

bool compare_OCP_TRIP_LEVEL_INFO_value(const Value &a, const Value &b) {
    return a.getFloat() == b.getFloat();
}

void OCP_TRIP_LEVEL_INFO_value_to_text(const Value &value, char *text, int count) {
    snprintf(text, count, "Trip level = %g%% of Iset", value.getFloat());
}

const char *OCP_TRIP_LEVEL_INFO_value_type_name(const Value &value) {
    return "internal";
}

bool compare_AUTO_START_SCRIPT_CONFIRMATION_MESSAGE_value(const Value &a, const Value &b) {
	return a.getInt() == b.getInt();
}

void AUTO_START_SCRIPT_CONFIRMATION_MESSAGE_value_to_text(const Value &value, char *text, int count) {
	scripting::getAutoStartConfirmationMessage(text, count);
}

const char *AUTO_START_SCRIPT_CONFIRMATION_MESSAGE_value_type_name(const Value &value) {
    return "internal";
}

namespace gui {

static Cursor g_editValueCursor(-1);
static int16_t g_editValueDataId;

void onSetFloatValue(float value) {
    popPage();
	WidgetCursor widgetCursor;
	widgetCursor.cursor = g_editValueCursor;
    set(widgetCursor, g_editValueDataId, MakeValue(value, getUnit(widgetCursor, g_editValueDataId)));
}

void onSetInfinityValue() {
    popPage();
	WidgetCursor widgetCursor;
	widgetCursor.cursor = g_editValueCursor;
	set(widgetCursor, g_editValueDataId, MakeValue(INFINITY, getUnit(widgetCursor, g_editValueDataId)));
}

void onSetUInt16Value(float value) {
    popPage();
	WidgetCursor widgetCursor;
	widgetCursor.cursor = g_editValueCursor;
	set(widgetCursor, g_editValueDataId, Value((uint16_t)value, VALUE_TYPE_UINT16));
}

void onSetStringValue(char *value) {
	WidgetCursor widgetCursor;
	widgetCursor.cursor = g_editValueCursor;
	const char *errMessage = isValidValue(widgetCursor, g_editValueDataId, value);
    if (!errMessage) {
        popPage();
        set(widgetCursor, g_editValueDataId, value);
    } else {
		g_psuAppContext.errorMessage(errMessage);
    }
}

void editValue(int16_t dataId) {
    g_editValueDataId = dataId;
	WidgetCursor widgetCursor;
	widgetCursor.cursor = g_editValueCursor;
	Value value = get(widgetCursor, g_editValueDataId);

    if (value.getType() == VALUE_TYPE_FLOAT) {
        NumericKeypadOptions options;

        options.editValueUnit = value.getUnit();

        options.min = getMin(widgetCursor, g_editValueDataId).getFloat();
		options.enableMinButton();

        auto max = getMax(widgetCursor, g_editValueDataId);
        if (max.getType() != VALUE_TYPE_UNDEFINED) {
            if (isinf(max.getFloat())) {
				options.option1Action = NUMERIC_KEYPAD_OPTION_ACTION_SET_TO_INFINITY_VALUE;
				options.option1ButtonText = INFINITY_SYMBOL;
            } else {
                options.max = max.getFloat();
                options.enableMaxButton();
            }
        }

        auto def = getDef(widgetCursor, g_editValueDataId);
        if (def.getType() != VALUE_TYPE_UNDEFINED) {
            options.def = def.getFloat();
            options.enableDefButton();
        }

        options.flags.signButtonEnabled = options.min < 0;
        options.flags.dotButtonEnabled = true;

        startNumericKeypad(0, value, options, onSetFloatValue, 0, 0);
    } else if (value.getType() == VALUE_TYPE_UINT16) {
        NumericKeypadOptions options;

        options.min = getMin(widgetCursor, g_editValueDataId).getUInt16();
        options.max = getMax(widgetCursor, g_editValueDataId).getUInt16();
        options.def = getDef(widgetCursor, g_editValueDataId).getUInt16();

        options.enableDefButton();

        startNumericKeypad(0, (int)value.getUInt16(), options, onSetUInt16Value, 0, 0);
    } else {
        startTextKeypad(0, value.getString(), 0, getMax(widgetCursor, g_editValueDataId).getUInt32(), value.getType() == VALUE_TYPE_PASSWORD, onSetStringValue, 0);
    }
}

int getSlotView(SlotViewType slotViewType, int slotIndex, Cursor cursor) {
    auto testResult = channel_dispatcher::getTestResult(slotIndex);
    if ((channel_dispatcher::isModuleEnabled(slotIndex) && (testResult == TEST_OK || testResult == TEST_SKIPPED || testResult == TEST_CONNECTING)) || channel_dispatcher::getModuleType(slotIndex) == MODULE_TYPE_NONE) {
        return channel_dispatcher::getSlotView(slotIndex, slotViewType, cursor);
    } else {
        if (slotViewType == SLOT_VIEW_TYPE_DEFAULT || slotViewType == SLOT_VIEW_TYPE_DEFAULT_2COL) {
            int isVert = persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_NUMERIC || persist_conf::devConf.channelsViewMode == CHANNELS_VIEW_MODE_VERT_BAR;        
            return isVert ? PAGE_ID_SLOT_ERROR : PAGE_ID_SLOT_ERROR;
        }

        assert(slotViewType == SLOT_VIEW_TYPE_MAX);
        return PAGE_ID_SLOT_ERROR;
    }
}


////////////////////////////////////////////////////////////////////////////////

void data_channels(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_COUNT) {
        value = CH_NUM;
    } else if (operation == DATA_OPERATION_SELECT) {
        value = Value(g_powerChannel, VALUE_TYPE_POINTER);
        selectChannel(&PowerChannel::get(cursor));
    } else if (operation == DATA_OPERATION_DESELECT) {
        selectChannel((PowerChannel * )value.getVoidPointer());
    }
}

void data_channel_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        value = channel_dispatcher::isChannelOk(ChannelAddress{slotIndex, subchannelIndex}) ? 1 : 0;
    }
}

void data_channel_output_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        value = channel_dispatcher::isOutputEnabled(ChannelAddress{slotIndex, subchannelIndex});
    }
}

void data_channel_is_cc(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        value = channel_dispatcher::getMode(ChannelAddress{slotIndex, subchannelIndex}) == CHANNEL_MODE_CC;
    }
}

void data_channel_is_cv(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : -1);
        if (iChannel != -1) {
            int slotIndex, subchannelIndex;
            channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
            value = channel_dispatcher::getMode(ChannelAddress{slotIndex, subchannelIndex}) == CHANNEL_MODE_CV;
        } else {
            value = channel_dispatcher::isConstantVoltageMode(ChannelAddress{hmi::g_selectedSlotIndex, hmi::g_selectedSubchannelIndex});
        }
    }
}

void data_channel_u_set(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        if (channel_dispatcher::isRemoteProgrammingEnabled(ChannelAddress{slotIndex, subchannelIndex})) {
            value = RPROG_LABEL;
        } else {
            value = MakeValue(channel_dispatcher::getUSet(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
        }
    } else {
        data_channel_u_edit(operation, widgetCursor, value);
    }
}

void data_channel_refresh_rate(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    PowerChannel *powerChannel = cursor >= 0 ? &PowerChannel::get(cursor) : (g_powerChannel ? g_powerChannel : 0);
    if (powerChannel) {
        value = powerChannel->params.MON_REFRESH_RATE_MS;
    } else {
        value = 0;
    }
}

void data_channel_u_mon(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        value = MakeValue(channel_dispatcher::getUMon(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(0, UNIT_VOLT);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(channel_dispatcher::getUMax(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_GET_LIMIT) {
        value = MakeValue(channel_dispatcher::getULimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_GET_COLOR) {
        if (io_pins::isInhibited()/* || channel.getMode() == CHANNEL_MODE_UR*/) {
            value = Value(COLOR_ID_STATUS_WARNING, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_GET_BACKGROUND_COLOR) {
        if (!dlog_record::isIdle() && dlog_record::g_activeRecording.parameters.isDlogItemEnabled(ChannelAddress{slotIndex, subchannelIndex}, DLOG_RESOURCE_TYPE_U)) {
            value = Value(COLOR_ID_DATA_LOGGING, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_GET_ACTIVE_COLOR) {
        if (io_pins::isInhibited()) {
            value = Value(((const Style *)value.getVoidPointer())->backgroundColor, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_GET_ACTIVE_BACKGROUND_COLOR) {
        if (io_pins::isInhibited()) {
            value = Value(((const Style *)value.getVoidPointer())->backgroundColor, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_IS_BLINKING) {
        value = io_pins::isInhibited() ? 1 : 0;
    }
}

void data_channel_u_mon_dac(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        value = MakeValue(channel_dispatcher::getUMonDac(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_GET_BACKGROUND_COLOR) {
        if (!dlog_record::isIdle() && dlog_record::g_activeRecording.parameters.isDlogItemEnabled(ChannelAddress{slotIndex, subchannelIndex}, DLOG_RESOURCE_TYPE_U)) {
            value = Value(COLOR_ID_DATA_LOGGING, VALUE_TYPE_UINT16);
        }
    }
}

void data_channel_u_limit(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        value = MakeValue(channel_dispatcher::getULimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
    }
}

void data_channel_u_edit(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_CHANNEL_U_EDIT;
        if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
            value = g_focusEditValue;
        } else if (focused && getActivePageId() == PAGE_ID_EDIT_MODE_KEYPAD && edit_mode_keypad::g_keypad->isEditing()) {
            data_keypad_text(operation, widgetCursor, value);
        } else {
            if (channel_dispatcher::isRemoteProgrammingEnabled(ChannelAddress{slotIndex, subchannelIndex})) {
                value = RPROG_LABEL;
            } else {
                value = MakeValue(channel_dispatcher::getUSet(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
            }
        }
    } else if (operation == DATA_OPERATION_GET_EDIT_VALUE) {
        value = MakeValue(channel_dispatcher::getUSet(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(channel_dispatcher::getUMin(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(channel_dispatcher::getUMax(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_GET_LIMIT) {
        value = MakeValue(channel_dispatcher::getULimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "Voltage";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_VOLT;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        channel_dispatcher::getVoltageStepValues(ChannelAddress{slotIndex, subchannelIndex}, getStepValues(value), false);
        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        channel_dispatcher::setVoltageEncoderMode(ChannelAddress{slotIndex, subchannelIndex}, (EncoderMode)value.getInt());
    } else if (operation == DATA_OPERATION_SET) {
        int err;
        if (!channel_dispatcher::isVoltageWithinRange(ChannelAddress{slotIndex, subchannelIndex}, value.getFloat())) {
            value = MakeScpiErrorValue(SCPI_ERROR_DATA_OUT_OF_RANGE);
        } else if (channel_dispatcher::isVoltageLimitExceeded(ChannelAddress{slotIndex, subchannelIndex}, value.getFloat())) {
            g_errorPowerChannelIndex = iChannel;
            value = MakeScpiErrorValue(SCPI_ERROR_VOLTAGE_LIMIT_EXCEEDED);
        } else if (channel_dispatcher::isPowerLimitExceeded(ChannelAddress{slotIndex, subchannelIndex}, value.getFloat(), channel_dispatcher::getISet(ChannelAddress{slotIndex, subchannelIndex}), &err)) {
            g_errorPowerChannelIndex = iChannel;
            value = MakeScpiErrorValue(err);
        } else {
            channel_dispatcher::setVoltage(ChannelAddress{slotIndex, subchannelIndex}, value.getFloat());
        }
    }
}

void data_channel_i_set(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        value = MakeValue(channel_dispatcher::getISet(ChannelAddress{slotIndex, subchannelIndex}), UNIT_AMPER);
    } else {
        data_channel_i_edit(operation, widgetCursor, value);
    }
}

void data_channel_i_mon(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        float iMon = channel_dispatcher::getIMon(ChannelAddress{slotIndex, subchannelIndex});
        float iMonMin = channel_dispatcher::getChannelParams(ChannelAddress{slotIndex, subchannelIndex})->I_MON_MIN;
        if (iMon < iMonMin) {
            value = MakeValue(iMonMin, UNIT_AMPER, FLOAT_OPTIONS_LESS_THEN);
        } else {
            value = MakeValue(iMon, UNIT_AMPER);
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(0, UNIT_AMPER);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(channel_dispatcher::getIMax(ChannelAddress{slotIndex, subchannelIndex}), UNIT_AMPER);
    } else if (operation == DATA_OPERATION_GET_LIMIT) {
        value = MakeValue(channel_dispatcher::getILimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_AMPER);
    } else if (operation == DATA_OPERATION_GET_COLOR) {
        if (io_pins::isInhibited()/* || channel.getMode() == CHANNEL_MODE_UR*/) {
            value = Value(COLOR_ID_STATUS_WARNING, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_GET_BACKGROUND_COLOR) {
        if (!dlog_record::isIdle() && dlog_record::g_activeRecording.parameters.isDlogItemEnabled(ChannelAddress{slotIndex, subchannelIndex}, DLOG_RESOURCE_TYPE_I)) {
            value = Value(COLOR_ID_DATA_LOGGING, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_GET_ACTIVE_COLOR) {
        if (io_pins::isInhibited()) {
            value = Value(((const Style *)value.getVoidPointer())->backgroundColor, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_GET_ACTIVE_BACKGROUND_COLOR) {
        if (io_pins::isInhibited()) {
            value = Value(((const Style *)value.getVoidPointer())->backgroundColor, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_IS_BLINKING) {
        value = io_pins::isInhibited() ? 1 : 0;
    } else if (operation == DATA_OPERATION_GET_TEXT_REFRESH_RATE) {
        value = Value(channel_dispatcher::getChannelParams(ChannelAddress{slotIndex, subchannelIndex})->MON_REFRESH_RATE_MS, VALUE_TYPE_UINT32);
    }
}

void data_channel_i_mon_dac(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        value = MakeValue(channel_dispatcher::getIMonDac(ChannelAddress{slotIndex, subchannelIndex}), UNIT_AMPER);
    } else if (operation == DATA_OPERATION_GET_BACKGROUND_COLOR) {
        if (!dlog_record::isIdle() && dlog_record::g_activeRecording.parameters.isDlogItemEnabled(ChannelAddress{slotIndex, subchannelIndex}, DLOG_RESOURCE_TYPE_I)) {
            value = Value(COLOR_ID_DATA_LOGGING, VALUE_TYPE_UINT16);
        }
    }
}

void data_channel_i_limit(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        value = MakeValue(channel_dispatcher::getILimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_AMPER);
    }
}

void data_channel_i_edit(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_CHANNEL_I_EDIT;
        if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
            value = g_focusEditValue;
        } else if (focused && getActivePageId() == PAGE_ID_EDIT_MODE_KEYPAD && edit_mode_keypad::g_keypad->isEditing()) {
            data_keypad_text(operation, widgetCursor, value);
        } else {
            value = MakeValue(channel_dispatcher::getISet(ChannelAddress{slotIndex, subchannelIndex}), UNIT_AMPER);
        }
    } else if (operation == DATA_OPERATION_GET_EDIT_VALUE) {
        value = MakeValue(channel_dispatcher::getISet(ChannelAddress{slotIndex, subchannelIndex}), UNIT_AMPER);
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(channel_dispatcher::getIMin(ChannelAddress{slotIndex, subchannelIndex}), UNIT_AMPER);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(channel_dispatcher::getIMax(ChannelAddress{slotIndex, subchannelIndex}), UNIT_AMPER);
    } else if (operation == DATA_OPERATION_GET_LIMIT) {
        value = MakeValue(channel_dispatcher::getILimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_AMPER);
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "Current";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_AMPER;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        channel_dispatcher::getCurrentStepValues(ChannelAddress{slotIndex, subchannelIndex}, getStepValues(value), false);
        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        channel_dispatcher::setCurrentEncoderMode(ChannelAddress{slotIndex, subchannelIndex}, (EncoderMode)value.getInt());
    } else if (operation == DATA_OPERATION_SET) {
        int err;
        if (!channel_dispatcher::isCurrentWithinRange(ChannelAddress{slotIndex, subchannelIndex}, value.getFloat())) {
            value = MakeScpiErrorValue(SCPI_ERROR_DATA_OUT_OF_RANGE);
        } else if (channel_dispatcher::isCurrentLimitExceeded(ChannelAddress{slotIndex, subchannelIndex}, value.getFloat())) {
            g_errorPowerChannelIndex = iChannel;
            value = MakeScpiErrorValue(SCPI_ERROR_CURRENT_LIMIT_EXCEEDED);
        } else if (channel_dispatcher::isPowerLimitExceeded(ChannelAddress{slotIndex, subchannelIndex}, channel_dispatcher::getUSet(ChannelAddress{slotIndex, subchannelIndex}), value.getFloat(), &err)) {
            g_errorPowerChannelIndex = iChannel;
            value = MakeScpiErrorValue(err);
        } else {
            channel_dispatcher::setCurrent(ChannelAddress{slotIndex, subchannelIndex}, value.getFloat());
        }
    }
}

void data_channel_p_mon(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        auto iMon = channel_dispatcher::getIMon(ChannelAddress{slotIndex, subchannelIndex});
        float iMonMin = channel_dispatcher::getChannelParams(ChannelAddress{slotIndex, subchannelIndex})->I_MON_MIN;
        if (iMon < iMonMin) {
            value = MakeValue(channel_dispatcher::getUMon(ChannelAddress{slotIndex, subchannelIndex}) * iMonMin, UNIT_WATT, FLOAT_OPTIONS_LESS_THEN);
        } else {
            value = MakeValue(channel_dispatcher::getUMon(ChannelAddress{slotIndex, subchannelIndex}) * iMon, UNIT_WATT);
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(0, UNIT_WATT);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(channel_dispatcher::getPowerMaxLimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_WATT);
    } else if (operation == DATA_OPERATION_GET_LIMIT) {
        value = MakeValue(channel_dispatcher::getPowerLimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_WATT);
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_WATT;
    } else if (operation == DATA_OPERATION_GET_COLOR) {
        if (io_pins::isInhibited()/* || channel.getMode() == CHANNEL_MODE_UR*/) {
            value = Value(COLOR_ID_STATUS_WARNING, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_GET_BACKGROUND_COLOR) {
        if (!dlog_record::isIdle() && dlog_record::g_activeRecording.parameters.isDlogItemEnabled(ChannelAddress{slotIndex, subchannelIndex}, DLOG_RESOURCE_TYPE_P)) {
            value = Value(COLOR_ID_DATA_LOGGING, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_GET_ACTIVE_COLOR) {
        if (io_pins::isInhibited()) {
            value = Value(((const Style *)value.getVoidPointer())->backgroundColor, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_GET_ACTIVE_BACKGROUND_COLOR) {
        if (io_pins::isInhibited()) {
            value = Value(((const Style *)value.getVoidPointer())->backgroundColor, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_IS_BLINKING) {
        value = io_pins::isInhibited() ? 1 : 0;
    } else if (operation == DATA_OPERATION_GET_TEXT_REFRESH_RATE) {
        value = Value(channel_dispatcher::getChannelParams(ChannelAddress{slotIndex, subchannelIndex})->MON_REFRESH_RATE_MS, VALUE_TYPE_UINT32);
    }
}

void data_channel_other_value_mon(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (g_focusDataId == DATA_ID_CHANNEL_U_EDIT) {
        data_channel_i_mon(operation, widgetCursor, value);
    } else if (g_focusDataId == DATA_ID_CHANNEL_I_EDIT) {
        data_channel_u_mon(operation, widgetCursor, value);
    }
}

void data_slot_view_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::isMaxView() ? 1 : 0;
    }
}

void data_channels_is_2col_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_isCol2Mode;
    }
}

void data_slot_is_2ch_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
		int slotIndex = hmi::g_selectedSlotIndex;
        auto testResult = channel_dispatcher::getTestResult(slotIndex);
        if (channel_dispatcher::isModuleEnabled(slotIndex) && (testResult == TEST_OK || testResult == TEST_SKIPPED)) {
            value = channel_dispatcher::getNumPowerChannels(hmi::g_selectedSlotIndex) == 2;
        } else {
            value = 0;
        }
    }
}

void data_channels_view_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)persist_conf::devConf.channelsViewMode;
    }
}

void data_channels_view_mode_in_default(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)persist_conf::devConf.channelsViewMode;
    }
}

void data_channels_view_mode_in_max(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)persist_conf::devConf.channelsViewModeInMax;
    }
}

void data_slot_is_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = channel_dispatcher::isModuleEnabled(hmi::g_selectedSlotIndex);
    }
}

void data_slot_is_dcpsupply_module(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = channel_dispatcher::getNumPowerChannels(hmi::g_selectedSlotIndex) > 0;
    }
}

void data_channel_index(PowerChannel &channel, DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_SET_CONTEXT) {
        // save currently selected channel and slot index
        value.pairOfInt16Value.first = g_powerChannelIndex;
        value.pairOfInt16Value.second = hmi::g_selectedSlotIndex;
        value.type = VALUE_TYPE_UINT32;

        selectChannel(&channel);
    } else if (operation == DATA_OPERATION_GET_CONTEXT) {
        value = Value(g_powerChannel, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_GET_CONTEXT_CURSOR) {
        value = channel.powerChannelIndex;
    } else if (operation == DATA_OPERATION_RESTORE_CONTEXT) {
        // restore channel and slot index
        auto powerChannelIndex = value.pairOfInt16Value.first;
        auto slotIndex = value.pairOfInt16Value.second;
        selectChannel(powerChannelIndex != -1 ? &PowerChannel::get(powerChannelIndex) : nullptr);
        hmi::selectSlot(slotIndex);
    }
}

void data_no_channel_index(int slotIndex, DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_SET_CONTEXT) {
        // save currently selected channel and slot index
        value.pairOfInt16Value.first = g_powerChannelIndex;
        value.pairOfInt16Value.second = hmi::g_selectedSlotIndex;
        value.type = VALUE_TYPE_UINT32;

        selectChannel(nullptr);
        hmi::g_selectedSlotIndex = slotIndex;
    } else if (operation == DATA_OPERATION_GET_CONTEXT) {
        value = Value(g_powerChannel, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_GET_CONTEXT_CURSOR) {
        value = slotIndex;
    } else if (operation == DATA_OPERATION_RESTORE_CONTEXT) {
        // restore channel and slot index
        auto powerChannelIndex = value.pairOfInt16Value.first;
        auto slotIndex = value.pairOfInt16Value.second;
        selectChannel(powerChannelIndex != -1 ? &PowerChannel::get(powerChannelIndex) : nullptr);
        hmi::selectSlot(slotIndex);
    }
}

void data_slot_channel_index(int slotIndex, PowerChannel *channel, DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	// TODO without this it crashes when going back from max view to normal view
	if (slotIndex == -1) return;

	auto testResult = channel_dispatcher::getTestResult(slotIndex);
    if (channel && channel_dispatcher::isModuleEnabled(slotIndex) && (testResult == TEST_OK || testResult == TEST_SKIPPED)) {
        data_channel_index(*channel, operation, widgetCursor, value);
    } else {
        data_no_channel_index(slotIndex, operation, widgetCursor, value);
    }
}

void data_slot1_channel_index(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    data_slot_channel_index(g_slotIndexes[0], PowerChannel::getBySlotIndex(ChannelAddress{g_slotIndexes[0]}), operation, widgetCursor, value);
}

void data_slot2_channel_index(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    data_slot_channel_index(g_slotIndexes[1], PowerChannel::getBySlotIndex(ChannelAddress{g_slotIndexes[1]}), operation, widgetCursor, value);
}

void data_slot3_channel_index(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    data_slot_channel_index(g_slotIndexes[2], PowerChannel::getBySlotIndex(ChannelAddress{g_slotIndexes[2]}), operation, widgetCursor, value);
}

void data_slot1_non_mapped_channel_index(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	data_slot_channel_index(0, PowerChannel::getBySlotIndex(ChannelAddress{0}), operation, widgetCursor, value);
}

void data_slot2_non_mapped_channel_index(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	data_slot_channel_index(1, PowerChannel::getBySlotIndex(ChannelAddress{1}), operation, widgetCursor, value);
}

void data_slot3_non_mapped_channel_index(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	data_slot_channel_index(2, PowerChannel::getBySlotIndex(ChannelAddress{2}), operation, widgetCursor, value);
}

void data_slot_max_channel_index(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    int powerChannelIndex = persist_conf::getMaxChannelIndex();
    data_slot_channel_index(persist_conf::getMaxSlotIndex(), powerChannelIndex == -1 ? nullptr : &PowerChannel::get(powerChannelIndex), operation, widgetCursor, value);
}

void data_slot_default_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	if (operation == DATA_OPERATION_GET) {
		value = getSlotView(g_isCol2Mode ? SLOT_VIEW_TYPE_DEFAULT_2COL : SLOT_VIEW_TYPE_DEFAULT, hmi::g_selectedSlotIndex, cursor);
	}
}

void data_slot_max_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = getSlotView(SLOT_VIEW_TYPE_MAX, persist_conf::getMaxSlotIndex(), cursor);
    }
}

void data_channel_display_value1(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    if (iChannel > 0) {
        // TODO
        return;
    }
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    DisplayValue displayValues[2];
    channel_dispatcher::getDisplayValues(ChannelAddress{slotIndex, subchannelIndex}, displayValues);
    if (operation == DATA_OPERATION_GET_DISPLAY_VALUE_RANGE) {
        value = Value(channel_dispatcher::getDisplayValueRange(ChannelAddress{slotIndex, subchannelIndex}, 0), displayValues[0].getUnit());
    } else {
        if (displayValues[0].type == DISPLAY_VALUE_VOLTAGE) {
            data_channel_u_mon(operation, widgetCursor, value);
        } else if (displayValues[0].type == DISPLAY_VALUE_CURRENT) {
            data_channel_i_mon(operation, widgetCursor, value);
        } else if (displayValues[0].type == DISPLAY_VALUE_POWER) {
            data_channel_p_mon(operation, widgetCursor, value);
        }
    }
}

void data_channel_display_value1_set(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        DisplayValue displayValues[2];
        channel_dispatcher::getDisplayValues(ChannelAddress{slotIndex, subchannelIndex}, displayValues);
        if (displayValues[0].type == DISPLAY_VALUE_VOLTAGE) {
            data_channel_u_set(operation, widgetCursor, value);
        } else if (displayValues[0].type == DISPLAY_VALUE_CURRENT) {
            data_channel_i_set(operation, widgetCursor, value);
        } else if (displayValues[0].type == DISPLAY_VALUE_POWER) {
            if (operation == DATA_OPERATION_GET) {
                value = MakeValue(channel_dispatcher::getUSet(ChannelAddress{slotIndex, subchannelIndex}) * channel_dispatcher::getISet(ChannelAddress{slotIndex, subchannelIndex}), UNIT_WATT);
            }
        }
    }
}

void data_channel_display_value1_limit(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        DisplayValue displayValues[2];
        channel_dispatcher::getDisplayValues(ChannelAddress{slotIndex, subchannelIndex}, displayValues);
        if (displayValues[0].type == DISPLAY_VALUE_VOLTAGE) {
            data_channel_u_limit(operation, widgetCursor, value);
        } else if (displayValues[0].type == DISPLAY_VALUE_CURRENT) {
            data_channel_i_limit(operation, widgetCursor, value);
        } else if (displayValues[0].type == DISPLAY_VALUE_POWER) {
            if (operation == DATA_OPERATION_GET) {
                value = MakeValue(channel_dispatcher::getPowerLimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_WATT);
            }
        }
    }
}

void data_channel_display_value1_min(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    PowerChannel *powerChannel = cursor >= 0 ? &PowerChannel::get(cursor) : (g_powerChannel ? g_powerChannel : 0);
    if (powerChannel) {
        DisplayValue displayValues[2];
        channel_dispatcher::getDisplayValues(powerChannel->channelAddress, displayValues);
        if (displayValues[0].type == DISPLAY_VALUE_VOLTAGE) {
            value = MakeValue(channel_dispatcher::getUMin(powerChannel->channelAddress), UNIT_VOLT);
        } else if (displayValues[0].type == DISPLAY_VALUE_CURRENT) {
            value = MakeValue(channel_dispatcher::getIMin(powerChannel->channelAddress), UNIT_AMPER);
        } else if (displayValues[0].type == DISPLAY_VALUE_POWER) {
            value = MakeValue(0, UNIT_WATT);
        }
    }
}

void data_channel_display_value1_max(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    PowerChannel *powerChannel = cursor >= 0 ? &PowerChannel::get(cursor) : (g_powerChannel ? g_powerChannel : 0);
    if (powerChannel) {
        DisplayValue displayValues[2];
        channel_dispatcher::getDisplayValues(powerChannel->channelAddress, displayValues);
        if (displayValues[0].type == DISPLAY_VALUE_VOLTAGE) {
            value = MakeValue(channel_dispatcher::getUMax(powerChannel->channelAddress), UNIT_VOLT);
        } else if (displayValues[0].type == DISPLAY_VALUE_CURRENT) {
            value = MakeValue(channel_dispatcher::getIMax(powerChannel->channelAddress), UNIT_AMPER);
        } else if (displayValues[0].type == DISPLAY_VALUE_POWER) {
            value = MakeValue(channel_dispatcher::getPowerMaxLimit(powerChannel->channelAddress), UNIT_WATT);
        }
    }
}

void data_channel_display_value2(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    DisplayValue displayValues[2];
    channel_dispatcher::getDisplayValues(ChannelAddress{slotIndex, subchannelIndex}, displayValues);
    if (operation == DATA_OPERATION_GET_DISPLAY_VALUE_RANGE) {
        value = Value(channel_dispatcher::getDisplayValueRange(ChannelAddress{slotIndex, subchannelIndex}, 1), displayValues[1].getUnit());
    } else {
        if (displayValues[1].type == DISPLAY_VALUE_VOLTAGE) {
            data_channel_u_mon(operation, widgetCursor, value);
        } else if (displayValues[1].type == DISPLAY_VALUE_CURRENT) {
            data_channel_i_mon(operation, widgetCursor, value);
        } else if (displayValues[1].type == DISPLAY_VALUE_POWER) {
            data_channel_p_mon(operation, widgetCursor, value);
        }
    }
}

void data_channel_display_value2_set(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        DisplayValue displayValues[2];
        channel_dispatcher::getDisplayValues(ChannelAddress{slotIndex, subchannelIndex}, displayValues);
        if (displayValues[1].type == DISPLAY_VALUE_VOLTAGE) {
            data_channel_u_set(operation, widgetCursor, value);
        } else if (displayValues[1].type == DISPLAY_VALUE_CURRENT) {
            data_channel_i_set(operation, widgetCursor, value);
        } else if (displayValues[1].type == DISPLAY_VALUE_POWER) {
            if (operation == DATA_OPERATION_GET) {
                value = MakeValue(channel_dispatcher::getUSet(ChannelAddress{slotIndex, subchannelIndex}) * channel_dispatcher::getISet(ChannelAddress{slotIndex, subchannelIndex}), UNIT_WATT);
            }
        }
    }
}

void data_channel_display_value2_limit(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        DisplayValue displayValues[2];
        channel_dispatcher::getDisplayValues(ChannelAddress{slotIndex, subchannelIndex}, displayValues);
        if (displayValues[1].type == DISPLAY_VALUE_VOLTAGE) {
            data_channel_u_limit(operation, widgetCursor, value);
        } else if (displayValues[1].type == DISPLAY_VALUE_CURRENT) {
            data_channel_i_limit(operation, widgetCursor, value);
        } else if (displayValues[1].type == DISPLAY_VALUE_POWER) {
            if (operation == DATA_OPERATION_GET) {
                value = MakeValue(channel_dispatcher::getPowerLimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_WATT);
            }
        }
    }
}

void data_channel_display_value2_min(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    PowerChannel *powerChannel = cursor >= 0 ? &PowerChannel::get(cursor) : (g_powerChannel ? g_powerChannel : 0);
    if (powerChannel) {
        DisplayValue displayValues[2];
        channel_dispatcher::getDisplayValues(powerChannel->channelAddress, displayValues);
        if (displayValues[1].type == DISPLAY_VALUE_VOLTAGE) {
            value = MakeValue(channel_dispatcher::getUMin(powerChannel->channelAddress), UNIT_VOLT);
        } else if (displayValues[1].type == DISPLAY_VALUE_CURRENT) {
            value = MakeValue(channel_dispatcher::getIMin(powerChannel->channelAddress), UNIT_AMPER);
        } else if (displayValues[1].type == DISPLAY_VALUE_POWER) {
            value = MakeValue(0, UNIT_WATT);
        }
    }
}

void data_channel_display_value2_max(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    PowerChannel *powerChannel = cursor >= 0 ? &PowerChannel::get(cursor) : (g_powerChannel ? g_powerChannel : 0);
    if (powerChannel) {
        DisplayValue displayValues[2];
        channel_dispatcher::getDisplayValues(powerChannel->channelAddress, displayValues);
        if (displayValues[1].type == DISPLAY_VALUE_VOLTAGE) {
            value = MakeValue(channel_dispatcher::getUMax(powerChannel->channelAddress), UNIT_VOLT);
        } else if (displayValues[1].type == DISPLAY_VALUE_CURRENT) {
            value = MakeValue(channel_dispatcher::getIMax(powerChannel->channelAddress), UNIT_AMPER);
        } else if (displayValues[1].type == DISPLAY_VALUE_POWER) {
            value = MakeValue(channel_dispatcher::getPowerMaxLimit(powerChannel->channelAddress), UNIT_WATT);
        }
    }
}
void data_channel_display_value3(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    DisplayValue displayValues[2];
    channel_dispatcher::getDisplayValues(ChannelAddress{slotIndex, subchannelIndex}, displayValues);
    if (displayValues[0].type != DISPLAY_VALUE_VOLTAGE && displayValues[1].type != DISPLAY_VALUE_VOLTAGE) {
        data_channel_u_mon(operation, widgetCursor, value);
    } else if (displayValues[0].type != DISPLAY_VALUE_CURRENT && displayValues[1].type != DISPLAY_VALUE_CURRENT) {
        data_channel_i_mon(operation, widgetCursor, value);
    } else {
        data_channel_p_mon(operation, widgetCursor, value);
    }
}

void data_ovp(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        if (!channel_dispatcher::getOvpState(ChannelAddress{slotIndex, subchannelIndex})) {
            value = 0;
        } else if (!channel_dispatcher::isOvpTripped(ChannelAddress{slotIndex, subchannelIndex})) {
            value = 1;
        } else {
            value = 2;
        }
    }
}

void data_ocp(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        if (!channel_dispatcher::getOcpState(ChannelAddress{slotIndex, subchannelIndex})) {
            value = 0;
        } else if (!channel_dispatcher::isOcpTripped(ChannelAddress{slotIndex, subchannelIndex})) {
            value = 1;
        } else {
            value = 2;
        }
    }
}

void data_opp(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        if (!channel_dispatcher::getOppState(ChannelAddress{slotIndex, subchannelIndex})) {
            value = 0;
        } else if (!channel_dispatcher::isOppTripped(ChannelAddress{slotIndex, subchannelIndex})) {
            value = 1;
        } else {
            value = 2;
        }
    }
}

void data_otp_ch(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        temperature::TempSensorTemperature &tempSensor = temperature::sensors[temp_sensor::CH1 + iChannel];
        if (!tempSensor.isInstalled() || !tempSensor.isTestOK() || !tempSensor.prot_conf.state) {
            value = 0;
        } else if (!channel_dispatcher::isOtpTripped(ChannelAddress{slotIndex, subchannelIndex})) {
            value = 1;
        } else {
            value = 2;
        }
    }
}

void data_otp_aux(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        temperature::TempSensorTemperature &tempSensor = temperature::sensors[temp_sensor::AUX];
        if (!tempSensor.prot_conf.state) {
            value = 0;
        } else if (!tempSensor.isTripped()) {
            value = 1;
        } else {
            value = 2;
        }
    }
}

void data_edit_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = edit_mode::getEditValue();
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = edit_mode::getMin();
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = edit_mode::getMax();
    } else if (operation == DATA_OPERATION_IS_BLINKING) {
        value = !edit_mode::isInteractiveMode() && (edit_mode::getEditValue() != edit_mode::getCurrentValue());
    }
}

void data_edit_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(0, VALUE_TYPE_EDIT_INFO);
    }
}

void data_edit_steps(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    StepValues stepValues;
    edit_mode_step::getStepValues(stepValues);

    if (operation == DATA_OPERATION_GET) {
        value = edit_mode_step::NUM_STEPS - 1 - (edit_mode_step::getStepIndex() % stepValues.count);
    } else if (operation == DATA_OPERATION_COUNT) {
        value = edit_mode_step::NUM_STEPS;
    } else if (operation == DATA_OPERATION_GET_LABEL) {
        edit_mode_step::getStepValues(stepValues);
        value = Value(stepValues.values[edit_mode_step::NUM_STEPS - 1 - cursor], stepValues.unit);
    } else if (operation == DATA_OPERATION_SET) {
        edit_mode_step::setStepIndex(edit_mode_step::NUM_STEPS - 1 - value.getInt());
    }
}

void data_firmware_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static const char FIRMWARE_LABEL[] = "Firmware: ";
        static char firmware_info[sizeof(FIRMWARE_LABEL) - 1 + sizeof(MCU_FIRMWARE) - 1 + 1];

        if (*firmware_info == 0) {
            stringAppendString(firmware_info, sizeof(firmware_info), FIRMWARE_LABEL);
            stringAppendString(firmware_info, sizeof(firmware_info), MCU_FIRMWARE);
        }

        value = firmware_info;
    }
}

void data_channel_off_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = io_pins::isInhibited() ? "INH" : "OFF";
    }
}

void data_channel_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        value = Value(iChannel + 1, VALUE_TYPE_CHANNEL_LABEL);
    }
}

void data_channel_short_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : -1);
        value = Value(iChannel, VALUE_TYPE_CHANNEL_SHORT_LABEL);
    }
}

void data_channel_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        value = Value(iChannel, VALUE_TYPE_CHANNEL_TITLE, channel_dispatcher::isTrackingEnabled(ChannelAddress{slotIndex, subchannelIndex}));
    }
}

void data_channel_short_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        value = Value(iChannel, VALUE_TYPE_CHANNEL_SHORT_TITLE, channel_dispatcher::isTrackingEnabled(ChannelAddress{slotIndex, subchannelIndex}));
    }
}

void data_channel_short_title_without_tracking_icon(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        value = Value(iChannel, VALUE_TYPE_CHANNEL_SHORT_TITLE_WITHOUT_TRACKING_ICON);
    }
}

void data_channel_long_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        value = Value(iChannel, VALUE_TYPE_CHANNEL_LONG_TITLE);
    }
}

void data_channel_info_brand(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = channel_dispatcher::getModuleBrand(hmi::g_selectedSlotIndex);
    }
}

void data_slot_serial_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(hmi::g_selectedSlotIndex, VALUE_TYPE_MODULE_SERIAL_INFO);
    }
}

void data_channel_info_serial(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        value = Value(slotIndex, VALUE_TYPE_MODULE_SERIAL_INFO);
    }
}

void data_channel_temp_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        temperature::TempSensorTemperature &tempSensor = temperature::sensors[temp_sensor::CH1 + iChannel];
        if (tempSensor.isInstalled()) {
            if (tempSensor.isTestOK()) {
                value = 1;
            } else {
                value = 0;
            }
        } else {
            value = 2;
        }
    }
}

void data_channel_temp(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        float temperature = 0;

        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        temperature::TempSensorTemperature &tempSensor = temperature::sensors[temp_sensor::CH1 + iChannel];
        if (tempSensor.isInstalled() && tempSensor.isTestOK()) {
            temperature = tempSensor.temperature;
        }

        value = MakeValue(temperature, UNIT_CELSIUS);
    }
}

void data_channel_on_time_total(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((uint32_t)ontime::g_moduleCounters[hmi::g_selectedSlotIndex].getTotalTime(), VALUE_TYPE_ON_TIME_COUNTER);
    }
}

void data_channel_on_time_last(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((uint32_t)ontime::g_moduleCounters[hmi::g_selectedSlotIndex].getLastTime(), VALUE_TYPE_ON_TIME_COUNTER);
    }
}

void data_channel_protection_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);

        bool ovp = channel_dispatcher::isOvpTripped(ChannelAddress{slotIndex, subchannelIndex});
        bool ocp = channel_dispatcher::isOcpTripped(ChannelAddress{slotIndex, subchannelIndex});
        bool opp = channel_dispatcher::isOppTripped(ChannelAddress{slotIndex, subchannelIndex});
        bool otp = channel_dispatcher::isOtpTripped(ChannelAddress{slotIndex, subchannelIndex});

        value = ovp || ocp || opp || otp;
    }
}

void data_channel_protection_status_ovp(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);

        value = channel_dispatcher::isOvpTripped(ChannelAddress{slotIndex, subchannelIndex});
    }
}

void data_channel_protection_status_ocp(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);

        value = channel_dispatcher::isOcpTripped(ChannelAddress{slotIndex, subchannelIndex});
    }
}

void data_channel_protection_status_opp(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);

        value = channel_dispatcher::isOppTripped(ChannelAddress{slotIndex, subchannelIndex});
    }
}

void data_channel_protection_status_otp(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);

        value = channel_dispatcher::isOtpTripped(ChannelAddress{slotIndex, subchannelIndex});
    }
}

void data_channel_protection_ovp_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChSettingsProtectionSetPage *page = (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OVP);
        if (page) {
            value = page->state;
        }
    }
}

void data_channel_protection_ovp_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        if ((channel_dispatcher::getChannelParams(ChannelAddress{slotIndex, subchannelIndex})->features & CH_FEATURE_HW_OVP) && !channel_dispatcher::isRemoteProgrammingEnabled(ChannelAddress{slotIndex, subchannelIndex})) {
            ChSettingsProtectionSetPage *page = (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OVP);
            if (page) {
                value = page->type ? 0 : 1;
            } else {
                if (channel_dispatcher::getOvpType(ChannelAddress{slotIndex, subchannelIndex})) {
                    value = 0;
                } else {
                    value = 1;
                }
            }
        } else {
            value = 2;
        }
    }
}

void data_channel_protection_ovp_level(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        ChSettingsProtectionSetPage *page = (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OVP);
        if (page) {
            value = page->level;
        } else {
            bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_CHANNEL_PROTECTION_OVP_LEVEL;
            if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
                value = g_focusEditValue;
            } else {
                value = MakeValue(channel_dispatcher::getUProtectionLevel(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
            }
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(channel_dispatcher::getUMin(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(channel_dispatcher::getUMaxOvpLevel(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_SET) {
        channel_dispatcher::setOvpLevel(ChannelAddress{slotIndex, subchannelIndex}, value.getFloat());
    }
}

void getProtectionDelayStepValues(StepValues *stepValues) {
    static float values[] = { 1.0f, 5.0f, 10.0f, 20.0f };
 
    stepValues->values = values;
    stepValues->count = sizeof(values) / sizeof(float);
    stepValues->unit = UNIT_SECOND;

    stepValues->encoderSettings.accelerationEnabled = true;
    stepValues->encoderSettings.range = 10.0f * stepValues->values[0];
    stepValues->encoderSettings.step = stepValues->values[0];
    stepValues->encoderSettings.mode = edit_mode_step::g_protectionDelayEncoderMode;
}

void data_channel_protection_ovp_delay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        ChSettingsProtectionSetPage *page = (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OVP);
        if (page) {
            value = page->delay;
        } else {
            bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_CHANNEL_PROTECTION_OVP_DELAY;
            if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
                value = g_focusEditValue;
            } else {
                value = MakeValue(channel_dispatcher::getOvpDelay(ChannelAddress{slotIndex, subchannelIndex}), UNIT_SECOND);
            }
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(channel_dispatcher::getChannelParams(ChannelAddress{slotIndex, subchannelIndex})->OVP_MIN_DELAY, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(channel_dispatcher::getChannelParams(ChannelAddress{slotIndex, subchannelIndex})->OVP_MAX_DELAY, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_SET) {
        channel_dispatcher::setOvpDelay(ChannelAddress{slotIndex, subchannelIndex}, value.getFloat());
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "OVP Delay";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        getProtectionDelayStepValues(getStepValues(value));
        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        edit_mode_step::g_protectionDelayEncoderMode = (EncoderMode)value.getInt();
    }
}

void data_channel_protection_ovp_limit(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        if (channel_dispatcher::isRemoteProgrammingEnabled(ChannelAddress{slotIndex, subchannelIndex})) {
            value = RPROG_LABEL;
        } else {
            ChSettingsProtectionSetPage *page = (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OVP);
            if (page) {
                value = page->limit;
            } else {
                bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_CHANNEL_PROTECTION_OVP_LIMIT;
                if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
                    value = g_focusEditValue;
                } else {
                    value = MakeValue(channel_dispatcher::getULimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
                }
            }
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(channel_dispatcher::getUMin(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(channel_dispatcher::getUMaxOvpLimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_SET) {
        channel_dispatcher::setVoltageLimit(ChannelAddress{slotIndex, subchannelIndex}, value.getFloat());
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "OVP Limit";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_VOLT;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        channel_dispatcher::getVoltageStepValues(ChannelAddress{slotIndex, subchannelIndex}, getStepValues(value), false);
        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        channel_dispatcher::setVoltageEncoderMode(ChannelAddress{slotIndex, subchannelIndex}, (EncoderMode)value.getInt());
    }
}

void data_channel_protection_ocp_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChSettingsProtectionSetPage *page = (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OCP);
        if (page) {
            value = page->state;
        }
    }
}

void data_channel_ocp_trip_level_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
        value.floatValue = channel_dispatcher::getChannelParams(g_powerChannel->channelAddress)->OCP_TRIP_LEVEL_PERCENT;
        value.type = VALUE_TYPE_OCP_TRIP_LEVEL_INFO;
	}
}

void data_channel_protection_ocp_delay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        ChSettingsProtectionSetPage *page = (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OCP);
        if (page) {
            value = page->delay;
        } else {
            bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_CHANNEL_PROTECTION_OCP_DELAY;
            if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
                value = g_focusEditValue;
            } else {
                value = MakeValue(channel_dispatcher::getOcpDelay(ChannelAddress{slotIndex, subchannelIndex}), UNIT_SECOND);
            }
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(channel_dispatcher::getChannelParams(ChannelAddress{slotIndex, subchannelIndex})->OCP_MIN_DELAY, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(channel_dispatcher::getChannelParams(ChannelAddress{slotIndex, subchannelIndex})->OCP_MAX_DELAY, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_SET) {
        channel_dispatcher::setOcpParameters(ChannelAddress{slotIndex, subchannelIndex}, channel_dispatcher::getOcpState(ChannelAddress{slotIndex, subchannelIndex}) ? 1 : 0, value.getFloat());
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "OCP Delay";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        getProtectionDelayStepValues(getStepValues(value));
        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        edit_mode_step::g_protectionDelayEncoderMode = (EncoderMode)value.getInt();
    }
}

void data_channel_protection_ocp_limit(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        ChSettingsProtectionSetPage *page = (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OCP);
        if (page) {
            value = page->limit;
        } else {
            bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_CHANNEL_PROTECTION_OCP_LIMIT;
            if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
                value = g_focusEditValue;
            } else {
                value = MakeValue(channel_dispatcher::getILimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_AMPER);
            }
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(channel_dispatcher::getIMin(ChannelAddress{slotIndex, subchannelIndex}), UNIT_AMPER);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(channel_dispatcher::getIMaxLimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_AMPER);
    } else if (operation == DATA_OPERATION_SET) {
        channel_dispatcher::setCurrentLimit(ChannelAddress{slotIndex, subchannelIndex}, value.getFloat());
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "OCP Limit";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_AMPER;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        channel_dispatcher::getCurrentStepValues(ChannelAddress{slotIndex, subchannelIndex}, getStepValues(value), false);
        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        channel_dispatcher::setCurrentEncoderMode(ChannelAddress{slotIndex, subchannelIndex}, (EncoderMode)value.getInt());
    }
}

void data_channel_protection_ocp_max_current_limit_cause(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(channel_dispatcher::getMaxCurrentLimitCause(g_powerChannel->channelAddress));
    }
}

void data_channel_protection_opp_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChSettingsProtectionSetPage *page = (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OPP);
        if (page) {
            value = page->state;
        }
    }
}

void data_channel_protection_opp_level(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        ChSettingsProtectionSetPage *page = (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OPP);
        if (page) {
            value = page->level;
        } else {
            bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_CHANNEL_PROTECTION_OPP_LEVEL;
            if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
                value = g_focusEditValue;
            } else {
                value = MakeValue(channel_dispatcher::getOppLevel(ChannelAddress{slotIndex, subchannelIndex}), UNIT_WATT);
            }
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(channel_dispatcher::getOppMinLevel(ChannelAddress{slotIndex, subchannelIndex}), UNIT_WATT);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(channel_dispatcher::getOppMaxLevel(ChannelAddress{slotIndex, subchannelIndex}), UNIT_WATT);
    } else if (operation == DATA_OPERATION_SET) {
        channel_dispatcher::setOppParameters(ChannelAddress{slotIndex, subchannelIndex}, channel_dispatcher::getOppState(ChannelAddress{slotIndex, subchannelIndex}) ? 1 : 0, value.getFloat(), channel_dispatcher::getOppDelay(ChannelAddress{slotIndex, subchannelIndex}));
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "OPP Level";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_WATT;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        channel_dispatcher::getPowerStepValues(ChannelAddress{slotIndex, subchannelIndex}, getStepValues(value));
        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        channel_dispatcher::setPowerEncoderMode(ChannelAddress{slotIndex, subchannelIndex}, (EncoderMode)value.getInt());
    }
}

void data_channel_protection_opp_delay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        ChSettingsProtectionSetPage *page = (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OPP);
        if (page) {
            value = page->delay;
        } else {
            bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_CHANNEL_PROTECTION_OPP_DELAY;
            if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
                value = g_focusEditValue;
            } else {
                value = MakeValue(channel_dispatcher::getOppDelay(ChannelAddress{slotIndex, subchannelIndex}), UNIT_SECOND);
            }
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(channel_dispatcher::getChannelParams(ChannelAddress{slotIndex, subchannelIndex})->OPP_MIN_DELAY, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(channel_dispatcher::getChannelParams(ChannelAddress{slotIndex, subchannelIndex})->OPP_MAX_DELAY, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_SET) {
        channel_dispatcher::setOppParameters(ChannelAddress{slotIndex, subchannelIndex}, channel_dispatcher::getOppState(ChannelAddress{slotIndex, subchannelIndex}) ? 1 : 0, channel_dispatcher::getPowerProtectionLevel(ChannelAddress{slotIndex, subchannelIndex}), value.getFloat());
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "OPP Delay";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        getProtectionDelayStepValues(getStepValues(value));
        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        edit_mode_step::g_protectionDelayEncoderMode = (EncoderMode)value.getInt();
    }
}

void data_channel_protection_opp_limit(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    int slotIndex, subchannelIndex;
    channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
    if (operation == DATA_OPERATION_GET) {
        if (channel_dispatcher::isRemoteProgrammingEnabled(ChannelAddress{slotIndex, subchannelIndex})) {
            value = RPROG_LABEL;
        } else {
            ChSettingsProtectionSetPage *page = (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OPP);
            if (page) {
                value = page->limit;
            } else {
                bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_CHANNEL_PROTECTION_OPP_LIMIT;
                if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
                    value = g_focusEditValue;
                } else {
                    value = MakeValue(channel_dispatcher::getPowerLimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_WATT);
                }
            }
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(channel_dispatcher::getPowerMinLimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_WATT);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(channel_dispatcher::getPowerMaxLimit(ChannelAddress{slotIndex, subchannelIndex}), UNIT_WATT);
    } else if (operation == DATA_OPERATION_SET) {
        channel_dispatcher::setPowerLimit(ChannelAddress{slotIndex, subchannelIndex}, value.getFloat());
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "OPP Limit";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_WATT;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        channel_dispatcher::getPowerStepValues(ChannelAddress{slotIndex, subchannelIndex}, getStepValues(value));
        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        channel_dispatcher::setPowerEncoderMode(ChannelAddress{slotIndex, subchannelIndex}, (EncoderMode)value.getInt());
    }
}

void data_channel_protection_otp_installed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = temperature::isChannelSensorInstalled(g_powerChannel);
    }
}

void data_channel_protection_otp_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChSettingsProtectionSetPage *page =
            (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OTP);
        if (page) {
            value = page->state;
        }
    }
}

void data_channel_protection_otp_level(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    PowerChannel &channel = PowerChannel::get(iChannel);
    if (operation == DATA_OPERATION_GET) {
        ChSettingsProtectionSetPage *page = (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OTP);
        if (page) {
            value = page->level;
        } else {
            bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_CHANNEL_PROTECTION_OTP_LEVEL;
            if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
                value = g_focusEditValue;
            } else {
                value = MakeValue(temperature::getChannelSensorLevel(&channel), UNIT_CELSIUS);
            }
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(OTP_AUX_MIN_LEVEL, UNIT_CELSIUS);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(OTP_AUX_MAX_LEVEL, UNIT_CELSIUS);
    } else if (operation == DATA_OPERATION_SET) {
        channel_dispatcher::setOtpParameters(channel.channelAddress, temperature::getChannelSensorState(&channel) ? 1 : 0, value.getFloat(), temperature::getChannelSensorDelay(&channel));
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "OTP Level";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_CELSIUS;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        auto stepValues = getStepValues(value);

        static float values[] = { 1.0f, 2.0f, 5.0f, 10.0f };
        stepValues->values = values;
        stepValues->count = sizeof(values) / sizeof(float);
        stepValues->unit = UNIT_CELSIUS;

        stepValues->encoderSettings.accelerationEnabled = true;
        stepValues->encoderSettings.range = 10.0f * stepValues->values[0];
        stepValues->encoderSettings.step = stepValues->values[0];
        stepValues->encoderSettings.mode = edit_mode_step::g_otpLevelEncoderMode;

        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        edit_mode_step::g_otpLevelEncoderMode = (EncoderMode)value.getInt();
    }
}
    
void data_channel_protection_otp_delay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
    PowerChannel &channel = PowerChannel::get(iChannel);
    if (operation == DATA_OPERATION_GET) {
        ChSettingsProtectionSetPage *page = (ChSettingsProtectionSetPage *)getPage(PAGE_ID_CH_SETTINGS_PROT_OTP);
        if (page) {
            value = page->delay;
        } else {
            bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_CHANNEL_PROTECTION_OTP_DELAY;
            if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
                value = g_focusEditValue;
            } else {
                value = MakeValue(temperature::getChannelSensorDelay(&channel), UNIT_SECOND);
            }
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(OTP_AUX_MIN_DELAY, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(OTP_AUX_MAX_DELAY, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_SET) {
        channel_dispatcher::setOtpParameters(channel.channelAddress, temperature::getChannelSensorState(&channel) ? 1 : 0, temperature::getChannelSensorLevel(&channel), value.getFloat());
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "OTP Delay";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        getProtectionDelayStepValues(getStepValues(value));
        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        edit_mode_step::g_protectionDelayEncoderMode = (EncoderMode)value.getInt();
    }
}

void data_channel_has_advanced_options(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
		int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
		int slotIndex, subchannelIndex;
		channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        value = channel_dispatcher::getAdvancedOptionsPageId(ChannelAddress{slotIndex, subchannelIndex}) != PAGE_ID_NONE ? 1 : 0;
    }
}

void data_channel_has_firmware_update(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto modulType = channel_dispatcher::getModuleType(hmi::g_selectedSlotIndex);
        value = modulType != MODULE_TYPE_DCP405 ? 1 : 0;
    }
}

void data_channel_has_error_settings(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto modulType = channel_dispatcher::getModuleType(hmi::g_selectedSlotIndex);
        if (modulType != MODULE_TYPE_DCP405) {
            value = 1;
        } else {
            value = 0;
        }
    }
}

void data_channel_firmware_version(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = MakeFirmwareVersionValue(channel_dispatcher::getFirmwareMajorVersion(hmi::g_selectedSlotIndex), channel_dispatcher::getFirmwareMinorVersion(hmi::g_selectedSlotIndex));
    }
}

void data_channel_rsense_installed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
		int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
		int slotIndex, subchannelIndex;
		channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        auto modulType = channel_dispatcher::getModuleType(slotIndex);
        if (modulType == MODULE_TYPE_DCP405) {
            value = 1;
        } else {
            value = 0;
        }
    }
}

void data_channel_rsense_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
		int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        value = channel_dispatcher::isRemoteSensingEnabled(ChannelAddress{slotIndex, subchannelIndex});
    }
}

void data_channel_rprog_installed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = channel_dispatcher::getChannelParams(g_powerChannel->channelAddress)->features & CH_FEATURE_RPROG ? 1 : 0;
    }
}

void data_channel_rprog_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
		int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        value = channel_dispatcher::isRemoteProgrammingEnabled(ChannelAddress{slotIndex, subchannelIndex});
    }
}

void data_is_coupled_or_tracked(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        if (channel_dispatcher::getCouplingType() != channel_dispatcher::COUPLING_TYPE_NONE) {
            value = 1;
        } else {
            for (int i = 0; i < CH_NUM; i++) {
                int slotIndex, subchannelIndex;
                channel_dispatcher::getChannelAddressFromPowerChannelIndex(i, slotIndex, subchannelIndex);
                if (channel_dispatcher::isTrackingEnabled(ChannelAddress{slotIndex, subchannelIndex})) {
                    value = 1;
                    return;
                }
            }
            value = 0;
        }
    }
}

void data_channel_is_par_ser_coupled_or_tracked(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : -1);
        if (iChannel != -1) {
            int slotIndex, subchannelIndex;
            channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
            if (channel_dispatcher::isTrackingEnabled(ChannelAddress{slotIndex, subchannelIndex}) || (iChannel < 2 && (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL || channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES))) {
                value = 1;
            } else {
                value = 0;
            }
        } else {
            value = 0;
        }
    }
}

void data_is_tracking_allowed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        int n = 0;
        for (int i = 0; i < CH_NUM; i++) {
            int slotIndex, subchannelIndex;
            channel_dispatcher::getChannelAddressFromPowerChannelIndex(i, slotIndex, subchannelIndex);
            if (channel_dispatcher::isChannelOk(ChannelAddress{slotIndex, subchannelIndex})) {
                ++n;
            }
        }
        value = n >= 2 ? 1 : 0;
    }
}

void data_channel_tracking_is_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        auto page = (SysSettingsTrackingPage *)getPage(PAGE_ID_SYS_SETTINGS_TRACKING);
        if (page) {
            value = (page->m_trackingEnabled & (1 << iChannel)) ? 1 : 0;
        } else {
            value = channel_dispatcher::isTrackingEnabled(ChannelAddress{slotIndex, subchannelIndex}) ? 1 : 0;
        }
    }
}

void data_channel_tracking_is_allowed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto page = (SysSettingsTrackingPage *)getPage(PAGE_ID_SYS_SETTINGS_TRACKING);
        if (page) {
            int slotIndex, subchannelIndex;
            channel_dispatcher::getChannelAddressFromPowerChannelIndex(cursor, slotIndex, subchannelIndex);
            value = channel_dispatcher::isTrackingAllowed(ChannelAddress{slotIndex, subchannelIndex}, page->m_couplingType, nullptr) ? 1 : 0;
        } else {
            value = 0;
        }
    }
}

void data_is_multi_tracking(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = (SysSettingsTrackingPage *)getPage(PAGE_ID_SYS_SETTINGS_TRACKING);
        if (page) {
            value = page->getNumTrackingChannels() >= 2 ? 1 : 0;
        }
    }
}

void data_is_any_coupling_allowed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = channel_dispatcher::isCouplingTypeAllowed(channel_dispatcher::COUPLING_TYPE_PARALLEL, nullptr) ||
                channel_dispatcher::isCouplingTypeAllowed(channel_dispatcher::COUPLING_TYPE_SERIES, nullptr) ||
                channel_dispatcher::isCouplingTypeAllowed(channel_dispatcher::COUPLING_TYPE_COMMON_GND, nullptr) ||
                channel_dispatcher::isCouplingTypeAllowed(channel_dispatcher::COUPLING_TYPE_SPLIT_RAILS, nullptr) ? 1 : 0;
    }
}

void data_is_coupling_parallel_allowed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = channel_dispatcher::isCouplingTypeAllowed(channel_dispatcher::COUPLING_TYPE_PARALLEL, nullptr) ? 1 : 0;
    }
}

void data_is_coupling_split_rails_allowed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = channel_dispatcher::isCouplingTypeAllowed(channel_dispatcher::COUPLING_TYPE_SPLIT_RAILS, nullptr) ? 1 : 0;
    }
}


void data_is_coupling_series_allowed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = channel_dispatcher::isCouplingTypeAllowed(channel_dispatcher::COUPLING_TYPE_SERIES, nullptr) ? 1 : 0;
    }
}

channel_dispatcher::CouplingType getCouplingType() {
    auto page = (SysSettingsCouplingPage *)getPage(PAGE_ID_SYS_SETTINGS_COUPLING);
    if (page) {
        return page->m_couplingType;
	} else {
		auto page = (SysSettingsTrackingPage *)getPage(PAGE_ID_SYS_SETTINGS_TRACKING);
		if (page) {
			return page->m_couplingType;
		}

		return channel_dispatcher::getCouplingType();
	}
}

void data_coupling_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)getCouplingType();
    }
}

void data_is_coupling_type_uncoupled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getCouplingType() == channel_dispatcher::COUPLING_TYPE_NONE ? 1 : 0;
    }
}

void data_is_coupling_type_series(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES ? 1 : 0;
    }
}

void data_is_coupling_type_parallel(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL ? 1 : 0;
    }
}

void data_is_coupling_type_common_gnd(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getCouplingType() == channel_dispatcher::COUPLING_TYPE_COMMON_GND ? 1 : 0;
    }
}

void data_is_coupling_type_split_rails(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getCouplingType() == channel_dispatcher::COUPLING_TYPE_SPLIT_RAILS ? 1 : 0;
    }
}

void data_channel_copy_available(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        if (g_powerChannel) {
            value = CH_NUM >= 2 ? 1 : 0;
        } else {
            value = channel_dispatcher::isCopyToAvailable(hmi::g_selectedSlotIndex);
        }
    }
}

void data_channel_coupling_is_series(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
		int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        value = iChannel < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES ? 1 : 0;
    }
}

void data_channel_coupling_enable_tracking_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = (SysSettingsCouplingPage *)getPage(PAGE_ID_SYS_SETTINGS_COUPLING);
        if (page) {
            value = page->m_enableTrackingMode ? 1 : 0;
        }
    }
}

void data_sys_on_time_total(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value =
            Value((uint32_t)ontime::g_mcuCounter.getTotalTime(), VALUE_TYPE_ON_TIME_COUNTER);
    }
}

void data_sys_on_time_last(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value =
            Value((uint32_t)ontime::g_mcuCounter.getLastTime(), VALUE_TYPE_ON_TIME_COUNTER);
    }
}

void data_sys_temp_aux_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        temperature::TempSensorTemperature &tempSensor = temperature::sensors[temp_sensor::AUX];
        if (tempSensor.isInstalled()) {
            if (tempSensor.isTestOK()) {
                value = 1;
            } else {
                value = 0;
            }
        } else {
            value = 2;
        }
    }
}

void data_sys_temp_aux_otp_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsTemperaturePage *page = (SysSettingsTemperaturePage *)getPage(PAGE_ID_SYS_SETTINGS_TEMPERATURE);
        if (page) {
            value = page->state;
        }
    }
}

void data_sys_temp_aux_otp_level(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsTemperaturePage *page = (SysSettingsTemperaturePage *)getPage(PAGE_ID_SYS_SETTINGS_TEMPERATURE);
        if (page) {
            value = page->level;
        }
    }
}

void data_sys_temp_aux_otp_delay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsTemperaturePage *page = (SysSettingsTemperaturePage *)getPage(PAGE_ID_SYS_SETTINGS_TEMPERATURE);
        if (page) {
            value = page->delay;
        }
    }
}

void data_sys_temp_aux_otp_is_tripped(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = temperature::sensors[temp_sensor::AUX].isTripped();
    }
}

void data_sys_temp_aux(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        float auxTemperature = 0;
        temperature::TempSensorTemperature &tempSensor = temperature::sensors[temp_sensor::AUX];
        if (tempSensor.isInstalled() && tempSensor.isTestOK()) {
            auxTemperature = tempSensor.temperature;
        }
        value = MakeValue(auxTemperature, UNIT_CELSIUS);
    }
}

bool getSysInfoHasError() {
    temperature::TempSensorTemperature &tempSensor = temperature::sensors[temp_sensor::AUX];
    int err;
    return 
        // AUX temp.
        (tempSensor.isInstalled() && !tempSensor.isTestOK()) ||
        // FAN
        (aux_ps::fan::g_testResult == TEST_FAILED || aux_ps::fan::g_testResult == TEST_WARNING) ||
        // Battery
        mcu::battery::g_testResult == TEST_FAILED ||
        // SD card
        !eez::psu::sd_card::isMounted(nullptr, &err);
}

void data_sys_info_has_error(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getSysInfoHasError();
    }
}

void data_sys_settings_has_error(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        temperature::TempSensorTemperature &tempSensor = temperature::sensors[temp_sensor::AUX];
        
        value = (getSysInfoHasError()
            // System temp & fan
            || tempSensor.isTripped()
#if OPTION_ETHERNET
            // Ethernet
            || ethernet::g_testResult == TEST_FAILED
            // Mqtt
            || (persist_conf::devConf.mqttEnabled && mqtt::g_connectionState == mqtt::CONNECTION_STATE_ERROR)
#endif
        ) ? 1 : 0;
    }
}

void data_sys_info_firmware_ver(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(MCU_FIRMWARE);
    }
}

void data_sys_info_serial_no(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(getSerialNumber());
    }
}

void data_sys_info_scpi_ver(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(SCPI_STD_VERSION_REVISION);
    }
}

void data_sys_info_cpu(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(0, VALUE_TYPE_MASTER_INFO);
    }
}

void data_sys_info_battery_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        if (mcu::battery::g_testResult == TEST_FAILED) {
            value = 0;
        } else if (mcu::battery::g_testResult == TEST_OK) {
            value = 1;
        } else {
            value = 2;
        }
    }
}

void data_battery(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = MakeValue(mcu::battery::g_battery, UNIT_VOLT);
    }
}

void data_sys_info_sdcard_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
    	int err;
        if (eez::psu::sd_card::isMounted(nullptr, &err)) {
            if (eez::psu::sd_card::isBusy()) {
                value = 5; // busy
            } else {
                value = 1; // present
            }
        } else if (err == SCPI_ERROR_MISSING_MASS_MEDIA) {
            if (fs_driver::getDiskDrivesNum() > 0) {
                value = 6; // slot present
            } else {
                value = 2; // not present
            }
        } else if (err == SCPI_ERROR_MASS_MEDIA_NO_FILESYSTEM) {
        	value = 3; // no FAT
		} else {
			value = 4; // failed
		}
    }
}


void data_sys_info_fan_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = aux_ps::fan::getStatus();
    }
}

void data_sys_info_fan_speed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FAN 
    if (operation == DATA_OPERATION_GET) {
        if (aux_ps::fan::g_testResult == TEST_OK) {
            value = MakeValue((float)aux_ps::fan::g_rpm, UNIT_RPM);
        }
    }
#endif
}

void data_sys_fan_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsTemperaturePage *page = (SysSettingsTemperaturePage *)getPage(PAGE_ID_SYS_SETTINGS_TEMPERATURE);
        if (page) {
            value = page->fanMode;
        }
    }
}

void data_sys_fan_speed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsTemperaturePage *page = (SysSettingsTemperaturePage *)getPage(PAGE_ID_SYS_SETTINGS_TEMPERATURE);
        if (page) {
            value = page->fanSpeedPercentage;
        }
    }
}

void data_channel_board_info_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        if (cursor >= 0 && cursor < CH_NUM) {
            value = Value(cursor, VALUE_TYPE_CHANNEL_BOARD_INFO_LABEL);
        }
    }
}

void data_channel_board_info_revision(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        if (cursor >= 0 && cursor < CH_NUM) {
            int slotIndex, subchannelIndex;
            channel_dispatcher::getChannelAddressFromPowerChannelIndex(cursor, slotIndex, subchannelIndex);
            value = Value(slotIndex, VALUE_TYPE_SLOT_INFO);
        }
    }
}

void data_date_time_date(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page && page->ntpEnabled) {
            uint32_t nowUtc = datetime::nowUtc();
            uint32_t nowLocal = datetime::utcToLocal(nowUtc, page->timeZone, page->dstRule);
            value = Value(nowLocal, page->dateTimeFormat == datetime::FORMAT_DMY_24 || page->dateTimeFormat == datetime::FORMAT_DMY_12 ? VALUE_TYPE_DATE_DMY : VALUE_TYPE_DATE_MDY);
        }
    }
}

void data_date_time_year(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page =
            (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page && !page->ntpEnabled) {
            if (!page->dateTimeModified) {
                page->dateTime = datetime::DateTime::now();
            }
            value = Value(page->dateTime.year, VALUE_TYPE_YEAR);
        }
    }
}

void data_date_time_month(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page && !page->ntpEnabled) {
            if (!page->dateTimeModified) {
                page->dateTime = datetime::DateTime::now();
            }
            value = Value(page->dateTime.month, VALUE_TYPE_MONTH);
        }
    }
}

void data_date_time_day(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page && !page->ntpEnabled) {
            if (!page->dateTimeModified) {
                page->dateTime = datetime::DateTime::now();
            }
            value = Value(page->dateTime.day, VALUE_TYPE_DAY);
        }
    }
}

void data_date_time_time(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page && page->ntpEnabled) {
            uint32_t nowUtc = datetime::nowUtc();
            uint32_t nowLocal = datetime::utcToLocal(nowUtc, page->timeZone, page->dstRule);
            value = Value(nowLocal, page->dateTimeFormat == datetime::FORMAT_DMY_24 || page->dateTimeFormat == datetime::FORMAT_MDY_24 ? VALUE_TYPE_TIME : VALUE_TYPE_TIME12);
        }
    }
}

void data_date_time_hour(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page && !page->ntpEnabled) {
            if (!page->dateTimeModified) {
                page->dateTime = datetime::DateTime::now();
            }
            if (page->dateTimeFormat == datetime::FORMAT_DMY_24 || page->dateTimeFormat == datetime::FORMAT_MDY_24) {
                value = Value(page->dateTime.hour, VALUE_TYPE_HOUR);
            } else {
                uint8_t hour = page->dateTime.hour;
                bool am;
                datetime::convertTime24to12(hour, am);
                value = Value(hour, VALUE_TYPE_HOUR);
            }
        }
    }
}

void data_date_time_minute(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page && !page->ntpEnabled) {
            if (!page->dateTimeModified) {
                page->dateTime = datetime::DateTime::now();
            }
            value = Value(page->dateTime.minute, VALUE_TYPE_MINUTE);
        }
    }
}

void data_date_time_second(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page && !page->ntpEnabled) {
            if (!page->dateTimeModified) {
                page->dateTime = datetime::DateTime::now();
            }
            value = Value(page->dateTime.second, VALUE_TYPE_SECOND);
        }
    }
}

void data_date_time_time_zone(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page) {
            value = Value(page->timeZone, VALUE_TYPE_TIME_ZONE);
        }
    }
}

void data_date_time_dst(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page) {
            value = MakeEnumDefinitionValue(page->dstRule, ENUM_DEFINITION_DST_RULE);
        }
    }
}

void data_date_time_format(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page) {
            value = g_enumDefinitions[ENUM_DEFINITION_DATE_TIME_FORMAT][page->dateTimeFormat].menuLabel;
        }
    }
}

void data_date_time_format_is_dmy(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page) {
            value = page->dateTimeFormat == datetime::FORMAT_DMY_24 || page->dateTimeFormat == datetime::FORMAT_DMY_12 ? 1 : 0;
        }
    }
}

void data_date_time_format_is_24h(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page) {
            value = page->dateTimeFormat == datetime::FORMAT_DMY_24 || page->dateTimeFormat == datetime::FORMAT_MDY_24 ? 1 : 0;
        }
    }
}

void data_date_time_am_pm(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page) {
            uint8_t hour = page->dateTime.hour;
            bool am;
            datetime::convertTime24to12(hour, am);
            value = am ? "AM" : "PM";
        }
    }
}

void data_set_page_dirty(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SetPage *page = (SetPage *)getActivePage();
        if (page) {
            value = Value(page->getDirty());
        }
    }
}

void data_profiles_list(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = NUM_PROFILE_LOCATIONS - 1; // do not show last location in GUI
    }
}

void data_profiles_auto_recall_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(persist_conf::isProfileAutoRecallEnabled());
    }
}

void data_profiles_auto_recall_location(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(persist_conf::getProfileAutoRecallLocation());
    }
}

void data_profile_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        int selectedProfileLocation = UserProfilesPage::getSelectedProfileLocation();
        if (selectedProfileLocation != -1) {
            if (profile::isLoaded(selectedProfileLocation)) {
                value = profile::isValid(selectedProfileLocation);
            } else {
                value = 2;
            }
        }
    }
}

void data_profile_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int selectedProfileLocation = UserProfilesPage::getSelectedProfileLocation();
        if (selectedProfileLocation != -1) {
            value = Value(selectedProfileLocation, VALUE_TYPE_USER_PROFILE_LABEL);
        } else if (cursor >= 0) {
            value = Value(cursor, VALUE_TYPE_USER_PROFILE_LABEL);
        }
    }
}

void data_profile_remark(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int selectedProfileLocation = UserProfilesPage::getSelectedProfileLocation();
        if (selectedProfileLocation != -1) {
            profile::Parameters *profile = profile::getProfileParameters(selectedProfileLocation);
            if (profile) {
                value = Value(profile->name);
            }
        } else if (cursor >= 0) {
            value = Value(cursor, VALUE_TYPE_USER_PROFILE_REMARK);
        }
    }
}

void data_profile_is_auto_recall_location(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        int selectedProfileLocation = UserProfilesPage::getSelectedProfileLocation();
        if (selectedProfileLocation != -1) {
            value = persist_conf::getProfileAutoRecallLocation() == selectedProfileLocation;
        }
    }
}

void data_profile_channel_u_set(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int selectedProfileLocation = UserProfilesPage::getSelectedProfileLocation();
        if (selectedProfileLocation != -1 && (cursor >= 0 && cursor < CH_MAX)) {
            profile::Parameters *profile = profile::getProfileParameters(selectedProfileLocation);
            if (profile) {
                int slotIndex, subchannelIndex;
                channel_dispatcher::getChannelAddressFromPowerChannelIndex(cursor, slotIndex, subchannelIndex);
                value = MakeValue(channel_dispatcher::getProfileUSet(slotIndex, (uint8_t *)profile->channels[cursor].parameters), UNIT_VOLT);
            }
        }
    }
}

void data_profile_channel_i_set(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int selectedProfileLocation = UserProfilesPage::getSelectedProfileLocation();
        if (selectedProfileLocation != -1 && (cursor >= 0 && cursor < CH_MAX)) {
            profile::Parameters *profile = profile::getProfileParameters(selectedProfileLocation);
            if (profile) {
                int slotIndex, subchannelIndex;
                channel_dispatcher::getChannelAddressFromPowerChannelIndex(cursor, slotIndex, subchannelIndex);
                value = MakeValue(channel_dispatcher::getProfileISet(slotIndex, (uint8_t *)profile->channels[cursor].parameters), UNIT_AMPER);
            }
        }
    }
}

void data_profile_channel_output_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int selectedProfileLocation = UserProfilesPage::getSelectedProfileLocation();
        if (selectedProfileLocation != -1 && (cursor >= 0 && cursor < CH_MAX)) {
            profile::Parameters *profile = profile::getProfileParameters(selectedProfileLocation);
            if (profile) {
                int slotIndex, subchannelIndex;
                channel_dispatcher::getChannelAddressFromPowerChannelIndex(cursor, slotIndex, subchannelIndex);
                value = (int)channel_dispatcher::getProfileOutputEnable(slotIndex, (uint8_t *)profile->channels[cursor].parameters);
            }
        }
    }
}

void data_ethernet_installed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(OPTION_ETHERNET);
    }
}

void data_ethernet_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        SysSettingsEthernetPage *page = (SysSettingsEthernetPage *)getPage(PAGE_ID_SYS_SETTINGS_ETHERNET);
        if (page) {
            value = page->m_enabled;
        } else {
            value = persist_conf::isEthernetEnabled();
        }
    }
#endif
}

void data_ethernet_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        if (ethernet::g_testResult == TEST_CONNECTING) {
            value = Value(TEST_CONNECTING);
        } else if (ethernet::g_testResult == TEST_FAILED) {
            value = Value(TEST_FAILED);
        } else {
            value = Value(ethernet::g_testResult);
        }
    }
#endif
}

void data_ethernet_and_mqtt_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        if (
            ethernet::g_testResult == TEST_CONNECTING ||
            (
                persist_conf::devConf.mqttEnabled &&
                (
                    mqtt::g_connectionState == mqtt::CONNECTION_STATE_STARTING || 
                    mqtt::g_connectionState == mqtt::CONNECTION_STATE_DNS_IN_PROGRESS ||
                    mqtt::g_connectionState == mqtt::CONNECTION_STATE_DNS_FOUND ||
                    mqtt::g_connectionState == mqtt::CONNECTION_STATE_CONNECTING
                )
            )
        ) {
            value = Value(TEST_CONNECTING);
        } else if (ethernet::g_testResult == TEST_FAILED || (persist_conf::devConf.mqttEnabled && mqtt::g_connectionState == mqtt::CONNECTION_STATE_ERROR)) {
            value = Value(TEST_FAILED);
        } else {
            value = Value(ethernet::g_testResult);
        }
    }
#endif
}

void data_mqtt_in_error(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::devConf.mqttEnabled && mqtt::g_connectionState == mqtt::CONNECTION_STATE_ERROR;
    }
#endif
}

void data_ethernet_ip_address(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        SysSettingsEthernetStaticPage *page = (SysSettingsEthernetStaticPage *)getPage(PAGE_ID_SYS_SETTINGS_ETHERNET_STATIC);
        if (page) {
            value = Value(page->m_ipAddress, VALUE_TYPE_IP_ADDRESS);
        } else {
            SysSettingsEthernetPage *page =
                (SysSettingsEthernetPage *)getPage(PAGE_ID_SYS_SETTINGS_ETHERNET);
            if (page) {
                if (page->m_dhcpEnabled) {
                    value = Value(ethernet::getIpAddress(), VALUE_TYPE_IP_ADDRESS);
                } else {
                    value = Value(page->m_ipAddress, VALUE_TYPE_IP_ADDRESS);
                }
            } else {
                value = Value(psu::persist_conf::devConf.ethernetIpAddress, VALUE_TYPE_IP_ADDRESS);
            }
        }
    }
#endif
}

void data_ethernet_host_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        SysSettingsEthernetPage *page = (SysSettingsEthernetPage *)getPage(PAGE_ID_SYS_SETTINGS_ETHERNET);
        if (page) {
            value = page->m_hostName;
        } else {
            value = persist_conf::devConf.ethernetHostName;
        }
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(ETHERNET_HOST_NAME_SIZE, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_IS_VALID_VALUE) {
        value = persist_conf::validateEthernetHostName(value.getString());
    } else if (operation == DATA_OPERATION_SET) {
        SysSettingsEthernetPage *page = (SysSettingsEthernetPage *)getPage(PAGE_ID_SYS_SETTINGS_ETHERNET);
        if (page) {
            stringCopy(page->m_hostName, sizeof(page->m_hostName), value.getString());
        }
    }
#endif
}

void data_ethernet_dns(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        SysSettingsEthernetStaticPage *page =
            (SysSettingsEthernetStaticPage *)getPage(PAGE_ID_SYS_SETTINGS_ETHERNET_STATIC);
        if (page) {
            value = Value(page->m_dns, VALUE_TYPE_IP_ADDRESS);
        }
    }
#endif
}

void data_ethernet_gateway(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        SysSettingsEthernetStaticPage *page =
            (SysSettingsEthernetStaticPage *)getPage(PAGE_ID_SYS_SETTINGS_ETHERNET_STATIC);
        if (page) {
            value = Value(page->m_gateway, VALUE_TYPE_IP_ADDRESS);
        }
    }
#endif
}

void data_ethernet_subnet_mask(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        SysSettingsEthernetStaticPage *page =
            (SysSettingsEthernetStaticPage *)getPage(PAGE_ID_SYS_SETTINGS_ETHERNET_STATIC);
        if (page) {
            value = Value(page->m_subnetMask, VALUE_TYPE_IP_ADDRESS);
        }
    }
#endif
}

void data_ethernet_scpi_port(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        SysSettingsEthernetPage *page =
            (SysSettingsEthernetPage *)getPage(PAGE_ID_SYS_SETTINGS_ETHERNET);
        if (page) {
            value = Value((uint16_t)page->m_scpiPort, VALUE_TYPE_PORT);
        }
    }
#endif
}

void data_ethernet_is_connected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        value = Value(ethernet::isConnected());
    }
#endif
}

void data_ethernet_dhcp(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        SysSettingsEthernetPage *page =
            (SysSettingsEthernetPage *)getPage(PAGE_ID_SYS_SETTINGS_ETHERNET);
        if (page) {
            value = page->m_dhcpEnabled;
        }
    }
#endif
}

void data_ethernet_mac(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    static uint8_t g_macAddressData[6];

    if (operation == DATA_OPERATION_GET) {
        SysSettingsEthernetPage *page =
            (SysSettingsEthernetPage *)getPage(PAGE_ID_SYS_SETTINGS_ETHERNET);
        if (page) {
            memcpy(g_macAddressData, page->m_macAddress, 6);
            value = MakeMacAddressValue(g_macAddressData);
        }
    }
#endif
}

void data_sys_output_protection_coupled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::isOutputProtectionCoupleEnabled();
    }
}

void data_sys_prohibit_output_enable_if_external_voltage_detected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::isOutputProtectionMeasureEnabled();
    }
}

void data_sys_shutdown_when_protection_tripped(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::isShutdownWhenProtectionTrippedEnabled();
    }
}

void data_sys_force_disabling_all_outputs_on_power_up(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::isForceDisablingAllOutputsOnPowerUpEnabled();
    }
}

void data_sys_password_is_set(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = strlen(persist_conf::devConf.systemPassword) > 0;
    }
}

void data_sys_rl_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(g_rlState);
    }
}

void data_sys_sound_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        if (!persist_conf::isSoundEnabled() && !persist_conf::isClickSoundEnabled()) {
            // both disabled
            value = 0;
        } else if (persist_conf::isSoundEnabled() && persist_conf::isClickSoundEnabled()) {
            // both enabled
            value = 1;
        } else {
            // mixed
            value = 2;
        }
    }
}

void data_sys_sound_is_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::isSoundEnabled();
    }
}

void data_sys_sound_is_click_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = persist_conf::isClickSoundEnabled();
    }
}

void data_channel_display_view_settings_display_values(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = 2;
    }
}

void data_channel_display_view_settings_display_value_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = cursor == 0 ? "Display value #1:" : "Display value #2:";
    }
}

void data_channel_display_view_settings_display_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto page = (ChSettingsAdvViewPage *)getPage(PAGE_ID_CH_SETTINGS_ADV_VIEW);
        if (page) {
            value = MakeEnumDefinitionValue(page->displayValues[cursor].type, ENUM_DEFINITION_CHANNEL_DISPLAY_VALUE);
        }
    }
}

void data_channel_display_view_settings_scale(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto page = (ChSettingsAdvViewPage *)getPage(PAGE_ID_CH_SETTINGS_ADV_VIEW);
        if (page) {
            value = MakeEnumDefinitionValue(page->displayValues[cursor].scale, ENUM_DEFINITION_CHANNEL_DISPLAY_VALUE_SCALE);
        }
    }
}

void data_channel_display_view_settings_is_custom_scale(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto page = (ChSettingsAdvViewPage *)getPage(PAGE_ID_CH_SETTINGS_ADV_VIEW);
        if (page) {
            value = page->displayValues[cursor].scale == DISPLAY_VALUE_SCALE_CUSTOM;
        }
    }
}

void data_channel_display_view_settings_range(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto page = (ChSettingsAdvViewPage *)getPage(PAGE_ID_CH_SETTINGS_ADV_VIEW);
        if (page) {
            value = Value(page->displayValues[cursor].getRange(g_powerChannel),
                page->displayValues[cursor].type == DISPLAY_VALUE_VOLTAGE ? UNIT_VOLT :
                page->displayValues[cursor].type == DISPLAY_VALUE_CURRENT ? UNIT_AMPER :
                UNIT_WATT);
        }
    }
}

void data_channel_display_view_settings_yt_view_rate(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChSettingsAdvViewPage *page = (ChSettingsAdvViewPage *)getPage(PAGE_ID_CH_SETTINGS_ADV_VIEW);
        if (page) {
            value = MakeValue(page->ytViewRate, UNIT_SECOND);
        }
    }
}

void data_sys_encoder_confirmation_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ENCODER
    if (operation == DATA_OPERATION_GET) {
        SysSettingsEncoderPage *page =
            (SysSettingsEncoderPage *)getPage(PAGE_ID_SYS_SETTINGS_ENCODER);
        if (page) {
            value = Value((int)page->confirmationMode);
        }
    }
#endif
}

void data_sys_encoder_moving_up_speed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ENCODER
    if (operation == DATA_OPERATION_GET) {
        SysSettingsEncoderPage *page =
            (SysSettingsEncoderPage *)getPage(PAGE_ID_SYS_SETTINGS_ENCODER);
        if (page) {
            value = Value((int)page->movingSpeedUp);
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = mcu::encoder::MIN_MOVING_SPEED;
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = mcu::encoder::MAX_MOVING_SPEED;
    } else if (operation == DATA_OPERATION_SET) {
        SysSettingsEncoderPage *page =
            (SysSettingsEncoderPage *)getPage(PAGE_ID_SYS_SETTINGS_ENCODER);
        if (page) {
            page->movingSpeedUp = (uint8_t)value.getInt();
        }
    }
#endif
}

void data_sys_encoder_moving_down_speed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ENCODER
    if (operation == DATA_OPERATION_GET) {
        SysSettingsEncoderPage *page =
            (SysSettingsEncoderPage *)getPage(PAGE_ID_SYS_SETTINGS_ENCODER);
        if (page) {
            value = Value((int)page->movingSpeedDown);
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = mcu::encoder::MIN_MOVING_SPEED;
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = mcu::encoder::MAX_MOVING_SPEED;
    } else if (operation == DATA_OPERATION_SET) {
        SysSettingsEncoderPage *page =
            (SysSettingsEncoderPage *)getPage(PAGE_ID_SYS_SETTINGS_ENCODER);
        if (page) {
            page->movingSpeedDown = (uint8_t)value.getInt();
        }
    }
#endif
}

void data_sys_encoder_installed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(OPTION_ENCODER);
    }
}

void data_sys_display_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)persist_conf::devConf.displayState;
    }
}

void data_sys_display_brightness(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(persist_conf::devConf.displayBrightness);
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = DISPLAY_BRIGHTNESS_MIN;
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = DISPLAY_BRIGHTNESS_MAX;
    } else if (operation == DATA_OPERATION_SET) {
        persist_conf::setDisplayBrightness((uint8_t)value.getInt());
    }
}

void data_channel_coupling_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        if (iChannel == 1) {
            if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
                value = 1;
            } else if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
                value = 2;
            } else {
                value = 0;
            }
        } else {
            value = 0;
        }
    }
}

void data_channel_trigger_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = (ChSettingsTriggerPage *)getPage(PAGE_ID_CH_SETTINGS_TRIGGER);
        value = MakeEnumDefinitionValue(page ? page->triggerMode : channel_dispatcher::getVoltageTriggerMode(g_powerChannel->channelAddress), ENUM_DEFINITION_CHANNEL_TRIGGER_MODE);
    }
}

void data_channel_u_trigger_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET || operation == DATA_OPERATION_GET_EDIT_VALUE) {
        auto page = (SysSettingsRampAndDelayPage *)getPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
        if (page) {
            value = MakeValue(page->triggerVoltage[cursor], UNIT_VOLT);
        } else {
            auto page = (ChSettingsTriggerPage *)getPage(PAGE_ID_CH_SETTINGS_TRIGGER);
            if (page) {
                value = MakeValue(page->triggerVoltage, UNIT_VOLT);
            } else {
                value = MakeValue(channel_dispatcher::getTriggerVoltage(g_powerChannel->channelAddress), UNIT_VOLT);
            }
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = (SysSettingsRampAndDelayPage *)getPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
        if (page) {
            page->setTriggerVoltage(cursor, value.getFloat());
        } else {
            auto page = (ChSettingsTriggerPage *)getPage(PAGE_ID_CH_SETTINGS_TRIGGER);
            if (page) {
                page->triggerVoltage = value.getFloat();
            } else {
                channel_dispatcher::setTriggerVoltage(g_powerChannel->channelAddress, value.getFloat());
            }
        }
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "Voltage step";
    } else {
        data_channel_u_edit(operation, widgetCursor, value);
    }
}

void data_channel_i_trigger_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET || operation == DATA_OPERATION_GET_EDIT_VALUE) {
        auto page = (SysSettingsRampAndDelayPage *)getPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
        if (page) {
            value = MakeValue(page->triggerCurrent[cursor], UNIT_AMPER);
        } else {
            auto page = (ChSettingsTriggerPage *)getPage(PAGE_ID_CH_SETTINGS_TRIGGER);
            if (page) {
                value = MakeValue(page->triggerCurrent, UNIT_AMPER);
            } else {
                value = MakeValue(channel_dispatcher::getTriggerCurrent(g_powerChannel->channelAddress), UNIT_AMPER);
            }
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = (SysSettingsRampAndDelayPage *)getPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
        if (page) {
            page->setTriggerCurrent(cursor, value.getFloat());
        } else {
            auto page = (ChSettingsTriggerPage *)getPage(PAGE_ID_CH_SETTINGS_TRIGGER);
            if (page) {
                page->triggerCurrent = value.getFloat();
            } else {
                channel_dispatcher::setTriggerCurrent(g_powerChannel->channelAddress, value.getFloat());
            }
        } 
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "Current step";
    } else {
        data_channel_i_edit(operation, widgetCursor, value);
    }
}

void data_channel_list_count(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        uint16_t listCount;

        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            listCount = page->m_listCount;
        } else {
            listCount = list::getListCount(*g_powerChannel);
        }
        
        if (listCount > 0) {
            value = Value(listCount);
        } else {
            value = INFINITY_SYMBOL;
        }
    }
}

void data_channel_trigger_on_list_stop(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        TriggerOnListStop triggerOnListStop;

        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            triggerOnListStop = page->m_triggerOnListStop;
        } else {
            triggerOnListStop = channel_dispatcher::getTriggerOnListStop(g_powerChannel->channelAddress);
        }
        
        value = MakeEnumDefinitionValue(triggerOnListStop, ENUM_DEFINITION_CHANNEL_TRIGGER_ON_LIST_STOP);
    }
}

void data_channel_lists(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        value = page->m_listVersion;
    } else if (operation == DATA_OPERATION_COUNT) {
        value = LIST_ITEMS_PER_PAGE;
    } else if (operation == DATA_OPERATION_GET_FLOAT_LIST_LENGTH) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            value = page->getMaxListLength();
        }
    }
}

void data_channel_list_index(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            int iPage = page->getPageIndex();
            int iRow = iPage * LIST_ITEMS_PER_PAGE + cursor;
            value = iRow + 1;
        }
    }
}

void data_channel_list_dwell(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            int iPage = page->getPageIndex();
            int iRow = iPage * LIST_ITEMS_PER_PAGE + cursor;
            if (iRow < page->m_dwellListLength) {
                value = MakeValue(page->m_dwellList[iRow], UNIT_SECOND);
            } else {
                value = Value(EMPTY_VALUE);
            }
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(LIST_DWELL_MIN, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(LIST_DWELL_MAX, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_DEF) {
        value = MakeValue(LIST_DWELL_DEF, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_FLOAT_LIST_LENGTH) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            value = page->m_dwellListLength;
        }
    } else if (operation == DATA_OPERATION_GET_FLOAT_LIST) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            value = MakeFloatListValue(page->m_dwellList);
        }
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        static float values[] = { 0.001f, 0.01f, 0.1f, 1.0f };

        StepValues *stepValues = getStepValues(value);

        stepValues->values = values;
        stepValues->count = sizeof(values) / sizeof(float);
        stepValues->unit = UNIT_SECOND;

        stepValues->encoderSettings.accelerationEnabled = true;
        stepValues->encoderSettings.range = 10.0f * stepValues->values[0];
        stepValues->encoderSettings.step = stepValues->values[0];
        stepValues->encoderSettings.mode = edit_mode_step::g_listDwellEncoderMode;

        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        edit_mode_step::g_listDwellEncoderMode = (EncoderMode)value.getInt();
    }
}

void data_channel_list_dwell_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            int iPage = page->getPageIndex();
            int iRow = iPage * LIST_ITEMS_PER_PAGE + cursor;
            value = iRow <= page->m_dwellListLength;
        }
    }
}

void data_channel_list_voltage(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            int iPage = page->getPageIndex();
            int iRow = iPage * LIST_ITEMS_PER_PAGE + cursor;
            if (iRow < page->m_voltageListLength) {
                value = MakeValue(page->m_voltageList[iRow], UNIT_VOLT);
            } else {
                value = Value(EMPTY_VALUE);
            }
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(channel_dispatcher::getUMin(g_powerChannel->channelAddress), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(channel_dispatcher::getUMax(g_powerChannel->channelAddress), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_GET_DEF) {
        value = MakeValue(channel_dispatcher::getUDef(g_powerChannel->channelAddress), UNIT_VOLT);
    } else if (operation == DATA_OPERATION_GET_FLOAT_LIST_LENGTH) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            value = page->m_voltageListLength;
        }
    } else if (operation == DATA_OPERATION_GET_FLOAT_LIST) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            value = MakeFloatListValue(page->m_voltageList);
        }
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        StepValues *stepValues = getStepValues(value);

		WidgetCursor uEditWidgetCursor = widgetCursor;
		uEditWidgetCursor.cursor = g_powerChannel->powerChannelIndex;
        data_channel_u_edit(operation, uEditWidgetCursor, value);

        auto channelParams = channel_dispatcher::getChannelParams(g_powerChannel->channelAddress);
        stepValues->encoderSettings.range = channelParams->U_MAX;
        stepValues->encoderSettings.step = channelParams->U_RESOLUTION;
        stepValues->encoderSettings.mode = edit_mode_step::g_listVoltageEncoderMode;

        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        edit_mode_step::g_listVoltageEncoderMode = (EncoderMode)value.getInt();
    }
}

void data_channel_list_voltage_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            int iPage = page->getPageIndex();
            int iRow = iPage * LIST_ITEMS_PER_PAGE + cursor;
            value = iRow <= page->m_voltageListLength;
        }
    }
}

void data_channel_list_current(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            int iPage = page->getPageIndex();
            int iRow = iPage * LIST_ITEMS_PER_PAGE + cursor;
            if (iRow < page->m_currentListLength) {
                value = MakeValue(page->m_currentList[iRow], UNIT_AMPER);
            } else {
                value = Value(EMPTY_VALUE);
            }
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value =
            MakeValue(channel_dispatcher::getIMin(g_powerChannel->channelAddress), UNIT_AMPER);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value =
            MakeValue(channel_dispatcher::getIMax(g_powerChannel->channelAddress), UNIT_AMPER);
    } else if (operation == DATA_OPERATION_GET_DEF) {
        value = MakeValue(channel_dispatcher::getIDef(g_powerChannel->channelAddress), UNIT_AMPER);
    } else if (operation == DATA_OPERATION_GET_FLOAT_LIST_LENGTH) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            value = page->m_currentListLength;
        }
    } else if (operation == DATA_OPERATION_GET_FLOAT_LIST) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            ChSettingsListsPage *page = (ChSettingsListsPage *)getActivePage();
            value = MakeFloatListValue(page->m_currentList);
        }
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        StepValues *stepValues = getStepValues(value);

        data_channel_i_edit(operation, widgetCursor, value);

        auto channelParams = channel_dispatcher::getChannelParams(g_powerChannel->channelAddress);
        stepValues->encoderSettings.range = channelParams->I_MAX;
        stepValues->encoderSettings.step = channelParams->I_RESOLUTION;
        stepValues->encoderSettings.mode = edit_mode_step::g_listCurrentEncoderMode;

        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        edit_mode_step::g_listCurrentEncoderMode = (EncoderMode)value.getInt();
    }
}

void data_channel_list_current_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            int iPage = page->getPageIndex();
            int iRow = iPage * LIST_ITEMS_PER_PAGE + cursor;
            value = iRow <= page->m_currentListLength;
        }
    }
}

void data_channel_lists_previous_page_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            int iPage = page->getPageIndex();
            value = iPage > 0;
        }
    }
}

void data_channel_lists_next_page_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            int iPage = page->getPageIndex();
            value = (iPage < page->getNumPages() - 1);
        }
    }
}

void data_channel_lists_cursor(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
    if (page) {
        if (operation == DATA_OPERATION_GET) {
            value = Value(page->m_iCursor);
        } else if (operation == DATA_OPERATION_SET) {
            page->m_iCursor = value.getInt();
            page->moveCursorToFirstAvailableCell();
        }
    }
}

void data_channel_lists_insert_menu_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            value = page->getRowIndex() < page->getMaxListLength();
        }
    }
}

void data_channel_lists_delete_menu_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            value = page->getMaxListLength();
        }
    }
}

void data_channel_lists_delete_row_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            value = page->getRowIndex() < page->getMaxListLength();
        }
    }
}

void data_channel_lists_clear_column_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            value = page->getRowIndex() < page->getMaxListLength();
        }
    }
}

void data_channel_lists_delete_rows_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        ChSettingsListsPage *page = (ChSettingsListsPage *)getPage(PAGE_ID_CH_SETTINGS_LISTS);
        if (page) {
            value = page->getRowIndex() < page->getMaxListLength();
        }
    }
}

void data_trigger_source(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsTriggerPage *page =
            (SysSettingsTriggerPage *)getPage(PAGE_ID_SYS_SETTINGS_TRIGGER);
        if (page) {
            value = MakeEnumDefinitionValue(page->m_source, ENUM_DEFINITION_TRIGGER_SOURCE);
        }
    }
}

void data_trigger_delay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsTriggerPage *page =
            (SysSettingsTriggerPage *)getPage(PAGE_ID_SYS_SETTINGS_TRIGGER);
        if (page) {
            value = MakeValue(page->m_delay, UNIT_SECOND);
        }
    }
}

void data_trigger_initiate_continuously(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsTriggerPage *page =
            (SysSettingsTriggerPage *)getPage(PAGE_ID_SYS_SETTINGS_TRIGGER);
        if (page) {
            value = page->m_initiateContinuously;
        }
    }
}

void data_trigger_initiate_all(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsTriggerPage *page =
            (SysSettingsTriggerPage *)getPage(PAGE_ID_SYS_SETTINGS_TRIGGER);
        if (page) {
            value = page->m_initiateAll;
        }
    }
}


void data_trigger_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = trigger::getState();
    }
}

void data_trigger_is_initiated(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        value = (trigger::isInitiated() || trigger::isTriggered()) && channel_dispatcher::getVoltageTriggerMode(ChannelAddress{slotIndex, subchannelIndex}) != TRIGGER_MODE_FIXED;
    }
}

void data_trigger_is_manual(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = trigger::g_triggerSource == trigger::SOURCE_MANUAL && !trigger::isTriggered();
    }
}

void data_channel_has_support_for_current_dual_range(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        value = channel_dispatcher::hasSupportForCurrentDualRange(ChannelAddress{slotIndex, subchannelIndex});
    }
}

void data_channel_ranges_supported(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = channel_dispatcher::hasSupportForCurrentDualRange(g_powerChannel->channelAddress);
    }
}

void data_channel_ranges_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = MakeEnumDefinitionValue(channel_dispatcher::getCurrentRangeSelectionMode(g_powerChannel->channelAddress),
                                        ENUM_DEFINITION_CHANNEL_CURRENT_RANGE_SELECTION_MODE);
    }
}

void data_channel_ranges_auto_ranging(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = channel_dispatcher::isAutoSelectCurrentRangeEnabled(g_powerChannel->channelAddress);
    }
}

void data_channel_ranges_currently_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        value = MakeEnumDefinitionValue(
            (channel_dispatcher::getCurrentRangeSelectionMode(ChannelAddress{slotIndex, subchannelIndex}) == CURRENT_RANGE_SELECTION_USE_BOTH ? 2 : 0) +
                channel_dispatcher::getCurrentCurrentRange(ChannelAddress{slotIndex, subchannelIndex}),
            ENUM_DEFINITION_CHANNEL_CURRENT_RANGE
        );
    }
}

void data_text_message(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(getTextMessageVersion(), VALUE_TYPE_TEXT_MESSAGE);
    }
}

void data_serial_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(serial::g_testResult);
    }
}

void data_serial_is_connected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(serial::isConnected());
    }
}

void data_io_pins(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = 4;
    }
}

void data_io_pins_inhibit_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        if (io_pins::isInhibited()) {
            value = 1;
        } else {
            const io_pins::IOPin &inputPin1 = io_pins::g_ioPins[0];
            const io_pins::IOPin &inputPin2 = io_pins::g_ioPins[1];
            if (inputPin1.function == io_pins::FUNCTION_INHIBIT || inputPin2.function == io_pins::FUNCTION_INHIBIT) {
                value = 0;
            } else {
                value = 2;
            }
        }
    } else if (operation == DATA_OPERATION_IS_BLINKING) {
        value = io_pins::isInhibited();
    }
}

void data_io_pin_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
		const char *g_pin_label[] = {
			"#1 Din1",
			"#2 Din2",
			"#3 Dout1",
			"#4 Dout2",
		};
        value = g_pin_label[cursor];
    }
}

void data_io_pin_polarity(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
        if (page) {
            value = MakeEnumDefinitionValue(page->m_polarity[cursor], ENUM_DEFINITION_IO_PINS_POLARITY);
        }
    }
}

void data_io_pin_function(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
        if (page) {
            if (page->m_function[cursor] == io_pins::FUNCTION_PWM) {
                value = 0;
            } else if (page->m_function[cursor] == io_pins::FUNCTION_UART) {
				value = 1;
            } else {
                value = 2;
            }
        }
    }
}

void data_io_pin_function_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
        if (page) {
            if (cursor == DIN1) {
                value = MakeEnumDefinitionValue(page->m_function[cursor], ENUM_DEFINITION_IO_PINS_INPUT1_FUNCTION_WITH_DLOG_TRIGGER);
            } else if (cursor == DIN2) {
				value = MakeEnumDefinitionValue(page->m_function[cursor], ENUM_DEFINITION_IO_PINS_INPUT2_FUNCTION_WITH_DLOG_TRIGGER);
			} else if (cursor == DOUT1) {
				value = MakeEnumDefinitionValue(page->m_function[cursor], ENUM_DEFINITION_IO_PINS_OUTPUT1_FUNCTION);
			} else {
                value = MakeEnumDefinitionValue(page->m_function[cursor], ENUM_DEFINITION_IO_PINS_OUTPUT2_FUNCTION);
            }
        }
    }
}

void data_io_pin_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
        if (page) {
            int pin = cursor;
            if (page->m_function[pin] == io_pins::FUNCTION_NONE) {
                value = 4; // Unassigned
            } else {
                int state = io_pins::getPinState(cursor);

                if (page->m_polarity[pin] != io_pins::g_ioPins[pin].polarity) {
                    state = state ? 0 : 1;
                }

                if (pin >= 2 && page->m_function[pin] == io_pins::FUNCTION_OUTPUT && io_pins::g_ioPins[pin].function == io_pins::FUNCTION_OUTPUT) {
                    if (state) {
                        value = 3; // Active_Changeable
                    } else {
                        value = 2; // Inactive_Changeable
                    }
                } else {
                    value = state; // Active or Inactive
                }
            }
        }
    }
}

void data_io_pin_pwm_frequency(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_IO_PIN_PWM_FREQUENCY;
        if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
            value = g_focusEditValue;
        } else if (focused && getActivePageId() == PAGE_ID_EDIT_MODE_KEYPAD && edit_mode_keypad::g_keypad->isEditing()) {
            data_keypad_text(operation, widgetCursor, value);
        } else {
            SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
            if (page && page->getDirty()) {
                value = MakeValue(page->getPwmFrequency(cursor), UNIT_HERTZ);
            } else {
                value = MakeValue(io_pins::getPwmFrequency(cursor), UNIT_HERTZ);
            }
        }
    } else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(io_pins::PWM_MIN_FREQUENCY, UNIT_HERTZ);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(io_pins::PWM_MAX_FREQUENCY, UNIT_HERTZ);
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "PWM frequency";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_HERTZ;
    } else if (operation == DATA_OPERATION_SET) {
        SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
        if (page && page->getDirty()) {
            page->setPwmFrequency(cursor, value.getFloat());
        } else {
            io_pins::setPwmFrequency(cursor, value.getFloat());
        }
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        static float values[] = { 1.0f, 100.0f, 1000.0f, 10000.0f };

        StepValues *stepValues = getStepValues(value);

        stepValues->values = values;
        stepValues->count = sizeof(values) / sizeof(float);
        stepValues->unit = UNIT_HERTZ;

        stepValues->encoderSettings.accelerationEnabled = true;

        SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
        float fvalue = page && page->getDirty() ? page->getPwmFrequency(cursor) : io_pins::getPwmFrequency(cursor);
        float step = MAX(powf(10.0f, floorf(log10f(fabsf(fvalue))) - 1), 0.001f);

        stepValues->encoderSettings.range = step * 5.0f;
        stepValues->encoderSettings.step = step;

        stepValues->encoderSettings.mode = eez::psu::gui::edit_mode_step::g_frequencyEncoderMode;

        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        eez::psu::gui::edit_mode_step::g_frequencyEncoderMode = (EncoderMode)value.getInt();
    }
}

void data_io_pin_pwm_duty(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        bool focused = g_focusCursor == widgetCursor && g_focusDataId == DATA_ID_IO_PIN_PWM_DUTY;
        if (focused && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
            value = g_focusEditValue;
        } else if (focused && getActivePageId() == PAGE_ID_EDIT_MODE_KEYPAD && edit_mode_keypad::g_keypad->isEditing()) {
            data_keypad_text(operation, widgetCursor, value);
        } else {
            SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
            if (page && page->getDirty()) {
                value = MakeValue(page->getPwmDuty(cursor), UNIT_PERCENT);
            } else {
                value = MakeValue(io_pins::getPwmDuty(cursor), UNIT_PERCENT);
            }
        }
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(io_pins::PWM_MIN_DUTY, UNIT_PERCENT);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(io_pins::PWM_MAX_DUTY, UNIT_PERCENT);
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = "PWM duty cycle";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_PERCENT;
    } else if (operation == DATA_OPERATION_SET) {
        SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
        if (page && page->getDirty()) {
            page->setPwmDuty(cursor, value.getFloat());
        } else {
            io_pins::setPwmDuty(cursor, value.getFloat());
        }
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        static float values[] = { 0.1f, 0.5f, 1.0f, 5.0f };

        StepValues *stepValues = getStepValues(value);

        stepValues->values = values;
        stepValues->count = sizeof(values) / sizeof(float);
        stepValues->unit = UNIT_PERCENT;

        stepValues->encoderSettings.accelerationEnabled = false;
        stepValues->encoderSettings.range = 100.0f;
        stepValues->encoderSettings.step = 1.0f;

        stepValues->encoderSettings.mode = eez::psu::gui::edit_mode_step::g_dutyEncoderMode;

        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        eez::psu::gui::edit_mode_step::g_dutyEncoderMode = (EncoderMode)value.getInt();
    } 
}

void data_io_pin_uart_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
		if (page) {
			value = MakeEnumDefinitionValue(page->m_uartMode, ENUM_DEFINITION_UART_MODE);
		}
	}
}

void data_io_pin_is_uart_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
		if (page) {
			value = page->m_function[0] == io_pins::FUNCTION_UART;
		}
	}
}

void data_io_pin_uart_baud(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
		if (page) {
			value = (int)page->m_uartBaudRate;
		}
	}
}

void data_io_pin_uart_data_bits(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
		if (page) {
			value = (int)page->m_uartDataBits;
		}
	}
}

void data_io_pin_uart_parity(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
		if (page) {
			value = page->m_uartParity == 0 ? "None" : page->m_uartParity == 1 ? "Even" : "Odd";
		}
	}
}

void data_io_pin_uart_stop_bits(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		SysSettingsIOPinsPage *page = (SysSettingsIOPinsPage *)getPage(PAGE_ID_SYS_SETTINGS_IO);
		if (page) {
			value = (int)page->m_uartStopBits;
		}
	}
}

void data_ntp_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page) {
            value = page->ntpEnabled;
        } else {
            value = persist_conf::isNtpEnabled();
        }
    }
}

void data_ntp_server(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page =
            (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        if (page) {
            value = page->ntpServer[0] ? page->ntpServer : "<not specified>";
        }
    }
}

void data_sys_display_background_luminosity_step(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(persist_conf::devConf.displayBackgroundLuminosityStep);
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = DISPLAY_BACKGROUND_LUMINOSITY_STEP_MIN;
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = DISPLAY_BACKGROUND_LUMINOSITY_STEP_MAX;
    } else if (operation == DATA_OPERATION_SET) {
        persist_conf::setDisplayBackgroundLuminosityStep((uint8_t)value.getInt());
    }
}

#if defined(EEZ_PLATFORM_SIMULATOR)

void data_simulator_load_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	if (operation == DATA_OPERATION_GET) {
		if (cursor >= 0 && cursor < CH_NUM) {
			int slotIndex, subchannelIndex;
			channel_dispatcher::getChannelAddressFromPowerChannelIndex(cursor, slotIndex, subchannelIndex);
			value = channel_dispatcher::getLoadEnabled(ChannelAddress{slotIndex, subchannelIndex}) ? 1 : 0;
		} else {
			value = 0;
		}
	}
}

void data_simulator_load(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
	if (operation == DATA_OPERATION_GET) {
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(cursor, slotIndex, subchannelIndex);
        value = MakeValue(channel_dispatcher::getLoad(ChannelAddress{slotIndex, subchannelIndex}), UNIT_OHM);
	}
}

void data_simulator_load_state2(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
		if (cursor + 1 < CH_NUM) {
			int slotIndex, subchannelIndex;
			channel_dispatcher::getChannelAddressFromPowerChannelIndex(cursor + 1, slotIndex, subchannelIndex);
			value = channel_dispatcher::getLoadEnabled(ChannelAddress{slotIndex, subchannelIndex}) ? 1 : 0;
		}
    }
}

void data_simulator_load2(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(cursor + 1, slotIndex, subchannelIndex);
        value = MakeValue(channel_dispatcher::getLoad(ChannelAddress{slotIndex, subchannelIndex}), UNIT_OHM);
    }
}

#endif

void data_channel_active_coupled_led(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(cursor, slotIndex, subchannelIndex);
        if (channel_dispatcher::isOutputEnabled(ChannelAddress{slotIndex, subchannelIndex})) {
            if (cursor == 0 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
                value = 2;
            } else if (cursor == 1 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
                value = 0;
            } else if (cursor == 0 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
                value = 2;
            } else if (cursor == 1 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
                value = 0;
            } else if (cursor < 2 && channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SPLIT_RAILS) {
                value = 2;
            } else if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_COMMON_GND) {
                value = 2;
            } else {
                value = 1;
            }
        } else {
            value = 0;
        }
    }
}

void data_channels_with_list_counter_visible(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = list::g_numChannelsWithVisibleCounters;
    }
}

void data_list_counter_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        if (cursor >= 0 && cursor < list::g_numChannelsWithVisibleCounters) {
            int iChannel = list::g_channelsWithVisibleCounters[cursor];
            value = Value(iChannel, VALUE_TYPE_CHANNEL_SHORT_TITLE_WITHOUT_TRACKING_ICON);
        }
    }
}

void data_channel_list_countdown(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        if (cursor >= 0 && cursor < list::g_numChannelsWithVisibleCounters) {
            int iChannel = list::g_channelsWithVisibleCounters[cursor];
            int slotIndex, subchannelIndex;
            channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
            int32_t remaining;
            uint32_t total;
            if (channel_dispatcher::getCurrentDwellTime(ChannelAddress{slotIndex, subchannelIndex}, remaining, total) && total >= CONF_LIST_COUNDOWN_DISPLAY_THRESHOLD) {
                value = Value((uint32_t)remaining, VALUE_TYPE_COUNTDOWN);
            }
        }
    }
}

void data_channels_with_ramp_counter_visible(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = ramp::g_numChannelsWithVisibleCounters;
    }
}

void data_ramp_counter_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        if (cursor >= 0 && cursor < ramp::g_numChannelsWithVisibleCounters) {
            int iChannel = ramp::g_channelsWithVisibleCounters[cursor];
            value = Value(iChannel, VALUE_TYPE_CHANNEL_SHORT_TITLE_WITHOUT_TRACKING_ICON);
        }
    }
}

void data_channel_ramp_countdown(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        if (cursor >= 0 && cursor < ramp::g_numChannelsWithVisibleCounters) {
            int iChannel = ramp::g_channelsWithVisibleCounters[cursor];
            uint32_t remaining;
            uint32_t total;
            ramp::getCountdownTime(iChannel, remaining, total);
            if (total >= CONF_RAMP_COUNDOWN_DISPLAY_THRESHOLD) {
                value = Value(remaining, VALUE_TYPE_COUNTDOWN);
            }
        }
    }
}

void data_overlay_minimized(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = (persist_conf::devConf.overlayVisibility & OVERLAY_MINIMIZED) != 0;
	}
}

void data_overlay_hidden(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = (persist_conf::devConf.overlayVisibility & OVERLAY_HIDDEN) != 0;
	}
}

void data_overlay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    enum {
		TITLE_LIST_ICON_WIDGET,
		TITLE_RAMP_ICON_WIDGET,
		TITLE_DLOG_ICON_WIDGET,
		TITLE_MP_ICON_WIDGET,
		TITLE_FUNCGEN_ICON_WIDGET,
		TITLE_MIN_ICON_WIDGET,
		TITLE_MAX_ICON_WIDGET,
		TITLE_HIDE_ICON_WIDGET,
        LIST_ICON_WIDGET,
        LIST_GRID_WIDGET,
        RAMP_ICON_WIDGET,
        RAMP_GRID_WIDGET,
        DLOG_INFO_WIDGET,
        SCRIPT_INFO_WIDGET,
        FUNCGEN_WIDGET,
        NUM_WIDGETS
    };

    static Overlay overlay;
    static WidgetOverride widgetOverrides[NUM_WIDGETS];

    if (operation == DATA_OPERATION_GET_OVERLAY_DATA) {
        value = Value(&overlay, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_UPDATE_OVERLAY_DATA) {
		overlay.visibility = persist_conf::devConf.overlayVisibility;

        if (!overlay.widgetOverrides) {
			overlay.moved = persist_conf::devConf.overlayMoved;
			overlay.xOffsetMinimized = persist_conf::devConf.overlayXOffsetMinimized;
            overlay.yOffsetMinimized = persist_conf::devConf.overlayYOffsetMinimized;
            overlay.xOffsetMaximized = persist_conf::devConf.overlayXOffsetMaximized;
            overlay.yOffsetMaximized = persist_conf::devConf.overlayYOffsetMaximized;
        }

        overlay.widgetOverrides = widgetOverrides;

        bool areListCountersVisible = list::g_numChannelsWithVisibleCounters > 0;
        bool areRampCountersVisible = ramp::g_numChannelsWithVisibleCounters > 0;
        bool isDlogVisible = !dlog_record::isIdle();
        bool isScriptVisible = !scripting::isIdle();
        bool isFunctionGeneratorVisible = function_generator::isActive();

        bool isHidden = (overlay.visibility & OVERLAY_HIDDEN) != 0;
        bool isMinimized = (overlay.visibility & OVERLAY_MINIMIZED) != 0;

		auto isDC = get(widgetCursor, DATA_ID_FUNCTION_GENERATOR_IS_DC).getInt();
		auto hasModeSelect = get(widgetCursor, DATA_ID_FUNCTION_GENERATOR_HAS_MODE_SELECT).getInt();
		auto hasDutyCycle = get(widgetCursor, DATA_ID_FUNCTION_GENERATOR_HAS_DUTY_CYCLE).getInt();

        int state = 0;
        if (!isHidden && (areListCountersVisible || areRampCountersVisible || isDlogVisible || isScriptVisible || isFunctionGeneratorVisible)) {
            state = 0;

            if (list::g_numChannelsWithVisibleCounters > 0) {
                if (list::g_numChannelsWithVisibleCounters > 4) {
                    state |= 1;
                } else if (list::g_numChannelsWithVisibleCounters > 2) {
                    state |= 2;
                } else if (list::g_numChannelsWithVisibleCounters == 2) {
                    state |= 3;
                } else {
                    state |= 4;
                }
            }

            if (ramp::g_numChannelsWithVisibleCounters > 0) {
                if (ramp::g_numChannelsWithVisibleCounters > 4) {
                    state |= 1 << 4;
                } else if (ramp::g_numChannelsWithVisibleCounters > 2) {
                    state |= 2 << 4;
                } else if (ramp::g_numChannelsWithVisibleCounters == 2) {
                    state |= 3 << 4;
                } else {
                    state |= 4 << 4;
                }
            }

            if (isDlogVisible) {
                state |= 1 << 8;
            }

            if (isScriptVisible) {
                state |= 1 << 9;
            }

            if (isFunctionGeneratorVisible) {
                state |= 1 << 10;
            }

			if (isMinimized) {
				state |= 1 << 11;
			}

			if (isDC) {
				state |= 1 << 12;
			}

			if (hasModeSelect) {
				state |= 1 << 13;
			}

			if (hasDutyCycle) {
				state |= 1 << 14;
			}
		}

        if (overlay.state != state) {
            overlay.state = state;
			if (state > 0) {
				WidgetCursor &widgetCursor = *(WidgetCursor *)value.getVoidPointer();

				auto containerWidget = (ContainerWidget *)widgetCursor.widget;

				const Widget *titleListIconWidget = containerWidget->widgets[TITLE_LIST_ICON_WIDGET];
				const Widget *titleRampIconWidget = containerWidget->widgets[TITLE_RAMP_ICON_WIDGET];
				const Widget *titleDlogIconWidget = containerWidget->widgets[TITLE_DLOG_ICON_WIDGET];
				const Widget *titleMpIconWidget = containerWidget->widgets[TITLE_MP_ICON_WIDGET];
				const Widget *titleFuncgenIconWidget = containerWidget->widgets[TITLE_FUNCGEN_ICON_WIDGET];
				const Widget *titleMinIconWidget = containerWidget->widgets[TITLE_MIN_ICON_WIDGET];
				const Widget *titleMaxIconWidget = containerWidget->widgets[TITLE_MAX_ICON_WIDGET];
				const Widget *titleHideIconWidget = containerWidget->widgets[TITLE_HIDE_ICON_WIDGET];

				const Widget *listIconWidget = containerWidget->widgets[LIST_ICON_WIDGET];
				const Widget *listGridWidget = containerWidget->widgets[LIST_GRID_WIDGET];
				const Widget *rampIconWidget = containerWidget->widgets[RAMP_ICON_WIDGET];
				const Widget *rampGridWidget = containerWidget->widgets[RAMP_GRID_WIDGET];
				const Widget *dlogInfoWidget = containerWidget->widgets[DLOG_INFO_WIDGET];
				const Widget *scriptInfoWidget = containerWidget->widgets[SCRIPT_INFO_WIDGET];
				const Widget *funcgenWidget = containerWidget->widgets[FUNCGEN_WIDGET];

				if (overlay.visibility == OVERLAY_MINIMIZED) {
					auto x = titleListIconWidget->x;

					if (list::g_numChannelsWithVisibleCounters > 0) {
						widgetOverrides[TITLE_LIST_ICON_WIDGET].isVisible = true;
						widgetOverrides[TITLE_LIST_ICON_WIDGET].x = x;
						x += titleListIconWidget->width;
						widgetOverrides[TITLE_LIST_ICON_WIDGET].y = titleListIconWidget->y;
						widgetOverrides[TITLE_LIST_ICON_WIDGET].w = titleListIconWidget->width;
						widgetOverrides[TITLE_LIST_ICON_WIDGET].h = titleListIconWidget->height;

						overlay.width += titleListIconWidget->width;
					} else {
						widgetOverrides[TITLE_LIST_ICON_WIDGET].isVisible = true;
					}

					if (ramp::g_numChannelsWithVisibleCounters > 0) {
						widgetOverrides[TITLE_RAMP_ICON_WIDGET].isVisible = true;
						widgetOverrides[TITLE_RAMP_ICON_WIDGET].x = x;
						x += titleRampIconWidget->width;
						widgetOverrides[TITLE_RAMP_ICON_WIDGET].y = titleRampIconWidget->y;
						widgetOverrides[TITLE_RAMP_ICON_WIDGET].w = titleRampIconWidget->width;
						widgetOverrides[TITLE_RAMP_ICON_WIDGET].h = titleRampIconWidget->height;

						overlay.width += titleRampIconWidget->width;
					} else {
						widgetOverrides[TITLE_RAMP_ICON_WIDGET].isVisible = false;
					}

					if (isDlogVisible) {
						widgetOverrides[TITLE_DLOG_ICON_WIDGET].isVisible = true;
						widgetOverrides[TITLE_DLOG_ICON_WIDGET].x = x;
						x += titleDlogIconWidget->width;
						widgetOverrides[TITLE_DLOG_ICON_WIDGET].y = titleDlogIconWidget->y;
						widgetOverrides[TITLE_DLOG_ICON_WIDGET].w = titleDlogIconWidget->width;
						widgetOverrides[TITLE_DLOG_ICON_WIDGET].h = titleDlogIconWidget->height;

						overlay.width += titleDlogIconWidget->width;
					} else {
						widgetOverrides[TITLE_DLOG_ICON_WIDGET].isVisible = false;
					}

					if (isScriptVisible) {
						widgetOverrides[TITLE_MP_ICON_WIDGET].isVisible = true;
						widgetOverrides[TITLE_MP_ICON_WIDGET].x = x;
						x += titleMpIconWidget->width;
						widgetOverrides[TITLE_MP_ICON_WIDGET].y = titleMpIconWidget->y;
						widgetOverrides[TITLE_MP_ICON_WIDGET].w = titleMpIconWidget->width;
						widgetOverrides[TITLE_MP_ICON_WIDGET].h = titleMpIconWidget->height;

						overlay.width += titleMpIconWidget->width;
					} else {
						widgetOverrides[TITLE_MP_ICON_WIDGET].isVisible = false;
					}

					if (isFunctionGeneratorVisible) {
						widgetOverrides[TITLE_FUNCGEN_ICON_WIDGET].isVisible = true;
						widgetOverrides[TITLE_FUNCGEN_ICON_WIDGET].x = x;
						x += titleFuncgenIconWidget->width;
						widgetOverrides[TITLE_FUNCGEN_ICON_WIDGET].y = titleFuncgenIconWidget->y;
						widgetOverrides[TITLE_FUNCGEN_ICON_WIDGET].w = titleFuncgenIconWidget->width;
						widgetOverrides[TITLE_FUNCGEN_ICON_WIDGET].h = titleFuncgenIconWidget->height;

						overlay.width += titleFuncgenIconWidget->width;
					} else {
						widgetOverrides[TITLE_FUNCGEN_ICON_WIDGET].isVisible = false;
					}

					widgetOverrides[TITLE_MIN_ICON_WIDGET].isVisible = false;

					x += 5;

					widgetOverrides[TITLE_MAX_ICON_WIDGET].isVisible = true;
					widgetOverrides[TITLE_MAX_ICON_WIDGET].x = x;
					x += titleMaxIconWidget->width;
					widgetOverrides[TITLE_MAX_ICON_WIDGET].y = titleMaxIconWidget->y;
					widgetOverrides[TITLE_MAX_ICON_WIDGET].w = titleMaxIconWidget->width;
					widgetOverrides[TITLE_MAX_ICON_WIDGET].h = titleMaxIconWidget->height;

					widgetOverrides[TITLE_HIDE_ICON_WIDGET].isVisible = true;
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].x = x;
					x += titleHideIconWidget->width;
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].y = titleHideIconWidget->y;
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].w = titleHideIconWidget->width;
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].h = titleHideIconWidget->height;

					overlay.width = x + widgetCursor.widget->width - (titleHideIconWidget->x + titleHideIconWidget->width);
					overlay.height = widgetCursor.widget->height - (widgetCursor.widget->height - (funcgenWidget->y + funcgenWidget->height));
				} else {
					widgetOverrides[TITLE_LIST_ICON_WIDGET].isVisible = false;
					widgetOverrides[TITLE_RAMP_ICON_WIDGET].isVisible = false;
					widgetOverrides[TITLE_DLOG_ICON_WIDGET].isVisible = false;
					widgetOverrides[TITLE_MP_ICON_WIDGET].isVisible = false;
					widgetOverrides[TITLE_FUNCGEN_ICON_WIDGET].isVisible = false;

					widgetOverrides[TITLE_MIN_ICON_WIDGET].isVisible = true;
					widgetOverrides[TITLE_MIN_ICON_WIDGET].y = titleMinIconWidget->y;
					widgetOverrides[TITLE_MIN_ICON_WIDGET].w = titleMinIconWidget->width;
					widgetOverrides[TITLE_MIN_ICON_WIDGET].h = titleMinIconWidget->height;

					widgetOverrides[TITLE_MAX_ICON_WIDGET].isVisible = false;

					widgetOverrides[TITLE_HIDE_ICON_WIDGET].isVisible = true;
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].y = titleHideIconWidget->y;
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].w = titleHideIconWidget->width;
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].h = titleHideIconWidget->height;

					overlay.width = widgetCursor.widget->width;
					overlay.height = widgetCursor.widget->height;
				}

				if (!isMinimized && list::g_numChannelsWithVisibleCounters <= 1 && ramp::g_numChannelsWithVisibleCounters <= 1 && !isDlogVisible && !isScriptVisible && !isFunctionGeneratorVisible) {
					overlay.width -= listGridWidget->width / 2;
				}

				if (!isMinimized && list::g_numChannelsWithVisibleCounters > 0) {
					widgetOverrides[LIST_ICON_WIDGET].isVisible = true;
					widgetOverrides[LIST_ICON_WIDGET].x = listIconWidget->x;
					widgetOverrides[LIST_ICON_WIDGET].y = listIconWidget->y;
					widgetOverrides[LIST_ICON_WIDGET].w = listIconWidget->width;
					widgetOverrides[LIST_ICON_WIDGET].h = listIconWidget->height;

					widgetOverrides[LIST_GRID_WIDGET].isVisible = true;
					widgetOverrides[LIST_GRID_WIDGET].x = listGridWidget->x;
					widgetOverrides[LIST_GRID_WIDGET].y = listGridWidget->y;
					widgetOverrides[LIST_GRID_WIDGET].w = listGridWidget->width;

					if (list::g_numChannelsWithVisibleCounters > 4) {
						widgetOverrides[LIST_GRID_WIDGET].h = 3 * listGridWidget->height;
						overlay.height += 2 * listGridWidget->height;
					} else if (list::g_numChannelsWithVisibleCounters > 2) {
						widgetOverrides[LIST_GRID_WIDGET].h = 2 * listGridWidget->height;
						overlay.height += listGridWidget->height;
					} else {
						widgetOverrides[LIST_GRID_WIDGET].h = listGridWidget->height;
						if (ramp::g_numChannelsWithVisibleCounters == 1) {
							widgetOverrides[LIST_GRID_WIDGET].w = listGridWidget->width / 2;
						}
					}
				} else {
					widgetOverrides[LIST_ICON_WIDGET].isVisible = false;
					widgetOverrides[LIST_GRID_WIDGET].isVisible = false;
					overlay.height -= listGridWidget->height;
				}

				if (!isMinimized && ramp::g_numChannelsWithVisibleCounters > 0) {
					widgetOverrides[RAMP_ICON_WIDGET].isVisible = true;
					widgetOverrides[RAMP_ICON_WIDGET].x = rampIconWidget->x;
					widgetOverrides[RAMP_ICON_WIDGET].y = overlay.height - (widgetCursor.widget->height - rampIconWidget->y);
					widgetOverrides[RAMP_ICON_WIDGET].w = rampIconWidget->width;
					widgetOverrides[RAMP_ICON_WIDGET].h = rampIconWidget->height;

					widgetOverrides[RAMP_GRID_WIDGET].isVisible = true;
					widgetOverrides[RAMP_GRID_WIDGET].x = rampGridWidget->x;
					widgetOverrides[RAMP_GRID_WIDGET].y = overlay.height - (widgetCursor.widget->height - rampGridWidget->y);
					widgetOverrides[RAMP_GRID_WIDGET].w = rampGridWidget->width;

					if (ramp::g_numChannelsWithVisibleCounters > 4) {
						widgetOverrides[RAMP_GRID_WIDGET].h = 3 * rampGridWidget->height;
						overlay.height += 2 * rampGridWidget->height;
					} else if (ramp::g_numChannelsWithVisibleCounters > 2) {
						widgetOverrides[RAMP_GRID_WIDGET].h = 2 * rampGridWidget->height;
						overlay.height += rampGridWidget->height;
					} else {
						widgetOverrides[RAMP_GRID_WIDGET].h = rampGridWidget->height;
						if (ramp::g_numChannelsWithVisibleCounters == 1) {
							widgetOverrides[RAMP_GRID_WIDGET].w = rampGridWidget->width / 2;
						}
					}
				} else {
					widgetOverrides[RAMP_ICON_WIDGET].isVisible = false;
					widgetOverrides[RAMP_GRID_WIDGET].isVisible = false;
					overlay.height -= rampGridWidget->height;
				}

				if (!isMinimized && isDlogVisible) {
					widgetOverrides[DLOG_INFO_WIDGET].isVisible = true;
					widgetOverrides[DLOG_INFO_WIDGET].x = dlogInfoWidget->x;
					widgetOverrides[DLOG_INFO_WIDGET].y = overlay.height - (widgetCursor.widget->height - dlogInfoWidget->y);
					widgetOverrides[DLOG_INFO_WIDGET].w = dlogInfoWidget->width;
					widgetOverrides[DLOG_INFO_WIDGET].h = dlogInfoWidget->height;
				} else {
					widgetOverrides[DLOG_INFO_WIDGET].isVisible = false;
					overlay.height -= dlogInfoWidget->height;
				}

				if (!isMinimized && isScriptVisible) {
					widgetOverrides[SCRIPT_INFO_WIDGET].isVisible = true;
					widgetOverrides[SCRIPT_INFO_WIDGET].x = scriptInfoWidget->x;
					widgetOverrides[SCRIPT_INFO_WIDGET].y = overlay.height - (widgetCursor.widget->height - scriptInfoWidget->y);
					widgetOverrides[SCRIPT_INFO_WIDGET].w = scriptInfoWidget->width;
					widgetOverrides[SCRIPT_INFO_WIDGET].h = scriptInfoWidget->height;
				} else {
					widgetOverrides[SCRIPT_INFO_WIDGET].isVisible = false;
					overlay.height -= scriptInfoWidget->height;
				}

				if (!isMinimized && isFunctionGeneratorVisible) {
					widgetOverrides[FUNCGEN_WIDGET].isVisible = true;
					widgetOverrides[FUNCGEN_WIDGET].x = funcgenWidget->x;
					widgetOverrides[FUNCGEN_WIDGET].y = overlay.height - (widgetCursor.widget->height - funcgenWidget->y);
					widgetOverrides[FUNCGEN_WIDGET].w = funcgenWidget->width;
					widgetOverrides[FUNCGEN_WIDGET].h = funcgenWidget->height;

					if (isDC) {
						overlay.height -= 24;
					}
					if (!hasModeSelect && !hasDutyCycle) {
						overlay.height -= 24;
					}
				} else {
					widgetOverrides[FUNCGEN_WIDGET].isVisible = false;
					overlay.height -= funcgenWidget->height;
				}

				overlay.x = 480 - overlay.width;
				overlay.y = 240 - overlay.height;

				if (!isMinimized) {
					widgetOverrides[TITLE_MIN_ICON_WIDGET].x = overlay.width - (widgetCursor.widget->width - titleMaxIconWidget->x);
					widgetOverrides[TITLE_HIDE_ICON_WIDGET].x = overlay.width - (widgetCursor.widget->width - titleHideIconWidget->x);
				}
			}

            persist_conf::setOverlayPositions(overlay.xOffsetMinimized, overlay.yOffsetMinimized, overlay.xOffsetMaximized, overlay.yOffsetMaximized);
        }

        value = Value(&overlay, VALUE_TYPE_POINTER);
    }
}

void data_nondrag_overlay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
}

void data_is_show_live_recording(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto &recording = dlog_view::getRecording();
        value = &recording == &dlog_record::g_activeRecording;
    }
}

void data_channel_history_values(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_YT_DATA_GET_GET_VALUE_FUNC) {
        value = ChannelHistory::getChannelHistoryValueFuncs(cursor);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_REFRESH_COUNTER) {
        value = Value(0, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_SIZE) {
        value = Value(CHANNEL_HISTORY_SIZE, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        value = Value(channel_dispatcher::getCurrentHistoryValuePosition(ChannelAddress{slotIndex, subchannelIndex}) - 1, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_STYLE) {
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        int slotIndex, subchannelIndex;
        channel_dispatcher::getChannelAddressFromPowerChannelIndex(iChannel, slotIndex, subchannelIndex);
        DisplayValue displayValues[2];
        channel_dispatcher::getDisplayValues(ChannelAddress{slotIndex, subchannelIndex}, displayValues);
        // if (channel.getMode() == CHANNEL_MODE_UR) {
        //     value = Value(STYLE_ID_YT_GRAPH_UNREGULATED, VALUE_TYPE_UINT16);
        // } else {
            if (value.getUInt8() == 0) {
                value = Value(
                    displayValues[0].type == DISPLAY_VALUE_VOLTAGE ? STYLE_ID_YT_GRAPH_U_DEFAULT :
                    displayValues[0].type == DISPLAY_VALUE_CURRENT ? STYLE_ID_YT_GRAPH_I_DEFAULT :
                    STYLE_ID_YT_GRAPH_P_DEFAULT,
                    VALUE_TYPE_UINT16);
            } else {
                value = Value(
                    displayValues[1].type == DISPLAY_VALUE_VOLTAGE ? STYLE_ID_YT_GRAPH_U_DEFAULT :
                    displayValues[1].type == DISPLAY_VALUE_CURRENT ? STYLE_ID_YT_GRAPH_I_DEFAULT :
                    STYLE_ID_YT_GRAPH_P_DEFAULT,
                    VALUE_TYPE_UINT16);
            }
        // }
    } else if (operation == DATA_OPERATION_YT_DATA_GET_MIN) {
        value = getMin(widgetCursor, value.getUInt8() == 0 ? DATA_ID_CHANNEL_DISPLAY_VALUE1 : DATA_ID_CHANNEL_DISPLAY_VALUE2);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_MAX) {
        value = getDisplayValueRange(widgetCursor, value.getUInt8() == 0 ? DATA_ID_CHANNEL_DISPLAY_VALUE1 : DATA_ID_CHANNEL_DISPLAY_VALUE2);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_GRAPH_UPDATE_METHOD) {
        value = Value(psu::persist_conf::devConf.ytGraphUpdateMethod, VALUE_TYPE_UINT8);
    }
}

void data_is_single_page_on_stack(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getNumPagesOnStack() == 1 ? 1 : 0;
    }
}

void data_script_is_started(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = scripting::isIdle() ? 0 : 1;
    }
}

void data_script_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        // get script file name
        const char *p = scripting::g_scriptPath + strlen(scripting::g_scriptPath) - 1;
        while (p >= scripting::g_scriptPath && *p != '/' && *p != '\\') {
            p--;
        }
        value = p + 1;
    }
}

void data_mqtt_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        SysSettingsMqttPage *page = (SysSettingsMqttPage *)getPage(PAGE_ID_SYS_SETTINGS_MQTT);
        if (page) {
            value = page->m_enabled ? 1 : 0;
        } else {
            value = persist_conf::devConf.mqttEnabled ? 1 : 0;
        }
    }
#endif
}

void data_mqtt_connection_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        value = mqtt::g_connectionState + 1;
    }
#endif
}

void data_mqtt_host(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        SysSettingsMqttPage *page = (SysSettingsMqttPage *)getPage(PAGE_ID_SYS_SETTINGS_MQTT);
        if (page) {
            value = page->m_host;
        } else {
            value = persist_conf::devConf.mqttHost;
        }
    } else if (operation == DATA_OPERATION_SET) {
        SysSettingsMqttPage *page = (SysSettingsMqttPage *)getPage(PAGE_ID_SYS_SETTINGS_MQTT);
        if (page) {
            stringCopy(page->m_host, sizeof(page->m_host), value.getString());
        }
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(64, VALUE_TYPE_UINT32);
    }
#endif
}

void data_mqtt_port(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        SysSettingsMqttPage *page = (SysSettingsMqttPage *)getPage(PAGE_ID_SYS_SETTINGS_MQTT);
        if (page) {
            value = Value(page->m_port, VALUE_TYPE_UINT16);
        } else {
            value = Value(persist_conf::devConf.mqttPort, VALUE_TYPE_UINT16);
        }
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value(0, VALUE_TYPE_UINT16);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(65535, VALUE_TYPE_UINT16);
    } else if (operation == DATA_OPERATION_GET_DEF) {
        value = Value(1883, VALUE_TYPE_UINT16);
    } else if (operation == DATA_OPERATION_SET) {
        SysSettingsMqttPage *page = (SysSettingsMqttPage *)getPage(PAGE_ID_SYS_SETTINGS_MQTT);
        if (page) {
            page->m_port = value.getUInt16();
        }
    }

#endif
}

void data_mqtt_username(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        SysSettingsMqttPage *page = (SysSettingsMqttPage *)getPage(PAGE_ID_SYS_SETTINGS_MQTT);
        if (page) {
            value = page->m_username;
        } else {
            value = persist_conf::devConf.mqttUsername;
        }
    } else if (operation == DATA_OPERATION_SET) {
        SysSettingsMqttPage *page = (SysSettingsMqttPage *)getPage(PAGE_ID_SYS_SETTINGS_MQTT);
        if (page) {
            stringCopy(page->m_username, sizeof(page->m_username), value.getString());
        }
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(32, VALUE_TYPE_UINT32);
    }
#endif
}

void data_mqtt_password(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        SysSettingsMqttPage *page = (SysSettingsMqttPage *)getPage(PAGE_ID_SYS_SETTINGS_MQTT);
        if (page) {
            value = Value(page->m_password, VALUE_TYPE_PASSWORD);
        } else {
            value = Value(persist_conf::devConf.mqttPassword, VALUE_TYPE_PASSWORD);
        }
    } else if (operation == DATA_OPERATION_SET) {
        SysSettingsMqttPage *page = (SysSettingsMqttPage *)getPage(PAGE_ID_SYS_SETTINGS_MQTT);
        if (page) {
            stringCopy(page->m_password, sizeof(page->m_password), value.getString());
        }
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(32, VALUE_TYPE_UINT32);
    }
#endif
}

void data_mqtt_period(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_ETHERNET
    if (operation == DATA_OPERATION_GET) {
        SysSettingsMqttPage *page = (SysSettingsMqttPage *)getPage(PAGE_ID_SYS_SETTINGS_MQTT);
        if (page) {
            value = Value(page->m_period, UNIT_SECOND);
        } else {
            value = Value(persist_conf::devConf.mqttPeriod, UNIT_SECOND);
        }
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(mqtt::PERIOD_MIN, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(mqtt::PERIOD_MAX, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_SET) {
        SysSettingsMqttPage *page = (SysSettingsMqttPage *)getPage(PAGE_ID_SYS_SETTINGS_MQTT);
        if (page) {
            page->m_period = value.getFloat();
        }
    }
#endif
}

void data_progress(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_progress;
    }
}

void data_selected_theme(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = getThemeName(psu::persist_conf::devConf.selectedThemeIndex);
	}
}

void data_animations_duration(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(psu::persist_conf::devConf.animationsDuration, UNIT_SECOND);
    }
}

void data_master_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(0, VALUE_TYPE_MASTER_INFO);
    }
}

void data_master_info_with_fw_ver(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(0, VALUE_TYPE_MASTER_INFO_WITH_FW_VER);
    }
}

void data_master_test_result(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((int)g_masterTestResult, VALUE_TYPE_TEST_RESULT);
    }
}

void data_master_error_message(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_masterErrorMessage;
    }
}

void data_slots(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = 3;
    }
}

void data_slot_index(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = Value(cursor, VALUE_TYPE_SLOT_INDEX);
    }
}

void data_slot_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = Value(cursor != -1 ? cursor : hmi::g_selectedSlotIndex, VALUE_TYPE_SLOT_INFO);
    }
}

void data_slot_info_with_fw_ver(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = Value(cursor | (channel_dispatcher::getFirmwareMajorVersion(cursor) << 8) | (channel_dispatcher::getFirmwareMinorVersion(cursor) << 16), VALUE_TYPE_SLOT_INFO_WITH_FW_VER);
    }
}

void data_slot_test_result(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        value = Value((int)channel_dispatcher::getTestResult(cursor), VALUE_TYPE_TEST_RESULT);
    }
}

void data_slot_title_def(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(hmi::g_selectedSlotIndex, VALUE_TYPE_SLOT_TITLE_DEF);
    }
}

void data_slot_title_max(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(hmi::g_selectedSlotIndex, VALUE_TYPE_SLOT_TITLE_MAX);
    }
}

void data_slot_title_settings(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((g_powerChannelIndex << 8) | hmi::g_selectedSlotIndex, VALUE_TYPE_SLOT_TITLE_SETTINGS);
    }
}

void data_slot_short_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(hmi::g_selectedSlotIndex, VALUE_TYPE_SLOT_SHORT_TITLE);
    }
}

void data_is_reset_by_iwdg(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
#if defined(EEZ_PLATFORM_STM32) && defined(EEZ_BB3_PLUS_PORTING)
            value = g_RCC_CSR & RCC_CSR_IWDGRSTF ? 1 : 0;
#else
            value = 0;
#endif
    }
}

void data_can_show_previous_page(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getPreviousPageId() != PAGE_ID_NONE;
    }
}

void data_async_progress(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto x = ((millis() / 40) * 40 - g_psuAppContext.getAsyncInProgressStartTime()) % 1000;
        if (x < 500) {
            x = x * 75 / 500;
        } else {
            x = (1000 - x) * 75 / 500;
        }
        value = MakeRangeValue(x, x + 25);
    }
}

void data_alert_message_is_set(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_alertMessage.getString() != nullptr;
    }
}

void data_alert_message_2(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_alertMessage2;
    } else if (operation == DATA_OPERATION_SET) {
        g_alertMessage2 = value;
    }
}

void data_alert_message_3(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_alertMessage3;
    } else if (operation == DATA_OPERATION_SET) {
        g_alertMessage3 = value;
    }
}

void data_ramp_and_delay_list(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    auto page = (SysSettingsRampAndDelayPage *)getPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
    if (!page) {
        return;
    }

    static const int LIST_PAGE_SIZE = 4;

    if (operation == DATA_OPERATION_COUNT) {
        value = CH_NUM;
    }  else if (operation == DATA_OPERATION_YT_DATA_GET_SIZE) {
        value = Value(CH_NUM, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION) {
        value = Value(page->startChannel, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_SET_POSITION) {
        int32_t newPosition = value.getUInt32();
        if (newPosition < 0) {
            page->startChannel = 0;
        } else if (newPosition + LIST_PAGE_SIZE > CH_NUM) {
            page->startChannel = CH_NUM - LIST_PAGE_SIZE;
        } else {
            page->startChannel = newPosition;
        }
    } else if (operation == DATA_OPERATION_YT_DATA_GET_POSITION_INCREMENT) {
        value = Value(1, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_YT_DATA_GET_PAGE_SIZE) {
        value = Value(LIST_PAGE_SIZE, VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_SELECT) {
        value = Value(g_powerChannel, VALUE_TYPE_POINTER);
        selectChannel(&PowerChannel::get(page->startChannel + cursor));
    } else if (operation == DATA_OPERATION_DESELECT) {
        selectChannel((PowerChannel * )value.getVoidPointer());
    } else if (operation == DATA_OPERATION_GET) {
        value = Value((void *)SysSettingsRampAndDelayPage::draw, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_GET_CANVAS_REFRESH_STATE) {
        value = page->getRefreshState();
    }
}

void data_ramp_and_delay_list_scrollbar_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (uint32_t)count(widgetCursor, DATA_ID_RAMP_AND_DELAY_LIST) > ytDataGetPageSize(widgetCursor, DATA_ID_RAMP_AND_DELAY_LIST);
    }
}

void data_channel_ramp_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET) {
        auto page = (SysSettingsRampAndDelayPage *)getPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
        if (page) {
            value = page->rampState[cursor];
        }
    }
}

void getRampAndDelayDurationStepValues(Value &value) {
    auto stepValues = getStepValues(value);

    static float values[] = { 0.001f, 0.01f, 0.1f, 1.0f };
    stepValues->values = values;
    stepValues->count = sizeof(values) / sizeof(float);
    stepValues->unit = UNIT_SECOND;

    stepValues->encoderSettings.accelerationEnabled = true;
    stepValues->encoderSettings.range = stepValues->values[0] * 10.0f;
    stepValues->encoderSettings.step = stepValues->values[0];

    stepValues->encoderSettings.mode = edit_mode_step::g_rampAndDelayDurationEncoderMode;

    value = 1;
}

void data_channel_voltage_ramp_duration(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET || operation == DATA_OPERATION_GET_EDIT_VALUE) {
        auto page = (SysSettingsRampAndDelayPage *)getPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
        if (page) {
            value = MakeValue(page->voltageRampDuration[cursor], UNIT_SECOND);
        } else {
            auto page = (ChSettingsTriggerPage *)getPage(PAGE_ID_CH_SETTINGS_TRIGGER);
            if (page) {
                value = MakeValue(page->voltageRampDuration, UNIT_SECOND);
            } else {
                value = MakeValue(channel_dispatcher::getVoltageRampDuration(g_powerChannel->channelAddress), UNIT_SECOND);
            }
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = (SysSettingsRampAndDelayPage *)getPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
        if (page) {
            page->setVoltageRampDuration(cursor, value.getFloat());
        } else {
            auto page = (ChSettingsTriggerPage *)getPage(PAGE_ID_CH_SETTINGS_TRIGGER);
            if (page) {
                page->voltageRampDuration = value.getFloat();
            } else {
                channel_dispatcher::setVoltageRampDuration(g_powerChannel->channelAddress, value.getFloat());
            }
        }
    } if (operation == DATA_OPERATION_GET_NAME) {
        value = "U ramp dur.";
    } else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
        value = 0;
    } else if (operation == DATA_OPERATION_GET_MIN) {
		auto page = (SysSettingsRampAndDelayPage *)getPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
		if (page) {
			int slotIndex, subchannelIndex;
			channel_dispatcher::getChannelAddressFromPowerChannelIndex(cursor, slotIndex, subchannelIndex);
			value = MakeValue(channel_dispatcher::getChannelParams(ChannelAddress{slotIndex, subchannelIndex})->U_RAMP_DURATION_MIN_VALUE, UNIT_SECOND);
		} else {
			value = MakeValue(channel_dispatcher::getChannelParams(g_powerChannel->channelAddress)->U_RAMP_DURATION_MIN_VALUE, UNIT_SECOND);
		}
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(RAMP_DURATION_MAX_VALUE, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_LIMIT) {
        value = MakeValue(RAMP_DURATION_MAX_VALUE, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        getRampAndDelayDurationStepValues(value);
        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        edit_mode_step::g_rampAndDelayDurationEncoderMode = (EncoderMode)value.getInt();
    }    
}

void data_channel_current_ramp_duration(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET || operation == DATA_OPERATION_GET_EDIT_VALUE) {
        auto page = (SysSettingsRampAndDelayPage *)getPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
        if (page) {
            value = MakeValue(page->currentRampDuration[cursor], UNIT_SECOND);
        } else {
            auto page = (ChSettingsTriggerPage *)getPage(PAGE_ID_CH_SETTINGS_TRIGGER);
            if (page) {
                value = MakeValue(page->currentRampDuration, UNIT_SECOND);
            } else {
                value = MakeValue(channel_dispatcher::getCurrentRampDuration(g_powerChannel->channelAddress), UNIT_SECOND);
            }
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = (SysSettingsRampAndDelayPage *)getPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
        if (page) {
            page->setCurrentRampDuration(cursor, value.getFloat());
        } else {
            auto page = (ChSettingsTriggerPage *)getPage(PAGE_ID_CH_SETTINGS_TRIGGER);
            if (page) {
                page->currentRampDuration = value.getFloat();
            } else {
                channel_dispatcher::setCurrentRampDuration(g_powerChannel->channelAddress, value.getFloat());
            }
        }
    } if (operation == DATA_OPERATION_GET_NAME) {
        value = "I ramp dur.";
    } else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
        value = 0;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(RAMP_DURATION_MIN_VALUE, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(RAMP_DURATION_MAX_VALUE, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_LIMIT) {
        value = MakeValue(RAMP_DURATION_MAX_VALUE, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        getRampAndDelayDurationStepValues(value);
        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        edit_mode_step::g_rampAndDelayDurationEncoderMode = (EncoderMode)value.getInt();
    }
}

void data_channel_output_delay(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET || operation == DATA_OPERATION_GET_EDIT_VALUE) {
        auto page = (SysSettingsRampAndDelayPage *)getPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
        if (page) {
            value = MakeValue(page->outputDelayDuration[cursor], UNIT_SECOND);
        } else {
            auto page = (ChSettingsTriggerPage *)getPage(PAGE_ID_CH_SETTINGS_TRIGGER);
            if (page) {
                value = MakeValue(page->outputDelayDuration, UNIT_SECOND);
            } else {
                value = MakeValue(channel_dispatcher::getOutputDelayDuration(g_powerChannel->channelAddress), UNIT_SECOND);
            }
        }
    } else if (operation == DATA_OPERATION_SET) {
        auto page = (SysSettingsRampAndDelayPage *)getPage(PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY);
        if (page) {
            page->setOutputDelayDuration(cursor, value.getFloat());
        } else {
            auto page = (ChSettingsTriggerPage *)getPage(PAGE_ID_CH_SETTINGS_TRIGGER);
            if (page) {
                page->outputDelayDuration = value.getFloat();
            } else {
                channel_dispatcher::setOutputDelayDuration(g_powerChannel->channelAddress, value.getFloat());
            }
        }
    } if (operation == DATA_OPERATION_GET_NAME) {
        value = "Out. delay";
    } else if (operation == DATA_OPERATION_GET_ALLOW_ZERO) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = MakeValue(RAMP_DURATION_MIN_VALUE, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = MakeValue(RAMP_DURATION_MAX_VALUE, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_LIMIT) {
        value = MakeValue(RAMP_DURATION_MAX_VALUE, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_IS_CHANNEL_DATA) {
        value = 1;
    } else if (operation == DATA_OPERATION_GET_ENCODER_STEP_VALUES) {
        getRampAndDelayDurationStepValues(value);
        value = 1;
    } else if (operation == DATA_OPERATION_SET_ENCODER_MODE) {
        edit_mode_step::g_rampAndDelayDurationEncoderMode = (EncoderMode)value.getInt();
    }
}

void data_slot_error_message(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        int slotIndex = hmi::g_selectedSlotIndex;
        if (channel_dispatcher::isModuleEnabled(slotIndex)) {
            if (channel_dispatcher::isFirmwareInstalled(slotIndex)) {
                if (bp3c::flash_slave::g_bootloaderMode) {
                    value = "";
                } else {
                    value = "Error";
                }
            } else {
                value = "No firmware";
            }
        } else {
            value = "Disabled";
        }
    }
}

void data_usb_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_usbMode;
    }
}

void data_usb_current_mode(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_usbMode == USB_MODE_OTG ? g_otgMode : g_usbMode;
    }
}

void data_usb_device_class(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_usbDeviceClass;
    }
}

void data_display_test_color_index(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = psu::gui::g_displayTestColorIndex;
    }
}

void data_user_switch_action(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = MakeEnumDefinitionValue(persist_conf::devConf.userSwitchAction, ENUM_DEFINITION_USER_SWITCH_ACTION);
    }
}

void data_ntp_refresh_frequency(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        value = MakeValue((float)page->ntpRefreshFrequency, UNIT_MINUTE);
    } 
}

void data_has_custom_bitmap(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = !!g_customLogo.pixels;
    }
}

void data_custom_bitmap(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET_BITMAP_IMAGE) {
        if (g_customLogo.pixels) {
            value = Value(&g_customLogo, VALUE_TYPE_POINTER);
        }
    }
}

void data_has_multiple_disk_drives(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = fs_driver::getDiskDrivesNum(true) > 1;
    }
}

void data_selected_mass_storage_device(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(g_selectedMassStorageDevice, VALUE_TYPE_MASS_STORAGE_DEVICE_LABEL);
    }
}

void data_module_is_resync_supported(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
}

void data_ac_mains(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SysSettingsDateTimePage *page = (SysSettingsDateTimePage *)getPage(PAGE_ID_SYS_SETTINGS_DATE_TIME);
        value = Value(1.0f * page->powerLineFrequency, UNIT_HERTZ);
    }
}

void data_prev_channel_in_max_view_button_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = CH_NUM > 1 || getNumModules() > 1;
    }
}

void data_next_channel_in_max_view_button_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = CH_NUM > 1 || getNumModules() > 1;
    }
}

void data_is_toggle_channels_view_mode_enabled(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = CH_NUM > 0 || !persist_conf::isMaxView();
    }
}

void test_touch(const WidgetCursor &widgetCursor) {
#if !defined(EEZ_PLATFORM_STM32)
    (void)widgetCursor;
    return;
#else
    if (!nema_hal_stm32_ready) {
        return;
    }

    auto dst = display::g_renderBuffer;
    if (!dst) {
        return;
    }

    int displayWidth = (int)display::getDisplayWidth();
    int displayHeight = (int)display::getDisplayHeight();
    if (displayWidth <= 0 || displayHeight <= 0 || widgetCursor.w <= 0 || widgetCursor.h <= 0) {
        return;
    }

#if DISPLAY_BPP == 16
    const uint32_t nemaFormat = NEMA_RGB565;
#elif DISPLAY_BPP == 24
    const uint32_t nemaFormat = NEMA_RGB24;
#else
    const uint32_t nemaFormat = NEMA_ARGB8888;
#endif

    uintptr_t dstPhys = tsi_virt2phys((void *)dst);
    if (dstPhys == 0) {
        dstPhys = (uintptr_t)dst;
    }

    nema_cl_rewind(&nema_hal_stm32_cmd_list);
    nema_cl_bind(&nema_hal_stm32_cmd_list);

    nema_bind_dst_tex(dstPhys, (uint32_t)displayWidth, (uint32_t)displayHeight, nemaFormat, -1);
    nema_set_clip(widgetCursor.x, widgetCursor.y, (uint32_t)widgetCursor.w, (uint32_t)widgetCursor.h);

    nema_set_blend_fill(NEMA_BL_SRC);
    nema_fill_rect(widgetCursor.x, widgetCursor.y, widgetCursor.w, widgetCursor.h, nema_rgba(10, 14, 20, 255));

    const int radius = 8;
    const uint32_t now = millis();
    nema_set_blend_fill(NEMA_BL_SRC_OVER);
    for (int i = NUM_TOUCH_POINTS - 1; i >= 0; i--) {
        const TouchPoint &touchPoint = g_touchPoints[i];
        if (!touchPoint.pressed) {
            continue;
        }

        // if (now - touchPoint.tick > 2000u) {
        //     continue;
        // }

        nema_fill_rounded_rect(
            touchPoint.x - radius,
            touchPoint.y - radius,
            2 * radius,
            2 * radius,
            radius,
            nema_rgba(255, 255, 255, 255));
    }

    nema_cl_submit(&nema_hal_stm32_cmd_list);
    nema_cl_wait(&nema_hal_stm32_cmd_list);

    display::markRenderBufferDirty();
#endif
}

void data_test_touch_canvas(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = Value((void *)test_touch, VALUE_TYPE_POINTER);
	} else if (operation == DATA_OPERATION_GET_CANVAS_REFRESH_STATE) {
        static int refresh;
	    value = refresh++;
	}
}

#define TEST_ROUND_RECTS

void test_agg(const WidgetCursor &widgetCursor) {
    uint32_t now = millis();
    static uint32_t fpsTick = 0;
    static uint32_t fpsFrames = 0;
    static uint32_t fpsValue = 0;

    if (fpsTick == 0) {
        fpsTick = now;
    }
    fpsFrames++;
    if (now - fpsTick >= 1000) {
        fpsValue = (fpsFrames * 1000) / (now - fpsTick);
        fpsFrames = 0;
        fpsTick = now;
    }

    float sceneWidth = (float)widgetCursor.w;
    float sceneHeight = (float)widgetCursor.h;
    if (sceneWidth <= 2.0f || sceneHeight <= 2.0f) {
        return;
    }

    float time = now * 0.001f;
#ifndef TEST_ROUND_RECTS
    float centerX = sceneWidth * 0.5f;
    float centerY = sceneHeight * 0.5f;
#endif

    display::AggDrawing aggDrawing;
    display::aggInit(aggDrawing);
    auto &graphics = aggDrawing.graphics;

    graphics.clipBox(widgetCursor.x, widgetCursor.y, widgetCursor.x + widgetCursor.w, widgetCursor.y + widgetCursor.h);
    graphics.translate(widgetCursor.x, widgetCursor.y);

    auto addRect = [&](float x, float y, float w, float h, uint8_t r, uint8_t g, uint8_t b, uint8_t a, float rx = 0.0f) {
        graphics.resetPath();
        graphics.noLine();
        graphics.fillColor(r, g, b, a);
        graphics.roundedRect(x, y, x + w, y + h, rx, rx, rx, rx, rx, rx, rx, rx);
    };

    auto addStrokeEllipse = [&](float cx, float cy, float rx, float ry, uint8_t r, uint8_t g, uint8_t b, uint8_t a, float strokeWidth) {
        graphics.resetPath();
        graphics.noFill();
        graphics.lineColor(r, g, b, a);
        graphics.lineWidth(strokeWidth);
        graphics.ellipse(cx, cy, rx, ry);
    };

    auto addCircle = [&](float cx, float cy, float radius, uint8_t r, uint8_t g, uint8_t b, uint8_t a, uint8_t sr, uint8_t sg, uint8_t sb, uint8_t sa, float sw) {
        graphics.resetPath();
        graphics.fillColor(r, g, b, a);
        graphics.lineColor(sr, sg, sb, sa);
        graphics.lineWidth(sw);
        graphics.ellipse(cx, cy, radius, radius);
    };

    auto glyphRows = [](char ch) -> const char * const * {
        static const char * const GLYPH_0[] = {"111", "101", "101", "101", "111"};
        static const char * const GLYPH_1[] = {"010", "110", "010", "010", "111"};
        static const char * const GLYPH_2[] = {"111", "001", "111", "100", "111"};
        static const char * const GLYPH_3[] = {"111", "001", "111", "001", "111"};
        static const char * const GLYPH_4[] = {"101", "101", "111", "001", "001"};
        static const char * const GLYPH_5[] = {"111", "100", "111", "001", "111"};
        static const char * const GLYPH_6[] = {"111", "100", "111", "101", "111"};
        static const char * const GLYPH_7[] = {"111", "001", "001", "001", "001"};
        static const char * const GLYPH_8[] = {"111", "101", "111", "101", "111"};
        static const char * const GLYPH_9[] = {"111", "101", "111", "001", "111"};
        static const char * const GLYPH_F[] = {"111", "100", "110", "100", "100"};
        static const char * const GLYPH_P[] = {"110", "101", "110", "100", "100"};
        static const char * const GLYPH_S[] = {"111", "100", "111", "001", "111"};
        static const char * const GLYPH_SPACE[] = {"000", "000", "000", "000", "000"};

        switch (ch) {
        case '0': return GLYPH_0;
        case '1': return GLYPH_1;
        case '2': return GLYPH_2;
        case '3': return GLYPH_3;
        case '4': return GLYPH_4;
        case '5': return GLYPH_5;
        case '6': return GLYPH_6;
        case '7': return GLYPH_7;
        case '8': return GLYPH_8;
        case '9': return GLYPH_9;
        case 'F': return GLYPH_F;
        case 'P': return GLYPH_P;
        case 'S': return GLYPH_S;
        default: return GLYPH_SPACE;
        }
    };

    auto drawBitmapText = [&](const char *text, float x, float y, float scale, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        float cursorX = x;
        for (const char *ch = text; *ch; ch++) {
            auto rows = glyphRows(*ch);
            for (int row = 0; row < 5; row++) {
                for (int col = 0; col < 3; col++) {
                    if (rows[row][col] == '1') {
                        addRect(cursorX + col * scale, y + row * scale, scale - 1.0f, scale - 1.0f, r, g, b, a, scale * 0.15f);
                    }
                }
            }
            cursorX += scale * 4.0f;
        }
    };

#ifndef TEST_ROUND_RECTS
    addRect(0.0f, 0.0f, sceneWidth, sceneHeight, 10, 14, 20, 255);
    addRect(0.0f, 0.0f, sceneWidth, sceneHeight, 18, 24, 34, 255);
    addRect(16.0f, 16.0f, sceneWidth - 32.0f, sceneHeight - 32.0f, 14, 18, 26, 255, 20.0f);

    for (int i = 0; i < 12; i++) {
        float alpha = 18.0f + i * 6.0f;
        float y = 32.0f + i * 30.0f;
        addRect(32.0f, y, sceneWidth - 64.0f, 1.5f, 70, 100, 140, (uint8_t)alpha);
    }

    for (int i = 0; i < 20; i++) {
        float x = 40.0f + i * 38.0f;
        addRect(x, 32.0f, 1.5f, sceneHeight - 64.0f, 55, 80, 120, 20);
    }

    float orbitRadiusX = 230.0f;
    float orbitRadiusY = 120.0f;
    float orb1X = centerX + cosf(time * 1.2f) * orbitRadiusX;
    float orb1Y = centerY + sinf(time * 1.8f) * orbitRadiusY;
    float orb2X = centerX + cosf(-time * 0.9f + 1.0f) * 170.0f;
    float orb2Y = centerY + sinf(time * 1.4f + 0.5f) * 150.0f;
    float orb3X = centerX + cosf(time * 1.7f + 2.2f) * 110.0f;
    float orb3Y = centerY + sinf(-time * 1.3f + 0.8f) * 80.0f;

    addStrokeEllipse(centerX, centerY, orbitRadiusX, orbitRadiusY, 70, 120, 190, 110, 2.0f);

    graphics.resetPath();
    graphics.noFill();
    graphics.lineColor(110, 220, 180, 150);
    graphics.lineWidth(3.0f);
    {
        float startX = 40.0f;
        float baseline = sceneHeight - 78.0f;
        graphics.moveTo(startX, baseline);
        for (int i = 1; i <= 64; i++) {
            float t = i / 64.0f;
            float x = 40.0f + t * (sceneWidth - 80.0f);
            float y = baseline + sinf(t * 8.0f + time * 2.8f) * 18.0f + cosf(t * 17.0f - time * 1.6f) * 10.0f;
            graphics.lineTo(x, y);
        }
    }
    graphics.drawPath();

    graphics.resetPath();
    graphics.noFill();
    graphics.lineColor(255, 255, 255, 90);
    graphics.lineWidth(4.0f);
    {
        float r = 72.0f;
        for (int i = 0; i < 6; i++) {
            float angle = time + i * 1.0471976f;
            float x = centerX + cosf(angle) * r;
            float y = centerY + sinf(angle) * r;
            if (i == 0) {
                graphics.moveTo(x, y);
            } else {
                graphics.lineTo(x, y);
            }
        }
        graphics.closePolygon();
    }
    graphics.drawPath();

    addCircle(orb1X, orb1Y, 30.0f, 255, 110, 90, 220, 255, 255, 255, 180, 2.0f);
    addCircle(orb2X, orb2Y, 24.0f, 80, 210, 255, 210, 255, 255, 255, 160, 2.0f);
    addCircle(orb3X, orb3Y, 18.0f, 140, 255, 140, 210, 255, 255, 255, 150, 2.0f);

    float cardX = (sceneWidth - 124.0f) / 2.0f;
    float cardY = 24.0f;
    addRect(cardX, cardY, 124.0f, 50.0f, 12, 18, 28, 220, 12.0f);
    addRect(cardX + 8.0f, cardY + 8.0f, 108.0f, 34.0f, 20, 30, 44, 255, 8.0f);

    char fpsText[16];
    snprintf(fpsText, sizeof(fpsText), "FPS %lu", (unsigned long)fpsValue);
    drawBitmapText(fpsText, cardX + 14.0f, cardY + 14.0f, 6.0f, 230, 245, 255, 255);
#else
    // Round rect benchmark - grid of round rects with varying radii (columns) and stroke widths (rows)
    {
        addRect(0.0f, 0.0f, sceneWidth, sceneHeight, 10, 14, 20, 255);

        static const float s_radii[]        = { 0.0f, 6.0f, 12.0f, 24.0f, 48.0f };
        static const float s_strokeWidths[] = { 0.0f, 1.0f,  2.0f,  4.0f,  8.0f };
        const int COLS = 5;
        const int ROWS = 5;
        float topOffset = 48.0f;
        float cellW = sceneWidth / COLS;
        float cellH = (sceneHeight - topOffset) / ROWS;
        float pad   = 6.0f;

        for (int row = 0; row < ROWS; row++) {
            for (int col = 0; col < COLS; col++) {
                float x  = col * cellW + pad;
                float y  = topOffset + row * cellH + pad;
                float w  = cellW - pad * 2.0f;
                float h  = cellH - pad * 2.0f;
                float rx = s_radii[col];
                float sw = s_strokeWidths[row];

                float hue  = fmodf(time * 0.25f + (float)(row * COLS + col) * (1.0f / 25.0f), 1.0f);
                float hue6 = hue * 6.0f;
                int   hi   = (int)hue6;
                float f    = hue6 - (float)hi;
                float q    = 1.0f - f;
                float tr, tg, tb;
                switch (hi % 6) {
                    case 0:  tr=1.0f; tg=f;    tb=0.0f; break;
                    case 1:  tr=q;    tg=1.0f; tb=0.0f; break;
                    case 2:  tr=0.0f; tg=1.0f; tb=f;    break;
                    case 3:  tr=0.0f; tg=q;    tb=1.0f; break;
                    case 4:  tr=f;    tg=0.0f; tb=1.0f; break;
                    default: tr=1.0f; tg=0.0f; tb=q;    break;
                }
                uint8_t cr = (uint8_t)(tr * 180.0f + 40.0f);
                uint8_t cg = (uint8_t)(tg * 180.0f + 40.0f);
                uint8_t cb = (uint8_t)(tb * 180.0f + 40.0f);

                graphics.resetPath();
                if (sw > 0.0f) {
                    graphics.fillColor(cr / 3, cg / 3, cb / 3, 200);
                    graphics.lineColor(cr, cg, cb, 255);
                    graphics.lineWidth(sw);
                } else {
                    graphics.fillColor(cr, cg, cb, 220);
                    graphics.noLine();
                }
                graphics.roundedRect(x, y, x + w, y + h, rx, rx, rx, rx, rx, rx, rx, rx);
            }
        }

        float cardX = (sceneWidth - 124.0f) / 2.0f;
        float cardY  = 4.0f;
        addRect(cardX, cardY, 124.0f, 38.0f, 12, 18, 28, 220, 10.0f);
        char fpsText[16];
        snprintf(fpsText, sizeof(fpsText), "FPS %lu", (unsigned long)fpsValue);
        drawBitmapText(fpsText, cardX + 10.0f, cardY + 7.0f, 5.0f, 230, 245, 255, 255);
    }
#endif

    graphics.translate(-widgetCursor.x, -widgetCursor.y);
    graphics.clipBox(0, 0, aggDrawing.rbuf.width(), aggDrawing.rbuf.height());

    display::markRenderBufferDirty();
}

void data_test_agg_canvas(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = Value((void *)test_agg, VALUE_TYPE_POINTER);
	} else if (operation == DATA_OPERATION_GET_CANVAS_REFRESH_STATE) {
        static int refresh;
	    value = refresh++;
	} 
}

/*
 * test_nema_gfx — NemaGFX GPU rendering demo / benchmark.
 *
 * This function is the "canvas draw callback" for the test_nema_gfx page in
 * the EEZ GUI.  Each time the framework wants to refresh the canvas widget it
 * calls this function, passing a WidgetCursor that describes where on-screen
 * the widget sits (x, y, w, h) and which render buffer is the current target.
 *
 * What it draws
 * ─────────────
 * A 5×5 grid of rounded rectangles, each with a different corner radius
 * (columns) and simulated stroke width (rows).  All 25 cells cycle through the
 * full HSV colour wheel over time, so the display shimmers with slowly shifting
 * colours — useful for visually confirming that the GPU is rendering correctly
 * and that blending / anti-aliasing are working.
 *
 * An FPS counter is overlaid at the top centre of the widget.
 *
 * NemaGFX rendering pipeline used here
 * ─────────────────────────────────────
 *  1. Bind destination texture  (nema_bind_dst_tex)
 *  2. Set scissor/clip rectangle (nema_set_clip)
 *  3. Set blend mode            (nema_set_blend_fill)
 *  4. Emit fill commands        (nema_fill_rect / nema_fill_rounded_rect)
 *  5. Submit command list       (nema_cl_submit)
 *  6. Wait for GPU completion   (nema_cl_wait)
 *
 * All steps 1-4 are recorded into a command list (nemaCl) in CPU memory.
 * Only at step 5 is the list DMA-fed to the GPU; the CPU and GPU then run
 * in parallel until step 6 synchronises them.
 */
void test_nema_gfx(const WidgetCursor &widgetCursor) {
#if !defined(EEZ_PLATFORM_STM32)
    /* On the simulator/desktop build reuse the AGG (Anti-Grain Geometry)
     * software renderer so the page is still visible without GPU hardware. */
    test_agg(widgetCursor);
    return;
#else
    if (!nema_hal_stm32_ready) {
        return;
    }

    /*
     * Static state — persists across frames.
     *
     * nemaInitTried : guards the one-time nema_init() call so we don't retry
     *                 on every frame after a failure.
     * nemaReady     : set to true only if nema_init() succeeds; used as a
     *                 fast bail-out at the top of every subsequent frame.
     * nemaCl        : the reusable GPU command list.  Allocated once and
     *                 "rewound" (reset to empty) at the start of each frame
     *                 rather than destroyed and re-created each time.
     * fpsTick       : timestamp (ms) of the last FPS measurement window start.
     * fpsFrames     : count of frames rendered since fpsTick.
     * fpsValue      : last computed FPS, shown on screen.
     */
    static uint32_t fpsTick = 0;
    static uint32_t fpsFrames = 0;
    static uint32_t fpsValue = 0;

    /*
     * Obtain the current render buffer pointer from the display driver.
     *
     * The EEZ GUI uses double (or triple) buffering: display::g_renderBuffer
     * points to the off-screen buffer currently being composed by the CPU/GPU.
     * The display controller scans out the other buffer(s) in parallel.
     * If g_renderBuffer is null the display is not yet initialised — skip.
     */
    auto dst = display::g_renderBuffer;
    if (!dst) {
        return;
    }

    /*
     * FPS counter update.
     *
     * millis() returns the system uptime in milliseconds.  We count how many
     * frames are rendered each second and store the result in fpsValue for
     * display.  The measurement window resets every time 1000 ms have elapsed.
     *
     * This approach gives a 1-second rolling FPS average which is stable
     * enough to read on screen without being jittery.
     */
    uint32_t now = millis();
    if (fpsTick == 0) {
        fpsTick = now;
    }
    fpsFrames++;
    if (now - fpsTick >= 1000) {
        fpsValue = (fpsFrames * 1000) / (now - fpsTick);
        fpsFrames = 0;
        fpsTick = now;
    }

    int displayWidth = (int)display::getDisplayWidth();
    int displayHeight = (int)display::getDisplayHeight();

    /* Sanity-check sizes before passing them to the GPU. */
    if (displayWidth <= 0 || displayHeight <= 0 || widgetCursor.w <= 0 || widgetCursor.h <= 0) {
        return;
    }

    /*
     * Select the NemaGFX pixel format that matches the frame buffer.
     *
     * DISPLAY_BPP is defined by the board configuration header.  The GPU must
     * know the pixel format so it packs pixels into the destination buffer
     * correctly.  Mismatching this causes garbled colours.
     *
     * Common values:
     *   NEMA_RGB565   — 16 bpp, 5 red, 6 green, 5 blue bits
     *   NEMA_RGB24    — 24 bpp, 8 bits per channel, no alpha
     *   NEMA_ARGB8888 — 32 bpp, 8 bits per channel including alpha
     */
#if DISPLAY_BPP == 16
    const uint32_t nemaFormat = NEMA_RGB565;
#elif DISPLAY_BPP == 24
    const uint32_t nemaFormat = NEMA_RGB24;
#else
    const uint32_t nemaFormat = NEMA_ARGB8888;
#endif

    /*
     * Resolve the physical address of the render buffer.
     *
     * tsi_virt2phys translates the CPU virtual pointer to the physical bus
     * address the GPU DMA engine needs.  On this MCU virtual == physical, so
     * if the translation returns 0 (not found in the pool) we fall back to
     * using the pointer value directly — which is the correct physical address
     * on a flat address-space device.
     */
    uintptr_t dstPhys = tsi_virt2phys((void *)dst);
    if (dstPhys == 0) {
        dstPhys = (uintptr_t)dst;
    }

    /*
     * Rewind and bind the command list for this frame.
     *
     * nema_cl_rewind  — resets the write pointer to the beginning of the
     *                   command list buffer without freeing it, so subsequent
     *                   nema_* calls overwrite the previous frame's commands.
     *
     * nema_cl_bind    — makes nemaCl the "current" command list.  All
     *                   subsequent nema_* API calls record their GPU commands
     *                   into nemaCl until another list is bound or the list
     *                   is submitted.
     */
    nema_cl_rewind(&nema_hal_stm32_cmd_list);
    nema_cl_bind(&nema_hal_stm32_cmd_list);

    /*
     * Set the destination (render target) texture.
     *
     * nema_bind_dst_tex tells the GPU where to write pixel output.
     *   dstPhys       — physical address of the frame buffer
     *   displayWidth  — stride width in pixels (full display width)
     *   displayHeight — height in pixels
     *   nemaFormat    — pixel format
     *   -1            — stride in bytes (-1 = auto-calculate from width/format)
     *
     * The GPU renders into this buffer; the display controller reads from it
     * (or from the other buffer in a double-buffered scheme).
     */
    nema_bind_dst_tex(dstPhys, (uint32_t)displayWidth, (uint32_t)displayHeight, nemaFormat, -1);

    /*
     * Set the scissor / clip rectangle.
     *
     * All rasterisation outside this rectangle is discarded by the GPU.
     * We restrict rendering to the widget's bounding box so we don't
     * accidentally overwrite neighbouring widgets on the same frame buffer.
     */
    nema_set_clip(widgetCursor.x, widgetCursor.y, (uint32_t)widgetCursor.w, (uint32_t)widgetCursor.h);

    /*
     * Fill the widget background.
     *
     * NEMA_BL_SRC — source-copy blend: output pixel = source pixel (no
     *               blending with whatever was previously in the buffer).
     *               This is the fastest blend mode; use it when completely
     *               overwriting a region.
     *
     * nema_rgba(10, 14, 20, 255) — very dark blue, fully opaque.
     */
    nema_set_blend_fill(NEMA_BL_SRC);
    nema_fill_rect(widgetCursor.x, widgetCursor.y, widgetCursor.w, widgetCursor.h, nema_rgba(10, 14, 20, 255));

    /*
     * Grid layout parameters.
     *
     * The 5×5 grid demonstrates two independent axes of the rounded-rect API:
     *
     *   Columns (s_radii)       — corner radius in pixels.
     *                             0 = sharp corners, increasing values make
     *                             corners progressively rounder.
     *
     *   Rows (s_strokeWidths)   — simulated stroke (outline) width in pixels.
     *                             0 = solid fill, >0 = hollow rect with an
     *                             outline of that many pixels.
     *                             NemaGFX has no native stroke primitive here,
     *                             so we simulate it by drawing a filled rect
     *                             with the border colour and then drawing a
     *                             slightly smaller filled rect in a darker
     *                             colour on top (see inner-rect logic below).
     *
     * topOffset — vertical space reserved at the top of the widget for the
     *             FPS counter card.
     *
     * cellW / cellH — size of each grid cell in pixels (floating-point to
     *                 avoid accumulating integer rounding errors across cells).
     *
     * pad — spacing between the cell boundary and the drawn rectangle.
     *
     * time — current time in seconds (floating-point).  Used to animate the
     *        colour cycle.
     */
    static const float s_radii[] = { 0.0f, 6.0f, 12.0f, 24.0f, 48.0f };
    static const int s_strokeWidths[] = { 0, 1, 2, 4, 8 };
    const int cols = 5;
    const int rows = 5;
    int topOffset = 48;
    float cellW = widgetCursor.w / (float)cols;
    float cellH = (widgetCursor.h - topOffset) / (float)rows;
    float pad = 6.0f;
    float time = now * 0.001f;

    /*
     * glyphRows — minimal 3×5 bitmap font for digits and a few letters.
     *
     * Each glyph is encoded as 5 strings of 3 characters ('0' = off, '1' = on).
     * The lambda maps a character to its row array.  This is used by
     * drawBitmapText to render the FPS readout without requiring a font file.
     */
    auto glyphRows = [](char ch) -> const char * const * {
        static const char * const GLYPH_0[] = { "111", "101", "101", "101", "111" };
        static const char * const GLYPH_1[] = { "010", "110", "010", "010", "111" };
        static const char * const GLYPH_2[] = { "111", "001", "111", "100", "111" };
        static const char * const GLYPH_3[] = { "111", "001", "111", "001", "111" };
        static const char * const GLYPH_4[] = { "101", "101", "111", "001", "001" };
        static const char * const GLYPH_5[] = { "111", "100", "111", "001", "111" };
        static const char * const GLYPH_6[] = { "111", "100", "111", "101", "111" };
        static const char * const GLYPH_7[] = { "111", "001", "001", "001", "001" };
        static const char * const GLYPH_8[] = { "111", "101", "111", "101", "111" };
        static const char * const GLYPH_9[] = { "111", "101", "111", "001", "111" };
        static const char * const GLYPH_F[] = { "111", "100", "110", "100", "100" };
        static const char * const GLYPH_P[] = { "110", "101", "110", "100", "100" };
        static const char * const GLYPH_S[] = { "111", "100", "111", "001", "111" };
        static const char * const GLYPH_SPACE[] = { "000", "000", "000", "000", "000" };

        switch (ch) {
        case '0': return GLYPH_0;
        case '1': return GLYPH_1;
        case '2': return GLYPH_2;
        case '3': return GLYPH_3;
        case '4': return GLYPH_4;
        case '5': return GLYPH_5;
        case '6': return GLYPH_6;
        case '7': return GLYPH_7;
        case '8': return GLYPH_8;
        case '9': return GLYPH_9;
        case 'F': return GLYPH_F;
        case 'P': return GLYPH_P;
        case 'S': return GLYPH_S;
        default: return GLYPH_SPACE;
        }
    };

    /*
     * drawBitmapText — render a string using the 3×5 bitmap font.
     *
     * For each character in the string the lambda looks up the glyph rows and
     * iterates over each of the 5×3 pixels.  Set pixels are drawn as small
     * filled rectangles of size (scale-1)² using nema_fill_rect.  Using
     * (scale-1) rather than scale leaves a 1-pixel gap between "pixels",
     * giving the digits a crisp segmented appearance.
     *
     * cursorX advances by 4×scale per character (3 pixel columns + 1 gap),
     * which is a standard proportional spacing for this glyph width.
     */
    auto drawBitmapText = [&](const char *text, int x, int y, int scale, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        int cursorX = x;
        for (const char *ch = text; *ch; ch++) {
            auto rows = glyphRows(*ch);
            for (int row = 0; row < 5; row++) {
                for (int col = 0; col < 3; col++) {
                    if (rows[row][col] == '1') {
                        int px = cursorX + col * scale;
                        int py = y + row * scale;
                        int ps = scale - 1;
                        if (ps < 1) {
                            ps = 1;
                        }
                        nema_fill_rect(px, py, ps, ps, nema_rgba(r, g, b, a));
                    }
                }
            }
            cursorX += scale * 4;
        }
    };

    /*
     * Main grid rendering loop.
     *
     * Outer loop: rows (stroke width varies).
     * Inner loop: columns (corner radius varies).
     *
     * For each cell:
     *
     * 1. Compute pixel coordinates from the cell index, cell size, and padding.
     *
     * 2. Look up the corner radius for this column and clamp it to half the
     *    smaller dimension so the GPU never receives an invalid radius.
     *
     * 3. Compute an animated hue for this cell.
     *    The colour cycle uses a simple HSV-to-RGB conversion:
     *      • hue    = (time * speed + cellIndex / 25) mod 1  — normalised 0–1
     *      • hue6   = hue × 6  — maps hue into one of 6 colour sectors
     *      • hi     = integer sector (0-5)
     *      • f      = fractional part within the sector
     *      • q      = 1 - f
     *    The switch selects which of R, G, B is 1.0 (peak), which rises (f),
     *    which falls (q), and which is 0.0 for that hue sector.
     *    The result is scaled into the 40–220 brightness range so the
     *    colours are vivid but not pure white.
     *
     * 4. Draw the rectangle:
     *    • sw == 0 (no stroke): solid fill with NEMA_BL_SRC (opaque copy).
     *    • sw > 0  (stroke):    NEMA_BL_SRC_OVER (alpha-blended over
     *              background) — draw outer rect, then overwrite the inner
     *              area with a darker colour to create the stroke illusion.
     *              The inner rect radius is reduced by `inset` to keep the
     *              inner corners aligned with the outer ones.
     *
     * nema_fill_rounded_rect(x, y, w, h, radius, colour)
     *   Draws a filled axis-aligned rectangle with rounded corners.
     *   radius == 0 is equivalent to nema_fill_rect.
     */
    for (int row = 0; row < rows; row++) {
        for (int col = 0; col < cols; col++) {
            int x = (int)(widgetCursor.x + col * cellW + pad);
            int y = (int)(widgetCursor.y + topOffset + row * cellH + pad);
            int w = (int)(cellW - pad * 2.0f);
            int h = (int)(cellH - pad * 2.0f);
            int r = (int)s_radii[col];
            int sw = s_strokeWidths[row];

            if (w <= 1 || h <= 1) {
                continue;
            }

            int maxRadius = (w < h ? w : h) / 2;
            if (r > maxRadius) {
                r = maxRadius;
            }

            float hue = fmodf(time * 0.25f + (float)(row * cols + col) * (1.0f / 25.0f), 1.0f);
            float hue6 = hue * 6.0f;
            int hi = (int)hue6;
            float f = hue6 - (float)hi;
            float q = 1.0f - f;
            float tr, tg, tb;
            switch (hi % 6) {
                case 0: tr = 1.0f; tg = f; tb = 0.0f; break;
                case 1: tr = q; tg = 1.0f; tb = 0.0f; break;
                case 2: tr = 0.0f; tg = 1.0f; tb = f; break;
                case 3: tr = 0.0f; tg = q; tb = 1.0f; break;
                case 4: tr = f; tg = 0.0f; tb = 1.0f; break;
                default: tr = 1.0f; tg = 0.0f; tb = q; break;
            }

            uint8_t cr = (uint8_t)(tr * 180.0f + 40.0f);
            uint8_t cg = (uint8_t)(tg * 180.0f + 40.0f);
            uint8_t cb = (uint8_t)(tb * 180.0f + 40.0f);

            if (sw > 0) {
                nema_set_blend_fill(NEMA_BL_SRC_OVER);
                nema_fill_rounded_rect(x, y, w, h, r, nema_rgba(cr, cg, cb, 255));

                int inset = sw;
                int ix = x + inset;
                int iy = y + inset;
                int iw = w - inset * 2;
                int ih = h - inset * 2;
                if (iw > 1 && ih > 1) {
                    int ir = r > inset ? r - inset : 0;
                    int imaxRadius = (iw < ih ? iw : ih) / 2;
                    if (ir > imaxRadius) {
                        ir = imaxRadius;
                    }
                    nema_fill_rounded_rect(ix, iy, iw, ih, ir, nema_rgba(cr / 3, cg / 3, cb / 3, 220));
                }
            } else {
                nema_set_blend_fill(NEMA_BL_SRC);
                nema_fill_rounded_rect(x, y, w, h, r, nema_rgba(cr, cg, cb, 230));
            }
        }
    }

    /*
     * FPS counter overlay.
     *
     * A small semi-transparent rounded card is drawn at the top-centre of the
     * widget using NEMA_BL_SRC_OVER so the dark background card blends with
     * whatever the grid drew underneath.
     *
     * The FPS value is formatted into a string (e.g. "FPS 60") and rendered
     * with the bitmap font at scale=5 (each "pixel" is a 4×4 filled rect),
     * giving a legible read-out without loading any external font resource.
     */
    int cardX = widgetCursor.x + (widgetCursor.w - 124) / 2;
    int cardY = widgetCursor.y + 4;
    nema_set_blend_fill(NEMA_BL_SRC_OVER);
    nema_fill_rounded_rect(cardX, cardY, 124, 38, 10, nema_rgba(12, 18, 28, 220));

    char fpsText[16];
    snprintf(fpsText, sizeof(fpsText), "FPS %lu", (unsigned long)fpsValue);
    drawBitmapText(fpsText, cardX + 10, cardY + 8, 5, 230, 245, 255, 255);

    /*
     * Submit and wait.
     *
     * nema_cl_submit — hands the completed command list to the GPU via the
     *                  ring buffer.  The GPU starts executing commands
     *                  asynchronously.  Returns the command-list ID.
     *
     * nema_cl_wait   — blocks until the GPU signals completion of this
     *                  command list (calls nema_wait_irq_cl internally).
     *                  After this returns it is safe to modify dst (or pass
     *                  it to the display controller for scan-out).
     *
     * display::markRenderBufferDirty — notifies the EEZ display driver that
     *   the off-screen buffer has changed and should be transferred to the
     *   display controller (e.g. via DMA2D blit or a LTDC layer swap).
     */
    nema_cl_submit(&nema_hal_stm32_cmd_list);
    nema_cl_wait(&nema_hal_stm32_cmd_list);

    display::markRenderBufferDirty();
#endif
}

/*
 * test_nema_gfx_vg — NemaGFX Vector Graphics animated multi-series chart demo.
 *
 * This function demonstrates the NemaVG (Vector Graphics) layer of NemaGFX by
 * rendering an animated, multi-series line chart with several hundred data
 * points per series.  It is designed to be the canvas draw callback for a VG
 * test page in the EEZ GUI.
 *
 * What is shown on screen
 * ────────────────────────
 *  • Dark chart area with subtle grid lines (horizontal + vertical, stroked
 *    as VG paths).
 *  • Four animated data series, each with ~300 data points, drawn as smooth
 *    polyline VG paths using NEMA_VG_PRIM_POLYLINE:
 *      – Series 0: sine wave (chart line)
 *      – Series 1: cosine wave
 *      – Series 2: sine + slower cosine (compound waveform)
 *      – Series 3: noisy sine (pseudo-random perturbation, deterministic)
 *    Each series uses a distinct solid-color stroke paint that cycles through
 *    brightness over time.
 *  • A semi-transparent filled "area under the curve" polygon below series 0,
 *    painted with a linear gradient (top = tinted, bottom = transparent) to
 *    give a chart-area fill effect.
 *  • FPS counter at the top-left, rendered with nema_fill_rect pixel glyphs
 *    (same bitmap font as the raster demo).
 *
 * NemaVG API concepts demonstrated
 * ──────────────────────────────────
 *  nema_vg_init            — allocate stencil buffer (once per display size)
 *  nema_vg_path_create     — allocate a reusable path object
 *  nema_vg_paint_create    — allocate a reusable paint object
 *  nema_vg_grad_create     — allocate a gradient
 *  nema_vg_path_set_shape  — upload segment+coordinate arrays to the GPU
 *  nema_vg_paint_set_type  — choose COLOR or GRAD_LINEAR fill
 *  nema_vg_paint_set_paint_color — set solid stroke/fill colour
 *  nema_vg_paint_set_grad_linear — attach a linear gradient to a paint
 *  nema_vg_stroke_set_width      — control anti-aliased stroke width
 *  nema_vg_set_fill_rule         — NEMA_VG_STROKE or NEMA_VG_FILL_NON_ZERO
 *  nema_vg_draw_path             — rasterise a path with a paint
 *  nema_vg_draw_line             — convenience: rasterise a single line
 *
 * Rendering pipeline (each frame)
 * ────────────────────────────────
 *  1. nema_cl_rewind / nema_cl_bind    — reset the command list
 *  2. nema_bind_dst_tex                — point GPU at the EEZ render buffer
 *  3. nema_set_clip                    — restrict to widget bounds
 *  4. nema_fill_rect (background)      — raster clear (fast, no VG stencil)
 *  5. nema_vg_set_global_matrix        — identity; VG paths are in pixel space
 *  6. draw grid lines via nema_vg_draw_line
 *  7. Rebuild polyline segment/data arrays for each series, call
 *     nema_vg_path_set_shape, then nema_vg_draw_path
 *  8. Draw area-fill polygon for series 0 (filled, non-zero rule)
 *  9. nema_cl_submit / nema_cl_wait    — execute on GPU
 * 10. display::markRenderBufferDirty
 */
void test_nema_gfx_vg(const WidgetCursor &widgetCursor) {
#if !defined(EEZ_PLATFORM_STM32)
    /* On the desktop simulator fall back to the raster demo. */
    test_nema_gfx(widgetCursor);
    return;
#else
    if (!nema_hal_stm32_ready) {
        return;
    }

    /* ── Static per-session state ─────────────────────────────────────── */

    /* One-time initialisation flags. */
    static bool s_initTried  = false;
    static bool s_vgReady    = false;   /* nema_vg_init() succeeded           */
    static int  s_vgWidth    = 0;       /* display dimensions used for VG init */
    static int  s_vgHeight   = 0;

    /* VG path handles — one per series + one for the area fill. */
    static NEMA_VG_PATH_HANDLE s_linePath[4];
    static NEMA_VG_PATH_HANDLE s_areaPath;

    /* VG paint handles — one solid-colour paint per series line,
     * one gradient paint for the area fill. */
    static NEMA_VG_PAINT_HANDLE s_linePaint[4];
    static NEMA_VG_PAINT_HANDLE s_areaPaint;

    /* Gradient object for the area fill (linear, top→bottom). */
    static NEMA_VG_GRAD_HANDLE  s_areaGrad;

    /* FPS tracking (same approach as the raster demo). */
    static uint32_t s_fpsTick   = 0;
    static uint32_t s_fpsFrames = 0;
    static uint32_t s_fpsValue  = 0;

    /* ── Guard: render buffer must exist ─────────────────────────────── */
    auto dst = display::g_renderBuffer;
    if (!dst) {
        return;
    }

    int displayWidth  = (int)display::getDisplayWidth();
    int displayHeight = (int)display::getDisplayHeight();
    if (displayWidth <= 0 || displayHeight <= 0 ||
        widgetCursor.w <= 0 || widgetCursor.h <= 0) {
        return;
    }

    /* ── One-time NemaGFX + NemaVG initialisation ────────────────────── */
    if (!s_initTried) {
        s_initTried = true;

        /*
         * nema_vg_init() allocates the stencil buffer used by the VG
         * rasteriser to accumulate coverage during path rendering.  The
         * stencil dimensions must be the next multiple-of-4 that is >= the
         * framebuffer size; here we pass the full display size directly
         * (the SDK rounds up internally).
         *
         * The stencil lives in NEMA_MEM_POOL_FB (pool 0, our EXTRAM pool).
         */
        nema_vg_init(displayWidth, displayHeight);
        s_vgWidth  = displayWidth;
        s_vgHeight = displayHeight;
        s_vgReady  = true;

        /*
         * NEMA_VG_QUALITY_FASTER — the single biggest performance lever.
         *
         * The default (NEMA_VG_QUALITY_BETTER) rasterises each path in two
         * GPU passes: one writes coverage to the stencil buffer, a second
         * reads it back and blends into the frame buffer.  QUALITY_FASTER
         * merges these into a single pass at the cost of slightly reduced
         * sub-pixel accuracy — imperceptible on chart lines.
         */
        nema_vg_set_quality(NEMA_VG_QUALITY_FASTER);

        /* ── Allocate VG path + paint objects ─────────────────────────
         * These are "heavy" objects that live in the tsi_malloc pool.
         * We create them once here and reuse every frame via
         * nema_vg_path_set_shape (which replaces the geometry without
         * reallocating the handle).
         */
        for (int i = 0; i < 4; i++) {
            s_linePath[i]  = nema_vg_path_create();
            s_linePaint[i] = nema_vg_paint_create();
            /* All line paints are solid-colour strokes — type set once. */
            nema_vg_paint_set_type(s_linePaint[i], NEMA_VG_PAINT_COLOR);
        }

        s_areaPath  = nema_vg_path_create();
        s_areaPaint = nema_vg_paint_create();
        nema_vg_paint_set_type(s_areaPaint, NEMA_VG_PAINT_GRAD_LINEAR);

        /*
         * Build the area-fill gradient: two stops.
         *   stop 0 (t=0.0) at the top of the fill — semi-opaque teal
         *   stop 1 (t=1.0) at the bottom           — fully transparent
         *
         * nema_vg_grad_set takes:
         *   stops_count — number of stops
         *   stops[]     — normalised positions along the gradient axis [0,1]
         *   colors[]    — RGBA values as color_var_t (uint32_t 0xAABBGGRR)
         */
        s_areaGrad = nema_vg_grad_create();
        float gradStops[2] = { 0.0f, 1.0f };
        color_var_t gradColors[2] = {
            nema_rgba(30, 200, 180, 140), /* top: teal, 55% opaque  */
            nema_rgba(30, 200, 180,   0)  /* bottom: fully transparent */
        };
        nema_vg_grad_set(s_areaGrad, 2, gradStops, gradColors);

        /* Grid lines are drawn with raster fills, no VG paint needed. */
    }

    if (!s_vgReady) {
        return;
    }

    /*
     * If the display was resized since VG init, re-init the stencil.
     * This handles orientation changes gracefully.
     */
    if (displayWidth != s_vgWidth || displayHeight != s_vgHeight) {
        nema_vg_bind_stencil(displayWidth, displayHeight);
        s_vgWidth  = displayWidth;
        s_vgHeight = displayHeight;
    }

    /* ── FPS counter ─────────────────────────────────────────────────── */
    uint32_t now = millis();
    if (s_fpsTick == 0) {
        s_fpsTick = now;
    }
    s_fpsFrames++;
    if (now - s_fpsTick >= 1000u) {
        s_fpsValue  = (s_fpsFrames * 1000u) / (now - s_fpsTick);
        s_fpsFrames = 0;
        s_fpsTick   = now;
    }
    float time = now * 0.001f; /* seconds, used to drive animation */

    /* ── Pixel format ────────────────────────────────────────────────── */
#if DISPLAY_BPP == 16
    const uint32_t nemaFmt = NEMA_RGB565;
#elif DISPLAY_BPP == 24
    const uint32_t nemaFmt = NEMA_RGB24;
#else
    const uint32_t nemaFmt = NEMA_ARGB8888;
#endif

    /* Physical address of the render buffer (flat address space: virt==phys). */
    uintptr_t dstPhys = tsi_virt2phys((void *)dst);
    if (dstPhys == 0) {
        dstPhys = (uintptr_t)dst;
    }

    /* ── Begin recording GPU commands ───────────────────────────────── */
    nema_cl_rewind(&nema_hal_stm32_cmd_list);
    nema_cl_bind(&nema_hal_stm32_cmd_list);

    /*
     * Bind the render target and clip to the widget rectangle.
     * All subsequent raster and VG operations respect this clip.
     */
    nema_bind_dst_tex(dstPhys, (uint32_t)displayWidth, (uint32_t)displayHeight,
                      nemaFmt, -1);
    nema_set_clip(widgetCursor.x, widgetCursor.y,
                  (uint32_t)widgetCursor.w, (uint32_t)widgetCursor.h);

    /*
     * Clear the background with a fast raster fill.
     * Using the raster path (not VG) here is intentional: background
     * clearing does not need anti-aliasing and is much faster.
     */
    nema_set_blend_fill(NEMA_BL_SRC);
    nema_fill_rect(widgetCursor.x, widgetCursor.y,
                   widgetCursor.w, widgetCursor.h,
                   nema_rgba(8, 12, 18, 255));

    /* ── Chart layout constants ─────────────────────────────────────── */
    const int   MARGIN_LEFT   = 36;  /* pixels reserved for Y-axis labels area */
    const int   MARGIN_RIGHT  = 10;
    const int   MARGIN_TOP    = 42;  /* reserved for FPS bar                   */
    const int   MARGIN_BOTTOM = 24;

    const float chartX  = (float)(widgetCursor.x + MARGIN_LEFT);
    const float chartY  = (float)(widgetCursor.y + MARGIN_TOP);
    const float chartW  = (float)(widgetCursor.w - MARGIN_LEFT - MARGIN_RIGHT);
    const float chartH  = (float)(widgetCursor.h - MARGIN_TOP  - MARGIN_BOTTOM);

    if (chartW < 4.0f || chartH < 4.0f) {
        return;
    }

    /*
     * Number of data samples per series.
     *
     * Each polyline path uses one NEMA_VG_PRIM_POLYLINE segment whose
     * coordinate array contains (N * 2) floats: x0,y0, x1,y1, …, xN-1,yN-1.
     * 300 points gives a smooth dense signal while staying well within the
     * 64 KiB tsi_malloc pool for the path geometry.
     */
    const int   N_POINTS = 100;

    /* ── Set global VG matrix to identity (world coords == pixel coords) */
    nema_matrix3x3_t identity;
    nema_mat3x3_load_identity(identity);
    nema_vg_set_global_matrix(identity);

    /* ── Draw grid lines (raster, not VG) ─────────────────────────────
     *
     * Grid lines are perfectly horizontal or vertical 1-pixel lines —
     * anti-aliasing adds nothing for axis-aligned geometry.  Using the
     * raster nema_fill_rect here avoids 11 separate VG draw calls, each
     * of which would set up a stencil pass + blend pass just to paint
     * a 1-px line.  The raster path is orders of magnitude cheaper.
     */
    nema_set_blend_fill(NEMA_BL_SRC_OVER);
    const uint32_t gridColor = nema_rgba(50, 60, 70, 255);

    /* Horizontal lines at y = 0%, 25%, 50%, 75%, 100% of chart height. */
    for (int g = 0; g <= 4; g++) {
        int gy = (int)(chartY + chartH * (g / 4.0f));
        nema_fill_rect((int)chartX, gy, (int)chartW, 1, gridColor);
    }
    /* Vertical lines at x = 0%, 20%, 40%, 60%, 80%, 100% of chart width. */
    for (int g = 0; g <= 5; g++) {
        int gx = (int)(chartX + chartW * (g / 5.0f));
        nema_fill_rect(gx, (int)chartY, 1, (int)chartH, gridColor);
    }

    /* ── Colour palettes for each series (animated brightness) ───────── */
    /*
     * Each series has a base hue; brightness pulses slowly so the chart
     * appears "alive" even when the data waveforms are stable.
     * Colours are expressed as nema_rgba(r, g, b, a) (0xAABBGGRR order
     * handled by the macro).
     */
    struct { uint8_t r, g, b; } palette[4] = {
        { 64,  200, 255 },   /* teal/cyan  — series 0 */
        { 255, 180,  64 },   /* amber      — series 1 */
        { 100, 255, 120 },   /* green      — series 2 */
        { 255,  80, 120 },   /* coral/red  — series 3 */
    };

    /* ── Segment + data buffers ────────────────────────────────────────
     *
     * NEMA_VG_PRIM_POLYLINE proved unreliable (draws only a single straight
     * line from first to last point, ignoring intermediate vertices).  We
     * use explicit MOVE + LINE×(N-1) segments instead — this is unambiguous:
     * each LINE command consumes exactly one (x,y) pair and produces one
     * line segment from the current point to that pair.
     *
     * Line-series path layout  (seg_size = N_POINTS, data_size = N_POINTS*2):
     *   segs : [ MOVE, LINE, LINE, ..., LINE ]   ← N_POINTS entries
     *   data : [ x0,y0,  x1,y1, ..., xN-1,yN-1 ]
     *
     * The static segment arrays are filled once on the first frame (the
     * geometry data changes every frame but the topology — which commands
     * appear — never changes).
     */
    static float   s_coords[N_POINTS * 2];        /* reused for each series  */
    static uint8_t s_lineSegs[N_POINTS];           /* MOVE + LINE×(N-1)       */
    static uint8_t s_areaSegs[N_POINTS + 3];       /* MOVE + LINE×(N+1) + CLOSE */
    static bool    s_segsInited = false;
    if (!s_segsInited) {
        s_segsInited  = true;
        s_lineSegs[0] = NEMA_VG_PRIM_MOVE;
        for (int i = 1; i < N_POINTS; i++) {
            s_lineSegs[i] = NEMA_VG_PRIM_LINE;
        }
        /* Area: MOVE, LINE×N_POINTS data points, LINE closing point, CLOSE */
        s_areaSegs[0] = NEMA_VG_PRIM_MOVE;
        for (int i = 1; i <= N_POINTS + 1; i++) {
            s_areaSegs[i] = NEMA_VG_PRIM_LINE;
        }
        s_areaSegs[N_POINTS + 2] = NEMA_VG_PRIM_CLOSE;
    }

    /* ── Render series lines ─────────────────────────────────────────── */
    /*
     * For each series we:
     *  1. Generate (x, y) screen coordinates from a mathematical formula.
     *  2. Upload the geometry to the path via nema_vg_path_set_shape.
     *  3. Set the paint colour.
     *  4. Set stroke width and draw as NEMA_VG_STROKE.
     *
     * The y data range is [-1, +1]; we map it to [chartY, chartY+chartH]
     * using:   screenY = chartY + (1 - normY) / 2 * chartH
     */
    nema_vg_set_fill_rule(NEMA_VG_STROKE);
    /*
     * BEVEL joins + BUTT caps eliminate the extra fan/arc geometry that
     * ROUND would generate at every vertex and endpoint.  For dense chart
     * lines (300 pts) this removes hundreds of small arc segments per
     * series from the command list, significantly reducing GPU work.
     */
    nema_vg_stroke_set_join_style(NEMA_VG_JOIN_BEVEL);
    nema_vg_stroke_set_cap_style(NEMA_VG_CAP_BUTT, NEMA_VG_CAP_BUTT);

    for (int s = 0; s < 4; s++) {
        /* -- Generate data for series s -------------------------------- */
        float minY = chartY, maxY = chartY + chartH; /* bbox tracking */
        for (int i = 0; i < N_POINTS; i++) {
            float t  = (float)i / (float)(N_POINTS - 1); /* 0..1              */
            float px = chartX + t * chartW;               /* screen X          */

            /* Each series uses a different combination of sine/cosine at
             * slightly different frequencies so they never fully overlap. */
            float phase = time;
            float y;
            switch (s) {
            case 0:
                /* Sine wave — primary series */
                y = sinf(t * 6.2832f * 3.0f + phase);
                break;
            case 1:
                /* Cosine at a different frequency */
                y = cosf(t * 6.2832f * 4.0f - phase * 0.7f);
                break;
            case 2:
                /* Compound: two components at different frequencies */
                y = 0.6f * sinf(t * 6.2832f * 2.5f + phase * 1.3f)
                  + 0.4f * cosf(t * 6.2832f * 7.0f - phase * 0.5f);
                break;
            default:
                /* Series 3: "noisy" sine — deterministic pseudo-noise
                 * using a high-frequency secondary component as a proxy. */
                y = 0.7f * sinf(t * 6.2832f * 3.0f + phase)
                  + 0.3f * sinf(t * 6.2832f * 23.0f + phase * 3.1f);
                break;
            }

            /* Clamp to [-1, 1] so the path stays inside the chart area. */
            if (y >  1.0f) y =  1.0f;
            if (y < -1.0f) y = -1.0f;

            /* Map [-1, 1] → [chartY, chartY+chartH] (top = +1). */
            float py = chartY + (1.0f - y) * 0.5f * chartH;

            s_coords[i * 2    ] = px;
            s_coords[i * 2 + 1] = py;
            if (py < minY) minY = py;
            if (py > maxY) maxY = py;
        }

        /* -- Upload path geometry + bounding box to the GPU path object --
         *
         * nema_vg_path_set_shape_and_bbox does everything set_shape does but
         * also accepts the bounding box from the caller, skipping the CPU-side
         * min/max scan the library would otherwise perform internally on the
         * full coordinate array.  The bbox is {minX, minY, maxX, maxY}; we
         * expand by the stroke half-width so the box fully contains the stroke.
         */
        float sw = (s == 0) ? 2.5f : 1.5f;
        nema_vg_float_t bbox[4] = {
            chartX,        minY - sw,
            chartX + chartW, maxY + sw
        };
        nema_vg_path_set_shape_and_bbox(s_linePath[s],
                                        N_POINTS,
                                        s_lineSegs,
                                        N_POINTS * 2,
                                        s_coords,
                                        bbox);

        /* -- Set animated paint colour --------------------------------- */
        /*
         * Brightness pulses at ~0.5 Hz with a per-series phase offset so
         * the series cycle independently.  Scale into [180, 255] range.
         */
        float bright = 0.5f + 0.5f * sinf(time * 3.14159f + (float)s * 1.5f);
        float scale  = 0.71f + 0.29f * bright;   /* maps [0,1] → [0.71, 1.0] */
        uint8_t cr = (uint8_t)(palette[s].r * scale);
        uint8_t cg = (uint8_t)(palette[s].g * scale);
        uint8_t cb = (uint8_t)(palette[s].b * scale);
        nema_vg_paint_set_paint_color(s_linePaint[s], nema_rgba(cr, cg, cb, 255));

        /* -- Choose stroke width (series 0 is slightly thicker) -------- */
        nema_vg_stroke_set_width(s == 0 ? 2.5f : 1.5f);

        /* -- Rasterise ------------------------------------------------- */
        nema_vg_draw_path(s_linePath[s], s_linePaint[s]);
    }

    /* ── Filled area under series 0 (linear gradient, blended) ─────── */
    /*
     * We draw a closed polygon that follows series 0 along the top and
     * closes along the bottom edge of the chart area.  The shape is:
     *
     *   MOVE to (x0, bottomY)
     *   POLYLINE through all data points (x0,y0)..(xN-1,yN-1)
     *   LINE to (xN-1, bottomY)
     *   CLOSE
     *
     * NemaVG will fill this polygon using the even-odd rule.  Because the
     * series-0 coordinates are still in s_coords from the last iteration of
     * the loop above, we need to rebuild them.  We use a dedicated larger
     * buffer for the area polygon (N points + 2 closing points).
     *
     * Segment layout for the area polygon:
     *   [MOVE, POLYLINE(N points), LINE, CLOSE]
     *
     * nema_vg_path_set_shape data layout:
     *   [moveX, moveY,  p0x,p0y, p1x,p1y, ..., pN-1x,pN-1y,  closeX,closeY]
     */
    /*
     * Area polygon segment layout  (seg_size = N_POINTS+3, data_size = (N_POINTS+2)*2):
     *   segs : [ MOVE,  LINE×N_POINTS,  LINE,  CLOSE ]
     *   data : [ x_bl,y_bl,  p0x,p0y,...,pN-1x,pN-1y,  x_br,y_br ]
     * where (x_bl,y_bl) = bottom-left anchor, (x_br,y_br) = bottom-right anchor.
     */
    static float s_areaCoords[(N_POINTS + 2) * 2];

    float bottomY = chartY + chartH;

    /* First point: move to left edge at bottom. */
    s_areaCoords[0] = chartX;
    s_areaCoords[1] = bottomY;

    /* N data points for series 0 (regenerate). */
    for (int i = 0; i < N_POINTS; i++) {
        float t = (float)i / (float)(N_POINTS - 1);
        float y = sinf(t * 6.2832f * 3.0f + time);
        if (y >  1.0f) y =  1.0f;
        if (y < -1.0f) y = -1.0f;
        s_areaCoords[(1 + i) * 2    ] = chartX + t * chartW;
        s_areaCoords[(1 + i) * 2 + 1] = chartY + (1.0f - y) * 0.5f * chartH;
    }

    /* Closing line: right edge at bottom. */
    s_areaCoords[(1 + N_POINTS) * 2    ] = chartX + chartW;
    s_areaCoords[(1 + N_POINTS) * 2 + 1] = bottomY;

    /* Compute bbox for the area polygon: x spans the full chart width,
     * y spans from the topmost data point down to the bottom edge. */
    float areaMinY = chartY + chartH, areaMaxY = bottomY;
    for (int i = 0; i < N_POINTS; i++) {
        float py = s_areaCoords[(1 + i) * 2 + 1];
        if (py < areaMinY) areaMinY = py;
    }
    nema_vg_float_t areaBbox[4] = { chartX, areaMinY, chartX + chartW, areaMaxY };
    nema_vg_path_set_shape_and_bbox(s_areaPath,
                                    N_POINTS + 3,
                                    s_areaSegs,
                                    (N_POINTS + 2) * 2,
                                    s_areaCoords,
                                    areaBbox);

    /*
     * Attach the linear gradient to the area paint.
     *
     * The gradient axis runs from (chartX, chartY) at the top to
     * (chartX, chartY+chartH) at the bottom — a pure vertical gradient.
     * NEMA_TEX_CLAMP keeps the terminal colours at the edges.
     */
    nema_vg_paint_set_grad_linear(s_areaPaint, s_areaGrad,
                                  chartX, chartY,
                                  chartX, bottomY,
                                  NEMA_TEX_CLAMP);

    /*
     * Draw the area polygon as a filled shape.
     * NEMA_VG_FILL_NON_ZERO correctly fills convex-ish shapes like ours.
     */
    nema_vg_set_fill_rule(NEMA_VG_FILL_NON_ZERO);
    nema_vg_draw_path(s_areaPath, s_areaPaint);

    /* ── FPS counter (raster pixel-font, same as raster demo) ─────────
     * We borrow the same inline bitmap-font trick used in test_nema_gfx,
     * but draw directly with nema_fill_rect here so this function is
     * self-contained.  Only digits and 'F','P','S',' ' are needed.
     */
    auto vgGlyphRows = [](char ch) -> const char * const * {
        static const char * const G0[] = { "111","101","101","101","111" };
        static const char * const G1[] = { "010","110","010","010","111" };
        static const char * const G2[] = { "111","001","111","100","111" };
        static const char * const G3[] = { "111","001","111","001","111" };
        static const char * const G4[] = { "101","101","111","001","001" };
        static const char * const G5[] = { "111","100","111","001","111" };
        static const char * const G6[] = { "111","100","111","101","111" };
        static const char * const G7[] = { "111","001","001","001","001" };
        static const char * const G8[] = { "111","101","111","101","111" };
        static const char * const G9[] = { "111","101","111","001","111" };
        static const char * const GF[] = { "111","100","110","100","100" };
        static const char * const GP[] = { "110","101","110","100","100" };
        static const char * const GS[] = { "111","100","111","001","111" };
        static const char * const GX[] = { "000","000","000","000","000" };
        switch (ch) {
        case '0': return G0; case '1': return G1; case '2': return G2;
        case '3': return G3; case '4': return G4; case '5': return G5;
        case '6': return G6; case '7': return G7; case '8': return G8;
        case '9': return G9; case 'F': return GF; case 'P': return GP;
        case 'S': return GS; default: return GX;
        }
    };

    auto vgDrawText = [&](const char *text, int x, int y, int sc,
                          uint8_t r, uint8_t g, uint8_t b) {
        nema_set_blend_fill(NEMA_BL_SRC_OVER);
        int cx = x;
        for (const char *ch = text; *ch; ch++) {
            auto rows = vgGlyphRows(*ch);
            for (int row = 0; row < 5; row++) {
                for (int col = 0; col < 3; col++) {
                    if (rows[row][col] == '1') {
                        int ps = sc - 1;
                        if (ps < 1) ps = 1;
                        nema_fill_rect(cx + col * sc, y + row * sc, ps, ps,
                                       nema_rgba(r, g, b, 255));
                    }
                }
            }
            cx += sc * 4;
        }
    };

    /* Badge card behind the FPS text. */
    nema_set_blend_fill(NEMA_BL_SRC_OVER);
    nema_fill_rounded_rect(widgetCursor.x + 4,
                           widgetCursor.y + 4,
                           130, 34, 8,
                           nema_rgba(10, 16, 24, 210));

    char fpsBuf[20];
    snprintf(fpsBuf, sizeof(fpsBuf), "FPS %lu VG", (unsigned long)s_fpsValue);
    vgDrawText(fpsBuf, widgetCursor.x + 10, widgetCursor.y + 10, 4,
               64, 200, 255);

    /* ── Submit command list to GPU and wait ─────────────────────────── */
    /*
     * nema_cl_submit dispatches the recorded command list to the GPU via
     * the ring buffer.  nema_cl_wait spins until the GPU signals that
     * command list ID is complete (via the completion ISR).
     * After this point it is safe to present the render buffer.
     */
    nema_cl_submit(&nema_hal_stm32_cmd_list);
    nema_cl_wait(&nema_hal_stm32_cmd_list);

    display::markRenderBufferDirty();
#endif
}

void data_test_nema_gfx_canvas(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
	if (operation == DATA_OPERATION_GET) {
		value = Value((void *)test_nema_gfx, VALUE_TYPE_POINTER);
	} else if (operation == DATA_OPERATION_GET_CANVAS_REFRESH_STATE) {
        static int refresh;
	    value = refresh++;
	} 
}

void data_debug_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    static char debug_info_str_1[2048];
    static char debug_info_str_2[2048];
    static char *debug_info_str;

    if (debug_info_str == debug_info_str_2) {
        debug_info_str = debug_info_str_1;
    } else {
        debug_info_str = debug_info_str_2;
    }

    static uint32_t last_debugSysmcuSpiSuccess;
    static uint32_t rate_debugSysmcuSpiSuccess;

    static uint32_t last_debugDIB1SpiSuccess;
    static uint32_t rate_debugDIB1SpiSuccess;
    static uint32_t last_debugDIB1Tick;
    static uint32_t rate_debugDIB1Tick;
    static uint32_t last_debugDIB1WaitForIrq;
    static uint32_t rate_debugDIB1WaitForIrq;
    static uint32_t first_debug_dib1_adc_samples_skipped;
    static uint32_t last_debug_dib1_adc_samples_skipped;
    static uint32_t rate_debug_dib1_adc_samples_skipped;

    static bool first_time = true;
    static uint32_t last_tick;
    uint32_t tick = millis();
    if (tick - last_tick >= 1000) {
        last_tick = tick;

        rate_debugSysmcuSpiSuccess = g_debugSysmcuSpiSuccess - last_debugSysmcuSpiSuccess;
        last_debugSysmcuSpiSuccess = g_debugSysmcuSpiSuccess;

        rate_debugDIB1SpiSuccess = g_debugDIB1SpiSuccess - last_debugDIB1SpiSuccess;
        last_debugDIB1SpiSuccess = g_debugDIB1SpiSuccess;

        rate_debugDIB1Tick = g_debugDIB1Tick - last_debugDIB1Tick;
        last_debugDIB1Tick = g_debugDIB1Tick;

        rate_debugDIB1WaitForIrq = g_debugDIB1WaitForIrq - last_debugDIB1WaitForIrq;
        last_debugDIB1WaitForIrq = g_debugDIB1WaitForIrq;

        if (first_time) {
            first_debug_dib1_adc_samples_skipped = g_debug_dib1_adc_samples_skipped;
        }
        // module sends total number of skipped samples, which wraps around
        rate_debug_dib1_adc_samples_skipped = g_debug_dib1_adc_samples_skipped - last_debug_dib1_adc_samples_skipped - first_debug_dib1_adc_samples_skipped;
        last_debug_dib1_adc_samples_skipped = g_debug_dib1_adc_samples_skipped - first_debug_dib1_adc_samples_skipped;

        first_time = false;
    }

#if 1
    snprintf(debug_info_str, sizeof(debug_info_str_1), 
        "TOUCH %d %d %d\n%s %s %s %s\n%d %s\nsymcu_spi_ok = %u (%u per sec), symcu_spi_err = %u\n\ndib1_spi_ok = %u (%u per sec), dib1_spi_err = %u\ndib1_tick = %u per sec, wait_irq = %u per sec\nADC SPS = %u, ADC SPS rx = %u, DIB1 rx KB/sec = %u\nADC samples skipped = %u per sec (%u)\n\ntouch_rate=%u\ngui_state_size=%u\nETH %u %x   %u %u %u %u   %u %u %u %u   %u %x   %x %x %x   %u %u   %u %u   %x %x   %x %x %x %x   %u %u %u %u   %d %u\nDHCP %u %u %u %d %u %u\nARP %u %u %u %d\nPHY %x %x %x %u %u",
        g_last_touch_x, g_last_touch_y, g_last_touch_pressed,
        g_user_sw1 ? "USER_SW1" : "",
        g_user_sw2 ? "USER_SW2" : "",
        g_user_sw3 ? "USER_SW3" : "",
        g_user_sw4 ? "USER_SW4" : "",
        (int)g_encoder_value,
        g_encoder_sw ? "ENC_SW" : "",
        (unsigned int)g_debugSysmcuSpiSuccess,
        (unsigned int)rate_debugSysmcuSpiSuccess,
        (unsigned int)g_debugSysmcuSpiError,
        (unsigned int)g_debugDIB1SpiSuccess,
        (unsigned int)rate_debugDIB1SpiSuccess,
        (unsigned int)g_debugDIB1SpiError,
        (unsigned int)rate_debugDIB1Tick,
        (unsigned int)rate_debugDIB1WaitForIrq,
        (unsigned int)g_debug_dib1_adc_sps_rate,
        (unsigned int)g_debug_dib1_adc_sps_rx_rate,
        (unsigned int)g_debug_dib1_transfer_rate,
        (unsigned int)rate_debug_dib1_adc_samples_skipped,
        (unsigned int)(g_debug_dib1_adc_samples_skipped - first_debug_dib1_adc_samples_skipped),
        (unsigned int)g_touch_cnt_rate,
        (unsigned int)g_maxGuiStateSize,

        (unsigned int)eth_link_up,
        (unsigned int)eth_ip_addr,

#ifdef EEZ_PLATFORM_STM32
        (unsigned int)g_eth_dbg_irq_count,
        (unsigned int)g_eth_dbg_rx_cplt_count,
        (unsigned int)g_eth_dbg_rx_dma_error_count,
        (unsigned int)g_eth_dbg_rx_alloc_ok_count,

        (unsigned int)g_eth_dbg_rx_alloc_err_count,
        (unsigned int)g_eth_dbg_rx_read_nonnull_count,
        (unsigned int)g_eth_dbg_rx_read_null_count,
        (unsigned int)g_eth_dbg_rx_link_cb_count,

        (unsigned int)g_eth_dbg_tx_cplt_count,
        (unsigned int)g_eth_dbg_dma_csr_last,
        (unsigned int)g_eth_dbg_dma_cier_last,
        (unsigned int)g_eth_dbg_mac_ier_last,
        (unsigned int)g_eth_dbg_mac_isr_last,
        (unsigned int)g_eth_dbg_nvic_iser_eth,
        (unsigned int)g_eth_dbg_nvic_ispr_eth,
        (unsigned int)g_eth_dbg_nvic_force_count,
        (unsigned int)g_eth_dbg_nvic_iser_readback,
        (unsigned int)g_eth_dbg_start_it_dmacier_last,
        (unsigned int)g_eth_dbg_start_it_macier_last,
        (unsigned int)g_eth_dbg_irq_dmacsr_last,
        (unsigned int)g_eth_dbg_irq_dmacier_last,
        (unsigned int)g_eth_dbg_irq_macisr_last,
        (unsigned int)g_eth_dbg_irq_macier_last,
        (unsigned int)g_eth_dbg_tx_attempt_count,
        (unsigned int)g_eth_dbg_tx_hal_ok_count,
        (unsigned int)g_eth_dbg_tx_hal_busy_count,
        (unsigned int)g_eth_dbg_tx_hal_err_count,
        
        (int)g_eth_dbg_phy_link_state_last,
        (unsigned int)g_eth_dbg_start_it_count,

        (unsigned int)g_eth_dbg_dhcp_start_count,
        (unsigned int)g_eth_dbg_dhcp_start_ok_count,
        (unsigned int)g_eth_dbg_dhcp_start_err_count,
        (int)g_eth_dbg_dhcp_start_last_err,
        (unsigned int)g_eth_dbg_dhcp_bound_count,
        (unsigned int)g_eth_dbg_dhcp_last_supplied,

        (unsigned int)g_eth_dbg_arp_announce_count,
        (unsigned int)g_eth_dbg_arp_announce_ok_count,
        (unsigned int)g_eth_dbg_arp_announce_err_count,
        (int)g_eth_dbg_arp_announce_last_err,

        (unsigned int)g_eth_dbg_phy_reg_bmcr,
        (unsigned int)g_eth_dbg_phy_reg_bsr,
        (unsigned int)g_eth_dbg_phy_reg_scsr,
        (unsigned int)g_eth_dbg_phy_reg_read_count,
        (unsigned int)g_eth_dbg_phy_reg_read_err_count
#else
        0,
        0,
        0,
        0,

        0,
        0,
        0,
        0,

        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        
        0,
        0,

        0,
        0,
        0,
        0,
        0,
        0,

        0,
        0,
        0,
        0,

        0,
        0,
        0,
        0,
        0
#endif

    );

#else
    snprintf(debug_info_str, sizeof(debug_info_str_1), "%u per sec", (unsigned int)rate_debugDIB1SpiSuccess);
#endif

    value = debug_info_str;
}

void data_power_channel_off_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto cursor = widgetCursor.cursor;
        int iChannel = cursor >= 0 ? cursor : (g_powerChannel ? g_powerChannel->powerChannelIndex : 0);
        auto &channel = PowerChannel::get(iChannel);

        int ignorePowerChannelIndex;
        value =
            channel_dispatcher::isErrorInputVoltageDetectedWhenChannellIsOff(channel.channelAddress, ignorePowerChannelIndex) ? 2 :
            channel_dispatcher::isSignificantInputVoltageDetectedWhenChannellIsOff(channel.channelAddress, ignorePowerChannelIndex) ? 1 :
            0;
        (void)ignorePowerChannelIndex;
    }
}

} // namespace gui
} // namespace eez

#endif
