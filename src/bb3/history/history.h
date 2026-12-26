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

/* The field history

What the sampled fields of the modules and of BB3+ itself did, kept over restarts:
the detail, the samples of the fields while their rules (rule.h) say so, and the
events around it (outputs, bookmarks, errors, ...). A field without a rule is not
recorded. It is in the folder history of the BB3+ data folder:

    history.db                      everything but the samples (database.h)
    samples/<source>/detail/...     the detail (detail_file.h)
    samples/<source>/recordings/... the samples of the recordings, the same format

The oldest is deleted when the history is over its limits (retention.h).

A source is a module, by its type and serial number: its history goes with it to
another slot. The history thread does all the file work, the control thread only
copies the readings (field_recorder.h).
*/

#include <math.h>
#include <stdint.h>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <bb3/history/database.h>
#include <bb3/history/samples.h>
#include <bb3/history/record.h>

namespace eez {
namespace dlog_file {
struct Parameters;
}

namespace history {

// Source::key of BB3+ itself
static const char *const BB3_SOURCE_KEY = "bb3";

// The number of the pin of a bit (0 is the first) of a bit field.
int getPinNumber(const std::string &sourceKey, const FieldInfo &info, int bit);

// the types of the events, as in the database and in SENSe:HISTory:EVENts?

// BB3+ started, the text tells if it was not shut down before (a power cut, a
// crash), and it was shut down
static const char *const EVENT_STARTED = "STARTED";
static const char *const EVENT_STOPPED = "STOPPED";
// the module can be used (the text: its firmware version) and it can't
static const char *const EVENT_MODULE_STARTED = "MODULE_STARTED";
static const char *const EVENT_MODULE_STOPPED = "MODULE_STOPPED";
static const char *const EVENT_OUTPUT_ON = "OUTPUT_ON";
static const char *const EVENT_OUTPUT_OFF = "OUTPUT_OFF";
// a protection or a fault of the channel, the text tells which one
static const char *const EVENT_TRIP = "TRIP";
// the detail of a rule is recorded, or no longer; the text: the rule and why
static const char *const EVENT_DETAIL_STARTED = "DETAIL_STARTED";
static const char *const EVENT_DETAIL_STOPPED = "DETAIL_STOPPED";
// The changes of a set value (BB3_FIELD_FLAG_SET_VALUE): the field and the new
// value. A value that goes on changing has fewer of them (set_value_changes.h),
// the text then tells how many are left out. The first value of a field is one
// too.
static const char *const EVENT_SET_VALUE = "SET_VALUE";
// Readings of the field are missing, the value: seconds, the text: why. At most
// one for each 10 s, with all of them.
static const char *const EVENT_SAMPLES_LOST = "SAMPLES_LOST";
static const char *const EVENT_BOOKMARK = "BOOKMARK";
// a recording, its first and its last sample; the text: its name, the value: its id
static const char *const EVENT_RECORDING_STARTED = "RECORDING_STARTED";
static const char *const EVENT_RECORDING_STOPPED = "RECORDING_STOPPED";
// the clock was changed, the text is the change in seconds; the time of the
// event is the new one
static const char *const EVENT_CLOCK = "CLOCK";
// an error or a warning of the event queue (event_queue.h)
static const char *const EVENT_ERROR = "ERROR";
static const char *const EVENT_WARNING = "WARNING";

// It is not off (RESULT_OFF). Any thread, it doesn't wait.
bool isOn();

// at boot
void init();
// The control thread, at the end of the shutdown: writes everything, waits for
// it (not for ever).
void shutdown();

// Any thread, returns at once. slotIndex -1: BB3+ itself, channelIndex is the
// module channel index, -1: none. time NAN: now. False if the history is off.
bool addEvent(const char *type, int slotIndex = -1, int channelIndex = -1, const char *text = "", double time = NAN);
// UTC, seconds since 1970: the time of an event added now
double getTime();

// The value of the module field was received or set, any thread: the rules can
// depend on it, and the changes of a set value are events.
void onModuleField(int slotIndex, int fieldIndex);

// Reading and changing, any thread but the control and the GUI thread: it waits for the
// history thread. What is recorded but not yet in the files is included.
//
// The control and the GUI thread call the functions below in a job (post), where they
// don't wait.

// Runs the job in the history thread, any thread. A job with the same key that has not
// started yet is dropped, with the key empty all of them run. False if the history is off;
// a job is also dropped if BB3+ is shut down meanwhile.
bool post(const std::string &key, std::function<void()> job);

enum Result {
    RESULT_OK,
    // the history is off (e.g. the database can't be opened) or didn't answer
    RESULT_OFF,
    RESULT_NOT_FOUND,
    // the files or the database can't be read or changed
    RESULT_FILE_ERROR,
    // a part of the range is protected
    RESULT_PROTECTED,
    // an export is not finished yet
    RESULT_BUSY,
    // the exported file would be too big, or for the free space of the disk
    RESULT_TOO_BIG,
    RESULT_DISK_FULL
};

struct CatalogEntry {
    Source source;
    Field field;
    // the source is recorded now (its module is in the slot), -1: BB3+ itself
    bool isInUse = false;
    int slotIndex = -1;
};
// the fields of all the sources
Result getCatalog(std::vector<CatalogEntry> &catalog);
// Only the fields of the modules in the slots, without the database: for a live analysis when
// the history is off. Any thread, it doesn't wait. The ids are not the ones of the database.
std::vector<CatalogEntry> getFieldsInUse();
// How the history of the module is shown when it is opened from its slot view (saved_view.h), empty: it is
// not known.
Result getSourceView(const std::string &sourceKey, std::string &view);
// Any thread, it doesn't wait.
void setSourceView(const std::string &sourceKey, const std::string &view);

static const uint32_t MAX_DATA_POINTS = 10000;

// At most maxPoints (1 - MAX_DATA_POINTS) points of the time range, in the order
// of their time, only the ones that have valid readings. They are the samples of the
// detail, or are made of more of them if these are too many. Where more rules have
// recorded the field they are of the fastest one, or of a slower one if its samples are
// short enough for the points and have the minimum and the maximum of the readings.
// The field is the last recorded one with the name.
Result getData(const std::string &sourceKey, const std::string &fieldName, double from, double to, uint32_t maxPoints,
               std::vector<DataPoint> &data);
// Makes the range longer, by whole periods, for the lines from the samples in it to the ones out of it (before,
// after): to the last sample that has its middle before the range and the first one that has it after the range,
// or a sample further.
// For points of the period: the range stays as it is where the samples are shorter or there are none.
Result extendToSamples(const std::string &sourceKey, const std::string &fieldName, double period, bool before, bool after, TimeRange &range);

static const uint32_t MAX_REQUEST_POINTS = 1000000;

// As getData, but it doesn't wait, so any thread: onData is called in the history
// thread. At most MAX_REQUEST_POINTS points. False if the history is off, then onData is
// not called; it is not called either if BB3+ is shut down meanwhile.
typedef std::function<void(Result result, const std::vector<DataPoint> &data)> OnData;
bool requestData(const std::string &sourceKey, const std::string &fieldName, double from, double to, uint32_t maxPoints,
                 OnData onData);
// The same of the samples of the recording (getRecordingData).
bool requestRecordingData(int64_t id, const std::string &sourceKey, const std::string &fieldName, double from, double to,
                          uint32_t maxPoints, OnData onData);

struct Statistics {
    // NAN if there are no valid readings
    float min = NAN;
    float max = NAN;
    // the unit of the field * seconds, e.g. Ws of the power or As of the current
    double integral = 0;
    // seconds with valid readings: less than the range if some are missing
    double time = 0;

    double getMean() const {
        return time > 0 ? integral / time : NAN;
    }
    void add(const Record &record) {
        if (record.validTime > 0) {
            min = fminf(min, record.min);
            max = fmaxf(max, record.max);
            integral += (double)record.avg * record.validTime;
            time += record.validTime;
        }
    }
};
// Of the samples of the detail that have their middle in the range (from and to included).
// RESULT_NOT_FOUND also for a bit field.
Result getStatistics(const std::string &sourceKey, const std::string &fieldName, double from, double to, Statistics &statistics);

// For the spectrum: the samples of the detail that have their middle in the range (from and to included), in the longest
// part of it without a gap, the newest maxCount of them. RESULT_NOT_FOUND also for a
// bit field.
Result getSamples(const std::string &sourceKey, const std::string &fieldName, double from, double to, uint32_t maxCount,
                  Samples &samples);

// For the measurements: all of these samples, also the ones before and after a gap, the newest MAX_MEASURED_SAMPLES of
// them. They are read later, in the thread that uses the reader.
static const uint64_t MAX_MEASURED_SAMPLES = 100'000'000;
Result openSamples(const std::string &sourceKey, const std::string &fieldName, double from, double to,
                   std::shared_ptr<analysis::SampleReader> &reader);

// What a cursor at the time shows: the sample of the detail that is there, EMPTY_RECORD if there is none.
Result getSampleAt(const std::string &sourceKey, const std::string &fieldName, double time, DataPoint &point);

// from <= time < to, the oldest first; from later than to: to <= time < from, the newest
// first. Only of the types (EVENT_...) if they are given.
Result getEvents(double from, double to, uint32_t count, uint32_t offset, std::vector<Event> &events,
                 const std::vector<std::string> &types = {});

// Where there is detail of a field of the sources, in the order of the time.
Result getDetailRanges(const std::vector<std::string> &sourceKeys, double from, double to, std::vector<TimeRange> &ranges);

// The export of a time range to a DLOG file (dlog_export.h). Only one at a time.
struct ExportParameters {
    double from = 0;
    double to = 0;
    // in the storage of BB3+ (storage.h), an existing file is replaced
    std::string filePath;
    // of the rows, 0: the shortest one of the samples in the range
    double period = 0;
    // the keys of the sources and the names of the fields
    std::vector<std::pair<std::string, std::string>> fields;
    // not 0: all of the recording, instead of the range and the fields
    int64_t recordingId = 0;
};
enum ExportState {
    EXPORT_NONE,
    EXPORT_RUNNING,
    EXPORT_DONE,
    // the file was deleted
    EXPORT_FAILED,
    EXPORT_ABORTED
};
struct ExportStatus {
    ExportState state = EXPORT_NONE;
    double progress = 0; // 0 - 1
    double period = 0; // of the rows
    std::string filePath;
};
// Starts it, the history thread writes the file.
Result startExport(const ExportParameters &parameters);
Result abortExport();
// of the last one
Result getExportStatus(ExportStatus &status);

// The rules of the detail. RESULT_NOT_FOUND: no such source, field or rule.
Result getRules(const std::string &sourceKey, std::vector<Rule> &rules);
// Adds the rule or replaces the one with its name.
Result setRule(const std::string &sourceKey, const Rule &rule);
// What it recorded stays, until the limits of the disk.
Result deleteRule(const std::string &sourceKey, const std::string &name);
// Only the rules the module gives, as before the user changed anything.
Result restoreDefaultRules(const std::string &sourceKey);
// The rules of all the sources and the limits of the disk (Limits).
Result restoreDefaultSettings();

// The recordings: samples the user records on purpose, next to the rules and with an own period.
// They are kept until the user deletes them, and are not a part of the limits of the history.

struct RecordingParameters {
    std::string name;
    std::string comment;
    // seconds
    double period = 0;
    // the time before the trigger and after it
    double before = 0;
    double duration = 0;
    // it starts at once, otherwise it waits for triggerRecording
    bool isImmediate = true;
    // The columns: a sampled or a product field of the module in the slot (-1: of BB3+ itself), or
    // a bit of it (-1: all of the field).
    struct Column {
        int slotIndex;
        int fieldIndex;
        int bit;
    };
    std::vector<Column> columns;
    // The DLOG file made along, in the storage of BB3+; empty: none. An existing one is replaced. The samples
    // of the recording are then kept only for some days.
    std::string filePath;
};
// Only one at a time (RESULT_BUSY). RESULT_NOT_FOUND: there is no such field, RESULT_TOO_BIG: the
// time before the trigger needs too much memory, RESULT_FILE_ERROR: also if the DLOG file can't be made.
Result startRecording(const RecordingParameters &parameters, int64_t &id);
// Any thread, returns at once. The trigger is now.
void triggerRecording();
// Any thread, returns at once. It ends now, or is deleted if it has not started.
void endRecording();
// endRecording, and waits until its last samples are written. RESULT_OK also if there is none.
Result stopRecording();
// Any thread, it doesn't wait. Active: armed or running, until its last sample and its DLOG file are written.
bool isRecordingActive();
bool isRecordingArmed();
bool isRecordingRunning();

// Any thread, a file or a folder of the storage was moved or deleted.
void onFileMoved(const char *from, const char *to);
void onFileDeleted();

// the newest first
Result getRecordings(std::vector<Recording> &recordings);
// Of one that runs Recording::to is the end of the samples that can be read now.
Result getRecording(int64_t id, Recording &recording);
// The names, the units and the colors of its columns and its axis, as its DLOG file would have them. A column
// of a whole bit field has the ones of the first bit.
Result getRecordingParameters(int64_t id, std::shared_ptr<const dlog_file::Parameters> &parameters);
// The recording that runs or the last one that did, 0 if there is none since BB3+ was started. Any thread,
// it doesn't wait.
int64_t getLatestRecording();
Result setRecordingName(int64_t id, const std::string &name);
Result setRecordingComment(int64_t id, const std::string &comment);
// How the recording is shown (saved_view.h), empty: it is not known. If it has a DLOG file, what is in the
// file counts (dlog_view.h).
Result getRecordingView(int64_t id, std::string &view);
// Any thread, it doesn't wait. It is not written into the DLOG file.
void setRecordingView(int64_t id, const std::string &view);
// The view as the edits of a DLOG file with the columns of getRecordingParameters: of its DLOG file if it has
// one. No fields: it is not known.
Result getRecordingEditFields(int64_t id, std::string &fields);
// RESULT_BUSY: it is not finished
Result deleteRecording(int64_t id);
// As getData, of the samples of the recording.
Result getRecordingData(int64_t id, const std::string &sourceKey, const std::string &fieldName, double from, double to, uint32_t maxPoints,
                        std::vector<DataPoint> &data);
Result extendToRecordingSamples(int64_t id, const std::string &sourceKey, const std::string &fieldName, double period, bool before, bool after,
                                TimeRange &range);
// As getStatistics, getSamples, openSamples (without a limit, their times are given from the origin on) and getSampleAt, of
// the samples of the recording.
Result getRecordingStatistics(int64_t id, const std::string &sourceKey, const std::string &fieldName, double from, double to,
                              Statistics &statistics);
Result getRecordingSamples(int64_t id, const std::string &sourceKey, const std::string &fieldName, double from, double to, uint32_t maxCount,
                           Samples &samples);
Result openRecordingSamples(int64_t id, const std::string &sourceKey, const std::string &fieldName, double from, double to,
                            std::shared_ptr<analysis::SampleReader> &reader, double origin = 0);
Result getRecordingSampleAt(int64_t id, const std::string &sourceKey, const std::string &fieldName, double time, DataPoint &point);

// Makes a recording of a part of the history: what is there of the fields (the keys of the sources and
// the names of the fields), the samples of the detail. Returns before it is finished (RECORDING_SAVING). Only one at a time.
struct SaveParameters {
    std::string name;
    double from = 0;
    double to = 0;
    std::vector<std::pair<std::string, std::string>> fields;
};
Result saveRecording(const SaveParameters &parameters, int64_t &id);

// The time ranges that are never deleted.
Result getProtectedRanges(std::vector<ProtectedRange> &ranges);
Result addProtectedRange(const ProtectedRange &range);
Result deleteProtectedRange(double from, double to);

// Deletes the detail and the events with from <= time < to, of the source or of all (empty). A source without anything left that is
// not in use is deleted too.
Result deleteRange(double from, double to, const std::string &sourceKey);

// the limits, percents of the disk
struct Limits {
#if defined(__EMSCRIPTEN__)
    // the disk is only for the history (WEB_DISK_SIZE)
    double maxSize = 100;
#else
    double maxSize = 20; // of the history
#endif
    double minFree = 10; // of the free space
};
struct Usage {
    Limits limits;
    uint64_t size = 0; // of the history without the recordings, bytes
    uint64_t recordingsSize = 0;
    uint64_t freeSpace = 0;
    uint64_t diskSize = 0;
    // bytes, by the key of the source: all of it, and the detail by the name of its rule
    struct SourceSize {
        uint64_t size = 0;
        std::map<std::string, uint64_t> rules;
        // Only of a source that is recorded now: what the detail of each rule needs if it is
        // recorded all the time (INFINITY: no limit), with the inputs of the module that are on now.
        struct RuleEstimate {
            double size = 0;
            // it is recorded all the time only if its condition is always true
            bool isConditional = false;
        };
        std::map<std::string, RuleEstimate> estimates;
    };
    std::map<std::string, SourceSize> sources;
};
Result getUsage(Usage &usage);
Result setLimits(const Limits &limits);

} // namespace history
} // namespace eez
