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
 * Unit tests of the detail of the field history (src/bb3/history): the rules
 * and their conditions, the samples, their files and what is deleted.
 */

#include <math.h>
#include <stdint.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

#include <bb3/history/database.h>
#include <bb3/history/detail_file.h>
#include <bb3/history/detail_recorder.h>
#include <bb3/history/multiplier.h>
#include <bb3/history/segments.h>
#include <bb3/history/retention.h>
#include <bb3/history/rows.h>
#include <bb3/history/rule.h>
#include <bb3/history/sample_times.h>
#include <bb3/history/samples.h>
#include <bb3/history/size_estimate.h>

#include "test.h"

using namespace eez::history;
namespace fs = std::filesystem;

namespace {

bool isNear(double a, double b, double tolerance = 1e-6) {
    return fabs(a - b) <= tolerance;
}

struct TestFile {
    std::string path;

    TestFile() {
        auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = (fs::temp_directory_path() / ("bb3-detail-" + std::to_string(stamp))).u8string();
    }
    ~TestFile() {
        std::error_code ec;
        fs::remove(path, ec);
    }
};

// the parts of the time range in the files
std::vector<DetailPart> makeParts(const std::vector<std::string> &paths, double from, double to) {
    std::vector<DetailPart> parts;
    for (const auto &path : paths) {
        parts.push_back({ path, from, to });
    }
    return parts;
}

FieldInfo makeField(uint8_t bits = 0) {
    FieldInfo field;
    field.name = "u";
    field.bits = bits;
    return field;
}

} // namespace

////////////////////////////////////////////////////////////////////////////////
// Rules

TEST(history_condition_parse) {
    Condition condition;
    CHECK(condition.parse(""));
    CHECK(condition.getTerms().empty() && condition.evaluate({}));

    CHECK(condition.parse("oe=1 and i.mon > 1e-2 OFF 0.008"));
    CHECK_EQ(condition.getTerms().size(), 2);
    if (condition.getTerms().size() == 2) {
        CHECK(condition.getTerms()[0].field == "oe" && condition.getTerms()[0].op == Condition::Term::EQUAL);
        CHECK(condition.getTerms()[1].value == 0.01f && condition.getTerms()[1].offValue == 0.008f);
    }
    CHECK(!condition.evaluate({ true, false }) && condition.evaluate({ true, true }));

    CHECK(condition.parse("ain[0].value<-5 OR din#3 != 0"));
    CHECK(condition.getTerms()[0].value == -5 && condition.getTerms()[1].bit == 3);
    CHECK(condition.evaluate({ false, true }) && !condition.evaluate({ false, false }));

    for (const char *text : { "a", "a >", "a > b", "> 1", "a > 1 b < 2", "a > 1 AND", "a = 1 AND b = 1 OR c = 1", "a ~ 1", "a > 1 OFF",
                              "a > 1 OFF 2", "a < 1 OFF 0", "a = 1 OFF 0", "a#9 = 1", "a#0 = 1", "a = nan" }) {
        if (condition.parse(text)) {
            FAIL("parsed: %s", text);
        }
    }
}

TEST(history_condition_term_with_two_levels) {
    Condition condition;
    CHECK(condition.parse("i > 10 OFF 8 AND din#2 = 1"));
    const auto &term = condition.getTerms()[0];
    CHECK(!term.evaluate(9, false) && term.evaluate(10.1f, false));
    CHECK(term.evaluate(9, true) && !term.evaluate(8, true));
    CHECK(term.evaluate(NAN, true) && !term.evaluate(NAN, false));
    CHECK(condition.getTerms()[1].evaluate(2, false) && !condition.getTerms()[1].evaluate(5, true));
}

TEST(history_condition_format) {
    Condition condition;
    for (const char *text : { "", "oe = 1 AND i.mon > 0.01 OFF 0.008", "ain[0].value < -5 OR din#3 != 0 OR p > 1.5e+07", "u > 0.12345679" }) {
        CHECK(condition.parse(text));
        CHECK(condition.format() == text);
    }
    // OFF that is the same number says nothing
    CHECK(condition.parse("a>1 off 1 or b<2"));
    CHECK(condition.isAny() && condition.format() == "a > 1 OR b < 2");

    std::vector<Condition::Term> terms = condition.getTerms();
    condition.set(terms, false);
    CHECK(condition.format() == "a > 1 AND b < 2");
    terms.pop_back();
    condition.set(terms, true);
    CHECK(!condition.isAny() && condition.format() == "a > 1");
}

TEST(history_rule_fields_and_name) {
    std::vector<std::string> fields = { "u", "i" };
    CHECK(splitFields(" u , i ") == fields && joinFields(fields) == "u,i");
    CHECK(isValidRuleName("output-1_a") && !isValidRuleName("") && !isValidRuleName("../x") && !isValidRuleName("a b"));
}

////////////////////////////////////////////////////////////////////////////////
// Samples

TEST(history_averager) {
    Averager averager(0.01, false);
    Block samples;
    // 1 ms readings in chunks of 7
    std::vector<float> all;
    double firstTime = -1;
    for (int chunk = 0; chunk < 10; chunk++) {
        Block readings = { 5 + chunk * 0.007, 100, 0.001, chunk == 0, {}, {} };
        for (int i = 0; i < 7; i++) {
            readings.values.push_back((float)(chunk * 7 + i));
        }
        if (averager.add(readings, samples)) {
            CHECK_EQ(samples.gap, all.empty());
            CHECK(isNear(samples.period, 0.01) && samples.utcOffset == 100);
            CHECK(isNear(samples.time, 5 + all.size() * 0.01));
            firstTime = all.empty() ? samples.time : firstTime;
            all.insert(all.end(), samples.values.begin(), samples.values.end());
        }
    }
    CHECK_EQ(all.size(), 7);
    CHECK(isNear(firstTime, 5) && isNear(all[0], 4.5) && isNear(all[6], 64.5));

    // lost readings, then a gap
    Block lost = { 6, 100, 0.001, true, std::vector<float>(10, NAN) };
    CHECK(averager.add(lost, samples) && samples.gap && isnan(samples.values[0]));

    Averager bits(0.002, true);
    CHECK(bits.add({ 0, 0, 0.001, true, { 3, 6 } }, samples));
    CHECK(samples.values.size() == 1 && samples.values[0] == (float)(2 | 7 << 8));

    // slower readings than the rule: every one
    Averager slow(0.001, false);
    CHECK(slow.add({ 0, 0, 0.005, true, { 1, 2, 3 } }, samples) && samples.values.size() == 3 && samples.period == 0.005);
}

namespace {

// a rule with the field 0 and the condition, 1 ms readings
struct RuleTest {
    DetailRecorder recorder;
    std::vector<double> times; // of the recorded samples
    std::vector<std::pair<bool, double>> events;
    double now = 100;
    float value = 0;

    static Rule makeRule(const char *condition) {
        Rule rule;
        rule.name = "r";
        rule.fields = { "u" };
        rule.condition = condition;
        rule.period = 0.01;
        rule.before = 2;
        rule.after = 1;
        return rule;
    }
    explicit RuleTest(const char *condition) : recorder(makeRule(condition), { false }, 100) {
        recorder.onSamples = [this](int, Block &&samples) {
            for (size_t i = 0; i < samples.values.size(); i++) {
                times.push_back(samples.time + i * samples.period);
            }
        };
        recorder.onRecording = [this](bool started, double time) { events.push_back({ started, time }); };
    }
    // also the readings of the first term if readTerm
    void run(double seconds, bool readTerm = false) {
        for (int i = 0; i < (int)lround(seconds * 10); i++) {
            Block readings = { now, 0, 0.001, now == 100, std::vector<float>(100, value) };
            recorder.addReadings(0, readings);
            if (readTerm) {
                recorder.addTermReadings(0, readings);
            }
            now += 0.1;
            recorder.process(now);
        }
    }
    void check(double from, double to) {
        CHECK(!times.empty());
        if (!times.empty()) {
            // whole blocks of 0.1 s
            CHECK(times.front() <= from + 0.011 && times.front() > from - 0.12);
            CHECK(times.back() >= to - 0.011 && times.back() < to + 0.12);
            for (size_t i = 1; i < times.size(); i++) {
                CHECK(isNear(times[i] - times[i - 1], 0.01, 1e-4));
            }
        }
    }
};

} // namespace

TEST(history_detail_has_the_time_before_and_after_the_condition) {
    RuleTest recording("oe = 1");
    recording.run(10);
    recording.recorder.addTermValue(0, 109.5, 1);
    recording.run(5);
    CHECK_EQ(recording.events.size(), 1);
    recording.recorder.addTermValue(0, 114.5, 0);
    recording.run(10);
    recording.check(107.5, 115.5);
    CHECK_EQ(recording.events.size(), 2);
    if (recording.events.size() == 2) {
        CHECK(recording.events[0].first && recording.events[0].second == 107.5);
        CHECK(!recording.events[1].first && isNear(recording.events[1].second, 115.5));
    }
    // again, later
    recording.times.clear();
    recording.recorder.addTermValue(0, recording.now, 1);
    recording.run(1);
    recording.recorder.addTermValue(0, recording.now, 0);
    recording.run(6);
    recording.check(123, 127);
}

TEST(history_detail_starts_with_the_first_sample) {
    // the time before the condition is before the start of the recorder
    RuleTest recording("oe = 1");
    recording.recorder.addTermValue(0, 101, 1);
    recording.run(3);
    recording.recorder.addTermValue(0, 103, 0);
    recording.run(5);
    // and here a part of it is already recorded
    recording.recorder.addTermValue(0, 105, 1);
    recording.run(1);
    recording.check(100, 109);
    std::vector<std::pair<bool, double>> expected = { { true, 100 }, { false, 104 }, { true, 104 } };
    CHECK(recording.events == expected);
}

TEST(history_detail_of_a_single_reading_over_the_level) {
    RuleTest recording("u > 5");
    recording.run(5, true);
    Block spike = { recording.now, 0, 0.001, false, std::vector<float>(100, 0.0f) };
    spike.values[50] = 6;
    recording.recorder.addReadings(0, spike);
    recording.recorder.addTermReadings(0, spike);
    recording.now += 0.1;
    recording.recorder.process(recording.now);
    recording.run(6, true);
    recording.check(103.05, 106.05);
    CHECK_EQ(recording.events.size(), 2);
}

TEST(history_detail_with_two_terms_in_the_order_of_their_time) {
    // a is true only when b is not: the condition never is, also if the
    // changes come in another order
    RuleTest recording("a = 1 AND b = 1");
    recording.recorder.addTermValue(0, 99, 1);
    recording.recorder.addTermValue(1, 102.6, 1);
    recording.recorder.addTermValue(0, 102.5, 0);
    recording.run(10);
    CHECK(recording.events.empty() && recording.times.empty());
}

TEST(history_detail_without_a_condition) {
    RuleTest recording("");
    recording.run(5);
    recording.recorder.stop(recording.now);
    recording.check(100, 105);
    CHECK_EQ(recording.events.size(), 2);
}

TEST(history_detail_tells_what_is_missing) {
    // 10 s are recorded, 10 s are not, twice
    RuleTest recording("oe = 1");
    int numGaps = 0;
    double end = 0;
    double longestStep = 0;
    recording.recorder.onSamples = [&](int, Block &&samples) {
        numGaps += samples.gap;
        if (!samples.gap) {
            longestStep = std::max(longestStep, fabs(samples.time - end));
        }
        end = samples.end();
    };
    for (int i = 0; i < 2; i++) {
        recording.recorder.addTermValue(0, recording.now, 1);
        recording.run(10);
        recording.recorder.addTermValue(0, recording.now, 0);
        recording.run(10);
    }
    CHECK_EQ(numGaps, 2);
    CHECK(end > 100 && longestStep < 1e-6);
}

TEST(history_detail_short_breaks_do_not_repeat_samples) {
    RuleTest recording("oe = 1");
    for (int i = 0; i < 5; i++) {
        recording.recorder.addTermValue(0, recording.now, 1);
        recording.run(1);
        recording.recorder.addTermValue(0, recording.now, 0);
        recording.run(2);
    }
    recording.run(6);
    recording.check(100, 114);
    CHECK_EQ(recording.events.size(), 2);
}

////////////////////////////////////////////////////////////////////////////////
// Files

TEST(history_detail_file) {
    TestFile file;
    FieldInfo field = makeField();
    std::vector<float> samples;
    for (int i = 0; i < 1000; i++) {
        samples.push_back((float)i);
    }
    samples[999] = NAN;
    {
        ChunkWriter writer;
        CHECK(writer.open(file.path, 0, { "PSU", "1" }));
        CHECK(writeDetail(writer, field, 1000.5, 0.01, 0.01, samples, true));
        CHECK(writeDetail(writer, makeField(3), 2000, 0.5, 0.5, { (float)(1 | 7 << 8) }, false));
        CHECK(writer.sync());
        CHECK_EQ(writer.getSize(), fs::file_size(file.path));
    }
    std::vector<DetailFileField> fields;
    CHECK(getDetailFileFields(file.path, fields) && fields.size() == 2);
    if (fields.size() == 2) {
        CHECK(isNear(fields[0].from, 1000.5) && isNear(fields[0].to, 1010.5) && fields[0].period == 0.01 && !fields[0].hasRanges);
        CHECK(isNear(fields[1].from, 2000) && isNear(fields[1].to, 2000.5) && fields[1].period == 0.5 && fields[1].hasRanges);
    }

    // a part of it
    std::vector<double> times;
    std::vector<Record> records;
    uint32_t count = 0;
    DetailReader reader;
    bool continues = true;
    reader.onChunk = [&](const DetailChunk &chunk) {
        CHECK(chunk.period == 0.01 && !chunk.isComplete);
        count += chunk.count;
        continues = chunk.continues;
        float two[2];
        CHECK(chunk.read(chunk.count - 2, 2, two) && two[0] == 58 && two[1] == 59);
    };
    reader.onRecord = [&](double time, double, const Record &record) {
        times.push_back(time);
        records.push_back(record);
    };
    CHECK(readDetailFile(file.path, field, 1001, 1001.1, reader));
    CHECK_EQ(count, 10);
    // the samples before it are not in the range
    CHECK(!continues);
    CHECK_EQ(records.size(), 10);
    CHECK(records.size() == 10 && isNear(times[0], 1001) && records[0].avg == 50 && records[9].avg == 59);

    // the blocks
    records.clear();
    reader.onChunk = [&](const DetailChunk &chunk) { continues = chunk.continues; };
    reader.maxRecordTime = 0.64;
    CHECK(readDetailFile(file.path, field, 0, 3000, reader));
    CHECK_EQ(records.size(), 16);
    CHECK(continues);
    Record sum = EMPTY_RECORD;
    for (const auto &record : records) {
        addRecord(sum, record, false);
    }
    CHECK(sum.min == 0 && sum.max == 998 && isNear(sum.avg, 499, 1e-2) && isNear(sum.validTime, 9.99, 1e-4));

    records.clear();
    reader.onChunk = nullptr;
    CHECK(readDetailFile(file.path, makeField(3), 0, 3000, reader));
    CHECK(records.size() == 1 && records[0].min == 1 && records[0].max == 7);

    CHECK(getDetailFileName(1766361600 + 3661.5) == "20251222-010101");
}

TEST(history_samples_without_a_gap) {
    TestFile files[2];
    FieldInfo field = makeField();
    float next = 0;
    auto makeSamples = [&](int count) {
        std::vector<float> samples(count);
        for (float &sample : samples) {
            sample = next++;
        }
        return samples;
    };
    {
        ChunkWriter writer;
        CHECK(writer.open(files[0].path, 0, { "PSU", "1" }));
        // 0 - 99, then 100 - 499 in two chunks with the times corrected a bit
        CHECK(writeDetail(writer, field, 1000, 0.01, 0.01, makeSamples(100), false));
        CHECK(writeDetail(writer, field, 1001.001, 0.01, 0.01, makeSamples(200), false));
        CHECK(writeDetail(writer, makeField(3), 1001, 0.01, 0.01, makeSamples(1000), true));
        next = 300;
        CHECK(writeDetail(writer, field, 1003.004, 0.01, 0.01, makeSamples(200), true));
        CHECK(writer.sync());
    }
    {
        ChunkWriter writer;
        CHECK(writer.open(files[1].path, 0, { "PSU", "1" }));
        // 500 - 699 and one without a value, 701 - 999
        std::vector<float> samples = makeSamples(500);
        samples[200] = NAN;
        CHECK(writeDetail(writer, field, 1005, 0.01, 0.01, samples, true));
        // the chunk before it was deleted
        CHECK(writeDetail(writer, field, 1020, 0.01, 0.01, makeSamples(300), true));
        // another period
        CHECK(writeDetail(writer, field, 1023, 0.02, 0.02, makeSamples(400), true));
        CHECK(writer.sync());
    }

    std::vector<std::string> paths = { files[0].path, files[1].path };
    auto check = [&](double from, double to, uint32_t maxCount, float first, size_t count, double time, uint64_t numInRange) {
        Samples samples;
        CHECK(readSamples(makeParts(paths, from, to), field, maxCount, samples));
        CHECK_EQ(samples.values.size(), count);
        CHECK_EQ(samples.numInRange, numInRange);
        CHECK(isNear(samples.time, time, 1e-5) && isNear(samples.period, 0.01, 1e-9));
        for (size_t i = 0; i < samples.values.size(); i++) {
            if (samples.values[i] != first + i) {
                FAIL("sample %d is %g instead of %g", (int)i, samples.values[i], first + i);
                break;
            }
        }
    };
    // over both files, up to the one without a value
    check(0, 1023, 1000000, 100, 600, 1001.001, 100 + 400 + 499 + 300);
    // the newest of them
    check(0, 1023, 250, 450, 250, 1003.004 + 1.5, 1299);
    check(0, 1023, 200, 500, 200, 1005, 1299);
    // only a part of the time
    check(1002.001, 1004.004, 1000, 200, 200, 1002.001, 200);
    check(1006, 1020, 1000, 701, 299, 1007.01, 100 + 299);
    // the longest one has another period
    Samples samples;
    CHECK(readSamples(makeParts(paths, 1010, 1100), field, 1000, samples) && samples.values.size() == 400 && samples.period == 0.02);

    CHECK(readSamples(makeParts(paths, 1010, 1019), field, 1000, samples) && samples.values.empty() && samples.numInRange == 0);
    CHECK(readSamples({}, field, 1000, samples) && samples.values.empty());
}

TEST(history_all_samples) {
    TestFile files[2];
    FieldInfo field = makeField();
    float next = 0;
    auto makeSamples = [&](int count) {
        std::vector<float> samples(count);
        for (float &sample : samples) {
            sample = next++;
        }
        return samples;
    };
    {
        ChunkWriter writer;
        CHECK(writer.open(files[0].path, 0, { "PSU", "1" }));
        // 0 - 299 in two chunks with the time corrected a bit
        CHECK(writeDetail(writer, field, 1000, 0.01, 0.01, makeSamples(100), false));
        CHECK(writeDetail(writer, field, 1001.001, 0.01, 0.01, makeSamples(200), true));
        CHECK(writeDetail(writer, makeField(3), 1001, 0.01, 0.01, std::vector<float>(1000, 2), true));
        CHECK(writer.sync());
    }
    {
        ChunkWriter writer;
        CHECK(writer.open(files[1].path, 0, { "PSU", "1" }));
        // 300 - 799, one of them without a value; the chunk before the next one was deleted; another period
        std::vector<float> samples = makeSamples(500);
        samples[200] = NAN;
        CHECK(writeDetail(writer, field, 1003.001, 0.01, 0.01, samples, true));
        CHECK(writeDetail(writer, field, 1020, 0.01, 0.01, makeSamples(300), true));
        CHECK(writeDetail(writer, field, 1023, 0.02, 0.02, makeSamples(400), true));
        CHECK(writer.sync());
    }

    std::vector<std::string> paths = { files[0].path, files[1].path };
    // gaps: the samples that don't follow the one before
    auto check = [&](const std::vector<DetailPart> &parts, uint64_t maxCount, int first, int last, std::vector<int> gaps) {
        DetailSampleReader reader(parts, field, maxCount, 1000);
        CHECK_EQ(reader.getCount(), last - first + 1);
        CHECK(reader.getPeriod() == (last >= 1100 ? 0.02 : 0.01));
        float min;
        float max;
        CHECK(reader.getRange(min, max) && min == first && max == last);
        // each time the same ones
        for (int i = 0; i < 2; i++) {
            int sample = first;
            std::vector<int> actualGaps;
            CHECK(reader.read([&](const eez::analysis::SampleBlock &block) {
                if (block.isAfterGap) {
                    actualGaps.push_back(sample);
                }
                CHECK(block.period == (sample >= 1100 ? 0.02 : 0.01));
                double time = sample < 100 ? sample * 0.01 : sample < 300 ? 1.001 + (sample - 100) * 0.01 :
                    sample < 800 ? 3.001 + (sample - 300) * 0.01 : sample < 1100 ? 20 + (sample - 800) * 0.01 : 23 + (sample - 1100) * 0.02;
                CHECK(fabs(block.time - time) < 1e-6);
                for (size_t k = 0; k < block.count; k++, sample++) {
                    if (sample == 500 ? !isnan(block.values[k]) : block.values[k] != sample) {
                        FAIL("the sample %d is %g", sample, block.values[k]);
                        return false;
                    }
                }
                return true;
            }));
            CHECK_EQ(sample, last + 1);
            CHECK(actualGaps == gaps);
        }
    };
    check(makeParts(paths, 0, 2000), 100000, 0, 1499, { 0, 800, 1100 });
    // the newest ones: also from the middle of a chunk, at the start of one, only of the older file
    check(makeParts(paths, 0, 2000), 1500, 0, 1499, { 0, 800, 1100 });
    check(makeParts(paths, 0, 2000), 1250, 250, 1499, { 250, 800, 1100 });
    check(makeParts(paths, 0, 2000), 700, 800, 1499, { 800, 1100 });
    check(makeParts(paths, 0, 2000), 500, 1000, 1499, { 1000, 1100 });
    check(makeParts(paths, 0, 2000), 1, 1499, 1499, { 1499 });
    check(makeParts(paths, 0, 1002.5), 50, 200, 249, { 200 });

    // the ones that have their middle in the range
    std::vector<DetailPart> parts = makeParts(paths, 1000 - MAX_SAMPLE_PERIOD, 2000);
    selectMiddles(parts, 1002.002, 1021);
    check(parts, 100000, 200, 899, { 200, 800 });
    check(parts, 150, 750, 899, { 750, 800 });

    // it stops when it is told to
    DetailSampleReader reader(makeParts(paths, 0, 2000), field, 100000);
    int numBlocks = 0;
    CHECK(reader.read([&](const eez::analysis::SampleBlock &) { return ++numBlocks < 2; }));
    CHECK_EQ(numBlocks, 2);

    float min;
    float max;
    DetailSampleReader none(makeParts(paths, 1010, 1019), field, 100000);
    CHECK(none.getCount() == 0 && isnan(none.getPeriod()) && !none.getRange(min, max));
    CHECK(none.read([](const eez::analysis::SampleBlock &) { return false; }));
}

TEST(history_samples_with_the_middle_in_the_range) {
    TestFile file;
    FieldInfo field = makeField();
    std::vector<float> values;
    for (int i = 0; i < 1000; i++) {
        values.push_back((float)i);
    }
    {
        ChunkWriter writer;
        CHECK(writer.open(file.path, 0, { "PSU", "1" }));
        CHECK(writeDetail(writer, field, 1000, 0.01, 0.01, values, false));
        CHECK(writer.sync());
    }

    // sample i is from 1000 + i / 100, its middle is 0.005 s later
    auto check = [&](double from, double to, int first, int last) {
        std::vector<DetailPart> parts = makeParts({ file.path }, from - MAX_SAMPLE_PERIOD, to + MAX_SAMPLE_PERIOD);
        selectMiddles(parts, from, to);
        Samples samples;
        CHECK(readSamples(parts, field, 100000, samples));
        CHECK_EQ((int)samples.values.size(), last - first + 1);
        CHECK(samples.values.empty() || (samples.values.front() == first && samples.values.back() == last));

        // the blocks and the samples before and after them are the same samples
        double sum = 0;
        double time = 0;
        DetailReader reader;
        reader.maxRecordTime = INFINITY;
        reader.onRecord = [&](double, double, const Record &record) {
            CHECK(record.min >= first && record.max <= last);
            sum += (double)record.avg * record.validTime;
            time += record.validTime;
        };
        CHECK(readDetailPart(parts[0], field, reader));
        CHECK(isNear(time, (last - first + 1) * 0.01, 1e-4));
        CHECK(time == 0 || isNear(sum / time, (first + last) / 2.0, 1e-2));
    };
    // the ends are between the middles
    check(1001, 1002, 100, 199);
    check(1001.004, 1002.006, 100, 200);
    check(1001.006, 1002.004, 101, 199);
    // on the middles: both are measured
    check(1001.005, 1002.005, 100, 200);
    check(1001.005, 1001.005, 100, 100);
    // between two of them
    check(1001.006, 1001.014, 101, 100);
    // more than there is
    check(0, 3000, 0, 999);
    check(1000.64, 1005.12, 64, 511);
    check(1020, 1030, 0, -1);
}

TEST(history_sample_at_a_time) {
    TestFile file;
    FieldInfo field = makeField();
    {
        ChunkWriter writer;
        CHECK(writer.open(file.path, 0, { "PSU", "1" }));
        CHECK(writeDetail(writer, field, 1000, 0.01, 0.01, { 0, 1, 2, NAN, 4 }, false));
        // the time is corrected: 3 ms after the end of the one before
        CHECK(writeDetail(writer, field, 1000.053, 0.01, 0.01, { 5, 6 }, true));
        CHECK(writeDetail(writer, makeField(3), 1000, 0.01, 0.01, { (float)(1 | 7 << 8) }, false));
        CHECK(writer.sync());
    }
    std::vector<DetailPart> parts = makeParts({ file.path }, 1000 - MAX_SAMPLE_PERIOD, 1000 + MAX_SAMPLE_PERIOD);
    auto check = [&](double time, float value, double start) {
        DataPoint point;
        CHECK(readSampleAt(parts, field, time, point));
        CHECK(point.isSample && point.record.min == value && point.record.max == value && point.record.avg == value);
        CHECK(isNear(point.time, start) && isNear(point.length, 0.01) && isNear(point.record.validTime, 0.01));
    };
    check(1000, 0, 1000);
    check(1000.009, 0, 1000);
    // where one ends and the next one starts it is the next one
    check(1000.01, 1, 1000.01);
    check(1000.045, 4, 1000.04);
    check(1000.051, 4, 1000.04);
    check(1000.0525, 5, 1000.053);
    check(1000.072, 6, 1000.063);

    DataPoint point;
    CHECK(readSampleAt(parts, field, 1000.035, point) && isnan(point.record.avg) && point.record.validTime == 0);
    CHECK(!readSampleAt(parts, field, 999.99, point));
    CHECK(!readSampleAt(parts, field, 1000.08, point));
    CHECK(!readSampleAt({}, field, 1000, point));
    CHECK(readSampleAt(parts, makeField(3), 1000.005, point) && point.record.min == 1 && point.record.max == 7);
}

TEST(history_samples_have_the_period_of_the_clock) {
    // blocks of 0.1 s, the clock is 150 ppm slow, the times are 0.1 ms off
    const double REAL_PERIOD = 0.001 * (1 + 150e-6);
    std::vector<SampleTime> times;
    for (int i = 0; i < 100; i++) {
        times.push_back({ 100.0 * i, 1.7e9 + 100 * i * REAL_PERIOD + (i % 2 ? 1e-4 : -1e-4) });
    }
    double period = 0.001;
    double time = fitSampleTimes(times, 50, 9950, period);
    CHECK(fabs(period / REAL_PERIOD - 1) < 2e-6);
    CHECK(fabs(time - (1.7e9 + 50 * REAL_PERIOD)) < 2e-5);

    // less than a second: the one of the stream
    period = 0.001;
    CHECK(fabs(fitSampleTimes(times, 250, 800, period) - (times[2].time + 0.05)) < 1e-6);
    CHECK(period == 0.001);

    // one time doesn't fit
    times[50].time += 0.005;
    CHECK(fabs(fitSampleTimes(times, 0, 10000, period) - times[0].time) < 1e-6);
    CHECK(period == 0.001);
    CHECK(fitSampleTimes(times, 6000, 10000, period) > 0 && period != 0.001);

    // too far off to be a clock
    times.clear();
    for (int i = 0; i < 100; i++) {
        times.push_back({ 100.0 * i, 100 * i * 0.00101 });
    }
    period = 0.001;
    CHECK(fitSampleTimes(times, 0, 10000, period) == 0 && period == 0.001);
}

TEST(history_detail_with_the_error_of_the_clock) {
    // 100 s of samples, the clock of the module is 200 ppm slow
    const double REAL_PERIOD = 0.01 * (1 + 200e-6);
    TestFile file;
    FieldInfo field = makeField();
    std::vector<float> values;
    for (int i = 0; i < 10000; i++) {
        values.push_back((float)i);
    }
    {
        ChunkWriter writer;
        CHECK(writer.open(file.path, 0, { "PSU", "1" }));
        CHECK(writeDetail(writer, field, 1000, 0.01, REAL_PERIOD, values, false));
        CHECK(writer.sync());
    }

    std::vector<DetailFileField> fields;
    CHECK(getDetailFileFields(file.path, fields) && fields.size() == 1 && isNear(fields[0].from, 1000) && isNear(fields[0].to, 1100.02));

    // a part of the chunk
    Samples samples;
    CHECK(readSamples(makeParts({ file.path }, 1080, 1090), field, 100000, samples));
    CHECK(isNear(samples.period, REAL_PERIOD, 1e-9));
    CHECK(samples.values.size() > 0 && isNear(samples.time, 1000 + samples.values[0] * REAL_PERIOD, 1e-5));
    CHECK(samples.time >= 1080 && samples.time < 1080 + REAL_PERIOD);

    std::vector<double> times;
    DetailReader reader;
    reader.onChunk = [&](const DetailChunk &chunk) { CHECK(chunk.period == 0.01 && isNear(chunk.realPeriod, REAL_PERIOD, 1e-9)); };
    reader.onRecord = [&](double time, double length, const Record &record) {
        CHECK(isNear(length, REAL_PERIOD, 1e-9) && isNear(time, 1000 + record.avg * REAL_PERIOD, 1e-5));
        times.push_back(time);
    };
    CHECK(readDetailFile(file.path, field, 1050, 1051, reader));
    // 99.98 of them are in a second
    CHECK(times.size() == 99 || times.size() == 100);
}

TEST(history_averager_with_ranges) {
    Averager averager(0.004, false, true);
    Block samples;
    CHECK(averager.add({ 0, 0, 0.001, true, { 1, 1, 9, 1, 2, NAN, -4, 2, 5 }, {} }, samples));
    CHECK(samples.values == std::vector<float>({ 3, 0 }) && samples.ranges.size() == 2);
    if (samples.ranges.size() == 2) {
        CHECK(samples.ranges[0].min == 1 && samples.ranges[0].max == 9);
        CHECK(samples.ranges[1].min == -4 && samples.ranges[1].max == 2);
    }
    // the next sample starts with its own
    CHECK(averager.add({ 0.009, 0, 0.001, false, { 5, 5, 5 }, {} }, samples));
    CHECK(samples.ranges.size() == 1 && samples.ranges[0].min == 5 && samples.ranges[0].max == 5);

    // a bit field has them in its samples, and the readings themselves need none
    Averager bits(0.002, true, true);
    CHECK(bits.add({ 0, 0, 0.001, true, { 3, 6 }, {} }, samples) && samples.ranges.empty());
    Averager same(0.001, false, true);
    CHECK(same.add({ 0, 0, 0.001, true, { 3, 6 }, {} }, samples) && samples.ranges.empty());
}

namespace {

// samples with a value that is their number and a range of 1 around it
void makeSamplesWithRanges(int first, int count, std::vector<float> &samples, std::vector<SampleRange> &ranges) {
    samples.clear();
    ranges.clear();
    for (int i = first; i < first + count; i++) {
        samples.push_back((float)i);
        ranges.push_back({ (float)i - 1, (float)i + 1 });
    }
}

} // namespace

TEST(history_detail_with_ranges) {
    TestFile file;
    FieldInfo field = makeField();
    std::vector<float> samples;
    std::vector<SampleRange> ranges;
    makeSamplesWithRanges(0, 200, samples, ranges);
    ranges[70].max = 1000;
    {
        ChunkWriter writer;
        CHECK(writer.open(file.path, 0, { "PSU", "1" }));
        CHECK(writeDetail(writer, field, 1000, 0.5, 0.5, samples, false, ranges));
        CHECK(writer.sync());
    }
    std::vector<DetailFileField> fields;
    CHECK(getDetailFileFields(file.path, fields) && fields.size() == 1 && fields[0].hasRanges && fields[0].period == 0.5);

    // each sample, and the blocks
    std::vector<Record> records;
    DetailReader reader;
    reader.onRecord = [&](double, double, const Record &record) { records.push_back(record); };
    std::vector<float> read;
    std::vector<SampleRange> readRanges;
    reader.onChunk = [&](const DetailChunk &chunk) { CHECK(chunk.readAll(read, readRanges)); };
    CHECK(readDetailFile(file.path, field, 1030, 1040, reader));
    CHECK(records.size() == 20 && records[0].min == 59 && records[0].avg == 60 && records[0].max == 61 && records[10].max == 1000);
    CHECK(read.size() == 20 && readRanges.size() == 20 && read[10] == 70 && readRanges[10].min == 69 && readRanges[10].max == 1000);
    records.clear();
    reader.maxRecordTime = 32;
    CHECK(readDetailFile(file.path, field, 0, 2000, reader));
    CHECK(records.size() == 4 && records[0].min == -1 && records[0].max == 64 && records[1].max == 1000 && records[3].max == 200);

    // without a part of the samples
    TestFile left;
    {
        ChunkWriter writer;
        CHECK(writer.open(left.path, 0, { "PSU", "1" }));
        ChunkReader chunks;
        bool isAnyLeft = false;
        chunks.onChunk = [&](const FieldInfo &chunkField, uint16_t, int64_t time, ChunkPayload &payload) {
            CHECK(writeDetailOutside(writer, chunkField, time, payload, 1010, 1080, isAnyLeft));
        };
        CHECK(readChunkFile(file.path, chunks) && isAnyLeft && writer.sync());
    }
    records.clear();
    reader.maxRecordTime = 0;
    reader.onChunk = nullptr;
    CHECK(readDetailFile(left.path, field, 0, 2000, reader));
    CHECK(records.size() == 60 && records[19].max == 20 && records[20].min == 159 && records[20].avg == 160 && records[59].max == 200);

    // what a cursor shows, and the measured values: the average, not the range
    DataPoint point;
    CHECK(readSampleAt(makeParts({ file.path }, 0, 2000), field, 1035.1, point) && point.record.avg == 70 && point.record.max == 1000);
    CHECK(!point.isSample);
    DetailSampleReader sampleReader(makeParts({ file.path }, 0, 2000), field, 1000);
    float min;
    float max;
    CHECK(sampleReader.getRange(min, max) && min == 0 && max == 199);
}

TEST(history_detail_files_are_merged) {
    TestFile files[3];
    TestFile merged;
    FieldInfo field = makeField();
    std::vector<float> samples;
    std::vector<SampleRange> ranges;
    // chunks of 10 s: the ones of the first two files follow each other, the third file is after a gap
    int next = 0;
    for (int i = 0; i < 3; i++) {
        ChunkWriter writer;
        CHECK(writer.open(files[i].path, 0, { "PSU", "1" }));
        for (int j = 0; j < 30; j++) {
            makeSamplesWithRanges(next, 10, samples, ranges);
            double time = 1000 + (i == 2 ? 100 : 0) + next;
            CHECK(writeDetail(writer, field, time, 1, 1, samples, next > 0 && (i < 2 || j > 0), ranges));
            CHECK(writeDetail(writer, makeField(3), time, 1, 1, std::vector<float>(10, (float)(1 | 7 << 8)), true));
            next += 10;
        }
        CHECK(writer.sync());
    }
    CHECK(mergeDetailFiles({ files[0].path, files[1].path, files[2].path }, merged.path, { "PSU", "1" }));
    CHECK(fs::file_size(merged.path) < fs::file_size(files[0].path) * 2);

    int numChunks = 0;
    int numContinues = 0;
    int sample = 0;
    DetailReader reader;
    reader.onChunk = [&](const DetailChunk &chunk) {
        numChunks++;
        numContinues += chunk.continues;
    };
    reader.onRecord = [&](double time, double, const Record &record) {
        CHECK(record.avg == sample && record.min == sample - 1 && record.max == sample + 1);
        CHECK(isNear(time, 1000 + sample + (sample >= 600 ? 100 : 0), 1e-5));
        sample++;
    };
    CHECK(readDetailFile(merged.path, field, 0, 5000, reader));
    CHECK_EQ(sample, 900);
    CHECK_EQ(numChunks, 2);
    CHECK_EQ(numContinues, 0);
    reader.onChunk = nullptr;
    int numBits = 0;
    reader.onRecord = [&](double, double, const Record &record) { numBits += record.min == 1 && record.max == 7; };
    CHECK(readDetailFile(merged.path, makeField(3), 0, 5000, reader));
    CHECK_EQ(numBits, 900);

    // nothing is lost if one of them can't be read
    TestFile other;
    CHECK(!mergeDetailFiles({ files[0].path, files[1].path + "x" }, other.path, { "PSU", "1" }));
}

TEST(history_samples_of_the_rule_that_is_enough) {
    // every second with ranges all the time, 1 ms from 100 to 200, 0.1 s without ranges from 150 to 300
    std::vector<DetailRun> runs = {
        { "slow", 0, 0, 1000, 1, true },
        { "fast", 0, 100, 200, 0.001, false },
        { "medium", 0, 150, 300, 0.1, false },
    };
    auto get = [&](double from, double to, double maxPeriod) {
        std::string text;
        double end = from;
        for (const auto &part : selectDetailParts(runs, from, to, maxPeriod)) {
            double start = std::max(part.from, part.firstMiddle);
            CHECK(start >= end);
            end = part.to;
            text += part.path + ":" + std::to_string((int)start) + "-" + std::to_string((int)part.to) + " ";
        }
        return text;
    };
    // the shortest samples
    CHECK(get(0, 1000, 0) == "slow:0-100 fast:100-200 medium:200-300 slow:300-1000 ");
    CHECK(get(0, 1000, 0.5) == "slow:0-100 fast:100-200 medium:200-300 slow:300-1000 ");
    // the ones that are enough, also if there are shorter ones
    CHECK(get(0, 1000, 1) == "slow:0-1000 ");
    CHECK(get(120, 130, 1) == "slow:120-130 ");
    // where they are missing the others
    runs[0].from = 180;
    CHECK(get(0, 1000, 1) == "fast:100-180 slow:180-1000 ");

    auto parts = selectDetailParts(runs, 0, 2000, 1);
    auto missing = getMissingRanges(parts, 0, 2000, 1);
    CHECK_EQ(missing.size(), 2);
    if (missing.size() == 2) {
        CHECK(missing[0].from == 0 && missing[0].to == 100 && missing[1].from == 1000 && missing[1].to == 2000);
    }
    CHECK_EQ(getMissingRanges(parts, 0, 2000, 500).size(), 1);
    CHECK(getMissingRanges(parts, 200, 900, 1).empty());
    CHECK_EQ(getMissingRanges({}, 5, 10, 1).size(), 1);
}

// A sample of the slow rule at the start and at the end of the fast one is there if the fast one doesn't have its middle.
TEST(history_samples_where_two_rules_meet) {
    FieldInfo info = makeField();
    auto makeRun = [](double time, double period, int count) {
        auto samples = std::make_shared<UnwrittenSamples>();
        samples->time = time;
        samples->period = samples->realPeriod = period;
        samples->samples.assign(count, 1.0f);
        if (period == 1) {
            samples->ranges.assign(count, { 1, 1 });
        }
        return DetailRun{ "", 0, time, time + count * period, period, period == 1, samples };
    };
    for (double offset : { 0.1, 0.3, 0.7, 0.9 }) {
        // the slow samples start at whole seconds
        std::vector<DetailRun> runs = { makeRun(0, 1, 100), makeRun(20 + offset, 0.01, 1000) };
        double time = 0;
        std::vector<double> middles;
        DetailReader reader;
        reader.onRecord = [&](double start, double length, const Record &record) {
            time += record.validTime;
            if (length == 1) {
                middles.push_back(start + 0.5);
            }
        };
        for (const auto &part : selectDetailParts(runs, 10, 40)) {
            readDetailPart(part, info, reader);
        }
        CHECK(isNear(time, 30, 0.011));
        CHECK(std::none_of(middles.begin(), middles.end(), [&](double middle) { return middle > 20 + offset && middle < 30 + offset; }));

        // of two samples at a time the shorter one
        for (double at : { 19.99, 20.05 + offset, 25.0, 29.95 + offset, 31.5 }) {
            DataPoint point;
            CHECK(readSampleAt(selectDetailParts(runs, at - MAX_SAMPLE_PERIOD, at + MAX_SAMPLE_PERIOD), info, at, point));
            CHECK_EQ(point.length, at > 20 + offset && at < 30 + offset ? 0.01 : 1);
            CHECK(point.time <= at + 1e-6 && point.time + point.length >= at - 1e-6);
        }
    }
}

TEST(history_detail_without_a_time_range) {
    TestFile file;
    FieldInfo field = makeField();
    std::vector<float> samples;
    for (int i = 0; i < 1000; i++) {
        samples.push_back((float)i);
    }
    {
        ChunkWriter writer;
        CHECK(writer.open(file.path, 0, { "PSU", "1" }));
        CHECK(writeDetail(writer, field, 1000.5, 0.01, 0.01, samples, false));
        CHECK(writer.sync());
    }

    // the values left
    auto getLeft = [&](double from, double to, bool &isAnyLeft) {
        TestFile left;
        {
            ChunkWriter writer;
            CHECK(writer.open(left.path, 0, { "PSU", "1" }));
            ChunkReader chunks;
            isAnyLeft = false;
            chunks.onChunk = [&](const FieldInfo &chunkField, uint16_t, int64_t time, ChunkPayload &payload) {
                CHECK(writeDetailOutside(writer, chunkField, time, payload, from, to, isAnyLeft));
            };
            CHECK(readChunkFile(file.path, chunks));
            CHECK(writer.sync());
        }
        std::vector<int> values;
        DetailReader reader;
        reader.onRecord = [&](double time, double, const Record &record) {
            CHECK(isNear(time, 1000.5 + record.avg * 0.01, 1e-5));
            values.push_back((int)record.avg);
        };
        CHECK(readDetailFile(left.path, field, 0, 3000, reader));
        return values;
    };

    bool isAnyLeft;
    std::vector<int> values = getLeft(1001, 1002, isAnyLeft);
    CHECK(isAnyLeft && values.size() == 900 && values[49] == 49 && values[50] == 150 && values.back() == 999);
    // a part of a sample
    values = getLeft(1001.005, 1001.025, isAnyLeft);
    CHECK(isAnyLeft && values.size() == 997 && values[49] == 49 && values[50] == 53);
    values = getLeft(0, 1010.49, isAnyLeft);
    CHECK(isAnyLeft && values.size() == 1 && values[0] == 999);
    values = getLeft(1010.4, 2000, isAnyLeft);
    CHECK(isAnyLeft && values.size() == 990 && values.back() == 989);
    values = getLeft(1000.5, 1010.5, isAnyLeft);
    CHECK(!isAnyLeft && values.empty());
    for (double time : { 900.0, 1010.5 }) {
        CHECK_EQ(getLeft(time, time + 100, isAnyLeft).size(), 1000);
        CHECK(isAnyLeft);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Deleting

namespace {

StoredFile makeFile(const char *rule, double from, double to, uint64_t size, bool isProtected = false) {
    StoredFile file;
    file.source = "PSU";
    file.rule = rule;
    file.from = from;
    file.to = to;
    file.size = size;
    file.isProtected = isProtected;
    return file;
}

} // namespace

TEST(history_retention) {
    std::vector<StoredFile> files = {
        makeFile("a", 100, 200, 100),
        makeFile("a", 0, 100, 100),
        makeFile("b", 50, 150, 100),
        makeFile("a", 200, 300, 100, true),
    };
    DiskLimits disk;
    auto plan = planRetention(files, {}, disk, 5, 1000);
    CHECK(plan.deleteFiles.empty() && !plan.isFull);

    // the limits of a rule: only its files
    plan = planRetention(files, { { "PSU", "a", 850, 0 } }, disk, 5, 1000);
    CHECK(plan.deleteFiles == std::vector<size_t>({ 1 }));
    plan = planRetention(files, { { "PSU", "a", 0, 150 } }, disk, 5, 1000);
    CHECK(plan.deleteFiles == std::vector<size_t>({ 1, 0 }));
    plan = planRetention(files, { { "other", "a", 1, 1 } }, disk, 5, 1000);
    CHECK(plan.deleteFiles.empty());

    // the limits of the disk: the oldest files of all the rules
    disk.maxSize = 310;
    CHECK(planRetention(files, {}, disk, 5, 1000).deleteFiles == std::vector<size_t>({ 1 }));
    disk.maxSize = 110;
    plan = planRetention(files, {}, disk, 5, 1000);
    CHECK(plan.deleteFiles == std::vector<size_t>({ 1, 2, 0 }) && !plan.isFull);
    disk.maxSize = 50;
    plan = planRetention(files, {}, disk, 5, 1000);
    CHECK(plan.deleteFiles.size() == 3 && plan.isFull);

    // the free space
    disk = DiskLimits();
    disk.minFree = 1000;
    disk.free = 850;
    CHECK(planRetention(files, {}, disk, 5, 1000).deleteFiles == std::vector<size_t>({ 1, 2 }));
}

// The estimate is the size the files really have.
TEST(history_size_estimate) {
    auto getSize = [](int numWrites) {
        TestFile file;
        ChunkWriter writer;
        CHECK(writer.open(file.path, 0, { "PSU", "1" }));
        for (int i = 0; i < numWrites; i++) {
            CHECK(writeDetail(writer, makeField(), i * WRITE_PERIOD, 0.001, 0.001, std::vector<float>(10000, 1.0f), true));
            CHECK(writeDetail(writer, makeField(3), i * WRITE_PERIOD, 0.05, 0.05, std::vector<float>(200, 1.0f), true));
        }
        CHECK(writer.finish());
        return (double)writer.getSize();
    };
    // (the first chunks come with the descriptions of the fields)
    double rate = (getSize(2) - getSize(1)) / WRITE_PERIOD;

    Rule rule;
    rule.keep = 86400;
    std::vector<double> periods = { 0.001, 0.05 };
    // the time to keep, and the last file until all of it is older
    CHECK(isNear(estimateDetailSize(rule, periods) / (rate * (86400 + 3600)), 1));
    rule.keep = 800;
    CHECK(isNear(estimateDetailSize(rule, periods) / (rate * (800 + 100)), 1));
    // files of 64 MB
    rule.keep = 86400;
    std::vector<double> manyPeriods(100, 0.001);
    double manyRate = estimateDetailSize(rule, manyPeriods) - MAX_DETAIL_FILE_SIZE;
    rule.keep = 2 * 86400;
    CHECK(isNear((estimateDetailSize(rule, manyPeriods) - MAX_DETAIL_FILE_SIZE) / manyRate, 2));

    rule.maxSize = 1000000;
    CHECK(estimateDetailSize(rule, periods) == 1000000);
    rule.keep = 0;
    CHECK(estimateDetailSize(rule, periods) == 1000000);
    rule.maxSize = 0;
    CHECK(isinf(estimateDetailSize(rule, periods)));
    CHECK(estimateDetailSize(rule, {}) == 0);

    // samples of a second with their ranges, most of them in merged files: 12 bytes and 16 for each 64 of them
    rule.period = 1;
    rule.keep = 365.0 * 86400;
    double size = estimateDetailSize(rule, { 1 });
    CHECK(size > 12.25 * rule.keep && size < 12.5 * rule.keep);
}

TEST(history_database_of_the_detail) {
    TestFile file;
    Database database;
    CHECK_EQ(database.open(file.path), Database::OPEN_NEW);
    Source source;
    source.key = "PSU-1";
    CHECK(database.addSource(source));

    Rule rule;
    rule.name = "output";
    rule.fields = { "u", "i" };
    rule.condition = "oe = 1";
    CHECK(database.setRule(source.id, rule));
    rule.period = 0.5;
    CHECK(database.setRule(source.id, rule));
    std::vector<Rule> rules;
    CHECK(database.getRules(source.id, rules));
    CHECK(rules.size() == 1 && rules[0].period == 0.5 && rules[0].fields == rule.fields && rules[0].condition == rule.condition);
    CHECK(database.deleteRule(source.id, "output") && !database.deleteRule(source.id, "output"));

    CHECK(database.setFile({ source.id, "output", "a", 10, 20, 5, 0, {}, false }));
    CHECK(database.setFile({ source.id, "output", "a", 10, 30, 6, 0, {}, false }));
    CHECK(database.setFile({ source.id, "output", "b", 5, 10, 7, 0, {}, false }));
    std::vector<DetailFile> files;
    CHECK(database.getFiles(0, 0, 100, files) && files.size() == 2 && files[0].path == "b" && files[1].size == 6);
    files.clear();
    CHECK(database.getFiles(source.id, 10, 100, files) && files.size() == 1);
    CHECK(!files[0].areFieldsKnown);

    // the fields of the files: "a" has one of them
    FieldInfo info = makeField();
    FieldInfo other = info;
    other.name = "i";
    files.clear();
    CHECK(database.getFieldFiles(source.id, info, 0, 100, files) && files.empty());
    Field field;
    field.sourceId = source.id;
    field.info = info;
    CHECK(database.addField(field));
    field.info = other;
    CHECK(database.addField(field));
    CHECK(database.setFile({ source.id, "output", "a", 10, 30, 6, 0, { { info, 12, 20, 0.5, true }, { other, 10, 30, 0.1, false } }, false }));
    CHECK(database.getFieldFiles(source.id, info, 0, 100, files) && files.size() == 1);
    if (files.size() == 1) {
        CHECK(files[0].path == "a" && files[0].fields.size() == 1);
        const DetailFileField &fileField = files[0].fields[0];
        CHECK(fileField.from == 12 && fileField.to == 20 && fileField.period == 0.5 && fileField.hasRanges);
    }
    files.clear();
    CHECK(database.getFieldFiles(source.id, info, 20, 30, files) && files.empty());
    CHECK(database.getFieldFiles(source.id, other, 20, 30, files) && files.size() == 1);
    // the new ones instead of the ones before
    CHECK(database.setFile({ source.id, "output", "a", 10, 30, 6, 0, { { info, 15, 30, 0.5, true } }, false }));
    files.clear();
    CHECK(database.getFieldFiles(source.id, other, 0, 100, files) && files.empty());
    std::vector<Field> fields;
    CHECK(database.getFields(source.id, fields) && fields.size() == 2 && fields[0].firstTime == 15 && fields[0].lastTime == 30);
    CHECK(database.deleteFile("a"));
    files.clear();
    CHECK(database.getFieldFiles(source.id, info, 0, 100, files) && files.empty());

    CHECK(database.deleteFile("b"));

    CHECK(database.addProtectedRange({ 1, 2, "x" }));
    std::vector<ProtectedRange> ranges;
    CHECK(database.getProtectedRanges(ranges) && ranges.size() == 1 && ranges[0].text == "x");
    CHECK(database.deleteProtectedRange(1, 2) && !database.deleteProtectedRange(1, 2));

    CHECK(database.getSetting("quota", 20) == 20 && database.setSetting("quota", 5) && database.getSetting("quota", 20) == 5);

    Event event;
    event.time = 5;
    event.type = "BOOKMARK";
    event.sourceId = source.id;
    CHECK(database.addEvent(event));
    CHECK(database.deleteSource(source.id));
    std::vector<Event> events;
    CHECK(database.getEvents(0, 10, 10, 0, events) && events.empty());
    database.close();
    for (const char *suffix : { "-wal", ".v1" }) {
        std::error_code ec;
        fs::remove(file.path + suffix, ec);
    }
}

TEST(history_rules_of_the_module_and_of_the_user) {
    TestFile file;
    Database database;
    CHECK_EQ(database.open(file.path), Database::OPEN_NEW);
    Source source;
    source.key = "PSU-1";
    CHECK(database.addSource(source));

    Rule output;
    output.name = "output";
    output.fields = { "u" };
    Rule other = output;
    other.name = "other";
    CHECK(database.setDefaultRules(source.id, { output, other }));
    auto getNames = [&] {
        std::vector<Rule> rules;
        CHECK(database.getRules(source.id, rules));
        std::string names;
        for (const auto &rule : rules) {
            names += rule.name + ":" + joinFields(rule.fields) + " ";
        }
        return names;
    };
    CHECK(getNames() == "output:u other:u ");

    // changed, deleted and added ones stay when the module gives its rules again
    Rule changed = output;
    changed.fields = { "u", "i" };
    Rule added = output;
    added.name = "added";
    CHECK(database.setRule(source.id, changed) && database.setRule(source.id, added));
    CHECK(database.deleteRule(source.id, "other") && !database.deleteRule(source.id, "other"));
    CHECK(database.setDefaultRules(source.id, { output, other }));
    CHECK(getNames() == "output:u,i added:u ");
    CHECK(database.deleteRule(source.id, "output") && database.deleteRule(source.id, "added"));
    CHECK(getNames().empty());
    CHECK(database.setRule(source.id, other));
    CHECK(getNames() == "other:u ");

    bool isChanged;
    CHECK(database.restoreDefaultRules(source.id, isChanged) && isChanged);
    CHECK(getNames() == "output:u other:u ");
    CHECK(database.restoreDefaultRules(source.id, isChanged) && !isChanged);
    CHECK(database.deleteSource(source.id));
    database.close();
    std::error_code ec;
    fs::remove(file.path + "-wal", ec);
}

TEST(history_range_with_the_samples_out_of_it) {
    static const double TIME = 1798063540;
    FieldInfo info;
    info.name = "u.mon";
    // 100 samples of 0.01 s, then 1000 of 0.0001 s
    std::vector<std::shared_ptr<UnwrittenSamples>> runs;
    for (double period : { 0.01, 0.0001 }) {
        auto run = std::make_shared<UnwrittenSamples>();
        run->time = runs.empty() ? TIME : TIME + 1;
        run->period = run->realPeriod = period;
        run->samples.assign(period == 0.01 ? 100 : 1000, 1.0f);
        runs.push_back(run);
    }
    auto getParts = [&](double from, double to, std::vector<DetailPart> &parts) {
        for (const auto &run : runs) {
            parts.push_back({ "", from, to, run });
        }
        return true;
    };
    struct Extended {
        double before; // how much
        double after;
        std::vector<double> times; // of the samples in it, from TIME
    };
    auto extend = [&](double from, double to, double period, bool before = true, bool after = true) {
        TimeRange range = { TIME + from, TIME + to };
        CHECK(extendToSamples(getParts, info, period, before, after, range));
        Extended extended = { TIME + from - range.from, range.to - (TIME + to), {} };
        for (double length : { extended.before, extended.after }) {
            CHECK(fabs(length / period - round(length / period)) < 0.1);
        }
        DetailReader reader;
        reader.onRecord = [&](double time, double, const Record &) { extended.times.push_back(time - TIME); };
        std::vector<DetailPart> parts;
        getParts(range.from, range.to, parts);
        for (const auto &part : parts) {
            readDetailPart(part, info, reader);
        }
        return extended;
    };

    // between the middles of two samples, in one sample and in two of them (one more after them is there too)
    for (auto [from, to] : { std::make_pair(0.506, 0.508), std::make_pair(0.509, 0.511) }) {
        auto extended = extend(from, to, 0.00001);
        CHECK_EQ(extended.times.size(), 3);
        CHECK(fabs(extended.times[0] - 0.50) < 1e-6);
        CHECK(fabs(extended.times[1] - 0.51) < 1e-6);
    }
    CHECK_EQ(extend(0.506, 0.508, 0.00001, false, true).before, 0);
    CHECK_EQ(extend(0.506, 0.508, 0.00001, true, false).after, 0);
    // a middle is in it
    auto extended = extend(0.504, 0.506, 0.00001);
    CHECK_EQ(extended.times.size(), 4);
    CHECK(fabs(extended.times[0] - 0.49) < 1e-6);

    // before the first sample, after the last one
    extended = extend(-0.01, 0.001, 0.00001);
    CHECK(extended.before == 0 && extended.times.size() == 2);
    extended = extend(1.09995, 1.2, 0.00001);
    CHECK(extended.after == 0 && extended.times.size() == 1);
    // far from all of them
    extended = extend(5, 5.001, 0.00001);
    CHECK(extended.before == 0 && extended.after == 0 && extended.times.empty());
    // not where the samples are shorter than the period
    extended = extend(1.05, 1.06, 0.001);
    CHECK(extended.before == 0 && extended.after == 0);
    extended = extend(0.1, 0.9, 0.02);
    CHECK(extended.before == 0 && extended.after == 0);
}

// The pixels can be shorter than the resolution of the time of today, 0.24 us. The samples are in
// two files, and the range can be next to the border of them.
TEST(history_range_with_the_samples_out_of_it_at_any_time) {
    static const double TIME = 1798063540;
    static const double LENGTH = 0.001;
    FieldInfo info;
    info.name = "u.mon";
    std::vector<DetailRun> runs;
    for (double time : { TIME + 0.000042, TIME + 0.100042 }) {
        auto samples = std::make_shared<UnwrittenSamples>();
        samples->time = time;
        samples->period = LENGTH;
        samples->realPeriod = LENGTH * (1 + 2e-5);
        samples->samples.assign(100, 1.0f);
        runs.push_back({ "", 0, time, time + 100 * samples->realPeriod, LENGTH, false, samples });
    }
    auto getParts = [&](double from, double to, std::vector<DetailPart> &parts) {
        parts = selectDetailParts(runs, from, to);
        return true;
    };
    int numMissing = 0;
    for (double period : { 0.0000000625, 0.000000125, 0.00000125, 0.0004 }) {
        for (int i = 0; i < 1900; i++) {
            double from = TIME + 0.005 + i * 0.0001013;
            double to = from + 0.00015;
            TimeRange range = { from, to };
            CHECK(extendToSamples(getParts, info, period, true, true, range));
            std::vector<DetailPart> parts;
            getParts(range.from, range.to, parts);
            std::vector<double> middles;
            DetailReader reader;
            reader.onRecord = [&](double time, double length, const Record &) { middles.push_back(time + length / 2); };
            for (const auto &part : parts) {
                readDetailPart(part, info, reader);
            }
            numMissing += middles.empty() || middles.front() > from + 1e-6 || middles.back() < to - 1e-6;
        }
    }
    CHECK_EQ(numMissing, 0);
}

TEST(history_events_of_a_rule) {
    TestFile file;
    Database database;
    CHECK_EQ(database.open(file.path), Database::OPEN_NEW);
    Source source;
    source.key = "PSU-1";
    CHECK(database.addSource(source));
    auto add = [&](double time, const char *type, const char *text) {
        Event event;
        event.time = time;
        event.type = type;
        event.text = text;
        event.sourceId = source.id;
        CHECK(database.addEvent(event));
    };
    add(10, "DETAIL_STARTED", "output");
    add(20, "DETAIL_STOPPED", "output: disk limits");
    add(25, "DETAIL_STARTED", "output 2");
    add(30, "DETAIL_STARTED", "output");
    add(35, "BOOKMARK", "output");
    add(40, "DETAIL_STOPPED", "output");
    add(50, "DETAIL_STARTED", "output");

    auto getTimes = [&](const char *rule, double from, double to) {
        std::vector<Event> events;
        CHECK(database.getRuleEvents(source.id, rule, from, to, events));
        std::string times;
        for (const auto &event : events) {
            times += std::to_string((int)event.time) + (event.type == "DETAIL_STARTED" ? "+" : "-");
        }
        return times;
    };
    CHECK(getTimes("output", 0, 100) == "10+20-30+40-50+");
    CHECK(getTimes("output", 22, 28) == "20-30+");
    CHECK(getTimes("output", 15, 25) == "10+20-30+");
    CHECK(getTimes("output", 60, 70) == "50+");
    CHECK(getTimes("output 2", 0, 100) == "25+");
    CHECK(getTimes("other", 0, 100) == "");
    database.close();
    std::error_code ec;
    fs::remove(file.path + "-wal", ec);
}

TEST(history_last_value_of_a_field) {
    TestFile file;
    Database database;
    CHECK_EQ(database.open(file.path), Database::OPEN_NEW);
    Source source;
    source.key = "PSU-1";
    CHECK(database.addSource(source));
    CHECK(isnan(database.getLastValue(source.id, "SET_VALUE", "u.set")));
    Event event;
    event.type = "SET_VALUE";
    event.sourceId = source.id;
    event.field = "u.set";
    for (double value : { 5.0, 3.0 }) {
        event.value = value;
        CHECK(database.addEvent(event));
    }
    event.field = "i.set";
    event.value = NAN;
    CHECK(database.addEvent(event));
    CHECK_EQ(database.getLastValue(source.id, "SET_VALUE", "u.set"), 3);
    CHECK(isnan(database.getLastValue(source.id, "SET_VALUE", "i.set")));
    std::vector<Event> events;
    CHECK(database.getEvents(0, 10, 10, 0, events) && events.size() == 3 && events[0].field == "u.set" && events[0].value == 5 &&
          isnan(events[2].value));

    // only of some types: the count is of them
    event.type = "BOOKMARK";
    event.field = "";
    event.time = 1;
    CHECK(database.addEvent(event));
    events.clear();
    CHECK(database.getEvents(0, 10, 1, 0, events, { "OUTPUT_ON", "BOOKMARK" }) && events.size() == 1 && events[0].type == "BOOKMARK");
    events.clear();
    CHECK(database.getEvents(0, 10, 10, 0, events, { "OUTPUT_ON" }) && events.empty());
    database.close();
    std::error_code ec;
    fs::remove(file.path + "-wal", ec);
}

namespace {

Block makeReadings(double time, double period, int count, float (*function)(double time), bool gap = false) {
    Block block;
    block.time = time;
    block.period = period;
    block.gap = gap;
    for (int i = 0; i < count; i++) {
        block.values.push_back(function(time + (i + 0.5) * period));
    }
    return block;
}

size_t countValues(const std::vector<Block> &blocks) {
    size_t count = 0;
    for (const auto &block : blocks) {
        count += block.values.size();
    }
    return count;
}

} // namespace

TEST(history_product_of_each_two_readings) {
    // 50 Hz in phase: the average of the product is a half, of each field 0
    auto sine = [](double time) { return (float)sin(2 * 3.14159265358979 * 50 * time); };
    Multiplier multiplier;
    std::vector<Block> products;
    // the blocks of the two end at other times, with a rounding error between them
    for (int i = 0; i < 10; i++) {
        multiplier.add(0, makeReadings(i * 0.1, 0.001, 100, sine, i == 0));
        multiplier.add(1, makeReadings(i * 0.1 - 0.03 + 1e-7, 0.001, 100, sine, i == 0));
        multiplier.take(i * 0.1 + 0.1, products);
    }
    CHECK_EQ(countValues(products), 970);
    double sum = 0;
    double time = 0;
    for (size_t i = 0; i < products.size(); i++) {
        CHECK(fabs(products[i].time - time) < 1e-5 && products[i].gap == (i == 0));
        time = products[i].end();
        for (float value : products[i].values) {
            sum += value;
        }
    }
    CHECK(fabs(sum / 970 - 0.5) < 0.02);
}

TEST(history_product_of_two_periods_and_a_gap) {
    auto one = [](double) { return 1.0f; };
    auto second = [](double time) { return (float)floor(time * 100); };
    Multiplier multiplier;
    std::vector<Block> products;
    multiplier.add(0, makeReadings(0, 0.01, 10, second, true));
    multiplier.add(1, makeReadings(0, 0.001, 50, one, true));
    // 10 ms of the second field are missing
    multiplier.add(1, makeReadings(0.06, 0.001, 40, one, true));
    multiplier.take(0.1, products);
    CHECK_EQ(products.size(), 2);
    CHECK_EQ(countValues(products), 90);
    if (products.size() == 2) {
        CHECK(products[0].period == 0.001 && products[0].values[9] == 0 && products[0].values[10] == 1 && products[0].values[49] == 4);
        CHECK(products[1].gap && fabs(products[1].time - 0.06) < 1e-9 && products[1].values[0] == 6);
    }

    // the readings of one of them stop: the others don't wait for ever
    products.clear();
    multiplier.add(0, makeReadings(0.1, 0.01, 10, second));
    multiplier.take(0.3, products);
    multiplier.take(0.2 + Multiplier::MAX_LATE + 0.01, products);
    multiplier.add(1, makeReadings(0.1, 0.001, 100, one));
    multiplier.take(0.2 + Multiplier::MAX_LATE + 0.01, products);
    CHECK_EQ(countValues(products), 0);
}

// Two fields of one module: each value is the number of its reading, or its root. The clock of the module is off,
// so each pulse corrects the time of the readings by some of them. The blocks of the two don't start together.
TEST(history_product_of_readings_with_corrected_times) {
    for (double clockError : { 25e-6, -25e-6 }) {
        const double PERIOD = 1 / 128e3;
        const double realPeriod = PERIOD * (1 + clockError);
        const int64_t OFFSET = 1000;
        const int64_t PER_BLOCK = 12800;
        Multiplier multiplier;
        std::vector<Block> products;
        for (int i = 0; i < 100; i++) {
            for (int field = 0; field < 2; field++) {
                Block block;
                block.stream = 5 + field;
                block.period = PERIOD;
                int64_t begin = i == 0 ? 0 : i * PER_BLOCK + field * 700;
                int64_t end = (i + 1) * PER_BLOCK + field * 700;
                // the numbers of the second one are others
                block.reading = begin + field * OFFSET;
                block.gap = i == 0;
                // the last pulse before the block
                double second = floor(begin * realPeriod);
                block.time = 50 + second + (begin - second / realPeriod) * PERIOD;
                if (i > 0 && floor((i - 1) * PER_BLOCK * realPeriod) != floor(i * PER_BLOCK * realPeriod)) {
                    block.syncPoints.push_back({ (uint32_t)second, 50 + second, second / realPeriod + field * OFFSET });
                }
                for (int64_t reading = begin; reading < end; reading++) {
                    float value = (float)(reading % 1000 + 1);
                    block.values.push_back(field == 0 ? value : 1 / value);
                }
                multiplier.add(field, block);
            }
            multiplier.take(50 + (i + 1) * 0.1, products);
        }
        CHECK_EQ(countValues(products), 100 * PER_BLOCK);
        int64_t reading = 0;
        size_t numWrong = 0;
        for (size_t i = 0; i < products.size(); i++) {
            CHECK(products[i].reading == reading && products[i].stream == 5 && products[i].gap == (i == 0));
            reading += (int64_t)products[i].values.size();
            for (float value : products[i].values) {
                numWrong += fabsf(value - 1) > 1e-6f ? 1 : 0;
            }
        }
        CHECK_EQ(numWrong, 0);
    }
}

// The time of the first field is wrong until the first pulse. A lost reading is a missing product.
TEST(history_product_after_the_first_pulse) {
    Multiplier multiplier;
    std::vector<Block> products;
    auto add = [&](int field, double time, int64_t reading, int count, bool gap, std::vector<SyncPoint> syncPoints) {
        Block block;
        block.time = time;
        block.period = 0.001;
        block.gap = gap;
        block.stream = 1 + field;
        block.reading = reading;
        block.syncPoints = syncPoints;
        for (int i = 0; i < count; i++) {
            block.values.push_back(field == 0 ? 1.0f : (float)(reading + i));
        }
        multiplier.add(field, block);
    };
    add(0, 10.02, 0, 100, true, {});
    add(1, 10, 0, 100, true, {});
    multiplier.take(10.1, products);
    products.clear();
    add(0, 10.1, 100, 100, false, { { 3, 10.05, 50.2 } });
    add(1, 10.1, 100, 40, false, { { 3, 10.05, 50.2 } });
    add(1, 10.15, 150, 50, true, {});
    multiplier.take(10.2, products);
    CHECK_EQ(countValues(products), 90);
    for (const auto &product : products) {
        for (size_t i = 0; i < product.values.size(); i++) {
            CHECK_EQ(product.values[i], (float)(product.reading + (int64_t)i));
        }
    }
    CHECK(products.back().gap && products.back().reading == 150);
}

////////////////////////////////////////////////////////////////////////////////

TEST(history_points_as_segments) {
    CHECK(getSegments({}).empty());

    std::vector<DataPoint> data;
    auto add = [&](double time, double length, bool isSample) {
        data.push_back({ time, length, { 1, 1, 1, (float)length }, isSample });
    };
    // seconds, samples (their times have microseconds), a gap, a faster period, seconds
    add(1e9, 1, false);
    add(1e9 + 1, 1, false);
    for (int i = 0; i < 1000; i++) {
        add(1e9 + 2 + round(i / 128e3 * 1e6) / 1e6, 1 / 128e3, true);
    }
    add(1e9 + 3, 0.01, true);
    add(1e9 + 3.01, 0.01, true);
    add(1e9 + 3.02, 0.001, true);
    add(1e9 + 4, 1, false);
    add(1e9 + 6, 1, false);

    std::vector<Segment> segments = getSegments(data);
    const uint32_t counts[] = { 2, 1000, 2, 1, 1, 1 };
    CHECK_EQ(segments.size(), 6u);
    uint32_t first = 0;
    for (size_t i = 0; i < segments.size(); i++) {
        CHECK_EQ(segments[i].first, first);
        CHECK_EQ(segments[i].count, counts[i]);
        CHECK_EQ(segments[i].time, data[first].time);
        CHECK_EQ(segments[i].period, data[first].length);
        CHECK_EQ(segments[i].samples, data[first].isSample);
        first += counts[i];
    }

    // points that drift away from their places
    data.clear();
    for (int i = 0; i < 1000; i++) {
        add(1e9 + i * 1.001, 1, false);
    }
    segments = getSegments(data);
    CHECK(segments.size() > 1);
    for (const auto &segment : segments) {
        for (uint32_t i = 0; i < segment.count; i++) {
            CHECK(fabs(data[segment.first + i].time - (segment.time + i * segment.period)) <= 0.2501);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

TEST(history_points_as_rows) {
    std::vector<DataPoint> data;
    auto add = [&](double time, double length, float value) {
        data.push_back({ time, length, { value, value, value, (float)length }, length < 1 });
    };

    // no points
    std::vector<Record> rows = getRows(data, 1e9, 1, 3, false);
    CHECK_EQ(rows.size(), 3u);
    CHECK(rows[0].validTime == 0 && isnan(rows[2].avg));

    // points as long as the rows, never at their times: each row has one, none is left out
    const double period = 1 / 128e3;
    for (int i = -2; i < 20002; i++) {
        double jitter = (i % 7 - 3) * 0.1 * period;
        add(1e9 + 0.37 * period + i * period + jitter, period, (float)i);
    }
    rows = getRows(data, 1e9, period, 20000, false);
    for (int i = 0; i < 20000; i++) {
        CHECK(rows[i].validTime > 0 && fabsf(rows[i].avg - i) <= 1);
    }

    // shorter points: each one is in one row
    data.clear();
    for (int i = 0; i < 1000; i++) {
        add(1e9 + i * 0.001, 0.001, (float)(i % 10));
    }
    rows = getRows(data, 1e9, 0.01, 101, false);
    for (int i = 0; i < 100; i++) {
        CHECK(fabs(rows[i].avg - 4.5) < 1e-3);
        CHECK(fabs(rows[i].validTime - 0.01) < 1e-5);
        CHECK(rows[i].min == 0 && rows[i].max == 9);
    }
    CHECK(rows[100].validTime == 0);

    // longer points: the rows with their middle in them, also of one from before the start,
    // and a gap
    data.clear();
    add(1e9 - 0.7, 1, 1);
    add(1e9 + 0.3, 1, 2);
    add(1e9 + 3.3, 1, 3);
    rows = getRows(data, 1e9, 0.5, 8, false);
    const float expected[] = { 1, 2, 2, 0, 0, 0, 0, 3 };
    for (int i = 0; i < 8; i++) {
        CHECK_EQ(rows[i].validTime > 0 ? rows[i].avg : 0, expected[i]);
    }

    // a bit that changed in the row
    data.clear();
    data.push_back({ 1e9, 0.1, { 1, 1, NAN, 0.1f }, true });
    data.push_back({ 1e9 + 0.1, 0.1, { 1, 3, NAN, 0.1f }, true });
    rows = getRows(data, 1e9, 1, 1, true);
    CHECK(rows[0].min == 1 && rows[0].max == 3);
}
