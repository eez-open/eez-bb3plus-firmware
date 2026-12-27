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
 * Unit tests of the module runtime (modules/interface/bb3-module.c): what
 * bb3_init accepts, the update period of a field, the runtime commands of the
 * status and the events, what BB3+ gets for the result of a handler, and the
 * parameter checks of the generated dispatch (bb3_scpi_read_params). The test is the BB3+ side of one
 * link.
 */

#include <stdint.h>
#include <string.h>

#include <string>
#include <vector>

#include "../../modules/interface/bb3-module.h"
#include "test.h"

namespace {

const uint32_t FRAME_SIZE = 1024;
const uint8_t NUM_CHANNELS = 2;
const uint8_t EVENT_QUEUE_SIZE = 2;
const uint16_t NUM_FIELDS = 2;

struct Fields {
    float a;
    int32_t b;
};

uint32_t nowMs = 0;

uint32_t tickMs() {
    return nowMs;
}

bb3_callbacks_t callbacks;
bb3_firmware_info_t firmwareInfo;
const uint8_t assets[] = { 1, 2, 3, 4 };

Fields fields;
Fields fieldsLast;
bb3_field_def_t fieldDefs[NUM_FIELDS];
uint8_t fieldVersions[NUM_FIELDS];
uint16_t fieldUpdateMs[NUM_FIELDS];

const bb3_channel_type_t channelTypes[NUM_CHANNELS] = { BB3_CHANNEL_TYPE_POWER, BB3_CHANNEL_TYPE_DIGITAL_INPUT };
bb3_channel_status_t statusChannels[NUM_CHANNELS];
bb3_status_event_t statusEvents[EVENT_QUEUE_SIZE];

const uint32_t SCPI_MESSAGE_SIZE = BB3_SCPI_RUNTIME_MESSAGE_SIZE(NUM_CHANNELS);
uint8_t scpiRequest[SCPI_MESSAGE_SIZE];
uint8_t scpiResponse[SCPI_MESSAGE_SIZE];

bb3_link_t link;
uint8_t linkFieldVersions[NUM_FIELDS];

// A configuration with everything: two fields, two channels, an event queue.
bb3_config_t validConfig() {
    callbacks = {};
    callbacks.tick_ms = tickMs;

    fieldDefs[0] = {};
    fieldDefs[0].type = BB3_FIELD_TYPE_FLOAT;
    fieldDefs[0].size = sizeof(float);
    fieldDefs[0].offset = offsetof(Fields, a);
    fieldDefs[1] = {};
    fieldDefs[1].type = BB3_FIELD_TYPE_INT32;
    fieldDefs[1].size = sizeof(int32_t);
    fieldDefs[1].offset = offsetof(Fields, b);

    bb3_config_t config = {};
    config.callbacks = &callbacks;
    config.firmware_info = &firmwareInfo;
    config.assets = assets;
    config.assets_size = sizeof(assets);
    config.fields = &fields;
    config.fields_last = &fieldsLast;
    config.field_defs = fieldDefs;
    config.field_versions = fieldVersions;
    config.field_update_ms = fieldUpdateMs;
    config.num_fields = NUM_FIELDS;
    config.channel_types = channelTypes;
    config.status_channels = statusChannels;
    config.num_channels = NUM_CHANNELS;
    config.status_events = statusEvents;
    config.status_event_queue_size = EVENT_QUEUE_SIZE;
    config.scpi_request = scpiRequest;
    config.scpi_response = scpiResponse;
    config.scpi_max_message_size = SCPI_MESSAGE_SIZE;
    return config;
}

void initLink() {
    bb3_link_init(&link, linkFieldVersions, NUM_FIELDS, nullptr, 0);
}

uint32_t buildFrame(uint8_t *frame) {
    memset(frame, 0, FRAME_SIZE);
    return bb3_link_build_frame(&link, frame, FRAME_SIZE);
}

template <typename T>
void put(uint8_t *&p, T value) {
    memcpy(p, &value, sizeof(T));
    p += sizeof(T);
}

template <typename T>
T get(const uint8_t *&p) {
    T value;
    memcpy(&value, p, sizeof(T));
    p += sizeof(T);
    return value;
}

// The response of a runtime command: its errors and its items. All the items
// of these commands are INT32, but for the text of an event.
struct Response {
    bool received = false;
    std::vector<int16_t> errors;
    std::vector<int32_t> ints;
    std::string text;
};

// Sends a runtime command, which has no channel, suffixes or parameters, and
// returns the response found in the next frame.
Response query(uint16_t command) {
    static uint16_t requestId;
    requestId++;

    const uint32_t REQUEST_LENGTH = sizeof(uint16_t) + 3 * sizeof(uint8_t);
    bb3_scpi_chunk_header_t chunk = {};
    chunk.request_id = requestId;
    chunk.flags = BB3_SCPI_CHUNK_FIRST | BB3_SCPI_CHUNK_LAST;
    chunk.total_length = REQUEST_LENGTH;
    uint8_t frame[FRAME_SIZE] = {};
    uint8_t *p = frame;
    put<uint16_t>(p, BB3_RECORD_TAG_SCPI_REQUEST);
    put<uint32_t>(p, sizeof(chunk) + REQUEST_LENGTH);
    put(p, chunk);
    put<uint16_t>(p, command);
    put<uint8_t>(p, BB3_SCPI_NO_CHANNEL);
    put<uint8_t>(p, 0); // suffixes
    put<uint8_t>(p, 0); // parameters
    bb3_link_on_frame_received(&link, frame, FRAME_SIZE);

    bb3_tick();

    Response response;
    uint32_t frameLength = buildFrame(frame);
    const uint8_t *q = frame;
    const uint8_t *end = frame + frameLength;
    while (q + BB3_RECORD_HEADER_SIZE <= end) {
        uint16_t tag = get<uint16_t>(q);
        uint32_t length = get<uint32_t>(q);
        if (tag == BB3_RECORD_TAG_SCPI_RESPONSE) {
            const uint8_t *r = q;
            bb3_scpi_chunk_header_t responseChunk = get<bb3_scpi_chunk_header_t>(r);
            CHECK_EQ(responseChunk.request_id, requestId);
            CHECK_EQ(responseChunk.flags, BB3_SCPI_CHUNK_FIRST | BB3_SCPI_CHUNK_LAST);
            CHECK_EQ(responseChunk.offset, 0u);
            CHECK_EQ(responseChunk.total_length, length - sizeof(responseChunk));

            response.received = true;
            uint8_t numErrors = get<uint8_t>(r);
            for (uint8_t i = 0; i < numErrors; i++) {
                response.errors.push_back(get<int16_t>(r));
            }
            uint16_t numItems = get<uint16_t>(r);
            for (uint16_t i = 0; i < numItems; i++) {
                uint8_t type = get<uint8_t>(r);
                if (type == BB3_SCPI_WIRE_TYPE_INT32) {
                    response.ints.push_back(get<int32_t>(r));
                } else if (type == BB3_SCPI_WIRE_TYPE_STRING) {
                    uint16_t textLength = get<uint16_t>(r);
                    response.text.assign((const char *)r, textLength);
                    r += textLength;
                } else {
                    FAIL("item type %d", type);
                    break;
                }
            }
            CHECK_EQ(r - q, length);
        }
        q += length;
    }
    return response;
}

// BB3+ asks for the assets.
void requestAssets() {
    uint8_t frame[FRAME_SIZE] = {};
    uint8_t *p = frame;
    put<uint16_t>(p, BB3_RECORD_TAG_ASSETS);
    put<uint32_t>(p, 0);
    bb3_link_on_frame_received(&link, frame, FRAME_SIZE);
}

// The records of a frame built with frameSize bytes, as BB3+ reads them.
struct AssetsFrame {
    bool firmwareInfo = false;
    int chunks = 0; // ASSETS records
    bb3_assets_chunk_header_t chunk = {};
    std::vector<uint8_t> data;
    int otherRecords = 0;
};

AssetsFrame buildAssetsFrame(uint32_t frameSize) {
    uint8_t frame[FRAME_SIZE];
    memset(frame, 0, sizeof(frame));
    uint32_t frameLength = bb3_link_build_frame(&link, frame, frameSize);
    CHECK(frameLength <= frameSize);

    AssetsFrame result;
    const uint8_t *q = frame;
    const uint8_t *end = frame + frameLength;
    while (q + BB3_RECORD_HEADER_SIZE <= end) {
        uint16_t tag = get<uint16_t>(q);
        uint32_t length = get<uint32_t>(q);
        if (tag == BB3_RECORD_TAG_NONE) {
            break;
        }
        // every record in its frame
        CHECK(length <= (uint32_t)(end - q));
        if (length > (uint32_t)(end - q)) {
            break;
        }
        if (tag == BB3_RECORD_TAG_FIRMWARE_INFO) {
            CHECK_EQ(length, sizeof(bb3_firmware_info_t));
            result.firmwareInfo = true;
        } else if (tag == BB3_RECORD_TAG_ASSETS) {
            CHECK(length > sizeof(bb3_assets_chunk_header_t));
            const uint8_t *r = q;
            result.chunk = get<bb3_assets_chunk_header_t>(r);
            result.data.assign(r, q + length);
            result.chunks++;
        } else {
            result.otherRecords++;
        }
        q += length;
    }
    return result;
}

// The one INT32 of the response, -1 if the response is something else.
int32_t queryInt(uint16_t command) {
    Response response = query(command);
    if (!response.received || !response.errors.empty() || response.ints.size() != 1) {
        return -1;
    }
    return response.ints[0];
}

// The commands of the module of module_runtime_handler_results, with the
// handlers in testDispatch.
enum {
    TEST_COMMAND_FILL,        // INT32 items until the response is full
    TEST_COMMAND_ERROR,       // BB3_SCPI_RESULT_ERROR without an error
    TEST_COMMAND_PUSHED,      // bb3_scpi_error
    TEST_COMMAND_CHECK_ERROR, // bb3_scpi_check_error with 0, then with an error
    TEST_COMMAND_UNKNOWN
};

// what the handlers got from the runtime
std::vector<bb3_scpi_result_t> fillResults;
bb3_scpi_result_t checkErrorZero;
int resetCount;

bb3_scpi_result_t testDispatch(bb3_scpi_req_t *req, bb3_scpi_command_t *command) {
    switch (command->id) {
    case TEST_COMMAND_FILL:
        fillResults.clear();
        for (int32_t i = 0; i < 1000; i++) {
            fillResults.push_back(bb3_scpi_result_int32(req, i));
            if (fillResults.back() != BB3_SCPI_RESULT_OK) {
                break;
            }
        }
        return fillResults.back();
    case TEST_COMMAND_ERROR:
        return BB3_SCPI_RESULT_ERROR;
    case TEST_COMMAND_PUSHED:
        return bb3_scpi_error(req, BB3_SCPI_ERROR_SETTINGS_CONFLICT);
    case TEST_COMMAND_CHECK_ERROR:
        checkErrorZero = bb3_scpi_check_error(req, 0);
        return bb3_scpi_check_error(req, BB3_SCPI_ERROR_DATA_OUT_OF_RANGE);
    }
    return BB3_SCPI_RESULT_UNKNOWN_COMMAND;
}

void onReset() {
    resetCount++;
}

// The one error of the response, 0 if the response has another number of
// errors.
int16_t queryError(uint16_t command) {
    Response response = query(command);
    return response.errors.size() == 1 ? response.errors[0] : 0;
}

// A received command for bb3_scpi_read_params, its parameters as BB3+ sends
// them.
struct Params {
    bb3_scpi_command_t command;
    std::vector<uint8_t> data;

    explicit Params(uint8_t numSuffixes) {
        memset(&command, 0, sizeof(command));
        command.num_suffixes = numSuffixes;
    }

    void put(const void *value, size_t length) {
        const uint8_t *p = (const uint8_t *)value;
        data.insert(data.end(), p, p + length);
    }

    Params &none() {
        data.push_back(BB3_SCPI_WIRE_TYPE_NONE);
        command.num_params++;
        return *this;
    }

    Params &number(double value) {
        data.push_back(BB3_SCPI_WIRE_TYPE_NUMBER);
        data.push_back(BB3_SCPI_NUMBER_VALUE);
        put(&value, sizeof(value));
        command.num_params++;
        return *this;
    }

    Params &int32(int32_t value) {
        data.push_back(BB3_SCPI_WIRE_TYPE_INT32);
        put(&value, sizeof(value));
        command.num_params++;
        return *this;
    }

    Params &string(const char *value) {
        uint16_t length = (uint16_t)strlen(value);
        data.push_back(BB3_SCPI_WIRE_TYPE_STRING);
        put(&length, sizeof(length));
        put(value, length);
        command.num_params++;
        return *this;
    }

    Params &int32List(int32_t a, int32_t b) {
        uint16_t count = 2;
        data.push_back(BB3_SCPI_WIRE_TYPE_LIST);
        put(&count, sizeof(count));
        data.push_back(BB3_SCPI_WIRE_TYPE_INT32);
        put(&a, sizeof(a));
        data.push_back(BB3_SCPI_WIRE_TYPE_INT32);
        put(&b, sizeof(b));
        command.num_params++;
        return *this;
    }

    bool read(const bb3_scpi_command_def_t &def, const uint16_t *types, bb3_scpi_value_t *values) {
        command.params.p = data.data();
        command.params.end = data.data() + data.size();
        return bb3_scpi_read_params(&command, &def, types, values);
    }
};

} // namespace

TEST(module_runtime_init_accepts) {
    bb3_config_t config = validConfig();
    CHECK(bb3_init(&config));

    // what a module can be without
    config = validConfig();
    config.fields = nullptr;
    config.fields_last = nullptr;
    config.field_defs = nullptr;
    config.field_versions = nullptr;
    config.field_update_ms = nullptr;
    config.num_fields = 0;
    CHECK(bb3_init(&config));

    config = validConfig();
    config.channel_types = nullptr;
    config.status_channels = nullptr;
    config.num_channels = 0;
    config.scpi_max_message_size = BB3_SCPI_RUNTIME_MESSAGE_SIZE(0);
    CHECK(bb3_init(&config));

    config = validConfig();
    config.status_events = nullptr;
    config.status_event_queue_size = 0;
    CHECK(bb3_init(&config));
    // an event is dropped
    bb3_status_push_event(BB3_EVENT_TYPE_INFO, 0, "dropped");
    initLink();
    CHECK_EQ(queryInt(BB3_RUNTIME_COMMAND_STB), 0);
}

TEST(module_runtime_init_refuses) {
    bb3_config_t config = validConfig();

#define CHECK_REFUSED(change)                                                \
    do {                                                                     \
        bb3_config_t c = config;                                             \
        change;                                                              \
        CHECK(!bb3_init(&c));                                                \
    } while (0)

    CHECK_REFUSED(c.callbacks = nullptr);
    CHECK_REFUSED(callbacks.tick_ms = nullptr);
    callbacks.tick_ms = tickMs;
    CHECK_REFUSED(c.firmware_info = nullptr);
    CHECK_REFUSED(c.assets = nullptr);
    CHECK_REFUSED(c.assets_size = 0);

    CHECK_REFUSED(c.fields = nullptr);
    CHECK_REFUSED(c.fields_last = nullptr);
    CHECK_REFUSED(c.field_defs = nullptr);
    CHECK_REFUSED(c.field_versions = nullptr);
    CHECK_REFUSED(c.field_update_ms = nullptr);

    CHECK_REFUSED(c.channel_types = nullptr);
    CHECK_REFUSED(c.status_channels = nullptr);
    CHECK_REFUSED(c.status_events = nullptr);

    CHECK_REFUSED(c.scpi_request = nullptr);
    CHECK_REFUSED(c.scpi_response = nullptr);
    CHECK_REFUSED(c.scpi_max_message_size = SCPI_MESSAGE_SIZE - 1);

#undef CHECK_REFUSED

    CHECK(bb3_init(&config));
}

TEST(module_runtime_no_frames_after_refused_init) {
    uint8_t frame[FRAME_SIZE];

    bb3_config_t config = validConfig();
    CHECK(bb3_init(&config));
    initLink();
    // the fields
    CHECK(buildFrame(frame) > 0);

    config.scpi_request = nullptr;
    CHECK(!bb3_init(&config));
    CHECK_EQ(buildFrame(frame), 0);
    CHECK(!query(BB3_RUNTIME_COMMAND_STB).received);
    CHECK_EQ(buildFrame(frame), 0);

    config = validConfig();
    CHECK(bb3_init(&config));
    initLink();
    CHECK_EQ(queryInt(BB3_RUNTIME_COMMAND_STB), 0);
}

// A field with an update period, also when the 16 bits of the stored time wrap
// around.
TEST(module_runtime_field_update_period) {
    uint8_t frame[FRAME_SIZE];

    bb3_config_t config = validConfig();
    fieldDefs[1].update_period_ms = 100;
    nowMs = 65500;
    CHECK(bb3_init(&config));
    initLink();
    buildFrame(frame);
    uint8_t versionA = fieldVersions[0];
    uint8_t versionB = fieldVersions[1];

    fields.a++;
    fields.b++;
    nowMs = 65599;
    buildFrame(frame);
    CHECK(fieldVersions[0] != versionA);
    CHECK_EQ(fieldVersions[1], versionB);

    nowMs = 65600;
    buildFrame(frame);
    CHECK(fieldVersions[1] != versionB);
    CHECK_EQ(fieldsLast.b, fields.b);

    nowMs = 0;
}

// The assets after a request: the firmware info and the chunk at the offset 0
// in the first frame, then one chunk in each frame, in order, and nothing
// else. Also in the smallest frame.
TEST(module_runtime_assets_chunks) {
    static uint8_t largeAssets[3000];
    for (unsigned i = 0; i < sizeof(largeAssets); i++) {
        largeAssets[i] = (uint8_t)(i * 7 + 1);
    }
    bb3_config_t config = validConfig();
    config.assets = largeAssets;
    config.assets_size = sizeof(largeAssets);
    CHECK(bb3_init(&config));

    const uint32_t frameSizes[] = { BB3_MIN_FRAME_SIZE, FRAME_SIZE };
    for (uint32_t frameSize : frameSizes) {
        initLink();
        requestAssets();

        std::vector<uint8_t> received;
        for (int frames = 0; received.size() < sizeof(largeAssets); frames++) {
            if (frames == 100) {
                FAIL("the assets don't end, frame size %u", (unsigned)frameSize);
                break;
            }
            AssetsFrame frame = buildAssetsFrame(frameSize);
            CHECK_EQ(frame.firmwareInfo, frames == 0);
            CHECK_EQ(frame.chunks, 1);
            CHECK_EQ(frame.otherRecords, 0);
            CHECK_EQ(frame.chunk.total_length, sizeof(largeAssets));
            CHECK_EQ(frame.chunk.offset, received.size());
            if (frame.chunks != 1 || frame.chunk.offset != received.size()) {
                break;
            }
            received.insert(received.end(), frame.data.begin(), frame.data.end());
        }
        CHECK_EQ(received.size(), sizeof(largeAssets));
        CHECK(received.size() == sizeof(largeAssets) && memcmp(received.data(), largeAssets, sizeof(largeAssets)) == 0);

        // then the fields
        AssetsFrame next = buildAssetsFrame(frameSize);
        CHECK_EQ(next.chunks, 0);
        CHECK(next.otherRecords > 0);
    }
}

// A request while the assets are being sent starts them again.
TEST(module_runtime_assets_request_again) {
    static uint8_t largeAssets[3000];
    bb3_config_t config = validConfig();
    config.assets = largeAssets;
    config.assets_size = sizeof(largeAssets);
    CHECK(bb3_init(&config));
    initLink();

    requestAssets();
    CHECK_EQ(buildAssetsFrame(FRAME_SIZE).chunk.offset, 0u);
    CHECK(buildAssetsFrame(FRAME_SIZE).chunk.offset > 0);

    requestAssets();
    AssetsFrame frame = buildAssetsFrame(FRAME_SIZE);
    CHECK(frame.firmwareInfo);
    CHECK_EQ(frame.chunks, 1);
    CHECK_EQ(frame.chunk.offset, 0u);
}

TEST(module_runtime_status_commands) {
    bb3_config_t config = validConfig();
    CHECK(bb3_init(&config));
    initLink();

    Response response = query(BB3_RUNTIME_COMMAND_CHANNEL_CATALOG);
    CHECK(response.errors.empty());
    CHECK_EQ(response.ints.size(), NUM_CHANNELS);
    if (response.ints.size() == NUM_CHANNELS) {
        CHECK_EQ(response.ints[0], BB3_CHANNEL_TYPE_POWER);
        CHECK_EQ(response.ints[1], BB3_CHANNEL_TYPE_DIGITAL_INPUT);
    }

    CHECK_EQ(queryInt(BB3_RUNTIME_COMMAND_STB), 0);

    // a condition of the channel 1, and one event more than the queue takes
    bb3_status_set_ques(1, BB3_QUES_OVP, true);
    bb3_status_set_ques(NUM_CHANNELS, BB3_QUES_OVP, true); // no such channel
    bb3_status_push_event(BB3_EVENT_TYPE_ERROR, 1, "first");
    bb3_status_push_event(BB3_EVENT_TYPE_INFO, BB3_SCPI_NO_CHANNEL, "second");
    bb3_status_push_event(BB3_EVENT_TYPE_INFO, 0, "dropped");
    CHECK_EQ(queryInt(BB3_RUNTIME_COMMAND_STB), BB3_STB_EAV | BB3_STB_QUES);

    // the condition and the event of all the channels
    response = query(BB3_RUNTIME_COMMAND_ISUMMARY);
    CHECK(response.errors.empty());
    CHECK_EQ(response.ints.size(), 4 * NUM_CHANNELS);
    if (response.ints.size() == 4 * NUM_CHANNELS) {
        const int32_t expected[4 * NUM_CHANNELS] = { 0, 0, 0, 0, BB3_QUES_OVP, BB3_QUES_OVP, 0, 0 };
        for (unsigned i = 0; i < 4 * NUM_CHANNELS; i++) {
            CHECK_EQ(response.ints[i], expected[i]);
        }
    }

    // reading them cleared the event register and the QUES bit
    CHECK_EQ(queryInt(BB3_RUNTIME_COMMAND_STB), BB3_STB_EAV);
    response = query(BB3_RUNTIME_COMMAND_ISUMMARY);
    if (response.ints.size() == 4 * NUM_CHANNELS) {
        CHECK_EQ(response.ints[4], BB3_QUES_OVP);
        CHECK_EQ(response.ints[5], 0);
    } else {
        FAIL("%d items", (int)response.ints.size());
    }

    // an OPER condition sets its bit, clearing a condition is no event
    bb3_status_set_oper(0, BB3_OPER_CV, true);
    CHECK_EQ(queryInt(BB3_RUNTIME_COMMAND_STB), BB3_STB_EAV | BB3_STB_OPER);
    bb3_status_set_ques(1, BB3_QUES_OVP, false);
    response = query(BB3_RUNTIME_COMMAND_ISUMMARY);
    if (response.ints.size() == 4 * NUM_CHANNELS) {
        const int32_t expected[4 * NUM_CHANNELS] = { 0, 0, BB3_OPER_CV, BB3_OPER_CV, 0, 0, 0, 0 };
        for (unsigned i = 0; i < 4 * NUM_CHANNELS; i++) {
            CHECK_EQ(response.ints[i], expected[i]);
        }
    } else {
        FAIL("%d items", (int)response.ints.size());
    }

    // the events, the oldest first
    response = query(BB3_RUNTIME_COMMAND_EVENT_NEXT);
    CHECK_EQ(response.ints.size(), 2);
    if (response.ints.size() == 2) {
        CHECK_EQ(response.ints[0], BB3_EVENT_TYPE_ERROR);
        CHECK_EQ(response.ints[1], 1);
    }
    CHECK(response.text == "first");

    response = query(BB3_RUNTIME_COMMAND_EVENT_NEXT);
    if (response.ints.size() == 2) {
        CHECK_EQ(response.ints[0], BB3_EVENT_TYPE_INFO);
        CHECK_EQ(response.ints[1], BB3_SCPI_NO_CHANNEL);
    } else {
        FAIL("%d items", (int)response.ints.size());
    }
    CHECK(response.text == "second");

    CHECK_EQ(queryInt(BB3_RUNTIME_COMMAND_STB), 0);
    response = query(BB3_RUNTIME_COMMAND_EVENT_NEXT);
    if (response.ints.size() == 2) {
        CHECK_EQ(response.ints[0], BB3_EVENT_TYPE_NONE);
        CHECK_EQ(response.ints[1], BB3_SCPI_NO_CHANNEL);
    } else {
        FAIL("%d items", (int)response.ints.size());
    }
    CHECK(response.text.empty());

    // the queue has room again
    bb3_status_push_event(BB3_EVENT_TYPE_WARNING, 0, "third");
    CHECK_EQ(queryInt(BB3_RUNTIME_COMMAND_STB), BB3_STB_EAV);

    // *RST clears the queue, the conditions stay
    response = query(BB3_RUNTIME_COMMAND_RST);
    CHECK(response.received);
    CHECK(response.errors.empty());
    CHECK_EQ(queryInt(BB3_RUNTIME_COMMAND_STB), 0);
    response = query(BB3_RUNTIME_COMMAND_ISUMMARY);
    if (response.ints.size() == 4 * NUM_CHANNELS) {
        CHECK_EQ(response.ints[2], BB3_OPER_CV);
    } else {
        FAIL("%d items", (int)response.ints.size());
    }

    // a module without a serial number
    response = query(BB3_RUNTIME_COMMAND_SNO);
    CHECK_EQ(response.errors.size(), 1);
    if (response.errors.size() == 1) {
        CHECK_EQ(response.errors[0], BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
}

TEST(module_runtime_handler_results) {
    bb3_config_t config = validConfig();
    config.scpi_dispatch = testDispatch;
    callbacks.on_reset = onReset;
    CHECK(bb3_init(&config));
    initLink();

    // the items of a response return OK until it is full, then ERROR: BB3+
    // gets BB3_SCPI_ERROR_TOO_MUCH_DATA and no items
    Response response = query(TEST_COMMAND_FILL);
    CHECK(fillResults.size() > 1);
    for (size_t i = 0; i + 1 < fillResults.size(); i++) {
        CHECK_EQ(fillResults[i], BB3_SCPI_RESULT_OK);
    }
    CHECK_EQ(fillResults.back(), BB3_SCPI_RESULT_ERROR);
    CHECK(response.ints.empty());
    CHECK_EQ(response.errors.size(), 1);
    if (response.errors.size() == 1) {
        CHECK_EQ(response.errors[0], BB3_SCPI_ERROR_TOO_MUCH_DATA);
    }

    // a failed handler without an error of its own
    CHECK_EQ(queryError(TEST_COMMAND_ERROR), BB3_SCPI_ERROR_EXECUTION_ERROR);
    CHECK_EQ(queryError(TEST_COMMAND_PUSHED), BB3_SCPI_ERROR_SETTINGS_CONFLICT);
    CHECK_EQ(queryError(TEST_COMMAND_CHECK_ERROR), BB3_SCPI_ERROR_DATA_OUT_OF_RANGE);
    CHECK_EQ(checkErrorZero, BB3_SCPI_RESULT_OK);
    CHECK_EQ(queryError(TEST_COMMAND_UNKNOWN), BB3_SCPI_ERROR_UNDEFINED_HEADER);

    // *RST calls on_reset
    resetCount = 0;
    response = query(BB3_RUNTIME_COMMAND_RST);
    CHECK(response.errors.empty());
    CHECK_EQ(resetCount, 1);
}

TEST(module_runtime_read_params) {
    const uint16_t types[] = {
        BB3_SCPI_PARAM(NUMBER),
        BB3_SCPI_PARAM(INT32) | BB3_SCPI_PARAM(STRING),
        BB3_SCPI_PARAM(INT32) | BB3_SCPI_PARAM_OPTIONAL,
        BB3_SCPI_PARAM(LIST) | BB3_SCPI_PARAM_OPTIONAL,
        BB3_SCPI_PARAM_ANY,
    };
    // a suffix; NUMBER; INT32 or STRING; INT32, optional
    const bb3_scpi_command_def_t def = { 1, 3, 0 };
    // a list, optional; any type but a list
    const bb3_scpi_command_def_t listDef = { 0, 2, 3 };
    bb3_scpi_value_t values[3];

    CHECK(Params(1).number(1.5).string("ab").int32(7).read(def, types, values));
    CHECK_EQ(values[0].type, BB3_SCPI_WIRE_TYPE_NUMBER);
    CHECK(values[0].value.number.value == 1.5);
    CHECK_EQ(values[1].type, BB3_SCPI_WIRE_TYPE_STRING);
    CHECK_EQ(values[1].value.string.length, 2);
    CHECK_EQ(values[2].type, BB3_SCPI_WIRE_TYPE_INT32);
    CHECK_EQ(values[2].value.int32, 7);

    // an optional parameter not sent, or sent as NONE
    CHECK(Params(1).number(1.5).int32(3).read(def, types, values));
    CHECK_EQ(values[1].value.int32, 3);
    CHECK(BB3_SCPI_OPTIONAL(values[2], int32) == NULL);
    CHECK(Params(1).number(1.5).int32(3).none().read(def, types, values));
    CHECK(BB3_SCPI_OPTIONAL(values[2], int32) == NULL);

    // more parameters than the command has: the rest is not read
    CHECK(Params(1).number(1.5).int32(3).int32(4).string("x").read(def, types, values));

    // the number of suffixes, a required parameter missing or of another type
    CHECK(!Params(0).number(1.5).int32(3).read(def, types, values));
    CHECK(!Params(1).number(1.5).read(def, types, values));
    CHECK(!Params(1).number(1.5).none().read(def, types, values));
    CHECK(!Params(1).int32(1).int32(3).read(def, types, values));
    CHECK(!Params(1).number(1.5).number(3).read(def, types, values));

    // a parameter cut off
    Params cut(1);
    cut.number(1.5).int32(3);
    cut.data.pop_back();
    CHECK(!cut.read(def, types, values));

    // an optional list not sent is empty
    CHECK(Params(0).read(listDef, types, values));
    CHECK_EQ(values[0].type, BB3_SCPI_WIRE_TYPE_NONE);
    CHECK_EQ(values[0].value.list.count, 0);
    CHECK(values[0].value.list.data == NULL);
    // the values point into the parameters
    Params list(0);
    list.int32List(1, 2).string("x");
    CHECK(list.read(listDef, types, values));
    CHECK_EQ(values[0].type, BB3_SCPI_WIRE_TYPE_LIST);
    CHECK_EQ(values[0].value.list.count, 2);
    bb3_scpi_value_t element;
    CHECK(bb3_scpi_list_get(&values[0].value.list, 1, &element));
    CHECK_EQ(element.value.int32, 2);
    CHECK_EQ(values[1].type, BB3_SCPI_WIRE_TYPE_STRING);

    // ANY is any type but a list, a list only where the command has one
    CHECK(Params(0).none().int32(5).read(listDef, types, values));
    CHECK(Params(0).none().none().read(listDef, types, values));
    CHECK(!Params(0).none().int32List(1, 2).read(listDef, types, values));
    CHECK(!Params(1).int32List(1, 2).int32(3).read(def, types, values));
}
