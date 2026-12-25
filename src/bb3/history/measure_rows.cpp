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

#include <algorithm>

#include <bb3/analysis/analysis_axes.h>
#include <bb3/history/chart_axes.h>
#include <bb3/history/history_view_internal.h>
#include <bb3/history/measure_rows.h>

using namespace eez::history;
using namespace eez::analysis;

namespace eez {
namespace history_view {

static const char *const NO_VALUE = "---";

// of a difference, a slope and a logarithmic trace
static const int DIGITS = 4;

const dlog_file::Measurement MEASUREMENTS[dlog_file::NUM_MEASUREMENTS] = {
    dlog_file::MEASUREMENT_MEAN,
    dlog_file::MEASUREMENT_RMS,
    dlog_file::MEASUREMENT_AC_RMS,
    dlog_file::MEASUREMENT_MIN,
    dlog_file::MEASUREMENT_MAX,
    dlog_file::MEASUREMENT_PEAK_TO_PEAK,
    dlog_file::MEASUREMENT_INTEGRAL,
    dlog_file::MEASUREMENT_TOP,
    dlog_file::MEASUREMENT_BASE,
    dlog_file::MEASUREMENT_AMPLITUDE,
    dlog_file::MEASUREMENT_OVERSHOOT,
    dlog_file::MEASUREMENT_UNDERSHOOT,
    dlog_file::MEASUREMENT_FREQUENCY,
    dlog_file::MEASUREMENT_PERIOD,
    dlog_file::MEASUREMENT_RISE_TIME,
    dlog_file::MEASUREMENT_FALL_TIME,
    dlog_file::MEASUREMENT_POSITIVE_WIDTH,
    dlog_file::MEASUREMENT_NEGATIVE_WIDTH,
    dlog_file::MEASUREMENT_POSITIVE_DUTY,
    dlog_file::MEASUREMENT_NEGATIVE_DUTY
};

const char *getMeasurementName(dlog_file::Measurement measurement) {
    switch (measurement) {
    case dlog_file::MEASUREMENT_MEAN: return "Mean";
    case dlog_file::MEASUREMENT_RMS: return "RMS";
    case dlog_file::MEASUREMENT_AC_RMS: return "AC RMS";
    case dlog_file::MEASUREMENT_MAX: return "Max";
    case dlog_file::MEASUREMENT_MIN: return "Min";
    case dlog_file::MEASUREMENT_PEAK_TO_PEAK: return "Peak to peak";
    case dlog_file::MEASUREMENT_TOP: return "Top";
    case dlog_file::MEASUREMENT_BASE: return "Base";
    case dlog_file::MEASUREMENT_AMPLITUDE: return "Amplitude";
    case dlog_file::MEASUREMENT_OVERSHOOT: return "Overshoot";
    case dlog_file::MEASUREMENT_UNDERSHOOT: return "Undershoot";
    case dlog_file::MEASUREMENT_FREQUENCY: return "Frequency";
    case dlog_file::MEASUREMENT_PERIOD: return "Period";
    case dlog_file::MEASUREMENT_RISE_TIME: return "Rise time";
    case dlog_file::MEASUREMENT_FALL_TIME: return "Fall time";
    case dlog_file::MEASUREMENT_POSITIVE_WIDTH: return "Positive width";
    case dlog_file::MEASUREMENT_NEGATIVE_WIDTH: return "Negative width";
    case dlog_file::MEASUREMENT_POSITIVE_DUTY: return "Positive duty";
    case dlog_file::MEASUREMENT_NEGATIVE_DUTY: return "Negative duty";
    case dlog_file::MEASUREMENT_INTEGRAL: return "Total";
    default: return "";
    }
}

// with the decimals of the lane, and with more of them if it is so small
static std::string formatTraceLevel(const Trace &trace, double value) {
    if (isNaN(value)) {
        return NO_VALUE;
    }
    if (isLogarithmic(trace)) {
        return formatDigits(value, DIGITS, trace.getUnit());
    }
    return formatMeasured(value, trace.getUnit(), getValueDecimals(getLaneScale(trace.getUnit()).lines, g_numDivisions));
}

// of a current the charge, of a power the energy, of the others e.g. V s
static std::string formatIntegral(const Trace &trace, double integral) {
    static const double HOUR = 3600;
    if (isNaN(integral)) {
        return NO_VALUE;
    }
    Unit unit = trace.getUnit();
    return unit == UNIT_AMPER ? formatTotal(integral / HOUR, UNIT_AMPER_HOUR) :
        unit == UNIT_WATT ? formatTotal(integral / HOUR, UNIT_WATT_HOUR) :
        formatDigits(integral, DIGITS, unit) + (unit == UNIT_NONE ? " s" : "\u00b7s");
}

static std::string formatMeasurement(const Trace &trace, dlog_file::Measurement measurement) {
    static const int PERCENT_DECIMALS = 2;
    double value = getMeasuredValue(trace, measurement);
    switch (measurement) {
    case dlog_file::MEASUREMENT_OVERSHOOT:
    case dlog_file::MEASUREMENT_UNDERSHOOT:
    case dlog_file::MEASUREMENT_POSITIVE_DUTY:
    case dlog_file::MEASUREMENT_NEGATIVE_DUTY:
        return formatPercent(value, PERCENT_DECIMALS);
    case dlog_file::MEASUREMENT_FREQUENCY:
        return formatFrequency(value);
    case dlog_file::MEASUREMENT_RISE_TIME:
    case dlog_file::MEASUREMENT_FALL_TIME:
        return formatEdgeTime(value, trace.samplePeriod);
    case dlog_file::MEASUREMENT_PERIOD:
    case dlog_file::MEASUREMENT_POSITIVE_WIDTH:
    case dlog_file::MEASUREMENT_NEGATIVE_WIDTH:
        return formatInterval(value);
    case dlog_file::MEASUREMENT_INTEGRAL:
        return formatIntegral(trace, value);
    default:
        return formatTraceLevel(trace, value);
    }
}

// the first bit is the first pin
static std::string formatBits(const Trace &trace, double value) {
    if (isNaN(value)) {
        return NO_VALUE;
    }
    std::string text;
    for (int bit = 0; bit < trace.field.info.bits; bit++) {
        text += (int64_t)value >> bit & 1 ? "1" : "0";
    }
    return text;
}

static void addCursorRows(std::vector<MeasureRow> &rows) {
    if (!areBothCursorsSet()) {
        if (isNaN(getCursor(0)) && isNaN(getCursor(1))) {
            rows.push_back({ MeasureRow::HINT, "Tap the chart: A, then B" });
        }
        return;
    }
    rows.push_back({ MeasureRow::VALUE, "B \u2212 A", formatDifference(getCursor(0), getCursor(1)) });
    if (getAxis().isTime()) {
        rows.push_back({ MeasureRow::VALUE, "1 / (B \u2212 A)", formatFrequency(1 / fabs(getCursor(1) - getCursor(0))) });
    }
}

static void addValueCursorRows(std::vector<MeasureRow> &rows, int index) {
    const Trace &trace = *getTrace(index);
    double values[NUM_CURSORS];
    for (int i = 0; i < NUM_CURSORS; i++) {
        values[i] = getValueCursor(i);
        rows.push_back({ MeasureRow::VALUE, "Y" + std::to_string(i + 1), formatTraceLevel(trace, values[i]), index, i });
    }
    rows.push_back({ MeasureRow::VALUE, "Y2 \u2212 Y1", formatTraceLevel(trace, values[1] - values[0]), index });
    if (areBothCursorsSet()) {
        double slope = (getCursorValue(trace, 1) - getCursorValue(trace, 0)) / (toAxisValue(getCursor(1)) - toAxisValue(getCursor(0)));
        const char *axisUnit = getAxis().isTime() ? "s" : getUnitName(getAxis().unit);
        std::string text = isfinite(slope) ? formatDigits(slope, DIGITS, trace.getUnit()) + (*axisUnit ? std::string("/") + axisUnit : "") : NO_VALUE;
        rows.push_back({ MeasureRow::VALUE, "Slope A \u2013 B", text, index });
    }
}

static void addTraceRows(std::vector<MeasureRow> &rows, int index) {
    const Trace &trace = *getTrace(index);
    rows.push_back({ MeasureRow::HEADING, trace.isKnown ? trace.field.getName() : trace.fieldName, "", index });
    if (!trace.isKnown) {
        return;
    }
    uint32_t measurements = getMeasurements(trace);
    for (dlog_file::Measurement measurement : MEASUREMENTS) {
        if (measurements >> measurement & 1) {
            rows.push_back({ MeasureRow::VALUE, getMeasurementName(measurement), formatMeasurement(trace, measurement), index });
        }
    }
    if (!isNaN(getCursor(0)) || !isNaN(getCursor(1))) {
        double values[NUM_CURSORS];
        for (int i = 0; i < NUM_CURSORS; i++) {
            values[i] = getCursorValue(trace, i);
            if (!isNaN(getCursor(i))) {
                rows.push_back({ MeasureRow::VALUE, i == 0 ? "At A" : "At B",
                                 trace.isBits() ? formatBits(trace, values[i]) : formatTraceLevel(trace, values[i]), index });
            }
        }
        if (areBothCursorsSet() && !trace.isBits()) {
            rows.push_back({ MeasureRow::VALUE, "At B \u2212 at A", formatTraceLevel(trace, values[1] - values[0]), index });
        }
    }
    if (index == getValueCursorTrace()) {
        addValueCursorRows(rows, index);
    }
}

std::vector<MeasureRow> makeMeasureRows() {
    std::vector<MeasureRow> rows;
    addCursorRows(rows);
    for (int index = 0; index < (int)getTraces().size(); index++) {
        addTraceRows(rows, index);
    }
    return rows;
}

} // namespace history_view
} // namespace eez
