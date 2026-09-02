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

#pragma once

#include <eez/gui/data.h>

#include <bb3/event_queue.h>

namespace eez {

namespace gui {

#define ENUM_DEFINITIONS \
    ENUM_DEFINITION(TRIGGER_SOURCE) \
    ENUM_DEFINITION(IO_PINS_POLARITY) \
    ENUM_DEFINITION(IO_PINS_INPUT1_FUNCTION) \
    ENUM_DEFINITION(IO_PINS_INPUT1_FUNCTION_WITH_DLOG_TRIGGER) \
    ENUM_DEFINITION(IO_PINS_INPUT2_FUNCTION) \
    ENUM_DEFINITION(IO_PINS_INPUT2_FUNCTION_WITH_DLOG_TRIGGER) \
    ENUM_DEFINITION(IO_PINS_OUTPUT1_FUNCTION) \
    ENUM_DEFINITION(IO_PINS_OUTPUT2_FUNCTION) \
    ENUM_DEFINITION(DST_RULE) \
    ENUM_DEFINITION(DATE_TIME_FORMAT) \
    ENUM_DEFINITION(USER_SWITCH_ACTION) \
    ENUM_DEFINITION(FILE_MANAGER_SORT_BY) \
    ENUM_DEFINITION(QUEUE_FILTER) \
    ENUM_DEFINITION(MODULE_TYPE) \
    ENUM_DEFINITION(DLOG_VIEW_LEGEND_VIEW_OPTION) \
    ENUM_DEFINITION(USB_MODE) \
    ENUM_DEFINITION(USB_DEVICE_CLASS) \
    ENUM_DEFINITION(UART_MODE) \
    ENUM_DEFINITION(UART_BAUD_RATE) \
    ENUM_DEFINITION(UART_DATA_BITS) \
    ENUM_DEFINITION(UART_STOP_BITS) \
    ENUM_DEFINITION(UART_PARITY)

#define ENUM_DEFINITION(NAME) ENUM_DEFINITION_##NAME,
enum EnumDefinition {
	ENUM_DEFINITIONS
};
#undef ENUM_DEFINITION

#define ENUM_DEFINITION(NAME) extern EnumItem g_enumDefinition_##NAME[];
ENUM_DEFINITIONS
#undef ENUM_DEFINITION

Value MakeValue(float value, Unit unit);
Value MakeValue(float value, Unit unit, uint16_t options);
Value MakeLessThenMinMessageValue(float float_, const Value &value_);
Value MakeGreaterThenMaxMessageValue(float float_, const Value &value_);
Value MakeScpiErrorValue(int16_t errorCode);

Value MakeLogEventValue(event_queue::Event *e);
void eventValueToText(const Value &value, char *text, int count);
bool compareEventValues(const Value &a, const Value &b);
Value MakeLogEventMessageValue(int16_t eventId);

} // namespace gui
} // namespace eez