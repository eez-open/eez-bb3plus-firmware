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

#include <bb3/analysis/analysis_view.h>

#include <stdio.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <mutex>

#include <bb3/conf_advanced.h>
#include <bb3/datetime.h>
#include <bb3/firmware.h>
#include <bb3/analysis/analysis.h>
#include <bb3/analysis/live_average.h>
#include <bb3/analysis/live_stream.h>
#include <bb3/analysis/matched_samples.h>
#include <bb3/analysis/pacer.h>
#include <bb3/analysis/recorded_samples.h>
#include <bb3/analysis/samples_file.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/document.h>
#include <bb3/history/dlog_export.h>
#include <bb3/history/history_view_gui.h>
#include <bb3/job_thread.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/storage/storage.h>

using namespace eez::analysis;

namespace eez {
namespace analysis_view {

// what is read sooner is shown without a message before it
static const uint32_t READING_MESSAGE_DELAY = 500; // ms

// live, ms: the least time between the starts of two analyses
static const uint32_t LIVE_PERIOD = 100;
// It is at least that many times as long as an analysis takes: the longest ones use half of a
// core, and the analyses over SCPI are in the same thread.
static const uint32_t MIN_PERIOD_PER_DURATION = 2;
// live, seconds: the numbers change less often than the chart, so they can be read
static const double VALUES_PERIOD = 0.25;
// without samples that long the last result is not shown any more
static const uint32_t MAX_TIME_WITHOUT_SAMPLES = 2000;
// if the page isn't shown that long the stream is stopped
static const uint32_t MAX_TIME_WITHOUT_UPDATE = 1000;
static const size_t MIN_LIVE_SAMPLES = 16;
// The live samples of the current wait that long for the ones of the voltage, seconds.
static const double MAX_VOLTAGE_DELAY = 0.5;

// A signal with more periods is opened with a few of them.
static const double MANY_PERIODS = 20;
static const double SHOWN_PERIODS = 4;
// the closest zooms
static const int MIN_SHOWN_SAMPLES = 8;
static const int MIN_SHOWN_BINS = 8;
static const double MIN_SHOWN_DECADES = 0.1;
static const int MIN_SHOWN_HARMONICS = 5;

static AnalysedTrace g_trace;

struct VoltageTrace {
    std::string sourceKey;
    std::string fieldName;
    std::string name;
    int slotIndex = -1;
};
// without a name: none
static VoltageTrace g_voltage;

static_assert(history_view::AnalysisZoom::NUM_AXES == NUM_VIEWS, "AnalysisZoom::axes");
// history_view::getViewId of what the trace is of
static uint32_t g_viewId;
// the time range of the recorded samples
static double g_readFrom;
static double g_readTo;
// The same trace and time were analysed before: they are shown as then, with the first result.
static bool g_isZoomRestored;

static std::shared_ptr<const Signal> g_signal;
static std::shared_ptr<const Result> g_result;
// of the numbers: g_result, live it can be one before it
static std::shared_ptr<const Result> g_valuesResult;
static Pacer g_valuesPacer;
static bool g_isMessageSet; // of the samples
static std::string g_message;
static uint32_t g_openTime;
// of the samples and of the analysis, the results of the ones before are ignored
static uint32_t g_request;
static uint32_t g_revision = 1;

static AxisRange g_axisRanges[NUM_VIEWS];
// The user zoomed or moved it.
static bool g_isRangeOfUser[NUM_VIEWS];
// The axes are made with every result until all the samples asked for are there.
static bool g_isOpening;
// with the next result
static bool g_resetSpectrumRange;
// the settings were changed before the first result
static bool g_analyzeAgain;
// other recorded samples are read
static bool g_isReading;
// The signal has only a part of the samples in the range: the measurements of all of them.
static bool g_isPartOfRange;
static Measurements g_rangeMeasurements;
// the last measurement, the ones before are cancelled
static std::atomic<uint32_t> g_measurement;

static double g_signalCursor = NAN;
static double g_cursorFrequency = NAN;
static int g_selectedHarmonic;

// from one start of the stream to its end
struct Live {
    LiveStream stream;
    // only in the thread of the analysis
    LiveSamples samples;
    LiveAverager averager;
    // nullptr: without the voltage
    std::unique_ptr<LiveStream> voltageStream;
    LiveSamples voltageSamples;

    Live(const LiveField &field, float sampleRate) : stream(field, sampleRate) {
    }

    bool isLost() const {
        return stream.isLost() || (voltageStream && voltageStream->isLost());
    }
    void stop() {
        stream.stop();
        if (voltageStream) {
            voltageStream->stop();
        }
    }
    void setSampleRate(float sampleRate) {
        stream.setSampleRate(sampleRate);
        if (voltageStream) {
            voltageStream->setSampleRate(sampleRate);
        }
    }
};

static bool g_isLive;
static bool g_isHeld;
static float g_maxLiveSampleRate;
// nullptr: the stream is not started, e.g. it is held or the page is not shown
static std::shared_ptr<Live> g_live;
static uint32_t g_updateTime;
// the start of the last live analysis, and of the last one with samples
static uint32_t g_liveAnalysisTime;
static uint32_t g_liveSamplesTime;
// how long the last live analysis took, ms
static std::atomic<uint32_t> g_liveAnalysisDuration;
static bool g_isAnalysing;
static bool g_restartAverage;

static const Average AVERAGES[NUM_AVERAGES] = {
    { "Off", false, AVERAGE_EXPONENTIAL, 1 },
    { "Exp \u00d74", true, AVERAGE_EXPONENTIAL, 4 },
    { "Exp \u00d716", true, AVERAGE_EXPONENTIAL, 16 },
    { "Exp \u00d764", true, AVERAGE_EXPONENTIAL, 64 },
    { "Linear \u00d74", true, AVERAGE_LINEAR, 4 },
    { "Linear \u00d716", true, AVERAGE_LINEAR, 16 },
    { "Linear \u00d764", true, AVERAGE_LINEAR, 64 },
    { "Peak hold", true, AVERAGE_PEAK_HOLD, 0 }
};

const Average &getAverage(int index) {
    return AVERAGES[index];
}

////////////////////////////////////////////////////////////////////////////////
// The results, from the threads

// what a Signal is made of
struct SignalSamples {
    history::Samples samples;
    std::vector<float> voltage;
    // the recorded samples of the voltage, for the values of it above
    std::shared_ptr<SampleReader> voltageReader;
};

struct SamplesResult {
    uint32_t request;
    // why there are no samples
    std::string message;
    std::shared_ptr<SignalSamples> samples;
    // all the samples in the range, nullptr: samples has them
    std::shared_ptr<SampleReader> reader;
};

struct AnalysisResult {
    uint32_t request;
    // nullptr: there are no new live samples
    std::shared_ptr<const Result> result;
    bool isWithoutValue;
};

static std::mutex g_resultsMutex;
static bool g_hasSamplesResult;
static SamplesResult g_samplesResult;
static bool g_hasAnalysisResult;
static AnalysisResult g_analysisResult;
static bool g_hasMeasurementsResult;
static uint32_t g_measurementsRequest;
static Measurements g_measurementsResult;

////////////////////////////////////////////////////////////////////////////////

int Result::getNumHarmonics() const {
    int count = (int)spectrum.harmonics.size();
    while (count > 0 && isNaN(spectrum.harmonics[count - 1].rms)) {
        count--;
    }
    return count;
}

const Harmonic *Result::getHarmonic(int number) const {
    const auto &harmonics = spectrum.harmonics;
    return number >= 1 && number <= (int)harmonics.size() && !isNaN(harmonics[number - 1].rms) ? &harmonics[number - 1] : nullptr;
}

bool canAnalyze(const history_view::Trace &trace) {
    return trace.isKnown && !trace.isBits() && history_view::getAxis().isTime();
}

const AnalysedTrace &getTrace() {
    return g_trace;
}

uint16_t getTraceColor() {
    if (g_trace.color > 0) {
        return history_view::getTraceColor(-1, g_trace.color);
    }
    uint8_t r, g, b;
    if (!labels_and_colors::getThemeColor(g_trace.colorText.c_str(), r, g, b)) {
        return gui::COLOR_ID_FG;
    }
    // the ones before are of the traces of the history page
    return gui::display::setRuntimeColor(persist_conf::MAX_HISTORY_TRACES, r, g, b);
}

static void setMessage(const std::string &message) {
    g_isMessageSet = true;
    g_message = message;
    g_revision++;
}

static void stopStream() {
    if (g_live) {
        g_live->stop();
        g_live.reset();
    }
}

// in the thread of the source
static void openVoltage(history_view::DataSource &source, const VoltageTrace &voltage, SignalSamples &signal) {
    const history::Samples &samples = signal.samples;
    double end = samples.time + (double)samples.values.size() * samples.period;
    if (source.openSamples(voltage.sourceKey, voltage.fieldName, samples.time - MATCH_MARGIN, end + MATCH_MARGIN, signal.voltageReader) != history::RESULT_OK) {
        signal.voltage.assign(samples.values.size(), NAN);
    }
}

static void readSamples(uint32_t request) {
    history_view::getRange(g_readFrom, g_readTo);
    double from = g_readFrom;
    double to = g_readTo;
    history_view::DataSource &source = history_view::getDataSource();
    std::string sourceKey = g_trace.sourceKey;
    std::string fieldName = g_trace.fieldName;
    VoltageTrace voltage = g_voltage;
    g_isReading = true;
    bool ok = source.post("analysis", [&source, sourceKey, fieldName, voltage, from, to, request] {
        SamplesResult result;
        result.request = request;
        result.samples = std::make_shared<SignalSamples>();
        history::Samples &samples = result.samples->samples;
        result.message = readRecordedSamples(source, sourceKey, fieldName, from, to, samples);
        if (result.message.empty() && !voltage.name.empty()) {
            openVoltage(source, voltage, *result.samples);
        }
        if (result.message.empty() && samples.values.size() < samples.numInRange) {
            source.openSamples(sourceKey, fieldName, from, to, result.reader);
        }
        std::lock_guard<std::mutex> lock(g_resultsMutex);
        g_hasSamplesResult = true;
        g_samplesResult = std::move(result);
    });
    if (!ok) {
        g_isReading = false;
        setMessage("The history is off");
    }
}

static void clearResult() {
    g_signal.reset();
    g_result.reset();
    g_valuesResult.reset();
    g_valuesPacer.reset();
}

// Forgets the samples and gets other ones, recorded or live.
static void restart() {
    stopStream();
    clearResult();
    g_isMessageSet = false;
    g_message.clear();
    g_openTime = millis();
    g_isOpening = true;
    std::fill(std::begin(g_isRangeOfUser), std::end(g_isRangeOfUser), false);
    g_isZoomRestored = false;
    g_analyzeAgain = false;
    g_isReading = false;
    g_isAnalysing = false;
    g_signalCursor = NAN;
    g_measurement++;
    g_isPartOfRange = false;
    g_rangeMeasurements = Measurements();
    g_revision++;
    g_request++;
    if (!g_isLive) {
        readSamples(g_request);
    }
}

// The names of the trace in a file with its samples.
static void setColumn(const history_view::Trace &trace) {
    const auto &parameters = history_view::getRecordingInfo().parameters;
    if (history_view::isRecording() && parameters) {
        g_trace.yAxis = parameters->yAxes[atoi(trace.fieldName.c_str())];
        g_trace.startTime = parameters->startTime;
        return;
    }
    history::DlogExport::ExportField field;
    field.info = trace.field.info;
    field.moduleName = trace.field.sourceName;
    field.slotIndex = trace.field.slotIndex;
    history::DlogExport::setYAxis(g_trace.yAxis, field);
}

bool isCurrent() {
    return g_trace.unit == UNIT_AMPER;
}

const std::string &getVoltageName() {
    return g_voltage.name;
}

bool canBeVoltage(const history_view::Trace &trace) {
    return canAnalyze(trace) && trace.getUnit() == UNIT_VOLT;
}

bool isVoltage(int traceIndex) {
    const history_view::Trace *trace = history_view::getTrace(traceIndex);
    return trace && !g_voltage.name.empty() && trace->sourceKey == g_voltage.sourceKey && trace->fieldName == g_voltage.fieldName;
}

// The one chosen if it is on the history page.
static void findVoltage() {
    g_voltage = VoltageTrace();
    if (!isCurrent()) {
        return;
    }
    const auto &settings = getSettings();
    for (const auto &trace : history_view::getTraces()) {
        if (history_view::isField(trace, settings.voltageSource, settings.voltageField) && canBeVoltage(trace)) {
            g_voltage = { trace.sourceKey, trace.fieldName, trace.field.getName(), trace.field.isInUse ? trace.field.slotIndex : -1 };
        }
    }
}

void setVoltage(int traceIndex) {
    const history_view::Trace *trace = history_view::getTrace(traceIndex);
    auto settings = getSettings();
    stringCopy(settings.voltageSource, sizeof(settings.voltageSource), trace ? trace->sourceKey.c_str() : "");
    stringCopy(settings.voltageField, sizeof(settings.voltageField), trace ? trace->fieldName.c_str() : "");
    history_view::setAnalysisSettings(settings);
    findVoltage();
    g_revision++;
    if (!g_isLive) {
        // the ones shown stay until the new ones are there
        readSamples(++g_request);
    } else if (!g_isHeld) {
        stopStream();
    }
}

// of the trace, nothing is zoomed
static history_view::AnalysisZoom makeZoom() {
    history_view::AnalysisZoom zoom;
    zoom.sourceKey = g_trace.sourceKey;
    zoom.fieldName = g_trace.fieldName;
    if (!g_isLive) {
        zoom.from = g_readFrom;
        zoom.to = g_readTo;
    }
    return zoom;
}

static void openTrace(int traceIndex, bool isLive) {
    const history_view::Trace *trace = history_view::getTrace(traceIndex);
    if (!trace || !canAnalyze(*trace)) {
        return;
    }
    g_trace = { trace->sourceKey, trace->fieldName, trace->field.getName(), trace->getUnit(), trace->color, history_view::getTraceColorText(traceIndex) };
    setColumn(*trace);
    findVoltage();
    LiveField field;
    // the slot of a recording can have another module now
    if (history_view::getSource() == history_view::SOURCE_HISTORY && trace->field.isInUse && findLiveField(trace->field.slotIndex, g_trace.fieldName, field)) {
        g_trace.slotIndex = trace->field.slotIndex;
        g_maxLiveSampleRate = field.maxSampleRate;
    }
    g_isLive = isLive && canBeLive();
    g_isHeld = false;
    g_cursorFrequency = NAN;
    g_selectedHarmonic = 0;
    restart();
    g_viewId = history_view::getViewId();
    g_isZoomRestored = !g_isLive && isLastTrace(traceIndex) && history_view::getAnalysisZoom().isOf(g_readFrom, g_readTo);
    if (!g_isZoomRestored) {
        history_view::setAnalysisZoom(makeZoom());
    }
}

bool isLastTrace(int traceIndex) {
    const history_view::Trace *trace = history_view::getTrace(traceIndex);
    const auto &zoom = history_view::getAnalysisZoom();
    return trace && history_view::isField(*trace, zoom.sourceKey, zoom.fieldName);
}

void open(int traceIndex) {
    openTrace(traceIndex, false);
}

void setTrace(int traceIndex) {
    openTrace(traceIndex, g_isLive);
}

static SpectrumOptions getOptions() {
    const auto &settings = getSettings();
    SpectrumOptions options;
    options.window = (Window)settings.window;
    options.method = (HarmonicsMethod)settings.harmonicsMethod;
    options.harmonics = settings.harmonics;
    options.fundamental = settings.fundamental;
    options.iecValue = (IecValue)settings.iecValue;
    options.iecSmoothing = settings.iecSmoothing;
    return options;
}

// In the thread of the analysis:

static std::shared_ptr<const Signal> makeSignal(SignalSamples &&samples) {
    auto signal = std::make_shared<Signal>();
    if (samples.voltageReader) {
        matchSamples(*samples.voltageReader, samples.samples, samples.voltage);
    }
    signal->samples = std::move(samples.samples);
    signal->voltage = std::move(samples.voltage);
    const auto &values = signal->samples.values;
    signal->envelope = Envelope(values.data(), values.size());
    measure(values.data(), values.size(), signal->samples.period, signal->measurements);
    return signal;
}

static std::shared_ptr<Result> makeResult(SpectrumAnalyzer &analyzer, std::shared_ptr<const Signal> signal, const SpectrumOptions &options) {
    auto result = std::make_shared<Result>();
    const auto &values = signal->samples.values;
    const float *voltage = signal->voltage.empty() ? nullptr : signal->voltage.data();
    result->hasSpectrum = analyzer.analyze(values.data(), values.size(), signal->samples.period, options, result->spectrum, voltage);
    result->noiseFloor = getNoiseFloor(result->spectrum.rms);
    result->signal = std::move(signal);
    return result;
}

static void setAnalysisResult(uint32_t request, std::shared_ptr<const Result> result, bool isWithoutValue = false) {
    std::lock_guard<std::mutex> lock(g_resultsMutex);
    g_hasAnalysisResult = true;
    g_analysisResult = { request, std::move(result), isWithoutValue };
}

// time: of the start of the analysis, ms
static void addToAverage(LiveAverager &averager, const Average &average, uint32_t time, Result &result) {
    if (!average.isOn || !result.hasSpectrum) {
        averager.reset();
        return;
    }
    // the bins of fewer samples are others
    if (result.isGrowing) {
        return;
    }
    SpectrumResult averaged;
    averager.add(result.spectrum, average.mode, average.count, time / 1000.0, result.signal->getLength(), averaged);
    result.spectrum = std::move(averaged);
    result.noiseFloor = getNoiseFloor(result.spectrum.rms);
    result.averageCount = average.mode == AVERAGE_PEAK_HOLD ? averager.getCount() : std::min(averager.getCount(), average.count);
}

// samples: new ones, otherwise the ones analysed before
static void analyze(std::shared_ptr<SignalSamples> samples) {
    uint32_t request = ++g_request;
    std::shared_ptr<const Signal> signal = g_signal;
    SpectrumOptions options = getOptions();
    analysis::post("page", [request, samples, signal, options](SpectrumAnalyzer &analyzer) {
        setAnalysisResult(request, makeResult(analyzer, samples ? makeSignal(std::move(*samples)) : signal, options));
    });
}

// The newest samples of the stream, with a voltage up to the time where both are there. Empty if
// there are no new ones.
static SignalSamples takeLiveSamples(Live &live, double length) {
    SignalSamples result;
    if (live.voltageStream) {
        live.voltageStream->take(live.voltageSamples);
    }
    if (!live.stream.take(live.samples)) {
        return result;
    }
    double voltageEnd = live.voltageSamples.getEnd();
    bool hasVoltage = live.voltageSamples.getSize() > 0 && voltageEnd > live.samples.getEnd() - MAX_VOLTAGE_DELAY;
    live.samples.get(length, true, result.samples, hasVoltage ? voltageEnd - MATCH_MARGIN : INFINITY);
    if (live.voltageStream) {
        history::Samples voltage;
        if (hasVoltage && !result.samples.values.empty()) {
            live.voltageSamples.get(voltageEnd - result.samples.time + MATCH_MARGIN, false, voltage);
        }
        result.voltage = matchSamples(voltage, result.samples);
    }
    return result;
}

// The newest samples.
static void analyzeLive() {
    uint32_t request = ++g_request;
    g_isAnalysing = true;
    g_liveAnalysisTime = millis();
    std::shared_ptr<Live> live = g_live;
    SpectrumOptions options = getOptions();
    double length = getSettings().liveTime;
    const Average &average = getAverage(getSettings().liveAverage);
    bool restartAverage = g_restartAverage;
    analysis::post("page", [request, live, options, length, &average, restartAverage](SpectrumAnalyzer &analyzer) {
        if (restartAverage) {
            live->averager.reset();
        }
        uint32_t startTime = millis();
        SignalSamples samples = takeLiveSamples(*live, length);
        size_t count = samples.samples.values.size();
        if (count < MIN_LIVE_SAMPLES) {
            setAnalysisResult(request, nullptr, live->samples.isWithoutValue());
            return;
        }
        bool isGrowing = count < live->samples.getCount(length);
        auto result = makeResult(analyzer, makeSignal(std::move(samples)), options);
        result->isGrowing = isGrowing;
        addToAverage(live->averager, average, startTime, *result);
        g_liveAnalysisDuration = millis() - startTime;
        setAnalysisResult(request, result);
    });
}

////////////////////////////////////////////////////////////////////////////////
// Live

bool canBeLive() {
    return g_trace.slotIndex >= 0;
}

bool isLive() {
    return g_isLive;
}

void setLive(bool isLive) {
    if (isLive != g_isLive && (!isLive || canBeLive())) {
        g_isLive = isLive;
        g_isHeld = false;
        restart();
    }
}

bool isHeld() {
    return g_isHeld;
}

void setHeld(bool isHeld) {
    if (g_isLive && isHeld != g_isHeld) {
        g_isHeld = isHeld;
        if (isHeld) {
            stopStream();
            g_valuesResult = g_result;
        }
        g_revision++;
    }
}

bool canRestartAverage() {
    return g_live && getAverage(getSettings().liveAverage).isOn;
}

void restartAverage() {
    if (canRestartAverage()) {
        g_restartAverage = true;
        g_valuesPacer.reset();
        analyzeLive();
    }
}

float getMaxLiveSampleRate() {
    return g_maxLiveSampleRate;
}

float getLiveSampleRate() {
    float sampleRate = getSettings().liveSampleRate;
    return g_maxLiveSampleRate > 0 ? std::min(sampleRate, g_maxLiveSampleRate) : sampleRate;
}

// False: there is no voltage, or its module is not ready.
static bool findLiveVoltage(LiveField &field) {
    return !g_voltage.name.empty() && findLiveField(g_voltage.slotIndex, g_voltage.fieldName, field);
}

static bool isLiveAnalysisDue() {
    uint32_t period = std::max(LIVE_PERIOD, MIN_PERIOD_PER_DURATION * g_liveAnalysisDuration);
    return !g_isAnalysing && millis() - g_liveAnalysisTime >= period;
}

static void updateLive() {
    LiveField voltageField;
    if (g_live && (g_live->isLost() || (isLiveAnalysisDue() && !g_live->voltageStream && findLiveVoltage(voltageField)))) {
        stopStream();
    }
    if (!g_live) {
        // also after the module was reloaded
        LiveField field;
        if (!findLiveField(g_trace.slotIndex, g_trace.fieldName, field)) {
            if (!g_isMessageSet) {
                clearResult();
                setMessage("The module is not ready");
            }
            return;
        }
        g_maxLiveSampleRate = field.maxSampleRate;
        g_live = std::make_shared<Live>(field, getLiveSampleRate());
        if (findLiveVoltage(voltageField)) {
            g_live->voltageStream = std::make_unique<LiveStream>(voltageField, getLiveSampleRate());
        }
        g_isAnalysing = false;
        g_restartAverage = false;
        g_liveAnalysisTime = g_liveSamplesTime = millis();
    }
    if (isLiveAnalysisDue()) {
        analyzeLive();
    }
}

////////////////////////////////////////////////////////////////////////////////
// The file

struct SavedFile {
    bool isSaved;
    std::string filePath;
};
static std::mutex g_savedFilesMutex;
static std::vector<SavedFile> g_savedFiles;

bool canSave() {
    return (bool)g_signal;
}

bool canSaveSpectrum() {
    return g_result && g_result->hasSpectrum;
}

// "/Recordings/DCP405+ #1 U 2026-12-22 14-10-00.dlog"
static std::string makeFilePath(const char *what, double startTime) {
    std::string name = std::string(RECORDINGS_DIR) + "/";
    for (char c : g_trace.name) {
        // not allowed in the names of the files
        name += (uint8_t)c < 0x20 || strchr("\\/:*?\"<>|", c) ? '_' : c;
    }
    int year, month, day, hour, minute, second;
    datetime::breakTime(datetime::utcToLocal((uint32_t)std::max(startTime, 0.0)), year, month, day, hour, minute, second);
    char time[32];
    snprintf(time, sizeof(time), " %04d-%02d-%02d %02d-%02d-%02d", year, month, day, hour, minute, second);
    return name + what + time + ".dlog";
}

static void postSave(const std::string &filePath, std::function<bool(const std::string &filePath)> write) {
    analysis::post("save" + filePath, [filePath, write](SpectrumAnalyzer &) {
        // the signal can be a part of a file that was saved here
        std::string freePath = storage::getFreeFilePath(filePath);
        bool isSaved = write(freePath);
        std::lock_guard<std::mutex> lock(g_savedFilesMutex);
        g_savedFiles.push_back({ isSaved, freePath });
    });
}

void save() {
    if (!canSave()) {
        return;
    }
    std::shared_ptr<const Signal> signal = g_signal;
    double startTime = g_trace.startTime + signal->samples.time;
    dlog_file::YAxis yAxis = g_trace.yAxis;
    postSave(makeFilePath("", startTime), [signal, startTime, yAxis](const std::string &filePath) {
        return writeSamplesFile(filePath, signal->samples, startTime, yAxis);
    });
}

void saveSpectrum() {
    if (!canSaveSpectrum()) {
        return;
    }
    std::shared_ptr<const Result> result = g_result;
    // the newest samples are used
    const history::Samples &samples = result->signal->samples;
    size_t firstUsed = samples.values.size() - result->spectrum.numUsedSamples;
    double startTime = g_trace.startTime + samples.time + (double)firstUsed * samples.period;
    dlog_file::YAxis yAxis = g_trace.yAxis;
    dlog_file::ScaleType yScaleType = getSettings().linearScale ? dlog_file::SCALE_LINEAR : dlog_file::SCALE_LOGARITHMIC;
    postSave(makeFilePath(" spectrum", startTime), [result, startTime, yAxis, yScaleType](const std::string &filePath) {
        return writeSpectrumFile(filePath, result->spectrum, startTime, yAxis, yScaleType);
    });
}

static void showSavedFiles() {
    std::vector<SavedFile> files;
    {
        std::lock_guard<std::mutex> lock(g_savedFilesMutex);
        files.swap(g_savedFiles);
    }
    for (const auto &file : files) {
        if (file.isSaved) {
            gui::showSavedMessage(file.filePath);
        } else {
            gui::g_deviceAppContext.errorMessage("The file can't be saved");
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

void tick() {
    if (g_live && millis() - g_updateTime > MAX_TIME_WITHOUT_UPDATE) {
        stopStream();
    }
    showSavedFiles();
}

////////////////////////////////////////////////////////////////////////////////
// The axes

static void resetSignalRange() {
    // the newest few periods
    double length = g_result->signal->getLength();
    // The fundamental is also right for a signal that crosses its middle more than once in a
    // period.
    double fundamental = g_result->spectrum.fundamental;
    double period = fundamental > 0 ? 1 / fundamental : g_result->signal->measurements.period;
    double shown = length > MANY_PERIODS * period ? SHOWN_PERIODS * period : length;
    g_axisRanges[VIEW_SIGNAL].set(0, length, MIN_SHOWN_SAMPLES * g_result->signal->samples.period, length - shown, length);
}

// All of the axis, or up to the last harmonic that is measured.
static void resetSpectrumRange() {
    const SpectrumResult &spectrum = g_result->spectrum;
    double end = spectrum.sampleRate / 2;
    double from = 0;
    double to = end;
    if (getSettings().harmonicsRange && !spectrum.harmonics.empty()) {
        from = spectrum.fundamental / 2;
        to = std::min((g_result->getNumHarmonics() + 0.5) * spectrum.fundamental, end);
    }
    AxisRange &range = g_axisRanges[VIEW_SPECTRUM];
    if (getSettings().logarithmicAxis) {
        double first = log10(spectrum.binWidth);
        range.set(first, log10(end), MIN_SHOWN_DECADES, from > 0 ? log10(from) : first, log10(to));
    } else {
        range.set(0, end, MIN_SHOWN_BINS * spectrum.binWidth, 0, to);
    }
    g_isRangeOfUser[VIEW_SPECTRUM] = false;
}

// The same frequencies are shown on the axis for other bins.
static void updateSpectrumRange() {
    const SpectrumResult &spectrum = g_result->spectrum;
    AxisRange &range = g_axisRanges[VIEW_SPECTRUM];
    if (getSettings().logarithmicAxis) {
        range.set(log10(spectrum.binWidth), range.max, MIN_SHOWN_DECADES, range.from, range.to);
    } else {
        range.set(0, range.max, MIN_SHOWN_BINS * spectrum.binWidth, range.from, range.to);
    }
}

// The same time before the newest sample is shown, or all of them again.
static void updateSignalRange() {
    AxisRange &range = g_axisRanges[VIEW_SIGNAL];
    double length = g_result->signal->getLength();
    double change = length - range.max;
    double from = range.canZoomOut() ? range.from + change : 0;
    double to = range.canZoomOut() ? range.to + change : length;
    range.set(0, length, MIN_SHOWN_SAMPLES * g_result->signal->samples.period, from, to);
    g_signalCursor += change;
    if (g_signalCursor < 0) {
        g_signalCursor = NAN;
    }
}

bool areHarmonicsInDecibels() {
    const LimitCheck *check = getLimitCheck();
    return !getSettings().linearScale && (!check || check->verdict == LIMIT_VERDICT_NONE);
}

static void updateHarmonicsRange() {
    // live a signal can be without harmonics for a moment
    int numHarmonics = g_result->getNumHarmonics();
    if (numHarmonics == 0 && !g_isOpening) {
        return;
    }
    // in % from the second one: the first one is always 100 %
    double first = areHarmonicsInDecibels() ? 0.5 : 1.5;
    double end = std::max(numHarmonics, 2) + 0.5;
    AxisRange &range = g_axisRanges[VIEW_HARMONICS];
    if (end != range.max || !range.canZoomOut()) {
        range.set(first, end, MIN_SHOWN_HARMONICS, first, end);
    } else {
        range.set(first, end, MIN_SHOWN_HARMONICS, std::max(range.from, first), range.to);
    }
}

AxisRange &getAxisRange() {
    return g_axisRanges[getView()];
}

bool canZoomIn() {
    return getResult() && getMessage().empty() && getAxisRange().canZoomIn();
}

bool canZoomOut() {
    return getResult() && getMessage().empty() && getAxisRange().canZoomOut();
}

void zoom(double factor) {
    AxisRange &range = getAxisRange();
    double cursor = getCursor();
    bool isShown = cursor >= range.from && cursor <= range.to;
    range.zoom(factor, isShown ? cursor : (range.from + range.to) / 2);
    onAxisRangeChanged();
}

void onAxisRangeChanged() {
    g_isRangeOfUser[getView()] = true;
    g_revision++;
}

////////////////////////////////////////////////////////////////////////////////

// In a thread of its own: there can be a lot of samples.
static void measureRange(std::shared_ptr<SampleReader> reader) {
    static JobThread &thread = *new JobThread;
    uint32_t request = g_measurement;
    thread.add("measure", [reader, request] {
        auto isCancelled = [request] { return request != g_measurement; };
        Measurements measurements;
        measure(*reader, isCancelled, measurements);
        std::lock_guard<std::mutex> lock(g_resultsMutex);
        if (!isCancelled()) {
            g_hasMeasurementsResult = true;
            g_measurementsRequest = request;
            g_measurementsResult = measurements;
        }
    });
}

static void takeSamples(SamplesResult &result) {
    if (result.request != g_request) {
        return;
    }
    g_isReading = false;
    g_measurement++;
    g_isPartOfRange = result.reader != nullptr;
    if (g_isPartOfRange) {
        measureRange(result.reader);
    }
    if (result.message.empty()) {
        analyze(result.samples);
    } else {
        setMessage(result.message);
    }
}

// No new live samples.
static void takeNoSamples(bool isWithoutValue) {
    // a restart of the stream takes some time
    if (isWithoutValue || millis() - g_liveSamplesTime >= MAX_TIME_WITHOUT_SAMPLES) {
        clearResult();
        setMessage(isWithoutValue ? "There is no value now, e.g. the output is off" : "No samples from the module");
    }
}

static void updateRanges(double oldSampleRate) {
    if (g_isOpening && !g_isRangeOfUser[VIEW_SIGNAL]) {
        resetSignalRange();
    } else {
        updateSignalRange();
    }
    if (g_result->hasSpectrum) {
        bool isOtherRate = fabs(g_result->spectrum.sampleRate - oldSampleRate) > 1e-3 * oldSampleRate;
        if (g_resetSpectrumRange || isOtherRate || (g_isOpening && !g_isRangeOfUser[VIEW_SPECTRUM])) {
            g_resetSpectrumRange = false;
            resetSpectrumRange();
        } else {
            updateSpectrumRange();
        }
        updateHarmonicsRange();
    }
    g_isOpening = g_isOpening && g_result->isGrowing;
}

static void restoreZoom() {
    const auto &zoom = history_view::getAnalysisZoom();
    for (int view = 0; view < NUM_VIEWS; view++) {
        const auto &axis = zoom.axes[view];
        if (axis.isSet) {
            AxisRange &range = g_axisRanges[view];
            range.set(range.min, range.max, range.minSpan, std::max(axis.from, range.min), axis.to);
            g_isRangeOfUser[view] = true;
        }
    }
    g_signalCursor = zoom.signalCursor;
    g_cursorFrequency = zoom.cursorFrequency;
    g_selectedHarmonic = zoom.selectedHarmonic;
}

// The history page keeps what is shown of its trace.
static void storeZoom() {
    // (not while the page goes out and the history page shows something else)
    if (!g_result || g_isReading || g_viewId != history_view::getViewId()) {
        return;
    }
    history_view::AnalysisZoom zoom = makeZoom();
    for (int view = 0; view < NUM_VIEWS; view++) {
        // (all the harmonics: with the first one or without it)
        if (g_isRangeOfUser[view] && (view != VIEW_HARMONICS || g_axisRanges[view].canZoomOut())) {
            zoom.axes[view] = { true, g_axisRanges[view].from, g_axisRanges[view].to };
        }
    }
    zoom.signalCursor = g_signalCursor;
    zoom.cursorFrequency = g_cursorFrequency;
    zoom.selectedHarmonic = g_selectedHarmonic;
    history_view::setAnalysisZoom(zoom);
}

static void takeAnalysis(const AnalysisResult &result) {
    if (result.request != g_request) {
        return;
    }
    g_isAnalysing = false;
    if (!result.result) {
        takeNoSamples(result.isWithoutValue);
        return;
    }
    static double g_shownSampleRate;
    g_result = result.result;
    g_signal = g_result->signal;
    if (!g_isLive || g_isHeld || g_valuesPacer.take(millis() / 1000.0, VALUES_PERIOD)) {
        g_valuesResult = g_result;
    }
    g_liveSamplesTime = millis();
    g_restartAverage = false;
    g_isMessageSet = false;
    g_message.clear();
    g_revision++;
    updateRanges(g_shownSampleRate);
    if (g_isZoomRestored) {
        g_isZoomRestored = false;
        restoreZoom();
    }
    if (g_result->hasSpectrum) {
        g_shownSampleRate = g_result->spectrum.sampleRate;
    }
    if (g_result->getHarmonic(g_selectedHarmonic)) {
        // the fundamental can be another one
        g_cursorFrequency = g_result->getHarmonic(g_selectedHarmonic)->frequency;
    } else if (!g_isLive || g_result->getNumHarmonics() > 0) {
        g_selectedHarmonic = 0;
    }
    g_revision++;
    if (g_analyzeAgain) {
        g_analyzeAgain = false;
        analyze(nullptr);
    }
}

void update() {
    g_updateTime = millis();
    SamplesResult samplesResult;
    AnalysisResult analysisResult;
    bool hasSamplesResult;
    bool hasAnalysisResult;
    {
        std::lock_guard<std::mutex> lock(g_resultsMutex);
        hasSamplesResult = g_hasSamplesResult;
        if (hasSamplesResult) {
            samplesResult = std::move(g_samplesResult);
            g_hasSamplesResult = false;
        }
        hasAnalysisResult = g_hasAnalysisResult;
        if (hasAnalysisResult) {
            analysisResult = std::move(g_analysisResult);
            g_hasAnalysisResult = false;
        }
        if (g_hasMeasurementsResult) {
            g_hasMeasurementsResult = false;
            if (g_measurementsRequest == g_measurement) {
                g_rangeMeasurements = g_measurementsResult;
                g_revision++;
            }
        }
    }
    if (hasSamplesResult) {
        takeSamples(samplesResult);
    }
    if (hasAnalysisResult) {
        takeAnalysis(analysisResult);
    }
    storeZoom();
    if (g_isLive && !g_isHeld) {
        updateLive();
    }
    if (!g_result && !g_isMessageSet && g_message.empty() && millis() - g_openTime >= READING_MESSAGE_DELAY) {
        g_message = g_isLive ? "Waiting for the samples..." : "Reading the samples...";
        g_revision++;
    }
}

const Result *getResult() {
    return g_result.get();
}

const Result *getValuesResult() {
    return g_valuesResult.get();
}

const Measurements &getMeasurements() {
    return g_isPartOfRange || !g_result ? g_rangeMeasurements : g_result->signal->measurements;
}

const std::string &getMessage() {
    static const std::string TOO_FEW_SAMPLES = "Too few samples: zoom out or record faster";
    static const std::string NO_HARMONICS = "No harmonics";
    static const std::string NONE;
    if (!g_result) {
        return g_message;
    }
    if (getView() != VIEW_SIGNAL && !g_result->hasSpectrum) {
        return TOO_FEW_SAMPLES;
    }
    return getView() == VIEW_HARMONICS && g_result->getNumHarmonics() == 0 ? NO_HARMONICS : NONE;
}

bool isLiveOffered() {
    bool hasTooFewSamples = g_result && !g_result->hasSpectrum && getView() != VIEW_SIGNAL;
    return !g_isLive && canBeLive() && (g_isMessageSet || hasTooFewSamples);
}

uint32_t getRevision() {
    return g_revision;
}

struct ShownLimitCheck {
    LimitCheck check;
    uint32_t revision = 0;
};

static const LimitCheck *checkResult(const Result *result, ShownLimitCheck &shown) {
    LimitOptions options;
    options.limitClass = (LimitClass)getSettings().limitClass;
    if (options.limitClass == LIMIT_CLASS_NONE || !isCurrent() || !result || !result->hasSpectrum) {
        return nullptr;
    }
    if (shown.revision != g_revision) {
        shown.revision = g_revision;
        if (!getVoltageName().empty()) {
            options.power = result->spectrum.power.active;
            options.powerFactor = result->spectrum.power.powerFactor;
        } else {
            options.power = getSettings().power > 0 ? getSettings().power : NAN;
            options.powerFactor = getSettings().powerFactor > 0 ? getSettings().powerFactor : NAN;
        }
        shown.check = checkLimits(result->spectrum, options);
    }
    return &shown.check;
}

const LimitCheck *getLimitCheck() {
    static ShownLimitCheck g_shown;
    return checkResult(g_result.get(), g_shown);
}

const LimitCheck *getValuesLimitCheck() {
    static ShownLimitCheck g_shown;
    return checkResult(g_valuesResult.get(), g_shown);
}

const HarmonicLimit *getHarmonicLimit(const LimitCheck *check, int number) {
    // from the second harmonic
    int index = number - 2;
    if (!check || index < 0 || index >= (int)check->harmonics.size() || check->harmonics[index].status == LIMIT_STATUS_NONE) {
        return nullptr;
    }
    return &check->harmonics[index];
}

////////////////////////////////////////////////////////////////////////////////
// The settings

const persist_conf::AnalysisView &getSettings() {
    return history_view::getAnalysisSettings();
}

void setSettings(const persist_conf::AnalysisView &settings) {
    SpectrumOptions old = getOptions();
    bool isOtherAxis = settings.logarithmicAxis != getSettings().logarithmicAxis || settings.harmonicsRange != getSettings().harmonicsRange;
    bool isOtherLive = settings.liveTime != getSettings().liveTime || settings.liveAverage != getSettings().liveAverage;
    float oldSampleRate = getLiveSampleRate();
    history_view::setAnalysisSettings(settings);
    SpectrumOptions options = getOptions();
    // other harmonics are measured
    bool isOtherRange = options.harmonics != old.harmonics || options.fundamental != old.fundamental;
    bool isOtherResult = isOtherRange || options.window != old.window || options.method != old.method ||
        options.iecValue != old.iecValue || options.iecSmoothing != old.iecSmoothing;
    g_revision++;
    if (isOtherResult) {
        g_resetSpectrumRange = g_resetSpectrumRange || isOtherRange || isOtherAxis;
        if (g_live) {
            g_restartAverage = true;
            g_valuesPacer.reset();
            analyzeLive();
        } else if (g_signal && !g_isReading) {
            analyze(nullptr);
        } else {
            g_analyzeAgain = true;
        }
    } else if (isOtherAxis && g_result && g_result->hasSpectrum) {
        resetSpectrumRange();
    }
    if (g_result && g_result->hasSpectrum) {
        updateHarmonicsRange();
    }
    if (g_live && getLiveSampleRate() != oldSampleRate) {
        g_live->setSampleRate(getLiveSampleRate());
    }
    if (isOtherLive && g_live) {
        g_valuesPacer.reset();
        analyzeLive();
    } else if (isOtherLive && g_isLive && g_signal) {
        // held: the newest samples without the average
        analyze(nullptr);
    }
}

View getView() {
    return (View)getSettings().view;
}

void setView(View view) {
    auto settings = getSettings();
    settings.view = view;
    setSettings(settings);
}

////////////////////////////////////////////////////////////////////////////////
// The cursor

static double toAxis(double frequency) {
    return getSettings().logarithmicAxis ? log10(frequency) : frequency;
}

static double toFrequency(double position) {
    return getSettings().logarithmicAxis ? pow(10, position) : position;
}

double getCursor() {
    switch (getView()) {
    case VIEW_SIGNAL: return g_signalCursor;
    case VIEW_SPECTRUM: return isNaN(g_cursorFrequency) ? NAN : toAxis(g_cursorFrequency);
    default: return g_selectedHarmonic > 0 ? g_selectedHarmonic : NAN;
    }
}

static void setSpectrumCursor(double position, double distance) {
    g_selectedHarmonic = 0;
    double nearest = distance;
    for (const auto &harmonic : g_result->spectrum.harmonics) {
        double harmonicDistance = fabs(toAxis(harmonic.frequency) - position);
        if (!isNaN(harmonic.rms) && harmonicDistance <= nearest) {
            nearest = harmonicDistance;
            g_selectedHarmonic = harmonic.number;
            g_cursorFrequency = harmonic.frequency;
        }
    }
    if (g_selectedHarmonic == 0) {
        size_t bin = findHighestBin(g_result->spectrum, toFrequency(position - distance), toFrequency(position + distance));
        g_cursorFrequency = (double)bin * g_result->spectrum.binWidth;
    }
}

void setCursor(double position, double distance) {
    if (!g_result) {
        return;
    }
    if (getView() == VIEW_SIGNAL) {
        // on a sample
        const Signal &signal = *g_result->signal;
        double index = std::clamp(floor(position / signal.samples.period), 0.0, (double)signal.samples.values.size() - 1);
        g_signalCursor = (index + 0.5) * signal.samples.period;
    } else if (!g_result->hasSpectrum) {
        return;
    } else if (getView() == VIEW_SPECTRUM) {
        setSpectrumCursor(position, distance);
    } else {
        selectHarmonic((int)round(position));
    }
    g_revision++;
}

void clearCursor() {
    if (getView() == VIEW_SIGNAL) {
        g_signalCursor = NAN;
    } else {
        g_cursorFrequency = NAN;
        g_selectedHarmonic = 0;
    }
    g_revision++;
}

// The chart moves with the cursor when it leaves it.
static void showCursor() {
    AxisRange &range = getAxisRange();
    double cursor = getCursor();
    if (cursor < range.from) {
        range.moveTo(cursor);
        onAxisRangeChanged();
    } else if (cursor > range.to) {
        range.moveTo(cursor - (range.to - range.from));
        onAxisRangeChanged();
    }
}

void moveCursor(int steps) {
    if (!g_result || !getMessage().empty()) {
        return;
    }
    AxisRange &range = getAxisRange();
    double pixel = (range.to - range.from) / getChartWidth();
    double cursor = getCursor();
    if (getView() == VIEW_HARMONICS) {
        int last = g_result->getNumHarmonics();
        selectHarmonic(std::clamp(isNaN(cursor) ? 2 : g_selectedHarmonic + steps, 1, last));
    } else if (isNaN(cursor) || cursor < range.from || cursor > range.to) {
        setCursor((range.from + range.to) / 2, pixel / 2);
    } else if (getView() == VIEW_SIGNAL) {
        setCursor(cursor + steps * std::max(pixel, g_result->signal->samples.period), 0);
    } else {
        double binWidth = g_result->spectrum.binWidth;
        double bin = getSettings().logarithmicAxis ? log10(1 + binWidth / g_cursorFrequency) : binWidth;
        double step = std::max(pixel, bin);
        // the highest bin of a pixel is not in its middle: at least one farther
        double position = std::clamp(cursor + steps * step, range.min, range.max);
        setCursor(position, step / 2 * 0.98);
    }
    showCursor();
    g_revision++;
}

double getCursorFrequency() {
    return g_cursorFrequency;
}

double getCursorRms(const Result &result) {
    if (!result.hasSpectrum || isNaN(g_cursorFrequency)) {
        return NAN;
    }
    const Harmonic *harmonic = result.getHarmonic(g_selectedHarmonic);
    if (harmonic) {
        return harmonic->rms;
    }
    const auto &rms = result.spectrum.rms;
    size_t bin = (size_t)round(g_cursorFrequency / result.spectrum.binWidth);
    return bin < rms.size() ? rms[bin] : NAN;
}

int getSelectedHarmonic() {
    return g_selectedHarmonic;
}

void selectHarmonic(int number) {
    const Harmonic *harmonic = g_result ? g_result->getHarmonic(number) : nullptr;
    if (harmonic) {
        g_selectedHarmonic = number;
        g_cursorFrequency = harmonic->frequency;
        if (getView() == VIEW_HARMONICS) {
            showCursor();
        }
        g_revision++;
    }
}

} // namespace analysis_view
} // namespace eez
