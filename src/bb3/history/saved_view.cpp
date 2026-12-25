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

#include <bb3/history/saved_view.h>

#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <map>

#include <bb3/analysis/spectrum.h>
#include <bb3/analysis/spectrum_limits.h>
#include <bb3/labels-and-colors/labels-and-colors.h>

namespace eez {
namespace history_view {

static const int MAX_COLUMN = 1000;
static const double MAX_NUMBER = 1e15;

bool AnalysisZoom::isOf(double analysedFrom, double analysedTo) const {
    // the ends of the time shown are computed from the width of the chart
    double tolerance = 1e-6 * (to - from);
    return fabs(from - analysedFrom) <= tolerance && fabs(to - analysedTo) <= tolerance;
}

double roundSpan(double span) {
    char text[40];
    snprintf(text, sizeof(text), "%.9g", span);
    return strtod(text, nullptr);
}

////////////////////////////////////////////////////////////////////////////////

// The Writer and the Reader have the same functions, so what is written and what is read is
// listed only once (visitValues).

class Writer {
public:
    std::string text;

    void number(const std::string &name, double value, double, double) {
        // NAN: not set
        if (!isnan(value)) {
            add(name, format(value, 17));
        }
    }
    void number(const std::string &name, float value, double, double) {
        add(name, format(value, 9));
    }
    template <typename T>
    void number(const std::string &name, T value, double, double) {
        add(name, std::to_string((int64_t)value));
    }
    void flag(const std::string &name, bool value) {
        add(name, value ? "1" : "0");
    }
    void name(const std::string &name, const std::string &value) {
        // a line has only one value
        add(name, value.find('\n') == std::string::npos ? value : "");
    }

private:
    void add(const std::string &name, const std::string &value) {
        text += name + "=" + value + "\n";
    }

    static std::string format(double value, int digits) {
        char number[40];
        snprintf(number, sizeof(number), "%.*g", digits, value);
        return number;
    }
};

class Reader {
public:
    explicit Reader(const std::string &text) {
        size_t lineStart = 0;
        while (lineStart < text.size()) {
            size_t lineEnd = std::min(text.find('\n', lineStart), text.size());
            std::string line = text.substr(lineStart, lineEnd - lineStart);
            size_t separator = line.find('=');
            if (separator != std::string::npos) {
                m_values[line.substr(0, separator)] = line.substr(separator + 1);
            }
            lineStart = lineEnd + 1;
        }
    }

    bool isEmpty() const {
        return m_values.empty();
    }

    bool has(const std::string &name) const {
        return m_values.find(name) != m_values.end();
    }

    template <typename T>
    void number(const std::string &name, T &value, double min, double max) {
        auto found = m_values.find(name);
        if (found == m_values.end()) {
            return;
        }
        char *end;
        double number = strtod(found->second.c_str(), &end);
        // (not a NAN)
        if (end != found->second.c_str() && *end == 0 && number >= min && number <= max) {
            value = (T)number;
        }
    }
    void flag(const std::string &name, bool &value) {
        int number = value ? 1 : 0;
        this->number(name, number, 0, 1);
        value = number != 0;
    }
    void name(const std::string &name, std::string &value) {
        auto found = m_values.find(name);
        if (found != m_values.end()) {
            value = found->second;
        }
    }

private:
    std::map<std::string, std::string> m_values;
};

template <typename Visitor>
static void visitTrace(Visitor &visitor, const std::string &name, SavedView::Trace &trace) {
    visitor.name(name, trace.fieldName);
    visitor.name(name + ".source", trace.sourceKey);
    visitor.number(name + ".color", trace.color, 0, labels_and_colors::NUM_COLORS);
    visitor.name(name + ".customColor", trace.customColor);
    visitor.number(name + ".measurements", trace.measurements, 0, UINT32_MAX);
}

template <typename Visitor>
static void visitScale(Visitor &visitor, int i, SavedView::Scale &scale) {
    std::string name = "scale" + std::to_string(i + 1);
    visitor.number(name + ".unit", scale.unit, 0, UINT16_MAX);
    visitor.number(name + ".mode", scale.mode, dlog_file::AXIS_MODE_FULL, dlog_file::AXIS_MODE_FIXED);
    visitor.flag(name + ".includeZero", scale.includeZero);
    visitor.number(name + ".min", scale.min, -FLT_MAX, FLT_MAX);
    visitor.number(name + ".max", scale.max, -FLT_MAX, FLT_MAX);
}

// a text of persist_conf, empty if it is too long
template <typename Visitor, size_t N>
static void visitName(Visitor &visitor, const std::string &name, char (&value)[N]) {
    std::string text = value;
    visitor.name(name, text);
    memset(value, 0, N);
    if (text.size() < N) {
        memcpy(value, text.c_str(), text.size());
    }
}

// the ranges of the settings of the analysis: as in persist_conf.cpp
template <typename Visitor>
static void visitAnalysis(Visitor &visitor, persist_conf::AnalysisView &analysis) {
    visitor.number("analysis.view", analysis.view, 0, 2);
    visitor.flag("analysis.drawerIsOpen", analysis.drawerIsOpen);
    visitor.number("analysis.drawerTab", analysis.drawerTab, 0, 1);
    visitor.number("analysis.window", analysis.window, analysis::WINDOW_RECTANGULAR, analysis::WINDOW_FLAT_TOP);
    visitor.number("analysis.harmonicsMethod", analysis.harmonicsMethod, analysis::HARMONICS_FFT, analysis::HARMONICS_IEC);
    visitor.number("analysis.iecValue", analysis.iecValue, analysis::IEC_HARMONIC, analysis::IEC_GROUP);
    visitor.flag("analysis.iecSmoothing", analysis.iecSmoothing);
    visitor.number("analysis.harmonics", analysis.harmonics, 2, 100);
    visitor.number("analysis.fundamental", analysis.fundamental, 0, 1e6);
    visitor.flag("analysis.thdOfTotal", analysis.thdOfTotal);
    visitor.flag("analysis.linearScale", analysis.linearScale);
    visitor.flag("analysis.logarithmicAxis", analysis.logarithmicAxis);
    visitor.flag("analysis.harmonicsRange", analysis.harmonicsRange);
    visitor.number("analysis.limitClass", analysis.limitClass, analysis::LIMIT_CLASS_NONE, analysis::LIMIT_CLASS_D);
    visitor.number("analysis.liveSampleRate", analysis.liveSampleRate, 1, 1e6);
    visitor.number("analysis.liveTime", analysis.liveTime, 0, 1000);
    visitor.number("analysis.liveAverage", analysis.liveAverage, 0, 7);
    visitName(visitor, "analysis.voltage", analysis.voltageField);
    visitName(visitor, "analysis.voltage.source", analysis.voltageSource);
    visitor.number("analysis.power", analysis.power, 0, 1e6);
    visitor.number("analysis.powerFactor", analysis.powerFactor, 0, 1);
}

template <typename Visitor>
static void visitZoom(Visitor &visitor, AnalysisZoom &zoom) {
    visitor.name("zoom.trace", zoom.fieldName);
    visitor.name("zoom.trace.source", zoom.sourceKey);
    visitor.number("zoom.from", zoom.from, -MAX_NUMBER, MAX_NUMBER);
    visitor.number("zoom.to", zoom.to, -MAX_NUMBER, MAX_NUMBER);
    for (int i = 0; i < AnalysisZoom::NUM_AXES; i++) {
        std::string name = "zoom.axis" + std::to_string(i + 1);
        visitor.flag(name, zoom.axes[i].isSet);
        visitor.number(name + ".from", zoom.axes[i].from, -MAX_NUMBER, MAX_NUMBER);
        visitor.number(name + ".to", zoom.axes[i].to, -MAX_NUMBER, MAX_NUMBER);
    }
    visitor.number("zoom.signalCursor", zoom.signalCursor, 0, MAX_NUMBER);
    visitor.number("zoom.cursorFrequency", zoom.cursorFrequency, 0, MAX_NUMBER);
    visitor.number("zoom.selectedHarmonic", zoom.selectedHarmonic, 0, 100);
}

static const char *const TRACE_NAME = "trace";
static const char *const HIDDEN_TRACE_NAME = "hidden";

static void writeTraces(Writer &writer, const char *name, std::vector<SavedView::Trace> &traces) {
    for (size_t i = 0; i < traces.size(); i++) {
        visitTrace(writer, name + std::to_string(i + 1), traces[i]);
    }
}

static void readTraces(Reader &reader, const char *name, int maxTraces, std::vector<SavedView::Trace> &traces) {
    traces.clear();
    for (int i = 0; reader.has(name + std::to_string(i + 1)) && i < maxTraces; i++) {
        SavedView::Trace trace;
        visitTrace(reader, name + std::to_string(i + 1), trace);
        if (!trace.fieldName.empty()) {
            traces.push_back(trace);
        }
    }
}

// all but the traces and the scales
template <typename Visitor>
static void visitValues(Visitor &visitor, SavedView &view) {
    visitor.number("position", view.position, SavedView::POSITION_ALL, SavedView::POSITION_FIXED);
    visitor.number("start", view.start, -MAX_NUMBER, MAX_NUMBER);
    visitor.number("span", view.span, 0, MAX_NUMBER);
    visitor.number("perDivision", view.perDivision, 0, MAX_NUMBER);
    visitor.number("cursorA", view.cursors[0], -MAX_NUMBER, MAX_NUMBER);
    visitor.number("cursorB", view.cursors[1], -MAX_NUMBER, MAX_NUMBER);
    visitor.number("valueCursor1", view.valueCursors[0], -FLT_MAX, FLT_MAX);
    visitor.number("valueCursor2", view.valueCursors[1], -FLT_MAX, FLT_MAX);
    visitor.name("valueCursor.field", view.valueCursorField);
    visitor.name("valueCursor.source", view.valueCursorSource);
    visitor.number("activeCursor", view.activeCursor, 0, SavedView::NUM_CURSORS - 1);
    visitor.flag("shownMeasured", view.isShownMeasured);
    visitor.flag("channelColors", view.channelColors);
    visitor.flag("overlay", view.isOverlay);
    visitor.flag("drawerIsOpen", view.isDrawerOpen);
    visitor.number("drawerTab", view.drawerTab, 0, 2);
    visitor.number("numColumns", view.numColumns, 0, MAX_COLUMN);
    visitAnalysis(visitor, view.analysis);
    visitZoom(visitor, view.zoom);
}

std::string writeSavedView(const SavedView &view) {
    Writer writer;
    SavedView written = view;
    visitValues(writer, written);
    writeTraces(writer, TRACE_NAME, written.traces);
    writeTraces(writer, HIDDEN_TRACE_NAME, written.hiddenTraces);
    for (size_t i = 0; i < written.scales.size(); i++) {
        visitScale(writer, (int)i, written.scales[i]);
    }
    return writer.text;
}

bool readSavedView(const std::string &text, SavedView &view) {
    Reader reader(text);
    if (reader.isEmpty()) {
        return false;
    }
    visitValues(reader, view);
    readTraces(reader, TRACE_NAME, persist_conf::MAX_HISTORY_TRACES, view.traces);
    readTraces(reader, HIDDEN_TRACE_NAME, MAX_COLUMN, view.hiddenTraces);
    view.scales.clear();
    for (int i = 0; reader.has("scale" + std::to_string(i + 1) + ".unit"); i++) {
        SavedView::Scale scale;
        visitScale(reader, i, scale);
        if (scale.mode != dlog_file::AXIS_MODE_FIXED || scale.min < scale.max) {
            view.scales.push_back(scale);
        }
    }
    return true;
}

} // namespace history_view
} // namespace eez
