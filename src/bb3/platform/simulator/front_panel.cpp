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

#if defined(EEZ_PLATFORM_SIMULATOR)

#include <bb3/platform/simulator/front_panel.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <vector>

#include <eez/core/os.h>
#include <eez/gui/gui.h>
#include <eez/platform/simulator/events.h>

#include <bb3/firmware.h>
#include <bb3/module/module.h>
#include <bb3/module/module-bridge-local.h>
#include <bb3/module/module-slot-change.h>
#include <bb3/platform/encoder.h>
#include <bb3/platform/simulator/board.h>
#include <bb3/libs/image/qoi.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/data.h>
#include <bb3/gui/keypad.h>
#include <bb3/gui/remote_input.h>

#include <bb3/gui/document.h>

namespace eez {
namespace gui {

FrontPanelAppContext g_frontPanelAppContext;

// The module types of the module libraries, with their names, for the module type
// dropdowns of the slots.
struct ModuleTypeItem {
    uint16_t moduleType;
    const char *name;
};
static std::vector<ModuleTypeItem> g_moduleTypes;

void initModuleTypes() {
    for (int i = 0; i < getNumModuleLibraries(); i++) {
        const ModuleLibraryInfo *library = getModuleLibrary(i);
        g_moduleTypes.push_back({ library->moduleType, library->name.c_str() });
    }
    // the libraries are in the order of the files in the folder, any order on Linux
    std::sort(g_moduleTypes.begin(), g_moduleTypes.end(), [](const ModuleTypeItem &a, const ModuleTypeItem &b) {
        return strcmp(a.name, b.name) < 0;
    });
}

#if OPTION_FRONT_PANEL_2D

////////////////////////////////////////////////////////////////////////////////
// Pictures drawn by the simulator: 4 bytes for each pixel, R, G, B and A

struct Picture {
    int width = 0;
    int height = 0;
    std::vector<uint32_t> pixels;

    void create(int width_, int height_, uint32_t color) {
        width = width_;
        height = height_;
        pixels.assign((size_t)width * height, color);
    }

    // color is opaque
    void blend(int x, int y, uint32_t color, float opacity) {
        if (x < 0 || x >= width || y < 0 || y >= height || opacity <= 0) {
            return;
        }
        opacity = std::min(opacity, 1.0f);
        uint8_t *dst = (uint8_t *)&pixels[(size_t)y * width + x];
        const uint8_t *src = (const uint8_t *)&color;
        float dstAlpha = dst[3] / 255.0f;
        float alpha = opacity + dstAlpha * (1 - opacity);
        for (int i = 0; i < 3; i++) {
            dst[i] = (uint8_t)roundf((src[i] * opacity + dst[i] * dstAlpha * (1 - opacity)) / alpha);
        }
        dst[3] = (uint8_t)roundf(alpha * 255);
    }

    void fillRect(int x1, int y1, int w, int h, uint32_t color) {
        for (int y = std::max(y1, 0); y < std::min(y1 + h, height); y++) {
            for (int x = std::max(x1, 0); x < std::min(x1 + w, width); x++) {
                pixels[(size_t)y * width + x] = color;
            }
        }
    }

    // getColor(dx, dy, color) sets the color of the pixel and returns its opacity
    template <typename T> void fillCircle(float cx, float cy, float radius, T getColor) {
        for (int y = (int)floorf(cy - radius); y <= (int)ceilf(cy + radius); y++) {
            for (int x = (int)floorf(cx - radius); x <= (int)ceilf(cx + radius); x++) {
                float dx = x + 0.5f - cx;
                float dy = y + 0.5f - cy;
                float coverage = std::min(radius - sqrtf(dx * dx + dy * dy) + 0.5f, 1.0f);
                if (coverage > 0) {
                    uint32_t color = 0;
                    float opacity = getColor(dx, dy, color);
                    blend(x, y, color, coverage * opacity);
                }
            }
        }
    }

    void fillCircle(float cx, float cy, float radius, uint32_t color) {
        fillCircle(cx, cy, radius, [color](float, float, uint32_t &c) {
            c = color;
            return 1.0f;
        });
    }
};

// from 0xRRGGBB, brightness 1 is the color as it is
static uint32_t rgb(uint32_t color, float brightness = 1.0f) {
    auto component = [&](int shift) {
        return (uint32_t)std::min(((color >> shift) & 0xFF) * brightness, 255.0f);
    };
    return 0xFF000000 | (component(0) << 16) | (component(8) << 8) | component(16);
}

// A picture for a Bitmap widget. The widget is drawn again when it gets another
// Image, so there are two of them, in turns.
class PictureForWidget {
public:
    // the picture to draw, then call show
    Picture &next() {
        return m_pictures[1 - m_current];
    }

    void show() {
        m_current = 1 - m_current;
        Picture &picture = m_pictures[m_current];
        m_images[m_current] = { (uint32_t)picture.width, (uint32_t)picture.height, 32, 0, (uint8_t *)picture.pixels.data() };
    }

    Value getValue() {
        return Value(&m_images[m_current], VALUE_TYPE_POINTER);
    }

private:
    Picture m_pictures[2];
    Image m_images[2] = {};
    int m_current = 0;
};

////////////////////////////////////////////////////////////////////////////////
// The slots: the front masks of the modules with their LEDs

// The front panel is drawn in the pixels of the display: 800 for 108 mm
// (src/emscripten/tools/make-front-panel.py makes the pictures).
static const float PIXELS_PER_MM = 800 / 108.0f;

// The masks are in the places of the slots (module/module-slot-change.h).
using modules::NUM_SLOT_PLACES;
using modules::SLOT_PLACES;
static const float PLACE_WIDTH = 17.75f * PIXELS_PER_MM;

// The opening of the front panel (the Bitmap widget of the page front_panel) and
// the left top corner of the masks in it: their edges are behind the front panel
static const int SLOTS_WIDTH = 777;
static const int SLOTS_HEIGHT = 725;
static const int MASKS_LEFT = -6;
static const int MASKS_TOP = -49;

// the colors of the 3D model of the enclosure
static const uint32_t MASK_COLOR = 0xE3E3E3;
static const uint32_t OPENING_COLOR = 0x0E0F16;

static Picture g_slotsWithoutLeds;
static PictureForWidget g_slotsPicture;
static uint16_t g_shownModuleTypes[NUM_SLOTS];
static uint32_t g_shownLeds[NUM_SLOTS];
static const char *g_slotNames[NUM_SLOTS];
static bool g_slotsDrawn;

static int getPlaceLeft(int place) {
    return MASKS_LEFT + (int)roundf(place * PLACE_WIDTH);
}

// width: 1 or 2 places
static void drawPlainMask(Picture &picture, int place, int width) {
    int left = getPlaceLeft(place);
    // the gap between the masks
    picture.fillRect(left + 1, 0, getPlaceLeft(place + width) - left - 2, SLOTS_HEIGHT, rgb(MASK_COLOR));
}

static void drawMask(Picture &picture, int place, int width, const ModuleLibraryInfo *library) {
    std::vector<uint32_t> pixels;
    int w;
    int h;
    if (!qoiDecode(library->mask.data(), library->mask.size(), pixels, w, h)) {
        drawPlainMask(picture, place, width);
        return;
    }
    int left = getPlaceLeft(place);
    int right = std::min(left + w, getPlaceLeft(place + width));
    for (int y = 0; y < h; y++) {
        for (int x = left; x < right; x++) {
            uint32_t pixel = pixels[(size_t)y * w + x - left];
            picture.blend(x, MASKS_TOP + y, pixel | 0xFF000000, (pixel >> 24) / 255.0f);
        }
    }
}

static void drawLed(Picture &picture, int place, const ModuleLibraryInfo::Led &led, int state) {
    float x = getPlaceLeft(place) + led.x * PIXELS_PER_MM;
    float y = MASKS_TOP + led.y * PIXELS_PER_MM;
    float radius = led.size / 2 * PIXELS_PER_MM;
    if (state > 0 && state <= (int)led.colors.size()) {
        uint32_t color = led.colors[state - 1];
        // the light around it
        float glowRadius = radius * 2.4f;
        picture.fillCircle(x, y, glowRadius, [=](float dx, float dy, uint32_t &c) {
            float d = 1 - sqrtf(dx * dx + dy * dy) / glowRadius;
            c = rgb(color);
            return std::max(d, 0.0f);
        });
        picture.fillCircle(x, y, radius, [=](float dx, float dy, uint32_t &c) {
            // brighter in the middle
            float d = std::max(1 - sqrtf(dx * dx + dy * dy) / radius, 0.0f);
            uint32_t mixed = 0;
            for (int shift = 0; shift < 24; shift += 8) {
                float component = (float)((color >> shift) & 0xFF);
                mixed |= (uint32_t)(component + (255 - component) * 0.7f * d) << shift;
            }
            c = rgb(mixed);
            return 1.0f;
        });
    } else {
        picture.fillCircle(x, y, radius, rgb(0x3B3B3B));
        picture.fillCircle(x, y, radius - 1.5f, rgb(led.colors.size() == 1 ? led.colors[0] : 0xC0C0C0, led.colors.size() == 1 ? 0.45f : 0.9f));
    }
}

// the shadow of the frame above and of the edge at the left
static void drawShadow(Picture &picture) {
    static const int TOP = 18;
    static const int LEFT = 5;
    for (int y = 0; y < SLOTS_HEIGHT; y++) {
        for (int x = 0; x < (y < TOP ? SLOTS_WIDTH : LEFT); x++) {
            float shade = std::max(1 - (y + 0.5f) / TOP, 1 - (x + 0.5f) / LEFT);
            picture.blend(x, y, rgb(0), 0.45f * shade);
        }
    }
}

static void drawSlots() {
    Picture &picture = g_slotsWithoutLeds;
    picture.create(SLOTS_WIDTH, SLOTS_HEIGHT, rgb(OPENING_COLOR));

    bool isPlaceUsed[NUM_SLOT_PLACES] = {};
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        g_slotNames[slotIndex] = "";
        uint16_t moduleType = g_shownModuleTypes[slotIndex];
        if (moduleType == MODULE_TYPE_NONE) {
            continue;
        }

        int place = SLOT_PLACES[slotIndex];
        const ModuleLibraryInfo *library = findModuleLibrary(moduleType);
        int width = library ? library->width : 1;
        for (int i = place; i < std::min(place + width, NUM_SLOT_PLACES); i++) {
            isPlaceUsed[i] = true;
        }
        if (library && !library->mask.empty()) {
            drawMask(picture, place, width, library);
        } else {
            drawPlainMask(picture, place, width);
            g_slotNames[slotIndex] = library ? library->name.c_str() : "No firmware";
        }
    }

    // the blank masks
    for (int place = 0; place < NUM_SLOT_PLACES; place++) {
        if (!isPlaceUsed[place]) {
            bool isWide = place % 2 == 0 && !isPlaceUsed[place + 1];
            drawPlainMask(picture, place, isWide ? 2 : 1);
            place += isWide ? 1 : 0;
        }
    }

    drawShadow(picture);
}

static void updateSlotsPicture() {
    bool modulesChanged = !g_slotsDrawn;
    bool ledsChanged = false;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        uint16_t moduleType = modules::getSlotModuleType(slotIndex);
        if (g_shownModuleTypes[slotIndex] != moduleType) {
            g_shownModuleTypes[slotIndex] = moduleType;
            modulesChanged = true;
        }
        uint32_t leds = getModuleLeds(slotIndex);
        if (g_shownLeds[slotIndex] != leds) {
            g_shownLeds[slotIndex] = leds;
            ledsChanged = true;
        }
    }
    if (!modulesChanged && !ledsChanged) {
        return;
    }
    if (modulesChanged) {
        drawSlots();
        g_slotsDrawn = true;
    }

    Picture &picture = g_slotsPicture.next();
    picture = g_slotsWithoutLeds;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        const ModuleLibraryInfo *library = findModuleLibrary(g_shownModuleTypes[slotIndex]);
        if (library) {
            for (size_t i = 0; i < library->leds.size(); i++) {
                drawLed(picture, SLOT_PLACES[slotIndex], library->leds[i], (g_shownLeds[slotIndex] >> (4 * i)) & 0xF);
            }
        }
    }
    g_slotsPicture.show();
}

////////////////////////////////////////////////////////////////////////////////
// A user switch or the knob while it is pressed: it goes in and out in steps.

static const uint32_t PRESS_TIME_MS = 60;
static const uint32_t RELEASE_TIME_MS = 110;
static const int PRESS_STEPS = 6;

struct PressAnimation {
    // 0: out, PRESS_STEPS: all the way in
    int step = 0;

    // true if step is changed
    bool update(bool isPressed) {
        uint32_t now = millis();
        if (step == (isPressed ? PRESS_STEPS : 0)) {
            m_time = now;
            return false;
        }
        uint32_t stepTime = (isPressed ? PRESS_TIME_MS : RELEASE_TIME_MS) / PRESS_STEPS;
        int steps = (int)((now - m_time) / stepTime);
        if (steps == 0) {
            return false;
        }
        m_time = now;
        step = isPressed ? std::min(step + steps, PRESS_STEPS) : std::max(step - steps, 0);
        return true;
    }

    float getDepth() const {
        return (float)step / PRESS_STEPS;
    }

private:
    uint32_t m_time = 0;
};

////////////////////////////////////////////////////////////////////////////////
// The caps of the user switches. The Rectangle widgets above them, which are not
// seen, take the touch.

static const int NUM_USER_SWITCHES = 4;
// the holes in the front panel, window coordinates
static const int SWITCH_LEFT = 62;
static const int SWITCH_TOPS[NUM_USER_SWITCHES] = { 121, 255, 388, 521 };
static const int SWITCH_SIZE = 89;
// the Bitmap widget of the page front_panel
static const int SWITCHES_LEFT = 52;
static const int SWITCHES_TOP = 111;
static const int SWITCHES_WIDTH = 114;
static const int SWITCHES_HEIGHT = 514;
static const uint32_t SWITCH_COLOR = 0xDFE1E4;

static PictureForWidget g_switchesPicture;
static PressAnimation g_switchAnimations[NUM_USER_SWITCHES];
static bool g_switchesDrawn;
// touched with the mouse, -1 if none
static int g_touchedSwitch = -1;
static bool g_wasSwitchMousePressed;

static void drawSwitch(Picture &picture, int left, int top, float depth) {
    // the shadow at the right and below, shorter as the cap goes in
    int shadow = (int)roundf(8 * (1 - depth));
    for (int i = shadow; i > 0; i--) {
        for (int k = i; k < SWITCH_SIZE + i; k++) {
            float opacity = 0.5f * (1 - (float)(i - 1) / shadow);
            picture.blend(left + SWITCH_SIZE - 1 + i, top + k, rgb(0), opacity);
            if (k < SWITCH_SIZE - 1 + i) {
                picture.blend(left + k, top + SWITCH_SIZE - 1 + i, rgb(0), opacity);
            }
        }
    }

    // the hole and the cap in it: a pressed one is farther away and gets less light
    picture.fillRect(left, top, SWITCH_SIZE, SWITCH_SIZE, rgb(OPENING_COLOR));
    int gap = 1 + (int)roundf(2 * depth);
    int size = SWITCH_SIZE - 2 * gap;
    float brightness = 1 - 0.25f * depth;
    int edge = 2;
    // the edge of the hole throws a shadow on the cap that is in it
    float innerShadow = 9 * depth;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float light = brightness;
            if (x < edge || y < edge) {
                light *= 1.12f;
            } else if (x >= size - edge || y >= size - edge) {
                light *= 0.8f;
            }
            float distance = (float)std::min(x, y);
            if (distance < innerShadow) {
                light *= 1 - 0.45f * depth * (1 - distance / innerShadow);
            }
            picture.blend(left + gap + x, top + gap + y, rgb(SWITCH_COLOR, light), 1);
        }
    }
}

static void updateSwitches(bool isPageActive) {
    using namespace eez::platform::simulator;

    int over = -1;
    if (isPageActive && g_mouseX >= SWITCH_LEFT && g_mouseX < SWITCH_LEFT + SWITCH_SIZE) {
        for (int i = 0; i < NUM_USER_SWITCHES; i++) {
            if (g_mouseY >= SWITCH_TOPS[i] && g_mouseY < SWITCH_TOPS[i] + SWITCH_SIZE) {
                over = i;
            }
        }
    }
    if (!g_mouseButton1IsPressed) {
        g_touchedSwitch = -1;
    } else if (!g_wasSwitchMousePressed) {
        g_touchedSwitch = over;
    }
    g_wasSwitchMousePressed = g_mouseButton1IsPressed;

    bool changed = !g_switchesDrawn;
    for (int i = 0; i < NUM_USER_SWITCHES; i++) {
        // also pressed over SCPI
        bool isPressed = g_touchedSwitch == i || remote_input::isUserSwitchPressed(i);
        changed |= g_switchAnimations[i].update(isPressed);
    }
    if (!changed) {
        return;
    }
    g_switchesDrawn = true;

    Picture &picture = g_switchesPicture.next();
    picture.create(SWITCHES_WIDTH, SWITCHES_HEIGHT, 0);
    for (int i = 0; i < NUM_USER_SWITCHES; i++) {
        drawSwitch(picture, SWITCH_LEFT - SWITCHES_LEFT, SWITCH_TOPS[i] - SWITCHES_TOP, g_switchAnimations[i].getDepth());
    }
    g_switchesPicture.show();
}

////////////////////////////////////////////////////////////////////////////////
// The knob of the encoder. It is turned by dragging it around its center or with
// the mouse wheel over it. It is pressed only by a click, when the mouse button is
// released: before that it isn't known if the user will turn it.

// the Bitmap widget of the page front_panel
static const int KNOB_CENTER_X = 605;
static const int KNOB_CENTER_Y = 756;
static const int KNOB_PICTURE_SIZE = 200;
static const float KNOB_RADIUS = 85;

static const uint32_t KNOB_COLOR = 0x8A8D8F;

static const float DEGREES_PER_DETENT = 15;
// no angle so close to the center
static const float KNOB_DEAD_RADIUS = 12;
// a longer move is a drag and not a click
static const int KNOB_DRAG_DISTANCE = 4;

static PictureForWidget g_knobPicture;
static bool g_knobDrawn;
static PressAnimation g_knobAnimation;
static int g_shownKnobPosition;

static bool g_wasMousePressed;
static bool g_isKnobGrabbed;
// the mouse moved while the knob is grabbed: it is not a click
static bool g_isKnobDragged;
static int g_knobGrabX;
static int g_knobGrabY;
// a click is shown: the knob goes all the way in before it goes out
static bool g_isKnobClickShown;
static uint32_t g_knobClickedAt;
static bool g_hasLastKnobAngle;
static float g_lastKnobAngle;
// turned since the last detent, degrees
static float g_knobAngle;

static float toRadians(float degrees) {
    return degrees * 3.14159265f / 180;
}

static void updateKnobPicture() {
    int position = platform::encoder::getPosition();
    if (g_isKnobClickShown && millis() - g_knobClickedAt >= 2 * PRESS_TIME_MS) {
        g_isKnobClickShown = false;
    }
    bool pressChanged = g_knobAnimation.update(g_isKnobClickShown);
    if (g_knobDrawn && g_shownKnobPosition == position && !pressChanged) {
        return;
    }
    g_knobDrawn = true;
    g_shownKnobPosition = position;

    // clockwise from the top
    float angle = toRadians((position % 24) * DEGREES_PER_DETENT);
    float sinAngle = sinf(angle);
    float cosAngle = cosf(angle);

    Picture &picture = g_knobPicture.next();
    picture.create(KNOB_PICTURE_SIZE, KNOB_PICTURE_SIZE, 0);
    float center = KNOB_PICTURE_SIZE / 2.0f;

    // pressed it is farther away: smaller, darker and with less shadow
    float depth = g_knobAnimation.getDepth();
    float radius = KNOB_RADIUS - 4 * depth;
    float brightness = 1 - 0.15f * depth;

    // the shadow
    float shadowRadius = radius + 9 - 4 * depth;
    picture.fillCircle(center, center + 2, shadowRadius, [=](float dx, float dy, uint32_t &color) {
        color = rgb(0);
        return std::min((shadowRadius - sqrtf(dx * dx + dy * dy)) / 14, 1.0f) * 0.6f;
    });
    // the side, the light comes from the left top
    picture.fillCircle(center, center, radius, [=](float dx, float dy, uint32_t &color) {
        float a = atan2f(dy, dx);
        color = rgb(KNOB_COLOR, brightness * (0.72f + 0.22f * cosf(a + toRadians(125))));
        return 1.0f;
    });
    // the front with its rounded edge
    picture.fillCircle(center, center, radius - 5, [=](float dx, float dy, uint32_t &color) {
        float a = atan2f(dy, dx);
        color = rgb(KNOB_COLOR, brightness * (1.0f + 0.25f * cosf(a + toRadians(125))));
        return 1.0f;
    });
    picture.fillCircle(center, center, radius - 8, [=](float dx, float dy, uint32_t &color) {
        color = rgb(KNOB_COLOR, brightness * (1.0f - 0.12f * (dx + dy) / (2 * radius)));
        return 1.0f;
    });
    // the pointer
    for (float distance = radius - 43; distance <= radius - 17; distance += 0.5f) {
        picture.fillCircle(center + sinAngle * distance, center - cosAngle * distance, 3.5f, rgb(0xFFFFFF));
    }
    g_knobPicture.show();
}

static void updateKnobInput(bool isPageActive) {
    using namespace eez::platform::simulator;

    float dx = (float)(g_mouseX - KNOB_CENTER_X);
    float dy = (float)(g_mouseY - KNOB_CENTER_Y);
    float distance = sqrtf(dx * dx + dy * dy);
    bool isOver = isPageActive && distance <= KNOB_RADIUS;
    bool isPressed = g_mouseButton1IsPressed;

    platform::encoder::setMouseOverKnob(isOver || g_isKnobGrabbed);

    if (isPressed && !g_wasMousePressed && isOver) {
        g_isKnobGrabbed = true;
        g_isKnobDragged = false;
        g_knobGrabX = g_mouseX;
        g_knobGrabY = g_mouseY;
        g_hasLastKnobAngle = false;
        g_knobAngle = 0;
    }
    g_wasMousePressed = isPressed;

    if (!g_isKnobGrabbed) {
        return;
    }

    if (!isPageActive) {
        g_isKnobGrabbed = false;
        return;
    }

    if (abs(g_mouseX - g_knobGrabX) >= KNOB_DRAG_DISTANCE || abs(g_mouseY - g_knobGrabY) >= KNOB_DRAG_DISTANCE) {
        g_isKnobDragged = true;
    }

    if (distance >= KNOB_DEAD_RADIUS) {
        float angle = atan2f(dy, dx) * 180 / 3.14159265f;
        if (g_hasLastKnobAngle) {
            float change = angle - g_lastKnobAngle;
            g_knobAngle += change > 180 ? change - 360 : change < -180 ? change + 360 : change;
        }
        g_hasLastKnobAngle = true;
        g_lastKnobAngle = angle;

        int counter = (int)(g_knobAngle / DEGREES_PER_DETENT);
        if (counter != 0) {
            // close to the center a short move is enough for a detent
            g_isKnobDragged = true;
            g_knobAngle -= counter * DEGREES_PER_DETENT;
            platform::encoder::turnKnob(counter);
        }
    } else {
        g_hasLastKnobAngle = false;
    }

    if (!isPressed) {
        if (!g_isKnobDragged) {
            platform::encoder::write(0, true);
            g_isKnobClickShown = true;
            g_knobClickedAt = millis();
        }
        g_isKnobGrabbed = false;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The load panel: the load on the terminals of a slot (load.h) with its parameters.
// It is over the modules, beside the display, so BB3+ can be used while it is open.

using simulator::LoadParam;
using simulator::LoadTypeInfo;
using simulator::LoadValue;
using simulator::MAX_LOAD_PARAMS;
using simulator::NUM_LOAD_TYPES;
using simulator::getLoadTypeInfo;
namespace board = simulator::board;

// what the load has now is read so often
static const uint32_t LOAD_REFRESH_PERIOD_MS = 200;

// -1: the panel is closed
static int g_loadSlot = -1;
static board::LoadState g_loadState;
static uint32_t g_loadStateTime;
// the parameters that are used, indexes in LoadTypeInfo::params
static int g_shownLoadParams[MAX_LOAD_PARAMS];
static int g_numShownLoadParams;
// on the numeric keypad
static int g_editedLoadSlot;
static int g_editedLoadType;
static int g_editedLoadParam;

static void updateLoadState() {
    board::getLoadState(g_loadSlot, g_loadState);
    g_loadStateTime = millis();
    g_numShownLoadParams = 0;
    for (int i = 0; i < g_loadState.numParams; i++) {
        if (g_loadState.isParamUsed[i]) {
            g_shownLoadParams[g_numShownLoadParams++] = i;
        }
    }
}

static void updateLoadPanel() {
    if (g_loadSlot == -1) {
        return;
    }
    if (!board::hasPowerOutput(g_loadSlot)) {
        // the module is taken out
        g_loadSlot = -1;
    } else if (millis() - g_loadStateTime >= LOAD_REFRESH_PERIOD_MS) {
        updateLoadState();
    }
}

static void slotLoadButton(int slotIndex) {
    g_loadSlot = g_loadSlot == slotIndex ? -1 : slotIndex;
    if (g_loadSlot != -1) {
        updateLoadState();
    }
}

static Value makeLoadText(const char *text) {
    return Value::makeStringRef(text, (int)strlen(text), 0x71c3e8a4);
}

static Value makeLoadNumber(double value, int decimals, const char *unit) {
    if (fabs(value) < 0.5 * pow(10, -decimals)) {
        // without the minus of -0.0
        value = 0;
    }
    char text[64];
    snprintf(text, sizeof(text), "%.*f %s", decimals, value, unit);
    return makeLoadText(text);
}

// the parameter in the row of the list, nullptr if there is none
static const LoadParam *getShownLoadParam(const WidgetCursor &widgetCursor, int &index) {
    int row = widgetCursor.cursor;
    if (g_loadSlot == -1 || row < 0 || row >= g_numShownLoadParams) {
        return nullptr;
    }
    index = g_shownLoadParams[row];
    return &getLoadTypeInfo(g_loadState.type).params[index];
}

static void setEditedLoadParam(float value) {
    const LoadParam &param = getLoadTypeInfo(g_editedLoadType).params[g_editedLoadParam];
    float baseValue = std::min(std::max((float)(value * param.factor), param.min), param.max);
    board::setLoadParam(g_editedLoadSlot, g_editedLoadType, g_editedLoadParam, baseValue);
    g_frontPanelAppContext.popPage();
    if (g_loadSlot != -1) {
        updateLoadState();
    }
}

static void editLoadParam(const WidgetCursor &widgetCursor) {
    int index;
    const LoadParam *param = getShownLoadParam(widgetCursor, index);
    if (!param || param->options) {
        return;
    }
    g_editedLoadSlot = g_loadSlot;
    g_editedLoadType = g_loadState.type;
    g_editedLoadParam = index;

    char label[64];
    if (*param->unit) {
        snprintf(label, sizeof(label), "%s (%s)", param->name, param->unit);
    } else {
        snprintf(label, sizeof(label), "%s", param->name);
    }

    NumericKeypadOptions options;
    options.pageId = PAGE_ID_FRONT_PANEL_NUMERIC_KEYPAD;
    options.min = (float)(param->min / param->factor);
    options.max = (float)(param->max / param->factor);
    options.def = (float)(param->def / param->factor);
    options.enableMaxButton();
    options.enableMinButton();
    options.enableDefButton();
    options.flags.signButtonEnabled = options.min < 0;
    options.flags.dotButtonEnabled = true;

    float value = (float)std::min(g_loadState.params[index] / param->factor, (double)options.max);
    startNumericKeypad(&g_frontPanelAppContext, label, Value(value, UNIT_NONE), options, setEditedLoadParam, nullptr, nullptr);
}

#endif // OPTION_FRONT_PANEL_2D

////////////////////////////////////////////////////////////////////////////////

FrontPanelAppContext::FrontPanelAppContext() {
    app_context_id = APP_CONTEXT_ID_SIMULATOR_FRONT_PANEL;
}

void FrontPanelAppContext::stateManagment() {
    AppContext::stateManagment();
    if (!isPageOnStack(PAGE_ID_FRONT_PANEL)) {
        showPage(PAGE_ID_FRONT_PANEL);
    }

#if OPTION_FRONT_PANEL_2D
    updateSlotsPicture();
    updateKnobInput(getActivePageId() == PAGE_ID_FRONT_PANEL);
    updateKnobPicture();
    updateSwitches(getActivePageId() == PAGE_ID_FRONT_PANEL);
    updateLoadPanel();
#endif
}

int FrontPanelAppContext::getMainPageId() {
    return PAGE_ID_FRONT_PANEL;
}

int FrontPanelAppContext::getLongTouchActionHook(const WidgetCursor &widgetCursor) {
    // a user switch: action_select_user_switch_action selects the action of
    // the touched one
    auto action = getWidgetAction(widgetCursor);
    if (
        action == ACTION_ID_USER_SWITCH1_CLICKED ||
        action == ACTION_ID_USER_SWITCH2_CLICKED ||
        action == ACTION_ID_USER_SWITCH3_CLICKED ||
        action == ACTION_ID_USER_SWITCH4_CLICKED
    ) {
        return ACTION_ID_SELECT_USER_SWITCH_ACTION;
    }
    return AppContext::getLongTouchActionHook(widgetCursor);
}

////////////////////////////////////////////////////////////////////////////////

void data_main_app_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(&gui::g_deviceAppContext);
    }
}

void data_front_panel_slots(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET_BITMAP_IMAGE) {
        value = g_slotsPicture.getValue();
    }
#endif
}

void data_front_panel_switches(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET_BITMAP_IMAGE) {
        value = g_switchesPicture.getValue();
    }
#endif
}

void data_front_panel_knob(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET_BITMAP_IMAGE) {
        value = g_knobPicture.getValue();
    }
#endif
}

// the name on a plain mask
static void slotName(int slotIndex, DataOperationEnum operation, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        value = Value(g_slotNames[slotIndex]);
    }
#endif
}

void data_front_panel_slot1_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotName(0, operation, value);
}

void data_front_panel_slot2_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotName(1, operation, value);
}

void data_front_panel_slot3_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotName(2, operation, value);
}

void data_front_panel_slot4_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotName(3, operation, value);
}

void data_front_panel_slot5_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotName(4, operation, value);
}

////////////////////////////////////////////////////////////////////////////////
// The dropdown of a slot on the front panel: None and the module types that fit in
// the slot, or only what covers the slot

static std::vector<ModuleTypeItem> getSlotModuleTypes(int slotIndex) {
    std::vector<ModuleTypeItem> items;
    items.push_back({ MODULE_TYPE_NONE, "None" });
    if (modules::getCoveringSlot(slotIndex) == -1) {
        for (const ModuleTypeItem &item : g_moduleTypes) {
            if (modules::fitsInSlot(slotIndex, item.moduleType)) {
                items.push_back(item);
            }
        }
    }
    return items;
}

// the index of the module type in the options
static void slotModuleType(int slotIndex, DataOperationEnum operation, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        uint16_t moduleType = modules::getSlotModuleType(slotIndex);
        auto items = getSlotModuleTypes(slotIndex);
        value = -1;
        for (int i = 0; i < (int)items.size(); i++) {
            if (items[i].moduleType == moduleType) {
                value = i;
            }
        }
    } else if (operation == DATA_OPERATION_SET) {
        int index = value.getInt();
        auto items = getSlotModuleTypes(slotIndex);
        if (index >= 0 && index < (int)items.size()) {
            modules::changeSlotModule(slotIndex, items[index].moduleType);
        }
    }
}

static void slotModuleTypes(int slotIndex, DataOperationEnum operation, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        // made again only when they change, in the GUI thread
        static Value g_options[NUM_SLOTS];
        static int g_coveringSlots[NUM_SLOTS];
        int coveringSlot = modules::getCoveringSlot(slotIndex);
        if (!g_options[slotIndex].isArray() || g_coveringSlots[slotIndex] != coveringSlot) {
            g_coveringSlots[slotIndex] = coveringSlot;
            if (coveringSlot != -1) {
                char text[64];
                snprintf(text, sizeof(text), "Covered by slot %d", coveringSlot + 1);
                g_options[slotIndex] = makeOptions(1, [&](int) { return Value::makeStringRef(text, (int)strlen(text), 0x5d1f03b7); });
            } else {
                auto items = getSlotModuleTypes(slotIndex);
                g_options[slotIndex] = makeOptions((int)items.size(), [&](int i) { return Value(items[i].name); });
            }
        }
        value = g_options[slotIndex];
    }
}

void data_front_panel_slot1_module_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleType(0, operation, value);
}

void data_front_panel_slot2_module_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleType(1, operation, value);
}

void data_front_panel_slot3_module_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleType(2, operation, value);
}

void data_front_panel_slot4_module_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleType(3, operation, value);
}

void data_front_panel_slot5_module_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleType(4, operation, value);
}

void data_front_panel_slot1_module_types(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleTypes(0, operation, value);
}

void data_front_panel_slot2_module_types(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleTypes(1, operation, value);
}

void data_front_panel_slot3_module_types(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleTypes(2, operation, value);
}

void data_front_panel_slot4_module_types(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleTypes(3, operation, value);
}

void data_front_panel_slot5_module_types(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    slotModuleTypes(4, operation, value);
}

////////////////////////////////////////////////////////////////////////////////
// The load panel

void data_front_panel_slot1_has_load(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        value = board::hasPowerOutput(0);
    }
#endif
}

void data_front_panel_slot2_has_load(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        value = board::hasPowerOutput(1);
    }
#endif
}

void data_front_panel_slot3_has_load(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        value = board::hasPowerOutput(2);
    }
#endif
}

void data_front_panel_slot4_has_load(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        value = board::hasPowerOutput(3);
    }
#endif
}

void data_front_panel_slot5_has_load(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        value = board::hasPowerOutput(4);
    }
#endif
}

void data_front_panel_load_is_at_right(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        value = g_loadSlot == 0 || g_loadSlot == 1;
    }
#endif
}

void data_front_panel_load_is_at_left(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        value = g_loadSlot >= 2;
    }
#endif
}

void data_front_panel_load_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        char text[32];
        snprintf(text, sizeof(text), "Load of slot %d", g_loadSlot + 1);
        value = makeLoadText(text);
    }
#endif
}

void data_front_panel_load_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        value = g_loadState.type;
    } else if (operation == DATA_OPERATION_SET) {
        if (g_loadSlot != -1 && value.getInt() >= 0 && value.getInt() < NUM_LOAD_TYPES) {
            board::setLoadType(g_loadSlot, value.getInt());
            updateLoadState();
        }
    }
#endif
}

void data_front_panel_load_types(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        static Value g_options;
        if (!g_options.isArray()) {
            g_options = makeOptions(NUM_LOAD_TYPES, [](int i) { return Value(getLoadTypeInfo(i).name); });
        }
        value = g_options;
    }
#endif
}

void data_front_panel_load_is_connected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        value = g_loadState.isConnected;
    } else if (operation == DATA_OPERATION_SET) {
        if (g_loadSlot != -1) {
            board::setLoadConnected(g_loadSlot, value.toBool());
            updateLoadState();
        }
    }
#endif
}

void data_front_panel_load_params(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_COUNT || operation == DATA_OPERATION_GET) {
        value = g_numShownLoadParams;
    }
#endif
}

void data_front_panel_load_param_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        int index;
        const LoadParam *param = getShownLoadParam(widgetCursor, index);
        value = param ? param->name : "";
    }
#endif
}

void data_front_panel_load_param_is_option(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        int index;
        const LoadParam *param = getShownLoadParam(widgetCursor, index);
        value = param && param->options ? 1 : 0;
    }
#endif
}

void data_front_panel_load_param_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        int index;
        const LoadParam *param = getShownLoadParam(widgetCursor, index);
        if (param && isinf(g_loadState.params[index])) {
            value = "Open circuit";
        } else if (param) {
            // the digits of a float, without an exponent
            double number = g_loadState.params[index] / param->factor;
            int decimals = 0;
            char text[64];
            do {
                snprintf(text, sizeof(text), "%.*f", decimals, number);
            } while (fabs(atof(text) - number) > 1e-6 * fabs(number) && ++decimals <= 9);
            value = makeLoadNumber(number, decimals, param->unit);
        }
    }
#endif
}

void data_front_panel_load_param_option(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    int index;
    const LoadParam *param = getShownLoadParam(widgetCursor, index);
    if (param && param->options) {
        if (operation == DATA_OPERATION_GET) {
            value = (int)g_loadState.params[index];
        } else if (operation == DATA_OPERATION_SET) {
            board::setLoadParam(g_loadSlot, g_loadState.type, index, (float)value.getInt());
            updateLoadState();
        }
    }
#endif
}

void data_front_panel_load_param_options(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        int index;
        const LoadParam *param = getShownLoadParam(widgetCursor, index);
        if (param && param->options) {
            static Value g_options[NUM_LOAD_TYPES][MAX_LOAD_PARAMS];
            Value &options = g_options[g_loadState.type][index];
            if (!options.isArray()) {
                options = makeOptions((int)param->max + 1, [param](int i) { return Value(param->optionNames[i]); });
            }
            value = options;
        }
    }
#endif
}

void data_front_panel_load_voltage(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        value = makeLoadNumber(g_loadState.voltage, 3, "V");
    }
#endif
}

void data_front_panel_load_current(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        value = fabsf(g_loadState.current) < 0.1f ? makeLoadNumber(g_loadState.current * 1000, 3, "mA") : makeLoadNumber(g_loadState.current, 4, "A");
    }
#endif
}

void data_front_panel_load_power(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        value = makeLoadNumber(g_loadState.voltage * g_loadState.current, 3, "W");
    }
#endif
}

void data_front_panel_load_values(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_COUNT || operation == DATA_OPERATION_GET) {
        value = g_loadState.numValues;
    }
#endif
}

void data_front_panel_load_value_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        int i = widgetCursor.cursor;
        value = i >= 0 && i < g_loadState.numValues ? g_loadState.values[i].name : "";
    }
#endif
}

void data_front_panel_load_value_text(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
#if OPTION_FRONT_PANEL_2D
    if (operation == DATA_OPERATION_GET) {
        int i = widgetCursor.cursor;
        if (i >= 0 && i < g_loadState.numValues) {
            const LoadValue &loadValue = g_loadState.values[i];
            value = loadValue.text ? Value(loadValue.text) : makeLoadNumber(loadValue.value, loadValue.decimals, loadValue.unit);
        }
    }
#endif
}

void action_front_panel_slot1_load() {
#if OPTION_FRONT_PANEL_2D
    slotLoadButton(0);
#endif
}

void action_front_panel_slot2_load() {
#if OPTION_FRONT_PANEL_2D
    slotLoadButton(1);
#endif
}

void action_front_panel_slot3_load() {
#if OPTION_FRONT_PANEL_2D
    slotLoadButton(2);
#endif
}

void action_front_panel_slot4_load() {
#if OPTION_FRONT_PANEL_2D
    slotLoadButton(3);
#endif
}

void action_front_panel_slot5_load() {
#if OPTION_FRONT_PANEL_2D
    slotLoadButton(4);
#endif
}

void action_front_panel_load_edit_param() {
#if OPTION_FRONT_PANEL_2D
    editLoadParam(getFoundWidgetAtDown());
#endif
}

void action_front_panel_load_reset() {
#if OPTION_FRONT_PANEL_2D
    if (g_loadSlot != -1) {
        board::resetLoad(g_loadSlot);
        updateLoadState();
    }
#endif
}

void action_front_panel_load_close() {
#if OPTION_FRONT_PANEL_2D
    g_loadSlot = -1;
#endif
}

} // namespace gui
} // namespace eez

#endif
