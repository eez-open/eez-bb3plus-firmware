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

#include <math.h>
#include <stdio.h>

#include <eez/gui/gui.h>

#include <bb3/firmware.h>

#include <bb3/gui/app_context.h>

#include <bb3/gui/document.h>

// The test pages opened from the display settings page: the touch page
// (PAGE_ID_TEST_TOUCH) and the drawing benchmark (PAGE_ID_TEST_DRAWING). Their
// canvases are redrawn on every refresh.

namespace eez {
namespace gui {

////////////////////////////////////////////////////////////////////////////////
// Touch test

// draws nothing: on BB3 it was a drawing test of the STM32 GPU (NemaGFX), which
// BB3+ doesn't have
static void drawTouchTest(const WidgetCursor &widgetCursor) {
    (void)widgetCursor;
    return;
}

void data_test_touch_canvas(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((void *)drawTouchTest, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_GET_CANVAS_REFRESH_STATE) {
        static int refresh;
        value = refresh++;
    }
}

////////////////////////////////////////////////////////////////////////////////
// Drawing benchmark

// draws a grid of rounded rectangles with different radii and line widths,
// and the frames per second
static void drawRoundedRectsBenchmark(const WidgetCursor &widgetCursor) {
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

    auto savedClipRect = display::intersectClipRect(widgetCursor.x, widgetCursor.y, widgetCursor.w, widgetCursor.h);
    auto savedOpacity = display::getOpacity();

    // rectangle relative to the widget
    auto addRect = [&](float x, float y, float w, float h, uint8_t r, uint8_t g, uint8_t b, uint8_t a, int radius, int lineWidth = 0, uint8_t lr = 0, uint8_t lg = 0, uint8_t lb = 0) {
        int x1 = widgetCursor.x + (int)roundf(x);
        int y1 = widgetCursor.y + (int)roundf(y);
        int x2 = widgetCursor.x + (int)roundf(x + w) - 1;
        int y2 = widgetCursor.y + (int)roundf(y + h) - 1;
        display::setOpacity(a);
        display::setBackColor(r, g, b);
        display::setColor(lr, lg, lb);
        display::fillRoundedRect(x1, y1, x2, y2, lineWidth, radius, lineWidth > 0, true);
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
                        addRect(cursorX + col * scale, y + row * scale, scale - 1.0f, scale - 1.0f, r, g, b, a, 1);
                    }
                }
            }
            cursorX += scale * 4.0f;
        }
    };

    addRect(0.0f, 0.0f, sceneWidth, sceneHeight, 10, 14, 20, 255, 0);

    // columns: radii, rows: line widths
    static const int s_radii[] = { 0, 6, 12, 24, 48 };
    static const int s_lineWidths[] = { 0, 1, 2, 4, 8 };
    const int COLS = 5;
    const int ROWS = 5;
    float topOffset = 48.0f;
    float cellW = sceneWidth / COLS;
    float cellH = (sceneHeight - topOffset) / ROWS;
    float pad = 6.0f;

    for (int row = 0; row < ROWS; row++) {
        for (int col = 0; col < COLS; col++) {
            float x = col * cellW + pad;
            float y = topOffset + row * cellH + pad;
            float w = cellW - pad * 2.0f;
            float h = cellH - pad * 2.0f;
            int radius = s_radii[col];
            int lineWidth = s_lineWidths[row];

            float hue = fmodf(time * 0.25f + (float)(row * COLS + col) * (1.0f / 25.0f), 1.0f);
            float hue6 = hue * 6.0f;
            int hi = (int)hue6;
            float f = hue6 - (float)hi;
            float q = 1.0f - f;
            float tr, tg, tb;
            switch (hi % 6) {
                case 0:  tr = 1.0f; tg = f;    tb = 0.0f; break;
                case 1:  tr = q;    tg = 1.0f; tb = 0.0f; break;
                case 2:  tr = 0.0f; tg = 1.0f; tb = f;    break;
                case 3:  tr = 0.0f; tg = q;    tb = 1.0f; break;
                case 4:  tr = f;    tg = 0.0f; tb = 1.0f; break;
                default: tr = 1.0f; tg = 0.0f; tb = q;    break;
            }
            uint8_t cr = (uint8_t)(tr * 180.0f + 40.0f);
            uint8_t cg = (uint8_t)(tg * 180.0f + 40.0f);
            uint8_t cb = (uint8_t)(tb * 180.0f + 40.0f);

            if (lineWidth > 0) {
                addRect(x, y, w, h, cr / 3, cg / 3, cb / 3, 255, radius, lineWidth, cr, cg, cb);
            } else {
                addRect(x, y, w, h, cr, cg, cb, 220, radius);
            }
        }
    }

    float cardX = (sceneWidth - 124.0f) / 2.0f;
    float cardY = 4.0f;
    addRect(cardX, cardY, 124.0f, 38.0f, 12, 18, 28, 220, 10);
    char fpsText[16];
    snprintf(fpsText, sizeof(fpsText), "FPS %lu", (unsigned long)fpsValue);
    drawBitmapText(fpsText, cardX + 10.0f, cardY + 7.0f, 5.0f, 230, 245, 255, 255);

    display::setOpacity(savedOpacity);
    display::restoreClipRect(savedClipRect);
}

void data_test_drawing_canvas(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((void *)drawRoundedRectsBenchmark, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_GET_CANVAS_REFRESH_STATE) {
        static int refresh;
        value = refresh++;
    }
}

} // namespace gui
} // namespace eez
