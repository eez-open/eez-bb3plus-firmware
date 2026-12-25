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

/*
 * Unit tests of the recordings of the field history (src/bb3/history): the samples made for
 * them, their files, their place in the database and where they are read from.
 */

#include <math.h>
#include <stdint.h>

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <bb3/history/database.h>
#include <bb3/history/detail_file.h>
#include <bb3/history/detail_parts.h>
#include <bb3/history/detail_recorder.h>
#include <bb3/history/detail_writer.h>
#include <bb3/history/recording_sampler.h>

#include "test.h"

using namespace eez::history;
namespace fs = std::filesystem;

namespace {

bool isNear(double a, double b, double tolerance = 1e-6) {
    return fabs(a - b) <= tolerance;
}

struct TestFolder {
    std::string path;

    TestFolder() {
        auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = (fs::temp_directory_path() / ("bb3-recordings-" + std::to_string(stamp))).u8string();
        fs::create_directories(path);
    }
    ~TestFolder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

struct Sample {
    double time;
    float value;
};

// Fields with readings of the value of their time (seconds), given in chunks as the history
// thread gets them, and the samples of the recording.
struct Sampling {
    struct Source {
        double period;
        // the clock of the module: how much longer its readings are
        double clockError = 0;
        // the time of the next reading
        double next = 0;
        bool isLost = false;
    };

    std::vector<Source> sources;
    RecordingSampler sampler;
    std::vector<std::vector<Sample>> samples;
    std::vector<double> periods;
    std::vector<int> numGaps;
    double now;

    static RecordingSampler::Parameters getParameters(double period, double before, double duration, bool isImmediate, size_t count) {
        RecordingSampler::Parameters parameters;
        parameters.period = period;
        parameters.before = before;
        parameters.duration = duration;
        parameters.isImmediate = isImmediate;
        parameters.bits.resize(count);
        return parameters;
    }

    Sampling(const std::vector<Source> &sources, double period, double before, double duration, bool isImmediate, double start = 100)
        : sources(sources), sampler(getParameters(period, before, duration, isImmediate, sources.size()), start), samples(sources.size()),
          periods(sources.size()), numGaps(sources.size()), now(start) {
        for (size_t i = 0; i < sources.size(); i++) {
            // not at the same time
            this->sources[i].next = start - 0.0103 * (double)(i + 1);
        }
        sampler.onSamples = [this](int field, Block &&block) {
            numGaps[field] += block.gap ? 1 : 0;
            periods[field] = block.period;
            for (size_t i = 0; i < block.values.size(); i++) {
                samples[field].push_back({ block.time + i * block.period, block.values[i] });
            }
        };
    }

    void run(double seconds) {
        for (int i = 0; i < (int)lround(seconds / 0.05); i++) {
            now += 0.05;
            for (size_t j = 0; j < sources.size(); j++) {
                Source &source = sources[j];
                double period = source.period * (1 + source.clockError);
                // the period is the one of the stream, only the time is of the clock of BB3+
                Block block;
                block.time = source.next;
                block.period = source.period;
                for (; source.next + period <= now; source.next += period) {
                    // its middle
                    block.values.push_back((float)(source.next + period / 2));
                }
                if (!block.values.empty() && !source.isLost) {
                    sampler.addReadings((int)j, block);
                }
            }
            sampler.process(now);
        }
    }

    // all the samples, at start + i * period
    void check(size_t field, double start, double period, size_t count, double tolerance) {
        const auto &all = samples[field];
        CHECK_EQ(all.size(), count);
        for (size_t i = 0; i < all.size(); i++) {
            // the value is the middle of the sample
            if (!isNear(all[i].time, start + i * period, tolerance) || !isNear(all[i].value, all[i].time + period / 2, tolerance + 1e-4)) {
                FAIL("sample %d at %f is %f", (int)i, all[i].time, all[i].value);
                break;
            }
        }
    }
};

} // namespace

////////////////////////////////////////////////////////////////////////////////
// Samples

TEST(history_averager_of_a_part_of_a_reading) {
    // 2.5 readings in a sample
    Averager averager(0.0025, false);
    Block samples;
    std::vector<float> all;
    for (int i = 0; i < 100; i++) {
        if (averager.add({ i * 0.001, 0, 0.001, i == 0, { (float)i } }, samples)) {
            CHECK(isNear(samples.time, all.size() * 0.0025) && isNear(samples.period, 0.0025, 1e-9));
            all.insert(all.end(), samples.values.begin(), samples.values.end());
        }
    }
    CHECK_EQ(all.size(), 40);
    CHECK(all.size() == 40 && isNear(all[0], (0 + 1 + 2 * 0.5) / 2.5) && isNear(all[1], (2 * 0.5 + 3 + 4) / 2.5));
}

TEST(history_clock_averager) {
    ClockAverager averager(10, 0.01, false);
    // the readings are not at the times of the samples: 9.9985 ...
    std::vector<Block> samples;
    Block readings = { 9.9985, 0, 0.001, true, {} };
    for (int i = 0; i < 50; i++) {
        readings.values.push_back((float)i);
    }
    averager.add(readings);
    averager.take(10.05, samples);
    CHECK_EQ(samples.size(), 1);
    CHECK(samples.size() == 1 && samples[0].time == 10 && samples[0].gap && samples[0].values.size() == 5);
    if (samples.size() == 1 && samples[0].values.size() == 5) {
        // half of the readings 1 and 11, and 2 - 10
        CHECK(isNear(samples[0].values[0], 6, 1e-4) && isNear(samples[0].values[1], 16, 1e-4));
        // the readings until 10.0485
        CHECK(isNear(samples[0].values[4], (41 * 0.5 + 42 + 43 + 44 + 45 + 46 + 47 + 48 + 49) / 8.5, 1e-4));
    }

    // a break of two samples: a gap
    samples.clear();
    averager.add({ 10.07, 0, 0.001, true, std::vector<float>(20, 5.0f) });
    averager.take(INFINITY, samples);
    CHECK(samples.size() == 1 && samples[0].gap && isNear(samples[0].time, 10.07) && samples[0].values == std::vector<float>({ 5, 5 }));
}

TEST(history_recording_starts_when_all_the_fields_are_ready) {
    Sampling s({ { 0.001 }, { 0.0005 } }, 0.02, 0, 1, true);
    s.sampler.setReady(0, 100.1);
    s.run(0.5);
    CHECK(!s.sampler.isStarted());
    s.sampler.setReady(1, 100.3);
    s.run(0.5);
    CHECK(s.sampler.isStarted() && !s.sampler.isFinished());
    CHECK(s.sampler.getStart() == 100.3 && s.sampler.getTriggerTime() == 100.3 && s.sampler.getEnd() == 101.3);
    s.run(1);
    CHECK(s.sampler.isFinished());
    s.check(0, 100.3, 0.02, 50, 1e-6);
    s.check(1, 100.3, 0.02, 50, 1e-6);
    CHECK(s.numGaps == std::vector<int>({ 1, 1 }));
}

TEST(history_recording_does_not_wait_for_ever) {
    Sampling s({ { 0.001 }, { 0.001 } }, 0.02, 0, 1, true);
    s.sources[1].isLost = true;
    s.sampler.setReady(0, 100.1);
    s.run(RecordingSampler::START_TIMEOUT - 0.1);
    CHECK(!s.sampler.isStarted());
    s.run(5);
    CHECK(s.sampler.isFinished());
    s.check(0, 100.1, 0.02, 50, 1e-6);
    CHECK_EQ(s.samples[1].size(), 0);
}

TEST(history_recording_with_the_time_before_the_trigger) {
    Sampling s({ { 0.001 }, { 0.001 } }, 0.02, 2, 1, false);
    s.sampler.setReady(0, 100);
    s.sampler.setReady(1, 100);
    s.run(10);
    CHECK(!s.sampler.isStarted());
    s.sampler.trigger(109.9);
    s.sampler.trigger(109.95);
    s.run(4);
    CHECK(s.sampler.isFinished() && s.sampler.getTriggerTime() == 109.9);
    s.check(0, 107.9, 0.02, 150, 1e-6);
    s.check(1, 107.9, 0.02, 150, 1e-6);

    // sooner than the time before it
    Sampling early({ { 0.001 } }, 0.02, 2, 1, false);
    early.sampler.setReady(0, 100.5);
    early.run(1);
    early.sampler.trigger(101);
    early.run(3);
    early.check(0, 100.5, 0.02, 75, 1e-6);
}

TEST(history_recording_at_the_rate_of_the_readings) {
    // 1 ms and 2 ms readings for samples of 1 ms: the readings are the samples
    Sampling s({ { 0.001 }, { 0.002 } }, 0.001, 0.5, 1, false);
    s.sampler.setReady(0, 100);
    s.sampler.setReady(1, 100);
    s.run(1);
    s.sampler.trigger(101);
    s.run(3);
    CHECK(s.sampler.isFinished());
    CHECK_EQ(s.samples[0].size(), 1500);
    // (one more: it goes on at the start)
    CHECK(s.samples[1].size() == 750 || s.samples[1].size() == 751);
    for (const auto &samples : s.samples) {
        CHECK(!samples.empty() && isNear(samples[0].time, 100.5, 0.002));
    }
    CHECK(s.periods[0] == 0.001 && s.periods[1] == 0.002);
}

TEST(history_recording_with_the_clocks_of_two_modules) {
    // 600 ppm apart: a second in 28 minutes
    const double SECONDS = 1700;
    Sampling s({ { 0.004, 300e-6 }, { 0.004, -300e-6 } }, 0.02, 0, SECONDS, true);
    s.sampler.setReady(0, 100);
    s.sampler.setReady(1, 100);
    s.run(SECONDS + 3);
    CHECK(s.sampler.isFinished());
    s.check(0, 100, 0.02, (size_t)lround(SECONDS / 0.02), 1e-4);
    s.check(1, 100, 0.02, (size_t)lround(SECONDS / 0.02), 1e-4);

    // a short period: the samples have the clock of their module
    Sampling fast({ { 0.0005, 300e-6 } }, 0.001, 0, 10, true);
    fast.sampler.setReady(0, 100);
    fast.run(13);
    CHECK(isNear(fast.periods[0], 0.001, 1e-9));
    CHECK(fast.samples[0].size() >= 9996 && fast.samples[0].size() <= 9998);
}

TEST(history_recording_is_stopped) {
    Sampling s({ { 0.001 } }, 0.5, 0, 100, true);
    s.sampler.setReady(0, 100);
    s.run(1.3);
    s.sampler.stop(101.3);
    s.run(0.1);
    CHECK(s.sampler.isFinished() && s.sampler.getEnd() == 101.3);
    // the last one is a part of a sample
    CHECK(s.samples[0].size() == 3 && isNear(s.samples[0][2].time, 101) && isNear(s.samples[0][2].value, 101.15, 2e-3));

    // before the trigger
    Sampling armed({ { 0.001 } }, 0.02, 1, 100, false);
    armed.sampler.setReady(0, 100);
    armed.run(1);
    armed.sampler.stop(101);
    armed.run(0.1);
    CHECK(armed.sampler.isFinished() && !armed.sampler.isStarted() && armed.samples[0].empty());
}

TEST(history_recording_with_missing_readings) {
    Sampling s({ { 0.001 } }, 0.02, 0, 3, true);
    s.sampler.setReady(0, 100);
    s.run(1);
    s.sources[0].isLost = true;
    s.run(1);
    s.sources[0].isLost = false;
    s.run(3);
    CHECK(s.sampler.isFinished());
    CHECK_EQ(s.numGaps[0], 2);
    // the ones after the break are at their time
    CHECK(s.samples[0].size() >= 98 && s.samples[0].size() <= 101 && isNear(s.samples[0].back().time, 102.98));
}

////////////////////////////////////////////////////////////////////////////////
// Files

TEST(history_detail_writer) {
    TestFolder folder;
    FieldInfo u;
    u.name = "u";
    FieldInfo i;
    i.name = "i";
    DetailFile file;
    file.sourceId = 7;
    file.recordingId = 3;
    DetailWriter writer(folder.path, "samples/PSU-1/recordings/3", file, { "PSU", "1" }, { u, i });
    CHECK(!writer.isOpen() && writer.getFile().path.empty());
    double time = 1000;
    for (int n = 0; n < 100; n++, time += 0.1) {
        CHECK(writer.add(0, { time, 5000, 0.01, n == 0, std::vector<float>(10, (float)n) }));
        CHECK(writer.add(1, { time, 5000, 0.01, n == 0 || n == 50, std::vector<float>(10, (float)-n) }));
    }
    CHECK(writer.sync() && writer.takeChanged() && !writer.takeChanged());
    DetailFile first = writer.getFile();
    CHECK(first.sourceId == 7 && first.recordingId == 3 && isNear(first.from, 6000) && isNear(first.to, 6010));
    CHECK_EQ(first.size, fs::file_size(folder.path + "/" + first.path));
    // the next ones are in another file
    writer.close();
    CHECK(writer.copy(0, 6010, 0.02, 0.020001, { 1, 2, 3 }, false));
    CHECK(writer.sync() && writer.getFile().path != first.path);

    auto read = [&](const std::string &path, const FieldInfo &field) {
        std::vector<Record> records;
        DetailReader reader;
        reader.onRecord = [&](double, double, const Record &record) { records.push_back(record); };
        CHECK(readDetailFile(folder.path + "/" + path, field, 0, 1e9, reader));
        return records;
    };
    auto records = read(first.path, u);
    CHECK(records.size() == 1000 && records[0].avg == 0 && records.back().avg == 99);
    records = read(first.path, i);
    CHECK(records.size() == 1000 && records.back().avg == -99);
    CHECK(read(writer.getFile().path, u).size() == 3 && read(writer.getFile().path, i).empty());
}

TEST(history_samples_that_are_not_written_yet) {
    TestFolder folder;
    FieldInfo u;
    u.name = "u";
    FieldInfo i;
    i.name = "i";
    DetailWriter writer(folder.path, "samples/PSU-1/recordings/3", DetailFile(), { "PSU", "1" }, { u, i });
    UnwrittenSamples unwritten;
    CHECK(!writer.getUnwritten(u, unwritten) && writer.getEnd() == 0);

    // the gap writes the first 100 to the file
    float next = 0;
    auto add = [&](double time, bool gap) {
        std::vector<float> values(100);
        for (float &value : values) {
            value = next++;
        }
        CHECK(writer.add(0, { time, 5000, 0.01, gap, values }));
    };
    add(1000, true);
    CHECK(!writer.isOpen() && writer.getUnwritten(u, unwritten) && unwritten.samples.size() == 100 && !unwritten.continues);
    add(1002, true);
    add(1003, false);
    CHECK(!writer.getUnwritten(i, unwritten));
    CHECK(writer.getUnwritten(u, unwritten));
    CHECK(unwritten.samples.size() == 200 && isNear(unwritten.time, 6002) && unwritten.period == 0.01 && isNear(writer.getEnd(), 6004));

    // the file and the rest of them
    CHECK(writer.flushFile());
    std::vector<DetailPart> parts = {
        { folder.path + "/" + writer.getFile().path, 6000.5, 6003.5 },
        { "", 6000.5, 6003.5, std::make_shared<UnwrittenSamples>(unwritten) },
    };
    auto read = [&](double maxRecordTime) {
        std::vector<Record> records;
        double end = 0;
        DetailReader reader;
        reader.maxRecordTime = maxRecordTime;
        reader.onRecord = [&](double time, double length, const Record &record) {
            CHECK(time >= end - 1e-5);
            end = time + length;
            records.push_back(record);
        };
        for (const auto &part : parts) {
            CHECK(readDetailPart(part, u, reader));
        }
        CHECK(isNear(end, 6003.5, 1e-5));
        return records;
    };
    auto records = read(0);
    CHECK(records.size() == 200 && records[0].avg == 50 && records[49].avg == 99 && records[50].avg == 100 && records.back().avg == 249);
    // longer records of the file are of all of the block
    records = read(1);
    CHECK(records.size() == 152 && records[0].min == 0 && records[1].max == 99 && records[2].avg == 100 && records.back().avg == 249);

    double from;
    double to;
    CHECK(writer.getTimeRange(from, to) && isNear(to, 6004) && from < 6001);

    // they are written as before
    CHECK(writer.sync() && !writer.getUnwritten(u, unwritten) && isNear(writer.getEnd(), 6004));
    parts = { { folder.path + "/" + writer.getFile().path, 6000.5, 6003.5 } };
    CHECK_EQ(read(0).size(), 200);
}

TEST(history_detail_parts) {
    // a rule of 1 ms, a recording of 20 ms over a part of it, and one of 1 ms at the same time
    std::vector<DetailRun> runs = {
        { "recording", 1, 5, 20, 0.02 },
        { "rule", 0, 0, 10, 0.001 },
        { "fast", 2, 8, 12, 0.001 },
    };
    auto parts = selectDetailParts(runs, 2, 30);
    CHECK_EQ(parts.size(), 3);
    if (parts.size() == 3) {
        CHECK(parts[0].path == "rule" && parts[0].from == 2 && parts[0].to == 10);
        CHECK(parts[1].path == "fast" && parts[1].from == 10 && parts[1].to == 12);
        CHECK(parts[2].path == "recording" && parts[2].from == 12 && parts[2].to == 20);
    }
    CHECK(selectDetailParts({}, 0, 1).empty() && selectDetailParts(runs, 25, 30).empty());

    // samples of the rule that are not in its file yet
    auto unwritten = std::make_shared<UnwrittenSamples>();
    runs = { { "rule", 0, 0, 10, 0.001 }, { "", 0, 10, 14, 0.001, unwritten }, { "recording", 1, 5, 20, 0.02 } };
    parts = selectDetailParts(runs, 2, 30);
    CHECK_EQ(parts.size(), 3);
    if (parts.size() == 3) {
        CHECK(parts[0].path == "rule" && !parts[0].unwritten && parts[1].unwritten == unwritten && parts[1].from == 10 && parts[1].to == 14);
        CHECK(parts[2].path == "recording" && !parts[2].unwritten && parts[2].from == 14 && parts[2].to == 20);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Database

TEST(history_database_of_the_recordings) {
    TestFolder folder;
    Database database;
    CHECK_EQ(database.open(folder.path + "/history.db"), Database::OPEN_NEW);
    Source source;
    source.key = "PSU-1";
    CHECK(database.addSource(source));
    Field field;
    field.sourceId = source.id;
    field.info.name = "u";
    CHECK(database.addField(field));

    Recording recording;
    recording.name = "Charge";
    recording.comment = "cell 3";
    recording.period = 0.02;
    recording.columns.resize(2);
    recording.columns[0].fieldId = recording.columns[1].fieldId = field.id;
    recording.columns[1].bit = 2;
    CHECK(database.addRecording(recording) && recording.id > 0);
    int64_t first = recording.id;
    CHECK(database.hasRecordings(source.id) && !database.hasRecordings(source.id + 1));

    recording.state = RECORDING_DONE;
    recording.from = 10;
    recording.to = 30;
    recording.triggerTime = 12;
    recording.name = "Charge 2";
    CHECK(database.setRecording(recording));

    // the files of the recording and of a rule
    DetailFile file;
    file.sourceId = source.id;
    file.recordingId = first;
    file.path = "a";
    file.from = 10;
    file.to = 30;
    file.size = 100;
    CHECK(database.setFile(file));
    CHECK(database.setFile({ source.id, "output", "b", 10, 30, 5 }));
    std::vector<DetailFile> files;
    CHECK(database.getRecordingFiles(first, files) && files.size() == 1 && files[0].path == "a" && files[0].recordingId == first);
    files.clear();
    CHECK(database.getFiles(0, 0, 100, files) && files.size() == 2);

    std::vector<Recording> recordings;
    CHECK(database.getRecordings(recordings) && recordings.size() == 1);
    if (recordings.size() == 1) {
        const Recording &r = recordings[0];
        CHECK(r.id == first && r.name == "Charge 2" && r.comment == "cell 3" && r.state == RECORDING_DONE);
        CHECK(r.from == 10 && r.to == 30 && r.triggerTime == 12 && r.period == 0.02 && r.size == 100);
        CHECK(r.columns.size() == 2 && r.columns[0].bit == -1 && r.columns[1].bit == 2);
        CHECK(r.columns.size() == 2 && r.columns[1].sourceKey == "PSU-1" && r.columns[1].info.name == "u");
    }

    // an id is not used again
    CHECK(database.deleteRecording(first) && !database.deleteRecording(first));
    files.clear();
    CHECK(database.getFiles(0, 0, 100, files) && files.size() == 1 && files[0].path == "b");
    recording.id = 0;
    CHECK(database.addRecording(recording) && recording.id > first);
    // with a given id: its files were found
    recording.id = 40;
    CHECK(database.addRecording(recording) && recording.id == 40);
    recordings.clear();
    CHECK(database.getRecordings(recordings) && recordings.size() == 2 && recordings[0].id == 40);
    database.close();
}

TEST(history_database_of_the_module_views) {
    TestFolder folder;
    std::string path = folder.path + "/history.db";
    // made by a BB3+ without them
    auto oldMigrations = Database::MIGRATIONS;
    oldMigrations.resize(7);
    Database database;
    CHECK_EQ(database.open(path, oldMigrations), Database::OPEN_NEW);
    Source first;
    first.key = "PSU-1";
    Source second;
    second.key = "PSU-2";
    CHECK(database.addSource(first) && database.addSource(second));
    database.close();
    CHECK_EQ(database.open(path), Database::OPEN_OK);

    std::string view = "x";
    CHECK(database.getSourceView("PSU-1", view) && view.empty());
    CHECK(database.setSourceView("PSU-1", "first") && database.setSourceView("PSU-2", "second"));
    // the module starts again
    CHECK(database.addSource(first));
    CHECK(database.getSourceView("PSU-1", view) && view == "first");
    CHECK(database.getSourceView("PSU-2", view) && view == "second");
    CHECK(database.deleteSource(first.id));
    CHECK(database.getSourceView("PSU-1", view) && view.empty());
    database.close();
}

TEST(history_database_of_the_recording_views) {
    TestFolder folder;
    std::string path = folder.path + "/history.db";
    // made by a BB3+ without the views
    auto oldMigrations = Database::MIGRATIONS;
    oldMigrations.resize(6);
    Database database;
    CHECK_EQ(database.open(path, oldMigrations), Database::OPEN_NEW);
    Source source;
    source.key = "PSU-1";
    CHECK(database.addSource(source));
    Recording withFile;
    withFile.name = "old";
    withFile.filePath = "/Recordings/a.dlog";
    CHECK(database.addRecording(withFile));
    database.close();
    CHECK_EQ(database.open(path), Database::OPEN_OK);

    Recording withoutFile;
    CHECK(database.addRecording(withoutFile));
    std::string view = "x";
    CHECK(database.getRecordingView(withFile.id, "", view) && view.empty());
    CHECK(database.setRecordingView(withFile.id, "", "first"));
    CHECK(database.setRecordingView(withoutFile.id, "", "second"));
    CHECK(database.getRecordingView(withFile.id, "", view) && view == "first");
    CHECK(database.getRecordingView(withoutFile.id, "", view) && view == "second");
    // a change of the recording doesn't change it
    withFile.name = "new";
    CHECK(database.setRecording(withFile));
    CHECK(database.getRecordingView(withFile.id, "", view) && view == "first");

    // the file of a recording is shown as the recording
    CHECK(database.getRecordingView(0, "/Recordings/a.dlog", view) && view == "first");
    CHECK(database.setRecordingView(0, "/Recordings/a.dlog", "third"));
    CHECK(database.getRecordingView(withFile.id, "", view) && view == "third");
    // another file
    CHECK(database.getRecordingView(0, "/b.dlog", view) && view.empty());
    CHECK(database.setRecordingView(0, "/b.dlog", "fourth") && database.setRecordingView(0, "/b.dlog", "fifth"));
    CHECK(database.getRecordingView(0, "/b.dlog", view) && view == "fifth");

    // the files are moved, the file of a deleted recording stays
    CHECK(database.moveRecordingFiles("/Recordings", "/Old"));
    CHECK(database.moveRecordingFiles("/b.dlog", "/Old/b.dlog"));
    CHECK(database.getRecordingView(0, "/Old/a.dlog", view) && view == "third");
    CHECK(database.getRecordingView(0, "/Old/b.dlog", view) && view == "fifth");
    CHECK(database.getRecordingView(0, "/b.dlog", view) && view.empty());
    CHECK(database.deleteRecording(withFile.id));
    CHECK(database.getRecordingView(withFile.id, "", view) && view.empty());
    CHECK(database.getRecordingView(0, "/Old/a.dlog", view) && view == "third");
    // over another one
    CHECK(database.moveRecordingFiles("/Old/a.dlog", "/Old/b.dlog"));
    CHECK(database.getRecordingView(0, "/Old/b.dlog", view) && view == "third");

    // only the last ones are kept
    CHECK(database.begin());
    for (int i = 0; i < 1000; i++) {
        CHECK(database.setRecordingView(0, "/" + std::to_string(i), "many"));
    }
    CHECK(database.commit());
    CHECK(database.getRecordingView(0, "/Old/b.dlog", view) && view.empty());
    CHECK(database.getRecordingView(0, "/0", view) && view == "many");
    database.close();
}
