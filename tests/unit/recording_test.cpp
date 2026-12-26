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

// A recording for the history page: the values in its rows (dlog_rows.h), its points and
// statistics (recording_data.h), and the queue of the jobs of its thread (job_queue.h).

#include <eez/conf-internal.h>

#include <math.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include <bb3/dlog/dlog_file.h>
#include <bb3/dlog/dlog_rows.h>
#include <bb3/dlog/recording_data.h>
#include <bb3/job_thread.h>

#include "test.h"

using namespace eez;
using namespace eez::dlog_file;

static Parameters *makeParameters(std::initializer_list<DataType> types, bool hasValidityBit) {
    static Parameters parameters;
    parameters = Parameters();
    parameters.dataContainsSampleValidityBit = hasValidityBit;
    for (DataType type : types) {
        YAxis &yAxis = parameters.yAxes[parameters.numYAxes++];
        yAxis.dataType = type;
        yAxis.transformOffset = 0;
        yAxis.transformScale = 1;
    }
    return &parameters;
}

// The rows as the recording writes them.
TEST(recording_row_layout) {
    Parameters &parameters = *makeParameters({
        DATA_TYPE_FLOAT, DATA_TYPE_BIT, DATA_TYPE_BIT, DATA_TYPE_INT16_BE, DATA_TYPE_INT24_BE, DATA_TYPE_BIT, DATA_TYPE_DOUBLE
    }, true);
    parameters.yAxes[3].transformOffset = 1;
    parameters.yAxes[3].transformScale = 0.5;
    parameters.yAxes[4].transformScale = 2;

    uint8_t buffer[64];
    Writer writer;
    writer.setBuffer(buffer, sizeof(buffer));
    writer.reset();
    writer.writeBit(1);
    writer.flushBits();
    writer.writeFloat(12.5f);
    writer.writeBit(0);
    writer.writeBit(1);
    writer.flushBits();
    writer.writeUint8(0xFF);
    writer.writeUint8(0xFE); // -2
    writer.writeUint8(0xFF);
    writer.writeUint8(0xFF);
    writer.writeUint8(0xFD); // -3
    writer.writeBit(1);
    writer.flushBits();
    writer.writeDouble(-1.25);

    RowLayout layout;
    CHECK(layout.init(parameters));
    CHECK_EQ(layout.getNumColumns(), 7);
    CHECK_EQ(layout.getRowSize(), writer.getBufferIndex());
    static const float VALUES[] = { 12.5f, 0, 1, 0, -6, 1, -1.25f };
    for (int i = 0; i < 7; i++) {
        CHECK(layout.getValue(buffer, i) == VALUES[i]);
    }
    // a row without values
    buffer[0] = 0;
    for (int i = 0; i < 7; i++) {
        CHECK(isnan(layout.getValue(buffer, i)));
    }
}

TEST(recording_row_layout_bits) {
    // nine bits, the validity bit is in front of them: two bytes
    Parameters &parameters = *makeParameters({
        DATA_TYPE_BIT, DATA_TYPE_BIT, DATA_TYPE_BIT, DATA_TYPE_BIT, DATA_TYPE_BIT, DATA_TYPE_BIT, DATA_TYPE_BIT, DATA_TYPE_BIT, DATA_TYPE_BIT
    }, true);
    RowLayout layout;
    CHECK(layout.init(parameters));
    CHECK_EQ(layout.getRowSize(), 2);
    const uint8_t row[] = { 0x81, 0x40 };
    for (int i = 0; i < 9; i++) {
        CHECK_EQ(layout.getValue(row, i), i == 6 || i == 8 ? 1 : 0);
    }

    CHECK(!layout.init(*makeParameters({}, false)));
}

// What a row is: in the header if it is known.
TEST(recording_row_type) {
    Parameters &parameters = *makeParameters({ DATA_TYPE_FLOAT }, false);
    static const RowType ROW_TYPES[] = { ROW_TYPE_UNKNOWN, ROW_TYPE_POINT, ROW_TYPE_INTERVAL };
    uint32_t sizes[3];
    for (RowType rowType : ROW_TYPES) {
        parameters.xAxis.rowType = rowType;
        uint8_t buffer[512];
        Writer writer;
        writer.setBuffer(buffer, sizeof(buffer));
        writer.reset();
        writer.writeFileHeaderAndMetaFields(parameters);
        sizes[rowType] = writer.getDataOffset();

        auto read = std::make_unique<Parameters>();
        read->xAxis.rowType = ROW_TYPE_POINT;
        Reader reader(buffer);
        CHECK(reader.readHeader() && reader.readMetaFields(*read));
        CHECK_EQ(read->xAxis.rowType, rowType);
        CHECK_EQ(read->numYAxes, 1);
    }
    // the header of a file without it can be written again as it is
    CHECK_EQ(sizes[ROW_TYPE_POINT], sizes[ROW_TYPE_UNKNOWN] + 4);
    CHECK_EQ(sizes[ROW_TYPE_INTERVAL], sizes[ROW_TYPE_POINT]);
}

// Of a file without it: intervals if the axis is the time.
TEST(recording_default_row_type) {
    struct Case {
        RowType inFile;
        Unit unit;
        ScaleType scaleType;
        RowType expected;
    };
    static const Case CASES[] = {
        { ROW_TYPE_UNKNOWN, UNIT_SECOND, SCALE_LINEAR, ROW_TYPE_INTERVAL },
        { ROW_TYPE_UNKNOWN, UNIT_SECOND, SCALE_LOGARITHMIC, ROW_TYPE_POINT },
        { ROW_TYPE_UNKNOWN, UNIT_HERTZ, SCALE_LINEAR, ROW_TYPE_POINT },
        { ROW_TYPE_POINT, UNIT_SECOND, SCALE_LINEAR, ROW_TYPE_POINT },
        { ROW_TYPE_INTERVAL, UNIT_HERTZ, SCALE_LINEAR, ROW_TYPE_INTERVAL },
        // of a newer version
        { (RowType)7, UNIT_SECOND, SCALE_LINEAR, ROW_TYPE_INTERVAL }
    };
    for (const auto &test : CASES) {
        XAxis xAxis = {};
        xAxis.unit = test.unit;
        xAxis.scaleType = test.scaleType;
        xAxis.rowType = test.inFile;
        CHECK_EQ(getRowType(xAxis), test.expected);
        CHECK_EQ(RowAxis(xAxis).arePoints, test.expected == ROW_TYPE_POINT);
    }
}

// The same positions as in tests/bb3plus/dlog-edits.test.mjs of EEZ Studio.
TEST(recording_row_axis) {
    XAxis xAxis = {};
    xAxis.unit = UNIT_SECOND;
    xAxis.step = 0.02f;
    xAxis.range.min = -2;
    const uint64_t NUM_ROWS = 100;

    auto at = [&](const RowAxis &axis, double row) { return axis.getRowAt(axis.first + row * axis.step, NUM_ROWS); };
    auto count = [](const RowAxis &axis, double from, double to) {
        RowAxis::Range rows = axis.getMeasuredRows(axis.first + from * axis.step, axis.first + to * axis.step);
        return std::make_pair(rows.first, rows.end);
    };
    typedef std::pair<uint32_t, uint32_t> Rows;

    // the row a position is in, also at its start
    RowAxis intervals(xAxis);
    CHECK(!intervals.arePoints);
    CHECK(fabs(intervals.getEnd(NUM_ROWS) - (-2 + 100 * (double)0.02f)) < 1e-12);
    CHECK_EQ(at(intervals, -3), 0);
    CHECK_EQ(at(intervals, 49), 49);
    CHECK_EQ(at(intervals, 49.6), 49);
    CHECK_EQ(at(intervals, 49.99), 49);
    CHECK_EQ(at(intervals, 50), 50);
    CHECK_EQ(at(intervals, 100), 99);
    CHECK_EQ(at(intervals, 1000), 99);
    auto isAt = [&](const RowAxis &axis, double row) { return axis.isAtRow(axis.first + row * axis.step, NUM_ROWS); };
    CHECK(isAt(intervals, 0) && isAt(intervals, 100));
    CHECK(!isAt(intervals, -0.1) && !isAt(intervals, 100.1));
    CHECK(!intervals.isAtRow(intervals.first, 0));
    // the ones with the middle in the range
    CHECK(count(intervals, 0, 100) == Rows(0, 100));
    CHECK(count(intervals, 10.3, 20.3) == Rows(10, 20));
    CHECK(count(intervals, 10.6, 20.6) == Rows(11, 21));
    CHECK(count(intervals, 10.5, 20.5) == Rows(10, 21));
    CHECK(count(intervals, 10.6, 11.4) == Rows(11, 11));

    // the nearest point
    xAxis.rowType = ROW_TYPE_POINT;
    RowAxis points(xAxis);
    CHECK(points.arePoints);
    CHECK(fabs(points.getEnd(NUM_ROWS) - (-2 + 99 * (double)0.02f)) < 1e-12);
    CHECK_EQ(points.getEnd(0), -2);
    CHECK_EQ(at(points, 49.4), 49);
    CHECK_EQ(at(points, 49.5), 50);
    CHECK_EQ(at(points, 50), 50);
    CHECK_EQ(at(points, 99), 99);
    CHECK(isAt(points, -0.5) && isAt(points, 99.5));
    CHECK(!isAt(points, -0.6) && !isAt(points, 99.6));
    CHECK(count(points, 0, 99) == Rows(0, 100));
    CHECK(count(points, 10.3, 20.3) == Rows(11, 21));
    CHECK(count(points, 10, 20) == Rows(10, 21));

    // a position made from a row is that row
    for (const RowAxis &axis : { intervals, points }) {
        for (uint32_t row = 0; row < NUM_ROWS; row++) {
            CHECK_EQ(axis.getRowAt(axis.getPosition(row), NUM_ROWS), row);
            CHECK_EQ(axis.getFirstRow(axis.getPosition(row)), row);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

// a float (a saw, without a value in some of the rows) and a bit
static float getRowValue(uint32_t row) {
    return row % 1000 < 10 ? NAN : (float)(row % 777) - 300;
}

static int g_numReads;
static uint32_t g_maxReadRow;

class TestReader : public RowReader {
public:
    bool read(uint32_t first, uint32_t count, uint8_t *rows) override {
        g_numReads++;
        g_maxReadRow = std::max(g_maxReadRow, first + count);
        if (first + count > m_numReadableRows) {
            return false;
        }
        for (uint32_t row = first; row < first + count; row++, rows += 5) {
            float value = getRowValue(row);
            memcpy(rows, &value, 4);
            rows[4] = row % 5000 == 0 ? 0x80 : 0;
        }
        return true;
    }
    uint32_t m_numReadableRows = UINT32_MAX;
};

static RowLayout makeLayout() {
    RowLayout layout;
    CHECK(layout.init(*makeParameters({ DATA_TYPE_FLOAT, DATA_TYPE_BIT }, false)));
    CHECK_EQ(layout.getRowSize(), 5);
    return layout;
}

static ColumnSum getExpectedSum(uint32_t first, uint32_t end) {
    ColumnSum sum;
    for (uint32_t row = first; row < end; row++) {
        float value = getRowValue(row);
        if (!isnan(value)) {
            sum.min = std::min(sum.min, value);
            sum.max = std::max(sum.max, value);
            sum.sum += value;
            sum.count++;
        }
    }
    return sum;
}

static bool isSame(const ColumnSum &a, const ColumnSum &b) {
    return a.min == b.min && a.max == b.max && a.count == b.count && fabs(a.sum - b.sum) <= 1e-3 * std::max(a.count, 1u);
}

static void checkPoints(RecordingData &data, uint32_t first, uint32_t end, uint32_t pointRows) {
    std::vector<RecordingData::Point> points;
    CHECK(data.getPoints(0, first, end, pointRows, points));
    size_t i = 0;
    for (uint32_t row = first - first % pointRows; row < std::min(end, data.getNumRows()); row += pointRows) {
        uint32_t numRows = std::min(pointRows, data.getNumRows() - row);
        ColumnSum sum = getExpectedSum(row, row + numRows);
        if (sum.count == 0) {
            continue;
        }
        if (i >= points.size() || points[i].row != row || points[i].numRows != numRows || !isSame(points[i].sum, sum)) {
            FAIL("the point at the row %u, %u rows in a point", row, pointRows);
            return;
        }
        i++;
    }
    CHECK_EQ(i, points.size());
}

TEST(recording_data_points) {
    RecordingData data(makeLayout(), std::make_unique<TestReader>());
    data.setNumRows(200050);
    while (!data.update(0)) {
    }
    CHECK_EQ(data.getNumReadyRows(), 200050);
    checkPoints(data, 0, 200050, 640);
    checkPoints(data, 199000, 250000, 1);
    checkPoints(data, 1234, 9000, 7);
    checkPoints(data, 70001, 190000, RecordingData::getPointRows(1000.5, data.getBlockRows()));

    static const std::pair<uint32_t, uint32_t> RANGES[] = { { 0, 200050 }, { 3, 60 }, { 63, 65 }, { 5, 128 }, { 100000, 200049 }, { 7, 7 } };
    for (const auto &range : RANGES) {
        ColumnSum sum;
        CHECK(data.getSum(0, range.first, range.second, sum));
        CHECK(isSame(sum, getExpectedSum(range.first, range.second)));
    }
    ColumnSum bits;
    CHECK(data.getSum(1, 4000, 6000, bits));
    CHECK_EQ(bits.min, 0);
    CHECK_EQ(bits.max, 1);
    CHECK_EQ(bits.sum, 1);
}

TEST(recording_data_grows) {
    // room for 100 blocks: they are joined when there are more
    RecordingData data(makeLayout(), std::make_unique<TestReader>(), 100 * 2 * 16);
    uint32_t numRows = 0;
    g_maxReadRow = 0;
    while (numRows < 100000) {
        numRows += 777;
        data.setNumRows(numRows);
        while (!data.update(0)) {
        }
        CHECK(data.getNumReadyRows() == numRows);
    }
    CHECK(data.getBlockRows() > RecordingData::MIN_BLOCK_ROWS);
    CHECK(numRows / data.getBlockRows() <= 100);
    CHECK(g_maxReadRow <= numRows);
    checkPoints(data, 0, numRows, 2 * data.getBlockRows());
    checkPoints(data, 0, numRows, 100);

    // a long one from the start: no joining, the points come as the blocks are made
    RecordingData file(makeLayout(), std::make_unique<TestReader>(), 100 * 2 * 16);
    file.setNumRows(numRows);
    uint32_t blockRows = file.getBlockRows();
    CHECK_EQ(blockRows, data.getBlockRows());
    CHECK(!file.update(0));
    CHECK_EQ(file.getNumReadyRows(), blockRows);
    ColumnSum sum;
    CHECK(file.getSum(0, 0, numRows, sum));
    CHECK(isSame(sum, getExpectedSum(0, blockRows)));
    while (!file.update(0)) {
    }
    CHECK_EQ(file.getBlockRows(), blockRows);
}

TEST(recording_data_reads_once) {
    RecordingData data(makeLayout(), std::make_unique<TestReader>());
    data.setNumRows(1000000);
    while (!data.update(0)) {
    }
    // zoomed out: from the blocks
    g_numReads = 0;
    std::vector<RecordingData::Point> points;
    uint32_t pointRows = RecordingData::getPointRows(1250, data.getBlockRows());
    CHECK_EQ(pointRows % data.getBlockRows(), 0);
    CHECK(data.getPoints(0, 0, 1000000 / data.getBlockRows() * data.getBlockRows(), pointRows, points));
    CHECK(points.size() > 750 && points.size() <= 800);
    CHECK(g_numReads <= 1);
}

TEST(recording_longest_run) {
    // 0.5 M rows, the rows 0 - 9 of each 1000 without a value
    RecordingData data(makeLayout(), std::make_unique<TestReader>());
    data.setNumRows(500000);
    while (!data.update(0)) {
    }
    auto check = [&](uint32_t first, uint32_t end, uint32_t maxCount, uint32_t expectedFirst, size_t expectedCount) {
        uint32_t runFirst;
        std::vector<float> values;
        uint64_t numValues;
        CHECK(data.getLongestRun(0, first, end, maxCount, runFirst, values, numValues));
        CHECK_EQ(values.size(), expectedCount);
        CHECK_EQ(numValues, getExpectedSum(first, std::min(end, 500000u)).count);
        if (expectedCount > 0) {
            CHECK_EQ(runFirst, expectedFirst);
        }
        for (size_t i = 0; i < values.size(); i++) {
            if (values[i] != getRowValue(runFirst + (uint32_t)i)) {
                FAIL("the value %d", (int)i);
                break;
            }
        }
    };
    check(0, 500000, 1000000, 10, 990);
    check(0, 500000, 100, 900, 100);
    check(2500, 3700, 1000000, 3010, 690);
    check(499500, 600000, 1000000, 499500, 500);
    check(3000, 3010, 1000000, 0, 0);
    check(700, 700, 1000000, 0, 0);
    check(3005, 3012, 1000000, 3010, 2);

    // only the blocks that have some rows without a value are read: 2 of each 1000 rows
    auto reader = std::make_unique<TestReader>();
    reader->m_numReadableRows = 1000;
    uint32_t runFirst;
    std::vector<float> values;
    uint64_t numValues;
    data.setReader(std::move(reader));
    CHECK(!data.getLongestRun(0, 2000, 4000, 1000, runFirst, values, numValues));

    // a bit always has a value, so nothing is read but the result
    data.setReader(std::make_unique<TestReader>());
    g_numReads = 0;
    CHECK(data.getLongestRun(1, 0, 500000, 1000, runFirst, values, numValues));
    CHECK(runFirst == 499000 && values.size() == 1000 && numValues == 500000);
    CHECK(g_numReads <= 2);

    // the rows are read when their blocks are not made
    RecordingData notReady(makeLayout(), std::make_unique<TestReader>());
    notReady.setNumRows(5000);
    CHECK_EQ(notReady.getNumReadyRows(), 0u);
    CHECK(notReady.getLongestRun(0, 2500, UINT32_MAX, 1000000, runFirst, values, numValues));
    CHECK(runFirst == 3010 && values.size() == 990 && numValues == 500 + 2 * 990);
}

TEST(recording_all_samples) {
    RowAxis axis;
    axis.first = -100;
    axis.step = 0.5;
    // more than are read at once: 1 MB of 5 bytes each
    auto check = [&](uint32_t first, uint32_t end, std::optional<RowSampleReader::Range> range) {
        RowSampleReader reader(makeLayout(), std::make_unique<TestReader>(), 0, first, end, axis, range);
        CHECK_EQ(reader.getCount(), end - first);
        CHECK(reader.getPeriod() == 0.5);
        float min;
        float max;
        ColumnSum sum = getExpectedSum(first, end);
        CHECK(reader.getRange(min, max) == (sum.count > 0));
        CHECK(sum.count == 0 || (min == sum.min && max == sum.max));
        uint32_t row = first;
        CHECK(reader.read([&](const eez::analysis::SampleBlock &block) {
            CHECK(block.time == -100 + 0.5 * row && block.period == 0.5 && block.isAfterGap == (row == first));
            for (size_t i = 0; i < block.count; i++, row++) {
                float value = getRowValue(row);
                if (isnan(value) ? !isnan(block.values[i]) : block.values[i] != value) {
                    FAIL("the row %u", row);
                    return false;
                }
            }
            return true;
        }));
        CHECK_EQ(row, end);
    };
    check(0, 1000000, {});
    check(1234, 700000, RowSampleReader::Range{ -300, 476 });
    check(3000, 3010, {});
    check(3000, 3010, RowSampleReader::Range{ NAN, NAN });
    check(3009, 3011, {});
    check(500, 500, {});

    // the range is read only once
    g_numReads = 0;
    RowSampleReader reader(makeLayout(), std::make_unique<TestReader>(), 0, 0, 1000000, axis);
    float min;
    float max;
    CHECK(reader.getRange(min, max) && reader.getRange(min, max));
    CHECK_EQ(g_numReads, 5);
    // it stops when it is told to
    CHECK(reader.read([](const eez::analysis::SampleBlock &) { return false; }));
    CHECK_EQ(g_numReads, 6);

    auto rows = std::make_unique<TestReader>();
    rows->m_numReadableRows = 1000;
    RowSampleReader notReadable(makeLayout(), std::move(rows), 0, 0, 1000000, axis);
    CHECK(!notReadable.getRange(min, max));
    CHECK(!notReadable.read([](const eez::analysis::SampleBlock &) { return true; }));
}

TEST(recording_data_read_error) {
    auto reader = std::make_unique<TestReader>();
    reader->m_numReadableRows = 1000;
    RecordingData data(makeLayout(), std::move(reader));
    data.setNumRows(100000);
    CHECK(data.update(10));
    CHECK_EQ(data.getNumReadyRows(), 0);
    // the same rows from another place
    data.setReader(std::make_unique<TestReader>());
    data.setNumRows(100000);
    CHECK(data.update(10));
    checkPoints(data, 0, 100000, 640);
}

TEST(recording_point_rows) {
    CHECK_EQ(RecordingData::getPointRows(0.2, 64), 1);
    CHECK_EQ(RecordingData::getPointRows(1, 64), 1);
    CHECK_EQ(RecordingData::getPointRows(10.1, 64), 11);
    CHECK_EQ(RecordingData::getPointRows(64, 64), 64);
    CHECK_EQ(RecordingData::getPointRows(65, 64), 128);
}

TEST(job_queue) {
    JobQueue queue;
    std::string done;
    queue.add("a", [&]() { done += "1"; });
    queue.add("", [&]() { done += "2"; });
    queue.add("b", [&]() { done += "3"; });
    queue.add("", [&]() { done += "4"; });
    // instead of the first one, at the end
    queue.add("a", [&]() { done += "5"; });
    CHECK_EQ(queue.getSize(), 4);
    std::function<void()> job;
    while (queue.take(job)) {
        job();
    }
    CHECK(done == "2345");
    CHECK(queue.isEmpty());
}

TEST(job_thread) {
    // never destroyed
    JobThread &thread = *new JobThread;
    std::mutex mutex;
    std::condition_variable condition;
    bool canStart = false;
    std::string done;
    auto addText = [&](const char *text) {
        return [&, text] {
            std::unique_lock<std::mutex> lock(mutex);
            condition.wait(lock, [&] { return canStart; });
            done += text;
            condition.notify_all();
        };
    };
    thread.add("a", addText("1"));
    thread.add("b", addText("2"));
    thread.add("b", addText("3"));
    thread.add("", addText("4"));
    std::unique_lock<std::mutex> lock(mutex);
    canStart = true;
    condition.notify_all();
    CHECK(condition.wait_for(lock, std::chrono::seconds(10), [&] { return !done.empty() && done.back() == '4'; }));
    // (the first one has started or not when the next one comes, both have other keys)
    CHECK(done == "134");
}
