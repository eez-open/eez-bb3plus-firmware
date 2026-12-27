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
#include <string.h>

#include <algorithm>
#include <string>

#include <eez/core/util.h>
#include <eez/gui/gui.h>
#include <eez/gui/draw.h>

#include <bb3/calibration/calibration_chart.h>
#include <bb3/gui/document.h>

using namespace eez::gui;

namespace eez {
namespace calibration {

static const int MARKER_SIZE = 8;
static const int LABEL_GAP = 6;

static void drawMarker(int x, int y, const WidgetCursor &widgetCursor) {
    int x1 = x - MARKER_SIZE / 2;
    int y1 = y - MARKER_SIZE / 2;
    display::fillRoundedRect(
        x1, y1, x1 + MARKER_SIZE - 1, y1 + MARKER_SIZE - 1,
        0, MARKER_SIZE / 2,
        false, true,
        widgetCursor.x, widgetCursor.y, widgetCursor.x + widgetCursor.w - 1, widgetCursor.y + widgetCursor.h - 1
    );
}

// up to 1, 2 or 5 times a power of 10
static float roundUp(float value) {
    float decade = powf(10.0f, floorf(log10f(value)));
    float digits = value / decade;
    return decade * (digits <= 1.0f ? 1.0f : digits <= 2.0f ? 2.0f : digits <= 5.0f ? 5.0f : 10.0f);
}

static void drawLabel(const std::string &text, int x, int y, font::Font &font, const WidgetCursor &widgetCursor) {
    display::drawStr(
        text.c_str(), -1, x, y,
        widgetCursor.x, widgetCursor.y, widgetCursor.x + widgetCursor.w - 1, widgetCursor.y + widgetCursor.h - 1,
        font, -1
    );
}

void drawChart(const WidgetCursor &widgetCursor, const ValueInfo &info, const std::vector<Point> &points) {
    const Style *style = getStyle(widgetCursor.widget->style);
    drawRectangle(widgetCursor.x, widgetCursor.y, widgetCursor.w, widgetCursor.h, style);

    if (points.size() < NUM_POINTS || isnan(points[0].value) || isnan(points[1].value) || points[0].level == points[1].level) {
        return;
    }

    // the difference is a line over the level
    auto getDifference = [&](float level) {
        return remap(
            level,
            points[0].level, points[0].value - points[0].level,
            points[1].level, points[1].value - points[1].level
        );
    };
    float differenceAtMin = getDifference(info.min);
    float differenceAtMax = getDifference(info.max);
    static const float MIN_SCALE_STEPS = 5;
    float scale = roundUp(std::max({ fabsf(differenceAtMin), fabsf(differenceAtMax), MIN_SCALE_STEPS * info.resolution }));

    // the labels: of the differences at the left, of the levels at the bottom
    font::Font font = styleGetFont(style);
    const std::string maxLabel = formatShort(scale, info, true);
    const std::string minLabel = formatShort(-scale, info, true);
    const int labelHeight = font.getHeight();
    const int left = widgetCursor.x + std::max(display::measureStr(maxLabel.c_str(), -1, font), display::measureStr(minLabel.c_str(), -1, font)) + LABEL_GAP;
    const int right = widgetCursor.x + widgetCursor.w - 1;
    const int top = widgetCursor.y + labelHeight / 2;
    const int bottom = widgetCursor.y + widgetCursor.h - 1 - labelHeight - LABEL_GAP;
    const int middle = (top + bottom) / 2;

    auto getX = [&](float level) {
        return (int)roundf(remap(level, info.min, (float)left, info.max, (float)right));
    };
    auto getY = [&](float difference) {
        return (int)roundf(remap(difference, -scale, (float)bottom, scale, (float)top));
    };

    display::setColor(style->borderColor);
    display::drawHLine(left, top, right - left);
    display::drawHLine(left, middle, right - left);
    display::drawHLine(left, bottom, right - left);

    display::setColor(style->color);
    drawLabel(maxLabel, widgetCursor.x, top - labelHeight / 2, font, widgetCursor);
    drawLabel("0", widgetCursor.x, middle - labelHeight / 2, font, widgetCursor);
    drawLabel(minLabel, widgetCursor.x, bottom - labelHeight / 2, font, widgetCursor);
    const std::string lastLevel = formatShort(info.max, info);
    drawLabel(formatShort(info.min, info), left, bottom + LABEL_GAP, font, widgetCursor);
    drawLabel(lastLevel, right - display::measureStr(lastLevel.c_str(), -1, font), bottom + LABEL_GAP, font, widgetCursor);

    display::setColor(COLOR_ID_YT_GRAPH_Y1);
    drawAntialiasedLine(left, getY(differenceAtMin), right, getY(differenceAtMax));

    display::setBackColor(COLOR_ID_YT_GRAPH_Y1);
    for (const Point &point : points) {
        drawMarker(getX(point.level), getY(point.value - point.level), widgetCursor);
    }
}

} // namespace calibration
} // namespace eez
