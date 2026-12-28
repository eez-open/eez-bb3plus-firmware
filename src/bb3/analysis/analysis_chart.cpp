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

// The scene of the chart of the page "analysis" and its touch.

#include <eez/conf-internal.h>

#include <bb3/analysis/analysis_view.h>

#include <algorithm>

#include <bb3/firmware.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/document.h>
#include <bb3/history/chart_axes.h>

using namespace eez::analysis;

namespace eez {
namespace analysis_view {

// the least height of a division of the signal
static const int MIN_VALUE_DIVISION_HEIGHT = 44;
// a part of the value: the least the signal chart shows
static const double MIN_VALUE_SPAN = 1e-4;

// The harmonics below this % of the fundamental have no mark on the spectrum.
static const double MIN_MARKED_PERCENT = 0.1;

// a bar takes this part of its place
static const double BAR_PART = 0.6;
static const double MAX_BAR_WIDTH = 24;

// a touch that moved less is a tap
static const int DRAG_THRESHOLD = 8;
// a tap that near sets the cursor on a peak
static const int SNAP_DISTANCE = 12;
// how far from the edge of its label the cursor can be dragged
static const int CURSOR_LABEL_HALF_WIDTH = 50;

class ChartSource : public gui::chart::Source {
public:
    const gui::chart::Scene &getScene(int width, int height, uint32_t &revision) override {
        int themeIndex = gui::g_hooks.getSelectedThemeIndex();
        bool isFocused = m_widgetCursor.widget && gui::g_deviceAppContext.isFocusWidget(m_widgetCursor);
        if (width != m_width || height != m_height || themeIndex != m_themeIndex || isFocused != m_isFocused || getRevision() != m_shownRevision) {
            m_width = width;
            m_height = height;
            m_themeIndex = themeIndex;
            m_isFocused = isFocused;
            m_shownRevision = getRevision();
            makeScene();
            m_revision++;
        }
        revision = m_revision;
        return m_scene;
    }

    void onTouch(const gui::WidgetCursor &widgetCursor, gui::EventType type, int x, int y) override;
    void startPinch(float x) override;
    void pinch(float x, float scale) override;
    void endPinch(int x) override;

    int getWidth() const {
        return m_width;
    }

    // the Chart widget, for the focus
    gui::WidgetCursor m_widgetCursor;

private:
    gui::chart::Scene m_scene;
    uint32_t m_revision = 0;
    int m_width = 1;
    int m_height = 0;
    int m_themeIndex = -1;
    bool m_isFocused = false;
    uint32_t m_shownRevision = 0;
    // dB, live
    float m_lowestHarmonic = NAN;

    // the touch
    // TOUCH_PINCH_ENDED: one finger is still down
    enum { TOUCH_NONE, TOUCH_DOWN, TOUCH_CHART, TOUCH_CURSOR_DOWN, TOUCH_CURSOR, TOUCH_PINCH, TOUCH_PINCH_ENDED } m_touch = TOUCH_NONE;
    int m_touchX = 0;
    double m_touchFrom = 0;
    double m_touchCursor = NAN;
    // of the start of the pinch: the view, the position between the fingers, the part of the axis
    View m_pinchView = VIEW_SIGNAL;
    double m_pinchPosition = 0;
    double m_pinchSpan = 0;

    int getFontHeight() const {
        gui::font::Font font = gui::styleGetFont(getStyle(m_widgetCursor.widget->style));
        return font ? font.getHeight() : 0;
    }
    // of the lane, all the scenes have one
    int getLaneHeight() const {
        gui::chart::Scene scene;
        scene.hasHeader = false;
        scene.lanes.emplace_back();
        return gui::chart::Layout(scene, m_height, getFontHeight()).lanes[0].height;
    }

    void makeScene();
    void addSignal(gui::chart::Scene::Lane &lane, const Signal &signal);
    void addSpectrum(gui::chart::Scene::Lane &lane, const Result &result);
    void addHarmonics(gui::chart::Scene::Lane &lane, const Result &result);
    void addLimitedHarmonics(gui::chart::Scene::Lane &lane, const Result &result, const LimitCheck &check);
    void setScale(gui::chart::Scene::Lane &lane, const LevelScale &scale);
    void addPercentLevels(gui::chart::Scene::Lane &lane, double highest);
    void addDecibelLevels(gui::chart::Scene::Lane &lane, const Result &result);
    float getBarWidth() const;
    void addCursor(const std::string &label);
};

static ChartSource g_chartSource;

gui::chart::Source *getChartSource(const gui::WidgetCursor &widgetCursor) {
    g_chartSource.m_widgetCursor = widgetCursor;
    return &g_chartSource;
}

int getChartWidth() {
    return g_chartSource.getWidth();
}

////////////////////////////////////////////////////////////////////////////////

static std::vector<gui::chart::Point> makeSignalPoints(const Signal &signal, const AxisRange &range, int width) {
    std::vector<gui::chart::Point> points;
    double period = signal.samples.period;
    size_t count = signal.samples.values.size();
    double samplesPerPixel = (range.to - range.from) / period / width;
    if (samplesPerPixel <= 1) {
        // with the ones out of the chart: the lines to them
        size_t first = (size_t)std::clamp(floor(range.from / period) - 1, 0.0, (double)count);
        size_t end = (size_t)std::clamp(ceil(range.to / period) + 1, 0.0, (double)count);
        for (size_t i = first; i < end; i++) {
            float value = signal.samples.values[i];
            points.push_back({ (float)range.getX((double)i * period, width), (float)range.getX((double)(i + 1) * period, width), value, value, value, true });
        }
        return points;
    }
    for (int x = 0; x < width; x++) {
        size_t first = (size_t)std::max(range.getPosition(x, width) / period, 0.0);
        size_t end = std::min((size_t)std::max(range.getPosition(x + 1, width) / period, 0.0), count);
        if (first < end) {
            Envelope::Part part = signal.envelope.getPart(first, end);
            points.push_back({ (float)x, (float)(x + 1), part.min, part.max, part.mean, false });
        }
    }
    return points;
}

void ChartSource::addSignal(gui::chart::Scene::Lane &lane, const Signal &signal) {
    const AxisRange &range = getAxisRange();
    const AnalysedTrace &trace = getTrace();
    const Measurements &measurements = signal.measurements;

    int numDivisions = std::clamp(getLaneHeight() / MIN_VALUE_DIVISION_HEIGHT, 2, 8);
    // a constant value is not magnified up to the rounding of its samples
    double margin = (MIN_VALUE_SPAN * std::max(fabs(measurements.min), fabs(measurements.max)) - (measurements.max - measurements.min)) / 2;
    float lowest = (float)(measurements.min - std::max(margin, 0.0));
    float highest = (float)(measurements.max + std::max(margin, 0.0));
    history::ValueScale scale = history::fitValueScale(lowest, highest, numDivisions, false);
    // only as high as the signal, the margin is left above it
    float highestLine = (highest - scale.offset) / scale.div - 0.5f * history::SCALE_MARGIN;
    numDivisions = std::clamp((int)ceilf(highestLine), 1, numDivisions);
    lane.min = scale.offset - history::SCALE_MARGIN * scale.div;
    lane.max = scale.offset + ((float)numDivisions + history::SCALE_MARGIN) * scale.div;
    for (int line = 0; line <= numDivisions; line++) {
        float value = scale.offset + (float)line * scale.div;
        lane.levels.push_back({ value, history::formatLevel(value, scale.div, trace.unit) });
    }
    lane.traces.push_back({ makeSignalPoints(signal, range, m_width), -1, getTraceColor() });
    for (const auto &tick : getTimeTicks(range, m_width)) {
        m_scene.gridLines.push_back({ (float)range.getX(tick.position, m_width), tick.label });
    }

    double cursor = getCursor();
    if (isNaN(cursor)) {
        return;
    }
    // the levels the rise and the fall time are between
    const Measurements &shown = getMeasurements();
    if (!isNaN(shown.riseTime) || !isNaN(shown.fallTime)) {
        for (double level : { EDGE_LOW, EDGE_HIGH }) {
            float value = (float)(shown.base + level * shown.amplitude);
            lane.lines.push_back({ value, formatPercent(level * 100, 0), gui::COLOR_ID_FG_MUTED });
        }
    }
    double pixel = (range.to - range.from) / m_width;
    // the start of the sample
    double time = cursor - 0.5 * signal.samples.period;
    addCursor(formatTimeFromStart(time, std::max(pixel, signal.samples.period), range.to));
}

void ChartSource::addSpectrum(gui::chart::Scene::Lane &lane, const Result &result) {
    const AxisRange &range = getAxisRange();
    const SpectrumResult &spectrum = result.spectrum;
    const auto &settings = getSettings();
    const Harmonic *fundamental = result.getHarmonic(1);
    // without a fundamental dB of 1 V or 1 A
    double reference = fundamental ? fundamental->rms : 1;
    auto getLevel = [&](double rms) { return settings.linearScale ? (float)rms : getDecibels(rms, reference); };
    auto toAxis = [&](double frequency) { return settings.logarithmicAxis ? log10(frequency) : frequency; };
    auto toFrequency = [&](double position) { return settings.logarithmicAxis ? pow(10, position) : position; };

    // the highest bin of each pixel; the DC is not on the chart
    std::vector<gui::chart::Point> points;
    double lastBin = (double)(spectrum.rms.size() - 1);
    size_t bin = (size_t)std::clamp(floor(toFrequency(range.from) / spectrum.binWidth), 1.0, lastBin);
    size_t endBin = (size_t)std::clamp(ceil(toFrequency(range.to) / spectrum.binWidth), 1.0, lastBin) + 1;
    float highest = 0;
    while (bin < endBin) {
        double x = range.getX(toAxis((double)bin * spectrum.binWidth), m_width);
        float value = spectrum.rms[bin++];
        double column = floor(x);
        bool isOne = true;
        while (bin < endBin && floor(range.getX(toAxis((double)bin * spectrum.binWidth), m_width)) == column) {
            value = std::max(value, spectrum.rms[bin++]);
            isOne = false;
        }
        highest = std::max(highest, value);
        float level = getLevel(value);
        float middle = (float)(isOne ? x : column + 0.5);
        points.push_back({ middle - 0.5f, middle + 0.5f, level, level, level, false });
    }
    // no gaps between the bins of a closer zoom
    for (size_t i = 1; i < points.size(); i++) {
        float middle = (points[i - 1].x1 + points[i - 1].x2 + points[i].x1 + points[i].x2) / 4;
        points[i - 1].x2 = middle;
        points[i].x1 = middle;
    }

    double highestHarmonic = 0;
    for (const auto &harmonic : spectrum.harmonics) {
        if (!isNaN(harmonic.rms) && toAxis(harmonic.frequency) >= range.from && toAxis(harmonic.frequency) <= range.to) {
            highestHarmonic = std::max(highestHarmonic, harmonic.rms);
        }
    }
    highest = std::max(highest, (float)highestHarmonic);

    LevelScale scale;
    if (settings.linearScale) {
        scale = makeLinearScale(highest, getLaneHeight(), getTrace().unit);
    } else {
        // the same one with every zoom
        double highestOfAll = std::max(fundamental ? fundamental->rms : 0.0, (double)*std::max_element(spectrum.rms.begin() + 1, spectrum.rms.end()));
        scale = makeDecibelScale(getDecibels(highestOfAll, reference), getDecibels(result.noiseFloor, reference), getLaneHeight());
    }
    setScale(lane, scale);
    for (auto &point : points) {
        point.min = point.max = point.avg = std::max(point.avg, scale.min);
    }
    lane.traces.push_back({ std::move(points), -1, getTraceColor(), true });

    // the numbers of the strongest ones have the priority
    std::vector<const Harmonic *> marked;
    for (const auto &harmonic : spectrum.harmonics) {
        if (harmonic.percent >= MIN_MARKED_PERCENT) {
            marked.push_back(&harmonic);
        }
    }
    std::stable_sort(marked.begin(), marked.end(), [](const Harmonic *a, const Harmonic *b) { return a->rms > b->rms; });
    for (const Harmonic *harmonic : marked) {
        lane.marks.push_back({
            (float)range.getX(toAxis(harmonic->frequency), m_width), std::max(getLevel(harmonic->rms), scale.min),
            harmonic->number > 1 ? std::to_string(harmonic->number) : "", gui::COLOR_ID_FG
        });
    }

    for (const auto &tick : getFrequencyTicks(range, settings.logarithmicAxis, m_width)) {
        m_scene.gridLines.push_back({ (float)range.getX(tick.position, m_width), tick.label });
    }
    if (!isNaN(getCursor())) {
        addCursor(formatFrequency(getCursorFrequency()));
    }
}

void ChartSource::setScale(gui::chart::Scene::Lane &lane, const LevelScale &scale) {
    lane.min = scale.min;
    lane.max = scale.max;
    for (const auto &level : scale.levels) {
        lane.levels.push_back({ level.first, level.second });
    }
}

void ChartSource::addPercentLevels(gui::chart::Scene::Lane &lane, double highest) {
    LevelScale scale = makeLinearScale((float)highest, getLaneHeight(), UNIT_PERCENT);
    lane.min = scale.min;
    lane.max = scale.max;
    for (const auto &level : scale.levels) {
        if (level.first > 0) {
            lane.levels.push_back({ level.first, level.second });
        }
    }
}

// the same ones with every zoom
void ChartSource::addDecibelLevels(gui::chart::Scene::Lane &lane, const Result &result) {
    // the scale stays while the lowest one changes less than this
    static const float MAX_CHANGE = 10;
    float highest = 0;
    float lowest = 0;
    for (const auto &harmonic : result.spectrum.harmonics) {
        if (harmonic.percent > 0) {
            highest = std::max(highest, getHarmonicDecibels(harmonic));
            lowest = std::min(lowest, getHarmonicDecibels(harmonic));
        }
    }
    if (!isLive()) {
        m_lowestHarmonic = NAN;
    } else if (fabsf(lowest - m_lowestHarmonic) <= MAX_CHANGE) {
        lowest = m_lowestHarmonic;
    } else {
        m_lowestHarmonic = lowest;
    }
    setScale(lane, makeDecibelScale(highest, lowest, getLaneHeight()));
}

float ChartSource::getBarWidth() const {
    const AxisRange &range = getAxisRange();
    return (float)std::min(BAR_PART * m_width / (range.to - range.from), MAX_BAR_WIDTH);
}

// The bars are in dB of the fundamental, or in % of it. Then they start with the second one: the
// fundamental is always 100 %.
void ChartSource::addHarmonics(gui::chart::Scene::Lane &lane, const Result &result) {
    const AxisRange &range = getAxisRange();
    bool isInDecibels = areHarmonicsInDecibels();
    int first = isInDecibels ? 1 : 2;
    if (isInDecibels) {
        addDecibelLevels(lane, result);
    } else {
        double highest = 0;
        for (const auto &harmonic : result.spectrum.harmonics) {
            if (harmonic.number >= first && harmonic.number >= range.from && harmonic.number <= range.to && !isNaN(harmonic.percent)) {
                highest = std::max(highest, harmonic.percent);
            }
        }
        addPercentLevels(lane, std::max(highest, 0.1));
    }

    double width = getBarWidth();
    uint16_t color = getTraceColor();
    for (const auto &harmonic : result.spectrum.harmonics) {
        double x = range.getX(harmonic.number, m_width);
        if (harmonic.number >= first && !isNaN(harmonic.percent)) {
            bool isSelected = harmonic.number == getSelectedHarmonic();
            float level = isInDecibels ? std::max(getHarmonicDecibels(harmonic), lane.min) : (float)harmonic.percent;
            lane.columns.push_back({ (float)(x - width / 2), (float)(x + width / 2), level, isSelected ? (uint16_t)gui::COLOR_ID_FOCUS : color });
        }
    }
    const Harmonic *selected = result.getHarmonic(getSelectedHarmonic());
    if (selected) {
        lane.titles.push_back({
            "H" + std::to_string(selected->number) + "  " + formatFrequency(selected->frequency),
            isInDecibels ? formatDecibels(getHarmonicDecibels(*selected)) + " dB" : formatPercent(selected->percent, 2),
            (uint16_t)(m_isFocused ? gui::COLOR_ID_FOCUS : gui::COLOR_ID_FG_MUTED)
        });
    }
}

// (the color of a trace can be like the one of an error)
static uint16_t getLimitColor(LimitStatus status) {
    switch (status) {
    case LIMIT_STATUS_PASS: return gui::COLOR_ID_ON;
    case LIMIT_STATUS_FAIL: return gui::COLOR_ID_ERROR;
    case LIMIT_STATUS_ALLOWED: return gui::COLOR_ID_WARNING;
    case LIMIT_STATUS_DISREGARDED: return gui::COLOR_ID_FG_DISABLED;
    default: return gui::COLOR_ID_FG_MUTED;
    }
}

// The bars are in % of the limit of each harmonic. With the smoothing they are the mean values, and
// a ring is at the highest one.
void ChartSource::addLimitedHarmonics(gui::chart::Scene::Lane &lane, const Result &result, const LimitCheck &check) {
    static const double LIMIT_PERCENT = 100;
    const AxisRange &range = getAxisRange();
    double highest = MAX_LIMIT_PERCENT;
    for (const auto &item : check.harmonics) {
        if (item.number >= range.from && item.number <= range.to) {
            highest = std::max({ highest, isNaN(item.percent) ? 0 : item.percent, isNaN(item.maxPercent) ? 0 : item.maxPercent });
        }
    }
    addPercentLevels(lane, highest);

    float width = getBarWidth();
    for (const auto &item : check.harmonics) {
        if (item.status == LIMIT_STATUS_NONE || item.status == LIMIT_STATUS_NOT_MEASURED) {
            continue;
        }
        float x = (float)range.getX(item.number, m_width);
        bool isSelected = item.number == getSelectedHarmonic();
        uint16_t color = isSelected ? (uint16_t)gui::COLOR_ID_FOCUS : getLimitColor(item.status);
        lane.columns.push_back({ x - width / 2, x + width / 2, (float)item.percent, color });
        if (!isNaN(item.maxPercent) && item.status != LIMIT_STATUS_DISREGARDED) {
            lane.marks.push_back({ x, (float)item.maxPercent, "", gui::COLOR_ID_FG });
        }
    }
    for (double percent : { LIMIT_PERCENT, MAX_LIMIT_PERCENT }) {
        lane.lines.push_back({ (float)percent, formatPercent(percent, 0), gui::COLOR_ID_ERROR });
    }

    const Harmonic *selected = result.getHarmonic(getSelectedHarmonic());
    if (selected) {
        const HarmonicLimit *limit = getHarmonicLimit(getLimitCheck(), selected->number);
        lane.titles.push_back({
            "H" + std::to_string(selected->number) + "  " + formatFrequency(selected->frequency),
            limit ? formatPercent(limit->percent, 1) + " of the limit" : "no limit",
            (uint16_t)(m_isFocused ? gui::COLOR_ID_FOCUS : gui::COLOR_ID_FG_MUTED)
        });
    }
}

void ChartSource::addCursor(const std::string &label) {
    m_scene.cursors.push_back({
        (float)getAxisRange().getX(getCursor(), m_width), label,
        (uint16_t)(m_isFocused ? gui::COLOR_ID_FOCUS : gui::COLOR_ID_FG),
        (uint16_t)(m_isFocused ? gui::COLOR_ID_ON_FOCUS : gui::COLOR_ID_BG)
    });
}

void ChartSource::makeScene() {
    m_scene = gui::chart::Scene();
    m_scene.hasHeader = false;
    m_scene.message = getMessage();
    m_scene.valueColor = gui::COLOR_ID_FG;
    const Result *result = getResult();
    if (!result || !m_scene.message.empty()) {
        return;
    }
    gui::chart::Scene::Lane lane;
    switch (getView()) {
    case VIEW_SIGNAL: addSignal(lane, *result->signal); break;
    case VIEW_SPECTRUM: addSpectrum(lane, *result); break;
    default: {
        const LimitCheck *check = getLimitCheck();
        if (check && check->verdict != LIMIT_VERDICT_NONE) {
            addLimitedHarmonics(lane, *result, *check);
        } else {
            addHarmonics(lane, *result);
        }
        const AxisRange &range = getAxisRange();
        for (const auto &tick : getHarmonicTicks(range, m_width)) {
            m_scene.gridLines.push_back({ (float)range.getX(tick.position, m_width), tick.label });
        }
        break;
    }
    }
    m_scene.lanes.push_back(std::move(lane));
}

////////////////////////////////////////////////////////////////////////////////

void ChartSource::onTouch(const gui::WidgetCursor &widgetCursor, gui::EventType type, int x, int y) {
    if (!getResult() || !getMessage().empty()) {
        m_touch = TOUCH_NONE;
        return;
    }
    AxisRange &range = getAxisRange();
    double pixel = (range.to - range.from) / m_width;
    if (type == gui::EVENT_TYPE_TOUCH_DOWN) {
        m_touch = TOUCH_DOWN;
        m_touchX = x;
        m_touchFrom = range.from;
        double cursor = getCursor();
        bool isOnLabel = !m_scene.cursors.empty() && fabs(range.getX(cursor, m_width) - x) <= CURSOR_LABEL_HALF_WIDTH;
        gui::chart::Layout layout(m_scene, m_height, getFontHeight());
        if (isOnLabel && y >= layout.footerTop - layout.footerHeight) {
            m_touch = TOUCH_CURSOR_DOWN;
            m_touchCursor = cursor;
            gui::g_hooks.setFocusCursor(widgetCursor, widgetCursor.widget->data);
        }
    } else if (type == gui::EVENT_TYPE_TOUCH_MOVE) {
        if (abs(x - m_touchX) >= DRAG_THRESHOLD) {
            bool isChart = m_touch == TOUCH_DOWN || m_touch == TOUCH_PINCH_ENDED;
            m_touch = isChart ? TOUCH_CHART : m_touch == TOUCH_CURSOR_DOWN ? TOUCH_CURSOR : m_touch;
        }
        double distance = (x - m_touchX) * pixel;
        if (m_touch == TOUCH_CHART) {
            range.moveTo(m_touchFrom - distance);
            onAxisRangeChanged();
        } else if (m_touch == TOUCH_CURSOR) {
            setCursor(std::clamp(m_touchCursor + distance, range.from, range.to), pixel / 2);
        }
    } else if (type == gui::EVENT_TYPE_TOUCH_UP) {
        if (m_touch == TOUCH_DOWN) {
            int selectedHarmonic = getSelectedHarmonic();
            setCursor(range.getPosition(x + 0.5, m_width), SNAP_DISTANCE * pixel);
            if (getView() == VIEW_HARMONICS && getSelectedHarmonic() == selectedHarmonic) {
                clearCursor();
            }
            gui::g_hooks.setFocusCursor(widgetCursor, widgetCursor.widget->data);
        } else if (m_touch == TOUCH_CURSOR_DOWN) {
            // a tap on the label of the cursor removes it
            clearCursor();
        }
        m_touch = TOUCH_NONE;
    }
}

void ChartSource::startPinch(float x) {
    if (!getResult() || !getMessage().empty()) {
        m_touch = TOUCH_NONE;
        return;
    }
    const AxisRange &range = getAxisRange();
    m_touch = TOUCH_PINCH;
    m_pinchView = getView();
    m_pinchPosition = range.getPosition(x, m_width);
    m_pinchSpan = range.to - range.from;
}

void ChartSource::pinch(float x, float scale) {
    if (m_touch != TOUCH_PINCH || !getResult() || !getMessage().empty() || m_pinchView != getView()) {
        return;
    }
    getAxisRange().setSpan(m_pinchSpan / scale, m_pinchPosition, x / m_width);
    onAxisRangeChanged();
}

void ChartSource::endPinch(int x) {
    m_touch = TOUCH_PINCH_ENDED;
    m_touchX = x;
    m_touchFrom = getAxisRange().from;
}

} // namespace analysis_view
} // namespace eez
