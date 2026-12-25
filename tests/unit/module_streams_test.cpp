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
 * Unit tests of the sample streams of the module runtime
 * (modules/interface/bb3-module.c): which samples BB3+ gets after a long run,
 * a rate change, a restart and a start at a sync pulse. The test is the BB3+
 * side of one link, the module has one RAW stream and keeps the last KEPT
 * readings. The value of a reading tells its number, so the samples can be
 * checked against the readings.
 */

#include <stdint.h>
#include <string.h>

#include <vector>

#include "../../modules/interface/bb3-module.h"
#include "test.h"

namespace {

const uint32_t FRAME_SIZE = 1024;
const uint32_t KEPT = 992;
const uint16_t FIELD_INDEX = 0;
const double RATE = 128000;
const uint32_t NO_GENERATION = 256;

uint32_t tickMs() {
    return 0;
}

bb3_callbacks_t callbacks;
bb3_firmware_info_t firmwareInfo;
const uint8_t assets[] = { 1, 2, 3, 4 };

const uint32_t SCPI_MESSAGE_SIZE = BB3_SCPI_RUNTIME_MESSAGE_SIZE(0);
uint8_t scpiRequest[SCPI_MESSAGE_SIZE];
uint8_t scpiResponse[SCPI_MESSAGE_SIZE];

////////////////////////////////////////////////////////////////////////////////
// The readings of the module

uint32_t readingsTaken;
// the reading of a sync pulse, from readingsTaken
uint32_t syncPositionAhead;
int streamsChangedCount;
float minRawPeriod;

uint32_t getReadingsTaken() {
    return readingsTaken;
}

uint32_t getOldestReading() {
    return readingsTaken - KEPT;
}

int32_t rawOf(uint32_t reading) {
    return (int32_t)(reading & 0x7FFFFF);
}

// the source is not read
bool isNotRead;
int rawCount;

bool getRaw(uint8_t, uint32_t reading, int32_t *raw) {
    rawCount++;
    if (isNotRead || readingsTaken - reading - 1 >= KEPT) {
        return false;
    }
    *raw = rawOf(reading);
    return true;
}

// the readings without a conversion, and if the module tells their end
uint32_t invalidFirst;
uint32_t invalidCount;
bool isInvalidEndKnown;
int transformCount;

bool getTransform(uint8_t, uint32_t reading, float *offset, float *scale, uint32_t *endReading, bool *hasEnd) {
    transformCount++;
    if (reading - invalidFirst < invalidCount) {
        if (isInvalidEndKnown) {
            *endReading = invalidFirst + invalidCount;
            *hasEnd = true;
        }
        return false;
    }
    *offset = 0;
    *scale = 1;
    *hasEnd = false;
    return true;
}

void onStreamsChanged(float period) {
    streamsChangedCount++;
    minRawPeriod = period;
}

uint32_t getSyncPosition(float *fraction) {
    *fraction = 0;
    return readingsTaken + syncPositionAhead;
}

const bb3_streams_callbacks_t streamsCallbacks = {
    getReadingsTaken,
    getOldestReading,
    getRaw,
    getTransform,
    onStreamsChanged,
    getSyncPosition,
};

const bb3_stream_def_t streamDefs[1] = {
    { FIELD_INDEX, BB3_STREAM_KIND_RAW, 0 },
};
const bb3_stream_def_t bitsStreamDefs[1] = {
    { FIELD_INDEX, BB3_STREAM_KIND_BITS, 0 },
};
bb3_stream_state_t streamStates[1];

bb3_link_t link;
bb3_stream_link_state_t linkStreams[1];

// The runtime with the stream, readingsTaken at first. The streams are
// removed at the end, the other tests have links without them.
struct Module {
    explicit Module(uint32_t first, const bb3_stream_def_t *defs = streamDefs) {
        callbacks = {};
        callbacks.tick_ms = tickMs;
        bb3_config_t config = {};
        config.callbacks = &callbacks;
        config.firmware_info = &firmwareInfo;
        config.assets = assets;
        config.assets_size = sizeof(assets);
        config.scpi_request = scpiRequest;
        config.scpi_response = scpiResponse;
        config.scpi_max_message_size = SCPI_MESSAGE_SIZE;
        CHECK(bb3_init(&config));

        readingsTaken = first;
        syncPositionAhead = 0;
        streamsChangedCount = 0;
        minRawPeriod = -1;
        invalidCount = 0;
        isNotRead = false;
        bb3_streams_init(streamStates, defs, 1, &streamsCallbacks, RATE, 24, BB3_SAMPLE_FORMAT_INT24);
        bb3_link_init(&link, nullptr, 0, linkStreams, 1);
    }

    ~Module() {
        bb3_streams_init(nullptr, nullptr, 0, nullptr, 0, 0, BB3_SAMPLE_FORMAT_INT24);
    }
};

////////////////////////////////////////////////////////////////////////////////
// The frames

template <typename T>
void put(std::vector<uint8_t> &frame, T value) {
    const uint8_t *p = (const uint8_t *)&value;
    frame.insert(frame.end(), p, p + sizeof(T));
}

template <typename T>
T get(const uint8_t *&p) {
    T value;
    memcpy(&value, p, sizeof(T));
    p += sizeof(T);
    return value;
}

// A frame BB3+ sends.
struct Frame {
    std::vector<uint8_t> data;

    Frame &record(uint16_t tag, const void *value, uint32_t length) {
        put(data, tag);
        put(data, length);
        const uint8_t *p = (const uint8_t *)value;
        data.insert(data.end(), p, p + length);
        return *this;
    }

    Frame &fieldStream(uint8_t generation, double period) {
        bb3_field_stream_record_t value = {};
        value.field_index = FIELD_INDEX;
        value.generation = generation;
        value.period = (float)period;
        return record(BB3_RECORD_TAG_FIELD_STREAM, &value, sizeof(value));
    }

    Frame &sync(uint32_t seq) {
        return record(BB3_RECORD_TAG_SYNC, &seq, sizeof(seq));
    }

    Frame &assets() {
        return record(BB3_RECORD_TAG_ASSETS, nullptr, 0);
    }

    void send() {
        data.resize(FRAME_SIZE, 0);
        bb3_link_on_frame_received(&link, data.data(), FRAME_SIZE);
    }
};

struct Chunk {
    uint8_t generation;
    uint32_t firstSample;
    float period;
    std::vector<int32_t> values;
};

// What BB3+ gets in a frame of the module.
struct Received {
    std::vector<Chunk> chunks;
    int assetsChunks = 0;
    std::vector<bb3_field_sync_entry_t> syncEntries;
};

Received receive() {
    uint8_t frame[FRAME_SIZE] = {};
    uint32_t length = bb3_link_build_frame(&link, frame, FRAME_SIZE);
    CHECK(length <= FRAME_SIZE);

    Received received;
    const uint8_t *q = frame;
    const uint8_t *end = frame + length;
    while (q + BB3_RECORD_HEADER_SIZE <= end) {
        uint16_t tag = get<uint16_t>(q);
        uint32_t recordLength = get<uint32_t>(q);
        CHECK(recordLength <= (uint32_t)(end - q));
        if (recordLength > (uint32_t)(end - q)) {
            break;
        }
        const uint8_t *r = q;
        if (tag == BB3_RECORD_TAG_FIELD_SAMPLES) {
            bb3_field_samples_header_t header = get<bb3_field_samples_header_t>(r);
            CHECK_EQ(header.field_index, FIELD_INDEX);
            CHECK_EQ(header.format, BB3_SAMPLE_FORMAT_INT24);
            get<bb3_field_samples_transform_t>(r);
            CHECK_EQ(recordLength, sizeof(header) + sizeof(bb3_field_samples_transform_t) + 3U * header.count);
            Chunk chunk;
            chunk.generation = header.generation;
            chunk.firstSample = header.first_sample;
            chunk.period = header.period;
            for (uint16_t i = 0; i < header.count; i++, r += 3) {
                uint32_t value = (uint32_t)r[0] | (uint32_t)r[1] << 8 | (uint32_t)r[2] << 16;
                chunk.values.push_back((int32_t)(value << 8) >> 8);
            }
            received.chunks.push_back(chunk);
        } else if (tag == BB3_RECORD_TAG_FIELD_SYNC) {
            bb3_field_sync_header_t header = get<bb3_field_sync_header_t>(r);
            CHECK_EQ(recordLength, sizeof(header) + header.count * sizeof(bb3_field_sync_entry_t));
            for (uint8_t i = 0; i < header.count; i++) {
                received.syncEntries.push_back(get<bb3_field_sync_entry_t>(r));
            }
        } else if (tag == BB3_RECORD_TAG_ASSETS) {
            received.assetsChunks++;
        }
        q += recordLength;
    }
    return received;
}

// BB3+ reading one stream: the samples of the generation must be the readings
// from firstReading on, sample n is the reading firstReading + n.
struct Reader {
    uint32_t generation = NO_GENERATION;
    uint32_t firstReading = 0;
    bool started = false;
    uint32_t nextSample = 0;
    // since the last frame
    uint32_t samples = 0;
    uint32_t skips = 0;
    uint32_t firstSample = 0;
    float period = 0;

    void start(uint8_t generation_, uint32_t firstReading_) {
        generation = generation_;
        firstReading = firstReading_;
        started = false;
    }

    // Receives a frame.
    void frame() {
        samples = 0;
        skips = 0;
        Received received = receive();
        for (const Chunk &chunk : received.chunks) {
            CHECK_EQ(chunk.generation, generation);
            if (chunk.generation != generation) {
                continue;
            }
            if (samples == 0) {
                firstSample = chunk.firstSample;
            }
            if (started && chunk.firstSample != nextSample) {
                skips++;
            }
            for (size_t i = 0; i < chunk.values.size(); i++) {
                int32_t expected = rawOf(firstReading + chunk.firstSample + (uint32_t)i);
                if (chunk.values[i] != expected) {
                    FAIL("sample %u: %d, the reading has %d", (unsigned)(chunk.firstSample + i), chunk.values[i], expected);
                    break;
                }
            }
            started = true;
            nextSample = chunk.firstSample + (uint32_t)chunk.values.size();
            samples += (uint32_t)chunk.values.size();
            period = chunk.period;
        }
    }

    // Receives frames until the stream sent all the readings taken.
    void catchUp() {
        for (int i = 0; i < 20; i++) {
            frame();
            if (samples == 0) {
                break;
            }
        }
    }

    uint32_t readingsNotSent() const {
        return readingsTaken - firstReading - nextSample;
    }
};

// The reading where a link continues after its samples were lost.
uint32_t resumeReading() {
    return readingsTaken - KEPT + KEPT / 8;
}

// Takes readings, count at most 300 at a time (fewer than a frame takes), and
// receives a frame after each step. Checks that every reading is sent.
void streamReadings(Reader &reader, uint32_t count) {
    while (count > 0) {
        uint32_t step = count < 300 ? count : 300;
        readingsTaken += step;
        count -= step;
        reader.frame();
        CHECK_EQ(reader.skips, 0);
        CHECK_EQ(reader.readingsNotSent(), 0);
        if (reader.skips != 0 || reader.readingsNotSent() != 0) {
            break;
        }
    }
}

} // namespace

// A stream sends its samples whatever their number: past 2^31 (the stream
// stopped there, MOD-5) and past 2^32, where it wraps around, also while the
// reading counter wraps around.
TEST(module_streams_long_run) {
    Module module(0xFFFFF000u);
    Reader reader;

    Frame().fieldStream(1, 1 / RATE).send();
    reader.start(1, readingsTaken);
    reader.frame();
    CHECK_EQ(reader.samples, 0);

    streamReadings(reader, 1000);
    CHECK_EQ(reader.nextSample, 1000);

    const uint32_t positions[] = { 0x7FFFF000u, 0xFFFFF000u };
    for (uint32_t position : positions) {
        // the readings before it are lost: the link continues near the last one
        readingsTaken = reader.firstReading + position;
        reader.frame();
        CHECK(reader.samples > 0);
        CHECK_EQ(reader.firstSample, resumeReading() - reader.firstReading);
        reader.catchUp();
        CHECK_EQ(reader.readingsNotSent(), 0);

        // over the sample 2^31 or 2^32, every reading
        streamReadings(reader, 0x2000);
        CHECK_EQ(reader.nextSample, position + 0x2000);
    }
}

// A link that couldn't send for more than 2^31 readings continues near the
// last reading.
TEST(module_streams_link_far_behind) {
    Module module(1000);
    Reader reader;

    Frame().fieldStream(1, 1 / RATE).send();
    reader.start(1, readingsTaken);
    streamReadings(reader, 500);

    const uint32_t gaps[] = { 0x10000u, 0x80000000u, 0xC0000000u };
    for (uint32_t gap : gaps) {
        readingsTaken += gap;
        reader.frame();
        CHECK(reader.samples > 0);
        CHECK_EQ(reader.firstSample, resumeReading() - reader.firstReading);
        reader.catchUp();
        streamReadings(reader, 1000);
    }
}

// The readings without a conversion are skipped, all at once if the module tells
// their end.
TEST(module_streams_without_a_transform) {
    for (bool known : { false, true }) {
        Module module(1000);
        Reader reader;
        isInvalidEndKnown = known;

        Frame().fieldStream(1, 1 / RATE).send();
        reader.start(1, readingsTaken);
        streamReadings(reader, 100);

        // the input is off, the readings are taken
        invalidFirst = readingsTaken;
        invalidCount = 300;
        readingsTaken += 100;
        transformCount = 0;
        reader.frame();
        CHECK_EQ(reader.samples, 0);
        CHECK(known ? transformCount <= 2 : transformCount >= 100);
        readingsTaken += 200;
        reader.frame();
        CHECK_EQ(reader.samples, 0);

        // on again
        readingsTaken += 50;
        reader.frame();
        CHECK_EQ(reader.samples, 50);
        CHECK_EQ(reader.firstSample, 400);
        CHECK_EQ(reader.readingsNotSent(), 0);
    }
}

// Bits that are not read are skipped all at once.
TEST(module_streams_bits_not_read) {
    Module module(1000, bitsStreamDefs);
    uint8_t frame[FRAME_SIZE] = {};
    const uint32_t &nextSample = linkStreams[0].next_sample;

    Frame().fieldStream(1, 1 / RATE).send();
    readingsTaken += 100;
    uint32_t length = bb3_link_build_frame(&link, frame, FRAME_SIZE);
    CHECK_EQ(nextSample, 100);

    isNotRead = true;
    readingsTaken += 500;
    rawCount = 0;
    uint32_t emptyLength = bb3_link_build_frame(&link, frame, FRAME_SIZE);
    CHECK(length >= emptyLength + 100);
    CHECK_EQ(nextSample, 600);
    CHECK(rawCount <= 2);

    // read again
    isNotRead = false;
    readingsTaken += 100;
    CHECK_EQ(bb3_link_build_frame(&link, frame, FRAME_SIZE), length);
    CHECK_EQ(nextSample, 700);
}

// After a rate change the samples continue from the first reading at the new
// rate, the ones before it not sent yet are lost. Also after the sample 2^31.
TEST(module_streams_rate_change) {
    Module module(5000);
    Reader reader;

    Frame().fieldStream(1, 1 / RATE).send();
    reader.start(1, readingsTaken);

    const uint32_t positions[] = { 0, 0x80001000u };
    double rate = RATE;
    for (uint32_t position : positions) {
        if (position) {
            readingsTaken = reader.firstReading + position;
            reader.catchUp();
        }

        // a frame doesn't take them all
        readingsTaken += 600;
        reader.frame();
        CHECK(reader.readingsNotSent() > 0);

        rate = rate == RATE ? RATE / 2 : RATE;
        uint32_t change = readingsTaken;
        bb3_streams_change_rate(rate, change, BB3_SAMPLE_FORMAT_INT24);
        readingsTaken += 100;
        reader.frame();
        CHECK_EQ(reader.firstSample, change - reader.firstReading);
        CHECK_EQ(reader.samples, 100);
        CHECK(reader.period == (float)(1 / rate));

        // all sent at the change: nothing is lost
        rate = rate == RATE ? RATE / 2 : RATE;
        bb3_streams_change_rate(rate, readingsTaken, BB3_SAMPLE_FORMAT_INT24);
        streamReadings(reader, 1000);
        CHECK(reader.period == (float)(1 / rate));
    }
}

// FIELD_STREAM restarts the stream from the sample 0.
TEST(module_streams_restart) {
    Module module(100);
    Reader reader;

    Frame().fieldStream(1, 1 / RATE).send();
    reader.start(1, readingsTaken);
    streamReadings(reader, 2000);

    readingsTaken += 500;
    Frame().fieldStream(2, 1 / RATE).send();
    reader.start(2, readingsTaken);
    streamReadings(reader, 400);
    CHECK_EQ(reader.nextSample, 400);
}

// ASSETS: BB3+ started again. The streams stop (BB3+ asked for none yet) and
// the first FIELD_STREAM starts the stream from the sample 0, also with the
// generation of the last one (BB3+ counts from 1 again).
TEST(module_streams_bb3_restarted) {
    Module module(100);
    Reader reader;

    Frame().fieldStream(1, 1 / RATE).send();
    CHECK_EQ(streamsChangedCount, 1);
    CHECK(minRawPeriod == (float)(1 / RATE));
    reader.start(1, readingsTaken);
    streamReadings(reader, 3000);

    Frame().assets().send();
    CHECK_EQ(streamsChangedCount, 2);
    CHECK(minRawPeriod == 0);
    CHECK_EQ(receive().assetsChunks, 1);
    readingsTaken += 200;
    CHECK(receive().chunks.empty());

    Frame().fieldStream(1, 1 / RATE).send();
    reader.start(1, readingsTaken);
    streamReadings(reader, 200);
    CHECK_EQ(reader.nextSample, 200);
}

// The first reading at a new rate is not taken yet: the link waits for it.
// The reading numbers wrap around meanwhile.
TEST(module_streams_rate_change_ahead) {
    Module module(0xFFFFFFF0u);
    Reader reader;

    Frame().fieldStream(1, 1 / RATE).send();
    reader.start(1, readingsTaken);
    streamReadings(reader, 10);

    bb3_streams_change_rate(RATE / 2, readingsTaken + 3, BB3_SAMPLE_FORMAT_INT24);
    CHECK(receive().chunks.empty());
    readingsTaken += 2;
    CHECK(receive().chunks.empty());

    readingsTaken += 8;
    reader.frame();
    CHECK_EQ(reader.firstSample, 13);
    CHECK_EQ(reader.samples, 7);
    CHECK(reader.period == (float)(1 / (RATE / 2)));
}

// FIELD_SYNC has the sample in progress at the pulse, of the streams that ran
// at it.
TEST(module_streams_sync) {
    Module module(0xFFFFFFF0u);
    syncPositionAhead = 1;

    // no stream runs
    Frame().sync(6).send();
    bb3_sync_on_pulse();
    CHECK(receive().syncEntries.empty());

    Frame().fieldStream(1, 1 / RATE).sync(7).send();
    readingsTaken += 20;
    bb3_sync_on_pulse();
    readingsTaken += 5;
    Received received = receive();
    CHECK_EQ(received.syncEntries.size(), 1);
    if (received.syncEntries.size() == 1) {
        CHECK_EQ(received.syncEntries[0].generation, 1);
        CHECK_EQ(received.syncEntries[0].sample, 21);
    }

    // once for a pulse
    CHECK(receive().syncEntries.empty());
}
