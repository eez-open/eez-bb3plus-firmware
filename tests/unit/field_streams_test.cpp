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
 * Unit tests of the field streams of BB3+ (src/bb3/module/module-field-stream.cpp):
 * the followers of a stream next to the YT history, the push port and the data
 * logging. The test is the module: it gets the stream requests and gives the
 * samples.
 */

#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>

#include <vector>

#include <bb3/debug_log.h>
#include <bb3/module/module.h>
#include <bb3/module/module-field-stream.h>

#include "test.h"

////////////////////////////////////////////////////////////////////////////////
// What module-field-stream.cpp needs of the rest of BB3+

namespace eez {

void *alloc(size_t size, uint32_t) {
    return malloc(size);
}

void stringCopy(char *dst, size_t maxStrLength, const char *src) {
    snprintf(dst, maxStrLength, "%s", src);
}

namespace debug_log {
std::atomic<int> g_level;
void message(int, const char *, const char *, int, const char *, ...) {
}
} // namespace debug_log

namespace modules {
void reportModuleError(int, const char *format, ...) {
    FAIL("module error: %s", format);
}
} // namespace modules

} // namespace eez

using namespace eez::modules;

namespace {

const int FIELD = 3;

struct Request {
    uint8_t generation;
    float period;
};

struct Owner : FieldStreamsOwner {
    float ytPeriod = 0.02f;
    std::vector<Request> requests;

    float getFieldStreamsFieldValue(int) override {
        return ytPeriod;
    }

    void requestFieldStream(uint16_t fieldIndex, uint8_t generation, float period) override {
        CHECK_EQ(fieldIndex, FIELD);
        requests.push_back({ generation, period });
    }
};

struct Sink : FieldStreamSink {
    std::vector<float> values;
    uint32_t nextSeq = 0;
    int numSyncs = 0;
    int numRestarts = 0;
    int numLost = 0;

    void onFieldSamples(uint32_t seq, const float *samples, uint32_t count, float) override {
        values.insert(values.end(), samples, samples + count);
        nextSeq = seq + count;
    }
    void onFieldSync(uint32_t, uint32_t, float) override {
        numSyncs++;
    }
    void onFieldStreamLost() override {
        numLost++;
    }
    void onFieldStreamRestarted() override {
        numRestarts++;
        nextSeq = 0;
    }
};

struct Streams {
    Owner owner;
    FieldStream stream = {};
    FieldStreams streams;

    explicit Streams(bool hasYtHistory = true) {
        stream.fieldIndex = FIELD;
        stream.maxSampleRate = 128000;
        streams.initStreams(&owner, &stream, 1);
        streams.hasYtHistory = hasYtHistory;
        streams.ytRateFieldIndex = 0;
    }

    float period() {
        return owner.requests.empty() ? -1 : owner.requests.back().period;
    }

    uint8_t generation() {
        return owner.requests.back().generation;
    }

    void samples(uint8_t generation, uint32_t seq, std::vector<float> values, float period = 0.001f) {
        uint32_t lost = 0;
        streams.addSamples(FIELD, generation, seq, period, values.data(), (uint32_t)values.size(), false, -1, 1, lost);
    }
};

} // namespace

TEST(field_streams_follower_period) {
    Streams s;
    Sink a, b, c, d;
    s.streams.queueFields();
    CHECK(s.period() == 0.02f);

    CHECK(s.streams.addFollower(FIELD, &a, 0.001f));
    s.streams.queueFields();
    CHECK(s.period() == 0.001f);
    CHECK_EQ(a.numRestarts, 1);

    // slower than the others: nothing changes, and neither does a change of
    // the YT period
    CHECK(s.streams.addFollower(FIELD, &b, 0.01f));
    s.streams.queueFields();
    s.owner.ytPeriod = 0.5f;
    s.streams.queueFields();
    CHECK_EQ(s.owner.requests.size(), 2);

    CHECK(s.streams.addFollower(FIELD, &c, 0.01f));
    CHECK(!s.streams.addFollower(FIELD, &d, 0.01f));
    CHECK(s.streams.removeFollower(FIELD, &c));
    CHECK(!s.streams.removeFollower(FIELD, &c));
    CHECK(!s.streams.addFollower(FIELD + 1, &c, 0.01f));

    // the push port needs it faster
    s.streams.setPushPeriod(FIELD, 0.0001f);
    s.streams.queueFields();
    CHECK(s.period() == 0.0001f);
    s.streams.setPushPeriod(FIELD, 0);

    // the period of a follower changed, then it is removed
    CHECK(s.streams.addFollower(FIELD, &a, 0.002f));
    s.streams.queueFields();
    CHECK(s.period() == 0.002f);
    s.streams.removeFollower(FIELD, &a);
    s.streams.queueFields();
    CHECK(s.period() == 0.01f);
    s.streams.removeFollower(FIELD, &b);
    s.streams.queueFields();
    CHECK(s.period() == 0.5f);
}

TEST(field_streams_module_samples_slower_than_asked) {
    Streams s;
    Sink a;
    const float SHORTEST = 1 / 128000.0f;
    s.streams.queueFields();
    s.samples(s.generation(), 0, { 1, 2 }, 0.0025f);
    // not asked for the period yet
    CHECK(s.streams.getPresentFollowerPeriod(FIELD, 1e-6f) == SHORTEST);
    CHECK(s.streams.addFollower(FIELD, &a, SHORTEST));
    s.streams.queueFields();
    CHECK(s.period() == SHORTEST);
    // no samples with it yet
    CHECK(s.streams.getPresentFollowerPeriod(FIELD, 1e-6f) == SHORTEST);
    s.samples(s.generation(), 0, { 1, 2 }, 0.0025f);
    CHECK(s.streams.getPresentFollowerPeriod(FIELD, 1e-6f) == 0.0025f && s.streams.getFollowerPeriod(FIELD, 1e-6f) == SHORTEST);
    // a slower follower
    CHECK(s.streams.getPresentFollowerPeriod(FIELD, 0.01f) == 0.01f);
    // the module changed its rate
    s.samples(s.generation(), 2, { 1, 2 }, 0.0005f);
    CHECK(s.streams.getPresentFollowerPeriod(FIELD, 1e-6f) == 0.0005f);
    CHECK(s.streams.getPresentFollowerPeriod(FIELD + 1, 0.001f) == 0);
}

TEST(field_streams_follower_with_a_locked_period) {
    Streams s;
    Sink a, b;
    CHECK(s.streams.getFollowerPeriod(FIELD, 0.001f) == 0.001f && s.streams.getFollowerPeriod(FIELD, 1e-6f) == 1 / 128000.0f);
    CHECK(s.streams.getFollowerPeriod(FIELD + 1, 0.001f) == 0);
    s.streams.queueFields();
    // it gets the period it needs
    CHECK(s.streams.addFollower(FIELD, &a, 0.001f, 0.001f));
    s.streams.queueFields();
    CHECK(s.period() == 0.001f);
    // then nothing changes it
    CHECK(s.streams.addFollower(FIELD, &b, 0.0001f));
    s.owner.ytPeriod = 0.5f;
    s.streams.queueFields();
    s.streams.removeFollower(FIELD, &b);
    s.streams.queueFields();
    CHECK_EQ(s.owner.requests.size(), 2);
    // only a restart of the module, or if it needs a shorter one
    s.streams.resetSentState();
    s.streams.queueFields();
    CHECK(s.owner.requests.size() == 3 && s.period() == 0.001f);
    CHECK(s.streams.addFollower(FIELD, &a, 0.0005f, 0.0005f));
    s.streams.queueFields();
    CHECK(s.owner.requests.size() == 4 && s.period() == 0.0005f);
    // no longer locked
    CHECK(s.streams.addFollower(FIELD, &a, 0.01f));
    s.streams.queueFields();
    CHECK(s.period() == 0.01f);
}

TEST(field_streams_follower_only) {
    // BB3+ itself: the stream runs only while something needs it
    Streams s(false);
    Sink a;
    CHECK(s.streams.addFollower(FIELD, &a, 0.001f));
    s.streams.queueFields();
    CHECK(s.period() == 0.001f);
    s.samples(s.generation(), 0, { 1, 2 });
    CHECK_EQ(a.values.size(), 2);
    s.streams.removeFollower(FIELD, &a);
    s.streams.queueFields();
    CHECK(s.period() == 0);
}

TEST(field_streams_follower_samples_over_a_restart) {
    Streams s;
    Sink a, b;
    s.streams.addFollower(FIELD, &a, 0.001f);
    s.streams.queueFields();
    uint8_t first = s.generation();
    s.samples(first, 0, { 1, 2 });
    s.streams.addFollower(FIELD, &b, 0.001f);
    s.samples(first, 2, { 3 });
    s.streams.addSync(FIELD, first, 7, 3, 0);
    CHECK_EQ(a.numSyncs, 1);
    CHECK_EQ(b.values.size(), 1);
    CHECK_EQ(b.nextSeq, 3);

    // the samples of the old stream after the restart are not taken
    s.streams.resetSentState();
    s.streams.queueFields();
    CHECK_EQ(a.numRestarts, 2);
    s.samples(first, 3, { 100 });
    s.streams.addSync(FIELD, first, 8, 4, 0);
    s.samples(s.generation(), 0, { 4 });
    CHECK_EQ(a.values.size(), 4);
    CHECK(a.values.back() == 4);
    CHECK_EQ(a.nextSeq, 1);
    CHECK_EQ(a.numSyncs, 1);

    s.streams.removeFollower(FIELD, &a);
    s.samples(s.generation(), 1, { 5 });
    CHECK_EQ(a.values.size(), 4);
    CHECK_EQ(b.values.size(), 3);
}

TEST(field_streams_follower_lost_at_reload) {
    Streams s;
    Sink a;
    s.streams.addFollower(FIELD, &a, 0.001f);
    Metadata *metadata = (Metadata *)calloc(1, sizeof(Metadata));
    CHECK(s.streams.init(&s.owner, 0, metadata) == &s.stream);
    CHECK_EQ(a.numLost, 1);
    CHECK_EQ(s.stream.numFollowers, 0);
    CHECK(!s.streams.addFollower(FIELD, &a, 0.001f));
    free(metadata);
}

////////////////////////////////////////////////////////////////////////////////
// The YT history

namespace {

// the streams of the fields 0 and 1, and the bit field 2; the field 3 is the
// product of 0 and 1
struct YtStreams : FieldStreamsOwner {
    float ytPeriod;
    FieldStream array[3] = {};
    FieldStreams streams;

    explicit YtStreams(float ytPeriod_) : ytPeriod(ytPeriod_) {
        for (int i = 0; i < 3; i++) {
            array[i].fieldIndex = (uint16_t)i;
            array[i].maxSampleRate = 1000;
        }
        array[2].numBits = 8;
        streams.initStreams(this, array, 3);
        streams.hasYtHistory = true;
        streams.ytRateFieldIndex = 0;
        auto product = std::make_unique<FieldProduct>();
        product->fieldIndex = 3;
        product->streams[0] = &array[0];
        product->streams[1] = &array[1];
        product->clear();
        streams.products.push_back(std::move(product));
        streams.queueFields();
    }

    float getFieldStreamsFieldValue(int) override {
        return ytPeriod;
    }

    void requestFieldStream(uint16_t, uint8_t, float) override {
    }

    // at 1 kS/s
    void samples(int field, uint32_t seq, std::vector<float> values) {
        uint32_t lost = 0;
        streams.addSamples((uint16_t)field, array[field].generation, seq, 0.001f, values.data(), (uint32_t)values.size(), field == 2, -1, 1, lost);
    }

    std::vector<eez::flow::YtHistoryValue> history(int field, uint32_t count, uint32_t &position, uint32_t end = eez::flow::YT_HISTORY_NEWEST) {
        std::vector<eez::flow::YtHistoryValue> values(count);
        float period;
        CHECK(streams.getYtHistory(field, end, values.data(), count, position, period));
        CHECK(period == ytPeriod);
        return values;
    }
};

bool isValue(const eez::flow::YtHistoryValue &value, float min, float max, float avg) {
    return fabsf(value.min - min) < 1e-5f && fabsf(value.max - max) < 1e-5f && fabsf(value.avg - avg) < 1e-5f;
}

bool isNoValue(const eez::flow::YtHistoryValue &value) {
    return isnan(value.min) && isnan(value.max) && isnan(value.avg);
}

} // namespace

TEST(field_streams_yt_peaks) {
    YtStreams s(0.004f);
    uint32_t position;
    s.samples(0, 0, { 1, 1, 9, 1, 2, NAN, -2, 0, NAN, NAN, NAN, NAN, 5, 5 });
    auto values = s.history(0, 4, position);
    CHECK_EQ(position, 3);
    CHECK(isNoValue(values[0]));
    CHECK(isValue(values[1], 1, 9, 3));
    CHECK(isValue(values[2], -2, 2, 0));
    CHECK(isNoValue(values[3]));

    // 1 .. 4 before the position 2, the one at 3 isn't there yet
    values = s.history(0, 1, position, 2);
    CHECK(isValue(values[0], -2, 2, 0));
    values = s.history(0, 1, position, 4);
    CHECK(isNoValue(values[0]));

    // the bits: the AND and the OR
    s.samples(2, 0, { 3, 3, 1, 3, 2, 2, 2, 2 });
    values = s.history(2, 2, position);
    CHECK(values[0].min == 1 && values[0].max == 3);
    CHECK(values[1].min == 2 && values[1].max == 2);
}

TEST(field_streams_yt_long_gap) {
    // a gap longer than the history moves it by the whole gap
    YtStreams s(0.001f);
    uint32_t position;
    s.samples(0, 0, { 1 });
    s.samples(0, 5001, { 2 });
    auto values = s.history(0, 2, position);
    CHECK_EQ(position, 5002);
    CHECK(isNoValue(values[0]));
    CHECK(isValue(values[1], 2, 2, 2));
}

TEST(field_streams_yt_position_wraps) {
    YtStreams s(0.001f);
    uint32_t position;
    s.array[0].ytHistory.position = 0xFFFFFFFE;
    s.samples(0, 0, { 1, 2, 3, 4 });
    auto values = s.history(0, 4, position);
    CHECK_EQ(position, 2);
    CHECK(isValue(values[0], 1, 1, 1));
    CHECK(isValue(values[3], 4, 4, 4));
    values = s.history(0, 2, position, 1);
    CHECK(isValue(values[0], 2, 2, 2));
    CHECK(isValue(values[1], 3, 3, 3));
}

TEST(field_streams_yt_product) {
    YtStreams s(0.002f);
    uint32_t position;
    // the products are 2, -2, 12, 4: not of the min and the max of the two
    s.samples(0, 0, { 1, 2, 3, 4, 5 });
    s.history(3, 1, position);
    CHECK_EQ(position, 0);
    s.samples(1, 0, { 2, -1, 4, 1 });
    auto values = s.history(3, 2, position);
    CHECK_EQ(position, 2);
    CHECK(isValue(values[0], -2, 2, 0));
    CHECK(isValue(values[1], 4, 12, 8));

    // lost samples of one of them: no product, the position is of the fields
    s.samples(0, 5, { 6, 7, 8 });
    s.samples(1, 6, { 1, 2 });
    values = s.history(3, 2, position);
    CHECK_EQ(position, 4);
    CHECK(isNoValue(values[0]));
    CHECK(isValue(values[1], 7, 16, 11.5f));

    // a new YT period
    s.ytPeriod = 0.001f;
    s.streams.queueFields();
    values = s.history(3, 1, position);
    CHECK_EQ(position, 0);
    CHECK(isNoValue(values[0]));
}

TEST(field_streams_yt_product_after_one_field_was_stopped) {
    for (float ytPeriod : { 0.001f, 5.0f }) {
        YtStreams s(ytPeriod);
        uint32_t position;
        uint32_t seq = 0;
        uint32_t seqOfB = 0;
        std::vector<float> twos(100, 2.0f);
        for (int i = 0; i < 300; i++) {
            if (i == 100) {
                // only the field 1 starts again
                s.array[1].requestedPeriod = NAN;
                s.streams.queueFields();
                seqOfB = 0;
            }
            s.samples(0, seq, twos);
            seq += 100;
            // stopped for 3 s
            if (i < 100 || i >= 130) {
                s.samples(1, seqOfB, twos);
                seqOfB += 100;
            }
        }
        uint32_t positionOfA;
        s.history(0, 1, positionOfA);
        s.history(1, 1, position);
        CHECK(positionOfA - position <= 100);
        auto values = s.history(3, 1, position);
        CHECK(positionOfA - position <= 100);
        CHECK(isValue(values[0], 4, 4, 4));
        CHECK_EQ(positionOfA, ytPeriod == 5.0f ? 6 : 30000);
    }
}
