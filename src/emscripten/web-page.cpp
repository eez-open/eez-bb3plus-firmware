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

// The functions the web page (web/main.js) calls, on the main thread of the
// page. BB3+ runs in its own threads, so they only pass the data on and
// return.

#include <eez/conf-internal.h>

#include <emscripten.h>

#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <string>
#include <vector>

#include <eez/core/os.h>
#include <eez/gui/gui.h>
#include <eez/gui/display.h>

#include <bb3/console.h>
#include <bb3/firmware.h>
#include <bb3/keyboard.h>
#include <bb3/libs/image/qoi.h>
#include <bb3/module/module.h>
#include <bb3/module/module-bridge-local.h>
#include <bb3/module/module-slot-change.h>
#include <bb3/platform/button.h>
#include <bb3/platform/encoder.h>
#include <bb3/platform/simulator/board.h>

extern "C" {

// web-page-library.js: gives the frame to the page
void bb3_web_page_put_frame(const uint32_t *frame, int width, int height);

////////////////////////////////////////////////////////////////////////////////
// The display

// Called for every frame of the page (requestAnimationFrame): gives the picture
// of the display to the page (Module.onDisplayFrame) if there is a new one.
EMSCRIPTEN_KEEPALIVE void bb3_web_page_update_display() {
    static uint32_t g_drawnFrameCounter;

    uint32_t counter;
    const uint32_t *frame = eez::gui::display::getPresentedFrame(counter);
    if (!frame || counter == g_drawnFrameCounter) {
        return;
    }
    g_drawnFrameCounter = counter;

    bb3_web_page_put_frame(frame, DISPLAY_WIDTH, DISPLAY_HEIGHT);
}

////////////////////////////////////////////////////////////////////////////////
// The front panel (web/front-panel.js). The mouse and the mouse wheel over the
// display are onPointerEvent and onMouseWheelEvent of the EEZ Framework.

// index: 0 to 3
EMSCRIPTEN_KEEPALIVE void bb3_web_page_set_user_switch(int index, int pressed) {
    if (index >= 0 && index < 4) {
        eez::platform::g_userSwitchPressed[index] = pressed != 0;
    }
}

// counter: detents, clockwise is positive
EMSCRIPTEN_KEEPALIVE void bb3_web_page_turn_knob(int counter) {
    eez::platform::encoder::turnKnob(counter);
}

EMSCRIPTEN_KEEPALIVE void bb3_web_page_click_knob() {
    eez::platform::encoder::write(0, true);
}

// the angle of the knob in detents
EMSCRIPTEN_KEEPALIVE int bb3_web_page_get_knob_position() {
    return eez::platform::encoder::getPosition();
}

////////////////////////////////////////////////////////////////////////////////
// The modules

static std::string toJson(const std::string &text) {
    std::string json = "\"";
    for (char c : text) {
        if (c == '"' || c == '\\') {
            json += '\\';
        }
        if ((unsigned char)c >= ' ') {
            json += c;
        }
    }
    return json + "\"";
}

// The module types that can be put in the slots, after the boot. JSON:
//
//   [{ type, library, name, width, leds: [{ name, x, y, size, colors: [0xRRGGBB, ...] }, ...] }, ...]
//
// library is <library> of the file module-<library>.wasm, for the others see
// ModuleLibraryInfo.
EMSCRIPTEN_KEEPALIVE const char *bb3_web_page_get_module_types() {
    static std::string json;
    json = "[";
    for (int i = 0; i < getNumModuleLibraries(); i++) {
        const ModuleLibraryInfo *library = getModuleLibrary(i);
        json += i > 0 ? "," : "";
        json += "{\"type\":" + std::to_string(library->moduleType);
        json += ",\"library\":" + toJson(library->libraryName);
        json += ",\"name\":" + toJson(library->name);
        json += ",\"width\":" + std::to_string(library->width);
        json += ",\"leds\":[";
        for (size_t j = 0; j < library->leds.size(); j++) {
            const ModuleLibraryInfo::Led &led = library->leds[j];
            json += j > 0 ? "," : "";
            json += "{\"name\":" + toJson(led.name);
            json += ",\"x\":" + std::to_string(led.x);
            json += ",\"y\":" + std::to_string(led.y);
            json += ",\"size\":" + std::to_string(led.size);
            json += ",\"colors\":[";
            for (size_t k = 0; k < led.colors.size(); k++) {
                json += (k > 0 ? "," : "") + std::to_string(led.colors[k]);
            }
            json += "]}";
        }
        json += "]}";
    }
    json += "]";
    return json.c_str();
}

// The picture of the front mask of a module type: size is set to its width and
// height, the result are its pixels (R, G, B, A), valid until the next call. NULL
// if it has none.
EMSCRIPTEN_KEEPALIVE const uint32_t *bb3_web_page_get_module_mask(int moduleType, int *size) {
    static std::vector<uint32_t> pixels;
    const ModuleLibraryInfo *library = findModuleLibrary((uint16_t)moduleType);
    if (!library || library->mask.empty() || !qoiDecode(library->mask.data(), library->mask.size(), pixels, size[0], size[1])) {
        return nullptr;
    }
    return pixels.data();
}

EMSCRIPTEN_KEEPALIVE int bb3_web_page_get_num_slots() {
    return eez::NUM_SLOTS;
}

// 0 for an empty slot
EMSCRIPTEN_KEEPALIVE int bb3_web_page_get_slot_module_type(int slotIndex) {
    return eez::modules::getSlotModuleType(slotIndex);
}

// 1 while the module of the slot is being changed
EMSCRIPTEN_KEEPALIVE int bb3_web_page_is_slot_changing(int slotIndex) {
    return eez::modules::isSlotChanging(slotIndex);
}

// 1 if the module can be in the slot (module/module-slot-change.h)
EMSCRIPTEN_KEEPALIVE int bb3_web_page_fits_in_slot(int slotIndex, int moduleType) {
    return eez::modules::fitsInSlot(slotIndex, (uint16_t)moduleType);
}

// the slot of the wide module that covers this slot, -1 if none
EMSCRIPTEN_KEEPALIVE int bb3_web_page_get_covering_slot(int slotIndex) {
    return eez::modules::getCoveringSlot(slotIndex);
}

EMSCRIPTEN_KEEPALIVE void bb3_web_page_set_slot_module_type(int slotIndex, int moduleType) {
    eez::modules::changeSlotModule(slotIndex, (uint16_t)moduleType);
}

// see getModuleLeds
EMSCRIPTEN_KEEPALIVE uint32_t bb3_web_page_get_slot_leds(int slotIndex) {
    return getModuleLeds(slotIndex);
}

////////////////////////////////////////////////////////////////////////////////
// The loads on the terminals of the slots (platform/simulator/load.h). The page has
// the values in the units of LoadParam::unit.

using namespace eez::simulator;

// null if it is not finite
static std::string toJson(double value) {
    if (!isfinite(value)) {
        return "null";
    }
    char text[32];
    snprintf(text, sizeof(text), "%.7g", value);
    return text;
}

// JSON:
//
//   [{ name, params: [{ name, unit, min, max, options: [name, ...] or null }, ...] }, ...]
EMSCRIPTEN_KEEPALIVE const char *bb3_web_page_get_load_types() {
    static std::string json;
    json = "[";
    for (int type = 0; type < NUM_LOAD_TYPES; type++) {
        const LoadTypeInfo &info = getLoadTypeInfo(type);
        json += type > 0 ? "," : "";
        json += "{\"name\":" + toJson(std::string(info.name)) + ",\"params\":[";
        for (int i = 0; i < info.numParams; i++) {
            const LoadParam &param = info.params[i];
            json += i > 0 ? "," : "";
            json += "{\"name\":" + toJson(std::string(param.name));
            json += ",\"unit\":" + toJson(std::string(param.unit));
            json += ",\"min\":" + toJson(param.min / param.factor);
            json += ",\"max\":" + toJson(param.max / param.factor);
            json += ",\"options\":";
            if (param.options) {
                json += "[";
                for (int j = 0; param.options[j]; j++) {
                    json += (j > 0 ? "," : "") + toJson(std::string(param.optionNames[j]));
                }
                json += "]";
            } else {
                json += "null";
            }
            json += "}";
        }
        json += "]}";
    }
    json += "]";
    return json.c_str();
}

// 1 if the module in the slot has a power output, so its load is used
EMSCRIPTEN_KEEPALIVE int bb3_web_page_has_power_output(int slotIndex) {
    return board::hasPowerOutput(slotIndex);
}

// JSON, a value of params is null for an infinite resistance:
//
//   { type, isConnected, params: [value, ...], isParamUsed: [boolean, ...], voltage, current, values: [{ name, text }, ...] }
EMSCRIPTEN_KEEPALIVE const char *bb3_web_page_get_load_state(int slotIndex) {
    static std::string json;
    board::LoadState state;
    board::getLoadState(slotIndex, state);
    const LoadTypeInfo &info = getLoadTypeInfo(state.type);
    json = "{\"type\":" + std::to_string(state.type);
    json += std::string(",\"isConnected\":") + (state.isConnected ? "true" : "false");
    json += ",\"params\":[";
    for (int i = 0; i < state.numParams; i++) {
        json += (i > 0 ? "," : "") + toJson(state.params[i] / info.params[i].factor);
    }
    json += "],\"isParamUsed\":[";
    for (int i = 0; i < state.numParams; i++) {
        json += i > 0 ? "," : "";
        json += state.isParamUsed[i] ? "true" : "false";
    }
    json += "],\"voltage\":" + toJson(state.voltage);
    json += ",\"current\":" + toJson(state.current);
    json += ",\"values\":[";
    for (int i = 0; i < state.numValues; i++) {
        const LoadValue &value = state.values[i];
        char text[64];
        if (value.text) {
            snprintf(text, sizeof(text), "%s", value.text);
        } else {
            snprintf(text, sizeof(text), "%.*f %s", value.decimals, value.value, value.unit);
        }
        json += i > 0 ? "," : "";
        json += "{\"name\":" + toJson(std::string(value.name)) + ",\"text\":" + toJson(std::string(text)) + "}";
    }
    json += "]}";
    return json.c_str();
}

EMSCRIPTEN_KEEPALIVE void bb3_web_page_set_load_type(int slotIndex, int type) {
    if (type >= 0 && type < NUM_LOAD_TYPES) {
        board::setLoadType(slotIndex, type);
    }
}

// The parameter of the load if it is still of the type. The value is limited to the
// range of the parameter.
EMSCRIPTEN_KEEPALIVE void bb3_web_page_set_load_param(int slotIndex, int type, int index, double value) {
    if (type >= 0 && type < NUM_LOAD_TYPES && index >= 0 && index < getLoadTypeInfo(type).numParams) {
        const LoadParam &param = getLoadTypeInfo(type).params[index];
        board::setLoadParam(slotIndex, type, index, std::min(std::max((float)(value * param.factor), param.min), param.max));
    }
}

EMSCRIPTEN_KEEPALIVE void bb3_web_page_set_load_connected(int slotIndex, int isConnected) {
    board::setLoadConnected(slotIndex, isConnected != 0);
}

EMSCRIPTEN_KEEPALIVE void bb3_web_page_reset_load(int slotIndex) {
    board::resetLoad(slotIndex);
}

////////////////////////////////////////////////////////////////////////////////
// The keyboard

// mod: KEY_MOD_..., scancode: the USB HID usage of the key (KEY_...)
EMSCRIPTEN_KEEPALIVE void bb3_web_page_on_key_down(int mod, int scancode) {
    eez::keyboard::onKeyPressed((uint8_t)mod, (uint8_t)scancode);
}

////////////////////////////////////////////////////////////////////////////////
// The console: the serial SCPI interface, as stdin of the other simulators.
// Its output is stdout (print of the page).

EMSCRIPTEN_KEEPALIVE void bb3_web_page_console_input(const char *text) {
    for (; *text; text++) {
        eez::console::put(*text);
    }
}

////////////////////////////////////////////////////////////////////////////////

// 1 when BB3+ has booted
EMSCRIPTEN_KEEPALIVE int bb3_web_page_is_booted() {
    return eez::g_isBooted;
}

} // extern "C"
