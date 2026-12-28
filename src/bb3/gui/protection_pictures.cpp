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

// The pictures of the protections (canvas), exported to the modules: how the
// measured value, the trip level and the trip delay turn the output off. The
// measured value is drawn in the color of the style of the Canvas widget, so a
// module shows it in its color of the quantity.

#include <eez/conf-internal.h>

#include <initializer_list>

#include <eez/gui/gui.h>
#include <eez/gui/draw.h>

#include <bb3/gui/document.h>

namespace eez {
namespace gui {

namespace {

// The y coordinates are from the top of the picture, the coordinates are the
// edges between two pixels.
const int PICTURE_WIDTH = 342;
const int PICTURE_HEIGHT = 240;

const int PLOT_LEFT = 20;
const int PLOT_RIGHT = PICTURE_WIDTH - PLOT_LEFT;
const int PLOT_TOP = 16;
const int PLOT_BOTTOM = 188;

const int TRIP_LEVEL_Y = 72;
const int SET_VALUE_Y = 112;

// the value gets to the trip level, the protection trips
const int DELAY_START_X = 128;
const int TRIP_X = 238;

// the bar with the state of the output
const int OUTPUT_TOP = 202;
const int OUTPUT_BOTTOM = 226;
const int OUTPUT_GAP = 2;
const int OUTPUT_RADIUS = 4;

const int LABEL_HEIGHT = 24;
const int LABEL_GAP = 2;
const int LABEL_LEFT = PLOT_LEFT + 8;

const float VALUE_WIDTH = 4;
const int LINE_WIDTH = 2;
const int DASH_ON = 8;
const int DASH_PERIOD = 14;
const int TRIP_RADIUS = 6;
const uint8_t DELAY_OPACITY = 48;

const uint16_t AXIS_COLOR = COLOR_ID_LINE_STRONG;
const uint16_t TRIP_COLOR = COLOR_ID_ERROR;
const uint16_t DELAY_COLOR = COLOR_ID_FOCUS;
const uint16_t SET_VALUE_COLOR = COLOR_ID_FG_MUTED;

struct Point {
    float x;
    float y;
};

// a line to the point, or a curve with the control points c1 and c2
struct Segment {
    Point c1;
    Point c2;
    Point to;
    bool isCurve;
};

Segment line(float x, float y) {
    return { {}, {}, { x, y }, false };
}

Segment curve(Point c1, Point c2, Point to) {
    return { c1, c2, to, true };
}

enum Align { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };

class Picture {
public:
    Picture(const WidgetCursor &widgetCursor)
        : left(widgetCursor.x + (widgetCursor.w - PICTURE_WIDTH) / 2)
        , top(widgetCursor.y + (widgetCursor.h - PICTURE_HEIGHT) / 2)
        , style(getStyle(widgetCursor.widget->style)) {
        drawRectangle(widgetCursor.x, widgetCursor.y, widgetCursor.w, widgetCursor.h, style);
    }

    // The channel holds the current at I SET (CC), the trip level is just below it.
    void drawOcp() {
        const float limitY = TRIP_LEVEL_Y - VALUE_WIDTH / 2;
        drawBackground(true);
        drawValue({ PLOT_LEFT, 156 }, {
            curve({ 66, 152 }, { 80, limitY }, { DELAY_START_X, limitY }),
            line(TRIP_X, limitY)
        });
        drawTrip(limitY);
        drawLabel("I MON", 66, 148, ALIGN_LEFT, style->color);
    }

    void drawOvp() {
        drawBackground(true);
        drawSetValue();
        drawValue({ PLOT_LEFT, SET_VALUE_Y }, {
            line(96, SET_VALUE_Y),
            curve({ 114, SET_VALUE_Y }, { 118, 88 }, { DELAY_START_X, TRIP_LEVEL_Y }),
            curve({ 146, 43 }, { 196, 44 }, { TRIP_X, 52 })
        });
        drawTrip(52);
        drawLabel("U MON", LABEL_LEFT, SET_VALUE_Y + LABEL_GAP, ALIGN_LEFT, style->color);
    }

    // no delay, the output is shorted
    void drawHwOvp() {
        drawBackground(false);
        drawSetValue();
        drawValue({ PLOT_LEFT, SET_VALUE_Y }, {
            line(190, SET_VALUE_Y),
            curve({ 214, SET_VALUE_Y }, { 224, 96 }, { TRIP_X, TRIP_LEVEL_Y })
        });
        drawTrip(TRIP_LEVEL_Y);
        drawLabel("U MON", LABEL_LEFT, SET_VALUE_Y + LABEL_GAP, ALIGN_LEFT, style->color);
    }

    void drawOpp() {
        drawBackground(true);
        drawValue({ PLOT_LEFT, 156 }, {
            curve({ 60, 152 }, { 96, 105 }, { DELAY_START_X, TRIP_LEVEL_Y }),
            curve({ 152, 47 }, { 172, 38 }, { 192, 44 }),
            curve({ 210, 49 }, { 220, 57 }, { TRIP_X, 56 })
        });
        drawTrip(56);
        drawLabel("P MON", 58, 154, ALIGN_LEFT, style->color);
    }

    // the module cools down after the trip
    void drawOtp() {
        drawBackground(true);
        drawValue({ PLOT_LEFT, 156 }, {
            curve({ 60, 148 }, { 92, 93 }, { DELAY_START_X, TRIP_LEVEL_Y }),
            curve({ 164, 51 }, { 204, 46 }, { TRIP_X, 46 }),
            curve({ 258, 46 }, { 276, 124 }, { PLOT_RIGHT, 136 })
        }, false);
        drawTrip(46);
        drawLabel("Temp.", 66, 152, ALIGN_LEFT, style->color);
    }

private:
    const int left;
    const int top;
    const Style *style;

    // everything below the measured value
    void drawBackground(bool hasDelay) {
        if (hasDelay) {
            const uint8_t savedOpacity = display::setOpacity(DELAY_OPACITY);
            fillBox(DELAY_START_X, PLOT_TOP, TRIP_X, PLOT_BOTTOM, DELAY_COLOR);
            display::setOpacity(savedOpacity);
            fillBox(DELAY_START_X, PLOT_TOP, DELAY_START_X + LINE_WIDTH, PLOT_BOTTOM, DELAY_COLOR);
            fillBox(TRIP_X - LINE_WIDTH, PLOT_TOP, TRIP_X, PLOT_BOTTOM, DELAY_COLOR);
            drawLabel("Trip delay", (DELAY_START_X + TRIP_X) / 2, 148, ALIGN_CENTER, DELAY_COLOR);
        }

        fillBox(PLOT_LEFT - LINE_WIDTH, PLOT_TOP, PLOT_LEFT, PLOT_BOTTOM + LINE_WIDTH, AXIS_COLOR);
        fillBox(PLOT_LEFT, PLOT_BOTTOM, PLOT_RIGHT, PLOT_BOTTOM + LINE_WIDTH, AXIS_COLOR);

        drawDashedLine(TRIP_LEVEL_Y, TRIP_COLOR);
        drawLabel("Trip level", LABEL_LEFT, TRIP_LEVEL_Y - LABEL_GAP - LABEL_HEIGHT, ALIGN_LEFT, TRIP_COLOR);

        drawOutput(PLOT_LEFT, TRIP_X, "Output on", COLOR_ID_ON, COLOR_ID_ON_COLOR);
        drawOutput(TRIP_X + OUTPUT_GAP, PLOT_RIGHT, "Off", COLOR_ID_SURFACE_HIGH, COLOR_ID_FG_MUTED);
    }

    void drawOutput(int x1, int x2, const char *text, uint16_t backgroundColor, uint16_t color) {
        display::setBackColor(backgroundColor);
        display::fillRoundedRect(
            left + x1, top + OUTPUT_TOP, left + x2 - 1, top + OUTPUT_BOTTOM - 1,
            0, OUTPUT_RADIUS, false, true
        );
        drawLabel(text, (x1 + x2) / 2, (OUTPUT_TOP + OUTPUT_BOTTOM - LABEL_HEIGHT) / 2, ALIGN_CENTER, color);
    }

    void drawSetValue() {
        drawDashedLine(SET_VALUE_Y, SET_VALUE_COLOR);
        drawLabel("U SET", PLOT_RIGHT, SET_VALUE_Y + LABEL_GAP, ALIGN_RIGHT, SET_VALUE_COLOR);
    }

    // The measured value until the trip, turnsOff: then it falls to 0.
    void drawValue(Point from, std::initializer_list<Segment> segments, bool turnsOff = true) {
        display::Path path;
        path.moveTo(left + from.x, top + from.y);
        for (const Segment &segment : segments) {
            if (segment.isCurve) {
                addCurve(path, from, segment);
            } else {
                path.lineTo(left + segment.to.x, top + segment.to.y);
            }
            from = segment.to;
        }
        if (turnsOff) {
            path.lineTo((float)(left + TRIP_X), (float)(top + PLOT_BOTTOM));
            path.lineTo((float)(left + PLOT_RIGHT), (float)(top + PLOT_BOTTOM));
        }

        display::setColor(style->color);
        display::strokePath(path, VALUE_WIDTH);
    }

    // cubic Bezier curve
    void addCurve(display::Path &path, Point from, const Segment &segment) {
        const int NUM_LINES = 24;
        for (int i = 1; i <= NUM_LINES; i++) {
            const float t = (float)i / NUM_LINES;
            const float s = 1 - t;
            const float a = s * s * s;
            const float b = 3 * s * s * t;
            const float c = 3 * s * t * t;
            const float d = t * t * t;
            path.lineTo(
                left + a * from.x + b * segment.c1.x + c * segment.c2.x + d * segment.to.x,
                top + a * from.y + b * segment.c1.y + c * segment.c2.y + d * segment.to.y
            );
        }
    }

    void drawTrip(float y) {
        const int centerX = left + TRIP_X;
        const int centerY = top + (int)y;
        display::setBackColor(TRIP_COLOR);
        display::fillRoundedRect(
            centerX - TRIP_RADIUS, centerY - TRIP_RADIUS, centerX + TRIP_RADIUS - 1, centerY + TRIP_RADIUS - 1,
            0, TRIP_RADIUS, false, true
        );
    }

    void drawDashedLine(int y, uint16_t color) {
        for (int x = PLOT_LEFT; x < PLOT_RIGHT; x += DASH_PERIOD) {
            const int end = x + DASH_ON;
            fillBox(x, y - LINE_WIDTH / 2, end < PLOT_RIGHT ? end : PLOT_RIGHT, y + LINE_WIDTH / 2, color);
        }
    }

    void fillBox(int x1, int y1, int x2, int y2, uint16_t color) {
        display::setColor(color);
        display::fillRect(left + x1, top + y1, left + x2 - 1, top + y2 - 1);
    }

    // x: the left end, the middle or the right end of the text
    void drawLabel(const char *text, int x, int y, Align align, uint16_t color) {
        const Style *labelStyle = getStyle(STYLE_ID_UI_LABEL);
        font::Font font = styleGetFont(labelStyle);
        if (!font) {
            return;
        }
        const int width = display::measureStr(text, -1, font);
        if (align == ALIGN_CENTER) {
            x -= width / 2;
        } else if (align == ALIGN_RIGHT) {
            x -= width;
        }
        // (1 px more: the measured width is rounded)
        drawText(text, -1, left + x, top + y, width + 1, LABEL_HEIGHT, labelStyle, false, &color);
    }
};

template <void (Picture::*DRAW)()>
void drawPicture(const WidgetCursor &widgetCursor) {
    Picture picture(widgetCursor);
    (picture.*DRAW)();
}

template <void (Picture::*DRAW)()>
void getPicture(DataOperationEnum operation, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((void *)drawPicture<DRAW>, VALUE_TYPE_POINTER);
    }
}

} // namespace

void data_ocp_picture(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    getPicture<&Picture::drawOcp>(operation, value);
}

void data_ovp_picture(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    getPicture<&Picture::drawOvp>(operation, value);
}

void data_hw_ovp_picture(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    getPicture<&Picture::drawHwOvp>(operation, value);
}

void data_opp_picture(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    getPicture<&Picture::drawOpp>(operation, value);
}

void data_otp_picture(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    getPicture<&Picture::drawOtp>(operation, value);
}

} // namespace gui
} // namespace eez
