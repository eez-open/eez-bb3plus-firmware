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

#include <bb3/analysis/remote_analysis.h>

#include <algorithm>
#include <mutex>
#include <vector>

#include <bb3/firmware.h>
#include <bb3/analysis/analysis.h>
#include <bb3/analysis/live_stream.h>
#include <bb3/analysis/matched_samples.h>
#include <bb3/analysis/recorded_samples.h>
#include <bb3/history/history.h>
#include <bb3/history/history_view.h>
#include <bb3/history/recording_source.h>
#include <bb3/job_thread.h>

namespace eez {
namespace analysis {
namespace remote {

// how often the live samples are taken
static const uint32_t LIVE_INTERVAL = 20; // ms
// Without live samples that long it fails, a slow field has more time.
static const double MAX_TIME_WITHOUT_SAMPLES = 2;
static const double MAX_PERIODS_WITHOUT_SAMPLES = 5;
// If there is always a gap before all the live samples are there: it fails after so many times
// the time asked for, and so many seconds.
static const double MAX_LIVE_TIMES = 3;
static const double MAX_LIVE_TIME = 10;

static const char *NOT_VOLTAGE = "The voltage is not in V";
static const char *NOT_READABLE_VOLTAGE = "The samples of the voltage can't be read";

// the settings when it was started
struct Request {
    uint32_t run = 0;
    Source source;
    Voltage voltage;
    SpectrumOptions options;
};

static std::mutex g_mutex;
static Source g_source;
static Voltage g_voltage;
static SpectrumOptions g_options;
static State g_state;
static std::string g_error;
static std::shared_ptr<const Result> g_result;
// The results of the runs before are ignored.
static uint32_t g_run;

// A recording, a file, and the live samples. (The history has its own thread.)
static JobThread &getThread() {
    static auto &thread = *new JobThread;
    return thread;
}

Source getSource() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_source;
}

void setSource(const Source &source) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_source = source;
}

Voltage getVoltage() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_voltage;
}

void setVoltage(const Voltage &voltage) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_voltage = voltage;
}

SpectrumOptions getOptions() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_options;
}

void setOptions(const SpectrumOptions &options) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_options = options;
}

State getState(std::string &error) {
    std::lock_guard<std::mutex> lock(g_mutex);
    error = g_error;
    return g_state;
}

std::shared_ptr<const Result> getResult() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_result;
}

void reset() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_run++;
    g_source = Source();
    g_voltage = Voltage();
    g_options = SpectrumOptions();
    g_state = STATE_IDLE;
    g_error.clear();
    g_result.reset();
}

////////////////////////////////////////////////////////////////////////////////

static bool isRunning(uint32_t run) {
    std::lock_guard<std::mutex> lock(g_mutex);
    return run == g_run;
}

static void fail(uint32_t run, const std::string &error) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (run == g_run) {
        g_state = STATE_FAILED;
        g_error = error;
    }
}

// What was read or collected.
struct Input {
    history::Samples samples;
    Unit unit = UNIT_UNKNOWN;
    // at the times of the samples, empty: without the voltage
    std::vector<float> voltage;
    // what the voltage is still to be read from
    std::shared_ptr<SampleReader> voltageReader;
    // all of the range, nullptr: samples has them
    std::shared_ptr<SampleReader> reader;
    Measurements measurements;
};

static bool hasPartOfRange(const Input &input) {
    return !input.samples.values.empty() && input.samples.values.size() < input.samples.numInRange;
}

static bool isVoltageUsed(const Request &request, Unit unit) {
    return request.voltage.type != VOLTAGE_NONE && unit == UNIT_AMPER;
}

static void analyze(const Request &request, std::shared_ptr<const Input> input) {
    post("remote", [request, input](SpectrumAnalyzer &analyzer) {
        if (!isRunning(request.run)) {
            return;
        }
        auto result = std::make_shared<Result>();
        const history::Samples &samples = input->samples;
        const auto &values = samples.values;
        const float *voltage = input->voltage.empty() ? nullptr : input->voltage.data();
        result->time = samples.time;
        result->period = samples.period;
        result->numSamples = values.size();
        result->numInRange = samples.numInRange;
        result->unit = input->unit;
        result->measurements = input->measurements;
        result->hasSpectrum = analyzer.analyze(values.data(), values.size(), samples.period, request.options, result->spectrum, voltage);
        std::lock_guard<std::mutex> lock(g_mutex);
        if (request.run == g_run) {
            g_state = STATE_DONE;
            g_result = result;
        }
    });
}

// Returns why it fails.
static std::string readVoltage(Input &input) {
    if (!matchSamples(*input.voltageReader, input.samples, input.voltage)) {
        return NOT_READABLE_VOLTAGE;
    }
    bool hasVoltage = std::any_of(input.voltage.begin(), input.voltage.end(), [](float value) { return !isnan(value); });
    return hasVoltage ? "" : "The voltage has no samples in this time";
}

// Not in the thread of the history: there can be a lot of samples.
static void measureAndAnalyze(const Request &request, std::shared_ptr<Input> input) {
    if (input->voltageReader) {
        std::string error = readVoltage(*input);
        if (!error.empty()) {
            fail(request.run, error);
            return;
        }
    }
    if (input->reader) {
        measure(*input->reader, [&] { return !isRunning(request.run); }, input->measurements);
    } else {
        const auto &values = input->samples.values;
        measure(values.data(), values.size(), input->samples.period, input->measurements);
    }
    analyze(request, input);
}

////////////////////////////////////////////////////////////////////////////////
// The history, a recording and a file

typedef std::vector<history::CatalogEntry> Catalog;

static Catalog::const_iterator findEntry(const Catalog &catalog, const std::string &sourceKey, const std::string &fieldName) {
    return std::find_if(catalog.begin(), catalog.end(), [&](const auto &entry) {
        return entry.source.key == sourceKey && entry.field.info.name == fieldName;
    });
}

static Unit getUnit(const Catalog &catalog, const std::string &sourceKey, const std::string &fieldName) {
    auto entry = findEntry(catalog, sourceKey, fieldName);
    return entry == catalog.end() ? UNIT_UNKNOWN : (Unit)entry->field.info.unit;
}

static double getEnd(const history::Samples &samples) {
    return samples.time + (double)samples.values.size() * samples.period;
}

// Returns why it fails.
static std::string readHistoryInput(history_view::DataSource &history, const Request &request, Input &input) {
    const Source &source = request.source;
    const Voltage &voltage = request.voltage;
    std::string error = readRecordedSamples(history, source.sourceKey, source.fieldName, source.from, source.to, input.samples);
    if (!error.empty()) {
        return error;
    }
    Catalog catalog;
    if (history::getCatalog(catalog) != history::RESULT_OK) {
        return "The history can't be read";
    }
    input.unit = getUnit(catalog, source.sourceKey, source.fieldName);
    if (!isVoltageUsed(request, input.unit)) {
        return "";
    }
    if (findEntry(catalog, voltage.sourceKey, voltage.fieldName) == catalog.end()) {
        return "There is no history of the voltage";
    }
    if (getUnit(catalog, voltage.sourceKey, voltage.fieldName) != UNIT_VOLT) {
        return NOT_VOLTAGE;
    }
    history::Result result = history.openSamples(voltage.sourceKey, voltage.fieldName, input.samples.time - MATCH_MARGIN,
                                                 getEnd(input.samples) + MATCH_MARGIN, input.voltageReader);
    return result == history::RESULT_OK ? "" : NOT_READABLE_VOLTAGE;
}

static void readHistory(const Request &request) {
    history_view::DataSource &history = history_view::getHistorySource();
    bool ok = history.post("remote analysis", [&history, request] {
        auto input = std::make_shared<Input>();
        std::string error = readHistoryInput(history, request, *input);
        if (error.empty() && hasPartOfRange(*input) &&
            history.openSamples(request.source.sourceKey, request.source.fieldName, request.source.from, request.source.to, input->reader) != history::RESULT_OK) {
            error = "The samples can't be read";
        }
        if (error.empty()) {
            getThread().add("", [request, input] { measureAndAnalyze(request, input); });
        } else {
            fail(request.run, error);
        }
    });
    if (!ok) {
        fail(request.run, "The history is off");
    }
}

static std::string readRecordingInput(const Request &request, Input &input) {
    const Source &source = request.source;
    const Voltage &voltage = request.voltage;
    history::Recording recording;
    history::Result result = history::getRecording(source.recordingId, recording);
    if (result != history::RESULT_OK) {
        return result == history::RESULT_NOT_FOUND ? "There is no such recording" : "The recording can't be read";
    }
    bool isFinished = recording.state == history::RECORDING_DONE || recording.state == history::RECORDING_INTERRUPTED;
    if (isFinished && recording.size == 0) {
        return "The samples of the recording were deleted, use its file";
    }
    auto findColumn = [&](const std::string &sourceKey, const std::string &fieldName) {
        return std::find_if(recording.columns.begin(), recording.columns.end(), [&](const history::RecordingColumn &column) {
            return column.sourceKey == sourceKey && column.info.name == fieldName && column.info.bits == 0;
        });
    };
    double first = recording.from - MATCH_MARGIN;
    double last = recording.to + MATCH_MARGIN;
    auto open = [&](const std::string &sourceKey, const std::string &fieldName, double from, double to, std::shared_ptr<SampleReader> &reader) {
        return history::openRecordingSamples(source.recordingId, sourceKey, fieldName, std::max(from, first), std::min(to, last), reader) == history::RESULT_OK;
    };
    auto column = findColumn(source.sourceKey, source.fieldName);
    if (column == recording.columns.end()) {
        return "The recording has no such field";
    }
    result = history::getRecordingSamples(source.recordingId, source.sourceKey, source.fieldName, std::max(source.from, first), std::min(source.to, last),
                                          MAX_RECORDED_SAMPLES, input.samples);
    if (result != history::RESULT_OK) {
        return "The recording can't be read";
    }
    if (input.samples.values.empty()) {
        return "Nothing was recorded in this time";
    }
    if (hasPartOfRange(input) && !open(source.sourceKey, source.fieldName, source.from, source.to, input.reader)) {
        return "The recording can't be read";
    }
    input.unit = (Unit)column->info.unit;
    if (!isVoltageUsed(request, input.unit)) {
        return "";
    }
    auto voltageColumn = findColumn(voltage.sourceKey, voltage.fieldName);
    if (voltageColumn == recording.columns.end()) {
        return "The recording has no such field of the voltage";
    }
    if (voltageColumn->info.unit != UNIT_VOLT) {
        return NOT_VOLTAGE;
    }
    bool ok = open(voltage.sourceKey, voltage.fieldName, input.samples.time - MATCH_MARGIN, getEnd(input.samples) + MATCH_MARGIN, input.voltageReader);
    return ok ? "" : NOT_READABLE_VOLTAGE;
}

static std::string readFileInput(const Request &request, Input &input) {
    const Source &source = request.source;
    history_view::RecordingHeader header;
    int err;
    if (!history_view::readRecordingHeader(source.filePath, header, err)) {
        return err == SCPI_ERROR_FILE_NOT_FOUND ? "There is no such file" : "The file can't be read";
    }
    const dlog_file::Parameters &parameters = *header.parameters;
    history::Result result = history_view::readFileSamples(source.filePath, header, source.column, source.from, source.to, MAX_RECORDED_SAMPLES, input.samples);
    if (result == history::RESULT_NOT_FOUND) {
        return source.column < parameters.numYAxes ? "The column has no samples of a signal in time" : "There is no such column";
    }
    if (result != history::RESULT_OK) {
        return "The file can't be read";
    }
    if (input.samples.values.empty()) {
        return "Nothing was recorded in this time";
    }
    if (hasPartOfRange(input) &&
        history_view::openFileSamples(source.filePath, header, source.column, source.from, source.to, input.reader) != history::RESULT_OK) {
        return "The file can't be read";
    }
    input.unit = parameters.yAxes[source.column].unit;
    if (!isVoltageUsed(request, input.unit)) {
        return "";
    }
    int column = request.voltage.column;
    if (column >= parameters.numYAxes) {
        return "There is no such column of the voltage";
    }
    if (parameters.yAxes[column].unit != UNIT_VOLT) {
        return NOT_VOLTAGE;
    }
    result = history_view::openFileSamples(source.filePath, header, column, input.samples.time, getEnd(input.samples), input.voltageReader);
    return result == history::RESULT_OK ? "" : NOT_READABLE_VOLTAGE;
}

static void readRecordingOrFile(const Request &request) {
    auto input = std::make_shared<Input>();
    std::string error = (request.source.type == SOURCE_RECORDING ? readRecordingInput : readFileInput)(request, *input);
    if (error.empty()) {
        measureAndAnalyze(request, input);
    } else {
        fail(request.run, error);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Live

class LiveInput {
public:
    LiveInput(const LiveField &field, float sampleRate)
        : m_stream(field, sampleRate)
        , m_maxTimeWithoutSamples(std::max(MAX_TIME_WITHOUT_SAMPLES, MAX_PERIODS_WITHOUT_SAMPLES / sampleRate))
        , m_samplesTime(history::getMonotonicTime()) {
    }

    // Takes the new samples. Returns why it fails.
    std::string update() {
        if (m_stream.isLost()) {
            return "The module was restarted";
        }
        double now = history::getMonotonicTime();
        if (m_stream.take(m_samples) && !m_samples.isWithoutValue()) {
            m_samplesTime = now;
        }
        if (now - m_samplesTime > m_maxTimeWithoutSamples) {
            return m_samples.isWithoutValue() ? "There is no value now, e.g. the output is off" : "No samples from the module";
        }
        return "";
    }

    const LiveSamples &getSamples() const {
        return m_samples;
    }

private:
    LiveStream m_stream;
    LiveSamples m_samples;
    double m_maxTimeWithoutSamples;
    // when the last ones came
    double m_samplesTime;
};

// False: not all the samples of the length are there yet. voltage: nullptr if it is not used, or
// each sample has its voltage, only at the ends some can be missing.
static bool getLiveInput(const LiveInput &source, const LiveInput *voltage, double length, Input &input) {
    const LiveSamples &samples = source.getSamples();
    size_t count = samples.getCount(length);
    if (samples.getSize() < count) {
        return false;
    }
    if (!voltage) {
        samples.get(length, false, input.samples);
        return true;
    }
    // up to the time where both are there
    double end = voltage->getSamples().getEnd();
    samples.get(length, false, input.samples, end - MATCH_MARGIN);
    if (input.samples.values.size() < count) {
        return false;
    }
    history::Samples voltageSamples;
    voltage->getSamples().get(end - input.samples.time + MATCH_MARGIN, false, voltageSamples);
    input.voltage = matchSamples(voltageSamples, input.samples);
    auto numMissing = std::count_if(input.voltage.begin(), input.voltage.end(), [](float value) { return isnan(value); });
    return (double)numMissing <= 2 * MATCH_MARGIN / input.samples.period;
}

static std::unique_ptr<LiveInput> startLive(const Catalog &catalog, const std::string &sourceKey, const std::string &fieldName, float sampleRate) {
    auto entry = findEntry(catalog, sourceKey, fieldName);
    LiveField field;
    if (entry == catalog.end() || !findLiveField(entry->slotIndex, fieldName, field)) {
        return nullptr;
    }
    return std::make_unique<LiveInput>(field, std::min(sampleRate, field.maxSampleRate));
}

// Waits until all the samples are there.
static void collectLive(const Request &request) {
    const Source &source = request.source;
    Catalog catalog = history::getFieldsInUse();
    std::unique_ptr<LiveInput> live = startLive(catalog, source.sourceKey, source.fieldName, source.sampleRate);
    if (!live) {
        fail(request.run, "There is no such field in a slot, or its module is not ready");
        return;
    }
    auto input = std::make_shared<Input>();
    input->unit = getUnit(catalog, source.sourceKey, source.fieldName);
    std::unique_ptr<LiveInput> liveVoltage;
    if (isVoltageUsed(request, input->unit)) {
        const Voltage &voltage = request.voltage;
        liveVoltage = startLive(catalog, voltage.sourceKey, voltage.fieldName, source.sampleRate);
        if (!liveVoltage) {
            fail(request.run, "There is no such field of the voltage in a slot, or its module is not ready");
            return;
        }
        if (getUnit(catalog, voltage.sourceKey, voltage.fieldName) != UNIT_VOLT) {
            fail(request.run, NOT_VOLTAGE);
            return;
        }
    }
    double startTime = history::getMonotonicTime();
    do {
        sleepMs(LIVE_INTERVAL);
        if (!isRunning(request.run)) {
            return;
        }
        std::string error = live->update();
        if (error.empty() && liveVoltage) {
            error = liveVoltage->update();
        }
        if (error.empty() && history::getMonotonicTime() - startTime > MAX_LIVE_TIMES * source.time + MAX_LIVE_TIME) {
            error = "Samples are missing again and again";
        }
        if (!error.empty()) {
            fail(request.run, error);
            return;
        }
    } while (!getLiveInput(*live, liveVoltage.get(), source.time, *input));
    measureAndAnalyze(request, input);
}

////////////////////////////////////////////////////////////////////////////////

bool start() {
    Request request;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        VoltageType voltageType = g_source.type == SOURCE_FILE ? VOLTAGE_COLUMN : VOLTAGE_FIELD;
        if (g_source.type == SOURCE_NONE || (g_voltage.type != VOLTAGE_NONE && g_voltage.type != voltageType)) {
            return false;
        }
        request = { ++g_run, g_source, g_voltage, g_options };
        g_state = STATE_RUNNING;
        g_error.clear();
        g_result.reset();
    }
    if (request.source.type == SOURCE_HISTORY) {
        readHistory(request);
    } else {
        getThread().add("start", [request] {
            if (isRunning(request.run)) {
                (request.source.type == SOURCE_LIVE ? collectLive : readRecordingOrFile)(request);
            }
        });
    }
    return true;
}

LimitCheck checkLimits(const Result &result, LimitClass limitClass) {
    if (result.unit != UNIT_AMPER) {
        LimitCheck check;
        check.reason = "The limits are of a current in A";
        return check;
    }
    LimitOptions options;
    options.limitClass = limitClass;
    options.power = result.spectrum.power.active;
    options.powerFactor = result.spectrum.power.powerFactor;
    return checkLimits(result.spectrum, options);
}

} // namespace remote
} // namespace analysis
} // namespace eez
