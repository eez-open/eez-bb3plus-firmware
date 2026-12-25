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

#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <iterator>

#include <bb3/analysis/spectrum.h>
#include <bb3/history/dlog_view.h>
#include <bb3/labels-and-colors/labels-and-colors.h>

using eez::dlog_file::Edits;

namespace eez {
namespace history_view {

// analysis_view::View
static const uint8_t VIEW_SIGNAL = 0;
static const uint8_t VIEW_SPECTRUM = 1;
static const uint8_t VIEW_HARMONICS = 2;

static const int DRAWER_TAB_MEASURE = 2;

// after the end of every recording
static const double MAX_POSITION = 1e15;

static const int MIN_HARMONICS = 2;
static const int MAX_HARMONICS = 100;

// by their numbers in the file
static const analysis::Window WINDOWS[Edits::NUM_WINDOWS] = {
    analysis::WINDOW_HANN, analysis::WINDOW_FLAT_TOP, analysis::WINDOW_BLACKMAN_HARRIS, analysis::WINDOW_RECTANGULAR
};
static const analysis::HarmonicsMethod METHODS[Edits::NUM_METHODS] = {
    analysis::HARMONICS_FFT, analysis::HARMONICS_SYNCHRONOUS, analysis::HARMONICS_IEC
};
static const analysis::IecValue IEC_VALUES[Edits::NUM_IEC_VALUES] = { analysis::IEC_SUBGROUP, analysis::IEC_GROUP, analysis::IEC_HARMONIC };

template <typename T, size_t N>
static uint8_t findNumber(const T (&values)[N], uint8_t value) {
    return (uint8_t)(std::find(values, values + N, (T)value) - values);
}

uint32_t getDefaultMeasurements(Unit unit) {
    uint32_t measurements = 1u << dlog_file::MEASUREMENT_MEAN | 1u << dlog_file::MEASUREMENT_MIN | 1u << dlog_file::MEASUREMENT_MAX;
    if (unit == UNIT_AMPER || unit == UNIT_WATT) {
        measurements |= 1u << dlog_file::MEASUREMENT_INTEGRAL;
    }
    return measurements;
}

static bool isBit(const dlog_file::Parameters &parameters, int column) {
    return parameters.yAxes[column].dataType == dlog_file::DATA_TYPE_BIT;
}

////////////////////////////////////////////////////////////////////////////////

static SavedView::Trace readTrace(const Edits &edits, int column, const GetPaletteColor &getPaletteColor) {
    SavedView::Trace trace;
    trace.fieldName = std::to_string(column);
    auto found = edits.columns.find(column);
    if (found == edits.columns.end()) {
        return trace;
    }
    const Edits::Column &settings = found->second;
    if (!settings.color.empty()) {
        for (int color = 1; color <= labels_and_colors::NUM_COLORS && trace.color == 0; color++) {
            if (getPaletteColor(color) == settings.color) {
                trace.color = color;
            }
        }
        if (trace.color == 0) {
            trace.customColor = settings.color;
        }
    }
    if (settings.hasMeasurements) {
        trace.measurements = settings.measurements ? settings.measurements : SavedView::NO_MEASUREMENTS;
    }
    return trace;
}

static void readTraces(const Edits &edits, const dlog_file::Parameters &parameters, const GetPaletteColor &getPaletteColor, SavedView &view) {
    std::vector<int> columns;
    for (int column : edits.traces) {
        if (column < parameters.numYAxes) {
            columns.push_back(column);
        }
    }
    for (int column = 0; column < parameters.numYAxes; column++) {
        if (std::find(columns.begin(), columns.end(), column) == columns.end()) {
            columns.push_back(column);
        }
    }
    view.numColumns = parameters.numYAxes;
    view.traces.clear();
    view.hiddenTraces.clear();
    for (int column : columns) {
        SavedView::Trace trace = readTrace(edits, column, getPaletteColor);
        auto settings = edits.columns.find(column);
        if (settings != edits.columns.end() && settings->second.isHidden) {
            view.hiddenTraces.push_back(trace);
        } else if (view.traces.size() < (size_t)persist_conf::MAX_HISTORY_TRACES) {
            view.traces.push_back(trace);
        }
    }
}

static void readScales(const Edits &edits, SavedView &view) {
    view.scales.clear();
    for (const auto &axis : edits.axes) {
        if (axis.unit != Edits::UNIT_BITS) {
            view.scales.push_back({ axis.unit, axis.mode, axis.includeZero, (float)axis.min, (float)axis.max });
        }
    }
}

// -1: the first one that is shown
static std::string getColumnName(int column, const dlog_file::Parameters &parameters, const SavedView &view) {
    if (column >= 0 && column < parameters.numYAxes) {
        return std::to_string(column);
    }
    for (const auto &trace : view.traces) {
        if (!isBit(parameters, atoi(trace.fieldName.c_str()))) {
            return trace.fieldName;
        }
    }
    return "";
}

static void readMarkers(const Edits::Markers &markers, const dlog_file::Parameters &parameters, SavedView &view) {
    for (int i = 0; i < 2; i++) {
        view.cursors[i] = markers.isXShown ? markers.x[i] : NAN;
        view.valueCursors[i] = markers.isYShown ? markers.y[i] : NAN;
    }
    view.valueCursorSource.clear();
    view.valueCursorField = markers.isYShown ? getColumnName(markers.column, parameters, view) : "";
    view.activeCursor = markers.selected > 0 ? markers.selected - 1 : 0;
}

static void readSpectrum(const Edits::Spectrum &spectrum, const dlog_file::Parameters &parameters, SavedView &view) {
    persist_conf::AnalysisView &analysis = view.analysis;
    analysis.view = !spectrum.isShown ? VIEW_SIGNAL : spectrum.isHarmonics ? VIEW_HARMONICS : VIEW_SPECTRUM;
    analysis.window = WINDOWS[spectrum.window];
    analysis.harmonicsMethod = METHODS[spectrum.method];
    analysis.iecValue = IEC_VALUES[spectrum.iecValue];
    analysis.iecSmoothing = spectrum.iecSmoothing;
    analysis.harmonics = (uint8_t)std::clamp((int)spectrum.harmonics, MIN_HARMONICS, MAX_HARMONICS);
    analysis.fundamental = (float)std::max(spectrum.fundamental, 0.0);
    analysis.thdOfTotal = spectrum.thdOfTotal;
    analysis.linearScale = spectrum.isLinearScale;
    analysis.logarithmicAxis = !spectrum.isLinearAxis;
    analysis.harmonicsRange = spectrum.isHarmonicsRange;
    analysis.liveAverage = spectrum.average;
    analysis.limitClass = spectrum.limitClass;
    analysis.power = (float)std::max(spectrum.power, 0.0);
    analysis.powerFactor = (float)std::clamp(spectrum.powerFactor, 0.0, 1.0);
    memset(analysis.voltageSource, 0, sizeof(analysis.voltageSource));
    memset(analysis.voltageField, 0, sizeof(analysis.voltageField));
    if (spectrum.voltageColumn >= 0 && spectrum.voltageColumn < parameters.numYAxes) {
        std::string column = std::to_string(spectrum.voltageColumn);
        memcpy(analysis.voltageField, column.c_str(), column.size());
    }
    view.zoom = AnalysisZoom();
    if (spectrum.isShown || spectrum.column != -1) {
        view.zoom.fieldName = getColumnName(spectrum.column, parameters, view);
    }
}

static void readAnalysis(const Edits::Analysis &analysis, AnalysisZoom &zoom) {
    static_assert(AnalysisZoom::NUM_AXES == Edits::Analysis::NUM_ZOOMS, "AnalysisZoom::NUM_AXES");
    zoom.from = analysis.from;
    zoom.to = analysis.to;
    for (int i = 0; i < AnalysisZoom::NUM_AXES; i++) {
        zoom.axes[i] = { analysis.zooms[i].isSet, analysis.zooms[i].from, analysis.zooms[i].to };
    }
    zoom.signalCursor = analysis.signalCursor;
    zoom.cursorFrequency = analysis.cursorFrequency;
    zoom.selectedHarmonic = std::min((int)analysis.selectedHarmonic, MAX_HARMONICS);
}

bool readDlogView(const Edits &edits, const dlog_file::Parameters &parameters, const GetPaletteColor &getPaletteColor, SavedView &view) {
    if (!edits.hasView) {
        return false;
    }
    if (edits.xSpan > 0) {
        view.position = SavedView::POSITION_FIXED;
        view.span = roundSpan(edits.xSpan);
        // (the start is limited to the recording)
        view.start = isnan(edits.xEnd) ? MAX_POSITION : edits.xEnd - view.span;
    } else {
        view.position = SavedView::POSITION_ALL;
    }
    readTraces(edits, parameters, getPaletteColor, view);
    readScales(edits, view);
    if (edits.options.isSet) {
        view.channelColors = edits.options.channelColors;
        view.isOverlay = !edits.options.lanes;
        view.isShownMeasured = !edits.options.measureMarkers;
    }
    if (edits.markers.isSet) {
        readMarkers(edits.markers, parameters, view);
    }
    if (edits.spectrum.isSet) {
        readSpectrum(edits.spectrum, parameters, view);
    }
    if (edits.analysis.isSet) {
        readAnalysis(edits.analysis, view.zoom);
    }
    if (edits.drawer.isSet) {
        view.isDrawerOpen = edits.drawer.isOpen;
        view.drawerTab = std::min<int>(edits.drawer.tab, DRAWER_TAB_MEASURE);
        view.analysis.drawerIsOpen = edits.drawer.isAnalysisOpen;
        view.analysis.drawerTab = edits.drawer.analysisTab;
    }
    return true;
}

////////////////////////////////////////////////////////////////////////////////

class ViewWriter {
public:
    ViewWriter(const SavedView &view, const dlog_file::Parameters &parameters, const std::vector<FileColumns> &columns,
               const GetPaletteColor &getPaletteColor, Edits &edits)
        : m_view(view), m_parameters(parameters), m_columns(columns), m_getPaletteColor(getPaletteColor), m_edits(edits) {
    }

    void write() {
        m_edits.hasView = true;
        writePosition();
        writeTraces();
        writeScales();
        m_edits.options.isSet = true;
        m_edits.options.channelColors = m_view.channelColors;
        m_edits.options.lanes = !m_view.isOverlay;
        m_edits.options.measureMarkers = !m_view.isShownMeasured;
        writeMarkers();
        // the settings are the ones of the history until the first analysis
        if (!m_view.zoom.fieldName.empty() || m_edits.spectrum.isSet) {
            writeSpectrum();
        }
        if (!m_view.zoom.fieldName.empty()) {
            writeAnalysis();
        }
        m_edits.drawer.isSet = true;
        m_edits.drawer.isOpen = m_view.isDrawerOpen;
        m_edits.drawer.tab = (uint8_t)m_view.drawerTab;
        m_edits.drawer.isAnalysisOpen = m_view.analysis.drawerIsOpen;
        m_edits.drawer.analysisTab = m_view.analysis.drawerTab;
    }

private:
    const SavedView &m_view;
    const dlog_file::Parameters &m_parameters;
    const std::vector<FileColumns> &m_columns;
    const GetPaletteColor &m_getPaletteColor;
    Edits &m_edits;

    FileColumns getColumns(const std::string &fieldName) const {
        size_t index = fieldName.empty() ? m_columns.size() : (size_t)atoi(fieldName.c_str());
        return index < m_columns.size() ? m_columns[index] : FileColumns{ -1, 0 };
    }

    void writePosition() {
        if (m_view.position != SavedView::POSITION_FIXED || m_view.span <= 0) {
            m_edits.xSpan = 0;
            m_edits.xEnd = NAN;
            return;
        }
        // (the ones of the view are rounded)
        double end = m_view.start + m_view.span;
        double maxDifference = 1e-5 * m_view.span;
        if (!(fabs(m_edits.xSpan - m_view.span) < maxDifference && fabs(m_edits.xEnd - end) < maxDifference)) {
            m_edits.xSpan = m_view.span;
            m_edits.xEnd = end;
        }
    }

    void writeTrace(const SavedView::Trace &trace, bool isHidden, std::vector<int> &order) {
        FileColumns columns = getColumns(trace.fieldName);
        for (int column = columns.first; column < columns.first + columns.count; column++) {
            Edits::Column &settings = m_edits.columns[column];
            settings.isHidden = isHidden;
            settings.color = trace.color > 0 ? m_getPaletteColor(trace.color) : trace.customColor;
            // the ones that are shown if nothing is chosen are written too: EEZ Studio shows none then
            uint32_t measurements = trace.measurements;
            if (measurements == 0 && isMeasureShown() && !isBit(m_parameters, column)) {
                measurements = getDefaultMeasurements(m_parameters.yAxes[column].unit);
            }
            settings.hasMeasurements = measurements != 0;
            settings.measurements = measurements & ~SavedView::NO_MEASUREMENTS;
            if (!isHidden) {
                order.push_back(column);
            }
        }
    }

    bool isMeasureShown() const {
        return m_view.isDrawerOpen && m_view.drawerTab == DRAWER_TAB_MEASURE;
    }

    void writeTraces() {
        std::vector<int> order;
        for (const auto &trace : m_view.traces) {
            writeTrace(trace, false, order);
        }
        for (const auto &trace : m_view.hiddenTraces) {
            writeTrace(trace, true, order);
        }
        // the ones that are not shown stay between the same ones
        std::vector<int> shown;
        std::copy_if(m_edits.traces.begin(), m_edits.traces.end(), std::back_inserter(shown), [&](int column) {
            return std::find(order.begin(), order.end(), column) != order.end();
        });
        if (shown == order) {
            return;
        }
        for (int column : m_edits.traces) {
            if (std::find(order.begin(), order.end(), column) == order.end()) {
                order.push_back(column);
            }
        }
        m_edits.traces = order;
    }

    void writeScales() {
        for (int column = 0; column < m_parameters.numYAxes; column++) {
            if (isBit(m_parameters, column)) {
                continue;
            }
            int unit = m_parameters.yAxes[column].unit;
            Edits::Axis &axis = m_edits.getAxis(unit);
            // (there is always one of the unit in the edits then)
            SavedView::Scale scale;
            scale.unit = unit;
            for (const auto &userScale : m_view.scales) {
                if (userScale.unit == unit) {
                    scale = userScale;
                }
            }
            axis.mode = (dlog_file::AxisMode)scale.mode;
            axis.includeZero = scale.includeZero;
            if (axis.mode == dlog_file::AXIS_MODE_FIXED && ((float)axis.min != scale.min || (float)axis.max != scale.max)) {
                axis.min = scale.min;
                axis.max = scale.max;
                axis.hasEntered = false;
            }
        }
    }

    void writeMarkers() {
        Edits::Markers &markers = m_edits.markers;
        markers.isSet = true;
        // the ones that are not shown stay in the file
        markers.isXShown = !isnan(m_view.cursors[0]) || !isnan(m_view.cursors[1]);
        if (markers.isXShown) {
            std::copy(std::begin(m_view.cursors), std::end(m_view.cursors), markers.x);
        }
        markers.isYShown = !isnan(m_view.valueCursors[0]) || !isnan(m_view.valueCursors[1]);
        if (markers.isYShown) {
            std::copy(std::begin(m_view.valueCursors), std::end(m_view.valueCursors), markers.y);
            markers.column = getColumns(m_view.valueCursorField).first;
        }
        int active = m_view.activeCursor;
        double position = active < 2 ? m_view.cursors[active] : m_view.valueCursors[active - 2];
        markers.selected = isnan(position) ? 0 : (uint8_t)(active + 1);
    }

    void writeSpectrum() {
        const persist_conf::AnalysisView &analysis = m_view.analysis;
        Edits::Spectrum &spectrum = m_edits.spectrum;
        spectrum.isSet = true;
        if (!m_view.zoom.fieldName.empty()) {
            spectrum.column = getColumns(m_view.zoom.fieldName).first;
            spectrum.isShown = analysis.view != VIEW_SIGNAL;
        }
        if (analysis.view != VIEW_SIGNAL) {
            spectrum.isHarmonics = analysis.view == VIEW_HARMONICS;
        }
        spectrum.window = findNumber(WINDOWS, analysis.window);
        spectrum.method = findNumber(METHODS, analysis.harmonicsMethod);
        spectrum.iecValue = findNumber(IEC_VALUES, analysis.iecValue);
        spectrum.iecSmoothing = analysis.iecSmoothing;
        spectrum.harmonics = analysis.harmonics;
        spectrum.thdOfTotal = analysis.thdOfTotal;
        spectrum.isLinearScale = analysis.linearScale;
        spectrum.isLinearAxis = !analysis.logarithmicAxis;
        spectrum.isHarmonicsRange = analysis.harmonicsRange;
        spectrum.average = analysis.liveAverage;
        spectrum.limitClass = analysis.limitClass;
        spectrum.voltageColumn = getColumns(analysis.voltageField).first;
        setNumber(spectrum.fundamental, analysis.fundamental);
        setNumber(spectrum.power, analysis.power);
        setNumber(spectrum.powerFactor, analysis.powerFactor);
    }

    // The one in the file can have more digits.
    static void setNumber(double &number, float value) {
        if ((float)number != value) {
            number = value;
        }
    }

    void writeAnalysis() {
        const AnalysisZoom &zoom = m_view.zoom;
        Edits::Analysis &analysis = m_edits.analysis;
        analysis.isSet = true;
        analysis.from = zoom.from;
        analysis.to = zoom.to;
        for (int i = 0; i < AnalysisZoom::NUM_AXES; i++) {
            analysis.zooms[i] = { zoom.axes[i].isSet, zoom.axes[i].from, zoom.axes[i].to };
        }
        analysis.signalCursor = zoom.signalCursor;
        analysis.cursorFrequency = zoom.cursorFrequency;
        analysis.selectedHarmonic = (uint16_t)zoom.selectedHarmonic;
    }
};

std::vector<FileColumns> getFileColumns(int numColumns) {
    std::vector<FileColumns> columns;
    for (int i = 0; i < numColumns; i++) {
        columns.push_back({ i, 1 });
    }
    return columns;
}

void writeDlogView(const SavedView &view, const dlog_file::Parameters &parameters, const std::vector<FileColumns> &columns,
                   const GetPaletteColor &getPaletteColor, Edits &edits) {
    ViewWriter(view, parameters, columns, getPaletteColor, edits).write();
}

} // namespace history_view
} // namespace eez
