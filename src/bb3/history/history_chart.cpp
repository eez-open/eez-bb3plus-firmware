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

// The scene of the chart of the page "history" and its touch.

#include <eez/conf-internal.h>

#include <math.h>

#include <algorithm>

#include <bb3/firmware.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/document.h>
#include <bb3/history/history_view_internal.h>

using namespace eez::history;

namespace eez {
namespace history_view {

// the least height of a division of the values
static const int MIN_VALUE_DIVISION_HEIGHT = 40;

// a touch that moved less is a tap
static const int DRAG_THRESHOLD = 8;
// seconds, the newest samples are not older
static const double MAX_DETAIL_DELAY = 0.5;
// how far from the edge of its label a cursor can be dragged
static const int CURSOR_LABEL_HALF_WIDTH = 50;
static const int FLAG_TOUCH_WIDTH = 16;
static const int VALUE_CURSOR_TOUCH_HEIGHT = 16;

static int g_chartHeight;

class ChartSource : public gui::chart::Source {
public:
    const gui::chart::Scene &getScene(int width, int height, uint32_t &revision) override {
        int themeIndex = gui::g_hooks.getSelectedThemeIndex();
        bool focus = m_widgetCursor.widget && gui::g_deviceAppContext.isFocusWidget(m_widgetCursor);
        if (width != g_chartWidth || height != g_chartHeight || themeIndex != m_themeIndex || focus != m_isFocused) {
            double end = getEnd();
            g_chartWidth = width;
            if (g_view->isFollowing) {
                // the newest stays at the right edge
                g_view->start = std::max(end - getSpan(), getFirst());
            }
            g_chartHeight = height;
            m_themeIndex = themeIndex;
            m_isFocused = focus;
            g_isSceneChanged = true;
        }
        checkFixedSpan();
        if (g_isSceneChanged) {
            g_isSceneChanged = false;
            makeScene();
            makeEventItems();
            m_revision++;
        }
        revision = m_revision;
        return m_scene;
    }

    void onTouch(const gui::WidgetCursor &widgetCursor, gui::EventType type, int x, int y) override;
    void startPinch(float x) override;
    void pinch(float x, float scale) override;
    void endPinch(int x) override;

    // the Chart widget, for the focus
    gui::WidgetCursor m_widgetCursor;

private:
    gui::chart::Scene m_scene;
    uint32_t m_revision = 0;
    int m_themeIndex = -1;
    bool m_isFocused = false;

    // the touch
    // TOUCH_PINCH_ENDED: one finger is still down
    enum { TOUCH_NONE, TOUCH_DOWN, TOUCH_CHART, TOUCH_CURSOR, TOUCH_VALUE_CURSOR, TOUCH_PINCH, TOUCH_PINCH_ENDED } m_touch = TOUCH_NONE;
    int m_touchX = 0;
    int m_touchY = 0;
    double m_touchStart = 0;
    double m_touchCursor = NAN;
    // the one at the touch, -1: none
    int m_touchValueCursor = -1;
    float m_touchValue = 0;
    // of the start of the pinch: the view, the time between the fingers, how long the chart was
    uint32_t m_pinchViewId = 0;
    double m_pinchTime = 0;
    double m_pinchSpan = 0;

    gui::font::Font getFont() const {
        return gui::styleGetFont(getStyle(m_widgetCursor.widget->style));
    }
    void makeScene();
    void addLanes();
    void addTitle(gui::chart::Scene::Lane &lane, const Trace &trace, const std::string &name, uint16_t color, int bit);
    void addTimes();
    void addValueCursors();
    // The lane of the scene with the value cursors, -1: they are not shown.
    int getValueCursorLane() const;
    int findValueCursor(const gui::chart::Layout &layout, int y) const;

    // of the lanes of the values, in the order they are in the scene
    std::vector<Unit> m_units;
};

static ChartSource g_chartSource;

gui::chart::Source *getChartSource(const gui::WidgetCursor &widgetCursor) {
    g_chartSource.m_widgetCursor = widgetCursor;
    return &g_chartSource;
}

// Of a logarithmic lane, its lowest line is min: the logarithms of the values. What is not
// positive is at the bottom, a point without any positive value is not shown.
static bool makeLogarithmic(gui::chart::Point &point, float min) {
    if (point.max <= 0) {
        return false;
    }
    auto getLogarithm = [&](float value) { return value > 0 ? fmaxf(log10f(value), min) : min; };
    point.min = getLogarithm(point.min);
    point.max = getLogarithm(point.max);
    point.avg = getLogarithm(point.avg);
    return true;
}

static std::vector<gui::chart::Point> makePoints(const Trace &trace) {
    std::vector<gui::chart::Point> points;
    double end = getEnd();
    double pixel = getSecondsPerPixel();
    auto point = findFirstPoint(trace, g_view->start);
    // The line is between the middles of the samples: also to the one before, the middle of the first one can be in the chart.
    if (point != trace.points.begin()) {
        --point;
    }
    for (; point != trace.points.end(); ++point) {
        const Record &record = point->record;
        double x1 = (point->time - g_view->start) / pixel;
        // The times in the files are whole us, so a sample can start a bit before the end of the one before.
        // They would be drawn as the range between the two there.
        if (!points.empty() && points.back().x2 > (float)x1) {
            points.back().x2 = (float)x1;
        }
        points.push_back({ (float)x1, (float)(x1 + point->length / pixel), record.min, record.max, record.avg, point->isSample });
        // the first one after the chart is there too
        if (point->time >= end) {
            break;
        }
    }
    return points;
}

// The value at the active cursor if it is shown, or the newest one while the chart
// follows it.
void ChartSource::addTitle(gui::chart::Scene::Lane &lane, const Trace &trace, const std::string &name, uint16_t color, int bit) {
    std::string text;
    double cursor = g_view->cursors[g_view->activeCursor];
    Record record = EMPTY_RECORD;
    bool hasValue = false;
    if (cursor >= g_view->start && cursor < getEnd()) {
        hasValue = getCursorRecord(trace, g_view->activeCursor, record);
    } else if (g_view->isFollowing && !trace.points.empty() && trace.points.back().time + trace.points.back().length > getEnd() - getSpan() / 4) {
        record = trace.points.back().record;
        hasValue = true;
    }
    if (hasValue) {
        if (bit >= 0) {
            bool isAlways = ((int)record.min >> bit) & 1;
            bool isEver = ((int)record.max >> bit) & 1;
            text = isAlways ? "1" : isEver ? "0/1" : "0";
        } else {
            text = formatTraceValue(trace, record.avg);
        }
    }
    lane.titles.push_back({ name, text, color });
}

static void setLaneScale(gui::chart::Scene::Lane &lane, Unit unit) {
    updateLaneScale(unit);
    LaneScale scale = getLaneScale(unit);
    float margin = SCALE_MARGIN * (scale.max - scale.min) / (float)g_numDivisions;
    lane.min = scale.min - margin;
    lane.max = scale.max + margin;
    for (int line = 0; line <= g_numDivisions + 1; line++) {
        float value = scale.lines.offset + (float)line * scale.lines.div;
        if (value <= scale.max + margin / 2) {
            lane.levels.push_back({ value, formatLevel(value, scale.lines.div, unit) });
        }
    }
}

static void setLogarithmicLaneScale(gui::chart::Scene::Lane &lane, Unit unit) {
    lane.min = 0;
    lane.max = 1;
    getShownLogarithmicRange(unit, lane.min, lane.max);
    // the points are without the ones that have no logarithm
    for (auto &trace : lane.traces) {
        auto &points = trace.points;
        points.erase(std::remove_if(points.begin(), points.end(), [&](gui::chart::Point &point) {
            return !makeLogarithmic(point, lane.min);
        }), points.end());
    }
    for (const auto &level : getLogarithmicLevels(lane.min, lane.max, g_numDivisions + 1, unit)) {
        lane.levels.push_back({ level.first, level.second });
    }
    float margin = (lane.max - lane.min) * SCALE_MARGIN / (float)g_numDivisions;
    lane.min -= margin;
    lane.max += margin;
}

int ChartSource::getValueCursorLane() const {
    const Trace *trace = getTrace(getValueCursorTrace());
    auto unit = trace ? std::find(m_units.begin(), m_units.end(), trace->getUnit()) : m_units.end();
    return unit != m_units.end() ? (int)(unit - m_units.begin()) : -1;
}

void ChartSource::addValueCursors() {
    int laneIndex = getValueCursorLane();
    if (laneIndex == -1) {
        return;
    }
    const Trace &trace = *getTrace(getValueCursorTrace());
    for (int i = 0; i < NUM_CURSORS; i++) {
        double value = getValueCursor(i);
        if (isNaN(value)) {
            continue;
        }
        bool isSelected = i == getSelectedValueCursor();
        uint16_t color = isSelected && m_isFocused ? gui::COLOR_ID_FOCUS : isSelected ? gui::COLOR_ID_FG : gui::COLOR_ID_FG_MUTED;
        m_scene.lanes[laneIndex].lines.push_back({ toLaneValue(trace, value), "Y" + std::to_string(i + 1) + " " + formatTraceValue(trace, value), color });
    }
}

int ChartSource::findValueCursor(const gui::chart::Layout &layout, int y) const {
    int laneIndex = getValueCursorLane();
    if (laneIndex == -1) {
        return -1;
    }
    const auto &lane = m_scene.lanes[laneIndex];
    const auto &place = layout.lanes[laneIndex];
    int nearest = -1;
    float nearestDistance = VALUE_CURSOR_TOUCH_HEIGHT;
    for (int i = 0; i < NUM_CURSORS; i++) {
        float value = toLaneValue(*getTrace(getValueCursorTrace()), getValueCursor(i));
        float distance = fabsf((float)place.top + (lane.max - value) / (lane.max - lane.min) * (float)place.height - (float)y);
        // (false for NAN)
        if (distance < nearestDistance) {
            nearest = i;
            nearestDistance = distance;
        }
    }
    return nearest;
}

void ChartSource::addLanes() {
    std::vector<Unit> &units = m_units;
    for (const auto &trace : g_view->traces) {
        if (trace.isKnown && !trace.isBits() && std::find(units.begin(), units.end(), trace.getUnit()) == units.end()) {
            units.push_back(trace.getUnit());
        }
    }

    for (Unit unit : units) {
        gui::chart::Scene::Lane lane;
        for (const auto &trace : g_view->traces) {
            if (trace.isKnown && !trace.isBits() && trace.getUnit() == unit) {
                int index = (int)(&trace - g_view->traces.data());
                lane.traces.push_back({ makePoints(trace), -1, getTraceColor(index) });
            }
        }
        m_scene.lanes.push_back(std::move(lane));
    }
    for (const auto &trace : g_view->traces) {
        if (!trace.isKnown || !trace.isBits()) {
            continue;
        }
        uint16_t color = getTraceColor((int)(&trace - g_view->traces.data()));
        for (int bit = 0; bit < trace.field.info.bits; bit++) {
            gui::chart::Scene::Lane lane;
            lane.isBits = true;
            lane.traces.push_back({ makePoints(trace), bit, color });
            std::string name = trace.field.getName() + (trace.field.info.bits > 1 ? std::to_string(getPinNumber(trace.field.sourceKey, trace.field.info, bit)) : "");
            addTitle(lane, trace, name, color, bit);
            m_scene.lanes.push_back(std::move(lane));
        }
    }

    if (units.empty()) {
        return;
    }
    m_scene.overlay = isOverlay() ? 0 : -1;

    // the lines as far from each other as they fit in the lanes
    gui::font::Font font = getFont();
    gui::chart::Layout layout(m_scene, g_chartHeight, font ? font.getHeight() : 0);
    g_numDivisions = std::clamp(layout.lanes[0].height / MIN_VALUE_DIVISION_HEIGHT, 2, 10);
    if (g_numDivisions > 5) {
        g_numDivisions = g_numDivisions > 7 ? 8 : 5;
    }

    bool areLogarithmic = std::any_of(g_view->traces.begin(), g_view->traces.end(), isLogarithmic);
    for (size_t i = 0; i < units.size(); i++) {
        Unit unit = units[i];
        auto &lane = m_scene.lanes[i];
        if (areLogarithmic) {
            setLogarithmicLaneScale(lane, unit);
        } else {
            setLaneScale(lane, unit);
        }
        for (const auto &trace : g_view->traces) {
            if (trace.isKnown && !trace.isBits() && trace.getUnit() == unit) {
                addTitle(lane, trace, trace.field.getName(), getTraceColor((int)(&trace - g_view->traces.data())), -1);
            }
        }
    }
}

void ChartSource::addTimes() {
    double step = getTimePerDivision();
    double start = g_view->start;
    double now = getTime();
    std::vector<TimeTick> ticks = isRecording()
        ? getAxisTicks(g_view->axis, start, getEnd(), step, step / getSecondsPerPixel())
        : getTimeTicks(start, getEnd(), step, getUtcOffset(start), getTimeFormat(), now + getUtcOffset(now));
    for (size_t i = 0; i < ticks.size(); i++) {
        // The lines of the clock are PIXELS_PER_DIVISION from each other, the times of today are not
        // exact enough for that at a few us per division.
        float x = isRecording() ? getX(ticks[i].time) : getX(ticks[0].time) + (float)((double)i * step / getSecondsPerPixel());
        m_scene.gridLines.push_back({ x, ticks[i].label });
    }

    m_scene.barColor = gui::COLOR_ID_FOCUS;
    for (const auto &range : g_view->events.detail) {
        // It is read once a second. If there were samples up to that time there are also newer ones.
        bool goesOn = g_view->isFollowing && !isRecording() && range.to > g_view->events.to - MAX_DETAIL_DELAY;
        m_scene.bars.push_back({ getX(range.from), getX(goesOn ? getEnd() : range.to) });
    }

    // the oldest first, the newest is on top
    for (auto event = g_view->events.events.rbegin(); event != g_view->events.events.rend(); ++event) {
        const ShownEventType *type = findEventType(*event);
        if (type) {
            m_scene.flags.push_back({ getX(event->time), type->color });
        }
    }

    bool areBothSet = !isNaN(g_view->cursors[0]) && !isNaN(g_view->cursors[1]);
    // the active one is on top
    for (int i = 1; i <= NUM_CURSORS; i++) {
        int index = (g_view->activeCursor + i) % NUM_CURSORS;
        double time = g_view->cursors[index];
        if (isNaN(time)) {
            continue;
        }
        bool isActive = index == g_view->activeCursor;
        std::string label = areBothSet ? (index == 0 ? "A " : "B ") : "";
        label += formatShownTime(time);
        bool isFocused = isActive && m_isFocused && getSelectedValueCursor() == -1;
        m_scene.cursors.push_back({
            getX(time), label,
            (uint16_t)(isFocused ? gui::COLOR_ID_FOCUS : isActive ? gui::COLOR_ID_FG : gui::COLOR_ID_FG_MUTED),
            (uint16_t)(isFocused ? gui::COLOR_ID_ON_FOCUS : gui::COLOR_ID_BG)
        });
    }
}

void ChartSource::makeScene() {
    m_scene = gui::chart::Scene();
    m_units.clear();
    m_scene.message = g_message;
    m_scene.valueColor = gui::COLOR_ID_FG;
    if (!g_message.empty() || !g_view->hasCatalog) {
        return;
    }
    addLanes();
    addValueCursors();
    addTimes();
}

void ChartSource::onTouch(const gui::WidgetCursor &widgetCursor, gui::EventType type, int x, int y) {
    if (!g_message.empty()) {
        return;
    }

    if (type == gui::EVENT_TYPE_TOUCH_DOWN) {
        m_touch = TOUCH_DOWN;
        m_touchX = x;
        m_touchY = y;
        m_touchStart = g_view->start;
        m_touchCursor = NAN;
        // the label of a cursor, the active one first
        gui::chart::Layout layout(m_scene, g_chartHeight, getFont().getHeight());
        m_touchValueCursor = findValueCursor(layout, y);
        if (y >= layout.footerTop - layout.footerHeight) {
            for (int i = 0; i < NUM_CURSORS; i++) {
                int index = (g_view->activeCursor + i) % NUM_CURSORS;
                double time = g_view->cursors[index];
                if (!isNaN(time) && fabsf(getX(time) - (float)x) <= CURSOR_LABEL_HALF_WIDTH) {
                    setActiveCursor(index);
                    m_touch = TOUCH_CURSOR;
                    m_touchCursor = time;
                    gui::g_hooks.setFocusCursor(widgetCursor, widgetCursor.widget->data);
                    break;
                }
            }
        }
    } else if (type == gui::EVENT_TYPE_TOUCH_MOVE) {
        if (m_touch == TOUCH_DOWN && m_touchValueCursor != -1 && abs(y - m_touchY) >= DRAG_THRESHOLD) {
            // up or down, to the side is the chart
            m_touch = TOUCH_VALUE_CURSOR;
            m_touchValue = toLaneValue(*getTrace(getValueCursorTrace()), getValueCursor(m_touchValueCursor));
            gui::g_hooks.setFocusCursor(widgetCursor, widgetCursor.widget->data);
        } else if ((m_touch == TOUCH_DOWN || m_touch == TOUCH_PINCH_ENDED) && abs(x - m_touchX) >= DRAG_THRESHOLD) {
            m_touch = TOUCH_CHART;
        }
        double seconds = (x - m_touchX) * getSecondsPerPixel();
        if (m_touch == TOUCH_CHART) {
            setStart(m_touchStart - seconds);
        } else if (m_touch == TOUCH_CURSOR) {
            double time = std::clamp(m_touchCursor + seconds, g_view->start, getEnd() - getSecondsPerPixel());
            setCursor(g_view->activeCursor, time);
        } else if (m_touch == TOUCH_VALUE_CURSOR && getValueCursorLane() != -1) {
            const Trace &trace = *getTrace(getValueCursorTrace());
            const auto &lane = m_scene.lanes[getValueCursorLane()];
            gui::chart::Layout layout(m_scene, g_chartHeight, getFont().getHeight());
            float value = m_touchValue - (float)(y - m_touchY) * (lane.max - lane.min) / (float)layout.lanes[getValueCursorLane()].height;
            setValueCursor(m_touchValueCursor, fromLaneValue(trace, std::clamp(value, lane.min, lane.max)));
        }
    } else if (type == gui::EVENT_TYPE_TOUCH_UP) {
        if (m_touch == TOUCH_DOWN && m_touchValueCursor != -1) {
            selectValueCursor(m_touchValueCursor);
            gui::g_hooks.setFocusCursor(widgetCursor, widgetCursor.widget->data);
        } else if (m_touch == TOUCH_DOWN) {
            double time = g_view->start + x * getSecondsPerPixel();
            // the time of the event if it is a tap on its mark
            gui::chart::Layout layout(m_scene, g_chartHeight, 0);
            if (y < layout.headerHeight + FLAG_TOUCH_WIDTH) {
                float nearest = FLAG_TOUCH_WIDTH;
                for (const auto &event : getEventItems()) {
                    float distance = fabsf(getX(event.time) - (float)x);
                    if (distance < nearest) {
                        nearest = distance;
                        time = event.time;
                    }
                }
            }
            // in Measure the second tap sets the second cursor
            int other = 1 - g_view->activeCursor;
            if (isDrawerOpen() && getDrawerTab() == DRAWER_TAB_MEASURE && !isNaN(g_view->cursors[g_view->activeCursor]) && isNaN(g_view->cursors[other])) {
                setActiveCursor(other);
            }
            setCursor(g_view->activeCursor, time);
            gui::g_hooks.setFocusCursor(widgetCursor, widgetCursor.widget->data);
        }
        m_touch = TOUCH_NONE;
    }
}

void ChartSource::startPinch(float x) {
    m_touch = TOUCH_PINCH;
    m_pinchViewId = getViewId();
    m_pinchTime = g_view->start + x * getSecondsPerPixel();
    m_pinchSpan = getSpan();
}

void ChartSource::pinch(float x, float scale) {
    // (a recording that starts is shown at once)
    if (m_touch != TOUCH_PINCH || !g_message.empty() || m_pinchViewId != getViewId()) {
        return;
    }
    bool wasFollowing = g_view->isFollowing;
    setSpan(m_pinchSpan / scale, m_pinchTime, x);
    if (wasFollowing) {
        // It moved with the newest data. If it doesn't follow them any more it goes on from here.
        m_pinchTime = g_view->start + x * getSecondsPerPixel();
    }
}

void ChartSource::endPinch(int x) {
    m_touch = TOUCH_PINCH_ENDED;
    m_touchX = x;
    m_touchStart = g_view->start;
    m_touchValueCursor = -1;
}

} // namespace history_view
} // namespace eez
