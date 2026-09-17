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
// (PAGE_ID_TEST_TOUCH) and the AGG drawing benchmark (PAGE_ID_TEST_AGG). Their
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
// AGG benchmark

// the benchmark: a grid of round rectangles with different radii and stroke
// widths, otherwise an animated scene
#define TEST_ROUND_RECTS

// draws the benchmark and the frames per second
static void drawAggBenchmark(const WidgetCursor &widgetCursor) {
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
        value = Value((void *)drawAggBenchmark, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_GET_CANVAS_REFRESH_STATE) {
        static int refresh;
        value = refresh++;
    }
}

} // namespace gui
} // namespace eez
