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

// The GUI of the page "analysis": the data and the actions. What the page shows is in
// analysis_view.cpp.

#include <eez/conf-internal.h>

#include <math.h>
#include <stdio.h>

#include <algorithm>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

#include <bb3/firmware.h>
#include <bb3/analysis/analysis_view.h>
#include <bb3/analysis/analysis_view_gui.h>
#include <bb3/analysis/live_samples.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/data.h>
#include <bb3/gui/document.h>
#include <bb3/gui/keypad.h>
#include <bb3/history/chart_axes.h>

namespace eez {
namespace gui {

using namespace eez::analysis;
using namespace eez::analysis_view;

// a note is wrapped to the width of the drawer
static const size_t MAX_NOTE_LENGTH = 28;

static const int VISIBLE_HARMONICS = 8;

static const float MIN_FUNDAMENTAL = 0.1f;
static const float MAX_FUNDAMENTAL = 1e6f;

// what is entered, of the current without a voltage
static const float MIN_POWER = 0.001f;
static const float MAX_POWER = 1e6f;
static const float MIN_POWER_FACTOR = 0.001f;

static Value makeText(const std::string &text, uint32_t id) {
    return Value::makeStringRef(text.c_str(), -1, id);
}

////////////////////////////////////////////////////////////////////////////////
// Opening the page, from the history page

bool canAnalyzeTrace(int traceIndex) {
    const history_view::Trace *trace = history_view::getTrace(traceIndex);
    return trace && canAnalyze(*trace);
}

// the indexes of the traces of the history page
static std::vector<int> getAnalyzableTraces() {
    std::vector<int> indexes;
    const auto &traces = history_view::getTraces();
    for (size_t i = 0; i < traces.size(); i++) {
        if (canAnalyze(traces[i])) {
            indexes.push_back((int)i);
        }
    }
    return indexes;
}

static bool isAnalysedTrace(int traceIndex) {
    const history_view::Trace *trace = history_view::getTrace(traceIndex);
    return trace && trace->sourceKey == getTrace().sourceKey && trace->fieldName == getTrace().fieldName;
}

void data_history_can_analyze(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = !getAnalyzableTraces().empty();
    }
}

// its choices are shown, -1: none
static int g_shownSetting = -1;
// it is always the first one
static const int SETTING_TRACE = 0;

// of the check of the limits, instead of the table of the harmonics
static bool g_areLimitDetailsShown;

static void hideChoices() {
    g_shownSetting = -1;
    g_areLimitDetailsShown = false;
}

static void showAnalysis(int traceIndex) {
    hideChoices();
    // one that was left open in another place shows another trace
    if (isPageOnStack(PAGE_ID_ANALYSIS)) {
        removePageFromStack(PAGE_ID_ANALYSIS);
    }
    open(traceIndex);
    pushPage(PAGE_ID_ANALYSIS);
}

// the trace analysed the last time if it is still there
void action_show_analysis() {
    popPage();
    std::vector<int> indexes = getAnalyzableTraces();
    if (!indexes.empty()) {
        auto it = std::find_if(indexes.begin(), indexes.end(), isLastTrace);
        showAnalysis(it != indexes.end() ? *it : indexes[0]);
    }
}

void showTraceAnalysis(int traceIndex) {
    if (canAnalyzeTrace(traceIndex)) {
        showAnalysis(traceIndex);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The chart and the bar

// the chart, or the message with the button Live
void data_analysis_is_live_offered(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        update();
        value = isLiveOffered() ? 1 : 0;
    }
}

void data_analysis_message(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(getMessage(), 0x6a11c00e);
    }
}

void data_analysis_chart(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(getChartSource(widgetCursor), VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_ENCODER_INCREMENT) {
        moveCursor(value.getInt());
        value = Value(true, VALUE_TYPE_BOOLEAN);
    } else if (operation == DATA_OPERATION_EDIT) {
        value = Value(true, VALUE_TYPE_BOOLEAN);
    }
}

void data_analysis_trace_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(getTrace().name, 0x6a11c001);
    } else if (operation == DATA_OPERATION_GET_COLOR) {
        value = Value(getTraceColor(), VALUE_TYPE_UINT16);
    }
}

// "7/16", of the peak hold only "40"
static std::string getAverageText(const Result &result) {
    const Average &average = getAverage(getSettings().liveAverage);
    std::string text = std::to_string(result.averageCount);
    return average.mode == AVERAGE_PEAK_HOLD ? text : text + "/" + std::to_string(average.count);
}

// "16 kSPS · 20 000 samples · 1.250 s", "16 kSPS · 262 144 of 500 000 · 16.4 s", "Live · 16 kSPS · 1.000 s",
// "Live · 16 kSPS · 1.000 s · avg 7/16"
void data_analysis_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Result *result = getValuesResult();
        if (!result) {
            value = "";
            return;
        }
        const history::Samples &samples = result->signal->samples;
        size_t count = getView() == VIEW_SIGNAL || !result->hasSpectrum ? samples.values.size() : result->spectrum.numUsedSamples;
        static const std::string SEPARATOR = " \u00b7 ";
        std::string text = !isLive() ? "" : (isHeld() ? "Hold" : "Live") + SEPARATOR;
        text += formatSampleRate(1 / samples.period) + SEPARATOR;
        if (!isLive()) {
            // (there is no place for more)
            text += formatCount(count) + (count < samples.numInRange ? " of " + formatCount(samples.numInRange) : " samples") + SEPARATOR;
        }
        text += formatInterval((double)count * samples.period);
        if (getView() != VIEW_SIGNAL && result->averageCount > 0) {
            bool isPeakHold = getAverage(getSettings().liveAverage).mode == AVERAGE_PEAK_HOLD;
            text += SEPARATOR + (isPeakHold ? "peak hold " : "avg ") + getAverageText(*result);
        }
        value = makeText(text, 0x6a11c002);
    }
}

void data_analysis_view(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)getView();
    }
}

void action_analysis_show_signal() {
    setView(VIEW_SIGNAL);
}

void action_analysis_show_spectrum() {
    setView(VIEW_SPECTRUM);
}

void action_analysis_show_harmonics() {
    setView(VIEW_HARMONICS);
}

void data_analysis_can_zoom_in(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = canZoomIn();
    }
}

void data_analysis_can_zoom_out(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = canZoomOut();
    }
}

void action_analysis_zoom_in() {
    zoom(0.5);
}

void action_analysis_zoom_out() {
    zoom(2);
}

////////////////////////////////////////////////////////////////////////////////
// Live

void data_analysis_is_live(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isLive();
    }
}

void data_analysis_can_be_live(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = canBeLive();
    }
}

void data_analysis_is_held(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isHeld();
    }
}

void action_analysis_show_range() {
    // live there are other settings
    hideChoices();
    setLive(false);
}

void action_analysis_show_live() {
    hideChoices();
    setLive(true);
}

void action_analysis_toggle_hold() {
    setHeld(!isHeld());
}

////////////////////////////////////////////////////////////////////////////////
// The menu

void action_analysis_show_menu() {
    pushPage(PAGE_ID_ANALYSIS_MENU);
}

void data_analysis_can_save(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = canSave();
    }
}

void action_analysis_save() {
    popPage();
    save();
}

void data_analysis_can_save_spectrum(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = canSaveSpectrum();
    }
}

void action_analysis_save_spectrum() {
    popPage();
    saveSpectrum();
}

// opens its choices in the drawer
void action_analysis_choose_trace() {
    popPage();
    auto settings = getSettings();
    settings.drawerIsOpen = true;
    settings.drawerTab = DRAWER_TAB_SETUP;
    setSettings(settings);
    g_shownSetting = SETTING_TRACE;
}

void data_analysis_can_restart_average(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = canRestartAverage();
    }
}

void action_analysis_restart_average() {
    popPage();
    restartAverage();
}

////////////////////////////////////////////////////////////////////////////////
// The drawer

void data_analysis_is_drawer_open(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getSettings().drawerIsOpen;
    }
}

void action_analysis_toggle_drawer() {
    auto settings = getSettings();
    settings.drawerIsOpen = !settings.drawerIsOpen;
    setSettings(settings);
}

void data_analysis_drawer_tab(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)getSettings().drawerTab;
    }
}

static void setDrawerTab(DrawerTab tab) {
    hideChoices();
    auto settings = getSettings();
    settings.drawerTab = tab;
    setSettings(settings);
}

void action_analysis_show_values() {
    setDrawerTab(DRAWER_TAB_VALUES);
}

void action_analysis_show_setup() {
    setDrawerTab(DRAWER_TAB_SETUP);
}

enum DrawerContent {
    DRAWER_CONTENT_VALUES,
    DRAWER_CONTENT_HARMONICS,
    DRAWER_CONTENT_SETTINGS,
    DRAWER_CONTENT_CHOICES,
    // the harmonics with their limits
    DRAWER_CONTENT_LIMITS,
    // the values below a header that goes back to the limits
    DRAWER_CONTENT_LIMIT_DETAILS
};

static const SpectrumResult *getSpectrum() {
    const Result *result = getValuesResult();
    return result && result->hasSpectrum ? &result->spectrum : nullptr;
}

static int getNumHarmonics() {
    return getSpectrum() ? getValuesResult()->getNumHarmonics() : 0;
}

static DrawerContent getDrawerContent() {
    if (getSettings().drawerTab == DRAWER_TAB_SETUP) {
        return g_shownSetting == -1 ? DRAWER_CONTENT_SETTINGS : DRAWER_CONTENT_CHOICES;
    }
    if (getView() != VIEW_HARMONICS || getNumHarmonics() == 0) {
        return DRAWER_CONTENT_VALUES;
    }
    const LimitCheck *check = getValuesLimitCheck();
    if (!check) {
        return DRAWER_CONTENT_HARMONICS;
    }
    // without limits: why there are none
    if (check->verdict == LIMIT_VERDICT_NONE) {
        return DRAWER_CONTENT_VALUES;
    }
    return g_areLimitDetailsShown ? DRAWER_CONTENT_LIMIT_DETAILS : DRAWER_CONTENT_LIMITS;
}

void data_analysis_drawer_content(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)getDrawerContent();
    }
}

////////////////////////////////////////////////////////////////////////////////
// The values

enum RowKind {
    ROW_VALUE,
    ROW_HEADING,
    // only the name, in the color of a warning
    ROW_NOTE,
    // only the name
    ROW_TEXT
};

struct Row {
    RowKind kind;
    std::string name;
    std::string value = "";
};

static void addNote(std::vector<Row> &rows, const std::string &text, RowKind kind = ROW_NOTE) {
    for (const auto &line : wrapText(text, MAX_NOTE_LENGTH)) {
        rows.push_back({ kind, line });
    }
}

// The decimals that all the values of the signal have.
static int getDecimals(const Measurements &measurements) {
    return getMeasuredDecimals(std::max(fabs(measurements.min), fabs(measurements.max)));
}

// count: the newest ones of the samples that are used
static void addSampleRows(std::vector<Row> &rows, const history::Samples &samples, size_t count) {
    static const int TIME_DECIMALS = 3;
    double length = (double)count * samples.period;
    double start = samples.time + (double)samples.values.size() * samples.period - length;
    rows.push_back({ ROW_HEADING, "SAMPLES" });
    // the period of a stream can't change while it is recorded
    if (isLive() && 1 / samples.period < 0.99 * getLiveSampleRate() && !dlog_record::isIdle()) {
        addNote(rows, "The recording sets the sample rate");
    }
    rows.push_back({ ROW_VALUE, "Sample rate", formatSampleRate(1 / samples.period) });
    bool isSignal = getView() == VIEW_SIGNAL;
    if (!isLive()) {
        rows.push_back({ ROW_VALUE, "In the range", formatCount(samples.numInRange) });
        if (count < samples.numInRange) {
            addNote(rows, isSignal ? "The values are of all of them, the chart is of the longest part without a gap:"
                                   : "The newest ones of the longest part without a gap are used:");
        }
    }
    rows.push_back({ ROW_VALUE, isSignal ? "In the chart" : "Used", formatCount(count) });
    rows.push_back({ ROW_VALUE, "Start", history_view::formatTime(start, TIME_DECIMALS) });
    rows.push_back({ ROW_VALUE, "Length", formatInterval(length) });
}

static void addPowerRows(std::vector<Row> &rows, const Result &result) {
    if (getVoltageName().empty() || !result.hasSpectrum) {
        return;
    }
    const SpectrumPower &power = result.spectrum.power;
    rows.push_back({ ROW_HEADING, "POWER" });
    if (!power.isKnown) {
        addNote(rows, "The voltage has no samples at this time");
        return;
    }
    auto format = [](double value, Unit unit) { return formatMeasured(value, unit, getMeasuredDecimals(fabs(value))); };
    char powerFactor[32];
    snprintf(powerFactor, sizeof(powerFactor), "%.3f", power.powerFactor);
    rows.push_back({ ROW_VALUE, "Active power", format(power.active, UNIT_WATT) });
    rows.push_back({ ROW_VALUE, "Voltage RMS", format(power.voltageRms, UNIT_VOLT) });
    rows.push_back({ ROW_VALUE, "Current RMS", format(power.currentRms, UNIT_AMPER) });
    rows.push_back({ ROW_VALUE, "Power factor", isNaN(power.powerFactor) ? "---" : powerFactor });
}

static void addSignalRows(std::vector<Row> &rows, const Result &result) {
    const Signal &signal = *result.signal;
    const Measurements &m = isLive() ? signal.measurements : getMeasurements();
    Unit unit = getTrace().unit;
    int decimals = getDecimals(isNaN(m.mean) ? signal.measurements : m);
    double period = signal.samples.period;
    auto format = [&](double value) { return formatMeasured(value, unit, decimals); };

    double cursor = getCursor();
    if (!isNaN(cursor)) {
        size_t index = std::min((size_t)(cursor / period), signal.samples.values.size() - 1);
        rows.push_back({ ROW_HEADING, "CURSOR" });
        rows.push_back({ ROW_VALUE, "Time", formatTimeFromStart((double)index * period, period, signal.getLength()) });
        rows.push_back({ ROW_VALUE, "Value", format(signal.samples.values[index]) });
        rows.push_back({ ROW_HEADING, "SIGNAL" });
    }
    rows.push_back({ ROW_VALUE, "Mean", format(m.mean) });
    rows.push_back({ ROW_VALUE, "RMS", format(m.rms) });
    rows.push_back({ ROW_VALUE, "AC RMS", format(m.acRms) });
    rows.push_back({ ROW_VALUE, "Min", format(m.min) });
    rows.push_back({ ROW_VALUE, "Max", format(m.max) });
    rows.push_back({ ROW_VALUE, "Peak to peak", format(m.max - m.min) });
    addPowerRows(rows, result);
    rows.push_back({ ROW_HEADING, "TIME" });
    rows.push_back({ ROW_VALUE, "Frequency", formatFrequency(m.frequency) });
    rows.push_back({ ROW_VALUE, "Period", formatInterval(m.period) });
    rows.push_back({ ROW_VALUE, "Rise time", formatEdgeTime(m.riseTime, period) });
    rows.push_back({ ROW_VALUE, "Fall time", formatEdgeTime(m.fallTime, period) });
    rows.push_back({ ROW_VALUE, "Positive width", formatInterval(m.positiveWidth) });
    rows.push_back({ ROW_VALUE, "Negative width", formatInterval(m.negativeWidth) });
    rows.push_back({ ROW_VALUE, "Positive duty", formatPercent(m.positiveDuty, 2) });
    rows.push_back({ ROW_VALUE, "Negative duty", formatPercent(m.negativeDuty, 2) });
    rows.push_back({ ROW_HEADING, "LEVELS" });
    rows.push_back({ ROW_VALUE, "Top", format(m.top) });
    rows.push_back({ ROW_VALUE, "Base", format(m.base) });
    rows.push_back({ ROW_VALUE, "Amplitude", format(m.amplitude) });
    rows.push_back({ ROW_VALUE, "Overshoot", formatPercent(m.overshoot, 2) });
    rows.push_back({ ROW_VALUE, "Undershoot", formatPercent(m.undershoot, 2) });
    addSampleRows(rows, signal.samples, signal.samples.values.size());
}

static const char *getThdName() {
    return getSettings().thdOfTotal ? "THD-R" : "THD";
}

static std::string formatThd(double thd) {
    return formatPercent(getSettings().thdOfTotal ? getThdOfTotal(thd) : thd, 3);
}

static void addSpectrumRows(std::vector<Row> &rows, const Result &result) {
    const SpectrumResult &spectrum = result.spectrum;
    Unit unit = getTrace().unit;
    int decimals = getDecimals(result.signal->measurements);
    auto format = [&](double value) { return formatMeasured(value, unit, decimals); };
    const Harmonic *fundamental = result.getHarmonic(1);

    if (!isNaN(getCursorFrequency())) {
        double rms = getCursorRms(result);
        int number = getSelectedHarmonic();
        rows.push_back({ ROW_HEADING, number > 0 ? "CURSOR: H" + std::to_string(number) : "CURSOR" });
        rows.push_back({ ROW_VALUE, "Frequency", formatFrequency(getCursorFrequency()) });
        rows.push_back({ ROW_VALUE, "RMS", format(rms) });
        if (fundamental) {
            rows.push_back({ ROW_VALUE, "Of H1", formatPercent(rms / fundamental->rms * 100, 2) });
            if (rms > 0) {
                rows.push_back({ ROW_VALUE, "", formatDecibels(getDecibels(rms, fundamental->rms)) + " dB" });
            }
        }
        rows.push_back({ ROW_HEADING, "SPECTRUM" });
    }
    addNote(rows, spectrum.warning);
    rows.push_back({ ROW_VALUE, "Fundamental", formatFrequency(spectrum.fundamental) });
    rows.push_back({ ROW_VALUE, "H1 RMS", format(fundamental ? fundamental->rms : NAN) });
    rows.push_back({ ROW_VALUE, getThdName(), formatThd(spectrum.thd) });
    rows.push_back({ ROW_VALUE, std::string(getThdName()) + "+N", formatThd(spectrum.thdN) });
    rows.push_back({ ROW_VALUE, "DC", format(spectrum.dc) });
    rows.push_back({ ROW_VALUE, "AC RMS", format(spectrum.acRms) });
    if (result.averageCount > 0) {
        const Average &average = getAverage(getSettings().liveAverage);
        rows.push_back({ ROW_VALUE, average.mode == AVERAGE_PEAK_HOLD ? "Peak hold" : "Average", getAverageText(result) });
    }
    addPowerRows(rows, result);
    addSampleRows(rows, result.signal->samples, spectrum.numUsedSamples);
    rows.push_back({ ROW_VALUE, "Resolution", formatFrequency(spectrum.resolution) });
}

static const char *getVerdictName(LimitVerdict verdict) {
    switch (verdict) {
    case LIMIT_VERDICT_PASS: return "PASS";
    case LIMIT_VERDICT_FAIL: return "FAIL";
    case LIMIT_VERDICT_INCOMPLETE: return "INCOMPLETE";
    default: return "---";
    }
}

// "H5, 88.2 %"
static std::string getWorstText(const LimitCheck &check) {
    if (check.worst < 0) {
        return "---";
    }
    const HarmonicLimit &worst = check.harmonics[check.worst];
    return "H" + std::to_string(worst.number) + ", " + formatPercent(worst.percent, 1);
}

static void addLimitRows(std::vector<Row> &rows, const Result &result, const LimitCheck &check) {
    static const int THRESHOLD_DECIMALS = 4;
    auto format = [](double value) { return formatMeasured(value, UNIT_AMPER, getMeasuredDecimals(fabs(value))); };
    rows.push_back({ ROW_VALUE, "Result", getVerdictName(check.verdict) });
    addNote(rows, check.basis, ROW_TEXT);
    addNote(rows, check.reason);
    if (check.verdict != LIMIT_VERDICT_NONE) {
        rows.push_back({ ROW_VALUE, "Worst", getWorstText(check) });
        if (check.worst >= 0 && !isNaN(check.harmonics[check.worst].maxPercent)) {
            rows.push_back({ ROW_VALUE, "Its highest", formatPercent(check.harmonics[check.worst].maxPercent, 1) });
        }
        if (!isNaN(check.pohc)) {
            rows.push_back({ ROW_VALUE, "POHC", format(check.pohc) });
            rows.push_back({ ROW_VALUE, "POHC limit", format(check.pohcLimit) });
        }
        rows.push_back({ ROW_VALUE, "Ignored below", formatMeasured(check.threshold, UNIT_AMPER, THRESHOLD_DECIMALS) });
    }
    addPowerRows(rows, result);
    rows.push_back({ ROW_HEADING, "NOTES" });
    for (const auto &note : check.notes) {
        addNote(rows, note);
    }
    addNote(rows, "A check before a test, not a certified one.", ROW_TEXT);
}

static const std::vector<Row> &getRows() {
    static std::vector<Row> g_rows;
    static uint32_t g_shownRevision;
    static bool g_isLimitsShown;
    // (it depends on what is shown, not only on the revision)
    DrawerContent content = getDrawerContent();
    bool isLimitsShown = getView() == VIEW_HARMONICS && getNumHarmonics() > 0 && (content == DRAWER_CONTENT_VALUES || content == DRAWER_CONTENT_LIMIT_DETAILS);
    if (g_shownRevision != getRevision() || g_isLimitsShown != isLimitsShown) {
        g_shownRevision = getRevision();
        g_isLimitsShown = isLimitsShown;
        g_rows.clear();
        const Result *result = getValuesResult();
        if (isLimitsShown) {
            addLimitRows(g_rows, *result, *getValuesLimitCheck());
        } else if (result && getView() == VIEW_SIGNAL) {
            addSignalRows(g_rows, *result);
        } else if (result && result->hasSpectrum) {
            addSpectrumRows(g_rows, *result);
        } else if (result) {
            addSampleRows(g_rows, result->signal->samples, result->signal->samples.values.size());
        }
    }
    return g_rows;
}

static const Row *getRow(const WidgetCursor &widgetCursor) {
    const auto &rows = getRows();
    return widgetCursor.cursor >= 0 && widgetCursor.cursor < (int)rows.size() ? &rows[widgetCursor.cursor] : nullptr;
}

void data_analysis_values(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = (int)getRows().size();
    }
}

void data_analysis_value_kind(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Row *row = getRow(widgetCursor);
        value = row ? (int)row->kind : (int)ROW_NOTE;
    }
}

void data_analysis_value_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Row *row = getRow(widgetCursor);
        value = row ? makeText(row->name, 0x6a11c003) : Value("");
    }
}

void data_analysis_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Row *row = getRow(widgetCursor);
        value = row ? makeText(row->value, 0x6a11c004) : Value("");
    }
}

////////////////////////////////////////////////////////////////////////////////
// The harmonics

void data_analysis_thd_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getThdName();
    }
}

void data_analysis_thd(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const SpectrumResult *spectrum = getSpectrum();
        value = makeText(formatThd(spectrum ? spectrum->thd : NAN), 0x6a11c005);
    }
}

void data_analysis_fundamental(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const SpectrumResult *spectrum = getSpectrum();
        value = makeText(formatFrequency(spectrum ? spectrum->fundamental : NAN), 0x6a11c006);
    }
}

static int g_harmonicsPosition;
// the selected one is scrolled into view when it changes
static int g_visibleHarmonic;

static void setHarmonicsPosition(int position) {
    g_harmonicsPosition = std::max(std::min(position, getNumHarmonics() - VISIBLE_HARMONICS), 0);
}

static int getHarmonicsPosition() {
    int selected = getSelectedHarmonic();
    if (selected != g_visibleHarmonic) {
        g_visibleHarmonic = selected;
        int row = selected - 1;
        if (selected > 0 && row < g_harmonicsPosition) {
            g_harmonicsPosition = row;
        } else if (row >= g_harmonicsPosition + VISIBLE_HARMONICS) {
            g_harmonicsPosition = row - VISIBLE_HARMONICS + 1;
        }
    }
    setHarmonicsPosition(g_harmonicsPosition);
    return g_harmonicsPosition;
}

void data_analysis_harmonics(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = getNumHarmonics();
    } else if (operation == DATA_OPERATION_SCROLL_GET_SIZE) {
        value = Value(getNumHarmonics(), VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_SCROLL_GET_POSITION) {
        value = Value(getHarmonicsPosition(), VALUE_TYPE_UINT32);
    } else if (operation == DATA_OPERATION_SCROLL_SET_POSITION) {
        setHarmonicsPosition((int)value.getUInt32());
    } else if (operation == DATA_OPERATION_SCROLL_GET_POSITION_INCREMENT) {
        value = 1;
    } else if (operation == DATA_OPERATION_SCROLL_GET_PAGE_SIZE) {
        value = VISIBLE_HARMONICS;
    }
}

static const Harmonic *getRowHarmonic(const WidgetCursor &widgetCursor) {
    return widgetCursor.cursor >= 0 && widgetCursor.cursor < getNumHarmonics() ? &getSpectrum()->harmonics[widgetCursor.cursor] : nullptr;
}

void data_analysis_harmonic_is_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = widgetCursor.cursor + 1 == getSelectedHarmonic() ? 1 : 0;
    }
}

void data_analysis_harmonic_number(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = widgetCursor.cursor + 1;
    }
}

void data_analysis_harmonic_level_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = areHarmonicsInDecibels() ? "dBc" : "% of H1";
    }
}

void data_analysis_harmonic_level(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Harmonic *harmonic = getRowHarmonic(widgetCursor);
        if (harmonic && areHarmonicsInDecibels()) {
            value = makeText(formatDecibels(getHarmonicDecibels(*harmonic)), 0x6a11c007);
        } else if (harmonic && !isNaN(harmonic->percent)) {
            char text[32];
            snprintf(text, sizeof(text), "%.2f", harmonic->percent);
            value = makeText(text, 0x6a11c007);
        } else {
            value = "---";
        }
    }
}

void data_analysis_rms_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(std::string("RMS, ") + getUnitName(getTrace().unit), 0x6a11c008);
    }
}

void data_analysis_harmonic_rms(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Harmonic *harmonic = getRowHarmonic(widgetCursor);
        const Harmonic *fundamental = harmonic ? getValuesResult()->getHarmonic(1) : nullptr;
        if (fundamental && !isNaN(harmonic->rms)) {
            // all with the same decimals: five digits of the largest one, or four beside the limits
            static const int MAX_DECIMALS = 6;
            int digits = getDrawerContent() == DRAWER_CONTENT_LIMITS ? 4 : 5;
            int decimals = fundamental->rms > 0 ? std::clamp(digits - 1 - (int)floor(log10(fundamental->rms)), 0, MAX_DECIMALS) : 0;
            value = makeText(history::formatValue(harmonic->rms, UNIT_NONE, decimals), 0x6a11c009);
        } else {
            value = "---";
        }
    }
}

void data_analysis_harmonic_limit(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static const int LIMIT_DECIMALS = 4;
        const HarmonicLimit *limit = getHarmonicLimit(getValuesLimitCheck(), widgetCursor.cursor + 1);
        value = limit ? makeText(history::formatValue(limit->limit, UNIT_NONE, LIMIT_DECIMALS), 0x6a11c00f) : Value("---");
    }
}

void data_analysis_harmonic_limit_percent(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const HarmonicLimit *limit = getHarmonicLimit(getValuesLimitCheck(), widgetCursor.cursor + 1);
    if (operation == DATA_OPERATION_GET) {
        value = limit ? makeText(formatPercent(limit->percent, 0), 0x6a11c010) : Value("---");
    } else if (operation == DATA_OPERATION_GET_COLOR && limit && limit->number != getSelectedHarmonic()) {
        if (limit->status == LIMIT_STATUS_FAIL) {
            value = Value(COLOR_ID_ERROR, VALUE_TYPE_UINT16);
        } else if (limit->status == LIMIT_STATUS_ALLOWED) {
            value = Value(COLOR_ID_WARNING, VALUE_TYPE_UINT16);
        } else if (limit->status == LIMIT_STATUS_DISREGARDED) {
            value = Value(COLOR_ID_FG_MUTED, VALUE_TYPE_UINT16);
        }
    }
}

// "Class A"
void data_analysis_limit_class(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static const char *NAMES[] = { "", "A", "B", "C", "D" };
        value = makeText(std::string("Class ") + NAMES[getSettings().limitClass], 0x6a11c011);
    }
}

void data_analysis_limit_verdict(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const LimitCheck *check = getValuesLimitCheck();
    LimitVerdict verdict = check ? check->verdict : LIMIT_VERDICT_NONE;
    if (operation == DATA_OPERATION_GET) {
        value = getVerdictName(verdict);
    } else if (operation == DATA_OPERATION_GET_COLOR && verdict != LIMIT_VERDICT_NONE) {
        value = Value(verdict == LIMIT_VERDICT_PASS ? COLOR_ID_ON : verdict == LIMIT_VERDICT_FAIL ? COLOR_ID_ERROR : COLOR_ID_WARNING, VALUE_TYPE_UINT16);
    }
}

void data_analysis_limit_worst(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const LimitCheck *check = getValuesLimitCheck();
        value = check ? makeText(getWorstText(*check), 0x6a11c012) : Value("");
    }
}

void action_analysis_toggle_limit_details() {
    g_areLimitDetailsShown = !g_areLimitDetailsShown;
}

void data_analysis_harmonic_phase(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const Harmonic *harmonic = getRowHarmonic(widgetCursor);
        if (harmonic && !isNaN(harmonic->phase)) {
            char text[32];
            double phase = round(harmonic->phase);
            // no "-0" and no "-180"
            snprintf(text, sizeof(text), "%.0f\u00b0", phase == 0 ? 0 : phase == -180 ? 180 : phase);
            value = makeText(text, 0x6a11c00a);
        } else {
            value = "---";
        }
    }
}

void action_analysis_select_harmonic() {
    int number = getFoundWidgetAtDown().cursor + 1;
    if (number == getSelectedHarmonic()) {
        clearCursor();
    } else {
        selectHarmonic(number);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The setup: a tap on a setting shows its choices in the drawer, so that the chart is seen
// while they are tried.

struct Choice {
    std::string name;
    std::string description;
    bool isSelected;
    std::function<void()> select;
};

struct Setting {
    const char *name;
    std::vector<Choice> (*getChoices)();
    bool (*isShown)();
};

template<typename T>
static Choice makeChoice(const std::string &name, const std::string &description, T persist_conf::AnalysisView::*member, double number) {
    T value = (T)number;
    return { name, description, getSettings().*member == value, [member, value] {
        auto settings = getSettings();
        settings.*member = value;
        setSettings(settings);
    } };
}

static std::vector<Choice> getTraceChoices() {
    std::vector<Choice> choices;
    for (int index : getAnalyzableTraces()) {
        const history_view::Trace *trace = history_view::getTrace(index);
        choices.push_back({ trace->field.fieldLabel, trace->field.sourceName, isAnalysedTrace(index), [index] {
            if (!isAnalysedTrace(index)) {
                setTrace(index);
            }
        } });
    }
    return choices;
}

static std::vector<Choice> getVoltageChoices() {
    std::vector<Choice> choices = { { "None", "Without the power", getVoltageName().empty(), [] { setVoltage(-1); } } };
    const auto &traces = history_view::getTraces();
    for (int index = 0; index < (int)traces.size(); index++) {
        if (canBeVoltage(traces[index])) {
            const auto &field = traces[index].field;
            choices.push_back({ field.fieldLabel, field.sourceName, isVoltage(index), [index] {
                if (!isVoltage(index)) {
                    setVoltage(index);
                }
            } });
        }
    }
    return choices;
}

static std::vector<Choice> getLimitClassChoices() {
    auto member = &persist_conf::AnalysisView::limitClass;
    return {
        makeChoice("Off", "No check", member, LIMIT_CLASS_NONE),
        makeChoice("Class A", "Appliances, all the others", member, LIMIT_CLASS_A),
        makeChoice("Class B", "Portable tools", member, LIMIT_CLASS_B),
        makeChoice("Class C", "Lighting", member, LIMIT_CLASS_C),
        makeChoice("Class D", "Computers, monitors, TVs", member, LIMIT_CLASS_D)
    };
}

// up to the highest one of the field
static std::vector<Choice> getSampleRateChoices() {
    std::vector<float> sampleRates;
    float max = getMaxLiveSampleRate();
    for (float sampleRate = 1000; sampleRate < max; sampleRate *= 2) {
        sampleRates.push_back(sampleRate);
    }
    sampleRates.push_back(max);
    std::vector<Choice> choices;
    for (float sampleRate : sampleRates) {
        char description[32];
        bool isKilo = sampleRate >= 2000;
        snprintf(description, sizeof(description), "Up to %g %s", sampleRate / (isKilo ? 2000 : 2), isKilo ? "kHz" : "Hz");
        Choice choice = makeChoice(formatSampleRate(sampleRate), description, &persist_conf::AnalysisView::liveSampleRate, sampleRate);
        // the one asked for can be higher
        choice.isSelected = getLiveSampleRate() == sampleRate;
        choices.push_back(choice);
    }
    return choices;
}

static std::vector<Choice> getTimeChoices() {
    static const double LONGEST = 0;
    std::vector<Choice> choices;
    for (double time : { 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, LONGEST }) {
        char name[16];
        snprintf(name, sizeof(name), "%g s", time);
        double sampleRate = getLiveSampleRate();
        double count = round(time * sampleRate);
        std::string description = formatCount((uint64_t)count) + " samples";
        if (time == LONGEST || count > (double)LiveSamples::MAX_SAMPLES) {
            description = formatCount(LiveSamples::MAX_SAMPLES) + " samples, " + formatInterval((double)LiveSamples::MAX_SAMPLES / sampleRate);
        }
        choices.push_back(makeChoice(time == LONGEST ? "Longest" : name, description, &persist_conf::AnalysisView::liveTime, time));
    }
    return choices;
}

static std::vector<Choice> getAverageChoices() {
    std::vector<Choice> choices;
    for (int i = 0; i < NUM_AVERAGES; i++) {
        const Average &average = getAverage(i);
        std::string description = "Each analysis alone";
        if (average.isOn && average.mode == AVERAGE_EXPONENTIAL) {
            description = "A new one weighs 1 / " + std::to_string(average.count);
        } else if (average.isOn && average.mode == AVERAGE_LINEAR) {
            description = "The last " + std::to_string(average.count) + " equally";
        } else if (average.isOn) {
            description = "The highest so far";
        }
        choices.push_back(makeChoice(average.name, description, &persist_conf::AnalysisView::liveAverage, i));
    }
    return choices;
}

static std::vector<Choice> getWindowChoices() {
    static const char *DESCRIPTIONS[NUM_WINDOWS] = {
        "Narrowest, most leakage",
        "Narrow peaks",
        "For small harmonics",
        "The exact height of a peak"
    };
    std::vector<Choice> choices;
    for (int window = 0; window < NUM_WINDOWS; window++) {
        choices.push_back(makeChoice(getWindowName((Window)window), DESCRIPTIONS[window], &persist_conf::AnalysisView::window, window));
    }
    return choices;
}

static std::vector<Choice> getMethodChoices() {
    auto member = &persist_conf::AnalysisView::harmonicsMethod;
    return {
        makeChoice("Synchronous", "Whole periods, no window", member, HARMONICS_SYNCHRONOUS),
        makeChoice("FFT", "The bins around each one", member, HARMONICS_FFT),
        makeChoice("IEC 61000-4-7", "Windows of about 200 ms", member, HARMONICS_IEC)
    };
}

static std::vector<Choice> getIecValueChoices() {
    auto member = &persist_conf::AnalysisView::iecValue;
    return {
        makeChoice("Harmonic", "Only its bin", member, IEC_HARMONIC),
        makeChoice("Subgroup", "With the bins next to it", member, IEC_SUBGROUP),
        makeChoice("Group", "Also half way to the next", member, IEC_GROUP)
    };
}

static std::vector<Choice> getIecSmoothingChoices() {
    auto member = &persist_conf::AnalysisView::iecSmoothing;
    return {
        makeChoice("Off", "The RMS of all the windows", member, 0),
        makeChoice("On", "Time constant 1.5 s", member, 1)
    };
}

static std::vector<Choice> getHarmonicsChoices() {
    const SpectrumResult *spectrum = getSpectrum();
    std::vector<Choice> choices;
    for (int number : { 10, 20, 40, 50, 100 }) {
        // the frequency of the last one
        std::string frequency = spectrum && spectrum->fundamental > 0 ? formatFrequency(number * spectrum->fundamental) : "";
        choices.push_back(makeChoice("H" + std::to_string(number), frequency, &persist_conf::AnalysisView::harmonics, number));
    }
    return choices;
}

static void setFundamental(float frequency) {
    popPage();
    auto settings = getSettings();
    settings.fundamental = frequency;
    setSettings(settings);
}

static void enterFundamental() {
    float frequency = getSettings().fundamental;
    if (!(frequency > 0)) {
        // the one that was found
        const SpectrumResult *spectrum = getSpectrum();
        frequency = spectrum && spectrum->fundamental > 0 ? (float)spectrum->fundamental : 50;
    }
    NumericKeypadOptions options;
    options.editValueUnit = UNIT_HERTZ;
    options.min = MIN_FUNDAMENTAL;
    options.max = MAX_FUNDAMENTAL;
    options.flags.dotButtonEnabled = true;
    startNumericKeypad("Fundamental", Value(frequency, UNIT_HERTZ), options, setFundamental, nullptr, nullptr);
}

static std::vector<Choice> getFundamentalChoices() {
    auto member = &persist_conf::AnalysisView::fundamental;
    std::vector<Choice> choices = { makeChoice("Automatic", "The strongest peak", member, 0) };
    for (int frequency : { 50, 60, 400 }) {
        choices.push_back(makeChoice(std::to_string(frequency) + " Hz", "The peak near it", member, frequency));
    }
    bool isOther = std::none_of(choices.begin(), choices.end(), [](const Choice &choice) { return choice.isSelected; });
    choices.push_back({ isOther ? formatFrequency(getSettings().fundamental) : "Other", "Enter the frequency", isOther, enterFundamental });
    return choices;
}

static void setPower(float power) {
    popPage();
    auto settings = getSettings();
    settings.power = power;
    setSettings(settings);
}

static void setPowerFactor(float powerFactor) {
    popPage();
    auto settings = getSettings();
    settings.powerFactor = powerFactor;
    setSettings(settings);
}

static void enterPower() {
    NumericKeypadOptions options;
    options.editValueUnit = UNIT_WATT;
    options.min = MIN_POWER;
    options.max = MAX_POWER;
    options.flags.dotButtonEnabled = true;
    startNumericKeypad("Power", Value(getSettings().power > 0 ? getSettings().power : 0.0f, UNIT_WATT), options, setPower, nullptr, nullptr);
}

static void enterPowerFactor() {
    NumericKeypadOptions options;
    options.editValueUnit = UNIT_NONE;
    options.min = MIN_POWER_FACTOR;
    options.max = 1;
    options.flags.dotButtonEnabled = true;
    startNumericKeypad("Power factor", Value(getSettings().powerFactor > 0 ? getSettings().powerFactor : 1.0f, UNIT_NONE), options, setPowerFactor, nullptr, nullptr);
}

static std::vector<Choice> getPowerChoices() {
    float power = getSettings().power;
    return {
        makeChoice("Not known", "Without the voltage", &persist_conf::AnalysisView::power, 0),
        { power > 0 ? formatMeasured(power, UNIT_WATT, 0) : "Other", "Enter the active power", power > 0, enterPower }
    };
}

static std::vector<Choice> getPowerFactorChoices() {
    float powerFactor = getSettings().powerFactor;
    char text[32];
    snprintf(text, sizeof(text), "%.3g", powerFactor);
    return {
        makeChoice("Not known", "Without the voltage", &persist_conf::AnalysisView::powerFactor, 0),
        { powerFactor > 0 ? text : "Other", "Enter the power factor", powerFactor > 0, enterPowerFactor }
    };
}

static std::vector<Choice> getThdChoices() {
    auto member = &persist_conf::AnalysisView::thdOfTotal;
    return {
        makeChoice("THD-F", "% of the fundamental", member, 0),
        makeChoice("THD-R", "% of the total", member, 1)
    };
}

static std::vector<Choice> getScaleChoices() {
    auto member = &persist_conf::AnalysisView::linearScale;
    return {
        makeChoice("dB", "Relative to H1", member, 0),
        makeChoice("Linear", "RMS, harmonics in % of H1", member, 1)
    };
}

static std::vector<Choice> getAxisChoices() {
    auto member = &persist_conf::AnalysisView::logarithmicAxis;
    return {
        makeChoice("Linear", "Equal steps in Hz", member, 0),
        makeChoice("Logarithmic", "Equal steps in decades", member, 1)
    };
}

static std::vector<Choice> getRangeChoices() {
    auto member = &persist_conf::AnalysisView::harmonicsRange;
    return {
        makeChoice("Harmonics", "Up to the last one", member, 1),
        makeChoice("Full", "Up to half the sample rate", member, 0)
    };
}

static bool isAlwaysShown() {
    return true;
}

static bool isIec() {
    return getSettings().harmonicsMethod == HARMONICS_IEC;
}

// the limits need the power, and nothing measures it
static bool isPowerEntered() {
    return isCurrent() && getSettings().limitClass != LIMIT_CLASS_NONE && getVoltageName().empty();
}

static std::vector<Setting> getShownSettings() {
    static const Setting SETTINGS[] = {
        { "Trace", getTraceChoices, isAlwaysShown },
        { "Sample rate", getSampleRateChoices, isLive },
        { "Time", getTimeChoices, isLive },
        { "Average", getAverageChoices, isLive },
        { "Harmonics", getMethodChoices, isAlwaysShown },
        { "IEC value", getIecValueChoices, isIec },
        { "Smoothing", getIecSmoothingChoices, isIec },
        { "Up to", getHarmonicsChoices, isAlwaysShown },
        { "Fundamental", getFundamentalChoices, isAlwaysShown },
        { "THD", getThdChoices, isAlwaysShown },
        { "Voltage", getVoltageChoices, isCurrent },
        { "Limits", getLimitClassChoices, isCurrent },
        { "Power", getPowerChoices, isPowerEntered },
        { "Power factor", getPowerFactorChoices, isPowerEntered },
        { "Window", getWindowChoices, isAlwaysShown },
        { "Scale", getScaleChoices, isAlwaysShown },
        { "Axis", getAxisChoices, isAlwaysShown },
        { "Range", getRangeChoices, isAlwaysShown }
    };
    std::vector<Setting> settings;
    std::copy_if(std::begin(SETTINGS), std::end(SETTINGS), std::back_inserter(settings), [](const Setting &setting) { return setting.isShown(); });
    return settings;
}

static bool getSetting(int index, Setting &setting) {
    std::vector<Setting> settings = getShownSettings();
    if (index < 0 || index >= (int)settings.size()) {
        return false;
    }
    setting = settings[index];
    return true;
}

void data_analysis_settings(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = (int)getShownSettings().size();
    }
}

void data_analysis_setting_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        Setting setting;
        value = getSetting(widgetCursor.cursor, setting) ? setting.name : "";
    }
}

void data_analysis_setting_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        Setting setting;
        value = "";
        if (!getSetting(widgetCursor.cursor, setting)) {
            return;
        }
        if (setting.getChoices == getTraceChoices) {
            value = makeText(getTrace().name, 0x6a11c00b);
        } else if (setting.getChoices == getVoltageChoices && !getVoltageName().empty()) {
            value = makeText(getVoltageName(), 0x6a11c00b);
        } else {
            for (const auto &choice : setting.getChoices()) {
                if (choice.isSelected) {
                    value = makeText(choice.name, 0x6a11c00b);
                }
            }
        }
    }
}

void action_analysis_show_choices() {
    g_shownSetting = getFoundWidgetAtDown().cursor;
}

void action_analysis_hide_choices() {
    hideChoices();
}

static std::vector<Choice> getChoices() {
    Setting setting;
    return getSetting(g_shownSetting, setting) ? setting.getChoices() : std::vector<Choice>();
}

void data_analysis_choices_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        Setting setting;
        value = getSetting(g_shownSetting, setting) ? setting.name : "";
    }
}

void data_analysis_choices(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT) {
        value = (int)getChoices().size();
    }
}

static bool getChoice(int index, Choice &choice) {
    std::vector<Choice> choices = getChoices();
    if (index < 0 || index >= (int)choices.size()) {
        return false;
    }
    choice = choices[index];
    return true;
}

void data_analysis_choice_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        Choice choice;
        value = getChoice(widgetCursor.cursor, choice) ? makeText(choice.name, 0x6a11c00c) : Value("");
    }
}

void data_analysis_choice_description(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        Choice choice;
        value = getChoice(widgetCursor.cursor, choice) ? makeText(choice.description, 0x6a11c00d) : Value("");
    }
}

void data_analysis_choice_is_selected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        Choice choice;
        value = getChoice(widgetCursor.cursor, choice) && choice.isSelected ? 1 : 0;
    }
}

void action_analysis_select_choice() {
    Choice choice;
    if (getChoice(getFoundWidgetAtDown().cursor, choice)) {
        choice.select();
    }
}

} // namespace gui
} // namespace eez
