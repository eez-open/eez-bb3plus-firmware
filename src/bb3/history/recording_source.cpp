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
#include <mutex>
#include <vector>

#include <bb3/ethernet_scpi.h>
#include <bb3/firmware.h>
#include <bb3/job_thread.h>
#include <bb3/tasks.h>
#include <bb3/dlog/dlog_bookmarks.h>
#include <bb3/dlog/recording_data.h>
#include <bb3/dlog/recording_file.h>
#include <bb3/gui/app_context.h>
#include <bb3/history/field_recorder.h>
#include <bb3/history/history_gui.h>
#include <bb3/history/recording_source.h>
#include <bb3/scpi/scpi.h>
#include <bb3/storage/file.h>
#include <bb3/storage/file_transfer.h>

using namespace eez::history;

namespace eez {
namespace history_view {

static const uint32_t MAX_DATA_OFFSET = 1024 * 1024;

// how often the new rows of a live recording are asked for
static const double LIVE_INTERVAL = 0.1;
// The points of a recording of the history are at most this part longer than asked for. The length of
// a pixel changes all the time while all of a live one is shown, the points only sometimes.
static const double MAX_LONGER_POINT = 0.125;
// The other jobs wait at most about so long while a long file is read.
static const double MAX_UPDATE_TIME = 0.05;

////////////////////////////////////////////////////////////////////////////////
// The thread

static void addJob(const std::string &key, std::function<void()> job) {
    static JobThread &thread = *new JobThread;
    thread.add(key, std::move(job));
}

////////////////////////////////////////////////////////////////////////////////
// The files

bool readRecordingHeader(const std::string &filePath, RecordingHeader &header, int &err) {
    storage::File file;
    if (!file.open(filePath.c_str())) {
        err = SCPI_ERROR_FILE_NOT_FOUND;
        return false;
    }
    err = SCPI_ERROR_MASS_STORAGE_ERROR;

    std::vector<uint8_t> buffer(dlog_file::HEADER_SIZE);
    if (file.read(buffer.data(), dlog_file::HEADER_SIZE) != dlog_file::HEADER_SIZE) {
        return false;
    }
    dlog_file::Reader headerReader(buffer.data());
    if (!headerReader.readHeader() || headerReader.getDataOffset() < dlog_file::HEADER_SIZE ||
        headerReader.getDataOffset() > MAX_DATA_OFFSET) {
        return false;
    }
    header.dataOffset = headerReader.getDataOffset();

    uint32_t metaFieldsSize = header.dataOffset - dlog_file::HEADER_SIZE;
    buffer.resize(header.dataOffset);
    if (file.read(buffer.data() + dlog_file::HEADER_SIZE, metaFieldsSize) != metaFieldsSize) {
        return false;
    }
    auto parameters = std::make_shared<dlog_file::Parameters>();
    dlog_file::Reader reader(buffer.data());
    dlog_file::RowLayout layout;
    if (!reader.readHeader() || !reader.readMetaFields(*parameters) || !layout.init(*parameters)) {
        return false;
    }
    header.parameters = parameters;
    header.rowSize = layout.getRowSize();
    header.fileSize = file.size();
    header.numRows = (uint32_t)std::min<uint64_t>((header.fileSize - header.dataOffset) / header.rowSize, UINT32_MAX);
    // it is 0 if the recording was not finished, e.g. of a power cut
    if (parameters->dataSize > 0) {
        header.numRows = std::min(header.numRows, parameters->dataSize);
    }
    err = SCPI_ERROR_NO_ERROR;
    return true;
}

// The file is open only while it is read, so it can be deleted.
class FileRowReader : public dlog_file::RowReader {
public:
    FileRowReader(const std::string &filePath, uint32_t dataOffset, uint32_t rowSize)
        : m_filePath(filePath), m_dataOffset(dataOffset), m_rowSize(rowSize) {
    }

    bool read(uint32_t first, uint32_t count, uint8_t *rows) override {
        storage::File file;
        size_t size = (size_t)count * m_rowSize;
        return file.open(m_filePath.c_str()) && file.seek(m_dataOffset + (size_t)first * m_rowSize) && file.read(rows, size) == size;
    }

private:
    std::string m_filePath;
    uint32_t m_dataOffset;
    uint32_t m_rowSize;
};

class LiveRowReader : public dlog_file::RowReader {
public:
    LiveRowReader(uint32_t recordingId, const std::string &filePath, uint32_t dataOffset, uint32_t rowSize)
        : m_recordingId(recordingId), m_file(filePath, dataOffset, rowSize) {
    }

    bool read(uint32_t first, uint32_t count, uint8_t *rows) override {
        return recording_file::readLiveRows(m_recordingId, first, count, rows) || m_file.read(first, count, rows);
    }

private:
    uint32_t m_recordingId;
    FileRowReader m_file;
};

////////////////////////////////////////////////////////////////////////////////
// The open recording

// only for the thread
struct OpenRecording {
    RecordingInfo info;
    // The rest of a file. Of the live recording
    uint32_t liveId = 0;
    uint32_t dataOffset = 0;
    dlog_file::RowLayout layout;
    std::unique_ptr<dlog_file::RecordingData> data;
};
static OpenRecording g_recording;

static std::mutex g_newInfoMutex;
static bool g_hasNewInfo;
static RecordingInfo g_newInfo;

// only for the GUI thread
static RecordingInfo g_info;
static bool g_isUpdateRequested;
static double g_updateTime;

static void sendInfo() {
    if (g_recording.data) {
        g_recording.info.numRows = g_recording.data->getNumRows();
        g_recording.info.numReadyRows = g_recording.data->getNumReadyRows();
        g_recording.info.blockRows = g_recording.data->getBlockRows();
    }
    std::lock_guard<std::mutex> lock(g_newInfoMutex);
    g_hasNewInfo = true;
    g_newInfo = g_recording.info;
}

static void setParameters(RecordingInfo &info, std::shared_ptr<const dlog_file::Parameters> parameters) {
    info.rowAxis = dlog_file::RowAxis(parameters->xAxis);
    info.parameters = parameters;
}

static void readEditsOfFile(RecordingInfo &info) {
    storage::File file;
    auto edits = std::make_shared<dlog_file::Edits>();
    info.edits.reset();
    info.fileCrc = file.open(info.filePath.c_str()) ? dlog_file::getFileCrc(file) : 0;
    if (info.fileCrc != 0 && dlog_file::readEdits(file, *edits)) {
        info.edits = edits;
    }
}

// The rows are read from the file.
static bool openFile() {
    RecordingInfo &info = g_recording.info;
    RecordingHeader header;
    int err;
    if (!readRecordingHeader(info.filePath, header, err)) {
        return false;
    }
    setParameters(info, header.parameters);
    info.isLive = false;
    info.isFile = true;
    info.size = header.fileSize;
    readEditsOfFile(info);
    g_recording.dataOffset = header.dataOffset;
    auto reader = std::make_unique<FileRowReader>(info.filePath, header.dataOffset, header.rowSize);
    if (g_recording.data) {
        // it was live, what was already made of its rows stays
        g_recording.data->setReader(std::move(reader));
    } else {
        g_recording.layout.init(*header.parameters);
        g_recording.data = std::make_unique<dlog_file::RecordingData>(g_recording.layout, std::move(reader));
    }
    g_recording.data->setNumRows(header.numRows);
    return true;
}

static bool openLive() {
    RecordingInfo &info = g_recording.info;
    recording_file::LiveRecording live;
    if (!recording_file::getLiveRecording(live) || live.filePath != info.filePath) {
        return false;
    }
    if (!g_recording.layout.init(live.parameters)) {
        return false;
    }
    setParameters(info, std::make_shared<dlog_file::Parameters>(live.parameters));
    info.isLive = true;
    info.isFile = true;
    g_recording.liveId = live.id;
    g_recording.dataOffset = live.dataOffset;
    g_recording.data = std::make_unique<dlog_file::RecordingData>(
        g_recording.layout, std::make_unique<LiveRowReader>(live.id, info.filePath, live.dataOffset, g_recording.layout.getRowSize())
    );
    return true;
}

static bool isFinished(const history::Recording &recording) {
    return recording.state == history::RECORDING_DONE || recording.state == history::RECORDING_INTERRUPTED;
}

// A recording of the history: how it is now.
static RecordingState readStored(RecordingInfo &info) {
    history::Recording stored;
    Result result = getRecording(info.stored.id, stored);
    if (result == RESULT_OFF && info.state == RECORDING_READY) {
        // no answer now
        return RECORDING_READY;
    }
    if (result != RESULT_OK) {
        info.isLive = false;
        info.isDeleted = result == RESULT_NOT_FOUND;
        return RECORDING_ERROR;
    }
    bool isChanged = !info.parameters || info.stored.state != stored.state;
    info.stored = stored;
    info.filePath = stored.filePath;
    if (stored.from == 0 || stored.state == history::RECORDING_SAVING) {
        return RECORDING_OPENING;
    }
    if (isFinished(stored) && stored.size == 0) {
        return !stored.filePath.empty() && openFile() ? RECORDING_READY : RECORDING_ERROR;
    }
    if (isChanged) {
        std::shared_ptr<const dlog_file::Parameters> parameters;
        if (getRecordingParameters(stored.id, parameters) != RESULT_OK) {
            return RECORDING_ERROR;
        }
        info.parameters = parameters;
    }
    info.isLive = !isFinished(stored);
    info.edits.reset();
    if (!info.isLive && !stored.filePath.empty()) {
        readEditsOfFile(info);
    }
    info.size = stored.size;
    info.rowAxis = dlog_file::RowAxis();
    info.rowAxis.first = stored.from - stored.triggerTime;
    info.rowAxis.step = stored.period;
    info.numRows = info.numReadyRows = (uint64_t)std::max(round((stored.to - stored.from) / stored.period), 0.0);
    return RECORDING_READY;
}

static void updateInThread(uint32_t id) {
    RecordingInfo &info = g_recording.info;
    if (info.id == id && info.stored.id && !info.isFile) {
        info.state = readStored(info);
    } else if (info.id == id && info.state == RECORDING_READY) {
        if (info.isLive) {
            uint32_t numRows;
            if (recording_file::getLiveRows(g_recording.liveId, numRows)) {
                g_recording.data->setNumRows(numRows);
                info.size = g_recording.dataOffset + (uint64_t)numRows * g_recording.layout.getRowSize();
            } else if (!openFile()) {
                info.isLive = false;
                info.state = RECORDING_ERROR;
            }
        }
        g_recording.data->update(MAX_UPDATE_TIME);
    }
    sendInfo();
}

static void openInThread(uint32_t id, const std::string &filePath, int64_t storedId) {
    g_recording = OpenRecording();
    g_recording.info.id = id;
    g_recording.info.filePath = filePath;
    g_recording.info.stored.id = storedId;
    if (storedId) {
        // without the history it is not known
        getRecordingView(storedId, g_recording.info.savedView);
        g_recording.info.state = RECORDING_OPENING;
    } else {
        g_recording.info.state = openLive() || openFile() ? RECORDING_READY : RECORDING_ERROR;
    }
    updateInThread(id);
}

static void open(const std::string &filePath, int64_t storedId) {
    uint32_t id = g_info.id + 1;
    g_info = RecordingInfo();
    g_info.id = id;
    g_info.state = RECORDING_OPENING;
    g_info.filePath = filePath;
    g_info.stored.id = storedId;
    g_isUpdateRequested = true;
    addJob("open", [=] { openInThread(id, filePath, storedId); });
}

void openRecording(const std::string &filePath) {
    open(filePath, 0);
}

void openStoredRecording(int64_t id) {
    open("", id);
}

void updateRecording() {
    {
        std::lock_guard<std::mutex> lock(g_newInfoMutex);
        if (g_hasNewInfo) {
            g_hasNewInfo = false;
            if (g_newInfo.id == g_info.id) {
                g_info = g_newInfo;
                g_isUpdateRequested = false;
            }
        }
    }
    // (one that has not started yet)
    bool isWaiting = g_info.state == RECORDING_OPENING;
    if ((g_info.state != RECORDING_READY && !isWaiting) || g_isUpdateRequested) {
        return;
    }
    if (g_info.numReadyRows < g_info.numRows || ((g_info.isLive || isWaiting) && getMonotonicTime() - g_updateTime >= LIVE_INTERVAL)) {
        g_updateTime = getMonotonicTime();
        g_isUpdateRequested = true;
        uint32_t id = g_info.id;
        addJob("update", [id] { updateInThread(id); });
    }
}

void reloadRecording() {
    uint32_t id = g_info.id;
    addJob("reload", [id] { updateInThread(id); });
}

const RecordingInfo &getRecordingInfo() {
    return g_info;
}

bool canEditRecording() {
    return g_info.state == RECORDING_READY && !g_info.isLive && g_info.edits;
}

void editRecording(const std::string &key, std::function<void(dlog_file::Edits &edits)> change) {
    // the last one of an error with a key
    static uint32_t g_reportedId;
    uint32_t id = g_info.id;
    std::string filePath = g_info.filePath;
    uint32_t fileCrc = g_info.fileCrc;
    bool hasKey = !key.empty();
    addJob(hasKey ? key + " " + filePath : "", [id, filePath, fileCrc, hasKey, change] {
        auto edits = std::make_shared<dlog_file::Edits>();
        dlog_file::UpdateResult result = dlog_file::updateEdits(filePath, fileCrc, [&](dlog_file::Edits &fileEdits) {
            change(fileEdits);
            *edits = fileEdits;
        });
        if (result != dlog_file::UPDATE_OK) {
            bool isReported = hasKey && (result == dlog_file::UPDATE_NO_FILE || g_reportedId == id);
            if (!isReported) {
                g_reportedId = hasKey ? id : g_reportedId;
                gui::history_gui::callInGui([] { gui::g_deviceAppContext.errorMessage("The file can't be changed"); });
            }
        } else if (g_recording.info.id == id) {
            g_recording.info.edits = edits;
            sendInfo();
        }
    });
}

// the ones after the rows
static void readFileBookmarks(const std::string &filePath, std::vector<dlog_bookmarks::Bookmark> &bookmarks) {
    RecordingHeader header;
    int err;
    storage::File file;
    if (readRecordingHeader(filePath, header, err) && header.parameters->bookmarksSize > 0 && file.open(filePath.c_str())) {
        uint64_t indexOffset = header.dataOffset + (uint64_t)header.numRows * header.rowSize;
        uint32_t count = header.parameters->bookmarksSize;
        dlog_bookmarks::readBookmarks(file, indexOffset, count, 0, INFINITY, count, bookmarks);
    }
}

void editBookmarks(std::function<void(std::vector<dlog_bookmarks::Bookmark> &bookmarks)> change) {
    std::string filePath = g_info.filePath;
    editRecording("", [filePath, change](dlog_file::Edits &edits) {
        if (!edits.hasBookmarks) {
            edits.hasBookmarks = true;
            readFileBookmarks(filePath, edits.bookmarks);
        }
        change(edits.bookmarks);
    });
}

double getPointPeriod(const RecordingInfo &info, double period) {
    if (!info.isFile) {
        double rows = std::max(period / info.rowAxis.step, 1.0);
        double unit = std::max(exp2(floor(log2(rows))) * MAX_LONGER_POINT, 1.0);
        return ceil(rows / unit - 1e-6) * unit * info.rowAxis.step;
    }
    return dlog_file::RecordingData::getPointRows(period / info.rowAxis.step, info.blockRows) * info.rowAxis.step;
}

////////////////////////////////////////////////////////////////////////////////
// The data

static bool hasSamples(const dlog_file::RowLayout &layout, int column) {
    return column >= 0 && column < layout.getNumColumns() && !layout.isBit(column);
}

// of the first numRows rows
static Result readSamples(const RecordingInfo &info, const dlog_file::RowLayout &layout, dlog_file::RecordingData &data,
                          uint32_t numRows, int column, double from, double to, uint32_t maxCount, Samples &samples) {
    if (!hasSamples(layout, column)) {
        return RESULT_NOT_FOUND;
    }
    dlog_file::RowAxis::Range rows = info.rowAxis.getMeasuredRows(from, to);
    uint32_t first;
    if (!data.getLongestRun(column, rows.first, std::min(rows.end, numRows), maxCount, first, samples.values, samples.numInRange)) {
        return RESULT_FILE_ERROR;
    }
    samples.time = info.rowAxis.getPosition(first);
    samples.period = info.rowAxis.step;
    samples.arePoints = info.rowAxis.arePoints;
    return RESULT_OK;
}

// there is no frequency without the time
static bool isSignal(const RecordingHeader &header) {
    const dlog_file::XAxis &xAxis = header.parameters->xAxis;
    return xAxis.unit == UNIT_SECOND && xAxis.scaleType == dlog_file::SCALE_LINEAR;
}

Result readFileSamples(const std::string &filePath, const RecordingHeader &header, int column, double from, double to,
                       uint32_t maxCount, Samples &samples) {
    if (!isSignal(header)) {
        return RESULT_NOT_FOUND;
    }
    RecordingInfo info;
    setParameters(info, header.parameters);
    dlog_file::RowLayout layout;
    layout.init(*header.parameters);
    dlog_file::RecordingData data(layout, std::make_unique<FileRowReader>(filePath, header.dataOffset, header.rowSize));
    data.setNumRows(header.numRows);
    return readSamples(info, layout, data, header.numRows, column, from, to, maxCount, samples);
}

Result openFileSamples(const std::string &filePath, const RecordingHeader &header, int column, double from, double to,
                       std::shared_ptr<analysis::SampleReader> &reader) {
    dlog_file::RowLayout layout;
    layout.init(*header.parameters);
    if (!isSignal(header) || !hasSamples(layout, column)) {
        return RESULT_NOT_FOUND;
    }
    dlog_file::RowAxis axis(header.parameters->xAxis);
    dlog_file::RowAxis::Range rows = axis.getMeasuredRows(from, to);
    auto rowReader = std::make_unique<FileRowReader>(filePath, header.dataOffset, header.rowSize);
    reader = std::make_shared<dlog_file::RowSampleReader>(layout, std::move(rowReader), column, rows.first, std::min(rows.end, header.numRows), axis);
    return RESULT_OK;
}

// A recording of the history: a position is the time from the trigger.
class StoredRecording {
public:
    explicit StoredRecording(const history::Recording &recording) : m_recording(recording) {
    }

    Result getPoints(const std::string &fieldName, double from, double to, double period, std::vector<DataPoint> &points) const {
        const RecordingColumn *column = getColumn(fieldName);
        if (!column) {
            return RESULT_NOT_FOUND;
        }
        double count = round((to - from) / period);
        if (period < 1.5 * m_recording.period) {
            // The samples themselves, not points as long as they are: a sample is not exactly at its row, so
            // some would have none. The first one too if it is a little before its row.
            from -= m_recording.period / 2;
            count += 2;
        }
        double trigger = m_recording.triggerTime;
        Result result = getRecordingData(m_recording.id, column->sourceKey, column->info.name, from + trigger, to + trigger,
                                         (uint32_t)std::clamp(count, 1.0, (double)MAX_DATA_POINTS), points);
        for (auto &point : points) {
            point.time -= trigger;
            selectBit(*column, point.record);
        }
        return result;
    }

    Result extendToSamples(const std::string &fieldName, double period, bool before, bool after, TimeRange &range) const {
        const RecordingColumn *column = getColumn(fieldName);
        if (!column) {
            return RESULT_NOT_FOUND;
        }
        double trigger = m_recording.triggerTime;
        TimeRange extended = { range.from + trigger, range.to + trigger };
        Result result = extendToRecordingSamples(m_recording.id, column->sourceKey, column->info.name, period, before, after, extended);
        if (result == RESULT_OK) {
            range = { extended.from - trigger, extended.to - trigger };
        }
        return result;
    }

    Result getSampleAt(const std::string &fieldName, double position, Record &record) const {
        const RecordingColumn *column = getColumn(fieldName);
        if (!column) {
            return RESULT_NOT_FOUND;
        }
        DataPoint point;
        Result result = getRecordingSampleAt(m_recording.id, column->sourceKey, column->info.name, position + m_recording.triggerTime, point);
        record = point.record;
        selectBit(*column, record);
        return result;
    }

    Result getStatistics(const std::string &fieldName, double from, double to, Statistics &statistics) const {
        const RecordingColumn *column = getColumn(fieldName);
        double trigger = m_recording.triggerTime;
        return column ? getRecordingStatistics(m_recording.id, column->sourceKey, column->info.name, from + trigger, to + trigger, statistics)
                      : RESULT_NOT_FOUND;
    }

    Result getSamples(const std::string &fieldName, double from, double to, uint32_t maxCount, Samples &samples) const {
        const RecordingColumn *column = getColumn(fieldName);
        if (!column) {
            return RESULT_NOT_FOUND;
        }
        double trigger = m_recording.triggerTime;
        Result result = getRecordingSamples(m_recording.id, column->sourceKey, column->info.name, from + trigger, to + trigger, maxCount, samples);
        samples.time -= trigger;
        return result;
    }

    Result openSamples(const std::string &fieldName, double from, double to, std::shared_ptr<analysis::SampleReader> &reader) const {
        const RecordingColumn *column = getColumn(fieldName);
        double trigger = m_recording.triggerTime;
        return column ? openRecordingSamples(m_recording.id, column->sourceKey, column->info.name, from + trigger, to + trigger, reader, trigger)
                      : RESULT_NOT_FOUND;
    }

    // The ones of its modules and of BB3+ itself.
    Result getEvents(const std::vector<std::string> &sourceKeys, const std::vector<std::string> &types, double from, double to,
                     uint32_t maxCount, std::vector<history::Event> &events) const {
        std::vector<std::string> shownTypes;
        for (const auto &type : types) {
            if (type != EVENT_RECORDING_STARTED && type != EVENT_RECORDING_STOPPED) {
                shownTypes.push_back(type);
            }
        }
        double trigger = m_recording.triggerTime;
        from = std::max(from + trigger, m_recording.from);
        to = isFinished(m_recording) ? std::min(to + trigger, m_recording.to) : to + trigger;
        if (from >= to) {
            return RESULT_OK;
        }
        std::vector<TimeRange> detail;
        Result result = getHistorySource().getEvents(sourceKeys, shownTypes, from, to, maxCount, events, detail);
        for (auto &event : events) {
            event.time -= trigger;
        }
        return result;
    }

private:
    const history::Recording &m_recording;

    const RecordingColumn *getColumn(const std::string &fieldName) const {
        size_t index = (size_t)atoi(fieldName.c_str());
        return index < m_recording.columns.size() ? &m_recording.columns[index] : nullptr;
    }

    static float getBit(float bits, int bit) {
        return (float)(((uint32_t)bits >> bit) & 1);
    }

    // of a column that is one bit of its field
    static void selectBit(const RecordingColumn &column, Record &record) {
        if (column.bit != -1) {
            record.min = getBit(record.min, column.bit);
            record.max = getBit(record.max, column.bit);
            record.avg = record.max;
        }
    }
};

class RecordingSource : public DataSource {
public:
    // The jobs are of the recording that is open now, not of the next one.
    bool post(const std::string &key, std::function<void()> job) override {
        uint32_t id = g_info.id;
        addJob(key, [id, job] {
            if (g_recording.info.id == id && g_recording.info.state == RECORDING_READY) {
                job();
            }
        });
        return true;
    }

    Result getPoints(const std::string &, const std::string &fieldName, double from, double to, double period,
                     std::vector<DataPoint> &points) override {
        if (!g_recording.info.isFile) {
            return StoredRecording(g_recording.info.stored).getPoints(fieldName, from, to, period, points);
        }
        int column;
        if (!getColumn(fieldName, column)) {
            return RESULT_NOT_FOUND;
        }
        const dlog_file::RowAxis &rowAxis = g_recording.info.rowAxis;
        std::vector<dlog_file::RecordingData::Point> rowPoints;
        uint32_t pointRows = (uint32_t)std::max(round(period / rowAxis.step), 1.0);
        if (!g_recording.data->getPoints(column, rowAxis.getFirstRow(from), rowAxis.getFirstRow(to), pointRows, rowPoints)) {
            return RESULT_FILE_ERROR;
        }
        // The value is drawn at the middle of the point. A bit holds its value up to the next row, also of points.
        double firstRow = rowAxis.arePoints && !g_recording.layout.isBit(column) ? -0.5 : 0;
        points.reserve(rowPoints.size());
        for (const auto &rowPoint : rowPoints) {
            DataPoint point;
            point.time = rowAxis.getPosition(firstRow + rowPoint.row);
            point.length = rowPoint.numRows * rowAxis.step;
            point.record = toRecord(rowPoint.sum);
            point.isSample = rowPoint.numRows == 1;
            points.push_back(point);
        }
        return RESULT_OK;
    }

    Result extendToSamples(const std::string &, const std::string &fieldName, double period, bool before, bool after,
                           TimeRange &range) override {
        // (each row of a file has all the columns, more of them are read than are shown)
        return g_recording.info.isFile ? RESULT_OK
                                       : StoredRecording(g_recording.info.stored).extendToSamples(fieldName, period, before, after, range);
    }

    Result getSampleAt(const std::string &, const std::string &fieldName, double position, Record &record) override {
        const RecordingInfo &info = g_recording.info;
        if (!info.isFile) {
            return StoredRecording(info.stored).getSampleAt(fieldName, position, record);
        }
        int column;
        if (!getColumn(fieldName, column)) {
            return RESULT_NOT_FOUND;
        }
        dlog_file::RowAxis rowAxis = info.rowAxis;
        // (a bit holds its value up to the next row)
        rowAxis.arePoints = rowAxis.arePoints && !g_recording.layout.isBit(column);
        uint32_t numRows = g_recording.data->getNumReadyRows();
        record = EMPTY_RECORD;
        if (!rowAxis.isAtRow(position, numRows)) {
            return RESULT_OK;
        }
        uint32_t row = rowAxis.getRowAt(position, numRows);
        dlog_file::ColumnSum sum;
        if (!g_recording.data->getSum(column, row, row + 1, sum)) {
            return RESULT_FILE_ERROR;
        }
        record = toRecord(sum);
        return RESULT_OK;
    }

    Result getStatistics(const std::string &, const std::string &fieldName, double from, double to, Statistics &statistics) override {
        const RecordingInfo &info = g_recording.info;
        if (!info.isFile) {
            return StoredRecording(info.stored).getStatistics(fieldName, from, to, statistics);
        }
        int column;
        if (!getColumn(fieldName, column)) {
            return RESULT_NOT_FOUND;
        }
        dlog_file::RowAxis::Range rows = info.rowAxis.getMeasuredRows(from, to);
        dlog_file::ColumnSum sum;
        if (!g_recording.data->getSum(column, rows.first, rows.end, sum)) {
            return RESULT_FILE_ERROR;
        }
        if (sum.count > 0) {
            statistics.min = sum.min;
            statistics.max = sum.max;
            statistics.integral = sum.sum * info.rowAxis.step;
            statistics.time = sum.count * info.rowAxis.step;
        }
        return RESULT_OK;
    }

    Result getSamples(const std::string &, const std::string &fieldName, double from, double to, uint32_t maxCount, Samples &samples) override {
        if (!g_recording.info.isFile) {
            return StoredRecording(g_recording.info.stored).getSamples(fieldName, from, to, maxCount, samples);
        }
        // not the rows that are not summarized yet: there can be a lot of them
        return readSamples(g_recording.info, g_recording.layout, *g_recording.data, g_recording.data->getNumReadyRows(),
                           atoi(fieldName.c_str()), from, to, maxCount, samples);
    }

    Result openSamples(const std::string &, const std::string &fieldName, double from, double to,
                       std::shared_ptr<analysis::SampleReader> &reader) override {
        const RecordingInfo &info = g_recording.info;
        if (!info.isFile) {
            return StoredRecording(info.stored).openSamples(fieldName, from, to, reader);
        }
        int column;
        const dlog_file::RowLayout &layout = g_recording.layout;
        if (!getColumn(fieldName, column) || layout.isBit(column)) {
            return RESULT_NOT_FOUND;
        }
        dlog_file::RowAxis::Range rows = info.rowAxis.getMeasuredRows(from, to);
        rows.end = std::min(rows.end, g_recording.data->getNumReadyRows());
        dlog_file::ColumnSum sum;
        if (!g_recording.data->getSum(column, rows.first, rows.end, sum)) {
            return RESULT_FILE_ERROR;
        }
        std::unique_ptr<dlog_file::RowReader> rowReader;
        if (info.isLive) {
            rowReader = std::make_unique<LiveRowReader>(g_recording.liveId, info.filePath, g_recording.dataOffset, layout.getRowSize());
        } else {
            rowReader = std::make_unique<FileRowReader>(info.filePath, g_recording.dataOffset, layout.getRowSize());
        }
        dlog_file::RowSampleReader::Range range = { sum.min, sum.max };
        reader = std::make_shared<dlog_file::RowSampleReader>(layout, std::move(rowReader), column, rows.first, rows.end, info.rowAxis, range);
        return RESULT_OK;
    }

    Result getEvents(const std::vector<std::string> &sourceKeys, const std::vector<std::string> &types, double from, double to,
                     uint32_t maxCount, std::vector<history::Event> &events, std::vector<TimeRange> &) override {
        const RecordingInfo &info = g_recording.info;
        double first = (from - info.rowAxis.first) / info.rowAxis.step;
        double end = (to - info.rowAxis.first) / info.rowAxis.step;
        std::vector<dlog_bookmarks::Bookmark> bookmarks;
        bool areEdited = info.edits && info.edits->hasBookmarks;
        if (areEdited) {
            for (const auto &bookmark : info.edits->bookmarks) {
                if (bookmark.row >= first && bookmark.row < end) {
                    bookmarks.push_back(bookmark);
                }
            }
        }
        if (!info.isFile) {
            // the ones of the file instead of the ones of the history
            std::vector<std::string> otherTypes = types;
            if (areEdited) {
                otherTypes.erase(std::remove(otherTypes.begin(), otherTypes.end(), EVENT_BOOKMARK), otherTypes.end());
            }
            Result result = StoredRecording(info.stored).getEvents(sourceKeys, otherTypes, from, to, maxCount, events);
            addBookmarks(bookmarks, maxCount, events);
            std::stable_sort(events.begin(), events.end(), [](const history::Event &a, const history::Event &b) { return a.time > b.time; });
            return result;
        }
        if (areEdited) {
            // they are there
        } else if (info.isLive) {
            bookmarks = dlog_bookmarks::getLiveBookmarks(first, end);
        } else if (info.parameters->bookmarksSize > 0) {
            storage::File file;
            uint64_t indexOffset = g_recording.dataOffset + info.numRows * g_recording.layout.getRowSize();
            if (!file.open(info.filePath.c_str()) ||
                !dlog_bookmarks::readBookmarks(file, indexOffset, info.parameters->bookmarksSize, first, end, maxCount, bookmarks)) {
                return RESULT_FILE_ERROR;
            }
        }
        addBookmarks(bookmarks, maxCount, events);
        return RESULT_OK;
    }

private:
    static void addBookmarks(const std::vector<dlog_bookmarks::Bookmark> &bookmarks, uint32_t maxCount, std::vector<history::Event> &events) {
        for (auto bookmark = bookmarks.rbegin(); bookmark != bookmarks.rend() && events.size() < maxCount; ++bookmark) {
            history::Event event;
            event.time = g_recording.info.rowAxis.getPosition(bookmark->row);
            event.type = EVENT_BOOKMARK;
            event.text = bookmark->text;
            events.push_back(event);
        }
    }

    static bool getColumn(const std::string &fieldName, int &column) {
        column = atoi(fieldName.c_str());
        return column >= 0 && column < g_recording.layout.getNumColumns();
    }

    static Record toRecord(const dlog_file::ColumnSum &sum) {
        if (sum.count == 0) {
            return EMPTY_RECORD;
        }
        return { sum.min, sum.max, (float)(sum.sum / sum.count), (float)(sum.count * g_recording.info.rowAxis.step) };
    }
};

DataSource &getRecordingSource() {
    static RecordingSource source;
    return source;
}

////////////////////////////////////////////////////////////////////////////////
// The upload

static std::mutex g_uploadMutex;
static std::string g_uploadFilePath;

bool canUploadRecording() {
    return g_info.state == RECORDING_READY && !g_info.isLive && !g_info.filePath.empty() && ethernet::getUploadContext();
}

void uploadRecording() {
    {
        std::lock_guard<std::mutex> lock(g_uploadMutex);
        g_uploadFilePath = g_info.filePath;
    }
    sendMessageToBackgroundThread(BACKGROUND_MESSAGE_DLOG_UPLOAD_FILE);
}

void onUploadRecordingMessage() {
    std::string filePath;
    {
        std::lock_guard<std::mutex> lock(g_uploadMutex);
        filePath = g_uploadFilePath;
    }
    scpi_t *context = ethernet::getUploadContext();
    if (context) {
        // an answer without a command: nothing before the block
        context->output_count = 0;
        // the errors are in the event queue
        int err;
        file_transfer::upload(filePath.c_str(), context, &err);
    }
}

} // namespace history_view
} // namespace eez
