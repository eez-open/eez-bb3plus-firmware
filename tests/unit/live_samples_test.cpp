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
// The newest samples of a live signal (src/bb3/analysis/live_samples.h).

#include <math.h>

#include <vector>

#include <bb3/analysis/live_samples.h>
#include <bb3/analysis/matched_samples.h>

#include "test.h"

using namespace eez;
using namespace eez::analysis;

static const double PI = 3.14159265358979323846;
static const double PERIOD = 0.001;

// count samples from the number first of a sine with 50 samples in a period
static history::Block makeSine(size_t first, size_t count, bool gap = false) {
    history::Block block;
    block.time = 10 + (double)first * PERIOD;
    block.utcOffset = 1000;
    block.period = PERIOD;
    block.gap = gap;
    for (size_t i = 0; i < count; i++) {
        // it rises through its middle between the samples 50 n - 1 and 50 n
        block.values.push_back((float)(5 + 2 * sin(2 * PI * ((double)(first + i) + 0.5) / 50)));
    }
    return block;
}

static bool isNear(double a, double b) {
    return fabs(a - b) < 1e-9 * fmax(1, fabs(b));
}

TEST(live_samples_end_at_a_rise) {
    LiveSamples live;
    live.add(makeSine(0, 330, true));
    history::Samples samples;
    live.get(0.2, true, samples);
    CHECK_EQ(live.getCount(0.2), 200);
    CHECK_EQ(samples.values.size(), 200);
    CHECK_EQ(samples.numInRange, 200);
    CHECK(samples.period == PERIOD);
    // the samples 100 - 299: the newest rise is before the sample 300
    CHECK(isNear(samples.time, 1010 + 100 * PERIOD));
    CHECK(samples.values.back() < 5 && samples.values[0] > 5 && samples.values[0] < 5.2f);

    // the same picture later
    live.add(makeSine(330, 95));
    history::Samples later;
    live.get(0.2, true, later);
    CHECK(isNear(later.time, 1010 + 200 * PERIOD));
    CHECK_EQ(later.values.size(), 200);
    CHECK(fabs(later.values[0] - samples.values[0]) < 1e-5f);

    // not enough of them: the ones that are there
    live.get(10, true, samples);
    CHECK_EQ(samples.values.size(), 400);
    CHECK(isNear(samples.time, 1010));
}

TEST(live_samples_without_a_rise_near_the_end) {
    LiveSamples live;
    live.add(makeSine(0, 60, true));
    // the only rise is at 50, more than a quarter before the end
    history::Block constant = makeSine(60, 40);
    for (float &value : constant.values) {
        value = 7;
    }
    live.add(constant);
    history::Samples samples;
    live.get(0.1, true, samples);
    CHECK_EQ(samples.values.size(), 100);
    CHECK(samples.values.back() == 7);
    CHECK(isNear(samples.time, 1010));
}

TEST(live_samples_up_to_a_time) {
    LiveSamples live;
    live.add(makeSine(0, 330, true));
    CHECK(isNear(live.getEnd(), 1010 + 330 * PERIOD));
    history::Samples samples;
    // the newest rise before it is at the sample 250
    live.get(0.2, true, samples, 1010 + 280 * PERIOD);
    CHECK_EQ(samples.values.size(), 200);
    CHECK(isNear(samples.time, 1010 + 50 * PERIOD));
    live.get(0.2, false, samples, 1010 + 280 * PERIOD);
    CHECK(isNear(samples.time, 1010 + 80 * PERIOD));
    live.get(0.2, false, samples, 1000);
    CHECK(samples.values.empty());
}

TEST(matched_samples) {
    history::Samples current;
    current.time = 100;
    current.period = 0.001;
    current.values.resize(6);
    history::Samples voltage = current;
    voltage.values = { 0, 1, 2, 3, 4, 5 };

    // the same times, with the rounding error of another stream
    voltage.time = 100 + 1e-7;
    CHECK(matchSamples(voltage, current) == voltage.values);

    // it starts two samples later and is longer
    voltage.time = 100.002;
    std::vector<float> matched = matchSamples(voltage, current);
    CHECK(isnan(matched[0]) && isnan(matched[1]));
    CHECK(std::vector<float>(matched.begin() + 2, matched.end()) == std::vector<float>({ 0, 1, 2, 3 }));

    // a third of the period and twice the period
    voltage.time = 100;
    voltage.period = 0.001 / 3;
    matched = matchSamples(voltage, current);
    CHECK(matched[0] == 1 && matched[1] == 4 && isnan(matched[2]));
    voltage.period = 0.002;
    CHECK(matchSamples(voltage, current) == std::vector<float>({ 0, 0, 1, 1, 2, 2 }));

    voltage.values.clear();
    CHECK(isnan(matchSamples(voltage, current)[0]));
}

TEST(matched_samples_with_gaps) {
    struct Block {
        std::vector<float> values;
        double time;
        double period;
        bool isAfterGap;
    };
    class BlocksReader : public SampleReader {
    public:
        std::vector<Block> blocks;
        bool isReadable = true;

        uint64_t getCount() override {
            return 0;
        }
        double getPeriod() override {
            return NAN;
        }
        bool getRange(float &, float &) override {
            return false;
        }
        bool read(const OnBlock &onBlock) override {
            for (const Block &block : blocks) {
                onBlock({ block.values.data(), block.values.size(), block.time, block.period, block.isAfterGap });
            }
            return isReadable;
        }
    };
    static const float NONE = -1;
    history::Samples current;
    current.time = 100;
    current.period = 0.001;
    current.values.resize(12);
    auto match = [&](BlocksReader &reader) {
        std::vector<float> values;
        CHECK(matchSamples(reader, current, values) == reader.isReadable);
        for (float &value : values) {
            value = isnan(value) ? NONE : value;
        }
        return values;
    };

    // it starts before the current and ends after it; a gap, a missing sample and another period
    BlocksReader reader;
    reader.blocks = {
        { { 1, 2, 3 }, 99.999, 0.001, true },
        { { 4, NAN, 5 }, 100.004, 0.001, true },
        { { 6, 7, 8 }, 100.007, 0.002, true }
    };
    CHECK(match(reader) == std::vector<float>({ 2, 3, NONE, NONE, 4, NONE, 5, 6, 6, 7, 7, 8 }));

    // no gap where the corrected time of the next block is a little later or earlier, also if it is in the middle of a sample
    reader.blocks = {
        { { 1, 2, 3, 4 }, 100.0004, 0.001, true },
        { { 5, 6, 7, 8 }, 100.0046, 0.001, false },
        { { 9, 10, 11, 12 }, 100.0084, 0.001, false }
    };
    CHECK(match(reader) == std::vector<float>({ 1, 2, 3, 4, 5, 5, 6, 7, 9, 10, 11, 12 }));
    // with a gap there is none
    reader.blocks[1].isAfterGap = true;
    CHECK(match(reader)[4] == NONE);

    // all of it is before the current or after it
    reader.blocks = { { { 1, 2 }, 99, 0.001, true }, { { 3, 4 }, 101, 0.001, true } };
    CHECK(match(reader) == std::vector<float>(12, NONE));
    reader.blocks.clear();
    CHECK(match(reader) == std::vector<float>(12, NONE));

    reader.blocks = { { { 1, 2 }, 100, 0.001, true } };
    reader.isReadable = false;
    CHECK(match(reader) == std::vector<float>(12, NONE));
}

TEST(live_samples_start_again) {
    LiveSamples live;
    history::Samples samples;
    live.get(1, true, samples);
    CHECK(samples.values.empty());

    live.add(makeSine(0, 100, true));
    // after a gap
    live.add(makeSine(200, 10, true));
    live.get(0, true, samples);
    CHECK_EQ(samples.values.size(), 10);
    CHECK(isNear(samples.time, 1010 + 200 * PERIOD));

    // with another period
    history::Block fast = makeSine(0, 20);
    fast.period = PERIOD / 2;
    live.add(fast);
    live.get(0, true, samples);
    CHECK_EQ(samples.values.size(), 20);
    CHECK(samples.period == PERIOD / 2);

    // after a reading without a value
    fast.values[4] = NAN;
    live.add(fast);
    live.get(0, true, samples);
    CHECK_EQ(samples.values.size(), 15);
    CHECK(!live.isWithoutValue());
    fast.values.back() = NAN;
    live.add(fast);
    live.get(0, true, samples);
    CHECK(samples.values.empty());
    CHECK(live.isWithoutValue());
}

TEST(live_samples_keep_the_newest) {
    LiveSamples live;
    const size_t BLOCK = 10000;
    size_t count = 0;
    while (count < 4 * LiveSamples::MAX_SAMPLES) {
        live.add(makeSine(count, BLOCK, count == 0));
        count += BLOCK;
    }
    history::Samples samples;
    live.get(0, true, samples);
    CHECK_EQ(samples.values.size(), (size_t)LiveSamples::MAX_SAMPLES);
    // the end is at a rise, less than a period before the last one
    double end = samples.time + (double)samples.values.size() * PERIOD;
    double last = 1010 + (double)count * PERIOD;
    CHECK(end <= last + 1e-6 && end > last - 51 * PERIOD);
}

TEST(live_samples_have_the_period_of_the_clock) {
    const double REAL_PERIOD = PERIOD * (1 + 150e-6);
    const size_t BLOCK = 1000;
    LiveSamples live;
    size_t count = 0;
    // also after the oldest ones were left out
    while (count < 3 * LiveSamples::MAX_SAMPLES) {
        history::Block block = makeSine(count, BLOCK, count == 0);
        block.time = 10 + (double)count * REAL_PERIOD;
        live.add(block);
        count += BLOCK;
    }
    history::Samples samples;
    live.get(10, false, samples);
    CHECK_EQ(samples.values.size(), 10000);
    CHECK(fabs(samples.period / REAL_PERIOD - 1) < 1e-6);
    CHECK(fabs(samples.time - (1010 + (double)(count - 10000) * REAL_PERIOD)) < 1e-5);
    live.get(0.5, false, samples);
    CHECK(samples.period == PERIOD);
    CHECK(fabs(samples.time - (1010 + (double)(count - 500) * REAL_PERIOD)) < 1e-4);
}

TEST(live_samples_noise_is_not_a_rise) {
    // a short pulse up and one down, between them noise around the middle
    std::vector<float> values;
    for (int i = 0; i < 300; i++) {
        int phase = i % 100;
        values.push_back(phase == 20 ? 1.0f : phase == 70 ? -1.0f : i % 2 ? 0.01f : -0.01f);
    }
    // the sample before the last pulse up
    size_t rise = findLastRise(values.data(), values.size());
    CHECK(rise == 219 || rise == 220);

    CHECK_EQ(findLastRise(values.data(), 1), 0);
    CHECK_EQ(findLastRise(nullptr, 0), 0);
    std::vector<float> constant(100, 3.0f);
    CHECK_EQ(findLastRise(constant.data(), constant.size()), 0);
}
