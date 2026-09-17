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

// The values of the BB3+ value types (CUSTOM_VALUE_TYPES in
// conf/eez-framework-conf.h). The compare, text and type name functions of the
// value types are in value_types.cpp.

namespace eez {
namespace gui {

Value MakeValue(float value, Unit unit);
Value MakeLessThanMinMessageValue(float float_, const Value &value_);
Value MakeGreaterThanMaxMessageValue(float float_, const Value &value_);
Value MakeMacAddressValue(uint8_t *macAddress);
Value MakeFirmwareVersionValue(uint8_t majorVersion, uint8_t minorVersion);
Value MakeScpiErrorValue(int16_t errorCode);
Value MakeLogEventMessageValue(int16_t eventId);

} // namespace gui
} // namespace eez
