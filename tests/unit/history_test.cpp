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
 * Unit tests of the field history (src/bb3/history): the summary records and
 * their files, the recorder of a field stream and the database.
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <bb3/history/database.h>
#include <bb3/history/field_recorder.h>
#include <bb3/history/summary_file.h>

#include "test.h"

////////////////////////////////////////////////////////////////////////////////
// What the history needs of the rest of BB3+

static double g_now;
static double g_syncPulseTime;

namespace eez {

uint32_t crc32(const uint8_t *message, size_t size) {
    uint32_t crc = 0xFFFFFFFF;
    for (size_t i = 0; i < size; i++) {
        crc ^= message[i];
        for (int j = 0; j < 8; j++) {
            crc = (crc >> 1) ^ (0xEDB88320 & (0 - (crc & 1)));
        }
    }
    return ~crc;
}

namespace modules {
bool getSyncPulseTime(uint32_t, double &time) {
    time = g_syncPulseTime;
    return true;
}
} // namespace modules

namespace history {
double getMonotonicTime() {
    return g_now;
}
} // namespace history

} // namespace eez

using namespace eez::history;
namespace fs = std::filesystem;

namespace {

const int64_t DAY = 1766361600; // 2025-12-22

bool isNear(double a, double b, double tolerance = 1e-4) {
    return fabs(a - b) <= tolerance;
}

// an empty folder, removed at the end
struct TestFolder {
    std::string path;

    TestFolder() {
        static int counter;
        auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = (fs::temp_directory_path() / ("bb3-history-" + std::to_string(stamp) + "-" + std::to_string(counter++))).u8string();
        fs::create_directories(path);
    }
    ~TestFolder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

std::string readFile(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

void writeFile(const std::string &path, const std::string &data) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(data.data(), (std::streamsize)data.size());
}

FieldInfo makeField(const char *name, uint8_t bits = 0) {
    FieldInfo field;
    field.name = name;
    field.label = "label";
    field.unit = 1;
    field.bits = bits;
    return field;
}

Record makeRecord(float value) {
    return { value - 1, value + 1, value, 1 };
}

struct Read {
    std::string name;
    int64_t time;
    Record record;
};

std::vector<Read> readAll(const std::string &path) {
    std::vector<Read> result;
    SummaryReader reader;
    reader.onRecords = [&](const FieldInfo &field, int64_t time, const Record *records, uint32_t count) {
        for (uint32_t i = 0; i < count; i++) {
            result.push_back({ field.name, time + i, records[i] });
        }
    };
    CHECK(readSummaryFile(path, reader));
    return result;
}

} // namespace

////////////////////////////////////////////////////////////////////////////////
// Records

TEST(history_records_are_added_by_their_valid_time) {
    Record sum = EMPTY_RECORD;
    addRecord(sum, EMPTY_RECORD, false);
    CHECK(sum.validTime == 0);
    addRecord(sum, { 1, 3, 2, 1 }, false);
    addRecord(sum, { -5, 0, -2, 0.5f }, false);
    addRecord(sum, EMPTY_RECORD, false);
    CHECK(sum.min == -5 && sum.max == 3);
    CHECK(isNear(sum.avg, (2 * 1 - 2 * 0.5) / 1.5));
    CHECK(isNear(sum.validTime, 1.5));

    Record bits = { 3, 3, NAN, 1 };
    addRecord(bits, { 1, 5, NAN, 1 }, true);
    CHECK(bits.min == 1 && bits.max == 7);
}

TEST(history_rollup_finishes_a_period_when_the_next_starts) {
    Rollup rollup(60);
    TimedRecord finished;
    for (int i = 0; i < 60; i++) {
        CHECK(!rollup.add({ DAY + i, makeRecord((float)i) }, finished));
    }
    CHECK(rollup.add({ DAY + 60, makeRecord(100) }, finished));
    CHECK_EQ(finished.time, DAY);
    CHECK(finished.record.min == -1 && finished.record.max == 60);
    CHECK(isNear(finished.record.avg, 29.5));
    CHECK(rollup.take(finished));
    CHECK_EQ(finished.time, DAY + 60);
    CHECK(!rollup.take(finished));
}

TEST(history_point_range_covers_the_time_with_at_most_max_points) {
    for (int64_t length : { 1, 59, 60, 61, 1000, 3601, 86400, 1000000, 31536000 }) {
        for (uint32_t maxPoints : { 2, 7, 100, 1000 }) {
            int level;
            int64_t from = DAY + 12345;
            PointRange range = getPointRange(from, from + length, maxPoints, level);
            CHECK(range.count >= 1 && range.count <= maxPoints);
            CHECK(range.start <= from && range.end() >= from + length);
            CHECK_EQ(range.period % LEVEL_PERIODS[level], 0);
            CHECK_EQ(range.start % range.period, 0);
            CHECK(level == NUM_LEVELS - 1 || range.period < LEVEL_PERIODS[level + 1]);
        }
    }
    int level;
    CHECK_EQ(getPointRange(DAY, DAY + 100, 100, level).period, 1);
    CHECK_EQ(level, 0);
    CHECK_EQ(getPointRange(DAY, DAY, 100, level).count, 0);
    CHECK_EQ(getPointRange(DAY + 50, DAY + 100, 1, level).count, 1);
}

////////////////////////////////////////////////////////////////////////////////
// Files

TEST(history_file_names) {
    CHECK(getSummaryFilePath("x", DAY + 5, 0) == "x/20251222.1s");
    CHECK(getSummaryFilePath("x", 951782400, 2) == "x/20000229.1h");
    int64_t day;
    int level;
    CHECK(parseSummaryFileName("20251222.1m", day, level));
    CHECK_EQ(day, DAY);
    CHECK_EQ(level, 1);
    CHECK(parseSummaryFileName("20000229.1h", day, level));
    CHECK_EQ(day, 951782400);
    CHECK(!parseSummaryFileName("20251222.1h.new", day, level));
    CHECK(!parseSummaryFileName("20251322.1h", day, level));
}

TEST(history_file_cut_at_every_byte_keeps_the_whole_chunks) {
    TestFolder folder;
    std::string path = getSummaryFilePath(folder.path, DAY, 0);
    std::vector<size_t> ends; // the file size after each write
    {
        SummaryWriter writer;
        CHECK(writer.open(path, DAY, 1, { "PSU", "123" }));
        CHECK(writer.sync());
        ends.push_back(readFile(path).size());
        for (int i = 0; i < 3; i++) {
            Record records[2] = { makeRecord((float)i), makeRecord((float)i + 0.5f) };
            CHECK(writer.write(makeField("u"), DAY + 2 * i, records, 2));
            CHECK(writer.sync());
            ends.push_back(readFile(path).size());
        }
    }
    std::string data = readFile(path);
    CHECK_EQ(data.size(), ends.back());

    for (size_t size = 0; size < data.size(); size++) {
        writeFile(path, data.substr(0, size));
        size_t numWhole = 0;
        while (numWhole < 3 && ends[numWhole + 1] <= size) {
            numWhole++;
        }
        SummaryWriter writer;
        CHECK(writer.open(path, DAY, 1, { "PSU", "123" }));
        Record record = makeRecord(77);
        CHECK(writer.write(makeField("u"), DAY + 100, &record, 1));
        writer.close();
        auto records = readAll(path);
        CHECK_EQ(records.size(), 2 * numWhole + 1);
        CHECK(!records.empty() && records.back().time == DAY + 100 && records.back().record.avg == 77);
    }

    // a changed byte in the last chunk
    for (size_t i = ends[2]; i < data.size(); i++) {
        std::string damaged = data;
        damaged[i] ^= 0x10;
        writeFile(path, damaged);
        CHECK_EQ(readAll(path).size(), 4);
    }
}

TEST(history_file_of_another_version_is_not_changed) {
    TestFolder folder;
    std::string path = getSummaryFilePath(folder.path, DAY, 0);
    {
        SummaryWriter writer;
        CHECK(writer.open(path, DAY, 1, { "PSU", "123" }));
    }
    std::string data = readFile(path);
    data[4]++;
    writeFile(path, data);
    SummaryWriter writer;
    CHECK(!writer.open(path, DAY, 1, { "PSU", "123" }));
    CHECK(readFile(path) == data);
}

TEST(history_minutes_and_hours_are_made_again_from_the_seconds) {
    TestFolder folder;
    {
        SummaryWriter writer;
        CHECK(writer.open(getSummaryFilePath(folder.path, DAY, 0), DAY, 1, { "PSU", "123" }));
        std::vector<Record> records;
        for (int i = 0; i < 3700; i++) {
            records.push_back(makeRecord((float)i));
        }
        CHECK(writer.write(makeField("u"), DAY, records.data(), (uint32_t)records.size()));
        Record bits = { 1, 3, NAN, 1 };
        CHECK(writer.write(makeField("din", 8), DAY + 7, &bits, 1));
    }
    writeFile(getSummaryFilePath(folder.path, DAY, 1), "damaged");
    CHECK(rebuildLevels(folder.path, DAY));

    auto minutes = readAll(getSummaryFilePath(folder.path, DAY, 1));
    CHECK_EQ(minutes.size(), 62 + 1);
    auto hours = readAll(getSummaryFilePath(folder.path, DAY, 2));
    CHECK_EQ(hours.size(), 2 + 1);
    if (hours.size() == 3) {
        CHECK(hours[0].time == DAY && isNear(hours[0].record.avg, 1799.5, 1e-2) && hours[0].record.validTime == 3600);
        CHECK(hours[0].record.min == -1 && hours[0].record.max == 3600);
    }
    CHECK_EQ(getSummaryDays(folder.path, 1).size(), 1);
    CHECK(!rebuildLevels(folder.path, DAY + SECONDS_PER_DAY));
}

////////////////////////////////////////////////////////////////////////////////
// Recorder

namespace {

// a stream of 100 readings per second
struct Stream {
    FieldRecorder recorder;
    uint32_t seq = 0;
    float period = 0.01f;
    std::vector<TimedRecord> records;

    explicit Stream(double utcOffset = 1000, bool bits = false) : recorder(bits) {
        g_now = 0;
        g_utcOffset = utcOffset;
    }

    // readings for the seconds, in chunks of 10
    void run(double seconds, float value) {
        int chunks = (int)lround(seconds / period / 10);
        for (int i = 0; i < chunks; i++) {
            float values[10];
            for (float &v : values) {
                v = value;
            }
            g_now += 10.0 * period;
            recorder.onFieldSamples(seq, values, 10, period);
            seq += 10;
        }
    }
    void take(bool all = false) {
        recorder.takeRecords(records, g_now, all);
    }
};

} // namespace

TEST(history_recorder_makes_a_record_of_each_second) {
    Stream stream;
    stream.run(1, 1);
    stream.run(1, 2);
    stream.run(1, 3);
    stream.take(true);
    CHECK_EQ(stream.records.size(), 3);
    for (size_t i = 0; i < stream.records.size(); i++) {
        CHECK_EQ(stream.records[i].time, 1000 + i);
        CHECK(isNear(stream.records[i].record.avg, i + 1.0));
        CHECK(isNear(stream.records[i].record.validTime, 1));
    }
}

TEST(history_recorder_leaves_out_the_lost_readings) {
    Stream stream;
    float values[4] = { 5, NAN, 7, NAN };
    g_now = 0.04;
    stream.recorder.onFieldSamples(0, values, 4, 0.01f);
    stream.take(true);
    CHECK_EQ(stream.records.size(), 1);
    if (!stream.records.empty()) {
        CHECK(stream.records[0].record.min == 5 && stream.records[0].record.max == 7 && stream.records[0].record.avg == 6);
        CHECK(isNear(stream.records[0].record.validTime, 0.02));
    }

    // only lost readings: no record
    stream.records.clear();
    float lost[2] = { NAN, NAN };
    stream.recorder.onFieldSamples(4, lost, 2, 0.01f);
    stream.take(true);
    CHECK_EQ(stream.records.size(), 0);
}

TEST(history_recorder_keeps_the_bits_that_changed) {
    Stream stream(1000, true);
    float values[3] = { 3, 1, 5 };
    g_now = 0.03;
    stream.recorder.onFieldSamples(0, values, 3, 0.01f);
    stream.take(true);
    CHECK(stream.records.size() == 1 && stream.records[0].record.min == 1 && stream.records[0].record.max == 7);
}

TEST(history_recorder_has_the_time_from_the_sync_pulse) {
    // the readings come 0.5 s late, the pulse tells when they were taken
    Stream stream;
    g_now = 0.5;
    g_syncPulseTime = 0;
    stream.recorder.onFieldSync(1, 0, 0);
    CHECK(stream.recorder.getSyncTime() == 0);
    stream.run(1, 1);
    stream.run(1, 2);
    stream.take(true);
    CHECK_EQ(stream.records.size(), 2);
    if (stream.records.size() == 2) {
        CHECK(stream.records[0].time == 1000 && isNear(stream.records[0].record.avg, 1));
        CHECK(stream.records[1].time == 1001 && isNear(stream.records[1].record.avg, 2));
    }
}

TEST(history_recorder_tells_when_the_readings_are_ready) {
    Stream stream;
    double time;
    CHECK(!stream.recorder.getReadyTime(1, false, time));
    stream.run(1, 1);
    CHECK(stream.recorder.getReadyTime(0.01, false, time) && isNear(time, 0));
    CHECK(!stream.recorder.getReadyTime(0.001, false, time) && !stream.recorder.getReadyTime(0.01, true, time));
    g_syncPulseTime = 0.95;
    stream.recorder.onFieldSync(1, 95, 0);
    // from the first reading after the ones that came before the pulse was known
    CHECK(stream.recorder.getReadyTime(0.01, true, time) && isNear(time, 1));
    // the time of the next pulses doesn't matter
    g_syncPulseTime = 1;
    stream.recorder.onFieldSync(2, 100, 0);
    CHECK(stream.recorder.getReadyTime(0.01, true, time) && isNear(time, 1));

    // a faster stream needs its own pulse
    stream.recorder.onFieldStreamRestarted();
    stream.seq = 0;
    stream.period = 0.001f;
    stream.run(1, 1);
    CHECK(stream.recorder.getReadyTime(0.001, false, time) && isNear(time, 1, 0.02));
    CHECK(!stream.recorder.getReadyTime(0.001, true, time));
}

// The readings came 0.9 ms after they were taken: the ones after the first pulse are a block of
// their own, with the right time. The next pulses don't start another one.
TEST(history_recorder_corrects_the_time_at_the_first_pulse) {
    Stream stream;
    stream.recorder.setKeepReadings(true);
    stream.period = 0.0001f;
    stream.run(0.01, 1);
    g_syncPulseTime = 0.0091 - 0.0009;
    stream.recorder.onFieldSync(1, 91, 0);
    stream.run(0.01, 2);
    g_syncPulseTime = 0.0151 - 0.0009;
    stream.recorder.onFieldSync(2, 151, 0);
    stream.run(0.01, 3);

    std::vector<Block> blocks;
    CHECK(stream.recorder.takeReadings(blocks));
    CHECK_EQ(blocks.size(), 2);
    if (blocks.size() == 2) {
        CHECK(isNear(blocks[0].time, 0, 1e-6) && blocks[0].values.size() == 100);
        CHECK(isNear(blocks[1].time, 0.0091, 1e-6) && blocks[1].values.size() == 200);
        CHECK(!blocks[1].gap && blocks[1].reading == 100);
        double time;
        CHECK(stream.recorder.getReadyTime(0.0001, true, time) && isNear(time, 0.0091, 1e-6));
    }
}

// 100 readings per second on the clock of BB3+ are 99.98 on the one of the module: with a pulse
// every 2 s, then none for 10 s.
TEST(history_recorder_measures_the_clock_of_the_module) {
    const double REAL_PERIOD = 0.01 * (1 + 200e-6);
    Stream stream;
    stream.recorder.setKeepReadings(true);
    auto run = [&](double seconds) {
        for (double end = g_now + seconds; g_now < end - 0.05;) {
            float values[10] = {};
            g_now += 10 * REAL_PERIOD;
            stream.recorder.onFieldSamples(stream.seq, values, 10, 0.01f);
            stream.seq += 10;
        }
    };
    auto sync = [&]() {
        g_syncPulseTime = stream.seq * REAL_PERIOD;
        stream.recorder.onFieldSync(1, stream.seq, 0);
    };
    sync();
    for (int i = 0; i < 3; i++) {
        CHECK(!stream.recorder.isPeriodKnown());
        run(2);
        sync();
    }
    CHECK(stream.recorder.isPeriodKnown());
    run(10);
    std::vector<Block> blocks;
    stream.recorder.takeReadings(blocks);
    run(0.1);
    blocks.clear();
    stream.recorder.takeReadings(blocks);
    CHECK(blocks.size() == 1 && isNear(blocks[0].time, (stream.seq - 10) * REAL_PERIOD, 1e-6));
    // the one of the stream
    CHECK(blocks.size() == 1 && blocks[0].period == 0.01f);

    // too far off to be a clock
    for (int i = 0; i < 4; i++) {
        run(6);
        g_syncPulseTime = stream.seq * 0.0101;
        stream.recorder.onFieldSync(1, stream.seq, 0);
    }
    CHECK(!stream.recorder.isPeriodKnown());

    // another rate has to be measured again
    for (int i = 0; i < 3; i++) {
        run(6);
        sync();
    }
    CHECK(stream.recorder.isPeriodKnown());
    float value = 0;
    stream.recorder.onFieldSamples(stream.seq, &value, 1, 0.02f);
    CHECK(!stream.recorder.isPeriodKnown());
}

TEST(history_recorder_goes_on_after_the_sequence_number_wraps_around) {
    Stream stream;
    stream.seq = 0xFFFFFFFF - 149;
    stream.run(3, 1);
    stream.take(true);
    CHECK_EQ(stream.records.size(), 3);
    for (const auto &record : stream.records) {
        CHECK(isNear(record.record.validTime, 1));
    }
}

TEST(history_recorder_goes_on_after_a_restart_and_another_period) {
    Stream stream;
    stream.run(1.5, 1);
    stream.recorder.onFieldStreamRestarted();
    CHECK(stream.recorder.getSyncTime() == -INFINITY);
    stream.seq = 0;
    stream.period = 0.001f;
    stream.run(1.5, 1);
    // the period also changes without a restart
    stream.period = 0.01f;
    stream.run(1, 1);
    stream.take(true);
    CHECK_EQ(stream.records.size(), 4);
    for (size_t i = 0; i < stream.records.size(); i++) {
        CHECK_EQ(stream.records[i].time, 1000 + i);
        CHECK(isNear(stream.records[i].record.validTime, 1, 0.011));
    }
}

TEST(history_recorder_tells_the_time_of_the_missing_readings) {
    Stream stream;
    stream.run(1, 1);
    CHECK_EQ(stream.recorder.takeMissing().time, 0);

    // 5 readings of 10 ms are lost
    float values[1] = { 1 };
    g_now += 0.06;
    stream.recorder.onFieldSamples(stream.seq + 5, values, 1, stream.period);
    FieldRecorder::Missing missing = stream.recorder.takeMissing();
    CHECK(isNear(missing.time, 0.05, 1e-6) && !missing.restarted);
    CHECK_EQ(stream.recorder.takeMissing().time, 0);

    // the first reading of the new stream comes 0.1 s after the last one
    stream.recorder.onFieldStreamRestarted();
    g_now += 0.1 + stream.period;
    stream.recorder.onFieldSamples(0, values, 1, stream.period);
    missing = stream.recorder.takeMissing();
    CHECK(isNear(missing.time, 0.1, 1e-6) && missing.restarted);
}

TEST(history_recorder_closes_the_second_when_the_readings_stop) {
    Stream stream;
    stream.run(0.5, 1);
    g_now = 1 + SummaryMaker::LATE_TIME - 0.1;
    stream.take();
    CHECK_EQ(stream.records.size(), 0);
    g_now += 0.2;
    stream.take();
    CHECK_EQ(stream.records.size(), 1);
    // 10 s without readings
    g_now = 10;
    stream.run(1, 2);
    stream.take(true);
    CHECK_EQ(stream.records.size(), 2);
    CHECK_EQ(stream.records.back().time, 1010);
}

TEST(history_recorder_follows_a_clock_change) {
    Stream stream;
    stream.run(1.5, 1);
    g_utcOffset = 500;
    stream.run(1, 2);
    stream.take(true);
    CHECK_EQ(stream.records.size(), 4);
    if (stream.records.size() == 4) {
        CHECK_EQ(stream.records[1].time, 1001);
        CHECK(isNear(stream.records[1].record.validTime, 0.5));
        CHECK_EQ(stream.records[2].time, 501);
        CHECK_EQ(stream.records[3].time, 502);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Database

namespace {

Event makeEvent(double time, const char *type, const char *text = "") {
    Event event;
    event.time = time;
    event.type = type;
    event.text = text;
    return event;
}

size_t countEvents(Database &database) {
    std::vector<Event> events;
    CHECK(database.getEvents(0, 1e12, 1000, 0, events));
    return events.size();
}

} // namespace

TEST(history_database_keeps_the_sources_fields_and_events) {
    TestFolder folder;
    std::string path = folder.path + "/new/history.db";
    Source source;
    source.key = "PSU-1";
    source.info = { "PSU", "1" };
    Field field;
    {
        Database database;
        CHECK_EQ(database.open(path), Database::OPEN_NEW);
        CHECK(database.addSource(source));
        field.sourceId = source.id;
        field.info = makeField("u");
        CHECK(database.addField(field));
        CHECK(database.extendField(field.id, 100, 110));
        CHECK(database.extendField(field.id, 50, 60));
        Event event = makeEvent(5.5, "BOOKMARK", "it's \"here\"");
        event.sourceId = source.id;
        event.slotIndex = 2;
        event.channelIndex = 1;
        CHECK(database.addEvent(event));
        CHECK(database.addEvent(makeEvent(3, "STARTED")));
    }

    Database database;
    CHECK_EQ(database.open(path), Database::OPEN_OK);
    Source again = source;
    again.id = 0;
    CHECK(database.addSource(again));
    CHECK_EQ(again.id, source.id);
    // the same field with another label, and one with another unit
    Field changed = field;
    changed.info.label = "new";
    CHECK(database.addField(changed));
    CHECK_EQ(changed.id, field.id);
    CHECK_EQ(changed.firstTime, 50);
    CHECK_EQ(changed.lastTime, 110);
    changed.info.unit = 2;
    CHECK(database.addField(changed));
    CHECK(changed.id != field.id);
    std::vector<Field> fields;
    CHECK(database.getFields(source.id, fields));
    CHECK(fields.size() == 2 && fields[0].id == field.id && fields[0].info.label == "new");

    std::vector<Event> events;
    CHECK(database.getEvents(3, 6, 10, 0, events));
    CHECK_EQ(events.size(), 2);
    if (events.size() == 2) {
        // by their time
        CHECK(events[0].sourceKey.empty() && events[0].slotIndex == -1 && events[0].time == 3);
        CHECK(events[1].text == "it's \"here\"" && events[1].sourceKey == "PSU-1");
        CHECK(events[1].slotIndex == 2 && events[1].channelIndex == 1 && events[1].time == 5.5);
    }
    events.clear();
    CHECK(database.getEvents(3, 5.5, 10, 0, events) && events.size() == 1);
    events.clear();
    CHECK(database.getEvents(3, 6, 10, 1, events) && events.size() == 1);
    // the newest first: 6 is not in it, 3 is
    events.clear();
    CHECK(database.getEvents(6, 3, 10, 0, events) && events.size() == 2 && events[0].time == 5.5 && events[1].time == 3);
    events.clear();
    CHECK(database.getEvents(5.5, 3, 10, 0, events) && events.size() == 1 && events[0].time == 3);
    Event last;
    CHECK(database.getLastEvent("STARTED", "STOPPED", last) && last.time == 3);
    CHECK(!database.getLastEvent("CLOCK", "STOPPED", last));
}

TEST(history_database_is_used_by_one_bb3_at_a_time) {
    TestFolder folder;
    std::string path = folder.path + "/history.db";
    Database first;
    CHECK_EQ(first.open(path), Database::OPEN_NEW);
    Database second;
    CHECK_EQ(second.open(path), Database::OPEN_FAILED);
    CHECK(first.addEvent(makeEvent(1, "STARTED")));
    CHECK(!fs::exists(path + ".damaged"));
}

TEST(history_database_that_is_damaged_is_replaced_by_its_copy) {
    TestFolder folder;
    std::string path = folder.path + "/history.db";
    {
        Database database;
        CHECK_EQ(database.open(path), Database::OPEN_NEW);
        CHECK_EQ(database.getCopyAge(), -1);
        CHECK(database.addEvent(makeEvent(1, "STARTED")));
        CHECK(database.makeCopy());
        CHECK(database.getCopyAge() >= 0 && database.getCopyAge() < 60);
        CHECK(database.addEvent(makeEvent(2, "BOOKMARK")));
    }
    std::string garbage(5000, 'x');
    writeFile(path, garbage);
    {
        Database database;
        CHECK_EQ(database.open(path), Database::OPEN_RESTORED);
        CHECK_EQ(countEvents(database), 1);
    }
    CHECK(readFile(path + ".damaged") == garbage);

    // the copy too
    writeFile(path, garbage);
    writeFile(path + ".copy", garbage);
    Database database;
    CHECK_EQ(database.open(path), Database::OPEN_NEW);
    CHECK_EQ(countEvents(database), 0);
}

TEST(history_database_with_damaged_pages_is_found_at_open) {
    TestFolder folder;
    std::string path = folder.path + "/history.db";
    {
        Database database;
        CHECK_EQ(database.open(path), Database::OPEN_NEW);
        CHECK(database.begin());
        for (int i = 0; i < 2000; i++) {
            CHECK(database.addEvent(makeEvent(i, "BOOKMARK", "some text")));
        }
        CHECK(database.commit());
    }
    std::string data = readFile(path);
    CHECK(data.size() > 40000);
    for (size_t i = 20480; i < 20480 + 8192 && i < data.size(); i++) {
        data[i] = 0x55;
    }
    writeFile(path, data);
    Database database;
    CHECK_EQ(database.open(path), Database::OPEN_NEW);
    CHECK(fs::exists(path + ".damaged"));
}

TEST(history_database_is_migrated_after_a_copy) {
    TestFolder folder;
    std::string path = folder.path + "/history.db";
    {
        Database database;
        CHECK_EQ(database.open(path), Database::OPEN_NEW);
        CHECK(database.addEvent(makeEvent(1, "STARTED")));
    }
    auto migrations = Database::MIGRATIONS;
    const int version = (int)migrations.size();

    // one that fails changes nothing
    migrations.push_back("CREATE TABLE a (b); INSERT INTO nothing VALUES (1);");
    {
        Database database;
        CHECK_EQ(database.open(path, migrations), Database::OPEN_FAILED);
        CHECK(!database.getError().empty());
    }
    migrations.back() = "CREATE TABLE a (b);";
    {
        Database database;
        CHECK_EQ(database.open(path, migrations), Database::OPEN_OK);
        CHECK_EQ(countEvents(database), 1);
    }
    CHECK(fs::exists(path + ".v" + std::to_string(version)));

    // now it is newer than this BB3+
    std::string data = readFile(path);
    {
        Database database;
        CHECK_EQ(database.open(path), Database::OPEN_NEWER);
        CHECK(!database.isOpen());
    }
    CHECK(readFile(path) == data);
}
