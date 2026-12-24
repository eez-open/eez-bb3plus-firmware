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
#include <memory>
#include <mutex>

#include <bb3/dlog/dlog_rows.h>
#include <bb3/dlog/recording_file.h>
#include <bb3/event_queue.h>
#include <bb3/firmware.h>
#include <bb3/storage/file.h>
#include <bb3/storage/storage.h>

namespace eez {
namespace recording_file {

// 2.7 s of U, I and P of one channel at 128 kSPS
static const uint32_t BUFFER_SIZE = 4 * 1024 * 1024;
static uint8_t g_buffer[BUFFER_SIZE];

// The rows are written when there are this many bytes of them, or after the time.
static const uint32_t CHUNK_SIZE = 64 * 1024;
static const uint32_t SYNC_PERIOD_MS = 10000;

// the header with the columns, at most
static const uint32_t MAX_HEADER_SIZE = 64 * 1024;

// The offsets of the format are 32-bit, with some room for the bookmarks.
static const uint32_t MAX_FILE_SIZE = UINT32_MAX - 16 * 1024 * 1024;

// The recording and the ring, they are read by the thread of the history page.
static std::mutex g_mutex;
static bool g_isLive;
static uint32_t g_id;
static std::string g_filePath;
static dlog_file::Parameters g_parameters;
static dlog_file::RowLayout g_layout;
static dlog_file::Writer g_writer;
static uint32_t g_dataOffset;
static uint32_t g_numRows;

// only for the thread that writes
static storage::File g_file;
static bool g_isError;
static uint32_t g_numSavedBytes;
static uint32_t g_syncTime;

static bool setError(int16_t eventId) {
    if (!g_isError) {
        g_isError = true;
        event_queue::pushEvent(eventId);
    }
    return false;
}

static void initParameters(dlog_file::Parameters &parameters) {
    parameters.finalDuration = 0;
    parameters.dataSize = 0;
    parameters.bookmarksSize = 0;
    // a validity bit in each row if there are columns of other types than float
    parameters.dataContainsSampleValidityBit =
        std::any_of(parameters.yAxes, parameters.yAxes + parameters.numYAxes,
                    [](const dlog_file::YAxis &yAxis) { return yAxis.dataType != dlog_file::DATA_TYPE_FLOAT; });
}

// The bytes not saved yet to the file.
static bool writeBytes() {
    while (g_numSavedBytes < g_writer.getBufferIndex()) {
        uint32_t offset = g_numSavedBytes % BUFFER_SIZE;
        uint32_t size = std::min(g_writer.getBufferIndex() - g_numSavedBytes, BUFFER_SIZE - offset);
        if (g_file.write(g_buffer + offset, size) != size) {
            return setError(event_queue::EVENT_ERROR_DLOG_WRITE_ERROR);
        }
        g_numSavedBytes += size;
    }
    return true;
}

bool create(const std::string &filePath, const dlog_file::Parameters &parameters) {
    g_isError = false;
    if (!g_file.open(filePath.c_str(), storage::File::MODE_CREATE)) {
        return setError(event_queue::EVENT_ERROR_DLOG_FILE_OPEN_ERROR);
    }
    dlog_bookmarks::start();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_filePath = filePath;
        g_parameters = parameters;
        initParameters(g_parameters);
        g_layout.init(g_parameters);
        g_writer.setBuffer(g_buffer, BUFFER_SIZE);
        g_writer.reset();
        g_writer.writeFileHeaderAndMetaFields(g_parameters);
        g_dataOffset = g_writer.getDataOffset();
        g_numRows = 0;
        g_id++;
        g_isLive = true;
    }
    g_numSavedBytes = 0;
    g_syncTime = millis();
    if (!writeBytes() || !g_file.sync()) {
        close(0, parameters.xAxis.step);
        return setError(event_queue::EVENT_ERROR_DLOG_WRITE_ERROR);
    }
    return true;
}

// The header of the parameters. False if it is too big.
static bool makeHeader(const dlog_file::Parameters &parameters, std::vector<uint8_t> &header, dlog_file::Writer &writer) {
    header.resize(MAX_HEADER_SIZE);
    writer.setBuffer(header.data(), MAX_HEADER_SIZE);
    writer.reset();
    writer.writeFileHeaderAndMetaFields(parameters);
    header.resize(std::min(writer.getDataOffset(), MAX_HEADER_SIZE));
    return writer.getDataOffset() <= MAX_HEADER_SIZE;
}

bool createEmpty(const std::string &filePath, const dlog_file::Parameters &parameters) {
    g_isError = false;
    auto headerParameters = std::make_unique<dlog_file::Parameters>(parameters);
    initParameters(*headerParameters);
    std::vector<uint8_t> header;
    dlog_file::Writer writer;
    storage::File file;
    if (!makeHeader(*headerParameters, header, writer) || !file.open(filePath.c_str(), storage::File::MODE_CREATE)) {
        return setError(event_queue::EVENT_ERROR_DLOG_FILE_OPEN_ERROR);
    }
    if (file.write(header.data(), header.size()) != header.size() || !file.close()) {
        return setError(event_queue::EVENT_ERROR_DLOG_WRITE_ERROR);
    }
    onStorageFileChangeHook(filePath.c_str());
    return true;
}

bool isOpen() {
    return g_file.isOpen();
}

const dlog_file::Parameters &getParameters() {
    return g_parameters;
}

uint32_t getNumRows() {
    return g_numRows;
}

bool writeRow(const float *values) {
    uint32_t rowSize = g_layout.getRowSize();
    uint32_t size = g_writer.getBufferIndex();
    if (g_isError) {
        return false;
    }
    if (size > MAX_FILE_SIZE - rowSize) {
        return setError(event_queue::EVENT_ERROR_DLOG_WRITE_ERROR);
    }
    if (size + rowSize - g_numSavedBytes > BUFFER_SIZE && !writeBytes()) {
        return false;
    }

    std::lock_guard<std::mutex> lock(g_mutex);
    int numColumns = g_parameters.numYAxes;
    if (g_parameters.dataContainsSampleValidityBit) {
        g_writer.writeBit(std::any_of(values, values + numColumns, [](float value) { return !isnan(value); }));
    }
    for (int i = 0; i < numColumns; i++) {
        if (g_parameters.yAxes[i].dataType == dlog_file::DATA_TYPE_BIT) {
            g_writer.writeBit(!isnan(values[i]) && values[i] != 0);
        } else {
            g_writer.flushBits();
            g_writer.writeFloat(values[i]);
        }
    }
    g_writer.flushBits();
    g_numRows++;
    return true;
}

void logBookmark(uint32_t row, const std::string &text) {
    dlog_bookmarks::log(row, text);
}

bool write() {
    bool isSyncTime = millis() - g_syncTime >= SYNC_PERIOD_MS;
    if (g_isError) {
        return false;
    }
    if (!isSyncTime && g_writer.getBufferIndex() - g_numSavedBytes < CHUNK_SIZE) {
        return true;
    }
    if (!writeBytes()) {
        return false;
    }
    if (isSyncTime) {
        g_syncTime = millis();
        if (!g_file.sync()) {
            return setError(event_queue::EVENT_ERROR_DLOG_WRITE_ERROR);
        }
    }
    return true;
}

template <typename T>
static bool writeField(storage::File &file, uint32_t offset, T value) {
    return file.seek(offset) && file.write(&value, sizeof(value)) == sizeof(value);
}

// The fields known only at the end and the bookmarks.
static bool finish(storage::File &file, dlog_file::Writer &writer, uint32_t numRows, uint32_t rowSize, double duration, double step,
                   const std::vector<dlog_bookmarks::Bookmark> &bookmarks) {
    return writeField(file, writer.getFinalDurationFieldOffset(), duration) &&
        writeField(file, writer.getXAxisStepFieldOffset(), (float)step) &&
        writeField(file, writer.getDataSizeFieldOffset(), numRows) &&
        writeField(file, writer.getBookmarksSizeFieldOffset(), (uint32_t)bookmarks.size()) &&
        file.seek(writer.getDataOffset() + (size_t)numRows * rowSize) && dlog_bookmarks::write(file, bookmarks);
}

bool close(double duration, double step) {
    if (!isOpen()) {
        return !g_isError;
    }
    uint32_t rowSize = g_layout.getRowSize();
    if (!g_isError) {
        writeBytes();
    }
    // after an error the rows that are in the file
    uint32_t numRows = g_numRows;
    if (g_isError) {
        numRows = g_numSavedBytes > g_dataOffset ? (g_numSavedBytes - g_dataOffset) / rowSize : 0;
        duration = numRows * step;
    }
    bool ok = finish(g_file, g_writer, numRows, rowSize, duration, step, dlog_bookmarks::getLiveBookmarks(0, INFINITY));
    if (!(g_file.close() && ok)) {
        setError(event_queue::EVENT_ERROR_DLOG_WRITE_ERROR);
    }
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_isLive = false;
    }
    onStorageFileChangeHook(g_filePath.c_str());
    return !g_isError;
}

bool repair(const std::string &filePath, const std::vector<TimedBookmark> &bookmarks) {
    storage::File file;
    if (!file.open(filePath.c_str(), storage::File::MODE_UPDATE)) {
        return false;
    }
    std::vector<uint8_t> buffer(std::min<size_t>(file.size(), MAX_HEADER_SIZE));
    if (buffer.size() < dlog_file::HEADER_SIZE || file.read(buffer.data(), buffer.size()) != buffer.size()) {
        return false;
    }
    auto parameters = std::make_unique<dlog_file::Parameters>();
    // (as it is if the file has no default Y axis)
    parameters->yAxis.unit = UNIT_UNKNOWN;
    dlog_file::Reader reader(buffer.data());
    dlog_file::RowLayout layout;
    if (!reader.readHeader() || reader.getDataOffset() > buffer.size() || !reader.readMetaFields(*parameters) ||
        !layout.init(*parameters)) {
        return false;
    }
    if (parameters->dataSize > 0 || parameters->finalDuration > 0) {
        return true;
    }
    // where the fields are: the same header again
    std::vector<uint8_t> header;
    dlog_file::Writer writer;
    if (!makeHeader(*parameters, header, writer) || header.size() != reader.getDataOffset()) {
        return false;
    }
    uint32_t numRows = (uint32_t)((file.size() - header.size()) / layout.getRowSize());
    double step = parameters->xAxis.step;
    std::vector<dlog_bookmarks::Bookmark> fileBookmarks;
    for (const auto &bookmark : bookmarks) {
        double row = floor(bookmark.time / step);
        if (row >= 0 && row < numRows) {
            fileBookmarks.push_back({ (uint32_t)row, bookmark.text });
        }
    }
    return finish(file, writer, numRows, layout.getRowSize(), numRows * step, step, fileBookmarks) &&
        file.close();
}

////////////////////////////////////////////////////////////////////////////////

bool isLive() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_isLive;
}

bool getLiveRecording(LiveRecording &recording) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_isLive) {
        return false;
    }
    recording.id = g_id;
    recording.parameters = g_parameters;
    recording.filePath = g_filePath;
    recording.dataOffset = g_dataOffset;
    return true;
}

bool getLiveRows(uint32_t id, uint32_t &numRows) {
    std::lock_guard<std::mutex> lock(g_mutex);
    numRows = g_numRows;
    return g_isLive && g_id == id;
}

bool readLiveRows(uint32_t id, uint32_t first, uint32_t count, uint8_t *rows) {
    std::lock_guard<std::mutex> lock(g_mutex);
    uint64_t start = g_dataOffset + (uint64_t)first * g_layout.getRowSize();
    if (g_id != id || first + count > g_numRows || start + BUFFER_SIZE < g_writer.getBufferIndex()) {
        return false;
    }
    size_t size = (size_t)count * g_layout.getRowSize();
    size_t offset = (size_t)(start % BUFFER_SIZE);
    size_t n = std::min(size, BUFFER_SIZE - offset);
    memcpy(rows, g_buffer + offset, n);
    memcpy(rows + n, g_buffer, size - n);
    return true;
}

std::string getLatestFilePath() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_filePath;
}

} // namespace recording_file
} // namespace eez
