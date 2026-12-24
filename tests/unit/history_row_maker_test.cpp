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
 * Unit tests of the rows of a DLOG file that is written while it is recorded
 * (src/bb3/history/row_maker.h).
 */

#include <math.h>
#include <stdint.h>

#include <algorithm>
#include <string>
#include <vector>

#include <bb3/history/row_maker.h>

#include "test.h"

using namespace eez::history;

namespace {

bool isNear(double a, double b, double tolerance) {
    return fabs(a - b) <= tolerance;
}

// A field of a module with its own clock.
struct Source {
    double period;
    // how much longer its readings are
    double clockError = 0;
    bool bits = false;
    // of a reading, by its number and the time of its middle
    float (*getValue)(int64_t number, double time) = [](int64_t, double time) { return (float)(time - 100); };

    // the stream
    uint32_t stream = 1;
    int64_t number = 0;
    double next = 0;
    // since the last block
    std::vector<SyncPoint> syncPoints;
    // the next ones are lost on the way, the time of them goes on
    int64_t numLost = 0;
    // its module doesn't answer
    bool isSilent = false;
};

// Runs the sources as the history thread gets their readings: ten times a second, with a sync pulse
// every second.
struct Run {
    std::vector<Source> sources;
    RowMaker maker;
    std::vector<std::vector<float>> rows;
    double start;
    double now;
    double pulse;
    uint32_t pulseSeq = 0;
    // the time of the last pulse is measured this much late
    double pulseError = 0;

    static RowMaker::Parameters getParameters(const std::vector<Source> &sources, double start, double period, double duration) {
        RowMaker::Parameters parameters;
        parameters.period = period;
        parameters.start = start;
        parameters.end = start + duration;
        for (const auto &source : sources) {
            parameters.bits.push_back(source.bits);
        }
        return parameters;
    }

    Run(const std::vector<Source> &sources, double period, double duration, double start = 100)
        : sources(sources), maker(getParameters(sources, start, period, duration)), start(start), now(start - 3), pulse(start - 2.77) {
        for (size_t i = 0; i < sources.size(); i++) {
            this->sources[i].next = now - 0.00037 * (double)i;
        }
        maker.onRow = [this](const float *values) { rows.emplace_back(values, values + this->sources.size()); };
        run(3);
    }

    void run(double seconds) {
        for (int i = 0; i < (int)lround(seconds * 10); i++) {
            now += 0.1;
            for (; pulse < now; pulse++) {
                pulseSeq++;
                // up to 0.1 ms
                pulseError = (pulseSeq * 37 % 100) * 1e-6;
                for (auto &source : sources) {
                    double realPeriod = source.period * (1 + source.clockError);
                    source.syncPoints.push_back({ pulseSeq, pulse + pulseError, source.number + (pulse - source.next) / realPeriod });
                }
            }
            for (size_t j = 0; j < sources.size(); j++) {
                addBlock((int)j);
            }
            maker.process(now);
        }
    }

    void addBlock(int field) {
        Source &source = sources[field];
        double realPeriod = source.period * (1 + source.clockError);
        Block block;
        auto startBlock = [&] {
            block.time = source.next + pulseError;
            block.period = source.period;
            block.stream = source.stream;
            block.reading = source.number;
        };
        startBlock();
        for (; source.next + realPeriod <= now; source.next += realPeriod, source.number++) {
            if (source.numLost > 0) {
                source.numLost--;
                continue;
            }
            if (block.values.empty()) {
                startBlock();
            }
            block.values.push_back(source.getValue(source.number, source.next + realPeriod / 2));
        }
        if (!block.values.empty() && !source.isSilent) {
            block.syncPoints.swap(source.syncPoints);
            maker.addReadings(field, block);
        }
    }

    // a new stream, with a break
    void restart(int field, double period) {
        Source &source = sources[field];
        source.stream++;
        source.period = period;
        source.number = 0;
        source.next += 0.0043;
        source.syncPoints.clear();
    }

    // The values of the field are the time of the middle of the rows.
    void checkTimes(int field, double period, double tolerance, size_t first = 0, size_t end = SIZE_MAX) {
        for (size_t i = first; i < std::min(end, rows.size()); i++) {
            double expected = (i + 0.5) * period;
            if (!isNear(rows[i][field], expected, tolerance)) {
                FAIL("field %d, row %d: %f instead of %f", field, (int)i, rows[i][field], expected);
                break;
            }
        }
    }

    size_t countMissing(int field) const {
        size_t count = 0;
        for (const auto &row : rows) {
            count += isnan(row[field]) ? 1 : 0;
        }
        return count;
    }
};

float getNumber(int64_t number, double) {
    return (float)number;
}

} // namespace

TEST(history_rows_are_the_readings_of_the_fastest_field) {
    // the clocks are 600 ppm apart
    Run r({ { 0.0002, 300e-6 }, { 0.0001, -300e-6, false, getNumber } }, 0.0001, 20);
    r.run(20.5);
    CHECK(r.maker.isFinished());
    CHECK_EQ(r.rows.size(), 200000);
    for (size_t i = 1; i < r.rows.size(); i++) {
        if (r.rows[i][1] != r.rows[i - 1][1] + 1) {
            FAIL("row %d is the reading %f after %f", (int)i, r.rows[i][1], r.rows[i - 1][1]);
            break;
        }
    }
    double period = 0.0001 * (1 - 300e-6);
    CHECK(isNear(r.maker.getPeriod() / period, 1, 5e-6));
    // the other one is slower: the reading at the middle of the row
    r.checkTimes(0, period, 0.0002);
}

TEST(history_rows_at_the_clock_of_bb3) {
    Run r({ { 0.002, 300e-6 }, { 0.002, -300e-6 } }, 0.02, 3600);
    r.run(3600.5);
    CHECK(r.maker.isFinished());
    CHECK_EQ(r.rows.size(), 180000);
    CHECK_EQ(r.maker.getPeriod() == 0.02, true);
    // an hour of two clocks 2.2 s apart (a float has 0.24 ms at 3600)
    r.checkTimes(0, 0.02, 0.0005);
    r.checkTimes(1, 0.02, 0.0005);
}

TEST(history_rows_of_some_readings_each) {
    Run r({ { 0.00025, 100e-6, false, getNumber }, { 0.0004 } }, 0.001, 5);
    r.run(5.5);
    CHECK_EQ(r.rows.size(), 5000);
    for (size_t i = 1; i < r.rows.size(); i++) {
        if (r.rows[i][0] != r.rows[i - 1][0] + 4) {
            FAIL("row %d", (int)i);
            break;
        }
    }
    r.checkTimes(1, 0.001 * (1 + 100e-6), 0.0002);
}

TEST(history_rows_without_the_lost_readings) {
    Run r({ { 0.001, 200e-6, false, getNumber }, { 0.0011 } }, 0.001, 10);
    r.run(3);
    r.sources[0].numLost = 150;
    r.run(3);
    r.sources[1].numLost = 100;
    r.run(4.5);
    CHECK_EQ(r.rows.size(), 10000);
    // each one is an empty row, the rows after them have the same readings as without it
    CHECK_EQ(r.countMissing(0), 150);
    CHECK_EQ(r.rows[9999][0] - r.rows[0][0], 9999);
    CHECK(r.countMissing(1) >= 109 && r.countMissing(1) <= 111);
    for (size_t i = 0; i < r.rows.size(); i++) {
        if (!isnan(r.rows[i][1]) && !isNear(r.rows[i][1], (i + 0.5) * 0.0010002, 0.0012)) {
            FAIL("row %d: %f", (int)i, r.rows[i][1]);
            break;
        }
    }
}

TEST(history_rows_go_on_when_the_period_of_a_field_changes) {
    Run r({ { 0.001, 200e-6 }, { 0.002, -200e-6 } }, 0.001, 9);
    r.run(3);
    // as the MIO168+: the same stream, other readings
    r.sources[1].period = 0.0005;
    r.run(3);
    r.sources[0].period = 0.0005;
    r.run(3.5);
    CHECK_EQ(r.rows.size(), 9000);
    CHECK_EQ(r.countMissing(0) + r.countMissing(1), 0);
    // half of a reading, and the start is not at a reading
    r.checkTimes(0, 0.0010002, 0.0006);
    r.checkTimes(1, 0.0010002, 0.0017);
}

TEST(history_rows_go_on_after_a_restarted_stream) {
    Run r({ { 0.001, 200e-6 }, { 0.001, -200e-6 } }, 0.001, 9);
    r.run(3);
    r.restart(1, 0.001);
    r.run(3);
    r.restart(0, 0.001);
    r.run(3.5);
    CHECK_EQ(r.rows.size(), 9000);
    CHECK(r.countMissing(0) >= 3 && r.countMissing(0) <= 6);
    CHECK(r.countMissing(1) >= 3 && r.countMissing(1) <= 6);
    for (int field = 0; field < 2; field++) {
        r.checkTimes(field, 0.0010002, 0.0012, 0, 2900);
        r.checkTimes(field, 0.0010002, 0.0012, 3100, 5900);
        // the first stream gives the rows: the number of the missing ones is of the time
        r.checkTimes(field, 0.0010002, 0.0018, 6100);
    }
}

TEST(history_rows_of_a_module_that_stops) {
    // the one that gives the rows and the other one, and with the clock of BB3+
    for (double period : { 0.001, 0.02 }) {
        for (int field = 0; field < 2; field++) {
            Run r({ { 0.001 }, { 0.002 } }, period, 10);
            r.run(4);
            r.sources[field].isSilent = true;
            r.run(4);
            // the other one is not held up for long
            size_t second = (size_t)lround(1 / period);
            CHECK(r.rows.size() >= 6 * second);
            r.run(4);
            CHECK(r.maker.isFinished());
            CHECK_EQ(r.rows.size(), 10 * second);
            CHECK(isNear((double)r.countMissing(field), 6.0 * second, 3));
            CHECK_EQ(r.countMissing(1 - field), 0);
            r.checkTimes(1 - field, period, 0.0012);
        }
    }
}

TEST(history_rows_until_it_is_stopped) {
    // a long row, its readings are not kept
    Run r({ { 0.001 }, { 0.001, 0, true, [](int64_t, double) { return 2.0f; } } }, 10, 100);
    r.run(14);
    CHECK_EQ(r.rows.size(), 1);
    r.maker.stop(114);
    r.run(0.5);
    CHECK(r.maker.isFinished());
    CHECK_EQ(r.rows.size(), 2);
    CHECK(isNear(r.rows[0][0], 5, 0.001) && isNear(r.rows[1][0], 12, 0.001) && r.rows[1][1] == 2);

    // BB3+ is shut down: only what is here already
    Run s({ { 0.001 } }, 0.001, 100);
    s.run(2);
    s.maker.stop(s.now + 0.05);
    s.maker.process(INFINITY);
    CHECK(s.maker.isFinished() && isNear((double)s.rows.size(), 2000, 1));
    CHECK_EQ(s.countMissing(0), 0);

    // without a single reading
    RowMaker empty(Run::getParameters({ { 0.001 } }, 100, 0.02, 10));
    empty.onRow = [](const float *) { FAIL("a row"); };
    empty.stop(103);
    empty.process(INFINITY);
    CHECK(empty.isFinished() && empty.getNumRows() == 0);
}

TEST(history_rows_have_every_pulse_of_a_bit) {
    // the first bit is 1 for one reading of 50
    Source bits = { 0.001, 0, true, [](int64_t number, double) { return number % 50 == 7 ? 5.0f : 4.0f; } };
    Run r({ { 0.001 }, bits }, 0.02, 10);
    r.run(10.5);
    CHECK_EQ(r.rows.size(), 500);
    int count = 0;
    for (const auto &row : r.rows) {
        CHECK(row[1] == 4 || row[1] == 5);
        count += row[1] == 5 ? 1 : 0;
    }
    CHECK_EQ(count, 200);

    // alone they give the rows
    Run s({ bits }, 0.001, 1);
    s.run(1.5);
    CHECK_EQ(s.rows.size(), 1000);
    CHECK_EQ(s.countMissing(0), 0);
}

// The values are the numbers of the readings, 1 ms each. The first pulse, at 99.95, corrects the time of the
// second field by 0.4 s, and the readings that overlap were removed.
TEST(history_rows_of_a_field_corrected_by_the_first_pulse) {
    RowMaker::Parameters parameters;
    parameters.period = 0.001;
    parameters.start = 100;
    parameters.end = 101;
    parameters.bits = { false, false };
    RowMaker maker(parameters);
    std::vector<std::vector<float>> rows;
    maker.onRow = [&](const float *values) { rows.push_back({ values[0], values[1] }); };

    auto add = [&](int field, double time, int64_t reading, int count, std::vector<SyncPoint> syncPoints) {
        Block block;
        block.time = time;
        block.period = 0.001;
        block.stream = 1 + field;
        block.reading = reading;
        block.syncPoints = syncPoints;
        for (int i = 0; i < count; i++) {
            block.values.push_back((float)(reading + i));
        }
        maker.addReadings(field, block);
    };
    add(0, 99, 0, 2100, { { 7, 99.95, 950 } });
    add(1, 99.4, 0, 500, {});
    add(1, 99.9, 900, 1200, { { 7, 99.95, 950 } });
    maker.process(101.1);
    maker.process(103);

    CHECK(maker.isFinished());
    CHECK_EQ(rows.size(), 1000);
    for (size_t i = 0; i < rows.size(); i++) {
        CHECK(rows[i][0] == 1000 + i && rows[i][1] == 1000 + i);
    }
}

// The samples of a file, as they are exported: long chunks with their real period, the clocks of the modules are
// 200 ppm apart.
TEST(history_rows_of_the_chunks_of_two_clocks) {
    RowMaker::Parameters parameters;
    parameters.period = 0.001;
    parameters.start = 100;
    parameters.end = 400;
    parameters.bits = { false, false };
    parameters.isBlockTimeExact = true;
    RowMaker maker(parameters);
    std::vector<std::vector<float>> rows;
    maker.onRow = [&](const float *values) { rows.push_back({ values[0], values[1] }); };

    const double realPeriods[] = { 0.0010001, 0.0009999 };
    const int counts[] = { 60000, 65000 };
    int64_t next[2] = {};
    while (true) {
        double times[2];
        for (int field = 0; field < 2; field++) {
            times[field] = 100 + next[field] * realPeriods[field];
        }
        int field = times[0] <= times[1] ? 0 : 1;
        if (times[field] >= 401) {
            break;
        }
        Block block;
        block.time = times[field];
        block.period = 0.001;
        block.realPeriod = realPeriods[field];
        block.stream = 1;
        block.reading = next[field];
        for (int i = 0; i < counts[field]; i++) {
            block.values.push_back((float)(block.time + (i + 0.5) * realPeriods[field] - 100));
        }
        next[field] += counts[field];
        maker.addReadings(field, block);
        maker.process(block.time);
    }
    maker.process(INFINITY);

    CHECK_EQ(rows.size(), 300000);
    double maxDifference = 0;
    for (const auto &row : rows) {
        maxDifference = std::max(maxDifference, isnan(row[0] - row[1]) ? INFINITY : (double)fabsf(row[0] - row[1]));
    }
    // a half of a sample
    CHECK(maxDifference < 0.0006);
}

// The chunks of two fields of one module end at other samples, their times are not exact.
TEST(history_rows_of_the_chunks_of_one_module) {
    const double PERIOD = 1 / 128e3;
    const double realPeriod = PERIOD * (1 + 23e-6);
    RowMaker::Parameters parameters;
    parameters.period = PERIOD;
    parameters.start = 100;
    parameters.end = 120;
    parameters.bits = { false, false };
    parameters.isBlockTimeExact = true;
    parameters.modules = { 7, 7 };
    RowMaker maker(parameters);
    size_t numRows = 0;
    size_t numWrong = 0;
    maker.onRow = [&](const float *values) {
        numWrong += values[0] == (float)numRows && values[1] == (float)numRows ? 0 : 1;
        numRows++;
    };

    const int counts[] = { 64000, 65500 };
    int64_t next[2] = {};
    for (int i = 0; next[0] < 2600000 || next[1] < 2600000; i++) {
        int field = next[0] <= next[1] ? 0 : 1;
        Block block;
        block.time = 100 + next[field] * realPeriod + (next[field] > 0 ? (i % 7 - 3) * 10e-6 : 0);
        block.period = PERIOD;
        block.realPeriod = realPeriod * (1 + (i % 5 - 2) * 10e-6);
        block.stream = 1;
        block.reading = next[field];
        for (int j = 0; j < counts[field]; j++) {
            block.values.push_back((float)(next[field] + j));
        }
        next[field] += counts[field];
        maker.addReadings(field, block);
        maker.process(block.time);
    }
    maker.process(INFINITY);
    CHECK(isNear((double)numRows, 20 / PERIOD, 100));
    CHECK_EQ(numWrong, 0);
}
