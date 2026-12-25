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
 * Unit tests of the readings a module keeps for the sample streams
 * (modules/interface/bb3-readings.c).
 */

#include <stdint.h>

#include "../../modules/interface/bb3-readings.h"
#include "test.h"

namespace {

const uint32_t KEPT = 8;
const uint8_t NUM_SOURCES = 2;

int32_t values[KEPT * NUM_SOURCES];
bb3_readings_source_t sources[NUM_SOURCES];

void init(uint32_t kept = KEPT) {
    bb3_readings_init(values, kept, sources, NUM_SOURCES);
}

// the reading n has the values n and -n
void push(uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        int32_t n = (int32_t)bb3_readings_taken();
        int32_t reading[NUM_SOURCES] = { n, -n };
        bb3_readings_push(reading);
    }
}

struct Transform {
    bool valid;
    float offset;
    float scale;
    bool hasEnd;
    uint32_t end;
};

Transform getTransform(uint8_t source, uint32_t reading) {
    Transform t = {};
    t.valid = bb3_readings_get_transform(source, reading, &t.offset, &t.scale, &t.end, &t.hasEnd);
    return t;
}

} // namespace

TEST(readings_kept) {
    init();
    CHECK_EQ(bb3_readings_taken(), 0);

    int32_t raw;
    CHECK(!bb3_readings_get_raw(0, 0, &raw));

    push(5);
    CHECK_EQ(bb3_readings_taken(), 5);
    CHECK(bb3_readings_get_raw(0, 0, &raw));
    CHECK_EQ(raw, 0);
    CHECK(bb3_readings_get_raw(1, 4, &raw));
    CHECK_EQ(raw, -4);
    // not taken yet
    CHECK(!bb3_readings_get_raw(0, 5, &raw));
    // no such source
    CHECK(!bb3_readings_get_raw(NUM_SOURCES, 4, &raw));

    push(15);
    CHECK_EQ(bb3_readings_taken(), 20);
    CHECK_EQ(bb3_readings_oldest(), 12);
    CHECK(!bb3_readings_get_raw(0, 11, &raw));
    for (uint32_t n = 12; n < 20; n++) {
        CHECK(bb3_readings_get_raw(0, n, &raw));
        CHECK_EQ(raw, n);
        CHECK(bb3_readings_get_raw(1, n, &raw));
        CHECK_EQ(raw, -(int32_t)n);
    }
}

TEST(readings_kept_is_a_power_of_2) {
    // 6 is not: 4 are kept
    init(6);
    push(10);
    CHECK_EQ(bb3_readings_oldest(), 6);
    int32_t raw;
    CHECK(!bb3_readings_get_raw(0, 5, &raw));
    CHECK(bb3_readings_get_raw(0, 6, &raw));
    CHECK_EQ(raw, 6);
}

TEST(readings_no_transform_until_set) {
    init();
    push(3);
    CHECK(!getTransform(0, 2).valid);

    bb3_readings_set_transform(0, 1.0f, 2.0f);
    push(3);
    // the readings before the call stay without it
    CHECK(!getTransform(0, 2).valid);
    Transform t = getTransform(0, 3);
    CHECK(t.valid);
    CHECK(t.offset == 1.0f && t.scale == 2.0f);
    CHECK(!t.hasEnd);
    // the other source has its own
    CHECK(!getTransform(1, 3).valid);
}

TEST(readings_transform_change) {
    init();
    bb3_readings_set_transform(0, 0, 1.0f);
    push(3);
    bb3_readings_set_transform(0, 0, 10.0f);
    push(3);

    Transform t = getTransform(0, 1);
    CHECK(t.valid);
    CHECK(t.scale == 1.0f);
    CHECK(t.hasEnd);
    CHECK_EQ(t.end, 3);

    t = getTransform(0, 3);
    CHECK(t.valid);
    CHECK(t.scale == 10.0f);
    CHECK(!t.hasEnd);

    // a third one: the readings of the first are lost
    bb3_readings_set_transform(0, 0, 100.0f);
    push(1);
    CHECK(!getTransform(0, 1).valid);
    t = getTransform(0, 4);
    CHECK(t.valid);
    CHECK(t.scale == 10.0f);
    CHECK_EQ(t.end, 6);
    CHECK(getTransform(0, 6).scale == 100.0f);
}

TEST(readings_transform_changed_twice_before_a_reading) {
    init();
    bb3_readings_set_transform(0, 0, 1.0f);
    push(3);
    bb3_readings_set_transform(0, 0, 10.0f);
    bb3_readings_set_transform(0, 0, 100.0f);
    push(1);

    // the one that no reading had is not kept
    Transform t = getTransform(0, 2);
    CHECK(t.valid);
    CHECK(t.scale == 1.0f);
    CHECK_EQ(t.end, 3);
    CHECK(getTransform(0, 3).scale == 100.0f);
}

TEST(readings_transform_cleared) {
    init();
    bb3_readings_set_transform(0, 0, 1.0f);
    push(2);
    bb3_readings_clear_transform(0);
    push(2);

    Transform t = getTransform(0, 1);
    CHECK(t.valid);
    CHECK_EQ(t.end, 2);
    CHECK(!getTransform(0, 2).valid);

    bb3_readings_set_transform(0, 0, 2.0f);
    push(1);
    CHECK(!getTransform(0, 3).valid);
    CHECK(getTransform(0, 4).valid);
}

// The end of the readings without a conversion, 0 if it is not known
static uint32_t getInvalidEnd(uint8_t source, uint32_t reading) {
    Transform t = getTransform(source, reading);
    CHECK(!t.valid);
    return t.hasEnd ? t.end : 0;
}

TEST(readings_end_of_the_readings_without_a_transform) {
    init();
    push(3);
    // never set: until the next reading
    CHECK_EQ(getInvalidEnd(0, 1), 3);
    bb3_readings_set_transform(0, 0, 1.0f);
    push(2);
    CHECK_EQ(getInvalidEnd(0, 1), 3);
    bb3_readings_clear_transform(0);
    push(2);
    CHECK_EQ(getInvalidEnd(0, 5), 7);
    // older than the conversions that are kept
    CHECK_EQ(getInvalidEnd(0, 1), 3);
    bb3_readings_set_transform(0, 0, 2.0f);
    push(1);
    CHECK_EQ(getInvalidEnd(0, 6), 7);
    CHECK_EQ(getInvalidEnd(0, 4), 5);
}
