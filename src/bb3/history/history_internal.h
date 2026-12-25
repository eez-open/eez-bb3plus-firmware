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

#pragma once

// Shared by history.cpp and recordings.cpp, only in the history thread unless told otherwise.

#include <math.h>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <bb3/history/database.h>
#include <bb3/history/detail_parts.h>
#include <bb3/history/detail_recorder.h>
#include <bb3/history/detail_writer.h>
#include <bb3/history/dlog_export.h>
#include <bb3/history/field_recorder.h>
#include <bb3/history/history.h>
#include <bb3/history/multiplier.h>
#include <bb3/history/set_value_changes.h>
#include <bb3/history/summary_file.h>
#include <bb3/module/module.h>

namespace eez {
namespace history {

// A follower asks for the readings of at least this period, so a change of the
// YT rate of the module (at least FieldStreams::YT_PERIOD_MIN) doesn't restart
// the stream.
static const float FOLLOWER_PERIOD = modules::FieldStreams::YT_PERIOD_MIN;

// a new detail file, sooner if the rule keeps only a little: whole files are
// deleted
static const double MAX_DETAIL_FILE_TIME = 3600;
#if defined(__EMSCRIPTEN__)
static const uint64_t MAX_DETAIL_FILE_SIZE = 4 * 1024 * 1024;
#else
static const uint64_t MAX_DETAIL_FILE_SIZE = 64 * 1024 * 1024;
#endif

// MIN_FREE_SPACE: without this much free space on the disk nothing is written
#if defined(__EMSCRIPTEN__)
// The web simulator keeps its files in the memory of the page and in the browser:
// all of the history, with the recordings, has a disk of this size.
static const uint64_t WEB_DISK_SIZE = 100 * 1024 * 1024;
static const uint64_t MIN_FREE_SPACE = 4 * 1024 * 1024;
#else
static const uint64_t MIN_FREE_SPACE = 256 * 1024 * 1024;
#endif

static const auto READ_TIMEOUT = std::chrono::seconds(20);

////////////////////////////////////////////////////////////////////////////////

struct FieldRecording {
    Field field;
    int fieldIndex = 0;
    // It is a follower of the stream, so it isn't freed while it can be called.
    // nullptr: a product field.
    std::shared_ptr<FieldRecorder> recorder;
    // a product field: the indexes of its two fields in SourceRecording::fields
    int productFields[2] = { -1, -1 };
    std::unique_ptr<Multiplier> multiplier;
    SummaryMaker summary{false};
    // it is a field of a product field, which needs its readings
    bool isProductField = false;
    // the levels after the first
    Rollup rollups[NUM_LEVELS];
    // not written yet
    std::vector<TimedRecord> pending[NUM_LEVELS];
    // of the follower
    float period = FOLLOWER_PERIOD;
    float lockedPeriod = 0;
};

// a set value of the module
struct SetValue {
    std::string name;
    int channelIndex;
    // their times are monotonic
    SetValueChanges changes;
};

// The detail of a rule that is recorded.
struct RuleRecording {
    std::unique_ptr<DetailRecorder> recorder;
    // for each field of the recorder: its index in SourceRecording::fields
    std::vector<int> fields;
    // for each term of the condition: the index in SourceRecording::fields of a
    // sampled field, or -1 and the index of the module field
    struct Term {
        int index;
        int fieldIndex;
    };
    std::vector<Term> terms;
    std::unique_ptr<DetailWriter> writer;
};

struct SourceRecording {
    Source source;
    int slotIndex = -1;
    // nullptr: no sampled fields
    modules::FieldStreams *streams = nullptr;
    // EVENT_MODULE_STARTED was the last one
    bool running = false;
    std::vector<FieldRecording> fields;
    SummaryWriter writers[NUM_LEVELS];
    int64_t days[NUM_LEVELS] = {};
    std::vector<std::unique_ptr<RuleRecording>> rules;
    // by the index of the module field
    std::map<int, SetValue> setValues;
};

extern Database g_database;
extern std::string g_folder;
// BB3+ itself, then the slots
extern std::unique_ptr<SourceRecording> g_sources[1 + NUM_SLOTS];

// Any thread, false if the history is off.
bool queueEvent(double time, const char *type, int slotIndex, int channelIndex, const std::string &text, const std::string &field = "",
                double value = NAN);
// for the event queue
void reportError(const std::string &message);
// The first error after a write without one is reported.
void onWriteResult(bool ok, const char *what);
void removeFile(const std::string &path);
// The size of the disk of the history and what is free on it, false if it isn't known.
bool getDiskSpace(uint64_t &size, uint64_t &free);

// The queued events to the database.
void writeEvents();
// The bookmarks with from <= time < to, in the order of their time.
bool getBookmarks(double from, double to, std::vector<Event> &bookmarks);

Result findSource(const std::string &key, Source &source);
// the last recorded field of the source with the name
Result findField(const std::string &sourceKey, const std::string &fieldName, Source &source, FieldInfo &info);
// nullptr if the source is not recorded now
SourceRecording *findRecording(int64_t sourceId);
// the index in SourceRecording::fields, -1 if there is none
int findField(const SourceRecording &recording, const FieldInfo &info);

// The streams of the source as fast as its rules and the recording need them.
void updateFollowers(SourceRecording &recording);

// The name of the module, and where the field is now if its source is recorded.
void setExportField(DlogExport::ExportField &field, const Source &source);

// Writes the samples to the file, and to the disk if isSync, and the file to the database.
bool storeFile(DetailWriter &writer, bool isSync);
// The file of the writer can be read. Returns the samples of the field that are not in it yet, nullptr: none.
// They are not written now: the file would be in very small parts if it is read often.
std::shared_ptr<const UnwrittenSamples> makeReadable(DetailWriter &writer, const FieldInfo &info);
// Writes the samples of the source to their files, so they can be read.
void flushDetail(const Source &source);
// Where to read the samples of the field with from <= time < to, the ones that are in the files.
bool getDetailParts(const Source &source, const FieldInfo &info, double from, double to, std::vector<DetailPart> &parts);
// The samples of the parts, or if they are more than maxPoints the same as points of an equal
// length.
void readPartPoints(const std::vector<DetailPart> &parts, const FieldInfo &info, double from, double to, uint32_t maxPoints,
                    std::vector<DataPoint> &data);
// The points of the summary with from <= time < to.
void readSummary(const Source &source, const FieldInfo &info, int64_t from, int64_t to, uint32_t maxPoints, std::vector<DataPoint> &data);

////////////////////////////////////////////////////////////////////////////////
// The recordings (recordings.cpp)

// The database after BB3+ started, its files are already right. found: the recordings that have files
// but are not in the database, with their columns. False on a database error.
bool checkRecordings(std::map<int64_t, Recording> &found);
// Deletes its files and the recording, in the database too.
bool removeRecording(int64_t id);
// The readings of the source since the last tick, by the index of the field.
void addRecordingReadings(const SourceRecording &source, const std::vector<std::vector<Block>> &readings);
// An event EVENT_BOOKMARK was added.
void addRecordingBookmark(const Event &event);
// Every tick, after the readings.
void updateRecording();
// Everything to the disk.
void writeRecording();
// BB3+ is shut down.
void finishRecording();
// The samples of the source to the files.
void flushRecording(int64_t sourceId);
// The same without writing them (makeReadable), the samples are added to unwritten.
void makeRecordingReadable(int64_t sourceId, const FieldInfo &info, std::vector<UnwrittenRun> &unwritten);
// The time of the samples of the source it has now.
void addRecordingTimeRange(int64_t sourceId, std::vector<TimeRange> &ranges);
// What the recording needs of the streams of the source, by the index of the field: the period
// (0: nothing). A product field needs its two fields.
std::vector<double> getRecordingPeriods(const SourceRecording &source);

// The recordings whose DLOG file is gone, or that don't need their samples any more.
void checkRecordingFiles();

// A step of saveRecording, if there is one.
bool isSaving();
void updateSaving();

// For an export: the recording, once it is finished, and the source of each of its columns.
Result getRecordingExport(int64_t id, Recording &recording, std::vector<Source> &sources);
// The file with all of the recording is finished: it is shown as the recording, with its comment and bookmarks.
void copyRecordingEdits(int64_t id, const DlogExport &exported);
// The files of the recording with the samples of the source, in the order of their time.
bool getRecordingParts(int64_t id, const Source &source, double from, double to, std::vector<DetailPart> &parts);
// The samples with from <= time < to, of a bit field the OR of the readings. Without the numbers of the
// readings.
bool readRecordingSamples(int64_t id, const Source &source, const FieldInfo &info, double from, double to, std::vector<Block> &blocks);
Result readRecordingPoints(int64_t id, const Source &source, const FieldInfo &info, double from, double to, uint32_t maxPoints,
                           std::vector<DataPoint> &data);

////////////////////////////////////////////////////////////////////////////////

bool isHistoryThread();

// Runs the function in the history thread and waits for it. The output is
// in a shared T: the thread can still use it after the timeout.
template <typename T>
Result read(std::function<Result(T &)> function, T &output) {
    if (isHistoryThread()) {
        return function(output);
    }

    struct State {
        std::mutex mutex;
        std::condition_variable done;
        bool finished = false;
        Result result = RESULT_OFF;
        T output;

        void finish() {
            std::lock_guard<std::mutex> lock(mutex);
            finished = true;
            done.notify_all();
        }
    };
    // finished also when the job is dropped without running
    struct Finisher {
        std::shared_ptr<State> state;
        ~Finisher() {
            state->finish();
        }
    };

    auto state = std::make_shared<State>();
    {
        auto finisher = std::make_shared<Finisher>();
        finisher->state = state;
        if (!post("", [finisher, function] { finisher->state->result = function(finisher->state->output); })) {
            return RESULT_OFF;
        }
    }

    std::unique_lock<std::mutex> lock(state->mutex);
    if (!state->done.wait_for(lock, READ_TIMEOUT, [&] { return state->finished; })) {
        return RESULT_OFF;
    }
    output = std::move(state->output);
    return state->result;
}

// Runs the function without an output in the history thread.
inline Result change(const std::function<Result()> &function) {
    bool unused = false;
    return read<bool>([function](bool &) { return function(); }, unused);
}

} // namespace history
} // namespace eez
