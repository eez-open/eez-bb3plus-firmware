#include "dib_scpi.h"

#include <string.h>

#define DIB_SCPI_FIELD_HEADER_SIZE (sizeof(uint16_t) + sizeof(uint32_t))

// space before the items in the response buffer for num_errors, errors and
// num_items
#define DIB_SCPI_RESPONSE_HEAD_MAX (1 + 2 * DIB_SCPI_MAX_ERRORS + 2)

#define DIB_SCPI_DECODE_ERROR -2
#define DIB_SCPI_UNKNOWN_COMMAND -3

enum {
    DIB_SCPI_STATE_IDLE,
    DIB_SCPI_STATE_RECEIVING,
    DIB_SCPI_STATE_READY,
    DIB_SCPI_STATE_RESPONDING
};

struct dib_scpi_req {
    uint16_t command_id;
    uint8_t local_channel;
    uint8_t num_errors;
    int16_t errors[DIB_SCPI_MAX_ERRORS];
    uint16_t num_items;
    uint32_t items_length;
    bool overflow;
};

typedef struct {
    const uint8_t *p;
    const uint8_t *end;
} dib_scpi_reader_t;

static volatile uint8_t g_dib_scpi_state;
static uint16_t g_dib_scpi_request_id;
static uint32_t g_dib_scpi_request_length;
static uint32_t g_dib_scpi_request_received;
static uint8_t g_dib_scpi_request[DIB_SCPI_MAX_MESSAGE_SIZE];

static uint8_t g_dib_scpi_response[DIB_SCPI_RESPONSE_HEAD_MAX + DIB_SCPI_MAX_MESSAGE_SIZE];
static uint32_t g_dib_scpi_response_start;
static uint32_t g_dib_scpi_response_length;
static uint32_t g_dib_scpi_response_sent;

static dib_scpi_req_t g_dib_scpi_req;

////////////////////////////////////////////////////////////////////////////////

static bool dib_scpi_read(dib_scpi_reader_t *reader, void *dst, uint32_t length) {
    if ((uint32_t)(reader->end - reader->p) < length) {
        return false;
    }
    memcpy(dst, reader->p, length);
    reader->p += length;
    return true;
}

static bool dib_scpi_skip(dib_scpi_reader_t *reader, uint32_t length) {
    if ((uint32_t)(reader->end - reader->p) < length) {
        return false;
    }
    reader->p += length;
    return true;
}

static bool dib_scpi_read_u8(dib_scpi_reader_t *reader, uint8_t *value) {
    return dib_scpi_read(reader, value, sizeof(uint8_t));
}

static bool dib_scpi_read_param(dib_scpi_reader_t *reader, dib_scpi_value_t *value, bool allowList) {
    if (!dib_scpi_read_u8(reader, &value->type)) {
        return false;
    }

    switch (value->type) {
    case BB3P_SCPI_WIRE_TYPE_NONE:
        return true;

    case BB3P_SCPI_WIRE_TYPE_INT32:
        return dib_scpi_read(reader, &value->value.int32, sizeof(int32_t));

    case BB3P_SCPI_WIRE_TYPE_CHOICE:
        return dib_scpi_read(reader, &value->value.choice, sizeof(int32_t));

    case BB3P_SCPI_WIRE_TYPE_NUMBER:
        return dib_scpi_read_u8(reader, &value->value.number.special) &&
            dib_scpi_read(reader, &value->value.number.value, sizeof(double));

    case BB3P_SCPI_WIRE_TYPE_BOOL: {
        uint8_t b;
        if (!dib_scpi_read_u8(reader, &b)) {
            return false;
        }
        value->value.boolean = b != 0;
        return true;
    }

    case BB3P_SCPI_WIRE_TYPE_STRING:
    case BB3P_SCPI_WIRE_TYPE_RAW:
        if (!dib_scpi_read(reader, &value->value.string.length, sizeof(uint16_t))) {
            return false;
        }
        value->value.string.data = (const char *)reader->p;
        return dib_scpi_skip(reader, value->value.string.length);

    case BB3P_SCPI_WIRE_TYPE_BLOCK:
        if (!dib_scpi_read(reader, &value->value.block.length, sizeof(uint32_t))) {
            return false;
        }
        value->value.block.data = reader->p;
        return dib_scpi_skip(reader, value->value.block.length);

    case BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST:
        if (!dib_scpi_read_u8(reader, &value->value.channel_list.count)) {
            return false;
        }
        value->value.channel_list.channels = reader->p;
        return dib_scpi_skip(reader, value->value.channel_list.count);

    case BB3P_SCPI_WIRE_TYPE_LIST: {
        if (!allowList) {
            return false;
        }
        if (!dib_scpi_read(reader, &value->value.list.count, sizeof(uint16_t))) {
            return false;
        }
        const uint8_t *data = reader->p;
        for (uint16_t i = 0; i < value->value.list.count; i++) {
            dib_scpi_value_t element;
            if (!dib_scpi_read_param(reader, &element, false)) {
                return false;
            }
        }
        value->value.list.data = data;
        value->value.list.length = (uint32_t)(reader->p - data);
        return true;
    }
    }

    return false;
}

bool dib_scpi_list_get(const dib_scpi_list_t *list, uint16_t index, dib_scpi_value_t *value) {
    if (index >= list->count) {
        return false;
    }
    dib_scpi_reader_t reader = { list->data, list->data + list->length };
    for (uint16_t i = 0; i <= index; i++) {
        if (!dib_scpi_read_param(&reader, value, false)) {
            return false;
        }
    }
    return true;
}

uint16_t dib_scpi_command_id(const dib_scpi_req_t *req) {
    return req->command_id;
}

void dib_scpi_error_push(dib_scpi_req_t *req, int16_t error) {
    if (req->num_errors < DIB_SCPI_MAX_ERRORS) {
        req->errors[req->num_errors++] = error;
    }
}

static bool dib_scpi_result(dib_scpi_req_t *req, uint8_t type, const void *value1, uint32_t length1, const void *value2, uint32_t length2) {
    uint32_t length = 1 + length1 + length2;
    if (req->overflow || req->items_length + length > DIB_SCPI_MAX_MESSAGE_SIZE - DIB_SCPI_RESPONSE_HEAD_MAX) {
        req->overflow = true;
        return false;
    }
    uint8_t *p = g_dib_scpi_response + DIB_SCPI_RESPONSE_HEAD_MAX + req->items_length;
    *p++ = type;
    if (length1) {
        memcpy(p, value1, length1);
        p += length1;
    }
    if (length2) {
        memcpy(p, value2, length2);
    }
    req->items_length += length;
    req->num_items++;
    return true;
}

bool dib_scpi_result_int32(dib_scpi_req_t *req, int32_t value) {
    return dib_scpi_result(req, BB3P_SCPI_WIRE_TYPE_INT32, &value, sizeof(value), 0, 0);
}

bool dib_scpi_result_number(dib_scpi_req_t *req, double value) {
    uint8_t special = BB3P_SCPI_NUMBER_VALUE;
    return dib_scpi_result(req, BB3P_SCPI_WIRE_TYPE_NUMBER, &special, sizeof(special), &value, sizeof(value));
}

bool dib_scpi_result_bool(dib_scpi_req_t *req, bool value) {
    uint8_t b = value ? 1 : 0;
    return dib_scpi_result(req, BB3P_SCPI_WIRE_TYPE_BOOL, &b, sizeof(b), 0, 0);
}

bool dib_scpi_result_choice(dib_scpi_req_t *req, int32_t value) {
    return dib_scpi_result(req, BB3P_SCPI_WIRE_TYPE_CHOICE, &value, sizeof(value), 0, 0);
}

bool dib_scpi_result_text(dib_scpi_req_t *req, const char *text, uint16_t length) {
    return dib_scpi_result(req, BB3P_SCPI_WIRE_TYPE_STRING, &length, sizeof(length), text, length);
}

bool dib_scpi_result_raw(dib_scpi_req_t *req, const char *text, uint16_t length) {
    return dib_scpi_result(req, BB3P_SCPI_WIRE_TYPE_RAW, &length, sizeof(length), text, length);
}

bool dib_scpi_result_block(dib_scpi_req_t *req, const void *data, uint32_t length) {
    return dib_scpi_result(req, BB3P_SCPI_WIRE_TYPE_BLOCK, &length, sizeof(length), data, length);
}

////////////////////////////////////////////////////////////////////////////////
// Dispatch table

static int dib_scpi_dispatch_0(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLevelImmediateAmplitude(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_1(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLevelImmediateAmplitudeQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_2(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLevelImmediateAmplitude(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_3(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLevelImmediateAmplitudeQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_4(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage[:LEVel][:IMMediate]:STEP[:INCRement]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLevelImmediateStepIncrement(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_5(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage[:LEVel][:IMMediate]:STEP[:INCRement]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLevelImmediateStepIncrementQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_6(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent[:LEVel][:IMMediate]:STEP[:INCRement]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLevelImmediateStepIncrement(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_7(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent[:LEVel][:IMMediate]:STEP[:INCRement]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLevelImmediateStepIncrementQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_8(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:LIMit[:POSitive][:IMMediate][:AMPLitude]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLimitPositiveImmediateAmplitude(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_9(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:LIMit[:POSitive][:IMMediate][:AMPLitude]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLimitPositiveImmediateAmplitudeQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_10(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:LIMit[:POSitive][:IMMediate][:AMPLitude]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLimitPositiveImmediateAmplitude(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_11(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:LIMit[:POSitive][:IMMediate][:AMPLitude]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLimitPositiveImmediateAmplitudeQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_12(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:POWer:LIMit
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourcePowerLimit(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_13(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:POWer:LIMit?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourcePowerLimitQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_14(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:SENSe[:SOURce]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_CHOICE) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageSenseSource(req, req->local_channel, v0.value.choice);
}

static int dib_scpi_dispatch_15(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:SENSe[:SOURce]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageSenseSourceQ(req, req->local_channel);
}

static int dib_scpi_dispatch_16(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROGram[:SOURce]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_CHOICE) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageProgramSource(req, req->local_channel, v0.value.choice);
}

static int dib_scpi_dispatch_17(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROGram[:SOURce]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageProgramSourceQ(req, req->local_channel);
}

static int dib_scpi_dispatch_18(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection[:LEVel]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageProtectionLevel(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_19(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection[:LEVel]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageProtectionLevelQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_20(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection:DELay[:TIME]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageProtectionDelayTime(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_21(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection:DELay[:TIME]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageProtectionDelayTimeQ(req, req->local_channel);
}

static int dib_scpi_dispatch_22(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection:STATe
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_BOOL) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageProtectionState(req, req->local_channel, v0.value.boolean);
}

static int dib_scpi_dispatch_23(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection:STATe?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageProtectionStateQ(req, req->local_channel);
}

static int dib_scpi_dispatch_24(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection:TRIPped?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageProtectionTrippedQ(req, req->local_channel);
}

static int dib_scpi_dispatch_25(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection:TYPE
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_CHOICE) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageProtectionType(req, req->local_channel, v0.value.choice);
}

static int dib_scpi_dispatch_26(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection:TYPE?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageProtectionTypeQ(req, req->local_channel);
}

static int dib_scpi_dispatch_27(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:PROTection:DELay[:TIME]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentProtectionDelayTime(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_28(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:PROTection:DELay[:TIME]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceCurrentProtectionDelayTimeQ(req, req->local_channel);
}

static int dib_scpi_dispatch_29(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:PROTection:STATe
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_BOOL) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentProtectionState(req, req->local_channel, v0.value.boolean);
}

static int dib_scpi_dispatch_30(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:PROTection:STATe?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceCurrentProtectionStateQ(req, req->local_channel);
}

static int dib_scpi_dispatch_31(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:PROTection:TRIPped?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceCurrentProtectionTrippedQ(req, req->local_channel);
}

static int dib_scpi_dispatch_32(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:POWer:PROTection[:LEVel]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourcePowerProtectionLevel(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_33(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:POWer:PROTection[:LEVel]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourcePowerProtectionLevelQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_34(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:POWer:PROTection:DELay[:TIME]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourcePowerProtectionDelayTime(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_35(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:POWer:PROTection:DELay[:TIME]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourcePowerProtectionDelayTimeQ(req, req->local_channel);
}

static int dib_scpi_dispatch_36(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:POWer:PROTection:STATe
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_BOOL) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourcePowerProtectionState(req, req->local_channel, v0.value.boolean);
}

static int dib_scpi_dispatch_37(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:POWer:PROTection:STATe?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourcePowerProtectionStateQ(req, req->local_channel);
}

static int dib_scpi_dispatch_38(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:POWer:PROTection:TRIPped?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourcePowerProtectionTrippedQ(req, req->local_channel);
}

static int dib_scpi_dispatch_39(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // OUTPut[:STATe]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_BOOL) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v1.type == BB3P_SCPI_WIRE_TYPE_NONE) && v1.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputState(req, v0.value.boolean, v1.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.channel_list);
}

static int dib_scpi_dispatch_40(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // OUTPut[:STATe]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputStateQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_41(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // OUTPut:MODE?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputModeQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_42(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // OUTPut:PROTection:CLEar
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputProtectionClear(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_43(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // APPLy
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v1.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v2 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 2 && !dib_scpi_read_param(reader, &v2, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v2.type == BB3P_SCPI_WIRE_TYPE_NONE) && v2.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_apply(req, v0.value.channel_list, v1.value.number, v2.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v2.value.number);
}

static int dib_scpi_dispatch_44(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // APPLy?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v1.type == BB3P_SCPI_WIRE_TYPE_NONE) && v1.type != BB3P_SCPI_WIRE_TYPE_CHOICE) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_applyQ(req, v0.value.channel_list, v1.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.choice);
}

static int dib_scpi_dispatch_45(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // MEASure[:SCALar][:VOLTage][:DC]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_measureScalarVoltageDcQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_46(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // MEASure[:SCALar]:CURRent[:DC]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_measureScalarCurrentDcQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_47(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // MEASure[:SCALar]:POWer[:DC]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_measureScalarPowerDcQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_48(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SENSe:CURRent[:DC]:RANGe
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER && v0.type != BB3P_SCPI_WIRE_TYPE_CHOICE) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v1.type == BB3P_SCPI_WIRE_TYPE_NONE) && v1.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_senseCurrentDcRange(req, &v0, v1.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.channel_list);
}

static int dib_scpi_dispatch_49(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SENSe:CURRent[:DC]:RANGe?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_senseCurrentDcRangeQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_50(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // MEASure[:SCALar]:TEMPerature[:DC]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_measureScalarTemperatureDcQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_51(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:MODE
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_CHOICE) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageMode(req, req->local_channel, v0.value.choice);
}

static int dib_scpi_dispatch_52(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:MODE?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageModeQ(req, req->local_channel);
}

static int dib_scpi_dispatch_53(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage[:LEVel]:TRIGgered[:AMPLitude]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLevelTriggeredAmplitude(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_54(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage[:LEVel]:TRIGgered[:AMPLitude]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLevelTriggeredAmplitudeQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_55(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:RAMP:DURation
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageRampDuration(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_56(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:RAMP:DURation?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageRampDurationQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_57(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:SHAPe
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_CHOICE) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionShape(req, req->local_channel, v0.value.choice);
}

static int dib_scpi_dispatch_58(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:SHAPe?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageFunctionShapeQ(req, req->local_channel);
}

static int dib_scpi_dispatch_59(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:FREQuency
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionFrequency(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_60(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:FREQuency?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionFrequencyQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_61(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:PHASeshift
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionPhaseshift(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_62(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:PHASeshift?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionPhaseshiftQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_63(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:AMPLitude
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionAmplitude(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_64(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:AMPLitude?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionAmplitudeQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_65(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:OFFSet
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionOffset(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_66(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:OFFSet?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionOffsetQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_67(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:DUTY
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionDuty(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_68(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:DUTY?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionDutyQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_69(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:MODE
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_CHOICE) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentMode(req, req->local_channel, v0.value.choice);
}

static int dib_scpi_dispatch_70(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:MODE?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceCurrentModeQ(req, req->local_channel);
}

static int dib_scpi_dispatch_71(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent[:LEVel]:TRIGgered[:AMPLitude]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLevelTriggeredAmplitude(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_72(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent[:LEVel]:TRIGgered[:AMPLitude]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLevelTriggeredAmplitudeQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_73(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:RAMP:DURation
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentRampDuration(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_74(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:RAMP:DURation?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentRampDurationQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_75(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:SHAPe
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_CHOICE) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionShape(req, req->local_channel, v0.value.choice);
}

static int dib_scpi_dispatch_76(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:SHAPe?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceCurrentFunctionShapeQ(req, req->local_channel);
}

static int dib_scpi_dispatch_77(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:FREQuency
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionFrequency(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_78(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:FREQuency?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionFrequencyQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_79(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:PHASeshift
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionPhaseshift(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_80(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:PHASeshift?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionPhaseshiftQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_81(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:AMPLitude
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionAmplitude(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_82(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:AMPLitude?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionAmplitudeQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_83(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:OFFSet
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionOffset(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_84(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:OFFSet?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionOffsetQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_85(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:DUTY
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionDuty(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_86(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:DUTY?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionDutyQ(req, req->local_channel, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int dib_scpi_dispatch_87(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // OUTPut[:STATe]:TRIGgered
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_BOOL) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v1.type == BB3P_SCPI_WIRE_TYPE_NONE) && v1.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputStateTriggered(req, v0.value.boolean, v1.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.channel_list);
}

static int dib_scpi_dispatch_88(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // OUTPut[:STATe]:TRIGgered?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputStateTriggeredQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_89(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // OUTPut:DELay:DURation
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v1.type == BB3P_SCPI_WIRE_TYPE_NONE) && v1.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputDelayDuration(req, v0.value.number, v1.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.channel_list);
}

static int dib_scpi_dispatch_90(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // OUTPut:DELay:DURation?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v1.type == BB3P_SCPI_WIRE_TYPE_NONE) && v1.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputDelayDurationQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list, v1.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.number);
}

static int dib_scpi_dispatch_91(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // TRIGger[:SEQuence]:EXIT:CONDition
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_CHOICE) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v1.type == BB3P_SCPI_WIRE_TYPE_NONE) && v1.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_triggerSequenceExitCondition(req, v0.value.choice, v1.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.channel_list);
}

static int dib_scpi_dispatch_92(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // TRIGger[:SEQuence]:EXIT:CONDition?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_triggerSequenceExitConditionQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_93(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:LIST:BUFFer:CAPability?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceListBufferCapabilityQ(req, req->local_channel);
}

static int dib_scpi_dispatch_94(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:LIST:BUFFer:DEFine
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_INT32) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v1.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v2 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 2 && !dib_scpi_read_param(reader, &v2, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v2.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v3 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 3 && !dib_scpi_read_param(reader, &v3, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v3.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v4 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 4 && !dib_scpi_read_param(reader, &v4, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v4.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v5 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 5 && !dib_scpi_read_param(reader, &v5, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v5.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v6 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 6 && !dib_scpi_read_param(reader, &v6, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v6.type == BB3P_SCPI_WIRE_TYPE_NONE) && v6.type != BB3P_SCPI_WIRE_TYPE_INT32) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceListBufferDefine(req, req->local_channel, v0.value.int32, v1.value.number, v2.value.number, v3.value.number, v4.value.number, v5.value.number, v6.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v6.value.int32);
}

static int dib_scpi_dispatch_95(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:LIST:BUFFer:DATA
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_INT32) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v1.type != BB3P_SCPI_WIRE_TYPE_BLOCK) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceListBufferData(req, req->local_channel, v0.value.int32, v1.value.block);
}

static int dib_scpi_dispatch_96(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // [SOURce#]:LIST:BUFFer:STATe?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceListBufferStateQ(req, req->local_channel);
}

static int dib_scpi_dispatch_97(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SYSTem:CHANnel:FUNCtion[:CATalog]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_systemChannelFunctionCatalogQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_98(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // CALibration[:MODE]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_BOOL) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationMode(req, req->local_channel, v0.value.boolean);
}

static int dib_scpi_dispatch_99(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // CALibration[:MODE]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_calibrationModeQ(req, req->local_channel);
}

static int dib_scpi_dispatch_100(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // CALibration:VOLTage:LEVel
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_INT32) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v1.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationVoltageLevel(req, req->local_channel, v0.value.int32, v1.value.number);
}

static int dib_scpi_dispatch_101(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // CALibration:VOLTage[:DATA]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationVoltageData(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_102(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // CALibration:CURRent:LEVel
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_INT32) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v1.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationCurrentLevel(req, req->local_channel, v0.value.int32, v1.value.number);
}

static int dib_scpi_dispatch_103(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // CALibration:CURRent[:DATA]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_NUMBER) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationCurrentData(req, req->local_channel, v0.value.number);
}

static int dib_scpi_dispatch_104(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // CALibration:CURRent:RANGe
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_CHOICE) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationCurrentRange(req, req->local_channel, v0.value.choice);
}

static int dib_scpi_dispatch_105(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // CALibration:REMark
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_STRING) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationRemark(req, req->local_channel, v0.value.string);
}

static int dib_scpi_dispatch_106(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // CALibration:REMark?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_calibrationRemarkQ(req, req->local_channel);
}

static int dib_scpi_dispatch_107(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // CALibration:SAVE
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_calibrationSave(req, req->local_channel);
}

static int dib_scpi_dispatch_108(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // CALibration:STATe
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_BOOL) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationState(req, req->local_channel, v0.value.boolean);
}

static int dib_scpi_dispatch_109(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // CALibration:STATe?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_calibrationStateQ(req, req->local_channel);
}

static int dib_scpi_dispatch_110(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // CALibration:CLEar
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationClear(req, req->local_channel);
}

static int dib_scpi_dispatch_111(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // DIAGnostic[:INFOrmation]:CALibration?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_diagnosticInformationCalibrationQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_112(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // DIAGnostic[:INFOrmation]:ADC?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3P_SCPI_WIRE_TYPE_NONE) && v0.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_diagnosticInformationAdcQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_113(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SYSTem:CHANnel:CATalog?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_systemChannelCatalogQ(req, req->local_channel);
}

static int dib_scpi_dispatch_114(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // *STB?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_coreStbQ(req, req->local_channel);
}

static int dib_scpi_dispatch_115(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // STATus:INSTrument:ISUMmary?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_statusInstrumentIsummaryQ(req, req->local_channel);
}

static int dib_scpi_dispatch_116(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SYSTem:EVENt[:NEXT]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_systemEventNextQ(req, req->local_channel);
}

static int dib_scpi_dispatch_117(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // INITiate[:IMMediate]
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_initiateImmediate(req, req->local_channel);
}

static int dib_scpi_dispatch_118(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // *TRG
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_coreTrg(req, req->local_channel);
}

static int dib_scpi_dispatch_119(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // ABORt
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_abort(req, req->local_channel);
}

static int dib_scpi_dispatch_120(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // TRIGger:STATe?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_triggerStateQ(req, req->local_channel);
}

static int dib_scpi_dispatch_121(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // *RST
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_coreRst(req, req->local_channel);
}

static int dib_scpi_dispatch_122(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SYSTem:DATE
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_INT32) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v1.type != BB3P_SCPI_WIRE_TYPE_INT32) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v2 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 2 && !dib_scpi_read_param(reader, &v2, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v2.type != BB3P_SCPI_WIRE_TYPE_INT32) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_systemDate(req, req->local_channel, v0.value.int32, v1.value.int32, v2.value.int32);
}

static int dib_scpi_dispatch_123(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SYSTem:TIME
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    dib_scpi_value_t v0 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !dib_scpi_read_param(reader, &v0, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3P_SCPI_WIRE_TYPE_INT32) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v1 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !dib_scpi_read_param(reader, &v1, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v1.type != BB3P_SCPI_WIRE_TYPE_INT32) {
        return DIB_SCPI_DECODE_ERROR;
    }

    dib_scpi_value_t v2 = { BB3P_SCPI_WIRE_TYPE_NONE };
    if (num_params > 2 && !dib_scpi_read_param(reader, &v2, false)) {
        return DIB_SCPI_DECODE_ERROR;
    }
    if (v2.type != BB3P_SCPI_WIRE_TYPE_INT32) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_systemTime(req, req->local_channel, v0.value.int32, v1.value.int32, v2.value.int32);
}

static int dib_scpi_dispatch(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    switch (req->command_id) {
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_AMPLITUDE:
        return dib_scpi_dispatch_0(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_AMPLITUDE_Q:
        return dib_scpi_dispatch_1(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_AMPLITUDE:
        return dib_scpi_dispatch_2(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_AMPLITUDE_Q:
        return dib_scpi_dispatch_3(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_STEP_INCREMENT:
        return dib_scpi_dispatch_4(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_STEP_INCREMENT_Q:
        return dib_scpi_dispatch_5(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_STEP_INCREMENT:
        return dib_scpi_dispatch_6(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_STEP_INCREMENT_Q:
        return dib_scpi_dispatch_7(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_LIMIT_POSITIVE_IMMEDIATE_AMPLITUDE:
        return dib_scpi_dispatch_8(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_LIMIT_POSITIVE_IMMEDIATE_AMPLITUDE_Q:
        return dib_scpi_dispatch_9(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_LIMIT_POSITIVE_IMMEDIATE_AMPLITUDE:
        return dib_scpi_dispatch_10(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_LIMIT_POSITIVE_IMMEDIATE_AMPLITUDE_Q:
        return dib_scpi_dispatch_11(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_POWER_LIMIT:
        return dib_scpi_dispatch_12(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_POWER_LIMIT_Q:
        return dib_scpi_dispatch_13(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_SENSE_SOURCE:
        return dib_scpi_dispatch_14(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_SENSE_SOURCE_Q:
        return dib_scpi_dispatch_15(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_PROGRAM_SOURCE:
        return dib_scpi_dispatch_16(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_PROGRAM_SOURCE_Q:
        return dib_scpi_dispatch_17(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_LEVEL:
        return dib_scpi_dispatch_18(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_LEVEL_Q:
        return dib_scpi_dispatch_19(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_DELAY_TIME:
        return dib_scpi_dispatch_20(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_DELAY_TIME_Q:
        return dib_scpi_dispatch_21(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_STATE:
        return dib_scpi_dispatch_22(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_STATE_Q:
        return dib_scpi_dispatch_23(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_TRIPPED_Q:
        return dib_scpi_dispatch_24(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_TYPE:
        return dib_scpi_dispatch_25(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_TYPE_Q:
        return dib_scpi_dispatch_26(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_PROTECTION_DELAY_TIME:
        return dib_scpi_dispatch_27(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_PROTECTION_DELAY_TIME_Q:
        return dib_scpi_dispatch_28(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_PROTECTION_STATE:
        return dib_scpi_dispatch_29(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_PROTECTION_STATE_Q:
        return dib_scpi_dispatch_30(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_PROTECTION_TRIPPED_Q:
        return dib_scpi_dispatch_31(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_POWER_PROTECTION_LEVEL:
        return dib_scpi_dispatch_32(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_POWER_PROTECTION_LEVEL_Q:
        return dib_scpi_dispatch_33(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_POWER_PROTECTION_DELAY_TIME:
        return dib_scpi_dispatch_34(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_POWER_PROTECTION_DELAY_TIME_Q:
        return dib_scpi_dispatch_35(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_POWER_PROTECTION_STATE:
        return dib_scpi_dispatch_36(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_POWER_PROTECTION_STATE_Q:
        return dib_scpi_dispatch_37(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_POWER_PROTECTION_TRIPPED_Q:
        return dib_scpi_dispatch_38(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_OUTPUT_STATE:
        return dib_scpi_dispatch_39(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_OUTPUT_STATE_Q:
        return dib_scpi_dispatch_40(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_OUTPUT_MODE_Q:
        return dib_scpi_dispatch_41(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_OUTPUT_PROTECTION_CLEAR:
        return dib_scpi_dispatch_42(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_APPLY:
        return dib_scpi_dispatch_43(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_APPLY_Q:
        return dib_scpi_dispatch_44(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_MEASURE_SCALAR_VOLTAGE_DC_Q:
        return dib_scpi_dispatch_45(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_MEASURE_SCALAR_CURRENT_DC_Q:
        return dib_scpi_dispatch_46(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_MEASURE_SCALAR_POWER_DC_Q:
        return dib_scpi_dispatch_47(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SENSE_CURRENT_DC_RANGE:
        return dib_scpi_dispatch_48(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SENSE_CURRENT_DC_RANGE_Q:
        return dib_scpi_dispatch_49(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_MEASURE_SCALAR_TEMPERATURE_DC_Q:
        return dib_scpi_dispatch_50(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_MODE:
        return dib_scpi_dispatch_51(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_MODE_Q:
        return dib_scpi_dispatch_52(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_TRIGGERED_AMPLITUDE:
        return dib_scpi_dispatch_53(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_TRIGGERED_AMPLITUDE_Q:
        return dib_scpi_dispatch_54(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_RAMP_DURATION:
        return dib_scpi_dispatch_55(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_RAMP_DURATION_Q:
        return dib_scpi_dispatch_56(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_SHAPE:
        return dib_scpi_dispatch_57(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_SHAPE_Q:
        return dib_scpi_dispatch_58(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_FREQUENCY:
        return dib_scpi_dispatch_59(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_FREQUENCY_Q:
        return dib_scpi_dispatch_60(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_PHASESHIFT:
        return dib_scpi_dispatch_61(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_PHASESHIFT_Q:
        return dib_scpi_dispatch_62(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_AMPLITUDE:
        return dib_scpi_dispatch_63(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_AMPLITUDE_Q:
        return dib_scpi_dispatch_64(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_OFFSET:
        return dib_scpi_dispatch_65(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_OFFSET_Q:
        return dib_scpi_dispatch_66(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_DUTY:
        return dib_scpi_dispatch_67(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_DUTY_Q:
        return dib_scpi_dispatch_68(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_MODE:
        return dib_scpi_dispatch_69(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_MODE_Q:
        return dib_scpi_dispatch_70(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_LEVEL_TRIGGERED_AMPLITUDE:
        return dib_scpi_dispatch_71(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_LEVEL_TRIGGERED_AMPLITUDE_Q:
        return dib_scpi_dispatch_72(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_RAMP_DURATION:
        return dib_scpi_dispatch_73(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_RAMP_DURATION_Q:
        return dib_scpi_dispatch_74(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_SHAPE:
        return dib_scpi_dispatch_75(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_SHAPE_Q:
        return dib_scpi_dispatch_76(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_FREQUENCY:
        return dib_scpi_dispatch_77(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_FREQUENCY_Q:
        return dib_scpi_dispatch_78(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_PHASESHIFT:
        return dib_scpi_dispatch_79(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_PHASESHIFT_Q:
        return dib_scpi_dispatch_80(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_AMPLITUDE:
        return dib_scpi_dispatch_81(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_AMPLITUDE_Q:
        return dib_scpi_dispatch_82(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_OFFSET:
        return dib_scpi_dispatch_83(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_OFFSET_Q:
        return dib_scpi_dispatch_84(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_DUTY:
        return dib_scpi_dispatch_85(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_DUTY_Q:
        return dib_scpi_dispatch_86(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_OUTPUT_STATE_TRIGGERED:
        return dib_scpi_dispatch_87(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_OUTPUT_STATE_TRIGGERED_Q:
        return dib_scpi_dispatch_88(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_OUTPUT_DELAY_DURATION:
        return dib_scpi_dispatch_89(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_OUTPUT_DELAY_DURATION_Q:
        return dib_scpi_dispatch_90(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_TRIGGER_SEQUENCE_EXIT_CONDITION:
        return dib_scpi_dispatch_91(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_TRIGGER_SEQUENCE_EXIT_CONDITION_Q:
        return dib_scpi_dispatch_92(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_LIST_BUFFER_CAPABILITY_Q:
        return dib_scpi_dispatch_93(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_LIST_BUFFER_DEFINE:
        return dib_scpi_dispatch_94(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_LIST_BUFFER_DATA:
        return dib_scpi_dispatch_95(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_LIST_BUFFER_STATE_Q:
        return dib_scpi_dispatch_96(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SYSTEM_CHANNEL_FUNCTION_CATALOG_Q:
        return dib_scpi_dispatch_97(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CALIBRATION_MODE:
        return dib_scpi_dispatch_98(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CALIBRATION_MODE_Q:
        return dib_scpi_dispatch_99(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CALIBRATION_VOLTAGE_LEVEL:
        return dib_scpi_dispatch_100(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CALIBRATION_VOLTAGE_DATA:
        return dib_scpi_dispatch_101(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CALIBRATION_CURRENT_LEVEL:
        return dib_scpi_dispatch_102(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CALIBRATION_CURRENT_DATA:
        return dib_scpi_dispatch_103(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CALIBRATION_CURRENT_RANGE:
        return dib_scpi_dispatch_104(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CALIBRATION_REMARK:
        return dib_scpi_dispatch_105(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CALIBRATION_REMARK_Q:
        return dib_scpi_dispatch_106(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CALIBRATION_SAVE:
        return dib_scpi_dispatch_107(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CALIBRATION_STATE:
        return dib_scpi_dispatch_108(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CALIBRATION_STATE_Q:
        return dib_scpi_dispatch_109(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CALIBRATION_CLEAR:
        return dib_scpi_dispatch_110(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_DIAGNOSTIC_INFORMATION_CALIBRATION_Q:
        return dib_scpi_dispatch_111(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_DIAGNOSTIC_INFORMATION_ADC_Q:
        return dib_scpi_dispatch_112(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SYSTEM_CHANNEL_CATALOG_Q:
        return dib_scpi_dispatch_113(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CORE_STB_Q:
        return dib_scpi_dispatch_114(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_STATUS_INSTRUMENT_ISUMMARY_Q:
        return dib_scpi_dispatch_115(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SYSTEM_EVENT_NEXT_Q:
        return dib_scpi_dispatch_116(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_INITIATE_IMMEDIATE:
        return dib_scpi_dispatch_117(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CORE_TRG:
        return dib_scpi_dispatch_118(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_ABORT:
        return dib_scpi_dispatch_119(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_TRIGGER_STATE_Q:
        return dib_scpi_dispatch_120(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_CORE_RST:
        return dib_scpi_dispatch_121(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SYSTEM_DATE:
        return dib_scpi_dispatch_122(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SYSTEM_TIME:
        return dib_scpi_dispatch_123(req, suffixes, num_suffixes, num_params, reader);
    }
    (void)suffixes;
    (void)num_suffixes;
    (void)num_params;
    (void)reader;
    return DIB_SCPI_UNKNOWN_COMMAND;
}

////////////////////////////////////////////////////////////////////////////////

void dib_scpi_init(void) {
    g_dib_scpi_state = DIB_SCPI_STATE_IDLE;
}

bool dib_scpi_on_field(uint16_t tag, const uint8_t *value, uint32_t length) {
    if (tag != BB3P_FIELD_TAG_SCPI_REQUEST) {
        return false;
    }

    if (length < BB3P_SCPI_CHUNK_HEADER_SIZE) {
        return true;
    }

    uint16_t request_id;
    uint8_t chunk_flags;
    uint32_t total_length;
    uint32_t offset;
    memcpy(&request_id, value, sizeof(request_id));
    chunk_flags = value[2];
    memcpy(&total_length, value + 4, sizeof(total_length));
    memcpy(&offset, value + 8, sizeof(offset));

    const uint8_t *data = value + BB3P_SCPI_CHUNK_HEADER_SIZE;
    uint32_t data_length = length - BB3P_SCPI_CHUNK_HEADER_SIZE;

    if (chunk_flags & BB3P_SCPI_CHUNK_FIRST) {
        if (g_dib_scpi_state == DIB_SCPI_STATE_READY || g_dib_scpi_state == DIB_SCPI_STATE_RESPONDING) {
            // BB3+ sends a new request only after the response, this one
            // is dropped and BB3+ will report a timeout
            return true;
        }
        if (total_length > DIB_SCPI_MAX_MESSAGE_SIZE) {
            g_dib_scpi_state = DIB_SCPI_STATE_IDLE;
            return true;
        }
        g_dib_scpi_request_id = request_id;
        g_dib_scpi_request_length = total_length;
        g_dib_scpi_request_received = 0;
        g_dib_scpi_state = DIB_SCPI_STATE_RECEIVING;
    } else if (g_dib_scpi_state != DIB_SCPI_STATE_RECEIVING || request_id != g_dib_scpi_request_id) {
        return true;
    }

    if (offset != g_dib_scpi_request_received || offset + data_length > g_dib_scpi_request_length) {
        g_dib_scpi_state = DIB_SCPI_STATE_IDLE;
        return true;
    }

    memcpy(g_dib_scpi_request + offset, data, data_length);
    g_dib_scpi_request_received += data_length;

    if (chunk_flags & BB3P_SCPI_CHUNK_LAST) {
        g_dib_scpi_state = g_dib_scpi_request_received == g_dib_scpi_request_length
            ? DIB_SCPI_STATE_READY
            : DIB_SCPI_STATE_IDLE;
    }

    return true;
}

static int dib_scpi_execute(dib_scpi_req_t *req) {
    dib_scpi_reader_t reader = { g_dib_scpi_request, g_dib_scpi_request + g_dib_scpi_request_length };

    uint8_t num_suffixes;
    if (!dib_scpi_read(&reader, &req->command_id, sizeof(uint16_t)) ||
        !dib_scpi_read_u8(&reader, &req->local_channel) ||
        !dib_scpi_read_u8(&reader, &num_suffixes)) {
        return DIB_SCPI_DECODE_ERROR;
    }

    int32_t suffixes[8];
    if (num_suffixes > sizeof(suffixes) / sizeof(suffixes[0])) {
        return DIB_SCPI_DECODE_ERROR;
    }
    for (uint8_t i = 0; i < num_suffixes; i++) {
        if (!dib_scpi_read(&reader, &suffixes[i], sizeof(int32_t))) {
            return DIB_SCPI_DECODE_ERROR;
        }
    }

    uint8_t num_params;
    if (!dib_scpi_read_u8(&reader, &num_params)) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return dib_scpi_dispatch(req, suffixes, num_suffixes, num_params, &reader);
}

void dib_scpi_poll(void) {
    if (g_dib_scpi_state != DIB_SCPI_STATE_READY) {
        return;
    }

    dib_scpi_req_t *req = &g_dib_scpi_req;
    memset(req, 0, sizeof(*req));

    int result = dib_scpi_execute(req);

    if (req->overflow) {
        req->num_items = 0;
        req->items_length = 0;
        dib_scpi_error_push(req, DIB_SCPI_ERROR_TOO_MUCH_DATA);
    } else if (result == DIB_SCPI_UNKNOWN_COMMAND) {
        dib_scpi_error_push(req, DIB_SCPI_ERROR_UNDEFINED_HEADER);
    } else if (result == DIB_SCPI_DECODE_ERROR) {
        dib_scpi_error_push(req, DIB_SCPI_ERROR_DATA_TYPE_ERROR);
    } else if (result != DIB_SCPI_OK && req->num_errors == 0) {
        dib_scpi_error_push(req, DIB_SCPI_ERROR_EXECUTION_ERROR);
    }

    // num_errors, errors and num_items are put just before the items
    uint32_t head_length = 1 + 2 * req->num_errors + 2;
    uint8_t *p = g_dib_scpi_response + DIB_SCPI_RESPONSE_HEAD_MAX - head_length;
    g_dib_scpi_response_start = (uint32_t)(p - g_dib_scpi_response);
    *p++ = req->num_errors;
    memcpy(p, req->errors, 2 * req->num_errors);
    p += 2 * req->num_errors;
    memcpy(p, &req->num_items, sizeof(uint16_t));

    g_dib_scpi_response_length = head_length + req->items_length;
    g_dib_scpi_response_sent = 0;
    g_dib_scpi_state = DIB_SCPI_STATE_RESPONDING;
}

uint32_t dib_scpi_put_response(uint8_t *dst, uint32_t max_length) {
    if (g_dib_scpi_state != DIB_SCPI_STATE_RESPONDING) {
        return 0;
    }

    uint32_t header_length = DIB_SCPI_FIELD_HEADER_SIZE + BB3P_SCPI_CHUNK_HEADER_SIZE;
    if (max_length <= header_length) {
        return 0;
    }

    uint32_t offset = g_dib_scpi_response_sent;
    uint32_t chunk_length = g_dib_scpi_response_length - offset;
    if (chunk_length > max_length - header_length) {
        chunk_length = max_length - header_length;
    }

    uint8_t chunk_flags = 0;
    if (offset == 0) {
        chunk_flags |= BB3P_SCPI_CHUNK_FIRST;
    }
    if (offset + chunk_length == g_dib_scpi_response_length) {
        chunk_flags |= BB3P_SCPI_CHUNK_LAST;
    }

    uint16_t tag = BB3P_FIELD_TAG_SCPI_RESPONSE;
    uint32_t field_length = BB3P_SCPI_CHUNK_HEADER_SIZE + chunk_length;

    uint8_t *p = dst;
    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &field_length, sizeof(field_length));
    p += sizeof(field_length);

    memcpy(p, &g_dib_scpi_request_id, sizeof(uint16_t));
    p[2] = chunk_flags;
    p[3] = 0;
    memcpy(p + 4, &g_dib_scpi_response_length, sizeof(uint32_t));
    memcpy(p + 8, &offset, sizeof(uint32_t));
    p += BB3P_SCPI_CHUNK_HEADER_SIZE;

    memcpy(p, g_dib_scpi_response + g_dib_scpi_response_start + offset, chunk_length);

    g_dib_scpi_response_sent += chunk_length;
    if (chunk_flags & BB3P_SCPI_CHUNK_LAST) {
        g_dib_scpi_state = DIB_SCPI_STATE_IDLE;
    }

    return header_length + chunk_length;
}