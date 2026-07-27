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
    // MEASure:DIGital[:BYTE]?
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

    return scpi_cmd_measureDigitalByteQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_1(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SOURce:DIGital:DATA[:BYTE]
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

    return scpi_cmd_sourceDigitalDataByte(req, req->local_channel, v0.value.int32);
}

static int dib_scpi_dispatch_2(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SOURce:DIGital:DATA[:BYTE]?
    if (num_suffixes != 0) {
        return DIB_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceDigitalDataByteQ(req, req->local_channel);
}

static int dib_scpi_dispatch_3(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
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

static int dib_scpi_dispatch_4(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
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

static int dib_scpi_dispatch_5(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SENSe:FUNCtion[:ON]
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

    return scpi_cmd_senseFunctionOn(req, v0.value.choice, v1.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.channel_list);
}

static int dib_scpi_dispatch_6(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SENSe:FUNCtion[:ON]?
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

    return scpi_cmd_senseFunctionOnQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_7(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SENSe:VOLTage[:DC]:RANGe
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
    if (!(v1.type == BB3P_SCPI_WIRE_TYPE_NONE) && v1.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_senseVoltageDcRange(req, v0.value.int32, v1.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.channel_list);
}

static int dib_scpi_dispatch_8(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SENSe:VOLTage[:DC]:RANGe?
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

    return scpi_cmd_senseVoltageDcRangeQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch_9(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SENSe:CURRent[:DC]:RANGe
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
    if (!(v1.type == BB3P_SCPI_WIRE_TYPE_NONE) && v1.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_senseCurrentDcRange(req, v0.value.int32, v1.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.channel_list);
}

static int dib_scpi_dispatch_10(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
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

static int dib_scpi_dispatch_11(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SENSe:AVERage:COUNt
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
    if (!(v1.type == BB3P_SCPI_WIRE_TYPE_NONE) && v1.type != BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return DIB_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_senseAverageCount(req, v0.value.int32, v1.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.channel_list);
}

static int dib_scpi_dispatch_12(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    // SENSe:AVERage:COUNt?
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

    return scpi_cmd_senseAverageCountQ(req, v0.type == BB3P_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int dib_scpi_dispatch(dib_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, dib_scpi_reader_t *reader) {
    switch (req->command_id) {
    case DIB_SCPI_CMD_MEASURE_DIGITAL_BYTE_Q:
        return dib_scpi_dispatch_0(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_DIGITAL_DATA_BYTE:
        return dib_scpi_dispatch_1(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SOURCE_DIGITAL_DATA_BYTE_Q:
        return dib_scpi_dispatch_2(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_MEASURE_SCALAR_VOLTAGE_DC_Q:
        return dib_scpi_dispatch_3(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_MEASURE_SCALAR_CURRENT_DC_Q:
        return dib_scpi_dispatch_4(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SENSE_FUNCTION_ON:
        return dib_scpi_dispatch_5(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SENSE_FUNCTION_ON_Q:
        return dib_scpi_dispatch_6(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SENSE_VOLTAGE_DC_RANGE:
        return dib_scpi_dispatch_7(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SENSE_VOLTAGE_DC_RANGE_Q:
        return dib_scpi_dispatch_8(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SENSE_CURRENT_DC_RANGE:
        return dib_scpi_dispatch_9(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SENSE_CURRENT_DC_RANGE_Q:
        return dib_scpi_dispatch_10(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SENSE_AVERAGE_COUNT:
        return dib_scpi_dispatch_11(req, suffixes, num_suffixes, num_params, reader);
    case DIB_SCPI_CMD_SENSE_AVERAGE_COUNT_Q:
        return dib_scpi_dispatch_12(req, suffixes, num_suffixes, num_params, reader);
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