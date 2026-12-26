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

// The SQLite database of the field history: everything except the samples
// (detail_file.h). Only the history thread uses it.

#include <math.h>
#include <stdint.h>

#include <map>
#include <string>
#include <vector>

#include <bb3/history/chunk_file.h>
#include <bb3/history/detail_parts.h>
#include <bb3/history/rule.h>

struct sqlite3;
struct sqlite3_stmt;

namespace eez {
namespace history {

struct Source {
    int64_t id = 0;
    // the name of its folder, unique: the module name and serial number
    std::string key;
    SourceInfo info;
};

struct Field {
    int64_t id = 0;
    int64_t sourceId = 0;
    FieldInfo info;
    // only in the results of getFields: the first and the end of the last second with samples in the files, UTC,
    // 0 if none
    int64_t firstTime = 0;
    int64_t lastTime = 0;
};

struct Event {
    double time = 0; // UTC, seconds since 1970
    int64_t sourceId = 0; // 0: none
    std::string sourceKey; // only in the results
    int slotIndex = -1; // -1: BB3+ itself
    int channelIndex = -1; // the module channel index, -1: none
    std::string type; // history.h EVENT_...
    // the module field the event is of and its value, empty and NAN: none
    std::string field;
    double value = NAN;
    std::string text;
};

// a file of the detail
struct DetailFile {
    int64_t sourceId = 0;
    // one of them: the samples of a rule or of a recording (0: none)
    std::string rule;
    // in the history folder
    std::string path;
    // UTC, seconds since 1970
    double from = 0;
    double to = 0;
    uint64_t size = 0;
    int64_t recordingId = 0;
    // for setFile, and in the results of getFieldFiles only the one that is asked for
    std::vector<DetailFileField> fields;
    // only in the results: the database has its fields
    bool areFieldsKnown = false;
};

enum RecordingState {
    // it waits for the trigger
    RECORDING_ARMED = 0,
    RECORDING_RUNNING = 1,
    RECORDING_DONE = 2,
    // by a power cut or a crash: the samples up to it
    RECORDING_INTERRUPTED = 3,
    // it is made of the history (saveRecording)
    RECORDING_SAVING = 4
};

// a column of a recording
struct RecordingColumn {
    int64_t fieldId = 0;
    // the bit of a bit field from 0, -1: all of the field
    int bit = -1;
    // only in the results
    std::string sourceKey;
    SourceInfo source;
    FieldInfo info;
};

// a recording (history.h)
struct Recording {
    int64_t id = 0;
    // can be empty
    std::string name;
    std::string comment;
    RecordingState state = RECORDING_ARMED;
    // UTC, seconds since 1970, 0: not started
    double from = 0;
    double to = 0;
    double triggerTime = 0;
    // the one asked for, seconds
    double period = 0;
    std::vector<RecordingColumn> columns;
    // the DLOG file made while it was recorded, in the storage of BB3+; empty: none
    std::string filePath;
    // of its files, only in the results
    uint64_t size = 0;
};

// a time range that is not deleted: from <= time < to
struct ProtectedRange {
    double from = 0;
    double to = 0;
    std::string text;
};

class Database {
public:
    enum OpenResult {
        OPEN_OK,
        // there was none, or it was damaged and there is no copy of it. The
        // sources and the fields can be made again from the sample files.
        OPEN_NEW,
        // it was damaged: this is its last copy (makeCopy), the sources and
        // the fields since then can be missing
        OPEN_RESTORED,
        // made by a newer BB3+, not opened
        OPEN_NEWER,
        // e.g. another BB3+ uses it, or the disk is full, not opened
        OPEN_FAILED
    };

    // the SQL that changes the database of the version i (user_version) to the
    // version i + 1, the last one makes the current version
    typedef std::vector<const char *> Migrations;
    static const Migrations MIGRATIONS;

    Database() = default;
    ~Database();
    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;

    // A damaged database is kept as <path>.damaged, the one before a migration
    // as <path>.v<version>.
    OpenResult open(const std::string &path, const Migrations &migrations = MIGRATIONS);
    void close();
    bool isOpen() const {
        return m_db != nullptr;
    }
    // the message of the last error
    const std::string &getError() const {
        return m_error;
    }

    // Copies the database to <path>.copy.
    bool makeCopy();
    // the seconds since the copy was made, -1 if there is none
    int64_t getCopyAge();

    bool begin();
    bool commit();
    void rollback();

    // Finds the source with the key or adds it, sets its id.
    bool addSource(Source &source);
    // Finds the field (FieldInfo::isSame) of the source or adds it, sets its id. The label, the color and the channel are changed to the new
    // ones.
    bool addField(Field &field);
    bool addEvent(const Event &event);

    bool getSources(std::vector<Source> &sources);
    // How the history of the module is shown (saved_view.h), empty: it is not known.
    bool getSourceView(const std::string &key, std::string &view);
    bool setSourceView(const std::string &key, const std::string &view);
    // In the order they were added. Of more fields with the same name (FieldInfo::isSame) the last recorded one, the others
    // are at the end.
    bool getFields(int64_t sourceId, std::vector<Field> &fields);
    // from <= time < to, the oldest first, count from the offset; from later than to:
    // to <= time < from, the newest first. Only of the types if they are given.
    bool getEvents(double from, double to, uint32_t count, uint32_t offset, std::vector<Event> &events,
                   const std::vector<std::string> &types = {});
    // When the rule started and stopped (only the time and the type), in the order of the time: with
    // from <= time <= to, the last one before them and the first one after them.
    bool getRuleEvents(int64_t sourceId, const std::string &rule, double from, double to, std::vector<Event> &events);
    // Deletes the events with from <= time < to, of the source or (0) all.
    bool deleteEvents(double from, double to, int64_t sourceId);
    // the last added event of one of the two types, false if none
    bool getLastEvent(const char *type1, const char *type2, Event &event);
    // the value of the last added event of the type of the field, NAN if none
    double getLastValue(int64_t sourceId, const char *type, const std::string &field);

    // the source with its fields, events, rules and detail files
    bool deleteSource(int64_t sourceId);

    // in the order they were added; a rule with the same name is replaced
    // the rules of the module (setDefaultRules) with the changes of the user
    bool getRules(int64_t sourceId, std::vector<Rule> &rules);
    bool setRule(int64_t sourceId, const Rule &rule);
    // The rules the module gives, instead of the ones it gave before.
    bool setDefaultRules(int64_t sourceId, const std::vector<Rule> &rules);
    // Only the rules of the module, without the changes of the user. isChanged: there were some.
    bool restoreDefaultRules(int64_t sourceId, bool &isChanged);
    // false also if there is no such rule
    bool deleteRule(int64_t sourceId, const std::string &name);

    // Adds the file or changes its time, size and fields.
    bool setFile(const DetailFile &file);
    bool deleteFile(const std::string &path);
    // of the source (0: all) with samples in from <= time < to, the oldest first
    // (from < to), also the ones of the recordings
    bool getFiles(int64_t sourceId, double from, double to, std::vector<DetailFile> &files);
    // The same of the files that have the field, in the order of the time of the field.
    bool getFieldFiles(int64_t sourceId, const FieldInfo &info, double from, double to, std::vector<DetailFile> &files);
    bool getRecordingFiles(int64_t recordingId, std::vector<DetailFile> &files);

    // Adds the recording with its columns: sets its id, or takes the given one (not 0).
    bool addRecording(Recording &recording);
    // Changes all but its columns.
    bool setRecording(const Recording &recording);
    // Also its files in the database. False also if there is no such recording.
    bool deleteRecording(int64_t id);
    // No recording has this DLOG file any more.
    bool clearRecordingFile(const std::string &filePath);
    // The DLOG file, or the folder with them, has another path.
    bool moveRecordingFiles(const std::string &from, const std::string &to);
    // How the recording is shown (saved_view.h), empty: it is not known.
    bool getRecordingView(int64_t id, std::string &view);
    bool setRecordingView(int64_t id, const std::string &view);
    // the newest first, or the one with the id (0: all)
    bool getRecordings(std::vector<Recording> &recordings, int64_t id = 0);
    // A recording has a field of the source.
    bool hasRecordings(int64_t sourceId);

    bool getProtectedRanges(std::vector<ProtectedRange> &ranges);
    bool addProtectedRange(const ProtectedRange &range);
    // false also if there is no such range
    bool deleteProtectedRange(double from, double to);

    // the default if it was not set
    double getSetting(const char *name, double defaultValue);
    bool setSetting(const char *name, double value);

private:
    sqlite3 *m_db = nullptr;
    std::string m_path;
    std::string m_error;
    std::map<const char *, sqlite3_stmt *> m_statements;

    enum CheckResult { CHECK_OK, CHECK_DAMAGED, CHECK_FAILED };
    CheckResult openFile(const std::string &path, int &version);
    bool exec(const char *sql);
    bool migrate(int version, const Migrations &migrations);
    // the prepared statement of the SQL (a string constant), nullptr on error
    sqlite3_stmt *prepare(const char *sql);
    bool step(sqlite3_stmt *statement);
    // runs a statement without parameters but the integer ?1
    bool run(const char *sql, int64_t id);
    bool readRules(const char *sql, int64_t sourceId, std::vector<Rule> &rules);
    bool writeRule(const char *sql, int64_t sourceId, const Rule &rule);
    bool writeFile(const DetailFile &file);
    bool readFiles(sqlite3_stmt *statement, std::vector<DetailFile> &files);
    bool readColumns(Recording &recording);
    bool copyTo(const std::string &path);
    bool setError();
};

} // namespace history
} // namespace eez
