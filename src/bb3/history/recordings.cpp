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

// The recordings of the field history (history.h): the one that runs, the ones made of a part of the
// history, and their files. The samples come from recording_sampler.h, the rows of the DLOG file that is
// made along from row_maker.h.

#include <eez/conf-internal.h>

#include <algorithm>
#include <atomic>
#include <deque>
#include <filesystem>
#include <system_error>

#include <eez/core/util.h>

#include <bb3/debug_log.h>
#include <bb3/dlog/recording_file.h>
#include <bb3/event_queue.h>
#include <bb3/dlog/dlog_edits.h>
#include <bb3/history/detail_file.h>
#include <bb3/history/dlog_view.h>
#include <bb3/history/history_internal.h>
#include <bb3/history/recording_sampler.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/storage/storage.h>

namespace eez {
namespace history {

namespace fs = std::filesystem;

// of the readings kept for the time before the trigger, bytes
static const double MAX_KEPT_SIZE = 256 * 1024 * 1024;

// The first sync pulse of a stream gives the time of its readings, it is asked for again after this
// time.
static const double SYNC_REQUEST_PERIOD = 0.25;
// The first products after the first sync pulse can be missing: the times of the two fields were not
// the same before it.
static const double PRODUCT_START_TIME = 0.1;

static const auto STOP_TIMEOUT = std::chrono::seconds(10);

// The samples of a recording with a DLOG file are kept this long, then it is only in the file.
static const double KEEP_WITH_FILE_TIME = 7 * SECONDS_PER_DAY;

////////////////////////////////////////////////////////////////////////////////
// The recording that waits for the trigger or runs

namespace {

// a field that is recorded, more columns can have it (the bits)
struct RecordedField {
    int64_t sourceId;
    FieldInfo info;
    // where its samples are written: the index in ActiveRecording::writers, and of the field in it
    int writer;
    int writerField;
};

// a column of the DLOG file: the index in ActiveRecording::fields, and the bit or -1
struct FileColumn {
    int field;
    int bit;
};

struct ActiveRecording {
    Recording recording;
    std::vector<RecordedField> fields;
    // a writer for each source
    std::vector<int64_t> writerSources;
    std::vector<std::unique_ptr<DetailWriter>> writers;
    std::unique_ptr<RecordingSampler> sampler;
    // UTC of all of the recording, also if the clock is changed meanwhile
    double utcOffset = 0;
    double syncRequestTime = -INFINITY;
    // INITiate:DLOG
    double initTime = 0;
    bool isImmediate = false;

    // the DLOG file, if it has one (Recording::filePath)
    std::vector<FileColumn> fileColumns;
    // the bookmarks after the last row
    std::deque<Event> bookmarks;
    bool isMissingReported = false;
};

} // namespace

static std::unique_ptr<ActiveRecording> g_active;

// for the other threads
enum ActiveState { ACTIVE_NONE, ACTIVE_ARMED, ACTIVE_RUNNING };
static std::atomic<ActiveState> g_activeState{ACTIVE_NONE};
static std::mutex g_finishedMutex;
static std::condition_variable g_finished;
static int64_t g_activeId;
static std::atomic<int64_t> g_latestId;

static void setActive(int64_t id, ActiveState state) {
    if (state == ACTIVE_RUNNING) {
        g_latestId = id;
    }
    g_activeState = state;
    std::lock_guard<std::mutex> lock(g_finishedMutex);
    g_activeId = id;
    g_finished.notify_all();
}

static std::string getRecordingFolder(const std::string &sourceKey, int64_t id) {
    return "samples/" + sourceKey + "/recordings/" + std::to_string(id);
}

static std::unique_ptr<DetailWriter> makeWriter(int64_t recordingId, const Source &source, const std::vector<FieldInfo> &fields) {
    DetailFile file;
    file.sourceId = source.id;
    file.recordingId = recordingId;
    return std::make_unique<DetailWriter>(g_folder, getRecordingFolder(source.key, recordingId), file, source.info, fields);
}

static bool addRecordingToDatabase(Recording &recording) {
    if (g_database.begin() && (recording.filePath.empty() || g_database.clearRecordingFile(recording.filePath)) &&
        g_database.addRecording(recording) && g_database.commit()) {
        return true;
    }
    g_database.rollback();
    return false;
}

// Its files.
static bool removeSamples(int64_t id) {
    std::vector<DetailFile> files;
    bool ok = g_database.getRecordingFiles(id, files);
    for (const auto &file : files) {
        std::string path = g_folder + "/" + file.path;
        removeFile(path);
        std::error_code ec;
        // (only if it is empty)
        fs::remove(fs::u8path(path).parent_path(), ec);
        ok = g_database.deleteFile(file.path) && ok;
    }
    return ok;
}

bool removeRecording(int64_t id) {
    if (g_latestId == id) {
        g_latestId = 0;
    }
    // the files first: a recording without files is deleted at the next start
    bool ok = removeSamples(id);
    return g_database.deleteRecording(id) && ok;
}

static Result findRecordingById(int64_t id, Recording &recording) {
    std::vector<Recording> recordings;
    if (id <= 0) {
        return RESULT_NOT_FOUND;
    }
    if (!g_database.getRecordings(recordings, id)) {
        return RESULT_FILE_ERROR;
    }
    if (recordings.empty()) {
        return RESULT_NOT_FOUND;
    }
    recording = std::move(recordings[0]);
    return RESULT_OK;
}

static bool isDiskFull() {
    uint64_t size;
    uint64_t free;
    return getDiskSpace(size, free) && free < MIN_FREE_SPACE;
}

// The recorders with the readings of the field: its own one, or the ones of the fields of a product.
static std::vector<int> getStreamFields(const SourceRecording &source, int index) {
    const FieldRecording &field = source.fields[index];
    if (field.recorder) {
        return { index };
    }
    return { field.productFields[0], field.productFields[1] };
}

std::vector<double> getRecordingPeriods(const SourceRecording &source) {
    std::vector<double> periods(source.fields.size());
    if (g_active) {
        for (const auto &field : g_active->fields) {
            int index = field.sourceId == source.source.id ? findField(source, field.info) : -1;
            if (index != -1) {
                for (int streamField : getStreamFields(source, index)) {
                    periods[streamField] = g_active->recording.period;
                }
            }
        }
    }
    return periods;
}

static void updateAllFollowers() {
    for (auto &source : g_sources) {
        if (source) {
            updateFollowers(*source);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Its DLOG file

// The columns are added with addColumn.
static std::unique_ptr<dlog_file::Parameters> makeParameters(const std::string &comment, double from, double period) {
    auto parameters = std::make_unique<dlog_file::Parameters>();
    memset((void *)parameters.get(), 0, sizeof(*parameters));
    stringCopy(parameters->comment, sizeof(parameters->comment), dlog_file::cutText(comment, dlog_file::MAX_COMMENT_LENGTH).c_str());
    parameters->startTime = (uint32_t)floor(from);
    parameters->period = (float)period;
    parameters->xAxis.unit = UNIT_SECOND;
    parameters->xAxis.step = parameters->period;
    parameters->xAxis.rowType = dlog_file::ROW_TYPE_INTERVAL;
    parameters->yAxis.unit = UNIT_UNKNOWN;
    parameters->yAxis.dataType = dlog_file::DATA_TYPE_FLOAT;
    parameters->yAxis.transformScale = 1;
    return parameters;
}

// from and to: from the trigger
static void setTimeRange(dlog_file::Parameters &parameters, double from, double to) {
    parameters.xAxis.range = { (float)from, (float)to };
    parameters.duration = (float)(to - from);
}

static void addColumn(dlog_file::Parameters &parameters, const Source &source, const FieldInfo &info, int bit) {
    DlogExport::ExportField field;
    field.info = info;
    field.bit = bit;
    setExportField(field, source);
    dlog_file::YAxis &yAxis = parameters.yAxes[parameters.numYAxes++];
    DlogExport::setYAxis(yAxis, field, field.getFirstBit());
    if (!(yAxis.range.min < yAxis.range.max)) {
        yAxis.range = { 0, 1 };
    }
}

// The columns and the time of the file, from 0 at the trigger.
static std::unique_ptr<dlog_file::Parameters> getFileParameters(const ActiveRecording &active) {
    const Recording &recording = active.recording;
    auto parameters = makeParameters(recording.comment.empty() ? recording.name : recording.comment, recording.from, recording.period);
    if (active.sampler->isStarted()) {
        const RecordingSampler &sampler = *active.sampler;
        setTimeRange(*parameters, sampler.getStart() - sampler.getTriggerTime(), sampler.getEnd() - sampler.getTriggerTime());
    }
    for (const auto &column : active.fileColumns) {
        const RecordedField &recorded = active.fields[column.field];
        const SourceRecording *source = findRecording(recorded.sourceId);
        addColumn(*parameters, source ? source->source : Source(), recorded.info, column.bit);
    }
    return parameters;
}

// How the recording is shown, as the database has it. False: it is not known.
static bool readRecordingView(int64_t id, history_view::SavedView &view) {
    std::string text;
    return g_database.getRecordingView(id, text) && history_view::readSavedView(text, view);
}

// The file is finished: how the recording is shown is then also in it. The columns are the ones of the file.
static void writeViewToFile(const Recording &recording, const dlog_file::Parameters &parameters) {
    history_view::SavedView view;
    if (!recording.filePath.empty() && readRecordingView(recording.id, view)) {
        dlog_file::updateEdits(recording.filePath, 0, [&](dlog_file::Edits &edits) {
            history_view::writeDlogView(view, parameters, history_view::getFileColumns(parameters.numYAxes), labels_and_colors::getPaletteColorText, edits);
        });
    }
}

// It couldn't be written: the recording goes on without it. What is in it can be read.
static void onFileError() {
    if (recording_file::isOpen()) {
        double period = g_active->sampler->getRowMaker().getPeriod();
        recording_file::close(recording_file::getNumRows() * period, period);
    }
    g_active->recording.filePath.clear();
    g_active->bookmarks.clear();
}

static void onRow(const float *values) {
    if (!recording_file::isOpen()) {
        return;
    }
    float columns[MAX_NUM_OF_Y_AXES];
    for (size_t i = 0; i < g_active->fileColumns.size(); i++) {
        const FileColumn &column = g_active->fileColumns[i];
        columns[i] = values[column.field];
        if (isnan(columns[i])) {
            if (!g_active->isMissingReported) {
                g_active->isMissingReported = true;
                event_queue::pushEvent(event_queue::EVENT_WARNING_DLOG_SAMPLES_LOST);
            }
        } else if (column.bit != -1) {
            columns[i] = (float)(((int)columns[i] >> column.bit) & 1);
        }
    }
    if (!recording_file::writeRow(columns)) {
        onFileError();
    }
}

void addRecordingBookmark(const Event &event) {
    if (g_active && recording_file::isOpen() && g_active->sampler->isStarted()) {
        g_active->bookmarks.push_back(event);
    }
}

// The recording started: the bookmarks before it was known, of the time before the trigger.
static void readBookmarks() {
    // the ones that are not in the database yet
    writeEvents();
    std::vector<Event> bookmarks;
    // (one that starts immediately starts a little later, when the fields are ready)
    double from = g_active->recording.from;
    if (g_active->isImmediate) {
        from = std::min(from, g_active->initTime + g_active->utcOffset);
    }
    getBookmarks(from, INFINITY, bookmarks);
    g_active->bookmarks.assign(bookmarks.begin(), bookmarks.end());
}

// The bookmarks of the rows that are written, at the end all of them.
static void writeBookmarks(bool isEnd) {
    auto &bookmarks = g_active->bookmarks;
    uint32_t numRows = recording_file::getNumRows();
    double period = g_active->sampler->getRowMaker().getPeriod();
    while (!bookmarks.empty()) {
        const Event &event = bookmarks.front();
        double row = std::max(floor((event.time - g_active->recording.from) / period), 0.0);
        if (row >= numRows) {
            if (!isEnd) {
                break;
            }
            row = event.time <= g_active->recording.to ? numRows - 1.0 : -1;
        }
        if (row >= 0) {
            recording_file::logBookmark((uint32_t)row, event.text);
        }
        bookmarks.pop_front();
    }
}

static void closeFile() {
    if (recording_file::isOpen()) {
        // the last ones are not in the database yet
        writeEvents();
        writeBookmarks(true);
        double period = g_active->sampler->getRowMaker().getPeriod();
        if (recording_file::close(recording_file::getNumRows() * period, period)) {
            writeViewToFile(g_active->recording, *getFileParameters(*g_active));
        } else {
            onFileError();
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

// The samples of the recording.
static void onSamples(int fieldIndex, Block &&samples) {
    const RecordedField &field = g_active->fields[fieldIndex];
    samples.utcOffset = g_active->utcOffset;
    if (!g_active->writers[field.writer]->add(field.writerField, samples)) {
        onWriteResult(false, "write error");
    }
}

static Result startInThread(const RecordingParameters &parameters, int64_t &id) {
    if (g_active) {
        return RESULT_BUSY;
    }
    if (isDiskFull()) {
        return RESULT_DISK_FULL;
    }

    auto active = std::make_unique<ActiveRecording>();
    Recording &recording = active->recording;
    recording.name = parameters.name;
    recording.comment = parameters.comment;
    recording.period = parameters.period;
    recording.filePath = parameters.filePath;
    recording.state = parameters.isImmediate ? RECORDING_RUNNING : RECORDING_ARMED;

    RecordingSampler::Parameters samplerParameters;
    samplerParameters.period = parameters.period;
    samplerParameters.before = parameters.isImmediate ? 0 : parameters.before;
    samplerParameters.duration = parameters.duration;
    samplerParameters.isImmediate = parameters.isImmediate;
    samplerParameters.hasRows = !parameters.filePath.empty();

    std::vector<std::vector<FieldInfo>> writerFields;
    double keptSize = 0;
    for (const auto &parameter : parameters.columns) {
        const auto &source = g_sources[1 + parameter.slotIndex];
        auto isParameter = [&](const FieldRecording &field) { return field.fieldIndex == parameter.fieldIndex; };
        if (!source || std::none_of(source->fields.begin(), source->fields.end(), isParameter)) {
            return RESULT_NOT_FOUND;
        }
        auto recorded = std::find_if(source->fields.begin(), source->fields.end(), isParameter);
        RecordingColumn column;
        column.fieldId = recorded->field.id;
        column.bit = parameter.bit;
        recording.columns.push_back(column);

        int64_t sourceId = source->source.id;
        const FieldInfo &info = recorded->field.info;
        auto found = std::find_if(active->fields.begin(), active->fields.end(),
                                  [&](const RecordedField &field) { return field.sourceId == sourceId && field.info.isSame(info); });
        active->fileColumns.push_back({ (int)(found - active->fields.begin()), parameter.bit });
        if (found != active->fields.end()) {
            continue;
        }
        size_t writer = std::find(active->writerSources.begin(), active->writerSources.end(), sourceId) - active->writerSources.begin();
        if (writer == active->writerSources.size()) {
            active->writerSources.push_back(sourceId);
            writerFields.emplace_back();
        }
        active->fields.push_back({ sourceId, info, (int)writer, (int)writerFields[writer].size() });
        writerFields[writer].push_back(info);
        samplerParameters.bits.push_back(info.bits > 0);

        double period = INFINITY;
        for (int streamField : getStreamFields(*source, (int)(recorded - source->fields.begin()))) {
            const FieldRecording &field = source->fields[streamField];
            period = std::min(period, (double)source->streams->getFollowerPeriod(field.fieldIndex, std::min((float)parameters.period, field.period)));
        }
        keptSize += (samplerParameters.before + 2 * RecordingSampler::MAX_LATE) / period * sizeof(float);
    }
    if (keptSize > MAX_KEPT_SIZE) {
        return RESULT_TOO_BIG;
    }

    active->isImmediate = parameters.isImmediate;
    active->initTime = getMonotonicTime();
    active->sampler = std::make_unique<RecordingSampler>(samplerParameters, active->initTime);
    active->sampler->onSamples = onSamples;
    active->sampler->onRow = onRow;

    if (parameters.isImmediate && !recording.filePath.empty()) {
        // now, so that an error is known at once; its columns and times again when it starts
        if (!recording_file::createEmpty(recording.filePath, *getFileParameters(*active))) {
            return RESULT_FILE_ERROR;
        }
    }
    if (!addRecordingToDatabase(recording)) {
        return RESULT_FILE_ERROR;
    }
    for (size_t i = 0; i < active->writerSources.size(); i++) {
        active->writers.push_back(makeWriter(recording.id, findRecording(active->writerSources[i])->source, writerFields[i]));
    }

    g_active = std::move(active);
    setActive(recording.id, parameters.isImmediate ? ACTIVE_RUNNING : ACTIVE_ARMED);
    id = recording.id;
    updateAllFollowers();
    return RESULT_OK;
}

void addRecordingReadings(const SourceRecording &source, const std::vector<std::vector<Block>> &readings) {
    if (!g_active) {
        return;
    }
    for (size_t i = 0; i < g_active->fields.size(); i++) {
        const RecordedField &field = g_active->fields[i];
        int index = field.sourceId == source.source.id ? findField(source, field.info) : -1;
        if (index != -1) {
            for (const auto &block : readings[index]) {
                g_active->sampler->addReadings((int)i, block);
            }
        }
    }
}

// Tells the sampler the fields that are ready, and asks for the sync pulse they wait for.
static void updateReady(double now) {
    bool slots[NUM_SLOTS] = {};
    bool isAnyRunning = false;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        slots[slotIndex] = g_sources[1 + slotIndex] && g_sources[1 + slotIndex]->running;
        isAnyRunning = isAnyRunning || slots[slotIndex];
    }

    bool isSyncMissing = false;
    for (size_t i = 0; i < g_active->fields.size(); i++) {
        const RecordedField &field = g_active->fields[i];
        const SourceRecording *source = findRecording(field.sourceId);
        int index = source ? findField(*source, field.info) : -1;
        if (index == -1 || g_active->sampler->isReady((int)i)) {
            continue;
        }
        bool isReady = true;
        double readyTime = -INFINITY;
        for (int streamField : getStreamFields(*source, index)) {
            const FieldRecording &stream = source->fields[streamField];
            double period = source->streams->getPresentFollowerPeriod(stream.fieldIndex, (float)g_active->recording.period);
            double time;
            if (stream.recorder->getReadyTime(period, isAnyRunning, time)) {
                readyTime = std::max(readyTime, time);
            } else {
                isReady = false;
                isSyncMissing = isSyncMissing || stream.recorder->getReadyTime(period, false, time);
            }
        }
        if (isReady) {
            g_active->sampler->setReady((int)i, readyTime + (source->fields[index].multiplier ? PRODUCT_START_TIME : 0));
        }
    }
    if (isSyncMissing && now - g_active->syncRequestTime >= SYNC_REQUEST_PERIOD) {
        g_active->syncRequestTime = now;
        modules::requestSync(slots);
    }
}

static void storeRecording(bool close) {
    bool ok = true;
    for (auto &writer : g_active->writers) {
        ok = storeFile(*writer, true) && ok;
        if (close || !ok || writer->getFile().size > MAX_DETAIL_FILE_SIZE || getMonotonicTime() - writer->getOpenTime() > MAX_DETAIL_FILE_TIME) {
            writer->close();
        }
    }
    ok = g_database.setRecording(g_active->recording) && ok;
    onWriteResult(ok, "write error");
}

static void addRecordingEvent(const char *type, double time) {
    const Recording &recording = g_active->recording;
    queueEvent(time, type, -1, -1, recording.name, "", (double)recording.id);
}

static void closeRecording() {
    Recording &recording = g_active->recording;
    bool hasFiles = false;
    if (g_active->sampler->isStarted()) {
        recording.state = RECORDING_DONE;
        recording.to = std::max(recording.from, std::min(g_active->sampler->getEnd(), getMonotonicTime()) + g_active->utcOffset);
        closeFile();
        storeRecording(true);
        for (const auto &writer : g_active->writers) {
            hasFiles = hasFiles || !writer->getFile().path.empty();
        }
        addRecordingEvent(EVENT_RECORDING_STOPPED, recording.to);
    }
    if (!hasFiles) {
        removeRecording(recording.id);
    }
    g_active.reset();
    updateAllFollowers();
    setActive(0, ACTIVE_NONE);
}

// Starts it if it can, and takes the readings until now.
static void processRecording(double now) {
    Recording &recording = g_active->recording;
    RecordingSampler &sampler = *g_active->sampler;
    bool wasStarted = sampler.isStarted();
    // (the first rows need the file)
    sampler.start(now);
    if (sampler.isStarted() && !wasStarted) {
        recording.state = RECORDING_RUNNING;
        recording.from = recording.to = sampler.getStart() + g_active->utcOffset;
        recording.triggerTime = sampler.getTriggerTime() + g_active->utcOffset;
        if (!recording.filePath.empty()) {
            if (recording_file::create(recording.filePath, *getFileParameters(*g_active))) {
                readBookmarks();
            } else {
                onFileError();
            }
        }
        if (!g_database.setRecording(recording)) {
            onWriteResult(false, "database write error");
        }
        addRecordingEvent(EVENT_RECORDING_STARTED, recording.from);
        setActive(recording.id, ACTIVE_RUNNING);
    }
    sampler.process(now);
    if (recording_file::isOpen() && sampler.isStarted()) {
        writeBookmarks(false);
        if (!recording_file::write()) {
            onFileError();
        }
    }
}

void updateRecording() {
    if (!g_active) {
        return;
    }
    double now = getMonotonicTime();
    if (!g_active->sampler->isStarted()) {
        // (it has all of its samples, so it is needed before the first one)
        g_active->utcOffset = g_utcOffset;
        updateReady(now);
    }
    processRecording(now);
    if (g_active->sampler->isFinished()) {
        closeRecording();
    }
}

void writeRecording() {
    if (!g_active) {
        return;
    }
    if (g_active->sampler->isStarted()) {
        g_active->recording.to = getMonotonicTime() + g_active->utcOffset;
        storeRecording(false);
    }
    if (isDiskFull()) {
        reportError("the disk is full, the recording was ended");
        g_active->sampler->stop(getMonotonicTime());
    }
}

void finishRecording() {
    if (g_active) {
        g_active->sampler->stop(getMonotonicTime());
        // no more readings come
        processRecording(INFINITY);
        closeRecording();
    }
}

void flushRecording(int64_t sourceId) {
    for (size_t i = 0; g_active && i < g_active->writers.size(); i++) {
        if (g_active->writerSources[i] == sourceId && !storeFile(*g_active->writers[i], false)) {
            onWriteResult(false, "write error");
        }
    }
}

void makeRecordingReadable(int64_t sourceId, const FieldInfo &info, std::vector<UnwrittenRun> &unwritten) {
    for (size_t i = 0; g_active && i < g_active->writers.size(); i++) {
        if (g_active->writerSources[i] == sourceId) {
            auto samples = makeReadable(*g_active->writers[i], info);
            if (samples) {
                unwritten.push_back({ g_active->recording.id, samples });
            }
        }
    }
}

void addRecordingTimeRange(int64_t sourceId, std::vector<TimeRange> &ranges) {
    for (size_t i = 0; g_active && i < g_active->writers.size(); i++) {
        TimeRange range;
        if (g_active->writerSources[i] == sourceId && g_active->writers[i]->getTimeRange(range.from, range.to)) {
            ranges.push_back(range);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// A recording made of a part of the history

namespace {

struct SavedField {
    Source source;
    FieldInfo info;
    // Its own files: a field is written after the other, and the samples of a field must be in
    // the order of their time.
    std::unique_ptr<DetailWriter> writer;
};

// a step: samples of the detail, or (the path is empty) the whole seconds of the summary
struct SaveStep {
    size_t field;
    DetailPart part;
};

struct SaveJob {
    Recording recording;
    std::vector<SavedField> fields;
    // the next one to find the steps of
    size_t nextField = 0;
    std::deque<SaveStep> steps;
};

} // namespace

static std::unique_ptr<SaveJob> g_save;

bool isSaving() {
    return g_save != nullptr;
}

static Result saveInThread(const SaveParameters &parameters, int64_t &id) {
    if (g_save) {
        return RESULT_BUSY;
    }
    if (isDiskFull()) {
        return RESULT_DISK_FULL;
    }

    auto save = std::make_unique<SaveJob>();
    Recording &recording = save->recording;
    recording.name = parameters.name;
    recording.state = RECORDING_SAVING;
    recording.from = parameters.from;
    recording.to = std::min(parameters.to, getMonotonicTime() + g_utcOffset);
    recording.triggerTime = recording.from;
    if (recording.to <= recording.from) {
        return RESULT_NOT_FOUND;
    }

    bool hasSamples = false;
    for (const auto &[sourceKey, fieldName] : parameters.fields) {
        SavedField field;
        Result result = findField(sourceKey, fieldName, field.source, field.info);
        if (result != RESULT_OK) {
            return result;
        }
        if (std::any_of(save->fields.begin(), save->fields.end(), [&](const SavedField &other) {
                return other.source.id == field.source.id && other.info.isSame(field.info);
            })) {
            continue;
        }
        std::vector<DataPoint> data;
        // (one point does not always cover all of the time)
        result = getData(sourceKey, fieldName, recording.from, recording.to, 2, data);
        if (result != RESULT_OK) {
            return result;
        }
        hasSamples = hasSamples || !data.empty();

        Field stored;
        stored.sourceId = field.source.id;
        stored.info = field.info;
        if (!g_database.addField(stored)) {
            return RESULT_FILE_ERROR;
        }
        RecordingColumn column;
        column.fieldId = stored.id;
        recording.columns.push_back(column);
        save->fields.push_back(std::move(field));
    }
    if (!hasSamples) {
        return RESULT_NOT_FOUND;
    }

    if (!addRecordingToDatabase(recording)) {
        return RESULT_FILE_ERROR;
    }
    for (auto &field : save->fields) {
        // what is recorded until now
        flushDetail(field.source);
        field.writer = makeWriter(recording.id, field.source, { field.info });
    }
    id = recording.id;
    g_save = std::move(save);
    return RESULT_OK;
}

// The parts with samples of the detail, and the seconds between them.
static bool findSaveSteps(size_t fieldIndex) {
    const SavedField &field = g_save->fields[fieldIndex];
    const Recording &recording = g_save->recording;
    std::vector<DetailPart> parts;
    if (!getDetailParts(field.source, field.info, recording.from, recording.to, parts)) {
        return false;
    }

    double end = recording.from;
    auto addSeconds = [&](double to) {
        // of a day at once
        double last = floor(to);
        for (double from = ceil(end); from < last; from += SECONDS_PER_DAY) {
            g_save->steps.push_back({ fieldIndex, { "", from, std::min(from + SECONDS_PER_DAY, last) } });
        }
    };
    for (const auto &part : parts) {
        // (a file of the rule can have a break in it, or no samples of the field)
        double partFrom = part.from;
        DetailReader reader;
        reader.onChunk = [&](const DetailChunk &chunk) {
            if (chunk.time - end >= 1) {
                if (partFrom < chunk.time) {
                    g_save->steps.push_back({ fieldIndex, { part.path, partFrom, chunk.time - chunk.realPeriod / 2 } });
                }
                partFrom = chunk.time - chunk.realPeriod / 2;
                addSeconds(chunk.time);
            }
            end = std::max(end, chunk.time + chunk.count * chunk.realPeriod);
        };
        readDetailFile(part.path, field.info, part.from, part.to, reader);
        g_save->steps.push_back({ fieldIndex, { part.path, partFrom, part.to } });
    }
    addSeconds(recording.to);
    return true;
}

static bool runSaveStep(const SaveStep &step) {
    SavedField &field = g_save->fields[step.field];
    double &period = g_save->recording.period;
    bool ok = true;
    auto copy = [&](double time, double samplePeriod, double realPeriod, const std::vector<float> &samples, bool continues) {
        ok = ok && field.writer->copy(0, time, samplePeriod, realPeriod, samples, continues);
        period = period == 0 ? samplePeriod : std::min(period, samplePeriod);
    };

    if (!step.part.path.empty()) {
        DetailReader reader;
        reader.onChunk = [&](const DetailChunk &chunk) {
            std::vector<float> samples(chunk.count);
            if (chunk.read(0, chunk.count, samples.data())) {
                copy(chunk.time, chunk.period, chunk.realPeriod, samples, chunk.continues);
            }
        };
        readDetailFile(step.part.path, field.info, step.part.from, step.part.to, reader);
    } else {
        std::vector<DataPoint> data;
        readSummary(field.source, field.info, (int64_t)step.part.from, (int64_t)step.part.to,
                    (uint32_t)(step.part.to - step.part.from) + 1, data);
        std::vector<float> samples;
        for (size_t i = 0; i < data.size(); i++) {
            const Record &record = data[i].record;
            samples.push_back(field.info.bits > 0 ? (float)((int)record.min | (int)record.max << 8) : record.avg);
            if (i + 1 == data.size() || data[i + 1].time != data[i].time + 1) {
                copy(data[i].time + 1 - (double)samples.size(), 1, 1, samples, false);
                samples.clear();
            }
        }
    }

    if (field.writer->getFile().size > MAX_DETAIL_FILE_SIZE || (field.writer->isOpen() && isDiskFull())) {
        ok = ok && storeFile(*field.writer, true) && !isDiskFull();
        field.writer->close();
    }
    return storeFile(*field.writer, false) && ok;
}

void updateSaving() {
    if (!g_save) {
        return;
    }
    bool ok;
    if (g_save->nextField < g_save->fields.size()) {
        ok = findSaveSteps(g_save->nextField++);
    } else if (!g_save->steps.empty()) {
        SaveStep step = std::move(g_save->steps.front());
        g_save->steps.pop_front();
        ok = runSaveStep(step);
    } else {
        ok = true;
        bool hasFiles = false;
        for (auto &field : g_save->fields) {
            ok = storeFile(*field.writer, true) && ok;
            field.writer->close();
            hasFiles = hasFiles || !field.writer->getFile().path.empty();
        }
        g_save->recording.state = RECORDING_DONE;
        if (ok && hasFiles && g_database.setRecording(g_save->recording)) {
            g_save.reset();
            return;
        }
        ok = false;
    }
    if (!ok) {
        reportError("the recording can't be saved");
        int64_t id = g_save->recording.id;
        g_save.reset();
        removeRecording(id);
    }
}

////////////////////////////////////////////////////////////////////////////////
// How a recording is shown

// The columns and the axis of the recording, as its DLOG file would have them.
static std::shared_ptr<dlog_file::Parameters> makeRecordingParameters(const Recording &recording) {
    std::shared_ptr<dlog_file::Parameters> parameters = makeParameters(recording.comment, recording.from, recording.period);
    setTimeRange(*parameters, recording.from - recording.triggerTime, recording.to - recording.triggerTime);
    for (const auto &column : recording.columns) {
        Source source;
        if (parameters->numYAxes == MAX_NUM_OF_Y_AXES) {
            break;
        }
        if (findSource(column.sourceKey, source) != RESULT_OK) {
            source = Source();
            source.info = column.source;
        }
        addColumn(*parameters, source, column.info, column.bit);
    }
    return parameters;
}

// of its DLOG file, without one from the database
static void getRecordingEdits(const Recording &recording, dlog_file::Edits &edits) {
    storage::File file;
    if ((recording.state == RECORDING_DONE || recording.state == RECORDING_INTERRUPTED) && !recording.filePath.empty() &&
        file.open(recording.filePath.c_str())) {
        dlog_file::readEdits(file, edits);
    }
    history_view::SavedView view;
    if (!edits.hasView && readRecordingView(recording.id, view)) {
        auto parameters = makeRecordingParameters(recording);
        history_view::writeDlogView(view, *parameters, history_view::getFileColumns(parameters->numYAxes), labels_and_colors::getPaletteColorText, edits);
    }
}

void copyRecordingEdits(int64_t id, const DlogExport &exported) {
    Recording recording;
    dlog_file::Edits edits;
    if (findRecordingById(id, recording) != RESULT_OK) {
        return;
    }
    getRecordingEdits(recording, edits);
    history_view::SavedView view;
    bool hasView = history_view::readDlogView(edits, *makeRecordingParameters(recording), labels_and_colors::getPaletteColorText, view);
    if (!hasView && !edits.hasComment && !edits.hasBookmarks) {
        return;
    }
    // all the bits of a field are one column of the recording
    std::vector<history_view::FileColumns> columns;
    int first = 0;
    for (const auto &column : recording.columns) {
        int count = column.bit == -1 && column.info.bits > 0 ? column.info.bits : 1;
        columns.push_back({ first, count });
        first += count;
    }
    dlog_file::updateEdits(exported.getFilePath(), 0, [&](dlog_file::Edits &newEdits) {
        newEdits.hasComment = edits.hasComment;
        newEdits.comment = edits.comment;
        newEdits.hasBookmarks = edits.hasBookmarks;
        for (const auto &bookmark : edits.bookmarks) {
            newEdits.bookmarks.push_back({ (uint32_t)(bookmark.row * recording.period / exported.getPeriod()), bookmark.text });
        }
        if (hasView) {
            history_view::writeDlogView(view, exported.getParameters(), columns, labels_and_colors::getPaletteColorText, newEdits);
        }
    });
}

////////////////////////////////////////////////////////////////////////////////
// After the start of BB3+

// The DLOG file of a recording that was not finished: its fields that are known only at the end.
static bool repairFile(const Recording &recording) {
    std::vector<Event> events;
    std::vector<recording_file::TimedBookmark> bookmarks;
    getBookmarks(recording.from, INFINITY, events);
    for (const auto &event : events) {
        bookmarks.push_back({ event.time - recording.from, event.text });
    }
    return recording_file::repair(recording.filePath, bookmarks);
}

bool checkRecordings(std::map<int64_t, Recording> &found) {
    bool ok = true;
    for (auto &[id, recording] : found) {
        std::vector<DetailFile> files;
        ok = ok && g_database.getRecordingFiles(id, files);
        recording.period = INFINITY;
        DetailReader reader;
        reader.onChunk = [&recording = recording](const DetailChunk &chunk) { recording.period = std::min(recording.period, chunk.period); };
        std::vector<FieldInfo> fields;
        for (const auto &file : files) {
            uint64_t size;
            fields.clear();
            checkChunkFile(g_folder + "/" + file.path, FILE_DETAIL, size, &fields);
            for (const auto &info : fields) {
                readDetailFile(g_folder + "/" + file.path, info, -INFINITY, INFINITY, reader);
            }
            recording.from = recording.from == 0 ? file.from : std::min(recording.from, file.from);
            recording.to = std::max(recording.to, file.to);
        }
        recording.id = id;
        recording.state = RECORDING_DONE;
        recording.triggerTime = recording.from;
        ok = ok && g_database.addRecording(recording);
    }

    std::vector<Recording> recordings;
    ok = ok && g_database.getRecordings(recordings);
    for (auto &recording : recordings) {
        std::vector<DetailFile> files;
        ok = ok && g_database.getRecordingFiles(recording.id, files);
        if ((files.empty() && recording.filePath.empty()) || recording.from == 0 || recording.state == RECORDING_SAVING) {
            ok = ok && removeRecording(recording.id);
        } else if (recording.state == RECORDING_RUNNING) {
            recording.state = RECORDING_INTERRUPTED;
            recording.to = recording.from;
            for (const auto &file : files) {
                recording.to = std::max(recording.to, file.to);
            }
            if (!recording.filePath.empty()) {
                if (repairFile(recording)) {
                    writeViewToFile(recording, *makeRecordingParameters(recording));
                } else {
                    recording.filePath.clear();
                }
            }
            ok = ok && g_database.setRecording(recording);
        }
    }
    return ok;
}

// The entries are of the samples and the files that are there: a DLOG file can be deleted, and the samples of
// a recording that has one are not kept for ever.
void checkRecordingFiles() {
    std::vector<Recording> recordings;
    if (!storage::exists("/", nullptr) || !g_database.getRecordings(recordings)) {
        return;
    }
    double now = getMonotonicTime() + g_utcOffset;
    for (auto &recording : recordings) {
        if (recording.state != RECORDING_DONE && recording.state != RECORDING_INTERRUPTED) {
            continue;
        }
        if (!recording.filePath.empty() && !storage::exists(recording.filePath.c_str(), nullptr)) {
            recording.filePath.clear();
            g_database.setRecording(recording);
        }
        if (recording.size == 0 && recording.filePath.empty()) {
            removeRecording(recording.id);
        } else if (recording.size > 0 && !recording.filePath.empty() && recording.to < now - KEEP_WITH_FILE_TIME) {
            removeSamples(recording.id);
        }
    }
}

void onFileMoved(const char *from, const char *to) {
    std::string fromPath = from;
    std::string toPath = to;
    post("", [fromPath, toPath] {
        // (what it replaced)
        g_database.clearRecordingFile(toPath);
        g_database.moveRecordingFiles(fromPath, toPath);
    });
}

void onFileDeleted() {
    post("recording files", checkRecordingFiles);
}

////////////////////////////////////////////////////////////////////////////////
// Reading

Result getRecordingExport(int64_t id, Recording &recording, std::vector<Source> &sources) {
    Result result = findRecordingById(id, recording);
    if (result != RESULT_OK) {
        return result;
    }
    if (recording.state != RECORDING_DONE && recording.state != RECORDING_INTERRUPTED) {
        return RESULT_BUSY;
    }
    for (const auto &column : recording.columns) {
        sources.emplace_back();
        result = recording.size > 0 ? findSource(column.sourceKey, sources.back()) : RESULT_NOT_FOUND;
        if (result != RESULT_OK) {
            return result;
        }
    }
    return RESULT_OK;
}

bool getRecordingParts(int64_t id, const Source &source, double from, double to, std::vector<DetailPart> &parts) {
    std::vector<DetailFile> files;
    if (!g_database.getRecordingFiles(id, files)) {
        return false;
    }
    for (const auto &file : files) {
        if (file.sourceId == source.id && file.from < to && file.to > from) {
            parts.push_back({ g_folder + "/" + file.path, from, to });
        }
    }
    std::sort(parts.begin(), parts.end(), [](const DetailPart &a, const DetailPart &b) { return a.path < b.path; });
    return true;
}

// Also the samples that are not in a file yet.
static bool getReadableParts(int64_t id, const Source &source, const FieldInfo &info, double from, double to, std::vector<DetailPart> &parts) {
    std::vector<UnwrittenRun> unwritten;
    if (g_active && g_active->recording.id == id) {
        makeRecordingReadable(source.id, info, unwritten);
    }
    if (!getRecordingParts(id, source, from, to, parts)) {
        return false;
    }
    for (const auto &run : unwritten) {
        parts.push_back({ "", from, to, run.samples });
    }
    return true;
}

Result readRecordingPoints(int64_t id, const Source &source, const FieldInfo &info, double from, double to, uint32_t maxPoints,
                           std::vector<DataPoint> &data) {
    std::vector<DetailPart> parts;
    if (!getReadableParts(id, source, info, from, to, parts)) {
        return RESULT_FILE_ERROR;
    }
    if (to > from) {
        readPartPoints(parts, info, from, to, maxPoints, data);
        std::stable_sort(data.begin(), data.end(), [](const DataPoint &a, const DataPoint &b) { return a.time < b.time; });
    }
    return RESULT_OK;
}

bool readRecordingSamples(int64_t id, const Source &source, const FieldInfo &info, double from, double to, std::vector<Block> &blocks) {
    std::vector<DetailPart> parts;
    if (!getRecordingParts(id, source, from, to, parts)) {
        return false;
    }
    DetailReader reader;
    reader.onChunk = [&](const DetailChunk &chunk) {
        Block block;
        block.time = chunk.time;
        block.period = chunk.period;
        block.realPeriod = chunk.realPeriod;
        block.values.resize(chunk.count);
        if (!chunk.read(0, chunk.count, block.values.data())) {
            return;
        }
        for (float &value : block.values) {
            if (info.bits > 0 && !isnan(value)) {
                // the OR of the readings
                value = (float)((int)value >> 8);
            }
        }
        block.gap = !chunk.continues;
        blocks.push_back(std::move(block));
    };
    for (const auto &part : parts) {
        readDetailFile(part.path, info, part.from, part.to, reader);
    }
    return true;
}

////////////////////////////////////////////////////////////////////////////////

Result startRecording(const RecordingParameters &parameters, int64_t &id) {
    return read<int64_t>([=](int64_t &output) { return startInThread(parameters, output); }, id);
}

void triggerRecording() {
    double time = getMonotonicTime();
    post("", [time] {
        if (g_active) {
            g_active->sampler->trigger(time);
        }
    });
}

static void endInThread() {
    if (g_active) {
        g_active->sampler->stop(getMonotonicTime());
    }
}

void endRecording() {
    post("", endInThread);
}

Result stopRecording() {
    int64_t id = 0;
    Result result = read<int64_t>([](int64_t &output) {
        endInThread();
        output = g_active ? g_active->recording.id : 0;
        return RESULT_OK;
    }, id);
    if (result != RESULT_OK || id == 0) {
        return result;
    }
    std::unique_lock<std::mutex> lock(g_finishedMutex);
    return g_finished.wait_for(lock, STOP_TIMEOUT, [id] { return g_activeId != id; }) ? RESULT_OK : RESULT_OFF;
}

bool isRecordingActive() {
    return g_activeState != ACTIVE_NONE;
}

bool isRecordingArmed() {
    return g_activeState == ACTIVE_ARMED;
}

bool isRecordingRunning() {
    return g_activeState == ACTIVE_RUNNING;
}

Result getRecordings(std::vector<Recording> &recordings) {
    return read<std::vector<Recording>>([](std::vector<Recording> &output) {
        if (g_active && g_active->sampler->isStarted()) {
            // up to now
            g_active->recording.to = getMonotonicTime() + g_active->utcOffset;
            g_database.setRecording(g_active->recording);
        }
        return g_database.getRecordings(output) ? RESULT_OK : RESULT_FILE_ERROR;
    }, recordings);
}

// Its name or its comment.
static Result setRecordingText(int64_t id, std::string Recording::*member, const std::string &text) {
    return change([=] {
        Recording recording;
        Result result = findRecordingById(id, recording);
        if (result != RESULT_OK) {
            return result;
        }
        recording.*member = text;
        for (Recording *current : { g_active ? &g_active->recording : nullptr, g_save ? &g_save->recording : nullptr }) {
            if (current && current->id == id) {
                current->*member = text;
            }
        }
        return g_database.setRecording(recording) ? RESULT_OK : RESULT_FILE_ERROR;
    });
}

Result setRecordingName(int64_t id, const std::string &name) {
    return setRecordingText(id, &Recording::name, name);
}

Result setRecordingComment(int64_t id, const std::string &comment) {
    return setRecordingText(id, &Recording::comment, comment);
}

Result getRecordingView(int64_t id, std::string &view) {
    return read<std::string>([=](std::string &output) {
        return g_database.getRecordingView(id, output) ? RESULT_OK : RESULT_FILE_ERROR;
    }, view);
}

void setRecordingView(int64_t id, const std::string &view) {
    post("recording view " + std::to_string(id), [=] { g_database.setRecordingView(id, view); });
}

Result getRecordingEditFields(int64_t id, std::string &fields) {
    return read<std::string>([=](std::string &output) {
        Recording recording;
        Result result = findRecordingById(id, recording);
        if (result == RESULT_OK) {
            dlog_file::Edits edits;
            getRecordingEdits(recording, edits);
            output = dlog_file::writeEditFields(edits);
        }
        return result;
    }, fields);
}

Result deleteRecording(int64_t id) {
    return change([=] {
        Recording recording;
        Result result = findRecordingById(id, recording);
        if (result != RESULT_OK) {
            return result;
        }
        if (recording.state != RECORDING_DONE && recording.state != RECORDING_INTERRUPTED) {
            return RESULT_BUSY;
        }
        return removeRecording(id) ? RESULT_OK : RESULT_FILE_ERROR;
    });
}

Result getRecording(int64_t id, Recording &recording) {
    return read<Recording>([id](Recording &output) {
        Result result = findRecordingById(id, output);
        if (result == RESULT_OK && g_active && g_active->recording.id == id) {
            output.to = output.from;
            for (const auto &writer : g_active->writers) {
                output.to = std::max(output.to, writer->getEnd());
            }
        }
        return result;
    }, recording);
}

Result getRecordingParameters(int64_t id, std::shared_ptr<const dlog_file::Parameters> &parameters) {
    return read<std::shared_ptr<const dlog_file::Parameters>>([id](auto &output) {
        Recording recording;
        Result result = findRecordingById(id, recording);
        if (result != RESULT_OK) {
            return result;
        }
        output = makeRecordingParameters(recording);
        return RESULT_OK;
    }, parameters);
}

int64_t getLatestRecording() {
    return g_latestId;
}

// The source and the field of the recording that have the key and the name.
static Result findRecordingField(int64_t id, const std::string &sourceKey, const std::string &fieldName, Source &source, FieldInfo &info) {
    Recording recording;
    Result result = findRecordingById(id, recording);
    if (result != RESULT_OK) {
        return result;
    }
    for (const auto &column : recording.columns) {
        if (column.sourceKey == sourceKey && column.info.name == fieldName) {
            info = column.info;
            return findSource(sourceKey, source);
        }
    }
    return RESULT_NOT_FOUND;
}

// Runs the function with them.
template <typename T>
static Result readField(int64_t id, const std::string &sourceKey, const std::string &fieldName, T &output,
                        std::function<Result(const Source &source, const FieldInfo &info, T &output)> function) {
    return read<T>([=](T &output) {
        Source source;
        FieldInfo info;
        Result result = findRecordingField(id, sourceKey, fieldName, source, info);
        return result == RESULT_OK ? function(source, info, output) : result;
    }, output);
}

Result getRecordingData(int64_t id, const std::string &sourceKey, const std::string &fieldName, double from, double to, uint32_t maxPoints,
                        std::vector<DataPoint> &data) {
    return readField<std::vector<DataPoint>>(id, sourceKey, fieldName, data, [=](const Source &source, const FieldInfo &info, auto &output) {
        return readRecordingPoints(id, source, info, from, to, maxPoints, output);
    });
}

Result extendToRecordingSamples(int64_t id, const std::string &sourceKey, const std::string &fieldName, double period, bool before, bool after,
                                TimeRange &range) {
    return readField<TimeRange>(id, sourceKey, fieldName, range, [=](const Source &source, const FieldInfo &info, TimeRange &output) {
        auto getParts = [&](double from, double to, std::vector<DetailPart> &parts) {
            return getReadableParts(id, source, info, from, to, parts);
        };
        output = range;
        return extendToSamples(getParts, info, period, before, after, output) ? RESULT_OK : RESULT_FILE_ERROR;
    });
}

bool requestRecordingData(int64_t id, const std::string &sourceKey, const std::string &fieldName, double from, double to,
                          uint32_t maxPoints, OnData onData) {
    return post("", [=] {
        Source source;
        FieldInfo info;
        std::vector<DataPoint> data;
        Result result = findRecordingField(id, sourceKey, fieldName, source, info);
        if (result == RESULT_OK) {
            result = readRecordingPoints(id, source, info, from, to, maxPoints, data);
        }
        onData(result, data);
    });
}

// The parts with the samples that have their middle in the range.
static bool getMeasuredParts(int64_t id, const Source &source, const FieldInfo &info, double from, double to, std::vector<DetailPart> &parts) {
    if (!getReadableParts(id, source, info, from - MAX_SAMPLE_PERIOD, to, parts)) {
        return false;
    }
    selectMiddles(parts, from, to);
    return true;
}

Result getRecordingStatistics(int64_t id, const std::string &sourceKey, const std::string &fieldName, double from, double to,
                              Statistics &statistics) {
    return readField<Statistics>(id, sourceKey, fieldName, statistics, [=](const Source &source, const FieldInfo &info, auto &output) {
        if (info.bits > 0) {
            return RESULT_NOT_FOUND;
        }
        std::vector<DetailPart> parts;
        if (!getMeasuredParts(id, source, info, from, to, parts)) {
            return RESULT_FILE_ERROR;
        }
        DetailReader reader;
        reader.maxRecordTime = INFINITY;
        reader.onRecord = [&](double, double, const Record &record) { output.add(record); };
        for (const auto &part : parts) {
            readDetailPart(part, info, reader);
        }
        return RESULT_OK;
    });
}

Result getRecordingSamples(int64_t id, const std::string &sourceKey, const std::string &fieldName, double from, double to, uint32_t maxCount,
                           Samples &samples) {
    return readField<Samples>(id, sourceKey, fieldName, samples, [=](const Source &source, const FieldInfo &info, auto &output) {
        if (info.bits > 0) {
            return RESULT_NOT_FOUND;
        }
        std::vector<DetailPart> parts;
        bool ok = getMeasuredParts(id, source, info, from, to, parts) && readSamples(parts, info, maxCount, output);
        return ok ? RESULT_OK : RESULT_FILE_ERROR;
    });
}

Result openRecordingSamples(int64_t id, const std::string &sourceKey, const std::string &fieldName, double from, double to,
                            std::shared_ptr<analysis::SampleReader> &reader, double origin) {
    using Reader = std::shared_ptr<analysis::SampleReader>;
    return readField<Reader>(id, sourceKey, fieldName, reader, [=](const Source &source, const FieldInfo &info, Reader &output) {
        if (info.bits > 0) {
            return RESULT_NOT_FOUND;
        }
        // (a sample that is written while the others are read would be there twice)
        flushRecording(source.id);
        std::vector<DetailPart> parts;
        if (!getRecordingParts(id, source, from - MAX_SAMPLE_PERIOD, to, parts)) {
            return RESULT_FILE_ERROR;
        }
        selectMiddles(parts, from, to);
        output = std::make_shared<DetailSampleReader>(parts, info, UINT64_MAX, origin);
        return RESULT_OK;
    });
}

Result getRecordingSampleAt(int64_t id, const std::string &sourceKey, const std::string &fieldName, double time, DataPoint &point) {
    return readField<DataPoint>(id, sourceKey, fieldName, point, [=](const Source &source, const FieldInfo &info, DataPoint &output) {
        std::vector<DetailPart> parts;
        if (!getReadableParts(id, source, info, time - MAX_SAMPLE_PERIOD, time + MAX_SAMPLE_PERIOD, parts)) {
            return RESULT_FILE_ERROR;
        }
        if (!readSampleAt(parts, info, time, output)) {
            output = { time, 0, EMPTY_RECORD };
        }
        return RESULT_OK;
    });
}

Result saveRecording(const SaveParameters &parameters, int64_t &id) {
    return read<int64_t>([=](int64_t &output) { return saveInThread(parameters, output); }, id);
}

} // namespace history
} // namespace eez
