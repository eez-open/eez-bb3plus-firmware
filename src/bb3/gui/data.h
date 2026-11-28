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
#include <eez/flow/flow_defs_v3.h>

#include <bb3/event_queue.h>

namespace eez {

namespace gui {

// The options of a Dropdown widget made at run time, in a native data item:
// an array of the labels of the options, getLabel(i) gives the label of the
// option i (a Value of a string). The data of the widget is the index of the
// selected option. Without memory the value is null (no options).
template <typename GetLabel>
Value makeOptions(int numOptions, GetLabel getLabel) {
    Value options = Value::makeArrayRef(numOptions, flow::defs_v3::ARRAY_TYPE_STRING, 0x5b2e7d41);
    auto array = options.getArray();
    if (array) {
        for (int i = 0; i < numOptions; i++) {
            array->values[i] = getLabel(i);
        }
    }
    return options;
}

} // namespace gui
} // namespace eez