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
#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <mutex>

#include <bb3/datetime.h>
#include <bb3/firmware.h>
#include <bb3/job_thread.h>
#include <bb3/persist_conf.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/dlog/recording_file.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/document.h>
#include <bb3/gui/page_stacks.h>
#include <bb3/history/dlog_view.h>
#include <bb3/history/field_recorder.h>
#include <bb3/history/history_view_gui.h>
#include <bb3/history/history_view_internal.h>
#include <bb3/history/saved_view.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/scripting/script_gui.h>

using namespace eez::history;

namespace eez {
namespace history_view {

static const int MAX_TRACES = persist_conf::MAX_HISTORY_TRACES;

// The height of a value lane is not known before the chart is drawn.
static const int DEFAULT_CHART_WIDTH = 800;
static const int DEFAULT_NUM_DIVISIONS = 2;

// The chart follows the newest data only at this time per division and longer.
static const double MIN_FOLLOW_DIVISION = 0.05;
// The samples of the history and the rows of a recording are here at once, a slow rule has the newest sample
// only when all of it is over.
static const double MAX_FOLLOW_DELAY = 3;
static const double DEFAULT_RECORDING_DIVISION = 1;

// The page opened from a module shows at most so many seconds first.
static const double MAX_MODULE_SPAN = 30;
static const double DEFAULT_MODULE_DIVISION = 2;

static const double TAIL_INTERVAL = 0.5;
// of a recording, and of the history at less than 1 s per division
static const double SHORT_TAIL_INTERVAL = 0.1;
// The end of what is read can still change.
static const double TAIL_OVERLAP = 5;
// the samples of a module can be here later than the ones of another one
static const double RECORDING_TAIL_OVERLAP = 0.5;
static const double EVENTS_INTERVAL = 1;
// the values of the time shown while it moves
static const double STATISTICS_INTERVAL = 0.25;
// The newest values of the history come up to this long after their time: a sample of a slow rule. A range that ends
// later is measured again, this often.
static const double VALUES_DELAY = 3;
static const double REPEAT_INTERVAL = 1;
// one that got no answer is asked for again
static const double MAX_STATISTICS_TIME = 10;
// With more samples of all the traces the measurements that don't need them are shown first.
static const uint64_t MANY_SAMPLES = 4'000'000;
static const double CATALOG_INTERVAL = 3;
static const uint32_t MAX_EVENTS = 1000;
// The few readings missing at each normal restart of a stream are not shown.
static const double MIN_LOST_TIME = 0.01;

// A recording that is read sooner is shown without a message before it.
static const double LOADING_MESSAGE_DELAY = 0.5;

// How a recording or the history of a module is shown is saved when it is the same after that time.
static const double SAVE_VIEW_INTERVAL = 0.5;

// a logarithmic lane has at most so many decades
static const float MAX_DECADES = 5;

// the lane is so many steps of a value cursor high
static const float VALUE_CURSOR_STEPS = 200;

// the ones that are made of the time
static const uint32_t TIME_MEASUREMENTS =
    1u << dlog_file::MEASUREMENT_FREQUENCY | 1u << dlog_file::MEASUREMENT_PERIOD | 1u << dlog_file::MEASUREMENT_RISE_TIME |
    1u << dlog_file::MEASUREMENT_FALL_TIME | 1u << dlog_file::MEASUREMENT_POSITIVE_WIDTH | 1u << dlog_file::MEASUREMENT_NEGATIVE_WIDTH |
    1u << dlog_file::MEASUREMENT_POSITIVE_DUTY | 1u << dlog_file::MEASUREMENT_NEGATIVE_DUTY | 1u << dlog_file::MEASUREMENT_INTEGRAL;
// the ones that are also known without the samples (history::Statistics)
static const uint32_t STATISTICS_MEASUREMENTS =
    1u << dlog_file::MEASUREMENT_MEAN | 1u << dlog_file::MEASUREMENT_MIN | 1u << dlog_file::MEASUREMENT_MAX | 1u << dlog_file::MEASUREMENT_INTEGRAL;

////////////////////////////////////////////////////////////////////////////////

static bool g_isLoaded; // the saved view

static View g_historyView;
// of the history too, opened from the slot view of a module (showModule)
static View g_moduleView;
static View g_recordingView;
View *g_view = &g_historyView;
static ShownSource g_source = SOURCE_HISTORY;

static int g_nextTraceId = 1;
static uint32_t g_nextRequest = 1;
static uint32_t g_nextCatalogRevision = 1;
static uint32_t g_nextViewId = 1;
static uint32_t g_eventsRequest;
static std::vector<EventItem> g_eventItems;

// The page is the one opened from a module.
static bool g_isModulePage;
static int g_moduleSlotIndex;
// Its source. Empty until the catalog has it: then g_moduleView is not of the module yet.
static std::string g_moduleKey;
// how the modules were shown since BB3+ was started, by their sources
static std::map<std::string, SavedView> g_shownModules;
// what was shown before it, and RecordingInfo::id then
static Shown g_shownBeforeModule;
static uint32_t g_recordingBeforeModule;

std::string g_message;
bool g_isSceneChanged = true;
int g_chartWidth = DEFAULT_CHART_WIDTH;
int g_numDivisions = DEFAULT_NUM_DIVISIONS;

// of the history

static bool g_isOff;
static bool g_isCatalogRequested;
static uint32_t g_catalogRequest;
static double g_catalogTime;
// the user has never chosen the traces
static bool g_useDefaultTraces;

// of the recording

// what g_recordingView has of it (RecordingInfo)
static uint32_t g_recordingId;
static bool g_isRecordingLive;
static double g_rowStep;
static double g_openTime;
// while all of it is shown
static double g_wholeLength;
// the time per division of the last recording that was in progress
static int g_liveTimeStep = -1;
static bool g_areChannelColors;

// Saves how a recording or the history of a module is shown.
class ViewSaver {
public:
    using MakeText = std::string (*)();
    using SaveText = std::function<void(const std::string &text)>;

    // makeText: the text to save, empty if there is nothing to save now
    explicit ViewSaver(MakeText makeText) : m_makeText(makeText) {
    }

    // Something else is shown, and the text that is saved of it, or what is not saved as long as it is the
    // same. It is not saved if saveText is empty.
    void start(const std::string &savedText, SaveText saveText);
    // in every frame
    void update();
    // now, if it was changed
    void save();

private:
    MakeText m_makeText;
    SaveText m_saveText;
    std::string m_savedText;
    // at the last update
    std::string m_text;
    double m_time = 0;
};
static SavedView makeRecordingView();
static std::string makeRecordingText();
static void saveRecordingView(const std::string &text);
static std::string makeModuleText();
static ViewSaver g_recordingSaver(makeRecordingText);
static ViewSaver g_moduleSaver(makeModuleText);

////////////////////////////////////////////////////////////////////////////////
// The results of the jobs, from the thread of the source

struct PointsResult {
    int traceId;
    uint32_t request;
    Trace::Range range;
    bool isTail;
    Result result;
    std::vector<DataPoint> points;
};

// of all the traces at once
struct StatisticsResult {
    struct Trace {
        int id;
        std::string sourceKey;
        std::string fieldName;
        bool areSamplesNeeded;
        Result result;
        Statistics statistics;
        // until they are measured
        std::shared_ptr<analysis::SampleReader> samples = nullptr;
        analysis::Measurements sampleMeasurements = {};
        double samplePeriod = 0;
    };
    // of g_measurement
    uint32_t request;
    uint32_t viewId;
    std::vector<Trace> traces;
    // of the time range measured before, or that moves by itself: until the samples are measured their measurements
    // are the ones before
    bool isRepeated = false;
    // the samples are still measured
    bool isPartial = false;
};

// the samples at the cursors
struct CursorsResult {
    struct Trace {
        int id;
        std::string sourceKey;
        std::string fieldName;
        Record records[NUM_CURSORS] = { EMPTY_RECORD, EMPTY_RECORD };
    };
    uint32_t viewId;
    std::array<double, NUM_CURSORS> cursors;
    double end;
    std::vector<Trace> traces;
};

struct EventsResult {
    uint32_t request;
    Result result;
    Events events;
};

struct CatalogResult {
    uint32_t request;
    Result result;
    std::vector<CatalogEntry> entries;
    // how the module is shown, only if it was asked for
    std::string moduleView;
};

static std::mutex g_resultsMutex;
static std::vector<PointsResult> g_pointsResults;
static std::vector<StatisticsResult> g_statisticsResults;
// the last request of the statistics, the ones before are cancelled
static std::atomic<uint32_t> g_measurement;
static std::vector<CursorsResult> g_cursorsResults;
static std::vector<EventsResult> g_eventsResults;
// It waits here until the history is shown.
static bool g_hasCatalogResult;
static CatalogResult g_catalogResult;

////////////////////////////////////////////////////////////////////////////////
// The history

class HistorySource : public DataSource {
public:
    bool post(const std::string &key, std::function<void()> job) override {
        return history::post("history_view/" + key, job);
    }

    Result getPoints(const std::string &sourceKey, const std::string &fieldName, double from, double to, double period,
                     std::vector<DataPoint> &points) override {
        uint32_t count = (uint32_t)std::clamp(round((to - from) / period), 1.0, (double)MAX_DATA_POINTS);
        return getData(sourceKey, fieldName, from, to, count, points);
    }

    Result extendToSamples(const std::string &sourceKey, const std::string &fieldName, double period, bool before, bool after,
                           TimeRange &range) override {
        return history::extendToSamples(sourceKey, fieldName, period, before, after, range);
    }

    Result getStatistics(const std::string &sourceKey, const std::string &fieldName, double from, double to, Statistics &statistics) override {
        return history::getStatistics(sourceKey, fieldName, from, to, statistics);
    }

    Result getSamples(const std::string &sourceKey, const std::string &fieldName, double from, double to, uint32_t maxCount,
                      Samples &samples) override {
        return history::getSamples(sourceKey, fieldName, from, to, maxCount, samples);
    }

    Result openSamples(const std::string &sourceKey, const std::string &fieldName, double from, double to,
                       std::shared_ptr<analysis::SampleReader> &reader) override {
        return history::openSamples(sourceKey, fieldName, from, to, reader);
    }

    Result getSampleAt(const std::string &sourceKey, const std::string &fieldName, double position, Record &record) override {
        DataPoint point;
        Result result = history::getSampleAt(sourceKey, fieldName, position, point);
        record = point.record;
        return result;
    }

    Result getEvents(const std::vector<std::string> &sourceKeys, const std::vector<std::string> &types, double from, double to,
                     uint32_t maxCount, std::vector<history::Event> &events, std::vector<TimeRange> &detail) override {
        Result result = history::getEvents(to, from, maxCount, 0, events, types);
        events.erase(
            std::remove_if(events.begin(), events.end(), [&](const history::Event &event) {
                bool isOther = event.slotIndex >= 0 && std::find(sourceKeys.begin(), sourceKeys.end(), event.sourceKey) == sourceKeys.end();
                return isOther || (event.type == EVENT_SAMPLES_LOST && event.value < MIN_LOST_TIME);
            }),
            events.end()
        );
        return result == RESULT_OK ? getDetailRanges(sourceKeys, from, to, detail) : result;
    }
};
static HistorySource g_historySource;

DataSource &getHistorySource() {
    return g_historySource;
}

////////////////////////////////////////////////////////////////////////////////
// The saved view

// Only of the history: how a recording or a module is shown is saved with it (ViewSaver).
static void save() {
    if (g_view != &g_historyView) {
        return;
    }
    persist_conf::HistoryView view;
    memset(&view, 0, sizeof(view));
    view.channelColors = persist_conf::devConf.historyView.channelColors;
    view.timePerDivision = (float)TIME_STEPS[g_historyView.timeStep];
    view.overlay = g_historyView.isOverlay;
    view.drawerIsOpen = g_historyView.isDrawerOpen;
    view.drawerTab = (uint8_t)g_historyView.drawerTab;
    int count = 0;
    for (const auto &trace : g_historyView.traces) {
        // longer names than any module has are not kept
        if (trace.sourceKey.size() < persist_conf::HISTORY_NAME_SIZE && trace.fieldName.size() < persist_conf::HISTORY_NAME_SIZE) {
            auto &saved = view.traces[count++];
            memcpy(saved.source, trace.sourceKey.c_str(), trace.sourceKey.size());
            memcpy(saved.field, trace.fieldName.c_str(), trace.fieldName.size());
            saved.color = trace.color;
            if (trace.customColor.size() < sizeof(saved.customColor)) {
                memcpy(saved.customColor, trace.customColor.c_str(), trace.customColor.size());
            }
            saved.measurements = trace.measurements;
        }
    }
    count = 0;
    for (const auto &[unit, scale] : g_historyView.scales) {
        if (count < persist_conf::MAX_HISTORY_SCALES) {
            view.scales[count++] = { true, (uint16_t)unit, (uint8_t)scale.mode, scale.includeZero, scale.min, scale.max };
        }
    }
    persist_conf::setHistoryView(view);
}

static SavedView::Trace getTraceSettings(const Trace &trace) {
    return { trace.sourceKey, trace.fieldName, trace.color, trace.customColor, trace.measurements };
}

static Trace &newTrace(View &view, const SavedView::Trace &settings) {
    Trace trace;
    trace.id = g_nextTraceId++;
    trace.sourceKey = settings.sourceKey;
    trace.fieldName = settings.fieldName;
    trace.color = (uint8_t)settings.color;
    trace.customColor = settings.customColor;
    trace.measurements = settings.measurements;
    view.traces.push_back(trace);
    view.reloadEvents = true;
    g_isSceneChanged = true;
    return view.traces.back();
}

static void load() {
    if (g_isLoaded) {
        return;
    }
    g_isLoaded = true;
    g_historyView.id = g_nextViewId++;
    g_historyView.source = &g_historySource;
    g_historyView.isFollowing = true;
    g_historyView.analysis = persist_conf::devConf.analysisView;
    g_recordingView.source = &getRecordingSource();
    const auto &view = persist_conf::devConf.historyView;
    g_historyView.timeStep = findTimeStep(view.timePerDivision);
    if (TIME_STEPS[g_historyView.timeStep] < MIN_FOLLOW_DIVISION) {
        g_historyView.timeStep = findTimeStep(MIN_FOLLOW_DIVISION);
    }
    g_historyView.isOverlay = view.overlay;
    g_historyView.isDrawerOpen = view.drawerIsOpen;
    g_historyView.drawerTab = (DrawerTab)view.drawerTab;
    for (const auto &saved : view.traces) {
        if (saved.source[0]) {
            newTrace(g_historyView, { saved.source, saved.field, saved.color, saved.customColor, saved.measurements });
        }
    }
    for (const auto &saved : view.scales) {
        if (saved.isUsed) {
            g_historyView.scales[(Unit)saved.unit] = { saved.unit, saved.mode, saved.includeZero, saved.min, saved.max };
        }
    }
    g_useDefaultTraces = g_historyView.traces.empty();
}

////////////////////////////////////////////////////////////////////////////////
// The time

static double getFirstTime();
static double getRecordingEnd();
static void onTracesChanged();

bool isRecording() {
    return g_view == &g_recordingView;
}

const HorizontalAxis &getAxis() {
    return g_view->axis;
}

double getSecondsPerPixel() {
    if (g_view->isWhole) {
        return (getRecordingEnd() - getFirstTime()) / g_chartWidth;
    }
    if (g_view->fixedSpan > 0) {
        return g_view->fixedSpan / g_chartWidth;
    }
    return getTimePerDivision() / PIXELS_PER_DIVISION;
}

double addPixels(double time, int pixels) {
    double result = time + pixels * getSecondsPerPixel();
    // A pixel can be shorter than the difference to the next number.
    return result == time && pixels != 0 ? nextafter(time, pixels > 0 ? INFINITY : -INFINITY) : result;
}

double getSpan() {
    return g_chartWidth * getSecondsPerPixel();
}

double getStart() {
    return g_view->start;
}

double getEnd() {
    return g_view->start + getSpan();
}

// there is nothing before it
static double getFirstTime() {
    return isRecording() ? getRecordingInfo().rowAxis.first : 0;
}

// The end of what can be read now.
static double getReadyEnd() {
    if (isRecording()) {
        const RecordingInfo &info = getRecordingInfo();
        return info.rowAxis.getPosition((double)info.numReadyRows);
    }
    return getTime();
}

// Of a recording: its rows (at least a step), or the whole axis while it is in progress and the axis is
// not the time.
static double getRecordingEnd() {
    const RecordingInfo &info = getRecordingInfo();
    double end = std::max(info.rowAxis.getEnd(info.numRows), info.rowAxis.getPosition(1));
    if (info.isLive && !g_view->axis.isTime()) {
        end = std::max(end, (double)info.parameters->xAxis.range.max);
    }
    return end;
}

static void limitStart() {
    double first = getFirstTime();
    // of the history not much after now, there is nothing
    double last = isRecording() ? getRecordingEnd() - getSpan() : getTime() - getSpan() / 2;
    g_view->start = std::clamp(g_view->start, first, std::max(last, first));
}

void setStart(double time) {
    if (g_view->isWhole) {
        // there is nothing before and after what is shown
        return;
    }
    g_view->start = time;
    g_view->isFollowing = false;
    limitStart();
    g_isSceneChanged = true;
}

int getTimeStep() {
    return g_view->timeStep;
}

int getTimeStepAfter(int steps) {
    // the time step is longer than the fixed span
    return g_view->timeStep + steps - (steps > 0 && g_view->fixedSpan > 0 ? 1 : 0);
}

// the first one that shows all of the span
static int getStepOfSpan(double span) {
    return findLongerStep(getAxisSteps(g_view->axis.type), span / (g_chartWidth / PIXELS_PER_DIVISION));
}

void checkFixedSpan() {
    if (g_view->fixedSpan > 0) {
        double span = getTimePerDivision() * g_chartWidth / PIXELS_PER_DIVISION;
        if (fabs(span - g_view->fixedSpan) <= 1e-8 * span) {
            g_view->fixedSpan = 0;
        }
    }
}

int getMinTimeStep() {
    if (!isRecording()) {
        return 0;
    }
    // a division is at least two rows
    return findLongerStep(getAxisSteps(g_view->axis.type), 2 * getRecordingInfo().rowAxis.step);
}

// the one the whole recording fits in
int getMaxTimeStep() {
    const auto &steps = getAxisSteps(g_view->axis.type);
    if (!isRecording()) {
        return (int)steps.size() - 1;
    }
    double length = getRecordingEnd() - getFirstTime();
    return std::max(findLongerStep(steps, length / (g_chartWidth / PIXELS_PER_DIVISION)), getMinTimeStep());
}

std::string getTimeStepText(int step) {
    return formatAxisStep(g_view->axis, getAxisSteps(g_view->axis.type)[step]);
}

void setTimeStep(int step) {
    step = std::clamp(step, getMinTimeStep(), getMaxTimeStep());
    if (step == g_view->timeStep && g_view->fixedSpan == 0) {
        return;
    }
    double end = getEnd();
    double anchor = g_view->start + getSpan() / 2;
    double cursor = g_view->cursors[g_view->activeCursor];
    if (cursor >= g_view->start && cursor < end) {
        anchor = cursor;
    }
    double x = (anchor - g_view->start) / getSecondsPerPixel();
    g_view->isWhole = false;
    g_view->fixedSpan = 0;
    g_view->timeStep = step;
    g_view->isWhole = isRecording() && !g_view->isFollowing && step == getMaxTimeStep();
    if (g_view->isFollowing && getTimePerDivision() >= MIN_FOLLOW_DIVISION) {
        g_view->start = end - getSpan();
    } else {
        g_view->isFollowing = false;
        g_view->start = anchor - x * getSecondsPerPixel();
    }
    limitStart();
    g_isSceneChanged = true;
    save();
}

static double getSpanOfStep(int step) {
    return getAxisSteps(g_view->axis.type)[step] * g_chartWidth / PIXELS_PER_DIVISION;
}

void setSpan(double span, double time, double x) {
    double end = getEnd();
    int oldStep = g_view->timeStep;
    // (a recording that has just started is shorter than the chart that follows it)
    double longest = std::max(getSpanOfStep(getMaxTimeStep()), getSpan());
    span = std::clamp(span, getSpanOfStep(getMinTimeStep()), longest);
    g_view->isWhole = isRecording() && !g_view->isFollowing && span >= (getRecordingEnd() - getFirstTime()) * (1 - 1e-6);
    g_view->fixedSpan = g_view->isWhole ? 0 : span;
    g_view->timeStep = g_view->isWhole ? getMaxTimeStep() : std::max(getStepOfSpan(span), getMinTimeStep());
    if (g_view->isFollowing) {
        g_view->isFollowing = PIXELS_PER_DIVISION * getSecondsPerPixel() >= MIN_FOLLOW_DIVISION * (1 - 1e-6);
        g_view->start = end - getSpan();
    } else {
        g_view->start = time - x * getSecondsPerPixel();
    }
    limitStart();
    g_isSceneChanged = true;
    if (g_view->timeStep != oldStep) {
        save();
    }
}

bool canFollow() {
    return !isRecording() || (g_isRecordingLive && g_view->axis.isTime());
}

bool isFollowing() {
    return g_view->isFollowing || g_view->isWhole;
}

static void setFollowedStart(double start) {
    if (start != g_view->start) {
        g_view->start = start;
        g_isSceneChanged = true;
    }
}

// the width of the chart can be another one
static void setShownStep(int step) {
    if (step != g_view->timeStep) {
        g_view->timeStep = step;
        g_isSceneChanged = true;
    }
}

static void updateFollowedTime() {
    if (g_view->isWhole) {
        setShownStep(getMaxTimeStep());
        double length = getRecordingEnd() - getFirstTime();
        if (length != g_wholeLength) {
            g_wholeLength = length;
            g_isSceneChanged = true;
        }
        setFollowedStart(getFirstTime());
        return;
    }
    if (g_view->fixedSpan > 0) {
        setShownStep(std::max(getStepOfSpan(g_view->fixedSpan), getMinTimeStep()));
    }
    if (!g_view->isFollowing) {
        return;
    }
    double end = getReadyEnd();
    if (!isRecording()) {
        // the end of the newest data if it is only a little late, otherwise now
        double newest = 0;
        for (const auto &trace : g_view->traces) {
            if (!trace.points.empty()) {
                newest = std::max(newest, trace.points.back().time + trace.points.back().length);
            }
        }
        if (newest > end - MAX_FOLLOW_DELAY && newest < end) {
            end = newest;
        }
    }
    if (getTimePerDivision() < 1) {
        end = g_view->followedEnd.get(end, isRecording() ? getMonotonicTime() : getTime());
    }
    // in whole pixels, so the lines don't change while they move
    double pixel = getSecondsPerPixel();
    setFollowedStart(std::max((floor(end / pixel) + 1 - g_chartWidth) * pixel, getFirstTime()));
}

static void follow() {
    if (!canFollow()) {
        g_view->fixedSpan = 0;
        g_view->isWhole = true;
    } else {
        if (!g_view->isFollowing) {
            g_view->isFollowing = true;
            g_view->followedEnd.reset();
        }
        if (PIXELS_PER_DIVISION * getSecondsPerPixel() < MIN_FOLLOW_DIVISION * (1 - 1e-6)) {
            g_view->fixedSpan = 0;
            g_view->timeStep = findTimeStep(MIN_FOLLOW_DIVISION);
            save();
        }
    }
    updateFollowedTime();
    g_isSceneChanged = true;
}

void toggleLive() {
    if (g_view->isFollowing) {
        g_view->isFollowing = false;
        g_isSceneChanged = true;
    } else {
        follow();
    }
}

TimeFormat getTimeFormat() {
    auto format = persist_conf::devConf.dateTimeFormat;
    TimeFormat timeFormat;
    timeFormat.isMonthFirst = format == datetime::FORMAT_MDY_24 || format == datetime::FORMAT_MDY_12;
    timeFormat.is12Hour = format == datetime::FORMAT_DMY_12 || format == datetime::FORMAT_MDY_12;
    return timeFormat;
}

double getUtcOffset(double time) {
    uint32_t utc = (uint32_t)std::clamp(time, 0.0, (double)UINT32_MAX);
    return (double)datetime::utcToLocal(utc) - (double)utc;
}

static double toLocal(double time) {
    return time + getUtcOffset(time);
}

// how far from each other two positions can be with so many decimals at most
static double getResolution(int maxDecimals) {
    return std::max(getSecondsPerPixel(), pow(10, -maxDecimals));
}

std::string formatTime(double time, int maxDecimals) {
    if (isRecording()) {
        return formatPosition(g_view->axis, time, getResolution(maxDecimals));
    }
    return history::formatTime(toLocal(time), getTimeFormat(), std::min(getTimeDecimals(getSecondsPerPixel()), maxDecimals));
}

// withYear: if it is not this year
static std::string formatDate(double time, bool withYear = true) {
    return history::formatDate(toLocal(time), getTimeFormat(), toLocal(withYear ? getTime() : time));
}

std::string formatStart() {
    // the parts of a second instead of the date
    if (isRecording() || getTimePerDivision() < 1) {
        return formatTime(g_view->start);
    }
    return formatDate(g_view->start) + " " + formatTime(g_view->start, 0);
}

std::string formatShownTime(double time, int maxDecimals, bool withYear) {
    if (!isRecording() && getTimePerDivision() >= 3600) {
        return formatDate(time, withYear) + " " + history::formatTime(toLocal(time), getTimeFormat(), 0, false);
    }
    return formatTime(time, maxDecimals);
}

double toAxisValue(double time) {
    return g_view->axis.type == AXIS_LOGARITHMIC ? pow(10, time) : time;
}

double fromAxisValue(double value) {
    if (g_view->axis.type != AXIS_LOGARITHMIC) {
        return value;
    }
    return value > 0 ? log10(value) : getFirstTime();
}

std::string formatDifference(double from, double to) {
    const HorizontalAxis &axis = g_view->axis;
    std::string sign = to < from ? "\u2212" : "";
    if (axis.isTime()) {
        return sign + formatDuration(fabs(to - from));
    }
    double difference = fabs(toAxisValue(to) - toAxisValue(from));
    static const int DIGITS = 4;
    return sign + (axis.type == AXIS_LOGARITHMIC ? formatDigits(difference, DIGITS, axis.unit)
                                                 : formatValue(difference, axis.unit, getTimeDecimals(getSecondsPerPixel())));
}

double getFirst() {
    return getFirstTime();
}

double getLast() {
    return isRecording() ? getRecordingEnd() : getTime();
}

////////////////////////////////////////////////////////////////////////////////
// The cursors

double getCursor(int cursor) {
    return g_view->cursors[cursor];
}

void setCursor(int cursor, double time) {
    g_view->cursors[cursor] = time;
    g_view->selectedValueCursor = -1;
    g_isSceneChanged = true;
}

int getActiveCursor() {
    return g_view->activeCursor;
}

void setActiveCursor(int cursor) {
    if (g_view->activeCursor != cursor || g_view->selectedValueCursor != -1) {
        g_view->activeCursor = cursor;
        g_view->selectedValueCursor = -1;
        g_isSceneChanged = true;
    }
}

void showTime(double time) {
    if (time < g_view->start || time >= getEnd()) {
        setStart(time - getSpan() / 2);
    }
}

bool getRange(double &from, double &to) {
    if (areBothCursorsSet() && !g_view->isShownMeasured) {
        from = std::min(g_view->cursors[0], g_view->cursors[1]);
        to = std::max(g_view->cursors[0], g_view->cursors[1]);
        return true;
    }
    from = getStart();
    to = isRecording() ? std::min(getEnd(), getRecordingEnd()) : getEnd();
    return false;
}

bool isShownMeasured() {
    return g_view->isShownMeasured;
}

bool areBothCursorsSet() {
    return !isNaN(g_view->cursors[0]) && !isNaN(g_view->cursors[1]) && g_view->cursors[0] != g_view->cursors[1];
}

void setShownMeasured(bool isShownMeasured) {
    g_view->isShownMeasured = isShownMeasured;
    g_isSceneChanged = true;
}

double getValueCursor(int cursor) {
    return g_view->valueCursors[cursor];
}

void setValueCursor(int cursor, double value) {
    g_view->valueCursors[cursor] = value;
    g_view->selectedValueCursor = cursor;
    g_isSceneChanged = true;
}

int getSelectedValueCursor() {
    return getValueCursorTrace() != -1 ? g_view->selectedValueCursor : -1;
}

void selectValueCursor(int cursor) {
    if (g_view->selectedValueCursor != cursor) {
        g_view->selectedValueCursor = cursor;
        g_isSceneChanged = true;
    }
}

int getValueCursorTrace() {
    if (!isNaN(g_view->valueCursors[0]) || !isNaN(g_view->valueCursors[1])) {
        for (size_t i = 0; i < g_view->traces.size(); i++) {
            if (isField(g_view->traces[i], g_view->valueCursorSource, g_view->valueCursorField)) {
                return (int)i;
            }
        }
    }
    return -1;
}

float toLaneValue(const Trace &trace, double value) {
    return isLogarithmic(trace) ? (value > 0 ? (float)log10(value) : -INFINITY) : (float)value;
}

double fromLaneValue(const Trace &trace, float value) {
    return isLogarithmic(trace) ? pow(10, value) : value;
}

static void getLaneRange(const Trace &trace, float &min, float &max) {
    if (!isLogarithmic(trace)) {
        const LaneScale &scale = getLaneScale(trace.getUnit());
        min = scale.min;
        max = scale.max;
    } else if (!getShownLogarithmicRange(trace.getUnit(), min, max)) {
        min = 0;
        max = 1;
    }
}

void setValueCursorTrace(int index) {
    const Trace *trace = getTrace(index);
    if (trace && trace->isKnown && !trace->isBits()) {
        float min;
        float max;
        getLaneRange(*trace, min, max);
        g_view->valueCursorSource = trace->sourceKey;
        g_view->valueCursorField = trace->fieldName;
        g_view->valueCursors[0] = fromLaneValue(*trace, min + (max - min) / 4);
        g_view->valueCursors[1] = fromLaneValue(*trace, max - (max - min) / 4);
    } else {
        g_view->valueCursors[0] = g_view->valueCursors[1] = NAN;
    }
    g_view->selectedValueCursor = -1;
    g_isSceneChanged = true;
}

void moveValueCursor(int cursor, int steps) {
    const Trace *trace = getTrace(getValueCursorTrace());
    if (!trace) {
        return;
    }
    float min;
    float max;
    getLaneRange(*trace, min, max);
    float value = isNaN(g_view->valueCursors[cursor]) ? (min + max) / 2 : toLaneValue(*trace, g_view->valueCursors[cursor]);
    value += (float)steps * (max - min) / VALUE_CURSOR_STEPS;
    setValueCursor(cursor, fromLaneValue(*trace, std::clamp(value, min, max)));
}

////////////////////////////////////////////////////////////////////////////////
// The catalog

std::string getUninstalledName(const SourceInfo &info, const std::string &sourceKey) {
    // the last characters are enough to tell them apart
    static const size_t MAX_SERIAL_LENGTH = 6;
    std::string serial = info.serialNumber;
    if (serial.size() > MAX_SERIAL_LENGTH) {
        serial = "..." + serial.substr(serial.size() - MAX_SERIAL_LENGTH);
    }
    return serial.empty() ? sourceKey : info.moduleName + " " + serial;
}

static std::string getSourceName(const CatalogEntry &entry) {
    if (entry.isInUse) {
        return entry.slotIndex < 0 ? entry.source.info.moduleName : labels_and_colors::getSlotLabelOrDefault(entry.slotIndex);
    }
    return getUninstalledName(entry.source.info, entry.source.key);
}

std::string getRecordingName(int64_t id, const std::string &name) {
    return name.empty() ? "Recording " + std::to_string(id) : name;
}

static std::string getChannelName(const CatalogEntry &entry) {
    if (entry.isInUse && entry.slotIndex >= 0) {
        const char *label = labels_and_colors::getChannelLabelOrDefault({ entry.slotIndex, entry.field.info.channel });
        if (label && *label) {
            return label;
        }
    }
    return "Ch" + std::to_string(entry.field.info.channel + 1);
}

std::vector<CatalogField> makeCatalog(const std::vector<CatalogEntry> &entries) {
    std::vector<CatalogField> catalog;
    for (const auto &entry : entries) {
        CatalogField field;
        field.sourceKey = entry.source.key;
        field.sourceName = getSourceName(entry);
        field.info = entry.field.info;
        field.fieldLabel = field.info.label.empty() ? field.info.name : field.info.label;
        field.isInUse = entry.isInUse;
        field.slotIndex = entry.isInUse ? entry.slotIndex : -1;
        // the labels are unique only in a channel
        for (const auto &other : entries) {
            if (other.source.id == entry.source.id && other.field.info.label == field.info.label &&
                other.field.info.channel != field.info.channel) {
                field.fieldLabel = getChannelName(entry) + " " + field.fieldLabel;
                break;
            }
        }
        // A field whose unit or bits have changed is there twice, the last one is the new one.
        auto same = std::find_if(catalog.begin(), catalog.end(), [&](const CatalogField &other) {
            return other.sourceKey == field.sourceKey && other.info.name == field.info.name;
        });
        if (same != catalog.end()) {
            *same = field;
        } else {
            catalog.push_back(field);
        }
    }
    std::stable_sort(catalog.begin(), catalog.end(), [](const CatalogField &a, const CatalogField &b) {
        auto getOrder = [](const CatalogField &field) {
            return !field.isInUse ? NUM_SLOTS + 1 : field.slotIndex < 0 ? NUM_SLOTS : field.slotIndex;
        };
        int orderA = getOrder(a);
        int orderB = getOrder(b);
        return orderA != orderB ? orderA < orderB : orderA > NUM_SLOTS && a.sourceKey < b.sourceKey;
    });
    return catalog;
}

static void setCatalog(const std::vector<CatalogEntry> &entries) {
    g_view->catalogRevision = g_nextCatalogRevision++;
    g_view->catalog = makeCatalog(entries);
}

// The first values of different units of the module in the slot, -1: of the first module. Of a
// power supply a voltage, a current and a power.
static void addDefaultTraces(int slotIndex) {
    static const size_t MAX_DEFAULT_TRACES = 3;
    for (const auto &field : g_view->catalog) {
        if (g_view->traces.size() == MAX_DEFAULT_TRACES || !field.isInUse || field.slotIndex < 0) {
            break;
        }
        if (slotIndex == -1) {
            slotIndex = field.slotIndex;
        }
        bool isOther = std::all_of(g_view->traces.begin(), g_view->traces.end(), [&](const Trace &trace) {
            return trace.getUnit() != (Unit)field.info.unit;
        });
        if (field.slotIndex == slotIndex && field.info.bits == 0 && isOther) {
            addTrace(field);
        }
    }
}

static void setTraceField(Trace &trace) {
    auto field = std::find_if(g_view->catalog.begin(), g_view->catalog.end(), [&](const CatalogField &field) {
        return field.sourceKey == trace.sourceKey && field.info.name == trace.fieldName;
    });
    trace.isKnown = field != g_view->catalog.end();
    if (trace.isKnown) {
        if (!field->info.isSame(trace.field.info)) {
            trace.loaded = Trace::Range();
            trace.points.clear();
        }
        trace.field = *field;
    }
}

static void requestCatalog() {
    CatalogResult request;
    request.request = ++g_catalogRequest;
    request.result = RESULT_OFF;
    auto setResult = [](CatalogResult &&result) {
        std::lock_guard<std::mutex> lock(g_resultsMutex);
        g_hasCatalogResult = true;
        g_catalogResult = std::move(result);
    };
    g_catalogTime = getMonotonicTime();
    g_isCatalogRequested = true;
    bool isModuleNeeded = g_isModulePage && g_moduleKey.empty();
    int slotIndex = g_moduleSlotIndex;
    bool ok = post("history_view/catalog", [setResult, request, isModuleNeeded, slotIndex]() mutable {
        request.result = history::getCatalog(request.entries);
        auto module = std::find_if(request.entries.begin(), request.entries.end(), [&](const CatalogEntry &entry) {
            return isModuleNeeded && entry.isInUse && entry.slotIndex == slotIndex;
        });
        if (module != request.entries.end()) {
            request.result = getSourceView(module->source.key, request.moduleView);
        }
        setResult(std::move(request));
    });
    if (!ok) {
        setResult(std::move(request));
    }
}

////////////////////////////////////////////////////////////////////////////////
// The recording

// The name of the module and the label of the field. A recording of a script has no modules, and
// a column can be without a label.
static std::vector<CatalogField> makeColumns(const RecordingInfo &info) {
    const dlog_file::Parameters &parameters = *info.parameters;
    std::vector<CatalogField> columns;
    for (int i = 0; i < parameters.numYAxes; i++) {
        const dlog_file::YAxis &axis = parameters.yAxes[i];
        CatalogField column;
        column.sourceKey = std::to_string(axis.slot) + axis.module;
        column.sourceName = axis.slotLabel[0] ? axis.slotLabel : axis.module;
        column.fieldLabel = axis.label[0] ? axis.label : "Y" + std::to_string(i + 1);
        column.info.name = std::to_string(i);
        column.info.label = axis.label;
        column.info.color = axis.color;
        column.info.unit = (uint16_t)axis.unit;
        column.info.bits = axis.dataType == dlog_file::DATA_TYPE_BIT ? 1 : 0;
        column.info.channel = axis.channel > 0 ? axis.channel - 1 : 0;
        column.channelColor = axis.channelColor;
        column.isInUse = true;
        column.slotIndex = -1;
        for (int j = 0; j < parameters.numYAxes; j++) {
            const dlog_file::YAxis &other = parameters.yAxes[j];
            if (axis.channelLabel[0] && other.slot == axis.slot && other.channel != axis.channel && !strcmp(other.label, axis.label)) {
                column.fieldLabel = std::string(axis.channelLabel) + " " + column.fieldLabel;
                break;
            }
        }
        if (!info.isFile) {
            const RecordingColumn &stored = info.stored.columns[i];
            column.sourceKey = stored.sourceKey;
            // (a module that is not in a slot has no channel, BB3+ itself has one)
            if (axis.slot == 0 && !axis.channelColor[0]) {
                column.sourceName = getUninstalledName(stored.source, stored.sourceKey);
            }
            if (stored.info.bits > 0 && stored.bit == -1) {
                // all of them are one trace
                column.fieldLabel = stored.info.label.empty() ? stored.info.name : stored.info.label;
                column.info.bits = stored.info.bits;
            }
        }
        columns.push_back(column);
    }
    // the columns of a module are one after the other
    std::vector<CatalogField> sorted;
    for (const auto &column : columns) {
        auto last = std::find_if(sorted.rbegin(), sorted.rend(), [&](const CatalogField &field) { return field.sourceKey == column.sourceKey; });
        sorted.insert(last == sorted.rend() ? sorted.end() : last.base(), column);
    }
    return sorted;
}

static bool isSameColumn(const CatalogField &a, const CatalogField &b) {
    return a.sourceKey == b.sourceKey && a.getName() == b.getName() && a.info.isSame(b.info);
}

static HorizontalAxis makeAxis(const RecordingInfo &info) {
    const dlog_file::XAxis &xAxis = info.parameters->xAxis;
    HorizontalAxis axis;
    axis.unit = xAxis.unit;
    axis.type = xAxis.scaleType == dlog_file::SCALE_LOGARITHMIC ? AXIS_LOGARITHMIC : xAxis.unit == UNIT_SECOND ? AXIS_ELAPSED : AXIS_VALUE;
    return axis;
}

// All of it, or the newest rows while it is in progress.
static void showWholeRecording() {
    bool isFollowing = canFollow();
    g_recordingView.isFollowing = isFollowing;
    g_recordingView.isWhole = !isFollowing;
    g_recordingView.fixedSpan = 0;
}

static void addColumnTraces(View &view) {
    view.traces.clear();
    view.hiddenTraces.clear();
    for (const auto &column : view.catalog) {
        addTrace(column);
    }
}

static void clearScales(View &view) {
    view.scales.clear();
    view.laneScales.clear();
    view.grownRanges.clear();
}

// All but the time and the traces, as they were the last time.
static void setSavedSettings(View &view, const SavedView &saved) {
    view.isOverlay = saved.isOverlay;
    view.isDrawerOpen = saved.isDrawerOpen;
    view.drawerTab = (DrawerTab)saved.drawerTab;
    std::copy(std::begin(saved.cursors), std::end(saved.cursors), view.cursors);
    std::copy(std::begin(saved.valueCursors), std::end(saved.valueCursors), view.valueCursors);
    view.valueCursorSource = saved.valueCursorSource;
    view.valueCursorField = saved.valueCursorField;
    view.activeCursor = saved.activeCursor < NUM_CURSORS ? saved.activeCursor : 0;
    view.selectedValueCursor = saved.activeCursor < NUM_CURSORS ? -1 : saved.activeCursor - NUM_CURSORS;
    view.isShownMeasured = saved.isShownMeasured;
    clearScales(view);
    for (const auto &scale : saved.scales) {
        view.scales[(Unit)scale.unit] = scale;
    }
    view.analysis = saved.analysis;
    view.zoom = saved.zoom;
}

// The view is shown.
static void setSavedStart(const SavedView &saved) {
    g_view->isFollowing = false;
    g_view->isWhole = false;
    g_view->fixedSpan = saved.span;
    g_view->timeStep = getStepOfSpan(saved.span);
    g_view->start = saved.start;
    limitStart();
}

static void setSavedRecordingView(const SavedView &saved) {
    View &view = g_recordingView;
    setSavedSettings(view, saved);
    g_areChannelColors = saved.channelColors;
    if (saved.numColumns == (int)view.catalog.size()) {
        view.traces.clear();
        for (const auto &savedTrace : saved.traces) {
            auto column = std::find_if(view.catalog.begin(), view.catalog.end(), [&](const CatalogField &field) {
                return field.info.name == savedTrace.fieldName;
            });
            if (column != view.catalog.end() && findTrace(column->sourceKey, column->info.name) == -1) {
                Trace &trace = newTrace(view, savedTrace);
                trace.sourceKey = column->sourceKey;
                trace.isKnown = true;
                trace.field = *column;
            }
        }
        view.hiddenTraces = saved.hiddenTraces;
    } else {
        addColumnTraces(view);
    }

    if (saved.position == SavedView::POSITION_FIXED && saved.span > 0 && saved.span < getRecordingEnd() - getFirstTime()) {
        setSavedStart(saved);
    } else {
        showWholeRecording();
        view.timeStep = saved.position == SavedView::POSITION_NEWEST ? findLongerStep(getAxisSteps(view.axis.type), saved.perDivision)
                                                                     : findTimeStep(DEFAULT_RECORDING_DIVISION);
        view.fixedSpan = view.isFollowing && saved.position == SavedView::POSITION_NEWEST ? saved.span : 0;
    }
}

// The first time, after a recording with other columns: as the history, with all its columns.
static void setDefaultRecordingView() {
    View &view = g_recordingView;
    view.isOverlay = g_historyView.isOverlay;
    view.isDrawerOpen = g_historyView.isDrawerOpen;
    view.drawerTab = g_historyView.drawerTab;
    g_areChannelColors = persist_conf::devConf.historyView.channelColors;
    view.cursors[0] = view.cursors[1] = NAN;
    view.activeCursor = 0;
    view.valueCursors[0] = view.valueCursors[1] = NAN;
    view.selectedValueCursor = -1;
    view.isShownMeasured = false;
    clearScales(view);
    addColumnTraces(view);
    showWholeRecording();
    view.timeStep = findTimeStep(DEFAULT_RECORDING_DIVISION);
    view.analysis = g_historyView.analysis;
    // it is a field of the history
    view.analysis.voltageSource[0] = view.analysis.voltageField[0] = 0;
    view.zoom = AnalysisZoom();
}

// Another recording is read. It is shown as the last time. One that was not shown yet is shown as the one
// before if it has the same columns and axis, so the runs of a test can be compared.
static void setRecording(const RecordingInfo &info) {
    View &view = g_recordingView;
    HorizontalAxis axis = makeAxis(info);
    std::vector<CatalogField> columns = makeColumns(info);
    bool isSame = view.hasCatalog && axis.type == view.axis.type && axis.unit == view.axis.unit &&
        fabs(info.rowAxis.step - g_rowStep) <= 0.05 * g_rowStep &&
        std::equal(columns.begin(), columns.end(), view.catalog.begin(), view.catalog.end(), isSameColumn);

    g_recordingId = info.id;
    g_isRecordingLive = info.isLive;
    g_rowStep = info.rowAxis.step;
    view.id = g_nextViewId++;
    view.axis = axis;
    view.catalog = columns;
    view.catalogRevision = g_nextCatalogRevision++;
    view.hasCatalog = true;
    view.events = Events();
    view.areEventsRequested = false;
    view.reloadEvents = true;
    view.statisticsFrom = NAN;
    view.areStatisticsRequested = false;
    view.areSamplesMeasured = false;
    view.areCursorsRequested = false;

    SavedView saved;
    saved.analysis = g_historyView.analysis;
    bool isInFile = info.edits && readDlogView(*info.edits, *info.parameters, labels_and_colors::getPaletteColorText, saved);
    if (isInFile || readSavedView(info.savedView, saved)) {
        setSavedRecordingView(saved);
    } else if (isSame) {
        // the results of the other recording can still come
        std::vector<Trace> traces;
        traces.swap(view.traces);
        for (const auto &trace : traces) {
            newTrace(view, getTraceSettings(trace));
        }
        view.laneScales.clear();
        view.grownRanges.clear();
        for (auto &trace : view.traces) {
            setTraceField(trace);
        }
        if (view.isWhole || view.isFollowing) {
            if (view.isWhole && canFollow()) {
                view.timeStep = g_liveTimeStep != -1 ? g_liveTimeStep : findTimeStep(DEFAULT_RECORDING_DIVISION);
            }
            showWholeRecording();
        }
        limitStart();
    } else {
        setDefaultRecordingView();
    }
    view.timeStep = std::max(view.timeStep, getMinTimeStep());
    g_isSceneChanged = true;
    // Nothing is written into a file until the user changes something.
    bool isOnlyInHistory = info.stored.id && !canEditRecording();
    g_recordingSaver.start(isOnlyInHistory ? info.savedView : writeSavedView(makeRecordingView()), saveRecordingView);
}

static void updateRecordingView() {
    updateRecording();
    const RecordingInfo &info = getRecordingInfo();
    if (info.state != RECORDING_READY) {
        return;
    }
    View &view = g_recordingView;
    if (info.id != g_recordingId) {
        setRecording(info);
    }
    if (g_isRecordingLive && !info.isLive) {
        // it is finished: all of it
        g_isRecordingLive = false;
        g_liveTimeStep = view.timeStep;
        view.isWhole = view.isWhole || view.isFollowing;
        view.isFollowing = false;
        if (view.isWhole) {
            view.fixedSpan = 0;
        }
        view.grownRanges.clear();
        // also the points: the last ones can be made of only a part of the samples
        reload();
        g_isSceneChanged = true;
    }
    if (g_rowStep != info.rowAxis.step) {
        g_rowStep = info.rowAxis.step;
        reload();
    }
    view.axis.length = getRecordingEnd() - info.rowAxis.first;
}

static bool isRecordingReady() {
    return getRecordingInfo().state == RECORDING_READY && getRecordingInfo().id == g_recordingId;
}

////////////////////////////////////////////////////////////////////////////////
// The history of a module

// Everything as it is when the page of a module is opened the first time, without the traces.
static void resetModuleView() {
    g_moduleView = View();
    g_moduleView.id = g_nextViewId++;
    g_moduleView.source = &g_historySource;
    g_moduleView.catalogRevision = g_nextCatalogRevision++;
    g_moduleView.timeStep = findTimeStep(DEFAULT_MODULE_DIVISION);
    g_moduleView.analysis = g_historyView.analysis;
}

// The catalog has the module: it is shown as the last time.
static void setModule(const std::string &sourceKey, const std::string &savedText, bool canSave) {
    View &view = g_moduleView;
    g_moduleKey = sourceKey;
    SavedView saved;
    saved.analysis = view.analysis;
    auto shown = g_shownModules.find(sourceKey);
    bool isShownBefore = shown != g_shownModules.end();
    if (isShownBefore) {
        saved = shown->second;
    }
    if (isShownBefore || readSavedView(savedText, saved)) {
        setSavedSettings(view, saved);
        for (const auto &trace : saved.traces) {
            newTrace(view, trace);
        }
        if (saved.position == SavedView::POSITION_FIXED && saved.span > 0) {
            setSavedStart(saved);
        } else {
            view.timeStep = findLongerStep(getAxisSteps(view.axis.type), saved.perDivision);
            view.fixedSpan = saved.span;
            follow();
        }
    }
    if (view.traces.empty()) {
        addDefaultTraces(g_moduleSlotIndex);
    }
    g_isSceneChanged = true;
    g_moduleSaver.start(savedText, canSave ? [sourceKey](const std::string &text) { setSourceView(sourceKey, text); } : ViewSaver::SaveText());
}

////////////////////////////////////////////////////////////////////////////////
// How a recording or the history of a module is shown

static SavedView makeSavedView(const View &view) {
    SavedView result;
    // what changes by itself is not saved
    if (view.isFollowing) {
        result.position = SavedView::POSITION_NEWEST;
        result.perDivision = getAxisSteps(view.axis.type)[view.timeStep];
        result.span = roundSpan(view.fixedSpan);
    } else if (!view.isWhole) {
        result.position = SavedView::POSITION_FIXED;
        result.span = roundSpan(view.fixedSpan > 0 ? view.fixedSpan : getAxisSteps(view.axis.type)[view.timeStep] * g_chartWidth / PIXELS_PER_DIVISION);
        result.start = view.start;
    }
    std::copy(std::begin(view.cursors), std::end(view.cursors), result.cursors);
    std::copy(std::begin(view.valueCursors), std::end(view.valueCursors), result.valueCursors);
    result.valueCursorSource = view.valueCursorSource;
    result.valueCursorField = view.valueCursorField;
    result.activeCursor = view.selectedValueCursor != -1 ? NUM_CURSORS + view.selectedValueCursor : view.activeCursor;
    result.isShownMeasured = view.isShownMeasured;
    for (const auto &trace : view.traces) {
        result.traces.push_back(getTraceSettings(trace));
    }
    result.hiddenTraces = view.hiddenTraces;
    for (const auto &scale : view.scales) {
        result.scales.push_back(scale.second);
    }
    result.isOverlay = view.isOverlay;
    result.isDrawerOpen = view.isDrawerOpen;
    result.drawerTab = view.drawerTab;
    result.analysis = view.analysis;
    result.zoom = view.zoom;
    return result;
}

static SavedView makeRecordingView() {
    SavedView view = makeSavedView(g_recordingView);
    view.numColumns = (int)g_recordingView.catalog.size();
    view.channelColors = g_areChannelColors;
    // the names of the columns are enough
    for (auto *traces : { &view.traces, &view.hiddenTraces }) {
        for (auto &trace : *traces) {
            trace.sourceKey.clear();
        }
    }
    view.valueCursorSource.clear();
    view.analysis.voltageSource[0] = 0;
    view.zoom.sourceKey.clear();
    return view;
}

static std::string makeRecordingText() {
    // a file that is still written can't have it
    bool canSave = isRecordingReady() && (getRecordingInfo().stored.id || canEditRecording());
    return canSave ? writeSavedView(makeRecordingView()) : "";
}

// In the history, and in the DLOG file if it has one.
static void saveRecordingView(const std::string &text) {
    const RecordingInfo &info = getRecordingInfo();
    if (info.stored.id) {
        setRecordingView(info.stored.id, text);
    }
    if (canEditRecording()) {
        SavedView view = makeRecordingView();
        auto parameters = info.parameters;
        editRecording("view", [view, parameters](dlog_file::Edits &edits) {
            writeDlogView(view, *parameters, getFileColumns(parameters->numYAxes), labels_and_colors::getPaletteColorText, edits);
        });
    }
}

static std::string makeModuleText() {
    if (g_moduleKey.empty()) {
        return "";
    }
    SavedView view = makeSavedView(g_moduleView);
    // when BB3+ is started again the page follows the newest data, as the one opened from the settings
    view.position = SavedView::POSITION_NEWEST;
    view.perDivision = getAxisSteps(g_moduleView.axis.type)[g_moduleView.timeStep];
    view.start = view.span = 0;
    view.cursors[0] = view.cursors[1] = NAN;
    view.valueCursors[0] = view.valueCursors[1] = NAN;
    view.activeCursor = 0;
    AnalysisZoom zoom;
    zoom.sourceKey = view.zoom.sourceKey;
    zoom.fieldName = view.zoom.fieldName;
    view.zoom = zoom;
    return writeSavedView(view);
}

static void keepModule() {
    if (!g_moduleKey.empty()) {
        g_moduleSaver.save();
        g_shownModules[g_moduleKey] = makeSavedView(g_moduleView);
        g_moduleKey.clear();
    }
}

void ViewSaver::start(const std::string &savedText, SaveText saveText) {
    m_saveText = saveText;
    m_savedText = savedText;
    m_text = "";
    m_time = getMonotonicTime();
}

void ViewSaver::save() {
    std::string text = m_saveText ? m_makeText() : "";
    if (!text.empty() && text != m_savedText) {
        m_savedText = text;
        m_saveText(text);
    }
}

void ViewSaver::update() {
    if (!m_saveText || getMonotonicTime() - m_time < SAVE_VIEW_INTERVAL) {
        return;
    }
    m_time = getMonotonicTime();
    std::string text = m_makeText();
    // not while it is changed, e.g. the chart is dragged
    if (text == m_text) {
        save();
    }
    m_text = text;
}

////////////////////////////////////////////////////////////////////////////////
// The points of the traces

// The points of a period start at its multiples, of a recording from its first row.
static double alignDown(double time, double period) {
    double first = getFirstTime();
    return first + floor((time - first) / period + 1e-6) * period;
}

static double alignUp(double time, double period) {
    double first = getFirstTime();
    return first + ceil((time - first) / period - 1e-6) * period;
}

// limit: there is nothing after it
static void requestPoints(Trace &trace, double from, double to, double period, bool isTail, double limit) {
    PointsResult request;
    request.traceId = trace.id;
    request.request = g_nextRequest++;
    request.range = { from, to, period };
    request.isTail = isTail;
    request.result = RESULT_OFF;
    std::string sourceKey = trace.sourceKey;
    std::string fieldName = trace.fieldName;
    DataSource *source = g_view->source;
    bool isNewest = to >= limit;
    // a request that has not started yet is replaced
    bool ok = source->post("points" + std::to_string(trace.id), [source, request, sourceKey, fieldName, isNewest]() mutable {
        TimeRange range = { request.range.from, request.range.to };
        double period = request.range.period;
        request.result = source->extendToSamples(sourceKey, fieldName, period, true, !isNewest, range);
        if (request.result == RESULT_OK) {
            request.result = source->getPoints(sourceKey, fieldName, range.from, range.to, period, request.points);
        }
        std::lock_guard<std::mutex> lock(g_resultsMutex);
        g_pointsResults.push_back(std::move(request));
    });
    if (ok) {
        trace.request = request.request;
        trace.requested = isTail ? Trace::Range{ trace.loaded.from, to, period } : request.range;
        trace.tailTime = getMonotonicTime();
        trace.limit = limit;
    } else {
        g_isOff = true;
    }
}

// Asks for the points if there are not enough of them around the time shown.
static void updatePoints(Trace &trace) {
    if (!trace.isKnown) {
        return;
    }
    double pixel = getSecondsPerPixel();
    double span = getSpan();
    double period;
    double limit = getReadyEnd();
    if (isRecording()) {
        period = getPointPeriod(getRecordingInfo(), pixel);
        if (!getRecordingInfo().isFile) {
            limit = alignUp(limit, period);
        }
    } else {
        period = pixel;
        limit = alignUp(limit, period);
    }
    double first = getFirstTime();
    double neededFrom = std::max(g_view->start - span / 2, first);
    // The chart can end before the newest data that is asked for.
    bool needsNewest = g_view->isFollowing && !isRecording();
    double neededTo = needsNewest ? limit : std::min(g_view->start + 1.5 * span, limit);
    if (neededTo <= neededFrom) {
        return;
    }

    const Trace::Range &have = trace.request ? trace.requested : trace.loaded;
    if (have.period == period && have.from <= neededFrom) {
        bool isLoaded = have.to >= neededTo;
        if (isLoaded) {
            // The newest samples come a little later than their time, and the line goes on to the first one
            // after what is read. (the rows of a file are here at once)
            bool isComplete = limit <= trace.limit || have.to <= trace.limit - MAX_FOLLOW_DELAY;
            if (isComplete || (isRecording() && getRecordingInfo().isFile)) {
                return;
            }
            neededTo = have.to;
        }
        // only the newest part
        double overlap = std::max(TAIL_OVERLAP, 2 * period);
        if (isRecording()) {
            overlap = getRecordingInfo().isFile ? period : std::max(RECORDING_TAIL_OVERLAP, 2 * period);
        }
        double from = std::max(alignDown(have.to - overlap, period), first);
        double interval = !isLoaded && (isRecording() || getTimePerDivision() < 1) ? SHORT_TAIL_INTERVAL : TAIL_INTERVAL;
        if (have.to > g_view->start && (from > have.from || isRecording()) && (neededTo - from) / period < 2 * g_chartWidth) {
            if (!trace.request && getMonotonicTime() - trace.tailTime >= interval) {
                requestPoints(trace, from, neededTo, period, true, limit);
            }
            return;
        }
        // a short time: everything again
        if (have.to > g_view->start && (trace.request || getMonotonicTime() - trace.tailTime < interval)) {
            return;
        }
    }

    double start = g_view->start - span;
    if (needsNewest) {
        // the last sample of a slow rule too, the chart ends with it if there is nothing newer
        start = std::min(start, limit - MAX_FOLLOW_DELAY);
    }
    double from = std::max(alignDown(start, period), first);
    double to = needsNewest ? limit : std::min(alignUp(g_view->start + 2 * span, period), limit);
    requestPoints(trace, from, to, period, false, limit);
}

static void takePoints(PointsResult &result) {
    auto trace = std::find_if(g_view->traces.begin(), g_view->traces.end(), [&](const Trace &trace) { return trace.id == result.traceId; });
    if (trace == g_view->traces.end()) {
        return;
    }
    if (trace->request == result.request) {
        trace->request = 0;
    }
    if (result.result == RESULT_OFF) {
        g_isOff = true;
        return;
    }
    if (result.isTail) {
        if (trace->loaded.period != result.range.period || result.range.from > trace->loaded.to) {
            return;
        }
        auto first = std::lower_bound(trace->points.begin(), trace->points.end(), result.range.from, [](const DataPoint &point, double time) {
            return point.time < time;
        });
        trace->points.erase(first, trace->points.end());
        // The new part starts with the sample before it, which is there again. Its time can be a bit different now: the
        // times are corrected by the sync pulses.
        while (!trace->points.empty() && !result.points.empty() &&
               trace->points.back().time + trace->points.back().length / 2 >= result.points[0].time) {
            trace->points.pop_back();
        }
        trace->points.insert(trace->points.end(), result.points.begin(), result.points.end());
        trace->loaded.to = result.range.to;
        // what is far to the left is not kept
        double from = g_view->start - 2 * getSpan();
        if (from > trace->loaded.from + getSpan()) {
            trace->points.erase(trace->points.begin(), std::lower_bound(trace->points.begin(), trace->points.end(), from, [](const DataPoint &point, double time) {
                return point.time < time;
            }));
            trace->loaded.from = from;
        }
    } else {
        trace->points = std::move(result.points);
        trace->loaded = result.range;
    }
    g_isSceneChanged = true;
}

////////////////////////////////////////////////////////////////////////////////
// The events

static const ShownEventType EVENT_TYPES[] = {
    { EVENT_STARTED, "BB3+ started", gui::COLOR_ID_FG_MUTED },
    { EVENT_STOPPED, "BB3+ shut down", gui::COLOR_ID_FG_MUTED },
    { EVENT_MODULE_STARTED, "Module started", gui::COLOR_ID_FG_MUTED },
    { EVENT_MODULE_STOPPED, "Module stopped", gui::COLOR_ID_FG_MUTED },
    { EVENT_OUTPUT_ON, "Output on", gui::COLOR_ID_ON },
    { EVENT_OUTPUT_OFF, "Output off", gui::COLOR_ID_FG_MUTED },
    { EVENT_TRIP, "Protection", gui::COLOR_ID_ERROR },
    { EVENT_SAMPLES_LOST, "Samples lost", gui::COLOR_ID_WARNING },
    { EVENT_BOOKMARK, "Bookmark", gui::COLOR_ID_BOOKMARK },
    { EVENT_RECORDING_STARTED, "Recording started", gui::COLOR_ID_FG_MUTED },
    { EVENT_RECORDING_STOPPED, "Recording stopped", gui::COLOR_ID_FG_MUTED },
    { EVENT_CLOCK, "Clock changed", gui::COLOR_ID_WARNING },
    { EVENT_ERROR, "Error", gui::COLOR_ID_ERROR },
    { EVENT_WARNING, "Warning", gui::COLOR_ID_WARNING },
};

const ShownEventType *findEventType(const history::Event &event) {
    for (const auto &type : EVENT_TYPES) {
        if (event.type == type.type) {
            return &type;
        }
    }
    return nullptr;
}

static void requestEvents() {
    double span = getSpan();
    double from = g_view->start - span;
    double to = g_view->start + 2 * span;

    std::vector<std::string> sourceKeys;
    for (const auto &trace : g_view->traces) {
        if (std::find(sourceKeys.begin(), sourceKeys.end(), trace.sourceKey) == sourceKeys.end()) {
            sourceKeys.push_back(trace.sourceKey);
        }
    }

    g_view->eventsTime = getMonotonicTime();
    g_view->eventsFrom = from;
    g_view->eventsTo = std::min(to, getReadyEnd());
    g_view->reloadEvents = false;
    g_eventsRequest = g_nextRequest++;
    uint32_t request = g_eventsRequest;
    double readyTo = g_view->eventsTo;
    DataSource *source = g_view->source;
    g_view->areEventsRequested = source->post("events", [source, request, from, to, readyTo, sourceKeys]() {
        std::vector<std::string> types;
        for (const auto &type : EVENT_TYPES) {
            types.push_back(type.type);
        }
        EventsResult result;
        result.request = request;
        result.events.from = from;
        result.events.to = readyTo;
        result.result = source->getEvents(sourceKeys, types, from, to, MAX_EVENTS, result.events.events, result.events.detail);
        std::lock_guard<std::mutex> lock(g_resultsMutex);
        g_eventsResults.push_back(std::move(result));
    });
}

static void updateEvents() {
    double end = getReadyEnd();
    double span = getSpan();
    bool isLeft = g_view->eventsFrom > g_view->start - span / 4 || g_view->eventsFrom < g_view->start - 4 * span;
    bool isRight = g_view->eventsTo < std::min(g_view->start + span * 1.25, end);
    if (g_view->reloadEvents || isLeft || (isRight && g_view->eventsTo < getEnd() - span / 4 && !g_view->areEventsRequested) ||
        (isRight && getMonotonicTime() - g_view->eventsTime >= EVENTS_INTERVAL && !g_view->areEventsRequested)) {
        requestEvents();
    }
}

static std::string getEventSource(const history::Event &event) {
    if (event.slotIndex < 0) {
        return "";
    }
    for (const auto &field : g_view->catalog) {
        if (field.sourceKey == event.sourceKey) {
            return field.sourceName;
        }
    }
    return event.sourceKey;
}

void makeEventItems() {
    g_eventItems.clear();
    // (the last point of a recording is at the end)
    double end = getEnd() + getSecondsPerPixel() / 2;
    for (const auto &event : g_view->events.events) {
        if (event.time < g_view->start || event.time >= end) {
            continue;
        }
        const ShownEventType *type = findEventType(event);
        if (!type) {
            continue;
        }
        EventItem item;
        item.time = event.time;
        item.color = type->color;
        item.title = type->title;
        item.source = getEventSource(event);
        item.recordingId = 0;
        item.isEditable = event.type == EVENT_BOOKMARK && isRecording() && canEditRecording();
        item.text = event.text;
        if (event.type == EVENT_RECORDING_STARTED || event.type == EVENT_RECORDING_STOPPED) {
            item.recordingId = (int64_t)event.value;
            item.source = getRecordingName(item.recordingId, event.text);
        } else if (event.type == EVENT_BOOKMARK || event.type == EVENT_ERROR || event.type == EVENT_WARNING) {
            // what it says is more than what it is
            if (!event.text.empty()) {
                item.title = event.text;
                item.source = item.source.empty() ? type->title : item.source;
            }
        } else if (event.type == EVENT_CLOCK) {
            item.source = event.text + " s";
        } else if (event.type == EVENT_TRIP && !event.text.empty()) {
            // "OVP tripped"
            item.title = event.text + " tripped";
        } else if (event.type == EVENT_STARTED || event.type == EVENT_SAMPLES_LOST) {
            if (!event.text.empty()) {
                item.source += (item.source.empty() ? "" : ": ") + event.text;
            }
        }
        // of all the fields of a module at once
        bool isSame = !g_eventItems.empty() && event.type == EVENT_SAMPLES_LOST && item.title == g_eventItems.back().title &&
            item.source == g_eventItems.back().source && g_eventItems.back().time - item.time < 1;
        if (!isSame) {
            g_eventItems.push_back(item);
        }
    }
}

const std::vector<EventItem> &getEventItems() {
    return g_eventItems;
}

void reload() {
    g_view->reloadEvents = true;
    for (auto &trace : g_view->traces) {
        trace.loaded = Trace::Range();
        trace.requested = Trace::Range();
        trace.request = 0;
        std::fill_n(trace.sampledCursors, NUM_CURSORS, NAN);
    }
    g_view->statisticsFrom = NAN;
}

bool canAddBookmark() {
    return isRecording() && isRecordingReady() && (getRecordingInfo().stored.id || canEditRecording());
}

void addBookmark(double time, const std::string &text) {
    const RecordingInfo &info = getRecordingInfo();
    if (info.stored.id) {
        history::addEvent(EVENT_BOOKMARK, -1, -1, text.c_str(), time + info.stored.triggerTime);
    }
    if (canEditRecording()) {
        // the row whose values a cursor there shows
        dlog_bookmarks::Bookmark bookmark = { info.rowAxis.getRowAt(time, info.numRows), text };
        editBookmarks([bookmark](std::vector<dlog_bookmarks::Bookmark> &bookmarks) {
            auto next = std::find_if(bookmarks.begin(), bookmarks.end(), [&](const auto &other) { return other.row > bookmark.row; });
            bookmarks.insert(next, bookmark);
        });
    }
    reload();
}

void changeBookmark(const EventItem &item, const std::string &text) {
    const RecordingInfo &info = getRecordingInfo();
    uint32_t row = info.rowAxis.getFirstRow(item.time);
    std::string oldText = item.text;
    editBookmarks([row, oldText, text](std::vector<dlog_bookmarks::Bookmark> &bookmarks) {
        auto bookmark = std::find_if(bookmarks.begin(), bookmarks.end(), [&](const auto &other) { return other.row == row && other.text == oldText; });
        if (bookmark == bookmarks.end()) {
            return;
        }
        if (text.empty()) {
            bookmarks.erase(bookmark);
        } else {
            bookmark->text = text;
        }
    });
    reload();
}

std::string getComment() {
    const RecordingInfo &info = getRecordingInfo();
    if (info.edits && info.edits->hasComment) {
        return info.edits->comment;
    }
    return info.stored.id ? info.stored.comment : info.parameters ? info.parameters->comment : "";
}

bool canChangeComment() {
    return isRecordingReady() && !getRecordingInfo().isLive && (getRecordingInfo().stored.id || canEditRecording());
}

void setComment(const std::string &comment) {
    int64_t id = getRecordingInfo().stored.id;
    if (canEditRecording()) {
        editRecording("", [comment](dlog_file::Edits &edits) {
            edits.hasComment = true;
            edits.comment = comment;
        });
    }
    if (id) {
        post("", [id, comment] { setRecordingComment(id, comment); });
        reloadRecording();
    }
}

////////////////////////////////////////////////////////////////////////////////
// The values between the cursors, or of the time shown

uint32_t getPossibleMeasurements(const Trace &trace) {
    if (!trace.isKnown || trace.isBits()) {
        return 0;
    }
    uint32_t measurements = (1u << dlog_file::NUM_MEASUREMENTS) - 1;
    if (!g_view->axis.isTime()) {
        measurements &= ~TIME_MEASUREMENTS;
    }
    return measurements;
}

uint32_t getMeasurements(const Trace &trace) {
    return (trace.measurements ? trace.measurements : getDefaultMeasurements(trace.getUnit())) & getPossibleMeasurements(trace);
}

void setMeasurements(int index, uint32_t measurements) {
    if (index >= 0 && index < (int)g_view->traces.size()) {
        Trace &trace = g_view->traces[index];
        // the ones only EEZ Studio shows stay
        measurements |= trace.measurements & ~getPossibleMeasurements(trace) & ~SavedView::NO_MEASUREMENTS;
        trace.measurements = measurements ? measurements : SavedView::NO_MEASUREMENTS;
        g_view->statisticsFrom = NAN;
        save();
    }
}

double getMeasuredValue(const Trace &trace, dlog_file::Measurement measurement) {
    if (!trace.hasStatistics) {
        return NAN;
    }
    const analysis::Measurements &samples = trace.sampleMeasurements;
    switch (measurement) {
    case dlog_file::MEASUREMENT_MEAN: return trace.statistics.getMean();
    case dlog_file::MEASUREMENT_RMS: return samples.rms;
    case dlog_file::MEASUREMENT_AC_RMS: return samples.acRms;
    case dlog_file::MEASUREMENT_MAX: return trace.statistics.max;
    case dlog_file::MEASUREMENT_MIN: return trace.statistics.min;
    case dlog_file::MEASUREMENT_PEAK_TO_PEAK: return (double)trace.statistics.max - trace.statistics.min;
    case dlog_file::MEASUREMENT_TOP: return samples.top;
    case dlog_file::MEASUREMENT_BASE: return samples.base;
    case dlog_file::MEASUREMENT_AMPLITUDE: return samples.amplitude;
    case dlog_file::MEASUREMENT_OVERSHOOT: return samples.overshoot;
    case dlog_file::MEASUREMENT_UNDERSHOOT: return samples.undershoot;
    case dlog_file::MEASUREMENT_FREQUENCY: return samples.frequency;
    case dlog_file::MEASUREMENT_PERIOD: return samples.period;
    case dlog_file::MEASUREMENT_RISE_TIME: return samples.riseTime;
    case dlog_file::MEASUREMENT_FALL_TIME: return samples.fallTime;
    case dlog_file::MEASUREMENT_POSITIVE_WIDTH: return samples.positiveWidth;
    case dlog_file::MEASUREMENT_NEGATIVE_WIDTH: return samples.negativeWidth;
    case dlog_file::MEASUREMENT_POSITIVE_DUTY: return samples.positiveDuty;
    case dlog_file::MEASUREMENT_NEGATIVE_DUTY: return samples.negativeDuty;
    case dlog_file::MEASUREMENT_INTEGRAL: return trace.statistics.integral;
    default: return NAN;
    }
}

bool getCursorRecord(const Trace &trace, int cursor, Record &record) {
    double time = g_view->cursors[cursor];
    if (isNaN(time)) {
        return false;
    }
    const DataPoint *point = getPointAt(trace, time);
    bool isPointShown = point && (point->isSample || trace.sampledCursors[cursor] != time);
    record = isPointShown ? point->record : trace.cursorRecords[cursor];
    return !isNaN(record.max);
}

double getCursorValue(const Trace &trace, int cursor) {
    Record record;
    return !getCursorRecord(trace, cursor, record) ? NAN : trace.isBits() ? record.max : record.avg;
}

static void sendStatistics(const StatisticsResult &result) {
    std::lock_guard<std::mutex> lock(g_resultsMutex);
    g_statisticsResults.push_back(result);
}

// In a thread of its own: a long measurement doesn't hold up the source.
static void measureSamples(StatisticsResult result) {
    auto isCancelled = [&] { return result.request != g_measurement; };
    uint64_t numSamples = 0;
    for (const auto &trace : result.traces) {
        numSamples += trace.samples ? trace.samples->getCount() : 0;
    }
    if (numSamples > MANY_SAMPLES) {
        result.isPartial = true;
        sendStatistics(result);
        result.isPartial = false;
    }
    for (auto &trace : result.traces) {
        if (trace.samples) {
            analysis::measure(*trace.samples, isCancelled, trace.sampleMeasurements);
            trace.samplePeriod = trace.samples->getPeriod();
            trace.samples.reset();
        }
        if (isCancelled()) {
            return;
        }
    }
    sendStatistics(result);
}

// In the thread of the source.
static void readStatistics(DataSource &source, double from, double to, StatisticsResult &result) {
    bool areSamplesNeeded = false;
    for (auto &trace : result.traces) {
        trace.result = source.getStatistics(trace.sourceKey, trace.fieldName, from, to, trace.statistics);
        if (trace.result == RESULT_OK && trace.areSamplesNeeded) {
            source.openSamples(trace.sourceKey, trace.fieldName, from, to, trace.samples);
            areSamplesNeeded = areSamplesNeeded || trace.samples;
        }
    }
    if (areSamplesNeeded) {
        static JobThread &thread = *new JobThread;
        thread.add("measure", [result] { measureSamples(result); });
    } else {
        sendStatistics(result);
    }
}

static void cancelStatistics() {
    g_measurement++;
    g_view->areStatisticsRequested = false;
    g_view->areSamplesMeasured = false;
    g_view->statisticsFrom = NAN;
}

static void updateStatistics() {
    if (!isDrawerOpen() || getDrawerTab() != DRAWER_TAB_MEASURE) {
        if (g_view->areSamplesMeasured) {
            cancelStatistics();
        }
        return;
    }
    double from;
    double to;
    bool isBetweenCursors = getRange(from, to);
    double now = getMonotonicTime();
    double age = now - g_view->statisticsTime;
    double end = getReadyEnd();
    bool isSameRange = from == g_view->statisticsFrom && to == g_view->statisticsTo;
    if (isSameRange) {
        bool areFinal = end == g_view->statisticsEnd || g_view->statisticsEnd >= to + (isRecording() ? 0 : VALUES_DELAY);
        if (areFinal || age < REPEAT_INTERVAL) {
            return;
        }
    }
    // the time shown moves by itself too
    bool isRepeated = isSameRange || (g_view->isFollowing && !isBetweenCursors);
    if (g_view->areSamplesMeasured) {
        // Only a change by the user ends it, otherwise no measurement would ever be finished.
        if (isRepeated) {
            return;
        }
    } else if (g_view->areStatisticsRequested && age < MAX_STATISTICS_TIME) {
        return;
    }
    if (!isBetweenCursors && age < STATISTICS_INTERVAL) {
        return;
    }
    StatisticsResult request;
    request.request = ++g_measurement;
    request.viewId = g_view->id;
    request.isRepeated = isRepeated;
    bool areAllKnown = true;
    for (const auto &trace : g_view->traces) {
        areAllKnown = areAllKnown && trace.isKnown;
        if (trace.isKnown && !trace.isBits()) {
            bool areSamplesNeeded = (getMeasurements(trace) & ~STATISTICS_MEASUREMENTS) != 0;
            request.traces.push_back({ trace.id, trace.sourceKey, trace.fieldName, areSamplesNeeded, RESULT_OFF });
        }
    }
    DataSource *source = g_view->source;
    g_view->statisticsTime = now;
    g_view->areSamplesMeasured = false;
    g_view->areStatisticsRequested = source->post("statistics", [source, request, from, to]() mutable { readStatistics(*source, from, to, request); });
    if (g_view->areStatisticsRequested && areAllKnown) {
        g_view->statisticsFrom = from;
        g_view->statisticsTo = to;
        g_view->statisticsEnd = end;
    }
}

// A partial one first.
static void takeStatistics(const StatisticsResult &result) {
    if (result.request != g_measurement) {
        return;
    }
    if (result.viewId == g_view->id) {
        g_view->areStatisticsRequested = result.isPartial;
        g_view->areSamplesMeasured = result.isPartial;
    }
    for (const auto &measured : result.traces) {
        for (auto &trace : g_view->traces) {
            if (trace.id != measured.id) {
                continue;
            }
            trace.hasStatistics = measured.result == RESULT_OK && measured.statistics.time > 0;
            trace.statistics = measured.statistics;
            if (!result.isPartial || !result.isRepeated) {
                trace.sampleMeasurements = measured.sampleMeasurements;
                trace.samplePeriod = measured.samplePeriod;
            }
        }
    }
}

// Reads the samples at the cursors where the points are longer than a sample.
static void updateCursorSamples() {
    if (g_view->areCursorsRequested) {
        return;
    }
    CursorsResult request;
    request.viewId = g_view->id;
    std::copy_n(g_view->cursors, NUM_CURSORS, request.cursors.begin());
    request.end = isRecording() ? (double)getRecordingInfo().numReadyRows : floor(getTime());
    for (const auto &trace : g_view->traces) {
        bool isNeeded = false;
        for (int i = 0; i < NUM_CURSORS; i++) {
            double cursor = request.cursors[i];
            // There can be a sample later while it is recorded, and in the history also where one of a slow rule was: a
            // fast rule records the time before its condition too.
            bool isFinal = !isNaN(trace.cursorRecords[i].max) && (isRecording() || trace.sampledEnd > cursor + MAX_RULE_BEFORE);
            bool isSampled = trace.sampledCursors[i] == cursor && (isFinal || trace.sampledEnd == request.end);
            if (!isNaN(cursor) && !isSampled) {
                const DataPoint *point = getPointAt(trace, cursor);
                isNeeded = isNeeded || !point || !point->isSample;
            }
        }
        if (trace.isKnown && isNeeded) {
            request.traces.push_back({ trace.id, trace.sourceKey, trace.fieldName });
        }
    }
    if (request.traces.empty()) {
        return;
    }
    DataSource *source = g_view->source;
    g_view->areCursorsRequested = source->post("cursors", [source, request]() mutable {
        for (auto &trace : request.traces) {
            for (int i = 0; i < NUM_CURSORS; i++) {
                if (!isNaN(request.cursors[i])) {
                    source->getSampleAt(trace.sourceKey, trace.fieldName, request.cursors[i], trace.records[i]);
                }
            }
        }
        std::lock_guard<std::mutex> lock(g_resultsMutex);
        g_cursorsResults.push_back(std::move(request));
    });
}

////////////////////////////////////////////////////////////////////////////////

// The view of the module that was read with the catalog.
static void takeModule(const std::string &savedText) {
    auto module = std::find_if(g_view->catalog.begin(), g_view->catalog.end(), [](const CatalogField &field) {
        return field.isInUse && field.slotIndex == g_moduleSlotIndex;
    });
    if (g_moduleKey.empty() && module != g_view->catalog.end()) {
        // (a copy: the traces are added)
        setModule(std::string(module->sourceKey), savedText, !g_isOff);
    }
}

static void takeResults() {
    std::vector<PointsResult> pointsResults;
    std::vector<StatisticsResult> statisticsResults;
    std::vector<CursorsResult> cursorsResults;
    std::vector<EventsResult> eventsResults;
    bool hasCatalog = false;
    CatalogResult catalogResult;
    {
        std::lock_guard<std::mutex> lock(g_resultsMutex);
        pointsResults.swap(g_pointsResults);
        statisticsResults.swap(g_statisticsResults);
        cursorsResults.swap(g_cursorsResults);
        eventsResults.swap(g_eventsResults);
        if (g_hasCatalogResult && !isRecording()) {
            hasCatalog = true;
            g_hasCatalogResult = false;
            catalogResult = std::move(g_catalogResult);
        }
    }

    if (hasCatalog && catalogResult.request == g_catalogRequest) {
        g_isCatalogRequested = false;
        g_isOff = catalogResult.result != RESULT_OK;
        // without the history the fields can still be analysed live
        setCatalog(g_isOff ? history::getFieldsInUse() : catalogResult.entries);
        g_view->hasCatalog = true;
        if (g_isModulePage) {
            takeModule(catalogResult.moduleView);
        } else if (g_useDefaultTraces) {
            addDefaultTraces(-1);
        }
        for (auto &trace : g_view->traces) {
            setTraceField(trace);
        }
        g_isSceneChanged = true;
    }

    for (auto &result : eventsResults) {
        if (result.request == g_eventsRequest) {
            g_view->areEventsRequested = false;
            if (result.result == RESULT_OK) {
                g_view->events = std::move(result.events);
                g_isSceneChanged = true;
            }
        }
    }
    for (auto &result : pointsResults) {
        takePoints(result);
    }
    for (const auto &result : statisticsResults) {
        takeStatistics(result);
    }
    for (const auto &result : cursorsResults) {
        if (result.viewId != g_view->id) {
            continue;
        }
        g_view->areCursorsRequested = false;
        for (const auto &sampled : result.traces) {
            for (auto &trace : g_view->traces) {
                if (trace.id == sampled.id) {
                    std::copy_n(sampled.records, NUM_CURSORS, trace.cursorRecords);
                    std::copy(result.cursors.begin(), result.cursors.end(), trace.sampledCursors);
                    trace.sampledEnd = result.end;
                }
            }
        }
        g_isSceneChanged = true;
    }
}

bool isWaitingForTrigger() {
    const RecordingInfo &info = getRecordingInfo();
    return isRecording() && info.state == RECORDING_OPENING && info.stored.state == RECORDING_ARMED && info.stored.period > 0;
}

static std::string makeMessage() {
    if (isRecording()) {
        const RecordingInfo &info = getRecordingInfo();
        if (info.state == RECORDING_ERROR) {
            return !info.isDeleted ? "The recording can't be read" :
                info.stored.state == RECORDING_ARMED && info.stored.period > 0 ? "Stopped before the trigger" : "This recording was deleted";
        }
        if (isWaitingForTrigger()) {
            return "Waiting for the trigger";
        }
        if (info.state == RECORDING_OPENING && info.stored.state == RECORDING_SAVING) {
            return "Saving the recording...";
        }
        if (!isRecordingReady()) {
            // a short recording is read at once, until then the one before is shown
            return getMonotonicTime() - g_openTime >= LOADING_MESSAGE_DELAY ? "Loading..." : g_message;
        }
        if (info.numRows == 0 && !info.isLive) {
            return "The recording is empty";
        }
    } else if (g_isOff) {
        return "The history is off";
    } else if (!g_view->hasCatalog) {
        return "Loading...";
    }
    return g_view->traces.empty() ? "No traces" : "";
}

static void updateMessage() {
    std::string message = makeMessage();
    if (message != g_message) {
        g_message = message;
        g_isSceneChanged = true;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The source

// What was asked for before is not waited for any more.
static void showView(View &view) {
    g_view = &view;
    for (auto &trace : view.traces) {
        trace.request = 0;
    }
    view.areEventsRequested = false;
    view.reloadEvents = true;
    view.statisticsFrom = NAN;
    view.areStatisticsRequested = false;
    view.areSamplesMeasured = false;
    view.areCursorsRequested = false;
    g_eventsRequest = 0;
    g_isSceneChanged = true;
}

ShownSource getSource() {
    return g_source;
}

void showHistory() {
    load();
    View &view = g_isModulePage ? g_moduleView : g_historyView;
    g_source = SOURCE_HISTORY;
    if (g_view != &view) {
        showView(view);
    }
    if (!g_isCatalogRequested) {
        requestCatalog();
    }
}

void showModule(int slotIndex) {
    load();
    if (!g_isModulePage) {
        g_isModulePage = true;
        g_shownBeforeModule = getShown();
        g_recordingBeforeModule = getRecordingInfo().id;
    }
    keepModule();
    g_moduleSlotIndex = slotIndex;
    resetModuleView();
    g_source = SOURCE_HISTORY;
    showView(g_moduleView);
    // the last one can be old, and it is not with the view of the module
    requestCatalog();

    while (g_view->timeStep > 0 && getSpan() > MAX_MODULE_SPAN) {
        g_view->timeStep--;
    }
    follow();
}

bool isModulePage() {
    return g_isModulePage;
}

// The page opened from a module is closed: what was shown before is shown again, a page with it
// can still be open in the main menu.
void leaveModule() {
    if (!g_isModulePage) {
        return;
    }
    keepModule();
    g_isModulePage = false;
    if (g_shownBeforeModule.source != SOURCE_HISTORY && getRecordingInfo().id != g_recordingBeforeModule) {
        // a recording was opened from the page of the module
        showAgain(g_shownBeforeModule);
        return;
    }
    g_source = g_shownBeforeModule.source;
    showView(g_source == SOURCE_HISTORY ? g_historyView : g_recordingView);
}

// The page is opened from a module only on the main page. It is still drawn while it goes out.
static void checkModulePage() {
    bool isShown = gui::isPageOnShownStack(PAGE_ID_HISTORY);
    bool isOnMainPage = gui::g_deviceAppContext.isMainStackShown();
    if (g_isModulePage && (isShown ? !isOnMainPage : !gui::g_deviceAppContext.isAnimated())) {
        leaveModule();
    }
}

// of the history, or a file
static void openShownRecording(ShownSource source, int64_t id, const std::string &filePath) {
    load();
    // the analysis page is of what was shown before
    if (gui::isPageOnStack(PAGE_ID_ANALYSIS)) {
        gui::removePageFromStack(PAGE_ID_ANALYSIS);
    }
    g_recordingSaver.save();
    g_source = source;
    showView(g_recordingView);
    if (id) {
        openStoredRecording(id);
    } else {
        openRecording(filePath);
    }
    g_openTime = getMonotonicTime();
}

void showStoredRecording(int64_t id) {
    openShownRecording(SOURCE_RECORDING, id, "");
}

// the recording in progress, or the last one since BB3+ was started
static bool hasRecording() {
    return dlog_record::isLatestTrace() ? !recording_file::getLatestFilePath().empty() : getLatestRecording() != 0;
}

static void showRecording() {
    if (!hasRecording()) {
        return;
    }
    if (dlog_record::isLatestTrace()) {
        openShownRecording(SOURCE_RECORDING, 0, recording_file::getLatestFilePath());
    } else {
        showStoredRecording(getLatestRecording());
    }
}

void showFile(const std::string &filePath) {
    openShownRecording(SOURCE_FILE, 0, filePath);
}

Shown getShown() {
    Shown shown;
    shown.source = g_source;
    if (g_source != SOURCE_HISTORY) {
        const RecordingInfo &info = getRecordingInfo();
        shown.recordingId = info.stored.id;
        // (the one of a recording of the history can be changed)
        shown.filePath = info.stored.id ? "" : info.filePath;
    }
    return shown;
}

void showAgain(const Shown &shown) {
    if (shown.source == SOURCE_HISTORY) {
        showHistory();
    } else {
        openShownRecording(shown.source, shown.recordingId, shown.filePath);
    }
}

static std::mutex g_requestMutex;
static bool g_isRecordingAsked;
static std::string g_askedFilePath;

void requestRecording(const std::string &filePath) {
    std::lock_guard<std::mutex> lock(g_requestMutex);
    g_isRecordingAsked = true;
    g_askedFilePath = filePath;
}

static void takeRequest() {
    std::string filePath;
    {
        std::lock_guard<std::mutex> lock(g_requestMutex);
        if (!g_isRecordingAsked) {
            return;
        }
        g_isRecordingAsked = false;
        filePath = g_askedFilePath;
    }
    gui::replaceOnHistoryPage([&] {
        if (!filePath.empty()) {
            showFile(filePath);
        } else if (hasRecording()) {
            showRecording();
        } else {
            showHistory();
        }
    });
    // it can be under another page
    gui::openPage(PAGE_ID_HISTORY);
}

void tick() {
    static bool g_wasExecuting;

    checkModulePage();
    g_recordingSaver.update();
    g_moduleSaver.update();
    takeRequest();

    bool isExecuting = dlog_record::isExecuting();
    if (isExecuting == g_wasExecuting) {
        return;
    }
    g_wasExecuting = isExecuting;

    // The page of an app or the GUI of a script is on the page stack: the script shows the
    // recording when it wants to, its page is not replaced.
    bool isScriptPageOnStack = gui::isExternalPageOnStack() || scripting::scriptGuiIsOnStack();
    bool isPageShown = gui::isPageOnShownStack(PAGE_ID_HISTORY);
    if (isExecuting) {
        // an analysis goes on, e.g. a live one
        if (gui::isPageOnShownStack(PAGE_ID_ANALYSIS)) {
            return;
        }
        if (!isScriptPageOnStack || (isPageShown && g_source == SOURCE_RECORDING)) {
            gui::replaceOnHistoryPage(showRecording);
        }
    } else if (isPageShown) {
        if (isScriptPageOnStack && g_source == SOURCE_RECORDING) {
            gui::removePageFromStack(PAGE_ID_HISTORY);
        }
    } else if (!isScriptPageOnStack && hasRecording()) {
        gui::replaceOnHistoryPage(showRecording);
    }
}

////////////////////////////////////////////////////////////////////////////////

void update() {
    if (!g_isLoaded) {
        return;
    }

    if (isRecording()) {
        updateRecordingView();
    }
    takeResults();

    bool canRead;
    if (isRecording()) {
        canRead = isRecordingReady();
    } else {
        // a module that starts, a new one, or the history that is on again
        bool isIncomplete = g_isOff || g_view->catalog.empty() || (g_isModulePage && g_moduleKey.empty()) ||
            std::any_of(g_view->traces.begin(), g_view->traces.end(), [](const Trace &trace) { return !trace.isKnown; });
        if (!g_isCatalogRequested && isIncomplete && getMonotonicTime() - g_catalogTime >= CATALOG_INTERVAL) {
            requestCatalog();
        }
        canRead = !g_isOff && g_view->hasCatalog;
    }

    if (canRead || !isRecording()) {
        updateFollowedTime();
    }
    if (canRead) {
        for (auto &trace : g_view->traces) {
            updatePoints(trace);
        }
        updateEvents();
        updateStatistics();
        updateCursorSamples();
    }
    updateMessage();
}

// in the middle, or from its start if it is too long
static void showTimeRange(double from, double to) {
    showHistory();
    g_view->fixedSpan = 0;
    g_view->timeStep = getStepOfSpan(to - from);
    g_view->isFollowing = false;
    g_view->start = std::min((from + to - getSpan()) / 2, from);
    limitStart();
    g_isSceneChanged = true;
}

void showRange(double from, double to) {
    showTimeRange(from, to);
    g_view->cursors[0] = from;
    g_view->cursors[1] = to;
    g_view->activeCursor = 1;
    save();
}

void showRecordingInHistory() {
    const RecordingInfo &info = getRecordingInfo();
    if (!isRecording() || info.stored.from == 0) {
        return;
    }
    const history::Recording stored = info.stored;
    // some time before and after it is seen too
    static const double MARGIN = 0.25;
    double margin = MARGIN * std::max(stored.to - stored.from, 1.0);
    showTimeRange(stored.from - margin, stored.to + margin);
    for (const auto &column : stored.columns) {
        if (findTrace(column.sourceKey, column.info.name) != -1) {
            continue;
        }
        auto field = std::find_if(g_view->catalog.begin(), g_view->catalog.end(), [&](const CatalogField &field) {
            return field.sourceKey == column.sourceKey && field.info.name == column.info.name;
        });
        if (field != g_view->catalog.end()) {
            addTrace(CatalogField(*field));
        } else if (g_view->traces.size() < (size_t)MAX_TRACES) {
            // it is known when the catalog is read
            newTrace(*g_view, { column.sourceKey, column.info.name });
            onTracesChanged();
        }
    }
    save();
}

const std::string &getMessage() {
    return g_message;
}

////////////////////////////////////////////////////////////////////////////////
// The traces

const std::vector<CatalogField> &getCatalog() {
    return g_view->catalog;
}

uint32_t getCatalogRevision() {
    return g_view->catalogRevision;
}

const std::vector<Trace> &getTraces() {
    return g_view->traces;
}

DataSource &getDataSource() {
    return *g_view->source;
}

const Trace *getTrace(int index) {
    return index >= 0 && index < (int)g_view->traces.size() ? &g_view->traces[index] : nullptr;
}

int findTrace(const std::string &sourceKey, const std::string &fieldName) {
    for (size_t i = 0; i < g_view->traces.size(); i++) {
        if (g_view->traces[i].sourceKey == sourceKey && g_view->traces[i].fieldName == fieldName) {
            return (int)i;
        }
    }
    return -1;
}

// The color of the field, or if another trace has it, one that no trace has: first the
// color of the slot.
static uint8_t chooseColor(const CatalogField &field) {
    if (isRecording() && isChannelColors() && !field.channelColor.empty()) {
        return 0;
    }
    auto isFree = [&](uint8_t color) {
        return std::all_of(g_view->traces.begin(), g_view->traces.end(), [&](const Trace &trace) {
            bool hasFieldColor = trace.color == 0 && trace.customColor.empty();
            return color == 0 ? !hasFieldColor || trace.field.info.color != field.info.color : trace.color != color;
        });
    };
    if (!field.info.color.empty() && isFree(0)) {
        return 0;
    }
    if (field.isInUse && field.slotIndex >= 0) {
        uint8_t color = (uint8_t)(labels_and_colors::getChannelColorOffset({ field.slotIndex, field.info.channel }) + 1);
        if (color <= labels_and_colors::NUM_COLORS && isFree(color)) {
            return color;
        }
    }
    for (uint8_t color = 1; color <= labels_and_colors::NUM_COLORS; color++) {
        if (isFree(color)) {
            return color;
        }
    }
    return 0;
}

static void onTracesChanged() {
    if (g_view == &g_historyView) {
        g_useDefaultTraces = false;
    }
    save();
}

bool addTrace(const CatalogField &field) {
    if (g_view->traces.size() >= (size_t)MAX_TRACES) {
        return false;
    }
    SavedView::Trace settings = { field.sourceKey, field.info.name };
    auto hidden = std::find_if(g_view->hiddenTraces.begin(), g_view->hiddenTraces.end(), [&](const SavedView::Trace &trace) {
        return trace.fieldName == field.info.name;
    });
    if (hidden != g_view->hiddenTraces.end()) {
        // as it was
        settings = *hidden;
        settings.sourceKey = field.sourceKey;
        g_view->hiddenTraces.erase(hidden);
    } else {
        settings.color = chooseColor(field);
    }
    Trace &trace = newTrace(*g_view, settings);
    trace.isKnown = true;
    trace.field = field;
    g_view->statisticsFrom = NAN;
    onTracesChanged();
    return true;
}

void removeTrace(int index) {
    if (index >= 0 && index < (int)g_view->traces.size()) {
        if (isRecording()) {
            g_view->hiddenTraces.push_back(getTraceSettings(g_view->traces[index]));
        }
        g_view->traces.erase(g_view->traces.begin() + index);
        g_isSceneChanged = true;
        g_view->reloadEvents = true;
        onTracesChanged();
    }
}

void setTraceColor(int index, uint8_t color) {
    if (index >= 0 && index < (int)g_view->traces.size()) {
        g_view->traces[index].color = color;
        g_view->traces[index].customColor.clear();
        g_isSceneChanged = true;
        onTracesChanged();
    }
}

void setTraceCustomColor(int index, const std::string &color) {
    if (index >= 0 && index < (int)g_view->traces.size()) {
        g_view->traces[index].color = 0;
        g_view->traces[index].customColor = color;
        g_isSceneChanged = true;
        onTracesChanged();
    }
}

bool isChannelColors() {
    return g_areChannelColors;
}

void setChannelColors(bool channelColors) {
    g_areChannelColors = channelColors;
    persist_conf::HistoryView view = persist_conf::devConf.historyView;
    view.channelColors = channelColors;
    persist_conf::setHistoryView(view);
    std::vector<Trace> traces;
    traces.swap(g_recordingView.traces);
    for (auto &trace : traces) {
        if (trace.customColor.empty()) {
            trace.color = chooseColor(trace.field);
        }
        g_recordingView.traces.push_back(std::move(trace));
    }
    g_isSceneChanged = true;
}

static const std::string &getFieldColor(int index) {
    const CatalogField &field = g_view->traces[index].field;
    bool isChannelColor = isRecording() && isChannelColors() && !field.channelColor.empty();
    return isChannelColor ? field.channelColor : field.info.color;
}

std::string getTraceColorText(int index) {
    const Trace *trace = getTrace(index);
    return !trace || trace->color != 0 ? "" : trace->customColor.empty() ? getFieldColor(index) : trace->customColor;
}

bool getTraceRgb(int index, uint8_t &r, uint8_t &g, uint8_t &b) {
    const Trace *trace = getTrace(index);
    std::string color = trace && trace->color != 0 ? labels_and_colors::getPaletteColorText(trace->color) : getTraceColorText(index);
    return labels_and_colors::getThemeColor(color.c_str(), r, g, b);
}

uint16_t getTraceColor(int index, uint8_t color) {
    if (color > 0) {
        return (uint16_t)(gui::COLOR_ID_CHANNEL1 + color - 1);
    }
    if (index < 0 || index >= (int)g_view->traces.size()) {
        return gui::COLOR_ID_FG;
    }
    uint8_t r, g, b;
    if (!labels_and_colors::getThemeColor(getFieldColor(index).c_str(), r, g, b)) {
        return gui::COLOR_ID_FG;
    }
    return gui::display::setRuntimeColor(index, r, g, b);
}

uint16_t getTraceColor(int index) {
    const Trace *trace = getTrace(index);
    uint8_t r, g, b;
    if (trace && !trace->customColor.empty() && labels_and_colors::getThemeColor(trace->customColor.c_str(), r, g, b)) {
        // (the ones before are the colors of the fields and of the analysis page)
        return gui::display::setRuntimeColor(MAX_TRACES + 1 + index, r, g, b);
    }
    return getTraceColor(index, trace ? trace->color : 0);
}

////////////////////////////////////////////////////////////////////////////////
// The scales

static LaneScale makeLaneScale(const ValueScale &lines) {
    return { lines.offset, lines.offset + (float)g_numDivisions * lines.div, lines };
}

const LaneScale &getLaneScale(Unit unit) {
    return g_view->laneScales.emplace(unit, makeLaneScale(ValueScale())).first->second;
}

SavedView::Scale getScaleSettings(Unit unit) {
    auto scale = g_view->scales.find(unit);
    if (scale != g_view->scales.end()) {
        return scale->second;
    }
    SavedView::Scale settings;
    settings.unit = unit;
    return settings;
}

void setScaleSettings(const SavedView::Scale &scale) {
    Unit unit = (Unit)scale.unit;
    if (scale.mode == dlog_file::AXIS_MODE_AUTO && scale.includeZero) {
        g_view->scales.erase(unit);
    } else {
        g_view->scales[unit] = scale;
    }
    g_view->grownRanges.erase(unit);
    updateLaneScale(unit);
    g_isSceneChanged = true;
    save();
}

static void setFixedScale(Unit unit, float min, float max) {
    SavedView::Scale scale = getScaleSettings(unit);
    scale.mode = dlog_file::AXIS_MODE_FIXED;
    scale.min = min;
    scale.max = max;
    setScaleSettings(scale);
}

void setScaleDiv(Unit unit, float div) {
    float min = getLaneScale(unit).min;
    setFixedScale(unit, min, min + (float)g_numDivisions * roundDiv(div));
}

void setScaleMin(Unit unit, float min) {
    const LaneScale &scale = getLaneScale(unit);
    setFixedScale(unit, min, min + (scale.max - scale.min));
}

std::string formatTraceValue(const Trace &trace, double value, int logarithmicDigits) {
    if (isLogarithmic(trace)) {
        return formatDigits(value, logarithmicDigits, trace.getUnit());
    }
    return formatValue(value, trace.getUnit(), getValueDecimals(getLaneScale(trace.getUnit()).lines, g_numDivisions));
}

bool isAutoScale() {
    return std::all_of(g_view->traces.begin(), g_view->traces.end(), [](const Trace &trace) {
        return trace.isBits() || getScaleSettings(trace.getUnit()).mode == dlog_file::AXIS_MODE_AUTO;
    });
}

void setAutoScale() {
    for (const auto &trace : g_view->traces) {
        SavedView::Scale scale = getScaleSettings(trace.getUnit());
        if (!trace.isBits() && scale.mode != dlog_file::AXIS_MODE_AUTO) {
            scale.mode = dlog_file::AXIS_MODE_AUTO;
            setScaleSettings(scale);
        }
    }
}

std::vector<DataPoint>::const_iterator findFirstPoint(const Trace &trace, double time) {
    auto point = std::lower_bound(trace.points.begin(), trace.points.end(), time, [](const DataPoint &point, double time) {
        return point.time < time;
    });
    return point == trace.points.begin() ? point : point - 1;
}

const DataPoint *getPointAt(const Trace &trace, double time) {
    auto point = findFirstPoint(trace, time);
    const DataPoint *nearest = nullptr;
    double nearestDistance = std::max(getSecondsPerPixel(), 1e-9);
    for (int i = 0; i < 3 && point != trace.points.end(); i++, ++point) {
        double distance = time < point->time ? point->time - time : std::max(time - (point->time + point->length), 0.0);
        // where one ends and the next one starts it is the next one, also with a rounding error
        if (distance <= nearestDistance || distance <= 1e-6 * point->length) {
            nearestDistance = distance;
            nearest = &*point;
        }
    }
    return nearest;
}

bool getShownRange(Unit unit, float &min, float &max) {
    min = INFINITY;
    max = -INFINITY;
    double end = getEnd();
    for (const auto &trace : g_view->traces) {
        if (!trace.isKnown || trace.isBits() || trace.getUnit() != unit) {
            continue;
        }
        for (auto point = findFirstPoint(trace, g_view->start); point != trace.points.end() && point->time < end; ++point) {
            if (point->time + point->length > g_view->start) {
                min = fminf(min, point->record.min);
                max = fmaxf(max, point->record.max);
            }
        }
    }
    return min <= max;
}

// The minimum of a point can be zero or less when its maximum is not: then only the maximum
// is known.
bool getShownLogarithmicRange(Unit unit, float &min, float &max) {
    min = INFINITY;
    max = -INFINITY;
    double end = getEnd();
    for (const auto &trace : g_view->traces) {
        if (!trace.isKnown || trace.isBits() || trace.getUnit() != unit) {
            continue;
        }
        for (auto point = findFirstPoint(trace, g_view->start); point != trace.points.end() && point->time < end; ++point) {
            if (point->time + point->length > g_view->start && point->record.max > 0) {
                max = fmaxf(max, log10f(point->record.max));
                min = fminf(min, log10f(point->record.min > 0 ? point->record.min : point->record.max));
            }
        }
    }
    if (min > max) {
        return false;
    }
    min = fmaxf(min, max - MAX_DECADES);
    if (max - min >= 1) {
        // whole decades
        min = floorf(min + 0.01f);
        max = ceilf(max - 0.01f);
    } else {
        float margin = fmaxf((max - min) * 0.1f, 0.05f);
        min -= margin;
        max += margin;
    }
    return true;
}

// of the columns of the traces, false: the file has none
static bool getFullRange(Unit unit, float &min, float &max) {
    min = INFINITY;
    max = -INFINITY;
    if (isRecording() && getRecordingInfo().parameters) {
        const dlog_file::Parameters &parameters = *getRecordingInfo().parameters;
        for (const auto &trace : g_view->traces) {
            int column = atoi(trace.fieldName.c_str());
            if (trace.isKnown && !trace.isBits() && trace.getUnit() == unit && column < parameters.numYAxes) {
                min = fminf(min, parameters.yAxes[column].range.min);
                max = fmaxf(max, parameters.yAxes[column].range.max);
            }
        }
    }
    return isfinite(min) && isfinite(max) && min < max;
}

bool canBeFullScale(Unit unit) {
    float min;
    float max;
    return getFullRange(unit, min, max);
}

void updateLaneScale(Unit unit) {
    SavedView::Scale settings = getScaleSettings(unit);
    float min = settings.min;
    float max = settings.max;
    bool isFixed = settings.mode == dlog_file::AXIS_MODE_FIXED;
    if (isFixed || (settings.mode == dlog_file::AXIS_MODE_FULL && getFullRange(unit, min, max))) {
        if (!isFixed && settings.includeZero) {
            min = fminf(min, 0);
            max = fmaxf(max, 0);
        }
        g_view->laneScales[unit] = { min, max, getRangeScale(min, max, g_numDivisions) };
        return;
    }
    if (!getShownRange(unit, min, max)) {
        return;
    }
    if (settings.mode == dlog_file::AXIS_MODE_GROW) {
        auto &grown = g_view->grownRanges.emplace(unit, View::ShownRange{ min, max }).first->second;
        min = grown.min = fminf(grown.min, min);
        max = grown.max = fmaxf(grown.max, max);
    }
    ValueScale scale = fitValueScale(min, max, g_numDivisions, settings.includeZero);
    auto previous = g_view->laneScales.find(unit);
    if (previous != g_view->laneScales.end() && !(scale == previous->second.lines)) {
        // A value at the limit of two scales doesn't change it all the time.
        float margin = (max - min) * 0.1f;
        const ValueScale &old = previous->second.lines;
        bool isInOld = min >= old.offset - SCALE_MARGIN * old.div && max <= old.offset + (g_numDivisions + SCALE_MARGIN) * old.div;
        float marginMin = settings.includeZero && min >= 0 ? min : min - margin;
        float marginMax = settings.includeZero && max <= 0 ? max : max + margin;
        if (isInOld && fitValueScale(marginMin, marginMax, g_numDivisions, settings.includeZero) == old) {
            scale = old;
        }
    }
    g_view->laneScales[unit] = makeLaneScale(scale);
}

void fit() {
    for (const auto &trace : g_view->traces) {
        float min;
        float max;
        if (trace.isKnown && !trace.isBits() && getShownRange(trace.getUnit(), min, max)) {
            LaneScale scale = makeLaneScale(fitValueScale(min, max, g_numDivisions, false));
            setFixedScale(trace.getUnit(), scale.min, scale.max);
        }
    }
}

bool isLogarithmic(const Trace &trace) {
    return isRecording() && !trace.isBits() && getRecordingInfo().parameters && getRecordingInfo().parameters->yAxisScaleType == dlog_file::SCALE_LOGARITHMIC;
}

bool isOverlay() {
    return g_view->isOverlay;
}

void setOverlay(bool overlay) {
    g_view->isOverlay = overlay;
    g_isSceneChanged = true;
    save();
}

////////////////////////////////////////////////////////////////////////////////
// The drawer

bool isDrawerOpen() {
    return g_view->isDrawerOpen;
}

void setDrawerOpen(bool isOpen) {
    if (g_view->isDrawerOpen != isOpen) {
        g_view->isDrawerOpen = isOpen;
        g_isSceneChanged = true;
        save();
    }
}

DrawerTab getDrawerTab() {
    return g_view->drawerTab;
}

void setDrawerTab(DrawerTab tab) {
    g_view->drawerTab = tab;
    g_isSceneChanged = true;
    save();
}

////////////////////////////////////////////////////////////////////////////////
// The analysis

const persist_conf::AnalysisView &getAnalysisSettings() {
    return g_view->analysis;
}

void setAnalysisSettings(const persist_conf::AnalysisView &settings) {
    g_view->analysis = settings;
    if (g_view == &g_historyView) {
        persist_conf::setAnalysisView(settings);
    }
}

const AnalysisZoom &getAnalysisZoom() {
    return g_view->zoom;
}

void setAnalysisZoom(const AnalysisZoom &zoom) {
    g_view->zoom = zoom;
}

uint32_t getViewId() {
    return g_view->id;
}

bool isField(const Trace &trace, const std::string &sourceKey, const std::string &fieldName) {
    return trace.fieldName == fieldName && (isRecording() || trace.sourceKey == sourceKey);
}

} // namespace history_view
} // namespace eez
