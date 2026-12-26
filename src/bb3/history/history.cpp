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

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <system_error>
#include <thread>

#ifdef EEZ_PLATFORM_CM5_RASPI
#include <pthread.h>
#endif

#include <eez/core/util.h>

#include <bb3/bb3_fields.h>
#include <bb3/debug_log.h>
#include <bb3/dlog/dlog_parameters.h>
#include <bb3/event_queue.h>
#include <bb3/firmware.h>
#include <bb3/history/detail_file.h>
#include <bb3/history/history.h>
#include <bb3/history/history_internal.h>
#include <bb3/history/retention.h>
#include <bb3/job_queue.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/module/module.h>
#include <bb3/platform/platform.h>
#include <bb3/system.h>

namespace eez {
namespace history {

namespace fs = std::filesystem;

// seconds
static const double TICK_PERIOD = 0.1;
static const double UPDATE_PERIOD = 1;
static const double WRITE_PERIOD = 10;
// the sync pulses that give the time of the readings, and the first ones after
// a stream was started, until its real period is known (at most MAX_FIRST_SYNCS)
static const double SYNC_PERIOD = 10;
// during a recording (updateSync is called every second)
static const double RECORDING_SYNC_PERIOD = 0.9;
static const double FIRST_SYNC_PERIOD = 2;
static const int MAX_FIRST_SYNCS = 5;
// The clock is adjusted a bit all the time (NTP), it is followed in steps.
static const double CLOCK_STEP = 0.2;
// a bigger step is an event
static const double CLOCK_EVENT_STEP = 1;
static const int64_t COPY_AGE = SECONDS_PER_DAY;

static const auto SHUTDOWN_TIMEOUT = std::chrono::seconds(5);

static const size_t MAX_QUEUED_EVENTS = 10000;
static const size_t MAX_QUEUED_FIELD_VALUES = 10000;

static const uint32_t EVENTS_PAGE = 1000;

#if defined(__EMSCRIPTEN__)
// its disk is small
static const double RETENTION_PERIOD = 10;
#else
static const double RETENTION_PERIOD = 60;
#endif

static const double MIN_DETAIL_FILE_TIME = 60;
static const uint64_t MIN_DETAIL_FILE_SIZE = 64 * 1024;
static const int DETAIL_FILES_PER_LIMIT = 8;
// a shorter part of a second without samples is not read from the summary
static const double MIN_SUMMARY_PART = 0.03;
// getStatistics: a longer range is read from the summary
static const double MAX_DETAIL_STATISTICS_TIME = 60;

////////////////////////////////////////////////////////////////////////////////
// Shared by the threads

static std::mutex g_mutex;
static std::condition_variable g_wakeUp;
static std::condition_variable g_ended;
// the thread runs and the history isn't off
static bool g_on;
static std::atomic<bool> g_stop;
static bool g_threadEnded = true;
static std::vector<Event> g_events;
static JobQueue g_jobs;
static std::atomic<std::thread::id> g_threadId;

// the module fields the conditions of the rules need and the set values, and
// their new values
struct FieldValue {
    int slotIndex;
    int fieldIndex;
    double time;
    float value;
};
static std::mutex g_fieldsMutex;
static std::atomic<bool> g_watching[NUM_SLOTS];
static std::set<int> g_watchedFields[NUM_SLOTS];
static std::vector<FieldValue> g_fieldValues;

////////////////////////////////////////////////////////////////////////////////
// The history thread only

Database g_database;
std::string g_folder;
static double g_startTime;
std::unique_ptr<SourceRecording> g_sources[1 + NUM_SLOTS];
// recorders of the reloaded modules: the thread that reloaded the module can
// still be in onFieldStreamLost
static std::vector<std::shared_ptr<FieldRecorder>> g_lostRecorders;
// the last write failed, it is reported once
static bool g_writeFailed;
// the history is over its limits and nothing more can be deleted: no detail
static bool g_detailOff;
static bool g_diskFull;
static bool g_retentionNeeded;

// the export that is running
static std::unique_ptr<DlogExport> g_export;
static double g_exportStart;
static double g_exportEnd;
static int64_t g_exportedRecordingId;
static ExportStatus g_exportStatus;
// for the event queue, once BB3+ is booted
static std::string g_errorMessage;

static std::string getSummaryFolder(const std::string &key) {
    return g_folder + "/samples/" + key + "/summary";
}

double getMonotonicTime() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static double getUtcTime() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

void reportError(const std::string &message) {
    DebugLogError(debug_log::LEVEL_BASIC, "history", "%s", message.c_str());
    g_errorMessage = message;
}

bool queueEvent(double time, const char *type, int slotIndex, int channelIndex, const std::string &text, const std::string &field,
                double value) {
    Event event;
    event.time = time;
    event.slotIndex = slotIndex >= 0 && slotIndex < NUM_SLOTS ? slotIndex : -1;
    event.channelIndex = channelIndex;
    event.type = type;
    event.text = text;
    event.field = field;
    event.value = value;

    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on || g_events.size() >= MAX_QUEUED_EVENTS) {
        return false;
    }
    g_events.push_back(std::move(event));
    return true;
}

void onWriteResult(bool ok, const char *what) {
    if (!ok && !g_writeFailed) {
        reportError(what);
    }
    g_writeFailed = !ok;
}

////////////////////////////////////////////////////////////////////////////////
// Writing

// Takes the finished records of the recorders.
static void moveRecords(SourceRecording &recording, bool all = false) {
    double now = getMonotonicTime();
    std::vector<TimedRecord> records;
    for (auto &field : recording.fields) {
        records.clear();
        if (field.recorder) {
            field.recorder->takeRecords(records, now, all);
        } else {
            field.summary.takeRecords(records, now, all);
        }
        TimedRecord finished;
        for (const auto &record : records) {
            field.pending[0].push_back(record);
            for (int level = 1; level < NUM_LEVELS; level++) {
                if (field.rollups[level].add(record, finished)) {
                    field.pending[level].push_back(finished);
                }
            }
        }
        for (int level = 1; all && level < NUM_LEVELS; level++) {
            if (field.rollups[level].take(finished)) {
                field.pending[level].push_back(finished);
            }
        }
    }
}

// Writes the records of the day: consecutive ones together.
static bool writeRecords(SummaryWriter &writer, const FieldInfo &field, const std::vector<TimedRecord> &pending, int64_t day,
                         uint32_t period) {
    std::vector<Record> records;
    int64_t time = 0;
    bool ok = true;
    auto writeRun = [&] {
        if (!records.empty()) {
            ok = writer.write(field, time, records.data(), (uint32_t)records.size()) && ok;
            records.clear();
        }
    };
    for (const auto &record : pending) {
        if (floorTime(record.time, SECONDS_PER_DAY) != day) {
            continue;
        }
        if (record.time != time + (int64_t)records.size() * period) {
            writeRun();
        }
        if (records.empty()) {
            time = record.time;
        }
        records.push_back(record.record);
    }
    writeRun();
    return ok;
}

// Writes the pending records to the disk. If it fails they are lost: what
// reached the file is not known, and the next open cuts off a damaged end.
static void writeSource(SourceRecording &recording) {
    bool ok = true;

    for (int level = 0; level < NUM_LEVELS; level++) {
        // a day after the other: opening a file reads all of it
        std::set<int64_t> days;
        for (const auto &field : recording.fields) {
            for (const auto &record : field.pending[level]) {
                days.insert(floorTime(record.time, SECONDS_PER_DAY));
            }
        }

        SummaryWriter &writer = recording.writers[level];
        for (int64_t day : days) {
            if (g_diskFull) {
                ok = false;
                break;
            }
            if (!writer.isOpen() || recording.days[level] != day) {
                recording.days[level] = day;
                if (!writer.open(getSummaryFilePath(getSummaryFolder(recording.source.key), day, level), day,
                                 LEVEL_PERIODS[level], recording.source.info)) {
                    ok = false;
                    continue;
                }
            }
            bool written = true;
            for (const auto &field : recording.fields) {
                written = writeRecords(writer, field.field.info, field.pending[level], day, LEVEL_PERIODS[level]) && written;
            }
            if (!writer.sync() || !written) {
                ok = false;
                writer.close();
            }
        }
    }

    // after the samples: the database never tells of records that are not there
    bool recorded = false;
    for (const auto &field : recording.fields) {
        recorded = recorded || !field.pending[0].empty();
    }
    if (recorded && ok) {
        ok = g_database.begin();
        for (auto &field : recording.fields) {
            if (!ok || field.pending[0].empty()) {
                continue;
            }
            auto range = std::minmax_element(field.pending[0].begin(), field.pending[0].end(),
                                             [](const TimedRecord &a, const TimedRecord &b) { return a.time < b.time; });
            ok = g_database.extendField(field.field.id, range.first->time, range.second->time + 1);
        }
        if (!ok || !g_database.commit()) {
            ok = false;
            g_database.rollback();
        }
    }
    if (recorded) {
        onWriteResult(ok, "write error");
    }

    for (auto &field : recording.fields) {
        for (auto &pending : field.pending) {
            pending.clear();
        }
    }
}

void writeEvents() {
    std::vector<Event> events;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        events.swap(g_events);
    }
    if (events.empty()) {
        return;
    }
    bool ok = g_database.begin();
    for (auto &event : events) {
        const auto &recording = g_sources[1 + event.slotIndex];
        if (recording) {
            event.sourceId = recording->source.id;
        }
        ok = ok && g_database.addEvent(event);
        if (event.type == EVENT_BOOKMARK) {
            addRecordingBookmark(event);
        }
    }
    if (!ok || !g_database.commit()) {
        ok = false;
        g_database.rollback();
    }
    onWriteResult(ok, "event write error");
}

bool getBookmarks(double from, double to, std::vector<Event> &bookmarks) {
    std::vector<Event> events;
    uint32_t offset = 0;
    do {
        events.clear();
        if (!g_database.getEvents(from, to, EVENTS_PAGE, offset, events, { EVENT_BOOKMARK })) {
            return false;
        }
        bookmarks.insert(bookmarks.end(), events.begin(), events.end());
        offset += EVENTS_PAGE;
    } while (events.size() == EVENTS_PAGE);
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// The detail

static std::string getDetailText(const Rule &rule, const char *reason) {
    return reason ? rule.name + ": " + reason : rule.name;
}

bool storeFile(DetailWriter &writer, bool isSync) {
    // the database after the samples
    bool ok = isSync ? writer.sync() : writer.flush();
    return (!writer.takeChanged() || g_database.setFile(writer.getFile())) && ok;
}

// Writes everything the rule recorded to the disk. If it fails it is lost.
static void writeRule(RuleRecording &rule, bool close) {
    bool ok = storeFile(*rule.writer, true);
    onWriteResult(ok, "write error");
    const Rule &limits = rule.recorder->getRule();
    double maxTime = MAX_DETAIL_FILE_TIME;
    if (limits.keep > 0) {
        maxTime = std::clamp(limits.keep / DETAIL_FILES_PER_LIMIT, MIN_DETAIL_FILE_TIME, MAX_DETAIL_FILE_TIME);
    }
    uint64_t maxSize = MAX_DETAIL_FILE_SIZE;
    if (limits.maxSize > 0) {
        maxSize = std::clamp((uint64_t)limits.maxSize / DETAIL_FILES_PER_LIMIT, MIN_DETAIL_FILE_SIZE, MAX_DETAIL_FILE_SIZE);
    }
    if (close || !ok || getMonotonicTime() - rule.writer->getOpenTime() > maxTime || rule.writer->getFile().size > maxSize) {
        rule.writer->close();
    }
}

// Samples to record, from the recorder of the rule.
static void onSamples(RuleRecording &rule, int field, const Block &block) {
    if (g_detailOff) {
        rule.writer->skip(field);
    } else if (!rule.writer->add(field, block)) {
        onWriteResult(false, "write error");
    }
}

// The condition fields of the rules and the set values are watched.
static void watchFields(const SourceRecording &recording, std::set<int> fields) {
    if (recording.slotIndex < 0) {
        return;
    }
    for (const auto &setValue : recording.setValues) {
        fields.insert(setValue.first);
    }
    std::lock_guard<std::mutex> lock(g_fieldsMutex);
    g_watching[recording.slotIndex] = !fields.empty();
    g_watchedFields[recording.slotIndex] = std::move(fields);
}

static void stopRules(SourceRecording &recording, const char *reason) {
    for (auto &rule : recording.rules) {
        if (rule->recorder->isRecording()) {
            SourceRecording *source = &recording;
            RuleRecording *ruleRecording = rule.get();
            rule->recorder->onRecording = [=](bool, double time) {
                queueEvent(time + g_utcOffset, EVENT_DETAIL_STOPPED, source->slotIndex, -1,
                           getDetailText(ruleRecording->recorder->getRule(), reason));
            };
        }
        rule->recorder->stop(getMonotonicTime());
        writeRule(*rule, true);
    }
    recording.rules.clear();
}

int findField(const SourceRecording &recording, const FieldInfo &info) {
    for (size_t i = 0; i < recording.fields.size(); i++) {
        if (recording.fields[i].field.info.isSame(info)) {
            return (int)i;
        }
    }
    return -1;
}

static int findField(const SourceRecording &recording, const std::string &name) {
    for (size_t i = 0; i < recording.fields.size(); i++) {
        if (recording.fields[i].field.info.name == name) {
            return (int)i;
        }
    }
    return -1;
}

// Starts the rules of the source, instead of the ones it has now.
static void startRules(SourceRecording &recording, const char *reason) {
    stopRules(recording, reason);

    std::vector<Rule> rules;
    g_database.getRules(recording.source.id, rules);

    double now = getMonotonicTime();
    std::set<int> watched;
    Module *module = recording.slotIndex >= 0 ? modules::getModule(recording.slotIndex) : nullptr;

    for (size_t i = 0; i < rules.size(); i++) {
        auto rule = std::make_unique<RuleRecording>();

        // the fields it records: the ones without a better rule
        Rule effective = rules[i];
        effective.fields.clear();
        std::vector<bool> bits;
        std::vector<FieldInfo> infos;
        for (const auto &name : rules[i].fields) {
            int index = findField(recording, name);
            if (index < 0 || findRule(rules, name) != (int)i) {
                continue;
            }
            effective.fields.push_back(name);
            bits.push_back(recording.fields[index].field.info.bits > 0);
            infos.push_back(recording.fields[index].field.info);
            rule->fields.push_back(index);
        }

        Condition condition;
        bool valid = !effective.fields.empty() && condition.parse(effective.condition);
        for (const auto &term : condition.getTerms()) {
            int index = findField(recording, term.field);
            int fieldIndex = index < 0 && module ? module->findModuleField(term.field.c_str()) : -1;
            // the field can be gone with another firmware of the module
            valid = valid && (index >= 0 || fieldIndex >= 0);
            rule->terms.push_back({ index, fieldIndex });
        }
        if (!valid) {
            continue;
        }
        for (const auto &term : rule->terms) {
            if (term.index < 0) {
                watched.insert(term.fieldIndex);
            }
        }

        rule->recorder = std::make_unique<DetailRecorder>(effective, bits, now);
        DetailFile file;
        file.sourceId = recording.source.id;
        file.rule = effective.name;
        rule->writer = std::make_unique<DetailWriter>(g_folder, "samples/" + recording.source.key + "/detail/" + file.rule, file,
                                                      recording.source.info, infos);
        SourceRecording *source = &recording;
        RuleRecording *ruleRecording = rule.get();
        rule->recorder->onSamples = [=](int field, Block &&samples) { onSamples(*ruleRecording, field, samples); };
        rule->recorder->onRecording = [=](bool started, double time) {
            queueEvent(time + g_utcOffset, started ? EVENT_DETAIL_STARTED : EVENT_DETAIL_STOPPED, source->slotIndex, -1,
                       getDetailText(ruleRecording->recorder->getRule(), nullptr));
        };
        recording.rules.push_back(std::move(rule));
    }

    updateFollowers(recording);
    watchFields(recording, watched);
}

void updateFollowers(SourceRecording &recording) {
    size_t count = recording.fields.size();
    std::vector<float> periods(count, FOLLOWER_PERIOD);
    std::vector<bool> keepReadings(count);
    for (size_t i = 0; i < count; i++) {
        keepReadings[i] = recording.fields[i].isProductField;
    }

    for (const auto &rule : recording.rules) {
        // 0: as fast as the field can be sampled
        float period = std::max((float)rule->recorder->getRule().period, 1e-9f);
        for (int index : rule->fields) {
            const FieldRecording &field = recording.fields[index];
            if (field.recorder) {
                keepReadings[index] = true;
                periods[index] = std::min(periods[index], period);
            } else {
                for (int productField : field.productFields) {
                    periods[productField] = std::min(periods[productField], period);
                }
            }
        }
        for (const auto &term : rule->terms) {
            if (term.index >= 0) {
                keepReadings[term.index] = true;
            }
        }
    }

    std::vector<double> recordingPeriods = getRecordingPeriods(recording);
    for (size_t i = 0; i < count; i++) {
        FieldRecording &field = recording.fields[i];
        if (!field.recorder) {
            continue;
        }
        float lockedPeriod = (float)recordingPeriods[i];
        if (lockedPeriod > 0) {
            keepReadings[i] = true;
            periods[i] = std::min(periods[i], lockedPeriod);
        }
        field.recorder->setKeepReadings(keepReadings[i]);
        if (periods[i] != field.period || lockedPeriod != field.lockedPeriod) {
            field.period = periods[i];
            field.lockedPeriod = lockedPeriod;
            recording.streams->addFollower(field.fieldIndex, field.recorder.get(), field.period, field.lockedPeriod);
        }
    }
}

static void addFieldValue(const FieldValue &value) {
    const auto &recording = g_sources[1 + value.slotIndex];
    if (!recording) {
        return;
    }
    for (auto &rule : recording->rules) {
        for (size_t i = 0; i < rule->terms.size(); i++) {
            if (rule->terms[i].index < 0 && rule->terms[i].fieldIndex == value.fieldIndex) {
                rule->recorder->addTermValue((int)i, value.time, value.value);
            }
        }
    }

    auto found = recording->setValues.find(value.fieldIndex);
    if (found != recording->setValues.end()) {
        found->second.changes.add(value.value, value.time);
    }
}

// isLast: no more values of the source come.
static void addSetValueEvents(SourceRecording &recording, bool isLast) {
    double now = getMonotonicTime();
    for (auto &[fieldIndex, setValue] : recording.setValues) {
        SetValueChanges::Change change;
        if (setValue.changes.take(now, isLast, change)) {
            std::string text;
            if (change.numBefore > 0) {
                text = std::to_string(change.numBefore) + " more before it";
            } else if (change.isFirst) {
                text = "first value";
            }
            queueEvent(change.time + g_utcOffset, EVENT_SET_VALUE, recording.slotIndex, setValue.channelIndex, text,
                       setValue.name, change.value);
        }
    }
}

// The readings of the fields since the last tick, also the ones of the product
// fields.
static void takeReadings(SourceRecording &recording, std::vector<std::vector<Block>> &readings) {
    readings.assign(recording.fields.size(), {});
    for (size_t i = 0; i < recording.fields.size(); i++) {
        FieldRecording &field = recording.fields[i];
        if (field.recorder && !field.recorder->takeReadings(readings[i])) {
            queueEvent(getUtcTime(), EVENT_SAMPLES_LOST, recording.slotIndex, field.field.info.channel,
                       "BB3+ is too slow", field.field.info.name);
        }
    }
    for (size_t i = 0; i < recording.fields.size(); i++) {
        FieldRecording &field = recording.fields[i];
        if (!field.multiplier) {
            continue;
        }
        for (int j = 0; j < 2; j++) {
            for (const auto &block : readings[field.productFields[j]]) {
                field.multiplier->add(j, block);
            }
        }
        field.multiplier->take(getMonotonicTime(), readings[i]);
        for (const auto &block : readings[i]) {
            field.summary.add(block.time, block.utcOffset, block.period, block.values.data(), (uint32_t)block.values.size());
        }
    }
}

static void addMissingEvents() {
    for (auto &recording : g_sources) {
        if (!recording) {
            continue;
        }
        for (auto &field : recording->fields) {
            if (!field.recorder) {
                continue;
            }
            FieldRecorder::Missing missing = field.recorder->takeMissing();
            if (missing.time > 0) {
                queueEvent(missing.start + g_utcOffset, EVENT_SAMPLES_LOST, recording->slotIndex, field.field.info.channel,
                           missing.restarted ? "the stream was restarted" : "not received", field.field.info.name, missing.time);
            }
        }
    }
}

// Every tick: the readings and the values since the last one to the rules.
static void updateDetail() {
    std::vector<FieldValue> values;
    {
        std::lock_guard<std::mutex> lock(g_fieldsMutex);
        values.swap(g_fieldValues);
        // also the ones that didn't change since the rules were started
        for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
            const auto &recording = g_sources[1 + slotIndex];
            if (recording && recording->running) {
                for (int fieldIndex : g_watchedFields[slotIndex]) {
                    // (a module that has just started didn't send all of them yet)
                    if (g_slots[slotIndex]->isModuleFieldKnown(fieldIndex)) {
                        values.push_back({ slotIndex, fieldIndex, getMonotonicTime(),
                                           g_slots[slotIndex]->getFieldStreamsFieldValue(fieldIndex) });
                    }
                }
            }
        }
    }
    for (const auto &value : values) {
        addFieldValue(value);
    }
    for (auto &recording : g_sources) {
        if (recording) {
            addSetValueEvents(*recording, false);
        }
    }

    std::vector<std::vector<Block>> readings;
    for (auto &recording : g_sources) {
        if (!recording) {
            continue;
        }
        takeReadings(*recording, readings);
        for (size_t index = 0; index < recording->fields.size(); index++) {
            for (const auto &block : readings[index]) {
                for (auto &rule : recording->rules) {
                    for (size_t i = 0; i < rule->terms.size(); i++) {
                        if (rule->terms[i].index == (int)index) {
                            rule->recorder->addTermReadings((int)i, block);
                        }
                    }
                    for (size_t i = 0; i < rule->fields.size(); i++) {
                        if (rule->fields[i] == (int)index) {
                            rule->recorder->addReadings((int)i, block);
                        }
                    }
                }
            }
        }
        double now = getMonotonicTime();
        for (auto &rule : recording->rules) {
            rule->recorder->process(now);
        }
        addRecordingReadings(*recording, readings);
    }
    updateRecording();
}

////////////////////////////////////////////////////////////////////////////////
// The sources that are recorded

static SourceInfo getModuleInfo(const Module *module) {
    SourceInfo info;
    info.moduleName = module->moduleName;
    info.serialNumber = module->serialNumber;
    return info;
}

static bool isSameModule(const SourceInfo &a, const SourceInfo &b) {
    return a.moduleName == b.moduleName && a.serialNumber == b.serialNumber;
}

// The folder name of the source. A module without a serial number, or with the
// one of another module in use (isUsed), is known by its slot.
static std::string getSourceKey(int slotIndex, const SourceInfo &info, bool isUsed) {
    if (slotIndex == -1) {
        return BB3_SOURCE_KEY;
    }
    std::string key = info.moduleName + "-" + info.serialNumber;
    if (isUsed || info.serialNumber.empty()) {
        key = info.moduleName + "-slot" + std::to_string(slotIndex + 1);
    }
    for (char &c : key) {
        if (!(c >= '0' && c <= '9') && !(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z') && c != '+' && c != '-') {
            c = '_';
        }
    }
    return key;
}

static void setFieldInfo(FieldInfo &info, Module *module, const modules::ModuleFieldMetadata *field) {
    info.name = (const char *)field->name;
    info.label = (const char *)field->label;
    info.color = labels_and_colors::getColorPerTheme(module->assets, field->color);
    info.unit = field->unit;
    info.bits = field->bits;
    info.channel = field->channel;
}

// The sampled fields of the module or of BB3+ itself, then the product fields of the
// module.
static void getSampledFields(Module *module, modules::FieldStreams *streams, std::vector<FieldRecording> &fields) {
    std::vector<int> fieldIndexes;
    {
        std::lock_guard<std::mutex> lock(streams->mutex);
        for (unsigned i = 0; i < streams->numStreams; i++) {
            fieldIndexes.push_back(streams->streams[i].fieldIndex);
        }
    }

    for (int fieldIndex : fieldIndexes) {
        FieldRecording recording;
        recording.fieldIndex = fieldIndex;
        FieldInfo &info = recording.field.info;
        if (!module) {
            const bb3_fields::Field &field = bb3_fields::getField(fieldIndex);
            info.name = field.name;
            info.label = field.label ? field.label : "";
            info.color = bb3_fields::getColorPerTheme();
            info.unit = field.unit;
            info.bits = field.bits;
            info.channel = field.channel;
        } else {
            modules::Metadata *metadata = module->getMetadata();
            if (!metadata || fieldIndex >= (int)metadata->moduleFields.count) {
                continue;
            }
            setFieldInfo(info, module, metadata->moduleFields[fieldIndex]);
        }
        fields.push_back(std::move(recording));
    }

    modules::Metadata *metadata = module ? module->getMetadata() : nullptr;
    size_t numSampled = fields.size();
    for (int fieldIndex = 0; metadata && fieldIndex < (int)metadata->moduleFields.count; fieldIndex++) {
        const modules::ModuleFieldMetadata *field = metadata->moduleFields[fieldIndex];
        if (!field->isProduct()) {
            continue;
        }
        FieldRecording recording;
        recording.fieldIndex = fieldIndex;
        for (int i = 0; i < 2; i++) {
            for (size_t j = 0; j < numSampled; j++) {
                if (fields[j].fieldIndex == field->productFields[i] && fields[j].field.info.bits == 0) {
                    recording.productFields[i] = (int)j;
                }
            }
        }
        if (recording.productFields[0] < 0 || recording.productFields[1] < 0) {
            continue;
        }
        fields[recording.productFields[0]].isProductField = true;
        fields[recording.productFields[1]].isProductField = true;
        recording.multiplier = std::make_unique<Multiplier>();
        setFieldInfo(recording.field.info, module, field);
        fields.push_back(std::move(recording));
    }
}

// The set values of the module, with the last ones in the database.
static void getSetValues(SourceRecording &recording, Module *module) {
    modules::Metadata *metadata = module->getMetadata();
    for (int fieldIndex = 0; metadata && fieldIndex < (int)metadata->moduleFields.count; fieldIndex++) {
        const modules::ModuleFieldMetadata *field = metadata->moduleFields[fieldIndex];
        if (field->flags & BB3_FIELD_FLAG_SET_VALUE) {
            std::string name = (const char *)field->name;
            // the channel is known only with a tracking role
            int channelIndex = field->trackingRole != BB3_TRACKING_ROLE_NONE ? field->channel : -1;
            double storedValue = g_database.getLastValue(recording.source.id, EVENT_SET_VALUE, name);
            recording.setValues.insert({ fieldIndex, SetValue{ name, channelIndex, SetValueChanges(storedValue) } });
        }
    }
}

// The rules the module gives.
static std::vector<Rule> getDefaultRules(Module *module) {
    std::vector<Rule> rules;
    modules::Metadata *metadata = module->getMetadata();
    for (uint32_t i = 0; metadata && i < metadata->historyRules.count; i++) {
        const modules::HistoryRuleMetadata *metadataRule = metadata->historyRules[i];
        Rule rule;
        rule.name = (const char *)metadataRule->name;
        rule.fields = splitFields((const char *)metadataRule->fields);
        rule.condition = (const char *)metadataRule->condition;
        // they are floats: 0.01 again, not 0.0099999998
        auto getSeconds = [](float value, double max) { return std::clamp(round((double)value * 1e6) / 1e6, 0.0, max); };
        rule.period = getSeconds(metadataRule->period, MAX_RULE_PERIOD);
        rule.before = getSeconds(metadataRule->before, MAX_RULE_BEFORE);
        rule.after = getSeconds(metadataRule->after, MAX_RULE_AFTER);
        rule.keep = getSeconds(metadataRule->keep, INFINITY);
        Condition condition;
        if (isValidRuleName(rule.name) && !rule.fields.empty() && condition.parse(rule.condition)) {
            rules.push_back(rule);
        }
    }
    return rules;
}

// The module is nullptr for BB3+ itself (slotIndex -1). It can be taken out of its slot
// meanwhile, its data are freed later (Module::retire).
static bool attach(int slotIndex, Module *module, modules::FieldStreams *streams) {
    auto recording = std::make_unique<SourceRecording>();
    recording->slotIndex = slotIndex;
    recording->streams = streams;

    SourceInfo &info = recording->source.info;
    if (!module) {
        info.moduleName = "BB3+";
        info.serialNumber = getSerialNumber();
    } else {
        info = getModuleInfo(module);
    }
    bool isUsed = std::any_of(std::begin(g_sources), std::end(g_sources), [&](const auto &other) {
        return other && isSameModule(other->source.info, info);
    });
    recording->source.key = getSourceKey(slotIndex, info, isUsed);
    if (streams) {
        getSampledFields(module, streams, recording->fields);
    }

    bool ok = g_database.begin() && g_database.addSource(recording->source);
    for (auto &field : recording->fields) {
        field.field.sourceId = recording->source.id;
        ok = ok && g_database.addField(field.field);
    }
    if (module) {
        ok = ok && g_database.setDefaultRules(recording->source.id, getDefaultRules(module));
    }
    if (!ok || !g_database.commit()) {
        g_database.rollback();
        onWriteResult(false, "database write error");
        return false;
    }

    for (auto &field : recording->fields) {
        bool bits = field.field.info.bits > 0;
        for (int level = 1; level < NUM_LEVELS; level++) {
            field.rollups[level] = Rollup(LEVEL_PERIODS[level], bits);
        }
        if (field.multiplier) {
            continue;
        }
        field.recorder = std::make_shared<FieldRecorder>(bits);
        // from its first reading on, as its summary
        field.recorder->setKeepReadings(field.isProductField);
        if (!streams->addFollower(field.fieldIndex, field.recorder.get(), FOLLOWER_PERIOD)) {
            DebugLogError(debug_log::LEVEL_BASIC, "history", "The field %s of %s can't be recorded",
                          field.field.info.name.c_str(), recording->source.key.c_str());
        }
    }

    if (module) {
        getSetValues(*recording, module);
    }

    g_sources[1 + slotIndex] = std::move(recording);
    startRules(*g_sources[1 + slotIndex], nullptr);
    return true;
}

static void detach(int slotIndex) {
    auto &recording = g_sources[1 + slotIndex];
    // the events of the end of the detail need the source
    stopRules(*recording, g_stop ? "BB3+ stopped" : "module stopped");
    addSetValueEvents(*recording, true);
    writeEvents();
    recording->setValues.clear();
    watchFields(*recording, {});
    for (auto &field : recording->fields) {
        if (!field.recorder) {
            continue;
        }
        if (!recording->streams->removeFollower(field.fieldIndex, field.recorder.get())) {
            g_lostRecorders.push_back(field.recorder);
        }
    }
    moveRecords(*recording, true);
    writeSource(*recording);
    recording.reset();
}

static void updateSources() {
    if (!g_sources[0]) {
        attach(-1, nullptr, bb3_fields::getNumFields() > 0 ? &bb3_fields::getFieldStreams() : nullptr);
    }

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        auto &recording = g_sources[1 + slotIndex];
        Module *module = modules::getModule(slotIndex);
        bool started = module && module->isStarted();

        bool running = recording && recording->running;
        if (recording) {
            // another module in the slot
            bool lost = started && recording->streams != &module->fieldStreams;
            for (auto &field : recording->fields) {
                lost = lost || (field.recorder && field.recorder->isLost());
            }
            if (lost || !started) {
                if (running && !started) {
                    addEvent(EVENT_MODULE_STOPPED, slotIndex);
                    running = false;
                }
                // the events of the source, then a reloaded module is attached
                // again: it can have other fields now
                writeEvents();
                detach(slotIndex);
            }
        }
        if (!recording && started && attach(slotIndex, module, &module->fieldStreams)) {
            recording->running = running;
        }

        bool canTalk = started && module->canTalk();
        if (canTalk != running) {
            char version[16] = "";
            if (canTalk) {
                snprintf(version, sizeof(version), "%d.%d", module->firmwareMajorVersion, module->firmwareMinorVersion);
            }
            addEvent(canTalk ? EVENT_MODULE_STARTED : EVENT_MODULE_STOPPED, slotIndex, -1, version);
        }
        if (recording) {
            recording->running = canTalk;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// The time

static void updateClock() {
    double offset = getUtcTime() - getMonotonicTime();
    double change = offset - g_utcOffset;
    if (fabs(change) < CLOCK_STEP) {
        return;
    }
    g_utcOffset = offset;
    if (fabs(change) >= CLOCK_EVENT_STEP) {
        char text[32];
        snprintf(text, sizeof(text), "%+.1f", change);
        addEvent(EVENT_CLOCK, -1, -1, text);
    }
}

// Requests the sync pulses the recorders have the time from.
static void updateSync(double now) {
    static double lastTime = -INFINITY;
    static int firstSyncs = 0;

    bool slots[NUM_SLOTS] = {};
    bool any = false;
    bool first = false;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        const auto &recording = g_sources[1 + slotIndex];
        if (!recording || !recording->running) {
            continue;
        }
        slots[slotIndex] = true;
        any = true;
        for (const auto &field : recording->fields) {
            first = first || (field.recorder && !field.recorder->isPeriodKnown());
        }
    }
    if (!first) {
        firstSyncs = 0;
    }
    double period = isRecordingActive() ? RECORDING_SYNC_PERIOD : first && firstSyncs < MAX_FIRST_SYNCS ? FIRST_SYNC_PERIOD : SYNC_PERIOD;
    if (any && now - lastTime >= period) {
        modules::requestSync(slots);
        lastTime = now;
        if (first && firstSyncs < MAX_FIRST_SYNCS) {
            firstSyncs++;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Opening

static std::vector<std::string> getSourceKeysOfFiles() {
    std::vector<std::string> keys;
    std::error_code ec;
    for (fs::directory_iterator it(fs::u8path(g_folder + "/samples"), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code entryError;
        if (it->is_directory(entryError)) {
            keys.push_back(it->path().filename().u8string());
        }
    }
    return keys;
}

// Adds the time of the records in the files to the fields of the source. The
// source and the fields that are not in the database are added.
static bool addFieldTimesOfFiles(Source &source) {
    bool ok = true;
    std::string folder = getSummaryFolder(source.key);
    std::vector<int64_t> days = getSummaryDays(folder, 0);
    for (size_t i = 0; i < days.size(); i++) {
        // the hours are enough for the days between the first and the last
        int level = i == 0 || i == days.size() - 1 ? 0 : NUM_LEVELS - 1;
        std::vector<Field> fields;
        SummaryReader reader;
        reader.onSource = [&](const SourceInfo &info) {
            source.info = info;
            ok = ok && g_database.addSource(source);
        };
        reader.onField = [&](const FieldInfo &info) {
            Field field;
            field.sourceId = source.id;
            field.info = info;
            ok = ok && g_database.addField(field);
            field.firstTime = field.lastTime = 0;
            fields.push_back(field);
        };
        reader.wantsRecords = [&](const FieldInfo &info, int64_t time, uint32_t count) {
            for (auto &field : fields) {
                if (field.info.isSame(info)) {
                    int64_t end = time + (int64_t)count * LEVEL_PERIODS[level];
                    field.firstTime = field.lastTime == 0 ? time : std::min(field.firstTime, time);
                    field.lastTime = std::max(field.lastTime, end);
                }
            }
            return false;
        };
        readSummaryFile(getSummaryFilePath(folder, days[i], level), reader);
        for (const auto &field : fields) {
            ok = ok && (field.lastTime == 0 || g_database.extendField(field.id, field.firstTime, field.lastTime));
        }
    }
    return ok;
}

// The sources and the fields of the database from the files: it is a new or an
// old one.
static bool addSourcesOfFiles() {
    bool ok = g_database.begin();
    for (const auto &key : getSourceKeysOfFiles()) {
        Source source;
        source.key = key;
        ok = ok && addFieldTimesOfFiles(source);
    }
    if (!ok || !g_database.commit()) {
        g_database.rollback();
        return false;
    }
    return true;
}

// The detail files of the database are made the same as the ones on the disk:
// after a power cut the end of a file can be damaged or not in the database, and
// a file can be deleted only in one of them. The recordings that are not in the database are
// made again of their files if it is not the newest one (isOld).
static bool checkDetailFiles(bool isOld) {
    std::vector<DetailFile> list;
    std::vector<Source> sources;
    std::vector<Recording> recordings;
    if (!g_database.getFiles(0, -INFINITY, INFINITY, list) || !g_database.getSources(sources) || !g_database.getRecordings(recordings)) {
        return false;
    }
    std::set<int64_t> recordingIds;
    for (const auto &recording : recordings) {
        recordingIds.insert(recording.id);
    }
    std::map<int64_t, Recording> foundRecordings;
    std::map<std::string, DetailFile> files;
    for (const auto &file : list) {
        files[file.path] = file;
    }

    bool ok = g_database.begin();
    // folder: detail or recordings, with a folder for each rule or recording
    auto checkFile = [&](const std::string &key, const Source *source, const std::string &folder, const fs::path &fsPath) {
        std::error_code ec;
        if (fsPath.extension() != ".dat") {
            // an unfinished rewrite
            fs::remove(fsPath, ec);
            return;
        }
        DetailFile file;
        std::string parent = fsPath.parent_path().filename().u8string();
        file.path = "samples/" + key + "/" + folder + "/" + parent + "/" + fsPath.filename().u8string();
        if (folder == "detail") {
            file.rule = parent;
        } else {
            file.recordingId = strtoll(parent.c_str(), nullptr, 10);
        }
        bool isLost = file.recordingId != 0 && recordingIds.count(file.recordingId) == 0;

        uint64_t size = fs::file_size(fsPath, ec);
        auto known = files.find(file.path);
        if (known != files.end() && known->second.size == size && !isLost) {
            files.erase(known);
            return;
        }

        std::string path = g_folder + "/" + file.path;
        std::vector<FieldInfo> fields;
        if (!checkChunkFile(path, FILE_DETAIL, file.size, &fields) && size >= sizeof(FileHeader)) {
            // of another version, not touched
            return;
        }
        if (file.size < size) {
            fs::resize_file(fsPath, file.size, ec);
        }
        if (!source || !getDetailFileTime(path, file.from, file.to) || (isLost && !isOld)) {
            fs::remove(fsPath, ec);
            return;
        }
        file.sourceId = source->id;
        ok = ok && g_database.setFile(file);
        files.erase(file.path);

        if (isLost) {
            Recording &recording = foundRecordings[file.recordingId];
            for (const auto &info : fields) {
                Field field;
                field.sourceId = source->id;
                field.info = info;
                ok = ok && g_database.addField(field);
                RecordingColumn column;
                column.fieldId = field.id;
                if (std::none_of(recording.columns.begin(), recording.columns.end(),
                                 [&](const RecordingColumn &other) { return other.fieldId == field.id; })) {
                    recording.columns.push_back(column);
                }
            }
        }
    };
    for (const auto &key : getSourceKeysOfFiles()) {
        auto source = std::find_if(sources.begin(), sources.end(), [&](const Source &s) { return s.key == key; });
        for (const char *folder : { "detail", "recordings" }) {
            std::error_code ec;
            for (fs::recursive_directory_iterator it(fs::u8path(g_folder + "/samples/" + key + "/" + folder), ec), end; !ec && it != end;
                 it.increment(ec)) {
                std::error_code fileError;
                if (it->is_regular_file(fileError)) {
                    checkFile(key, source == sources.end() ? nullptr : &*source, folder, it->path());
                }
            }
        }
    }
    for (const auto &file : files) {
        ok = ok && g_database.deleteFile(file.first);
    }
    ok = ok && checkRecordings(foundRecordings);
    if (!ok || !g_database.commit()) {
        g_database.rollback();
        return false;
    }
    return true;
}

static bool open() {
    Database::OpenResult result = g_database.open(g_folder + "/history.db");
    if (result == Database::OPEN_NEWER || result == Database::OPEN_FAILED) {
        reportError("off, database " + g_database.getError());
        return false;
    }

    Event event;
    bool hasEvent = g_database.getLastEvent(EVENT_STARTED, EVENT_STOPPED, event);
    bool wasRunning = hasEvent && event.type == EVENT_STARTED;

    if (wasRunning || result != Database::OPEN_OK) {
        // the last minutes and hours are not in their files yet: they are of
        // the newest day, or also of the one before if it was near midnight
        for (const auto &key : getSourceKeysOfFiles()) {
            std::string folder = getSummaryFolder(key);
            std::vector<int64_t> days = getSummaryDays(folder, 0);
            for (size_t i = days.size() > 2 ? days.size() - 2 : 0; i < days.size(); i++) {
                rebuildLevels(folder, days[i]);
            }
        }
    }
    if (result != Database::OPEN_OK) {
        if (!addSourcesOfFiles()) {
            reportError("off, database " + g_database.getError());
            g_database.close();
            return false;
        }
        if (result == Database::OPEN_RESTORED) {
            reportError("damaged, the last copy is used");
        }
    }

    if (!checkDetailFiles(result != Database::OPEN_OK)) {
        reportError("off, database " + g_database.getError());
        g_database.close();
        return false;
    }

    Event startEvent;
    startEvent.time = g_startTime + g_utcOffset;
    startEvent.type = EVENT_STARTED;
    startEvent.text = wasRunning ? "not shut down before" : "";
    if (!g_database.addEvent(startEvent)) {
        reportError("off, database " + g_database.getError());
        g_database.close();
        return false;
    }
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// Deleting

static bool overlaps(double from1, double to1, double from2, double to2) {
    return from1 < to2 && from2 < to1;
}

void removeFile(const std::string &path) {
    std::error_code ec;
    fs::remove(fs::u8path(path), ec);
}

bool getDiskSpace(uint64_t &size, uint64_t &free) {
    std::error_code ec;
#if defined(__EMSCRIPTEN__)
    uint64_t used = 0;
    for (fs::recursive_directory_iterator it(fs::u8path(g_folder), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code fileError;
        uint64_t fileSize = it->is_regular_file(fileError) ? it->file_size(fileError) : 0;
        used += fileError ? 0 : fileSize;
    }
    size = WEB_DISK_SIZE;
    free = WEB_DISK_SIZE - std::min(used, WEB_DISK_SIZE);
#else
    fs::space_info space = fs::space(fs::u8path(g_folder), ec);
    size = space.capacity;
    free = space.available;
#endif
    return !ec;
}

static void removeSummaryDay(const std::string &key, int64_t day) {
    for (int level = NUM_LEVELS - 1; level >= 0; level--) {
        removeFile(getSummaryFilePath(getSummaryFolder(key), day, level));
    }
}

static Limits getLimits() {
    Limits limits;
    limits.maxSize = g_database.getSetting("max_size", limits.maxSize);
    limits.minFree = g_database.getSetting("min_free", limits.minFree);
    return limits;
}

// The size of the files of the history that are not samples.
static uint64_t getDatabaseSize() {
    uint64_t size = 0;
    std::error_code ec;
    for (fs::directory_iterator it(fs::u8path(g_folder), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code fileError;
        uint64_t fileSize = it->is_regular_file(fileError) ? it->file_size(fileError) : 0;
        size += fileError ? 0 : fileSize;
    }
    return size;
}

// Everything that is stored but the recordings: only the user deletes them. The protected files are marked, and the ones that
// are still written.
static bool getStoredFiles(std::vector<StoredFile> &files) {
    std::vector<Source> sources;
    std::vector<DetailFile> detail;
    std::vector<ProtectedRange> ranges;
    if (!g_database.getSources(sources) || !g_database.getFiles(0, -INFINITY, INFINITY, detail) ||
        !g_database.getProtectedRanges(ranges)) {
        return false;
    }

    double today = (double)floorTime((int64_t)floor(getMonotonicTime() + g_utcOffset), SECONDS_PER_DAY);
    for (const auto &source : sources) {
        std::string folder = getSummaryFolder(source.key);
        for (int64_t day : getSummaryDays(folder, 0)) {
            StoredFile file;
            file.source = source.key;
            file.from = (double)day;
            file.to = (double)(day + SECONDS_PER_DAY);
            for (int level = 0; level < NUM_LEVELS; level++) {
                std::error_code ec;
                uint64_t size = fs::file_size(fs::u8path(getSummaryFilePath(folder, day, level)), ec);
                file.size += ec ? 0 : size;
            }
            file.isProtected = file.from == today;
            files.push_back(file);
        }
    }
    for (const auto &detailFile : detail) {
        if (detailFile.recordingId) {
            continue;
        }
        StoredFile file;
        file.path = detailFile.path;
        for (const auto &source : sources) {
            if (source.id == detailFile.sourceId) {
                file.source = source.key;
            }
        }
        file.rule = detailFile.rule;
        file.from = detailFile.from;
        file.to = detailFile.to;
        file.size = detailFile.size;
        files.push_back(file);
    }
    for (const auto &recording : g_sources) {
        for (auto &file : files) {
            if (!recording || file.source != recording->source.key) {
                continue;
            }
            for (int level = 0; level < NUM_LEVELS; level++) {
                file.isProtected = file.isProtected || (file.rule.empty() && recording->writers[level].isOpen() &&
                                                        (double)recording->days[level] == file.from);
            }
            for (const auto &rule : recording->rules) {
                file.isProtected = file.isProtected || (rule->writer->isOpen() && rule->writer->getFile().path == file.path);
            }
        }
    }
    for (auto &file : files) {
        for (const auto &range : ranges) {
            file.isProtected = file.isProtected || overlaps(file.from, file.to, range.from, range.to);
        }
    }
    return true;
}

static void updateRetention() {
    uint64_t diskSize;
    DiskLimits disk;
    std::vector<StoredFile> files;
    std::vector<Source> sources;
    if (!getDiskSpace(diskSize, disk.free) || !getStoredFiles(files) || !g_database.getSources(sources)) {
        return;
    }

    std::vector<RuleLimits> ruleLimits;
    for (const auto &source : sources) {
        std::vector<Rule> rules;
        g_database.getRules(source.id, rules);
        for (const auto &rule : rules) {
            ruleLimits.push_back({ source.key, rule.name, rule.keep, (uint64_t)rule.maxSize });
        }
    }
    Limits limits = getLimits();
    disk.maxSize = (uint64_t)(limits.maxSize / 100 * (double)diskSize);
    disk.minFree = (uint64_t)(limits.minFree / 100 * (double)diskSize);
#if defined(__EMSCRIPTEN__)
    // Also with the limit 0 the history doesn't get bigger than its disk: this
    // is more than what is written until the next time.
    disk.minFree = std::max(disk.minFree, 2 * MIN_FREE_SPACE);
#endif

    double now = getMonotonicTime() + g_utcOffset;
    RetentionPlan plan = planRetention(files, ruleLimits, disk, getDatabaseSize(), now);

    // the sources the summary was deleted of
    std::set<std::string> changed;
    for (size_t i : plan.deleteFiles) {
        const StoredFile &file = files[i];
        if (file.rule.empty()) {
            removeSummaryDay(file.source, (int64_t)file.from);
            changed.insert(file.source);
        } else {
            removeFile(g_folder + "/" + file.path);
            g_database.deleteFile(file.path);
        }
    }
    if (!changed.empty()) {
        // the events before the oldest summary go with it
        double oldest = now;
        for (size_t i = 0; i < files.size(); i++) {
            if (files[i].rule.empty() && std::find(plan.deleteFiles.begin(), plan.deleteFiles.end(), i) == plan.deleteFiles.end()) {
                oldest = std::min(oldest, files[i].from);
            }
        }
        std::vector<ProtectedRange> ranges;
        g_database.getProtectedRanges(ranges);
        double from = -INFINITY;
        for (const auto &range : ranges) {
            g_database.deleteEvents(from, std::min(oldest, range.from), 0);
            from = std::max(from, range.to);
        }
        g_database.deleteEvents(from, oldest, 0);

        for (auto &source : sources) {
            if (changed.count(source.key)) {
                g_database.clearFieldTimes(source.id);
                addFieldTimesOfFiles(source);
            }
        }
    }

    g_diskFull = disk.free < std::min(MIN_FREE_SPACE, disk.minFree);
    if (plan.isFull != g_detailOff) {
        g_detailOff = plan.isFull;
        addEvent(g_detailOff ? EVENT_DETAIL_STOPPED : EVENT_DETAIL_STARTED, -1, -1, "disk limits");
        if (g_detailOff) {
            reportError("over the disk limits, no detail");
            // the next time also the files that were open can be deleted
            for (auto &recording : g_sources) {
                if (recording) {
                    for (auto &rule : recording->rules) {
                        writeRule(*rule, true);
                    }
                }
            }
        }
    }
}

enum RewriteResult { REWRITE_OK, REWRITE_NOTHING_LEFT, REWRITE_FAILED };

// Writes the file again without a part of it: the function writes the new file.
// If nothing is left the file is deleted, if it fails it stays as it was.
static RewriteResult rewriteFile(const std::string &path, const std::function<RewriteResult(const std::string &newPath)> &write) {
    std::string newPath = path + ".new";
    removeFile(newPath);
    RewriteResult result = write(newPath);
    std::error_code ec;
    if (result == REWRITE_OK) {
        fs::rename(fs::u8path(newPath), fs::u8path(path), ec);
    } else if (result == REWRITE_NOTHING_LEFT) {
        fs::remove(fs::u8path(path), ec);
    }
    if (ec) {
        result = REWRITE_FAILED;
    }
    removeFile(newPath);
    return result;
}

static bool deleteSummaryRange(const std::string &key, int64_t day, int64_t from, int64_t to) {
    std::string folder = getSummaryFolder(key);
    std::string path = getSummaryFilePath(folder, day, 0);
    RewriteResult result = rewriteFile(path, [&](const std::string &newPath) {
        bool ok = false;
        bool left = false;
        SummaryWriter writer;
        SummaryReader reader;
        reader.onSource = [&](const SourceInfo &source) { ok = writer.open(newPath, day, LEVEL_PERIODS[0], source); };
        reader.onRecords = [&](const FieldInfo &field, int64_t time, const Record *records, uint32_t count) {
            // before and after the range
            uint32_t before = (uint32_t)std::clamp<int64_t>(from - time, 0, count);
            uint32_t after = (uint32_t)std::clamp<int64_t>(to - time, before, count);
            if (before > 0) {
                ok = writer.write(field, time, records, before) && ok;
            }
            if (after < count) {
                ok = writer.write(field, time + after, records + after, count - after) && ok;
            }
            left = left || before > 0 || after < count;
        };
        if (!readSummaryFile(path, reader) || !ok) {
            return REWRITE_FAILED;
        }
        return !left ? REWRITE_NOTHING_LEFT : writer.sync() ? REWRITE_OK : REWRITE_FAILED;
    });
    if (result == REWRITE_NOTHING_LEFT) {
        removeSummaryDay(key, day);
    }
    return result == REWRITE_NOTHING_LEFT || (result == REWRITE_OK && rebuildLevels(folder, day));
}

static bool deleteDetailRange(const Source &source, DetailFile file, double from, double to) {
    std::string path = g_folder + "/" + file.path;
    RewriteResult result = REWRITE_NOTHING_LEFT;
    if (file.from < from || file.to > to) {
        result = rewriteFile(path, [&](const std::string &newPath) {
            bool isAnyLeft = false;
            ChunkWriter writer;
            bool ok = writer.open(newPath, FILE_DETAIL, (int64_t)floor(file.from), 0, source.info);
            ChunkReader reader;
            reader.onChunk = [&](const FieldInfo &field, uint16_t type, int64_t time, ChunkPayload &payload) {
                if (type == CHUNK_DETAIL) {
                    ok = writeDetailOutside(writer, field, time, payload, from, to, isAnyLeft) && ok;
                }
            };
            if (!readChunkFile(path, FILE_DETAIL, reader) || !ok) {
                return REWRITE_FAILED;
            }
            file.size = writer.getSize();
            return !isAnyLeft ? REWRITE_NOTHING_LEFT : writer.sync() ? REWRITE_OK : REWRITE_FAILED;
        });
    }
    if (result == REWRITE_NOTHING_LEFT) {
        removeFile(path);
        return g_database.deleteFile(file.path);
    }
    return result == REWRITE_OK && getDetailFileTime(path, file.from, file.to) && g_database.setFile(file);
}

Result findSource(const std::string &key, Source &source) {
    std::vector<Source> sources;
    if (!g_database.getSources(sources)) {
        return RESULT_FILE_ERROR;
    }
    for (const auto &s : sources) {
        if (s.key == key) {
            source = s;
            return RESULT_OK;
        }
    }
    return RESULT_NOT_FOUND;
}

SourceRecording *findRecording(int64_t sourceId) {
    for (auto &recording : g_sources) {
        if (recording && recording->source.id == sourceId) {
            return recording.get();
        }
    }
    return nullptr;
}

static Result deleteInThread(double from, double to, const std::string &sourceKey) {
    if (isSaving()) {
        // it can need them
        return RESULT_BUSY;
    }
    std::vector<Source> sources;
    if (sourceKey.empty()) {
        if (!g_database.getSources(sources)) {
            return RESULT_FILE_ERROR;
        }
    } else {
        Source source;
        Result result = findSource(sourceKey, source);
        if (result != RESULT_OK) {
            return result;
        }
        sources.push_back(source);
    }
    std::vector<ProtectedRange> ranges;
    if (!g_database.getProtectedRanges(ranges)) {
        return RESULT_FILE_ERROR;
    }
    int64_t fromSecond = (int64_t)floor(from);
    int64_t toSecond = (int64_t)ceil(to);
    for (const auto &range : ranges) {
        if (overlaps((double)fromSecond, (double)toSecond, range.from, range.to)) {
            return RESULT_PROTECTED;
        }
    }

    bool ok = true;
    for (auto &source : sources) {
        // everything to the files, new ones are opened after it
        SourceRecording *recording = findRecording(source.id);
        if (recording) {
            moveRecords(*recording, true);
            writeSource(*recording);
            for (auto &writer : recording->writers) {
                writer.close();
            }
            for (auto &rule : recording->rules) {
                writeRule(*rule, true);
            }
        }

        for (int64_t day : getSummaryDays(getSummaryFolder(source.key), 0)) {
            if (day < toSecond && day + SECONDS_PER_DAY > fromSecond) {
                ok = deleteSummaryRange(source.key, day, fromSecond, toSecond) && ok;
            }
        }
        std::vector<DetailFile> files;
        ok = g_database.getFiles(source.id, from, to, files) && ok;
        for (const auto &file : files) {
            if (!file.recordingId) {
                ok = deleteDetailRange(source, file, from, to) && ok;
            }
        }
        ok = g_database.deleteEvents(from, to, source.id) && g_database.clearFieldTimes(source.id) && addFieldTimesOfFiles(source) && ok;

        files.clear();
        if (ok && !recording && getSummaryDays(getSummaryFolder(source.key), 0).empty() &&
            g_database.getFiles(source.id, -INFINITY, INFINITY, files) && files.empty() && !g_database.hasRecordings(source.id)) {
            ok = g_database.deleteSource(source.id);
            std::error_code ec;
            fs::remove_all(fs::u8path(g_folder + "/samples/" + source.key), ec);
        }
    }
    if (sourceKey.empty()) {
        ok = g_database.deleteEvents(from, to, 0) && ok;
    }
    return ok ? RESULT_OK : RESULT_FILE_ERROR;
}

////////////////////////////////////////////////////////////////////////////////
// The export (startExport)

static void endExport(ExportState state) {
    if (g_export) {
        g_exportStatus.state = state;
        g_exportStatus.progress = g_export->getProgress();
        g_export.reset();
    }
}

// Writes some rows of the export, after the last one ends it.
static void updateExport() {
    if (!g_export) {
        return;
    }
    if (!g_export->isLastRowWritten()) {
        if (!g_export->step()) {
            endExport(EXPORT_FAILED);
        }
        return;
    }

    std::vector<Event> bookmarks;
    bool ok = getBookmarks(g_exportStart, g_exportEnd, bookmarks) && g_export->finish(bookmarks);
    if (ok && g_exportedRecordingId) {
        copyRecordingEdits(g_exportedRecordingId, *g_export);
    }
    endExport(ok ? EXPORT_DONE : EXPORT_FAILED);
}

////////////////////////////////////////////////////////////////////////////////
// The thread

static void runJobs() {
    size_t count;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        count = g_jobs.getSize();
    }
    // One by one, so the ones that wait can still be replaced. The ones added meanwhile
    // wait for the next tick, after the other work of the thread.
    for (; count > 0; count--) {
        std::function<void()> function;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (!g_jobs.take(function)) {
                break;
            }
        }
        function();
    }
}

// The errors for the user: it plays a sound and shows a message, so not before
// BB3+ is booted.
static void showError() {
    if (g_isBooted && !g_errorMessage.empty()) {
        event_queue::pushEvent(event_queue::EVENT_ERROR_FIELD_HISTORY, g_errorMessage.c_str());
        g_errorMessage.clear();
    }
}

static bool waitTick() {
    std::unique_lock<std::mutex> lock(g_mutex);
    g_wakeUp.wait_for(lock, std::chrono::duration<double>(TICK_PERIOD), [] { return g_stop || !g_jobs.isEmpty() || g_export || isSaving(); });
    return !g_stop;
}

static void run() {
    double lastUpdate = -INFINITY;
    double lastWrite = getMonotonicTime();
    double lastRetention = -INFINITY;
    int64_t lastCopyCheck = -1;

    while (waitTick()) {
        updateClock();

        double now = getMonotonicTime();
        if (now - lastUpdate >= UPDATE_PERIOD) {
            lastUpdate = now;
            updateSources();
            for (auto &recording : g_sources) {
                if (recording) {
                    moveRecords(*recording);
                }
            }
            updateSync(now);
        }
        updateDetail();
        writeEvents();
        runJobs();
        updateExport();
        updateSaving();
        // (what is saved as a recording is not deleted before)
        if (!isSaving() && (g_retentionNeeded || now - lastRetention >= RETENTION_PERIOD)) {
            g_retentionNeeded = false;
            lastRetention = now;
            checkRecordingFiles();
            updateRetention();
        }

        if (now - lastWrite >= WRITE_PERIOD) {
            lastWrite = now;
            addMissingEvents();
            for (auto &recording : g_sources) {
                if (recording) {
                    writeSource(*recording);
                    for (auto &rule : recording->rules) {
                        writeRule(*rule, false);
                    }
                }
            }
            writeRecording();
            // once an hour is enough to find out that a day has passed
            int64_t hour = (int64_t)(now / 3600);
            if (hour != lastCopyCheck) {
                lastCopyCheck = hour;
                int64_t age = g_database.getCopyAge();
                if ((age < 0 || age >= COPY_AGE) && !g_database.makeCopy()) {
                    DebugLogError(debug_log::LEVEL_BASIC, "history", "database copy: %s", g_database.getError().c_str());
                }
            }
        }

        showError();
    }

    endExport(EXPORT_ABORTED);
    updateDetail();
    finishRecording();
    writeEvents();
    for (int slotIndex = -1; slotIndex < NUM_SLOTS; slotIndex++) {
        if (g_sources[1 + slotIndex]) {
            detach(slotIndex);
        }
    }
    Event event;
    event.time = getMonotonicTime() + g_utcOffset;
    event.type = EVENT_STOPPED;
    g_database.addEvent(event);
    g_database.close();
}

static void threadMain() {
    g_threadId = std::this_thread::get_id();
#ifdef EEZ_PLATFORM_CM5_RASPI
    pthread_setname_np(pthread_self(), "history");
#endif

    if (open()) {
        run();
    } else {
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_on = false;
            g_events.clear();
            // the waiting readers see that their job is gone
            g_jobs.clear();
        }
        while (!g_errorMessage.empty() && waitTick()) {
            showError();
        }
    }

    std::lock_guard<std::mutex> lock(g_mutex);
    g_on = false;
    g_jobs.clear();
    g_threadEnded = true;
    g_ended.notify_all();
}

void init() {
    g_folder = platform::getDataFolderPath() + "/history";
    g_startTime = getMonotonicTime();
    g_utcOffset = getUtcTime() - g_startTime;
    g_on = true;
    g_threadEnded = false;
    // ended by shutdown, not joined
    std::thread(threadMain).detach();
}

void shutdown() {
    std::unique_lock<std::mutex> lock(g_mutex);
    g_stop = true;
    g_wakeUp.notify_all();
    g_ended.wait_for(lock, SHUTDOWN_TIMEOUT, [] { return g_threadEnded; });
}

////////////////////////////////////////////////////////////////////////////////

double getTime() {
    return getMonotonicTime() + g_utcOffset;
}

bool isOn() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_on && !g_stop;
}

bool addEvent(const char *type, int slotIndex, int channelIndex, const char *text, double time) {
    return !g_stop && queueEvent(isnan(time) ? getTime() : time, type, slotIndex, channelIndex, text ? text : "");
}

void onModuleField(int slotIndex, int fieldIndex) {
    if (!g_watching[slotIndex]) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_fieldsMutex);
    if (g_watchedFields[slotIndex].count(fieldIndex) && g_fieldValues.size() < MAX_QUEUED_FIELD_VALUES) {
        g_fieldValues.push_back({ slotIndex, fieldIndex, getMonotonicTime(),
                                  g_slots[slotIndex]->getFieldStreamsFieldValue(fieldIndex) });
    }
}

bool isHistoryThread() {
    return std::this_thread::get_id() == g_threadId.load();
}

bool post(const std::string &key, std::function<void()> job) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!g_on || g_stop) {
            return false;
        }
        g_jobs.add(key, std::move(job));
    }
    g_wakeUp.notify_all();
    return true;
}

// Adds the time of the records of the field that are not written yet.
static void addPendingTime(Field &field) {
    for (const auto &recording : g_sources) {
        if (!recording) {
            continue;
        }
        for (const auto &recorded : recording->fields) {
            if (recorded.field.id != field.id) {
                continue;
            }
            for (const auto &record : recorded.pending[0]) {
                field.firstTime = field.lastTime == 0 ? record.time : std::min(field.firstTime, record.time);
                field.lastTime = std::max(field.lastTime, record.time + 1);
            }
        }
    }
}

Result getCatalog(std::vector<CatalogEntry> &catalog) {
    return read<std::vector<CatalogEntry>>([](std::vector<CatalogEntry> &output) {
        std::vector<Source> sources;
        if (!g_database.getSources(sources)) {
            return RESULT_FILE_ERROR;
        }
        for (const auto &source : sources) {
            std::vector<Field> fields;
            if (!g_database.getFields(source.id, fields)) {
                return RESULT_FILE_ERROR;
            }
            const SourceRecording *recording = findRecording(source.id);
            for (auto &field : fields) {
                addPendingTime(field);
                output.push_back({ source, field, recording != nullptr, recording ? recording->slotIndex : -1 });
            }
        }
        return RESULT_OK;
    }, catalog);
}

std::vector<CatalogEntry> getFieldsInUse() {
    std::vector<CatalogEntry> catalog;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = modules::getModule(slotIndex);
        if (!module || !module->isStarted()) {
            continue;
        }
        CatalogEntry entry;
        entry.isInUse = true;
        entry.slotIndex = slotIndex;
        entry.source.id = 1 + slotIndex;
        entry.source.info = getModuleInfo(module);
        bool isUsed = std::any_of(catalog.begin(), catalog.end(), [&](const CatalogEntry &other) {
            return isSameModule(other.source.info, entry.source.info);
        });
        entry.source.key = getSourceKey(slotIndex, entry.source.info, isUsed);
        std::vector<FieldRecording> fields;
        getSampledFields(module, &module->fieldStreams, fields);
        for (const auto &field : fields) {
            entry.field = field.field;
            entry.field.sourceId = entry.source.id;
            catalog.push_back(entry);
        }
    }
    return catalog;
}

Result getSourceView(const std::string &sourceKey, std::string &view) {
    return read<std::string>([sourceKey](std::string &output) {
        return g_database.getSourceView(sourceKey, output) ? RESULT_OK : RESULT_FILE_ERROR;
    }, view);
}

void setSourceView(const std::string &sourceKey, const std::string &view) {
    post("source view " + sourceKey, [=] { g_database.setSourceView(sourceKey, view); });
}

// Gives the records of the level with from <= time < to, also the ones that are
// not in the files yet. There can be more of the same time.
static void readRecords(const Source &source, const FieldInfo &info, int level, int64_t from, int64_t to,
                        const std::function<void(int64_t time, const Record &record)> &onRecord) {
    auto add = [&](int64_t time, const Record &record) {
        if (time >= from && time < to) {
            onRecord(time, record);
        }
    };

    std::string folder = getSummaryFolder(source.key);
    uint32_t period = LEVEL_PERIODS[level];
    SummaryReader reader;
    reader.wantsRecords = [&](const FieldInfo &field, int64_t time, uint32_t count) {
        return field.isSame(info) && time < to && time + (int64_t)count * period > from;
    };
    reader.onRecords = [&](const FieldInfo &, int64_t time, const Record *records, uint32_t count) {
        for (uint32_t i = 0; i < count; i++) {
            add(time + (int64_t)i * period, records[i]);
        }
    };
    for (int64_t day : getSummaryDays(folder, level)) {
        if (day < to && day + SECONDS_PER_DAY > from) {
            readSummaryFile(getSummaryFilePath(folder, day, level), reader);
        }
    }

    SourceRecording *recording = findRecording(source.id);
    if (recording) {
        moveRecords(*recording);
        for (const auto &field : recording->fields) {
            if (!field.field.info.isSame(info)) {
                continue;
            }
            for (const auto &record : field.pending[level]) {
                add(record.time, record.record);
            }
            TimedRecord record;
            if (level > 0 && field.rollups[level].get(record)) {
                add(record.time, record.record);
            }
        }
    }
}

void readSummary(const Source &source, const FieldInfo &info, int64_t from, int64_t to, uint32_t maxPoints, std::vector<DataPoint> &data) {
    bool bits = info.bits > 0;

    int level;
    PointRange range = getPointRange(from, to, maxPoints, level);
    std::vector<Record> points(range.count, EMPTY_RECORD);

    readRecords(source, info, level, range.start, range.end(), [&](int64_t time, const Record &record) {
        addRecord(points[(size_t)((time - range.start) / range.period)], record, bits);
    });

    for (size_t i = 0; i < points.size(); i++) {
        if (points[i].validTime > 0) {
            data.push_back({ (double)(range.start + (int64_t)i * range.period), (double)range.period, points[i] });
        }
    }
}

std::shared_ptr<const UnwrittenSamples> makeReadable(DetailWriter &writer, const FieldInfo &info) {
    bool ok = writer.flushFile();
    if (writer.takeChanged()) {
        ok = g_database.setFile(writer.getFile()) && ok;
    }
    if (!ok) {
        onWriteResult(false, "write error");
    }
    auto unwritten = std::make_shared<UnwrittenSamples>();
    return writer.getUnwritten(info, *unwritten) ? unwritten : nullptr;
}

void flushDetail(const Source &source) {
    SourceRecording *recording = findRecording(source.id);
    if (!recording) {
        return;
    }
    for (auto &rule : recording->rules) {
        if (!storeFile(*rule->writer, false)) {
            onWriteResult(false, "write error");
        }
    }
    flushRecording(source.id);
}

// unwritten: the samples that are not in the files yet
static bool getDetailParts(const Source &source, const FieldInfo &info, double from, double to, const std::vector<UnwrittenRun> &unwritten,
                           std::vector<DetailPart> &parts) {
    std::vector<DetailFile> files;
    if (!g_database.getFiles(source.id, from, to, files)) {
        return false;
    }
    if (std::none_of(files.begin(), files.end(), [](const DetailFile &file) { return file.recordingId != 0; }) &&
        std::none_of(unwritten.begin(), unwritten.end(), [](const UnwrittenRun &run) { return run.recordingId != 0; })) {
        // a field has only one rule at any time
        for (const auto &file : files) {
            parts.push_back({ g_folder + "/" + file.path, from, to });
        }
        for (const auto &run : unwritten) {
            parts.push_back({ "", from, to, run.samples });
        }
        return true;
    }

    std::vector<DetailRun> runs;
    for (const auto &file : files) {
        std::string path = g_folder + "/" + file.path;
        bool isFirst = true;
        DetailReader reader;
        reader.onChunk = [&](const DetailChunk &chunk) {
            double end = chunk.time + chunk.count * chunk.realPeriod;
            if (!isFirst && runs.back().period == chunk.period && fabs(chunk.time - runs.back().to) <= MAX_DETAIL_TIME_STEP) {
                runs.back().to = end;
            } else {
                runs.push_back({ path, file.recordingId, chunk.time, end, chunk.period });
            }
            isFirst = false;
        };
        readDetailFile(path, info, from, to, reader);
    }
    for (const auto &run : unwritten) {
        auto samples = std::make_shared<UnwrittenSamples>(*run.samples);
        // they go on where the file ends, not a part of a sample before or after it
        for (const auto &written : runs) {
            if (written.recordingId == run.recordingId && written.period == samples->period &&
                fabs(written.to - samples->time) <= MAX_DETAIL_TIME_STEP) {
                samples->time = written.to;
            }
        }
        double end = samples->time + samples->samples.size() * samples->realPeriod;
        runs.push_back({ "", run.recordingId, samples->time, end, samples->period, samples });
    }
    parts = selectDetailParts(std::move(runs), from, to);
    return true;
}

bool getDetailParts(const Source &source, const FieldInfo &info, double from, double to, std::vector<DetailPart> &parts) {
    return getDetailParts(source, info, from, to, {}, parts);
}

// Also the samples that are not in the files yet. The history page asks for the newest ones many times a second.
static bool getReadableDetailParts(const Source &source, const FieldInfo &info, double from, double to, std::vector<DetailPart> &parts) {
    std::vector<UnwrittenRun> unwritten;
    if (SourceRecording *recording = findRecording(source.id)) {
        for (auto &rule : recording->rules) {
            auto samples = makeReadable(*rule->writer, info);
            if (samples) {
                unwritten.push_back({ 0, samples });
            }
        }
        makeRecordingReadable(source.id, info, unwritten);
    }
    return getDetailParts(source, info, from, to, unwritten, parts);
}

// The time of a second that has samples of the detail, from the first to the last of them.
struct DetailTime {
    double from = INFINITY;
    double to = -INFINITY;
};

// The number of samples of the detail with from <= time < to and the time they have in
// each second, from the one from is in.
static void scanDetail(const std::vector<DetailPart> &parts, const FieldInfo &info, double from, double to, uint64_t &numSamples,
                       std::vector<DetailTime> &seconds) {
    int64_t firstSecond = (int64_t)floor(from);
    seconds.assign((size_t)((int64_t)ceil(to) - firstSecond), DetailTime());
    numSamples = 0;
    DetailReader reader;
    reader.onChunk = [&](const DetailChunk &chunk) {
        numSamples += chunk.count;
        double end = chunk.time + chunk.count * chunk.realPeriod;
        int64_t last = (int64_t)floor(end - 0.5 * chunk.realPeriod) - firstSecond;
        for (int64_t i = std::max<int64_t>((int64_t)floor(chunk.time) - firstSecond, 0); i <= last && i < (int64_t)seconds.size(); i++) {
            double second = (double)(firstSecond + i);
            seconds[(size_t)i].from = std::min(seconds[(size_t)i].from, std::max(chunk.time, second));
            seconds[(size_t)i].to = std::max(seconds[(size_t)i].to, std::min(end, second + 1));
        }
    };
    for (const auto &part : parts) {
        readDetailPart(part, info, reader);
    }
}

// All the samples.
static void readSamplePoints(const std::vector<DetailPart> &parts, const FieldInfo &info, std::vector<DataPoint> &data) {
    DetailReader reader;
    reader.onRecord = [&](double time, double length, const Record &record) {
        if (record.validTime > 0) {
            data.push_back({ time, length, record, true });
        }
    };
    for (const auto &part : parts) {
        readDetailPart(part, info, reader);
    }
}

// The same as at most maxPoints points of an equal length. A sample that is longer than they are is
// a point of its own, e.g. a second of the summary in a recording that also has fast samples.
static void readDetailPoints(const std::vector<DetailPart> &parts, const FieldInfo &info, double from, double to, uint32_t maxPoints,
                             std::vector<DataPoint> &data) {
    // the samples of a chunk can end and start in the middle of a point
    uint32_t numLongChunks = 0;
    DetailReader chunks;
    chunks.onChunk = [&](const DetailChunk &chunk) { numLongChunks += chunk.realPeriod > (to - from) / maxPoints; };
    for (const auto &part : parts) {
        readDetailPart(part, info, chunks);
    }
    uint32_t count = maxPoints - std::min(2 * numLongChunks, maxPoints / 2);

    double length = (to - from) / count;
    std::vector<Record> points(count, EMPTY_RECORD);
    DetailReader reader;
    reader.maxRecordTime = length / 4;
    reader.onRecord = [&](double time, double sampleLength, const Record &record) {
        if (sampleLength > length) {
            if (record.validTime > 0) {
                data.push_back({ time, sampleLength, record, true });
            }
            return;
        }
        double index = std::clamp(floor((time - from) / length), 0.0, (double)(count - 1));
        addRecord(points[(size_t)index], record, info.bits > 0);
    };
    for (const auto &part : parts) {
        readDetailPart(part, info, reader);
    }
    for (size_t i = 0; i < points.size(); i++) {
        if (points[i].validTime > 0) {
            data.push_back({ from + i * length, length, points[i] });
        }
    }
}

static void sortPoints(std::vector<DataPoint> &data, uint32_t maxPoints) {
    std::stable_sort(data.begin(), data.end(), [](const DataPoint &a, const DataPoint &b) { return a.time < b.time; });
    if (data.size() > maxPoints) {
        data.resize(maxPoints);
    }
}

void readPartPoints(const std::vector<DetailPart> &parts, const FieldInfo &info, double from, double to, uint32_t maxPoints,
                    std::vector<DataPoint> &data) {
    uint64_t numSamples = 0;
    DetailReader reader;
    reader.onChunk = [&](const DetailChunk &chunk) { numSamples += chunk.count; };
    for (const auto &part : parts) {
        readDetailPart(part, info, reader);
    }
    if (numSamples <= maxPoints) {
        readSamplePoints(parts, info, data);
    } else {
        readDetailPoints(parts, info, from, to, maxPoints, data);
        sortPoints(data, maxPoints);
    }
}

Result findField(const std::string &sourceKey, const std::string &fieldName, Source &source, FieldInfo &info) {
    Result result = findSource(sourceKey, source);
    if (result != RESULT_OK) {
        return result;
    }
    std::vector<Field> fields;
    if (!g_database.getFields(source.id, fields)) {
        return RESULT_FILE_ERROR;
    }
    auto found = std::find_if(fields.begin(), fields.end(), [&](const Field &f) { return f.info.name == fieldName; });
    if (found == fields.end()) {
        return RESULT_NOT_FOUND;
    }
    info = found->info;
    return RESULT_OK;
}

static Result getDatabaseResult(bool ok) {
    return ok ? RESULT_OK : RESULT_FILE_ERROR;
}

Result extendToSamples(const std::string &sourceKey, const std::string &fieldName, double period, bool before, bool after, TimeRange &range) {
    return read<TimeRange>([=](TimeRange &output) {
        Source source;
        FieldInfo info;
        Result result = findField(sourceKey, fieldName, source, info);
        if (result != RESULT_OK) {
            return result;
        }
        auto getParts = [&](double from, double to, std::vector<DetailPart> &parts) {
            return getReadableDetailParts(source, info, from, to, parts);
        };
        output = range;
        return getDatabaseResult(extendToSamples(getParts, info, period, before, after, output));
    }, range);
}

static Result readPoints(const Source &source, const FieldInfo &info, double from, double to, uint32_t maxPoints,
                         std::vector<DataPoint> &data) {
    int64_t firstSecond = (int64_t)floor(from);
    int64_t lastSecond = (int64_t)ceil(to);
    if (to <= from) {
        return RESULT_OK;
    }
    if ((to - from) / maxPoints >= 1) {
        readSummary(source, info, firstSecond, lastSecond, maxPoints, data);
        return RESULT_OK;
    }

    std::vector<DetailPart> parts;
    if (!getReadableDetailParts(source, info, from, to, parts)) {
        return RESULT_FILE_ERROR;
    }
    uint64_t numSamples;
    std::vector<DetailTime> seconds;
    scanDetail(parts, info, from, to, numSamples, seconds);

    // Where there are no samples the points are the seconds of the summary, or the part of
    // the second before the first sample and after the last one.
    double minPart = std::max((to - from) / maxPoints, MIN_SUMMARY_PART);
    size_t numParts = 0;
    auto addParts = [&](size_t i, const DataPoint &point) {
        double second = (double)(firstSecond + (int64_t)i);
        const std::pair<double, double> parts[] = {
            { std::max(second, from), seconds[i].from }, { seconds[i].to, std::min(second + 1, to) }
        };
        for (auto [start, end] : parts) {
            if (end - start >= minPart) {
                DataPoint part = point;
                part.time = start;
                part.length = end - start;
                part.record.validTime *= (float)part.length;
                data.push_back(part);
                numParts++;
            }
        }
    };
    // the first or the last second can be in the time only between two samples
    auto isShort = [&](size_t i) {
        double second = (double)(firstSecond + (int64_t)i);
        return numSamples > 0 && std::min(second + 1, to) - std::max(second, from) < minPart;
    };
    auto hasMissing = [&](const DetailTime &detail) {
        double second = (double)(firstSecond + (&detail - seconds.data()));
        if (detail.from > detail.to) {
            return !isShort((size_t)(&detail - seconds.data()));
        }
        return detail.from - std::max(second, from) >= minPart ||
            std::min(second + 1, to) - detail.to >= minPart;
    };
    if (std::any_of(seconds.begin(), seconds.end(), hasMissing)) {
        std::vector<DataPoint> summary;
        readSummary(source, info, firstSecond, lastSecond, (uint32_t)seconds.size() + 1, summary);
        for (const auto &point : summary) {
            size_t i = (size_t)((int64_t)point.time - firstSecond);
            if (i < seconds.size()) {
                if (seconds[i].from > seconds[i].to) {
                    if (!isShort(i)) {
                        data.push_back(point);
                    }
                } else {
                    addParts(i, point);
                }
            }
        }
    }

    if (numSamples > 0) {
        if (numSamples + data.size() <= maxPoints) {
            readSamplePoints(parts, info, data);
        } else {
            // the seconds are not more than the points they are in the place of
            readDetailPoints(parts, info, from, to, maxPoints - (uint32_t)std::min<size_t>(numParts, maxPoints / 2), data);
        }
    }
    sortPoints(data, maxPoints);
    return RESULT_OK;
}

// Gives what has its middle in the range: the samples of the detail (or blocks of them), and where there is no detail
// the seconds of the summary, or the parts of them.
static bool readMeasured(const Source &source, const FieldInfo &info, double from, double to, const std::function<void(const Record &record)> &onRecord) {
    int64_t firstSecond = (int64_t)floor(from);
    int64_t lastSecond = std::max((int64_t)ceil(to), firstSecond + 1);
    std::vector<DetailPart> parts;
    if (!getReadableDetailParts(source, info, (double)firstSecond - MAX_SAMPLE_PERIOD, (double)lastSecond, parts)) {
        return false;
    }

    uint64_t numSamples;
    std::vector<DetailTime> seconds;
    scanDetail(parts, info, (double)firstSecond, (double)lastSecond, numSamples, seconds);
    bool isAnyMissing = std::any_of(seconds.begin(), seconds.end(), [&](const DetailTime &detail) {
        double second = (double)(firstSecond + (&detail - seconds.data()));
        return detail.from > detail.to || detail.from - second >= MIN_SUMMARY_PART || second + 1 - detail.to >= MIN_SUMMARY_PART;
    });
    if (isAnyMissing) {
        std::vector<DataPoint> summary;
        readSummary(source, info, firstSecond, lastSecond, (uint32_t)seconds.size() + 1, summary);
        auto addPart = [&](const DataPoint &point, double start, double end) {
            double middle = (start + end) / 2;
            if (end - start >= MIN_SUMMARY_PART && middle >= from && middle <= to) {
                Record record = point.record;
                record.validTime *= (float)(end - start);
                onRecord(record);
            }
        };
        for (const auto &point : summary) {
            size_t i = (size_t)((int64_t)point.time - firstSecond);
            if (i >= seconds.size()) {
                continue;
            }
            if (seconds[i].from > seconds[i].to) {
                addPart(point, point.time, point.time + 1);
            } else {
                addPart(point, point.time, seconds[i].from);
                addPart(point, seconds[i].to, point.time + 1);
            }
        }
    }

    selectMiddles(parts, from, to);
    DetailReader reader;
    reader.maxRecordTime = INFINITY;
    reader.onRecord = [&](double, double, const Record &record) { onRecord(record); };
    for (const auto &part : parts) {
        readDetailPart(part, info, reader);
    }
    return true;
}

static Result readStatistics(const std::string &sourceKey, const std::string &fieldName, double from, double to, Statistics &statistics) {
    Source source;
    FieldInfo info;
    Result result = findField(sourceKey, fieldName, source, info);
    if (result != RESULT_OK) {
        return result;
    }
    if (info.bits > 0) {
        return RESULT_NOT_FOUND;
    }

    if (to - from <= MAX_DETAIL_STATISTICS_TIME) {
        return getDatabaseResult(readMeasured(source, info, from, to, [&](const Record &record) { statistics.add(record); }));
    }

    auto addRecords = [&](int level, int64_t start, int64_t end) {
        if (start < end) {
            readRecords(source, info, level, start, end, [&](int64_t, const Record &record) { statistics.add(record); });
        }
    };
    // the hours, and the seconds before and after them
    const int hours = NUM_LEVELS - 1;
    const int64_t hour = LEVEL_PERIODS[hours];
    int64_t start = (int64_t)ceil(from - 0.5);
    int64_t end = (int64_t)floor(to - 0.5) + 1;
    int64_t firstHour = floorTime(start + hour - 1, hour);
    int64_t endHour = floorTime(end, hour);
    if (firstHour < endHour) {
        addRecords(0, start, firstHour);
        addRecords(hours, firstHour, endHour);
        addRecords(0, endHour, end);
    } else {
        addRecords(0, start, end);
    }
    return RESULT_OK;
}

Result getStatistics(const std::string &sourceKey, const std::string &fieldName, double from, double to, Statistics &statistics) {
    return read<Statistics>([=](Statistics &output) { return readStatistics(sourceKey, fieldName, from, to, output); }, statistics);
}

// The parts with the samples that have their middle in the range.
static Result getMeasuredParts(const std::string &sourceKey, const std::string &fieldName, double from, double to, FieldInfo &info,
                               std::vector<DetailPart> &parts) {
    Source source;
    Result result = findField(sourceKey, fieldName, source, info);
    if (result != RESULT_OK) {
        return result;
    }
    if (info.bits > 0) {
        return RESULT_NOT_FOUND;
    }
    flushDetail(source);
    if (!getDetailParts(source, info, from - MAX_SAMPLE_PERIOD, to, parts)) {
        return RESULT_FILE_ERROR;
    }
    selectMiddles(parts, from, to);
    return RESULT_OK;
}

Result getSamples(const std::string &sourceKey, const std::string &fieldName, double from, double to, uint32_t maxCount,
                  Samples &samples) {
    return read<Samples>([=](Samples &output) {
        FieldInfo info;
        std::vector<DetailPart> parts;
        Result result = getMeasuredParts(sourceKey, fieldName, from, to, info, parts);
        return result == RESULT_OK ? getDatabaseResult(readSamples(parts, info, maxCount, output)) : result;
    }, samples);
}

Result openSamples(const std::string &sourceKey, const std::string &fieldName, double from, double to,
                   std::shared_ptr<analysis::SampleReader> &reader) {
    return read<std::shared_ptr<analysis::SampleReader>>([=](std::shared_ptr<analysis::SampleReader> &output) {
        FieldInfo info;
        std::vector<DetailPart> parts;
        Result result = getMeasuredParts(sourceKey, fieldName, from, to, info, parts);
        if (result == RESULT_OK) {
            output = std::make_shared<DetailSampleReader>(parts, info, MAX_MEASURED_SAMPLES);
        }
        return result;
    }, reader);
}

static Result readSampleAt(const std::string &sourceKey, const std::string &fieldName, double time, DataPoint &point) {
    Source source;
    FieldInfo info;
    Result result = findField(sourceKey, fieldName, source, info);
    if (result != RESULT_OK) {
        return result;
    }
    std::vector<DetailPart> parts;
    if (!getReadableDetailParts(source, info, time - MAX_SAMPLE_PERIOD, time + MAX_SAMPLE_PERIOD, parts)) {
        return RESULT_FILE_ERROR;
    }
    if (!readSampleAt(parts, info, time, point)) {
        int64_t second = (int64_t)floor(time);
        std::vector<DataPoint> summary;
        readSummary(source, info, second, second + 1, 1, summary);
        point = summary.empty() ? DataPoint{ time, 0, EMPTY_RECORD } : summary[0];
    }
    return RESULT_OK;
}

Result getSampleAt(const std::string &sourceKey, const std::string &fieldName, double time, DataPoint &point) {
    return read<DataPoint>([=](DataPoint &output) { return readSampleAt(sourceKey, fieldName, time, output); }, point);
}

static Result readData(const std::string &sourceKey, const std::string &fieldName, double from, double to, uint32_t maxPoints,
                       std::vector<DataPoint> &data) {
    Source source;
    FieldInfo info;
    Result result = findField(sourceKey, fieldName, source, info);
    return result == RESULT_OK ? readPoints(source, info, from, to, maxPoints, data) : result;
}

Result getData(const std::string &sourceKey, const std::string &fieldName, double from, double to, uint32_t maxPoints,
               std::vector<DataPoint> &data) {
    return read<std::vector<DataPoint>>([=](std::vector<DataPoint> &output) {
        return readData(sourceKey, fieldName, from, to, maxPoints, output);
    }, data);
}

bool requestData(const std::string &sourceKey, const std::string &fieldName, double from, double to, uint32_t maxPoints,
                 OnData onData) {
    return post("", [=] {
        std::vector<DataPoint> data;
        Result result = readData(sourceKey, fieldName, from, to, maxPoints, data);
        onData(result, data);
    });
}

////////////////////////////////////////////////////////////////////////////////

// Adds the periods of the samples of the field in the range.
static void addSamplePeriods(const std::vector<DetailPart> &parts, const FieldInfo &info, DlogExport::SamplePeriods &periods, bool &isFirst) {
    DetailReader reader;
    reader.onChunk = [&](const DetailChunk &chunk) {
        periods.shortest = isFirst ? chunk.period : std::min(periods.shortest, chunk.period);
        periods.longest = isFirst ? chunk.period : std::max(periods.longest, chunk.period);
        isFirst = false;
    };
    for (const auto &part : parts) {
        readDetailPart(part, info, reader);
    }
}

int getPinNumber(const std::string &sourceKey, const FieldInfo &info, int bit) {
    int fieldIndex = sourceKey == BB3_SOURCE_KEY ? bb3_fields::findField(info.name.c_str()) : -1;
    return fieldIndex != -1 ? bb3_fields::getPinNumber((uint32_t)fieldIndex, bit) : bit + 1;
}

void setExportField(DlogExport::ExportField &field, const Source &source) {
    field.moduleName = source.info.moduleName;
    field.sourceId = source.id;
    const SourceRecording *recording = findRecording(source.id);
    int index = recording ? findField(*recording, field.info) : -1;
    if (index != -1) {
        const FieldRecording &recorded = recording->fields[index];
        field.slotIndex = recording->slotIndex == -1 ? dlog_record::DlogItem::SLOT_BB3 : recording->slotIndex;
        field.fieldIndex = recorded.fieldIndex;
        if (!recorded.multiplier) {
            recording->streams->getFullRange(recorded.fieldIndex, field.rangeMin, field.rangeMax);
        }
    }
}

static Result startExportInThread(const ExportParameters &parameters) {
    if (g_export) {
        return RESULT_BUSY;
    }

    std::vector<Source> sources;
    std::vector<DlogExport::ExportField> fields;
    DlogExport::SamplePeriods samplePeriods;
    bool isFirst = true;
    // of the recording: the fastest field, not a bit field if there is another one
    bool hasRecordingSamples = false;
    bool isRecordingFieldBits = false;
    DlogExport::SamplePeriods recordingPeriods;
    double axisStart = 0;
    double from = parameters.from;
    double to = parameters.to;
    std::string comment;
    int64_t recordingId = parameters.recordingId;
    if (recordingId) {
        Recording recording;
        Result result = getRecordingExport(recordingId, recording, sources);
        if (result != RESULT_OK) {
            return result;
        }
        from = recording.from;
        to = recording.to;
        axisStart = recording.from - recording.triggerTime;
        comment = recording.comment.empty() ? recording.name : recording.comment;
        for (size_t i = 0; i < recording.columns.size(); i++) {
            DlogExport::ExportField field;
            field.info = recording.columns[i].info;
            field.bit = recording.columns[i].bit;
            setExportField(field, sources[i]);
            fields.push_back(field);
            if (parameters.period < 1) {
                std::vector<DetailPart> parts;
                if (!getRecordingParts(recordingId, sources[i], from, to, parts)) {
                    return RESULT_FILE_ERROR;
                }
                DlogExport::SamplePeriods periods;
                bool isEmpty = true;
                addSamplePeriods(parts, field.info, periods, isEmpty);
                if (isEmpty) {
                    continue;
                }
                samplePeriods.shortest = isFirst ? periods.shortest : std::min(samplePeriods.shortest, periods.shortest);
                samplePeriods.longest = isFirst ? periods.longest : std::max(samplePeriods.longest, periods.longest);
                isFirst = false;
                bool isBits = field.info.bits > 0;
                if ((!hasRecordingSamples || (isRecordingFieldBits && !isBits) ||
                                 (isRecordingFieldBits == isBits && periods.shortest < recordingPeriods.shortest))) {
                    hasRecordingSamples = true;
                    isRecordingFieldBits = isBits;
                    recordingPeriods = periods;
                }
            }
        }
    }
    for (const auto &[sourceKey, fieldName] : parameters.fields) {
        Source source;
        DlogExport::ExportField field;
        Result result = findField(sourceKey, fieldName, source, field.info);
        if (result != RESULT_OK) {
            return result;
        }
        flushDetail(source);
        std::vector<DetailPart> parts;
        if (parameters.period < 1) {
            if (!getDetailParts(source, field.info, from, to, parts)) {
                return RESULT_FILE_ERROR;
            }
            addSamplePeriods(parts, field.info, samplePeriods, isFirst);
        }
        setExportField(field, source);
        fields.push_back(field);
        sources.push_back(source);
    }
    size_t numColumns = 0;
    for (const auto &field : fields) {
        numColumns += field.getNumColumns();
    }
    if (numColumns > DlogExport::MAX_COLUMNS) {
        return RESULT_TOO_BIG;
    }
    if (!recordingId && samplePeriods.shortest >= 1) {
        // the seconds of the summary are enough
        samplePeriods = {};
    }

    // Without a period the rows are the samples of the recording, if they have only one (one that was made of a
    // part of the history can have more).
    bool useSamples = parameters.period == 0 && hasRecordingSamples && recordingPeriods.longest <= recordingPeriods.shortest * (1 + 1e-4);
    if (useSamples) {
        samplePeriods.shortest = recordingPeriods.shortest;
    }

    double period = parameters.period;
    if (period == 0) {
        // the periods of the streams are floats: 0.01 again, not 0.0100000005
        double rate = round(1 / samplePeriods.shortest);
        period = fabs(rate * samplePeriods.shortest - 1) < 1e-6 ? 1 / rate : samplePeriods.shortest;
    }
    auto readField = [recordingId, sources, fields](size_t i, double readFrom, double readTo, uint32_t maxPoints, std::vector<DataPoint> &data) {
        const FieldInfo &info = fields[i].info;
        return (recordingId ? readRecordingPoints(recordingId, sources[i], info, readFrom, readTo, maxPoints, data) :
                              readPoints(sources[i], info, readFrom, readTo, maxPoints, data)) == RESULT_OK;
    };
    auto newExport = std::make_unique<DlogExport>(parameters.filePath, comment, from, to, period, samplePeriods, fields, readField);
    newExport->setAxisStart(axisStart);
    if (useSamples) {
        newExport->useSamples([recordingId, sources, fields](size_t i, double readFrom, double readTo, std::vector<Block> &blocks) {
            return readRecordingSamples(recordingId, sources[i], fields[i].info, readFrom, readTo, blocks);
        });
    }
    uint64_t size = newExport->getFileSize();
    if (size > DlogExport::MAX_FILE_SIZE) {
        return RESULT_TOO_BIG;
    }
    std::error_code ec;
    fs::space_info space = fs::space(fs::u8path(g_folder), ec);
    if (!ec && size + MIN_FREE_SPACE > space.available) {
        return RESULT_DISK_FULL;
    }
    if (!newExport->start()) {
        return RESULT_FILE_ERROR;
    }

    g_export = std::move(newExport);
    g_exportStart = from;
    g_exportEnd = to;
    g_exportedRecordingId = recordingId;
    g_exportStatus.state = EXPORT_RUNNING;
    g_exportStatus.period = period;
    g_exportStatus.filePath = parameters.filePath;
    return RESULT_OK;
}

Result getExportStatus(ExportStatus &status) {
    return read<ExportStatus>([](ExportStatus &output) {
        output = g_exportStatus;
        if (g_export) {
            output.progress = g_export->getProgress();
        }
        return RESULT_OK;
    }, status);
}

////////////////////////////////////////////////////////////////////////////////

Result getEvents(double from, double to, uint32_t count, uint32_t offset, std::vector<Event> &events,
                 const std::vector<std::string> &types) {
    return read<std::vector<Event>>([=](std::vector<Event> &output) {
        return g_database.getEvents(from, to, count, offset, output, types) ? RESULT_OK : RESULT_FILE_ERROR;
    }, events);
}

// A file goes on after a pause of its rule: the parts of its time without the pauses.
static void addRecordedRanges(TimeRange range, const std::vector<Event> &ruleEvents, std::vector<TimeRange> &ranges) {
    for (size_t i = 0; i + 1 < ruleEvents.size(); i++) {
        const Event &stopped = ruleEvents[i];
        const Event &started = ruleEvents[i + 1];
        if (stopped.type != EVENT_DETAIL_STOPPED || started.type != EVENT_DETAIL_STARTED || started.time <= range.from) {
            continue;
        }
        if (stopped.time > range.from) {
            ranges.push_back({ range.from, std::min(stopped.time, range.to) });
        }
        range.from = started.time;
        if (range.from >= range.to) {
            return;
        }
    }
    ranges.push_back(range);
}

static Result readDetailRanges(const std::vector<std::string> &sourceKeys, double from, double to, std::vector<TimeRange> &ranges) {
    std::vector<TimeRange> files;
    for (const auto &key : sourceKeys) {
        Source source;
        Result result = findSource(key, source);
        if (result == RESULT_NOT_FOUND) {
            continue;
        }
        std::vector<DetailFile> sourceFiles;
        if (result != RESULT_OK || !g_database.getFiles(source.id, from, to, sourceFiles)) {
            return RESULT_FILE_ERROR;
        }
        // of the rules by their names, "": of the recordings
        std::map<std::string, std::vector<TimeRange>> sourceRanges;
        for (const auto &file : sourceFiles) {
            sourceRanges[file.rule].push_back({ file.from, file.to });
        }
        // also the samples that are not in the files yet
        if (SourceRecording *recording = findRecording(source.id)) {
            for (const auto &rule : recording->rules) {
                TimeRange range;
                if (rule->writer->getTimeRange(range.from, range.to)) {
                    sourceRanges[rule->writer->getFile().rule].push_back(range);
                }
            }
            addRecordingTimeRange(source.id, sourceRanges[""]);
        }
        for (const auto &[rule, ruleRanges] : sourceRanges) {
            std::vector<Event> events;
            if (!rule.empty() && !g_database.getRuleEvents(source.id, rule, from, to, events)) {
                return RESULT_FILE_ERROR;
            }
            for (const auto &range : ruleRanges) {
                if (range.from < to && range.to > from) {
                    addRecordedRanges(range, events, files);
                }
            }
        }
    }
    std::sort(files.begin(), files.end(), [](const TimeRange &a, const TimeRange &b) { return a.from < b.from; });
    for (const auto &file : files) {
        if (!ranges.empty() && file.from <= ranges.back().to + MAX_DETAIL_TIME_STEP) {
            ranges.back().to = std::max(ranges.back().to, file.to);
        } else {
            ranges.push_back(file);
        }
    }
    return RESULT_OK;
}

Result getDetailRanges(const std::vector<std::string> &sourceKeys, double from, double to, std::vector<TimeRange> &ranges) {
    return read<std::vector<TimeRange>>([=](std::vector<TimeRange> &output) {
        return readDetailRanges(sourceKeys, from, to, output);
    }, ranges);
}

////////////////////////////////////////////////////////////////////////////////

Result startExport(const ExportParameters &parameters) {
    return change([=] { return startExportInThread(parameters); });
}

Result abortExport() {
    return change([] {
        endExport(EXPORT_ABORTED);
        return RESULT_OK;
    });
}

Result getRules(const std::string &sourceKey, std::vector<Rule> &rules) {
    return read<std::vector<Rule>>([=](std::vector<Rule> &output) {
        Source source;
        Result result = findSource(sourceKey, source);
        return result != RESULT_OK ? result : getDatabaseResult(g_database.getRules(source.id, output));
    }, rules);
}

static Result setRuleInThread(const std::string &sourceKey, const Rule &rule) {
    Source source;
    Result result = findSource(sourceKey, source);
    if (result != RESULT_OK) {
        return result;
    }
    std::vector<Field> fields;
    if (!g_database.getFields(source.id, fields)) {
        return RESULT_FILE_ERROR;
    }
    auto isSampled = [&](const std::string &name) {
        return std::any_of(fields.begin(), fields.end(), [&](const Field &field) { return field.info.name == name; });
    };
    if (!std::all_of(rule.fields.begin(), rule.fields.end(), isSampled)) {
        return RESULT_NOT_FOUND;
    }
    // the fields of a module that is not here now can't be checked
    SourceRecording *recording = findRecording(source.id);
    Module *module = recording && recording->slotIndex >= 0 ? modules::getModule(recording->slotIndex) : nullptr;
    Condition condition;
    condition.parse(rule.condition);
    for (const auto &term : condition.getTerms()) {
        if (recording && !isSampled(term.field) && !(module && module->findModuleField(term.field.c_str()) >= 0)) {
            return RESULT_NOT_FOUND;
        }
    }

    if (!g_database.setRule(source.id, rule)) {
        return RESULT_FILE_ERROR;
    }
    if (recording) {
        startRules(*recording, "rules changed");
    }
    g_retentionNeeded = true;
    return RESULT_OK;
}

Result setRule(const std::string &sourceKey, const Rule &rule) {
    return change([=] { return setRuleInThread(sourceKey, rule); });
}

Result deleteRule(const std::string &sourceKey, const std::string &name) {
    return change([=] {
        Source source;
        Result result = findSource(sourceKey, source);
        if (result != RESULT_OK) {
            return result;
        }
        if (!g_database.deleteRule(source.id, name)) {
            return RESULT_NOT_FOUND;
        }
        SourceRecording *recording = findRecording(source.id);
        if (recording) {
            startRules(*recording, "rules changed");
        }
        return RESULT_OK;
    });
}

Result restoreDefaultRules(const std::string &sourceKey) {
    return change([=] {
        Source source;
        Result result = findSource(sourceKey, source);
        if (result != RESULT_OK) {
            return result;
        }
        bool isChanged;
        if (!g_database.restoreDefaultRules(source.id, isChanged)) {
            return RESULT_FILE_ERROR;
        }
        SourceRecording *recording = findRecording(source.id);
        if (recording && isChanged) {
            startRules(*recording, "rules changed");
        }
        g_retentionNeeded = true;
        return RESULT_OK;
    });
}

Result getProtectedRanges(std::vector<ProtectedRange> &ranges) {
    return read<std::vector<ProtectedRange>>([](std::vector<ProtectedRange> &output) {
        return getDatabaseResult(g_database.getProtectedRanges(output));
    }, ranges);
}

Result addProtectedRange(const ProtectedRange &range) {
    return change([=] { return getDatabaseResult(g_database.addProtectedRange(range)); });
}

Result deleteProtectedRange(double from, double to) {
    return change([=] {
        g_retentionNeeded = true;
        return g_database.deleteProtectedRange(from, to) ? RESULT_OK : RESULT_NOT_FOUND;
    });
}

Result deleteRange(double from, double to, const std::string &sourceKey) {
    return change([=] { return deleteInThread(from, to, sourceKey); });
}

Result getUsage(Usage &usage) {
    return read<Usage>([](Usage &output) {
        std::vector<StoredFile> files;
        if (!getDiskSpace(output.diskSize, output.freeSpace) || !getStoredFiles(files)) {
            return RESULT_FILE_ERROR;
        }
        output.limits = getLimits();
        std::vector<Recording> recordings;
        if (!g_database.getRecordings(recordings)) {
            return RESULT_FILE_ERROR;
        }
        for (const auto &recording : recordings) {
            output.recordingsSize += recording.size;
        }
        output.size = getDatabaseSize();
        for (const auto &file : files) {
            output.size += file.size;
            Usage::SourceSize &source = output.sources[file.source];
            source.size += file.size;
            if (!file.rule.empty()) {
                source.rules[file.rule] += file.size;
            }
        }
        return RESULT_OK;
    }, usage);
}

static bool writeLimits(const Limits &limits) {
    return g_database.setSetting("max_size", limits.maxSize) && g_database.setSetting("min_free", limits.minFree);
}

Result setLimits(const Limits &limits) {
    return change([=] {
        g_retentionNeeded = true;
        return getDatabaseResult(writeLimits(limits));
    });
}

Result restoreDefaultSettings() {
    return change([] {
        std::vector<Source> sources;
        std::vector<int64_t> changedSources;
        bool ok = g_database.getSources(sources) && g_database.begin() && writeLimits(Limits());
        for (const auto &source : sources) {
            bool isChanged = false;
            ok = ok && g_database.restoreDefaultRules(source.id, isChanged);
            if (isChanged) {
                changedSources.push_back(source.id);
            }
        }
        if (!ok || !g_database.commit()) {
            g_database.rollback();
            return RESULT_FILE_ERROR;
        }
        for (int64_t sourceId : changedSources) {
            if (SourceRecording *recording = findRecording(sourceId)) {
                startRules(*recording, "rules changed");
            }
        }
        g_retentionNeeded = true;
        return RESULT_OK;
    });
}

} // namespace history
} // namespace eez
