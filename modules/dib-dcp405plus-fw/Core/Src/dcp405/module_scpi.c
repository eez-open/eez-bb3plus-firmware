#include "module_scpi.h"

#include <string.h>

#define MODULE_SCPI_FIELD_HEADER_SIZE (sizeof(uint16_t) + sizeof(uint32_t))

// space before the items in the response buffer for num_errors, errors and
// num_items
#define MODULE_SCPI_RESPONSE_HEAD_MAX (1 + 2 * MODULE_SCPI_MAX_ERRORS + 2)

#define MODULE_SCPI_DECODE_ERROR -2
#define MODULE_SCPI_UNKNOWN_COMMAND -3

enum {
    MODULE_SCPI_STATE_IDLE,
    MODULE_SCPI_STATE_RECEIVING,
    MODULE_SCPI_STATE_READY,
    MODULE_SCPI_STATE_RESPONDING
};

struct module_scpi_req {
    uint16_t command_id;
    uint8_t local_channel;
    uint8_t num_errors;
    int16_t errors[MODULE_SCPI_MAX_ERRORS];
    uint16_t num_items;
    uint32_t items_length;
    bool overflow;
};

typedef struct {
    const uint8_t *p;
    const uint8_t *end;
} module_scpi_reader_t;

static volatile uint8_t g_module_scpi_state;
static uint16_t g_module_scpi_request_id;
static uint32_t g_module_scpi_request_length;
static uint32_t g_module_scpi_request_received;
static uint8_t g_module_scpi_request[MODULE_SCPI_MAX_MESSAGE_SIZE];

static uint8_t g_module_scpi_response[MODULE_SCPI_RESPONSE_HEAD_MAX + MODULE_SCPI_MAX_MESSAGE_SIZE];
static uint32_t g_module_scpi_response_start;
static uint32_t g_module_scpi_response_length;
static uint32_t g_module_scpi_response_sent;

static module_scpi_req_t g_module_scpi_req;

////////////////////////////////////////////////////////////////////////////////

static bool module_scpi_read(module_scpi_reader_t *reader, void *dst, uint32_t length) {
    if ((uint32_t)(reader->end - reader->p) < length) {
        return false;
    }
    memcpy(dst, reader->p, length);
    reader->p += length;
    return true;
}

static bool module_scpi_skip(module_scpi_reader_t *reader, uint32_t length) {
    if ((uint32_t)(reader->end - reader->p) < length) {
        return false;
    }
    reader->p += length;
    return true;
}

static bool module_scpi_read_u8(module_scpi_reader_t *reader, uint8_t *value) {
    return module_scpi_read(reader, value, sizeof(uint8_t));
}

static bool module_scpi_read_param(module_scpi_reader_t *reader, module_scpi_value_t *value, bool allowList) {
    if (!module_scpi_read_u8(reader, &value->type)) {
        return false;
    }

    switch (value->type) {
    case BB3_SCPI_WIRE_TYPE_NONE:
        return true;

    case BB3_SCPI_WIRE_TYPE_INT32:
        return module_scpi_read(reader, &value->value.int32, sizeof(int32_t));

    case BB3_SCPI_WIRE_TYPE_CHOICE:
        return module_scpi_read(reader, &value->value.choice, sizeof(int32_t));

    case BB3_SCPI_WIRE_TYPE_NUMBER:
        return module_scpi_read_u8(reader, &value->value.number.special) &&
            module_scpi_read(reader, &value->value.number.value, sizeof(double));

    case BB3_SCPI_WIRE_TYPE_BOOL: {
        uint8_t b;
        if (!module_scpi_read_u8(reader, &b)) {
            return false;
        }
        value->value.boolean = b != 0;
        return true;
    }

    case BB3_SCPI_WIRE_TYPE_STRING:
    case BB3_SCPI_WIRE_TYPE_RAW:
        if (!module_scpi_read(reader, &value->value.string.length, sizeof(uint16_t))) {
            return false;
        }
        value->value.string.data = (const char *)reader->p;
        return module_scpi_skip(reader, value->value.string.length);

    case BB3_SCPI_WIRE_TYPE_BLOCK:
        if (!module_scpi_read(reader, &value->value.block.length, sizeof(uint32_t))) {
            return false;
        }
        value->value.block.data = reader->p;
        return module_scpi_skip(reader, value->value.block.length);

    case BB3_SCPI_WIRE_TYPE_CHANNEL_LIST:
        if (!module_scpi_read_u8(reader, &value->value.channel_list.count)) {
            return false;
        }
        value->value.channel_list.channels = reader->p;
        return module_scpi_skip(reader, value->value.channel_list.count);

    case BB3_SCPI_WIRE_TYPE_LIST: {
        if (!allowList) {
            return false;
        }
        if (!module_scpi_read(reader, &value->value.list.count, sizeof(uint16_t))) {
            return false;
        }
        const uint8_t *data = reader->p;
        for (uint16_t i = 0; i < value->value.list.count; i++) {
            module_scpi_value_t element;
            if (!module_scpi_read_param(reader, &element, false)) {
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

bool module_scpi_list_get(const module_scpi_list_t *list, uint16_t index, module_scpi_value_t *value) {
    if (index >= list->count) {
        return false;
    }
    module_scpi_reader_t reader = { list->data, list->data + list->length };
    for (uint16_t i = 0; i <= index; i++) {
        if (!module_scpi_read_param(&reader, value, false)) {
            return false;
        }
    }
    return true;
}

uint16_t module_scpi_command_id(const module_scpi_req_t *req) {
    return req->command_id;
}

void module_scpi_error_push(module_scpi_req_t *req, int16_t error) {
    if (req->num_errors < MODULE_SCPI_MAX_ERRORS) {
        req->errors[req->num_errors++] = error;
    }
}

static bool module_scpi_result(module_scpi_req_t *req, uint8_t type, const void *value1, uint32_t length1, const void *value2, uint32_t length2) {
    uint32_t length = 1 + length1 + length2;
    if (req->overflow || req->items_length + length > MODULE_SCPI_MAX_MESSAGE_SIZE - MODULE_SCPI_RESPONSE_HEAD_MAX) {
        req->overflow = true;
        return false;
    }
    uint8_t *p = g_module_scpi_response + MODULE_SCPI_RESPONSE_HEAD_MAX + req->items_length;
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

bool module_scpi_result_int32(module_scpi_req_t *req, int32_t value) {
    return module_scpi_result(req, BB3_SCPI_WIRE_TYPE_INT32, &value, sizeof(value), 0, 0);
}

bool module_scpi_result_number(module_scpi_req_t *req, double value) {
    uint8_t special = BB3_SCPI_NUMBER_VALUE;
    return module_scpi_result(req, BB3_SCPI_WIRE_TYPE_NUMBER, &special, sizeof(special), &value, sizeof(value));
}

bool module_scpi_result_bool(module_scpi_req_t *req, bool value) {
    uint8_t b = value ? 1 : 0;
    return module_scpi_result(req, BB3_SCPI_WIRE_TYPE_BOOL, &b, sizeof(b), 0, 0);
}

bool module_scpi_result_choice(module_scpi_req_t *req, int32_t value) {
    return module_scpi_result(req, BB3_SCPI_WIRE_TYPE_CHOICE, &value, sizeof(value), 0, 0);
}

bool module_scpi_result_text(module_scpi_req_t *req, const char *text, uint16_t length) {
    return module_scpi_result(req, BB3_SCPI_WIRE_TYPE_STRING, &length, sizeof(length), text, length);
}

bool module_scpi_result_raw(module_scpi_req_t *req, const char *text, uint16_t length) {
    return module_scpi_result(req, BB3_SCPI_WIRE_TYPE_RAW, &length, sizeof(length), text, length);
}

bool module_scpi_result_block(module_scpi_req_t *req, const void *data, uint32_t length) {
    return module_scpi_result(req, BB3_SCPI_WIRE_TYPE_BLOCK, &length, sizeof(length), data, length);
}

////////////////////////////////////////////////////////////////////////////////
// Dispatch table

static int module_scpi_dispatch_0(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLevelImmediateAmplitude(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_1(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLevelImmediateAmplitudeQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_2(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLevelImmediateAmplitude(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_3(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLevelImmediateAmplitudeQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_4(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage[:LEVel][:IMMediate]:STEP[:INCRement]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLevelImmediateStepIncrement(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_5(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage[:LEVel][:IMMediate]:STEP[:INCRement]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLevelImmediateStepIncrementQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_6(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent[:LEVel][:IMMediate]:STEP[:INCRement]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLevelImmediateStepIncrement(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_7(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent[:LEVel][:IMMediate]:STEP[:INCRement]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLevelImmediateStepIncrementQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_8(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:LIMit[:POSitive][:IMMediate][:AMPLitude]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLimitPositiveImmediateAmplitude(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_9(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:LIMit[:POSitive][:IMMediate][:AMPLitude]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLimitPositiveImmediateAmplitudeQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_10(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:LIMit[:POSitive][:IMMediate][:AMPLitude]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLimitPositiveImmediateAmplitude(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_11(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:LIMit[:POSitive][:IMMediate][:AMPLitude]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLimitPositiveImmediateAmplitudeQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_12(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:POWer:LIMit
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourcePowerLimit(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_13(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:POWer:LIMit?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourcePowerLimitQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_14(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:SENSe[:SOURce]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_CHOICE) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageSenseSource(req, req->local_channel, v0.value.choice);
}

static int module_scpi_dispatch_15(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:SENSe[:SOURce]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageSenseSourceQ(req, req->local_channel);
}

static int module_scpi_dispatch_16(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROGram[:SOURce]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_CHOICE) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageProgramSource(req, req->local_channel, v0.value.choice);
}

static int module_scpi_dispatch_17(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROGram[:SOURce]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageProgramSourceQ(req, req->local_channel);
}

static int module_scpi_dispatch_18(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection[:LEVel]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageProtectionLevel(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_19(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection[:LEVel]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageProtectionLevelQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_20(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection:DELay[:TIME]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageProtectionDelayTime(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_21(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection:DELay[:TIME]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageProtectionDelayTimeQ(req, req->local_channel);
}

static int module_scpi_dispatch_22(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection:STATe
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_BOOL) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageProtectionState(req, req->local_channel, v0.value.boolean);
}

static int module_scpi_dispatch_23(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection:STATe?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageProtectionStateQ(req, req->local_channel);
}

static int module_scpi_dispatch_24(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection:TRIPped?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageProtectionTrippedQ(req, req->local_channel);
}

static int module_scpi_dispatch_25(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection:TYPE
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_CHOICE) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageProtectionType(req, req->local_channel, v0.value.choice);
}

static int module_scpi_dispatch_26(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:PROTection:TYPE?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageProtectionTypeQ(req, req->local_channel);
}

static int module_scpi_dispatch_27(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:PROTection:DELay[:TIME]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentProtectionDelayTime(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_28(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:PROTection:DELay[:TIME]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceCurrentProtectionDelayTimeQ(req, req->local_channel);
}

static int module_scpi_dispatch_29(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:PROTection:STATe
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_BOOL) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentProtectionState(req, req->local_channel, v0.value.boolean);
}

static int module_scpi_dispatch_30(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:PROTection:STATe?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceCurrentProtectionStateQ(req, req->local_channel);
}

static int module_scpi_dispatch_31(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:PROTection:TRIPped?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceCurrentProtectionTrippedQ(req, req->local_channel);
}

static int module_scpi_dispatch_32(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:POWer:PROTection[:LEVel]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourcePowerProtectionLevel(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_33(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:POWer:PROTection[:LEVel]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourcePowerProtectionLevelQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_34(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:POWer:PROTection:DELay[:TIME]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourcePowerProtectionDelayTime(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_35(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:POWer:PROTection:DELay[:TIME]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourcePowerProtectionDelayTimeQ(req, req->local_channel);
}

static int module_scpi_dispatch_36(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:POWer:PROTection:STATe
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_BOOL) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourcePowerProtectionState(req, req->local_channel, v0.value.boolean);
}

static int module_scpi_dispatch_37(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:POWer:PROTection:STATe?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourcePowerProtectionStateQ(req, req->local_channel);
}

static int module_scpi_dispatch_38(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:POWer:PROTection:TRIPped?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourcePowerProtectionTrippedQ(req, req->local_channel);
}

static int module_scpi_dispatch_39(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // OUTPut[:STATe]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_BOOL) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v1.type == BB3_SCPI_WIRE_TYPE_NONE) && v1.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputState(req, v0.value.boolean, v1.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.channel_list);
}

static int module_scpi_dispatch_40(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // OUTPut[:STATe]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputStateQ(req, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int module_scpi_dispatch_41(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // OUTPut:MODE?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputModeQ(req, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int module_scpi_dispatch_42(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // OUTPut:PROTection:CLEar
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputProtectionClear(req, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int module_scpi_dispatch_43(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // APPLy
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v1.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v2 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 2 && !module_scpi_read_param(reader, &v2, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v2.type == BB3_SCPI_WIRE_TYPE_NONE) && v2.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_apply(req, v0.value.channel_list, v1.value.number, v2.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v2.value.number);
}

static int module_scpi_dispatch_44(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // APPLy?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v1.type == BB3_SCPI_WIRE_TYPE_NONE) && v1.type != BB3_SCPI_WIRE_TYPE_CHOICE) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_applyQ(req, v0.value.channel_list, v1.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.choice);
}

static int module_scpi_dispatch_45(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // MEASure[:SCALar][:VOLTage][:DC]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_measureScalarVoltageDcQ(req, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int module_scpi_dispatch_46(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // MEASure[:SCALar]:CURRent[:DC]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_measureScalarCurrentDcQ(req, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int module_scpi_dispatch_47(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // MEASure[:SCALar]:POWer[:DC]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_measureScalarPowerDcQ(req, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int module_scpi_dispatch_48(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // SENSe:CURRent[:DC]:RANGe
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER && v0.type != BB3_SCPI_WIRE_TYPE_CHOICE) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v1.type == BB3_SCPI_WIRE_TYPE_NONE) && v1.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_senseCurrentDcRange(req, &v0, v1.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.channel_list);
}

static int module_scpi_dispatch_49(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // SENSe:CURRent[:DC]:RANGe?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_senseCurrentDcRangeQ(req, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int module_scpi_dispatch_50(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // MEASure[:SCALar]:TEMPerature[:DC]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_measureScalarTemperatureDcQ(req, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int module_scpi_dispatch_51(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:MODE
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_CHOICE) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageMode(req, req->local_channel, v0.value.choice);
}

static int module_scpi_dispatch_52(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:MODE?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageModeQ(req, req->local_channel);
}

static int module_scpi_dispatch_53(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage[:LEVel]:TRIGgered[:AMPLitude]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLevelTriggeredAmplitude(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_54(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage[:LEVel]:TRIGgered[:AMPLitude]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageLevelTriggeredAmplitudeQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_55(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:RAMP:DURation
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageRampDuration(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_56(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:RAMP:DURation?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageRampDurationQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_57(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:SHAPe
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_CHOICE) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionShape(req, req->local_channel, v0.value.choice);
}

static int module_scpi_dispatch_58(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:SHAPe?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceVoltageFunctionShapeQ(req, req->local_channel);
}

static int module_scpi_dispatch_59(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:FREQuency
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionFrequency(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_60(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:FREQuency?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionFrequencyQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_61(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:PHASeshift
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionPhaseshift(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_62(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:PHASeshift?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionPhaseshiftQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_63(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:AMPLitude
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionAmplitude(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_64(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:AMPLitude?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionAmplitudeQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_65(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:OFFSet
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionOffset(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_66(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:OFFSet?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionOffsetQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_67(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:DUTY
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionDuty(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_68(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:VOLTage:FUNCtion:DUTY?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceVoltageFunctionDutyQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_69(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:MODE
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_CHOICE) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentMode(req, req->local_channel, v0.value.choice);
}

static int module_scpi_dispatch_70(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:MODE?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceCurrentModeQ(req, req->local_channel);
}

static int module_scpi_dispatch_71(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent[:LEVel]:TRIGgered[:AMPLitude]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLevelTriggeredAmplitude(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_72(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent[:LEVel]:TRIGgered[:AMPLitude]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentLevelTriggeredAmplitudeQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_73(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:RAMP:DURation
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentRampDuration(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_74(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:RAMP:DURation?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentRampDurationQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_75(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:SHAPe
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_CHOICE) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionShape(req, req->local_channel, v0.value.choice);
}

static int module_scpi_dispatch_76(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:SHAPe?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceCurrentFunctionShapeQ(req, req->local_channel);
}

static int module_scpi_dispatch_77(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:FREQuency
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionFrequency(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_78(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:FREQuency?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionFrequencyQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_79(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:PHASeshift
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionPhaseshift(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_80(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:PHASeshift?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionPhaseshiftQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_81(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:AMPLitude
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionAmplitude(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_82(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:AMPLitude?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionAmplitudeQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_83(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:OFFSet
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionOffset(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_84(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:OFFSet?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionOffsetQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_85(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:DUTY
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionDuty(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_86(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:CURRent:FUNCtion:DUTY?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceCurrentFunctionDutyQ(req, req->local_channel, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.number);
}

static int module_scpi_dispatch_87(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // OUTPut[:STATe]:TRIGgered
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_BOOL) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v1.type == BB3_SCPI_WIRE_TYPE_NONE) && v1.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputStateTriggered(req, v0.value.boolean, v1.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.channel_list);
}

static int module_scpi_dispatch_88(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // OUTPut[:STATe]:TRIGgered?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputStateTriggeredQ(req, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int module_scpi_dispatch_89(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // OUTPut:DELay:DURation
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v1.type == BB3_SCPI_WIRE_TYPE_NONE) && v1.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputDelayDuration(req, v0.value.number, v1.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.channel_list);
}

static int module_scpi_dispatch_90(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // OUTPut:DELay:DURation?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v1.type == BB3_SCPI_WIRE_TYPE_NONE) && v1.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_outputDelayDurationQ(req, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list, v1.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.number);
}

static int module_scpi_dispatch_91(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // TRIGger[:SEQuence]:EXIT:CONDition
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_CHOICE) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v1.type == BB3_SCPI_WIRE_TYPE_NONE) && v1.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_triggerSequenceExitCondition(req, v0.value.choice, v1.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v1.value.channel_list);
}

static int module_scpi_dispatch_92(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // TRIGger[:SEQuence]:EXIT:CONDition?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_triggerSequenceExitConditionQ(req, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int module_scpi_dispatch_93(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:LIST:BUFFer:CAPability?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceListBufferCapabilityQ(req, req->local_channel);
}

static int module_scpi_dispatch_94(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:LIST:BUFFer:DEFine
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_INT32) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v1.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v2 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 2 && !module_scpi_read_param(reader, &v2, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v2.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v3 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 3 && !module_scpi_read_param(reader, &v3, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v3.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v4 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 4 && !module_scpi_read_param(reader, &v4, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v4.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v5 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 5 && !module_scpi_read_param(reader, &v5, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v5.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v6 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 6 && !module_scpi_read_param(reader, &v6, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v6.type == BB3_SCPI_WIRE_TYPE_NONE) && v6.type != BB3_SCPI_WIRE_TYPE_INT32) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceListBufferDefine(req, req->local_channel, v0.value.int32, v1.value.number, v2.value.number, v3.value.number, v4.value.number, v5.value.number, v6.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v6.value.int32);
}

static int module_scpi_dispatch_95(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:LIST:BUFFer:DATA
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_INT32) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v1.type != BB3_SCPI_WIRE_TYPE_BLOCK) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_sourceListBufferData(req, req->local_channel, v0.value.int32, v1.value.block);
}

static int module_scpi_dispatch_96(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // [SOURce#]:LIST:BUFFer:STATe?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_sourceListBufferStateQ(req, req->local_channel);
}

static int module_scpi_dispatch_97(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // SYSTem:CHANnel:FUNCtion[:CATalog]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_systemChannelFunctionCatalogQ(req, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int module_scpi_dispatch_98(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // CALibration[:MODE]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_BOOL) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationMode(req, req->local_channel, v0.value.boolean);
}

static int module_scpi_dispatch_99(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // CALibration[:MODE]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_calibrationModeQ(req, req->local_channel);
}

static int module_scpi_dispatch_100(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // CALibration:VOLTage:LEVel
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_INT32) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v1.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationVoltageLevel(req, req->local_channel, v0.value.int32, v1.value.number);
}

static int module_scpi_dispatch_101(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // CALibration:VOLTage[:DATA]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationVoltageData(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_102(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // CALibration:CURRent:LEVel
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_INT32) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v1.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationCurrentLevel(req, req->local_channel, v0.value.int32, v1.value.number);
}

static int module_scpi_dispatch_103(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // CALibration:CURRent[:DATA]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_NUMBER) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationCurrentData(req, req->local_channel, v0.value.number);
}

static int module_scpi_dispatch_104(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // CALibration:CURRent:RANGe
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_CHOICE) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationCurrentRange(req, req->local_channel, v0.value.choice);
}

static int module_scpi_dispatch_105(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // CALibration:REMark
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_STRING) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationRemark(req, req->local_channel, v0.value.string);
}

static int module_scpi_dispatch_106(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // CALibration:REMark?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_calibrationRemarkQ(req, req->local_channel);
}

static int module_scpi_dispatch_107(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // CALibration:SAVE
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_calibrationSave(req, req->local_channel);
}

static int module_scpi_dispatch_108(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // CALibration:STATe
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_BOOL) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationState(req, req->local_channel, v0.value.boolean);
}

static int module_scpi_dispatch_109(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // CALibration:STATe?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_calibrationStateQ(req, req->local_channel);
}

static int module_scpi_dispatch_110(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // CALibration:CLEar
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_calibrationClear(req, req->local_channel);
}

static int module_scpi_dispatch_111(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // DIAGnostic[:INFOrmation]:CALibration?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_diagnosticInformationCalibrationQ(req, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int module_scpi_dispatch_112(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // DIAGnostic[:INFOrmation]:ADC?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (!(v0.type == BB3_SCPI_WIRE_TYPE_NONE) && v0.type != BB3_SCPI_WIRE_TYPE_CHANNEL_LIST) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_diagnosticInformationAdcQ(req, v0.type == BB3_SCPI_WIRE_TYPE_NONE ? 0 : &v0.value.channel_list);
}

static int module_scpi_dispatch_113(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // SYSTem:CHANnel:CATalog?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_systemChannelCatalogQ(req, req->local_channel);
}

static int module_scpi_dispatch_114(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // *STB?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_coreStbQ(req, req->local_channel);
}

static int module_scpi_dispatch_115(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // STATus:INSTrument:ISUMmary?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_statusInstrumentIsummaryQ(req, req->local_channel);
}

static int module_scpi_dispatch_116(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // SYSTem:EVENt[:NEXT]?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_systemEventNextQ(req, req->local_channel);
}

static int module_scpi_dispatch_117(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // INITiate[:IMMediate]
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_initiateImmediate(req, req->local_channel);
}

static int module_scpi_dispatch_118(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // *TRG
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_coreTrg(req, req->local_channel);
}

static int module_scpi_dispatch_119(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // ABORt
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_abort(req, req->local_channel);
}

static int module_scpi_dispatch_120(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // TRIGger:STATe?
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_triggerStateQ(req, req->local_channel);
}

static int module_scpi_dispatch_121(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // *RST
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)reader;
    (void)num_params;
    (void)suffixes;

    return scpi_cmd_coreRst(req, req->local_channel);
}

static int module_scpi_dispatch_122(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // SYSTem:DATE
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_INT32) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v1.type != BB3_SCPI_WIRE_TYPE_INT32) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v2 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 2 && !module_scpi_read_param(reader, &v2, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v2.type != BB3_SCPI_WIRE_TYPE_INT32) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_systemDate(req, req->local_channel, v0.value.int32, v1.value.int32, v2.value.int32);
}

static int module_scpi_dispatch_123(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    // SYSTem:TIME
    if (num_suffixes != 0) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    (void)suffixes;

    module_scpi_value_t v0 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 0 && !module_scpi_read_param(reader, &v0, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v0.type != BB3_SCPI_WIRE_TYPE_INT32) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v1 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 1 && !module_scpi_read_param(reader, &v1, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v1.type != BB3_SCPI_WIRE_TYPE_INT32) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    module_scpi_value_t v2 = { BB3_SCPI_WIRE_TYPE_NONE };
    if (num_params > 2 && !module_scpi_read_param(reader, &v2, false)) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    if (v2.type != BB3_SCPI_WIRE_TYPE_INT32) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return scpi_cmd_systemTime(req, req->local_channel, v0.value.int32, v1.value.int32, v2.value.int32);
}

static int module_scpi_dispatch(module_scpi_req_t *req, const int32_t *suffixes, uint8_t num_suffixes, uint8_t num_params, module_scpi_reader_t *reader) {
    switch (req->command_id) {
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_AMPLITUDE:
        return module_scpi_dispatch_0(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_AMPLITUDE_Q:
        return module_scpi_dispatch_1(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_AMPLITUDE:
        return module_scpi_dispatch_2(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_AMPLITUDE_Q:
        return module_scpi_dispatch_3(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_STEP_INCREMENT:
        return module_scpi_dispatch_4(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_STEP_INCREMENT_Q:
        return module_scpi_dispatch_5(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_STEP_INCREMENT:
        return module_scpi_dispatch_6(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_STEP_INCREMENT_Q:
        return module_scpi_dispatch_7(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_LIMIT_POSITIVE_IMMEDIATE_AMPLITUDE:
        return module_scpi_dispatch_8(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_LIMIT_POSITIVE_IMMEDIATE_AMPLITUDE_Q:
        return module_scpi_dispatch_9(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_LIMIT_POSITIVE_IMMEDIATE_AMPLITUDE:
        return module_scpi_dispatch_10(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_LIMIT_POSITIVE_IMMEDIATE_AMPLITUDE_Q:
        return module_scpi_dispatch_11(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_POWER_LIMIT:
        return module_scpi_dispatch_12(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_POWER_LIMIT_Q:
        return module_scpi_dispatch_13(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_SENSE_SOURCE:
        return module_scpi_dispatch_14(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_SENSE_SOURCE_Q:
        return module_scpi_dispatch_15(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROGRAM_SOURCE:
        return module_scpi_dispatch_16(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROGRAM_SOURCE_Q:
        return module_scpi_dispatch_17(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_LEVEL:
        return module_scpi_dispatch_18(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_LEVEL_Q:
        return module_scpi_dispatch_19(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_DELAY_TIME:
        return module_scpi_dispatch_20(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_DELAY_TIME_Q:
        return module_scpi_dispatch_21(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_STATE:
        return module_scpi_dispatch_22(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_STATE_Q:
        return module_scpi_dispatch_23(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_TRIPPED_Q:
        return module_scpi_dispatch_24(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_TYPE:
        return module_scpi_dispatch_25(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_TYPE_Q:
        return module_scpi_dispatch_26(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_PROTECTION_DELAY_TIME:
        return module_scpi_dispatch_27(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_PROTECTION_DELAY_TIME_Q:
        return module_scpi_dispatch_28(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_PROTECTION_STATE:
        return module_scpi_dispatch_29(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_PROTECTION_STATE_Q:
        return module_scpi_dispatch_30(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_PROTECTION_TRIPPED_Q:
        return module_scpi_dispatch_31(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_POWER_PROTECTION_LEVEL:
        return module_scpi_dispatch_32(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_POWER_PROTECTION_LEVEL_Q:
        return module_scpi_dispatch_33(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_POWER_PROTECTION_DELAY_TIME:
        return module_scpi_dispatch_34(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_POWER_PROTECTION_DELAY_TIME_Q:
        return module_scpi_dispatch_35(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_POWER_PROTECTION_STATE:
        return module_scpi_dispatch_36(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_POWER_PROTECTION_STATE_Q:
        return module_scpi_dispatch_37(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_POWER_PROTECTION_TRIPPED_Q:
        return module_scpi_dispatch_38(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_OUTPUT_STATE:
        return module_scpi_dispatch_39(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_OUTPUT_STATE_Q:
        return module_scpi_dispatch_40(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_OUTPUT_MODE_Q:
        return module_scpi_dispatch_41(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_OUTPUT_PROTECTION_CLEAR:
        return module_scpi_dispatch_42(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_APPLY:
        return module_scpi_dispatch_43(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_APPLY_Q:
        return module_scpi_dispatch_44(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_MEASURE_SCALAR_VOLTAGE_DC_Q:
        return module_scpi_dispatch_45(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_MEASURE_SCALAR_CURRENT_DC_Q:
        return module_scpi_dispatch_46(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_MEASURE_SCALAR_POWER_DC_Q:
        return module_scpi_dispatch_47(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SENSE_CURRENT_DC_RANGE:
        return module_scpi_dispatch_48(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SENSE_CURRENT_DC_RANGE_Q:
        return module_scpi_dispatch_49(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_MEASURE_SCALAR_TEMPERATURE_DC_Q:
        return module_scpi_dispatch_50(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_MODE:
        return module_scpi_dispatch_51(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_MODE_Q:
        return module_scpi_dispatch_52(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_TRIGGERED_AMPLITUDE:
        return module_scpi_dispatch_53(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_TRIGGERED_AMPLITUDE_Q:
        return module_scpi_dispatch_54(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_RAMP_DURATION:
        return module_scpi_dispatch_55(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_RAMP_DURATION_Q:
        return module_scpi_dispatch_56(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_SHAPE:
        return module_scpi_dispatch_57(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_SHAPE_Q:
        return module_scpi_dispatch_58(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_FREQUENCY:
        return module_scpi_dispatch_59(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_FREQUENCY_Q:
        return module_scpi_dispatch_60(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_PHASESHIFT:
        return module_scpi_dispatch_61(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_PHASESHIFT_Q:
        return module_scpi_dispatch_62(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_AMPLITUDE:
        return module_scpi_dispatch_63(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_AMPLITUDE_Q:
        return module_scpi_dispatch_64(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_OFFSET:
        return module_scpi_dispatch_65(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_OFFSET_Q:
        return module_scpi_dispatch_66(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_DUTY:
        return module_scpi_dispatch_67(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_DUTY_Q:
        return module_scpi_dispatch_68(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_MODE:
        return module_scpi_dispatch_69(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_MODE_Q:
        return module_scpi_dispatch_70(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_LEVEL_TRIGGERED_AMPLITUDE:
        return module_scpi_dispatch_71(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_LEVEL_TRIGGERED_AMPLITUDE_Q:
        return module_scpi_dispatch_72(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_RAMP_DURATION:
        return module_scpi_dispatch_73(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_RAMP_DURATION_Q:
        return module_scpi_dispatch_74(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_SHAPE:
        return module_scpi_dispatch_75(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_SHAPE_Q:
        return module_scpi_dispatch_76(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_FREQUENCY:
        return module_scpi_dispatch_77(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_FREQUENCY_Q:
        return module_scpi_dispatch_78(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_PHASESHIFT:
        return module_scpi_dispatch_79(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_PHASESHIFT_Q:
        return module_scpi_dispatch_80(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_AMPLITUDE:
        return module_scpi_dispatch_81(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_AMPLITUDE_Q:
        return module_scpi_dispatch_82(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_OFFSET:
        return module_scpi_dispatch_83(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_OFFSET_Q:
        return module_scpi_dispatch_84(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_DUTY:
        return module_scpi_dispatch_85(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_DUTY_Q:
        return module_scpi_dispatch_86(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_OUTPUT_STATE_TRIGGERED:
        return module_scpi_dispatch_87(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_OUTPUT_STATE_TRIGGERED_Q:
        return module_scpi_dispatch_88(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_OUTPUT_DELAY_DURATION:
        return module_scpi_dispatch_89(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_OUTPUT_DELAY_DURATION_Q:
        return module_scpi_dispatch_90(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_TRIGGER_SEQUENCE_EXIT_CONDITION:
        return module_scpi_dispatch_91(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_TRIGGER_SEQUENCE_EXIT_CONDITION_Q:
        return module_scpi_dispatch_92(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_LIST_BUFFER_CAPABILITY_Q:
        return module_scpi_dispatch_93(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_LIST_BUFFER_DEFINE:
        return module_scpi_dispatch_94(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_LIST_BUFFER_DATA:
        return module_scpi_dispatch_95(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SOURCE_LIST_BUFFER_STATE_Q:
        return module_scpi_dispatch_96(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SYSTEM_CHANNEL_FUNCTION_CATALOG_Q:
        return module_scpi_dispatch_97(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CALIBRATION_MODE:
        return module_scpi_dispatch_98(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CALIBRATION_MODE_Q:
        return module_scpi_dispatch_99(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CALIBRATION_VOLTAGE_LEVEL:
        return module_scpi_dispatch_100(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CALIBRATION_VOLTAGE_DATA:
        return module_scpi_dispatch_101(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CALIBRATION_CURRENT_LEVEL:
        return module_scpi_dispatch_102(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CALIBRATION_CURRENT_DATA:
        return module_scpi_dispatch_103(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CALIBRATION_CURRENT_RANGE:
        return module_scpi_dispatch_104(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CALIBRATION_REMARK:
        return module_scpi_dispatch_105(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CALIBRATION_REMARK_Q:
        return module_scpi_dispatch_106(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CALIBRATION_SAVE:
        return module_scpi_dispatch_107(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CALIBRATION_STATE:
        return module_scpi_dispatch_108(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CALIBRATION_STATE_Q:
        return module_scpi_dispatch_109(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CALIBRATION_CLEAR:
        return module_scpi_dispatch_110(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_DIAGNOSTIC_INFORMATION_CALIBRATION_Q:
        return module_scpi_dispatch_111(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_DIAGNOSTIC_INFORMATION_ADC_Q:
        return module_scpi_dispatch_112(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SYSTEM_CHANNEL_CATALOG_Q:
        return module_scpi_dispatch_113(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CORE_STB_Q:
        return module_scpi_dispatch_114(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_STATUS_INSTRUMENT_ISUMMARY_Q:
        return module_scpi_dispatch_115(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SYSTEM_EVENT_NEXT_Q:
        return module_scpi_dispatch_116(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_INITIATE_IMMEDIATE:
        return module_scpi_dispatch_117(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CORE_TRG:
        return module_scpi_dispatch_118(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_ABORT:
        return module_scpi_dispatch_119(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_TRIGGER_STATE_Q:
        return module_scpi_dispatch_120(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_CORE_RST:
        return module_scpi_dispatch_121(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SYSTEM_DATE:
        return module_scpi_dispatch_122(req, suffixes, num_suffixes, num_params, reader);
    case MODULE_SCPI_CMD_SYSTEM_TIME:
        return module_scpi_dispatch_123(req, suffixes, num_suffixes, num_params, reader);
    }
    (void)suffixes;
    (void)num_suffixes;
    (void)num_params;
    (void)reader;
    return MODULE_SCPI_UNKNOWN_COMMAND;
}

////////////////////////////////////////////////////////////////////////////////

void module_scpi_init(void) {
    g_module_scpi_state = MODULE_SCPI_STATE_IDLE;
}

bool module_scpi_on_field(uint16_t tag, const uint8_t *value, uint32_t length) {
    if (tag != BB3_FIELD_TAG_SCPI_REQUEST) {
        return false;
    }

    if (length < BB3_SCPI_CHUNK_HEADER_SIZE) {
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

    const uint8_t *data = value + BB3_SCPI_CHUNK_HEADER_SIZE;
    uint32_t data_length = length - BB3_SCPI_CHUNK_HEADER_SIZE;

    if (chunk_flags & BB3_SCPI_CHUNK_FIRST) {
        if (g_module_scpi_state == MODULE_SCPI_STATE_READY || g_module_scpi_state == MODULE_SCPI_STATE_RESPONDING) {
            // BB3+ sends a new request only after the response, this one
            // is dropped and BB3+ will report a timeout
            return true;
        }
        if (total_length > MODULE_SCPI_MAX_MESSAGE_SIZE) {
            g_module_scpi_state = MODULE_SCPI_STATE_IDLE;
            return true;
        }
        g_module_scpi_request_id = request_id;
        g_module_scpi_request_length = total_length;
        g_module_scpi_request_received = 0;
        g_module_scpi_state = MODULE_SCPI_STATE_RECEIVING;
    } else if (g_module_scpi_state != MODULE_SCPI_STATE_RECEIVING || request_id != g_module_scpi_request_id) {
        return true;
    }

    if (offset != g_module_scpi_request_received || offset + data_length > g_module_scpi_request_length) {
        g_module_scpi_state = MODULE_SCPI_STATE_IDLE;
        return true;
    }

    memcpy(g_module_scpi_request + offset, data, data_length);
    g_module_scpi_request_received += data_length;

    if (chunk_flags & BB3_SCPI_CHUNK_LAST) {
        g_module_scpi_state = g_module_scpi_request_received == g_module_scpi_request_length
            ? MODULE_SCPI_STATE_READY
            : MODULE_SCPI_STATE_IDLE;
    }

    return true;
}

static int module_scpi_execute(module_scpi_req_t *req) {
    module_scpi_reader_t reader = { g_module_scpi_request, g_module_scpi_request + g_module_scpi_request_length };

    uint8_t num_suffixes;
    if (!module_scpi_read(&reader, &req->command_id, sizeof(uint16_t)) ||
        !module_scpi_read_u8(&reader, &req->local_channel) ||
        !module_scpi_read_u8(&reader, &num_suffixes)) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    int32_t suffixes[8];
    if (num_suffixes > sizeof(suffixes) / sizeof(suffixes[0])) {
        return MODULE_SCPI_DECODE_ERROR;
    }
    for (uint8_t i = 0; i < num_suffixes; i++) {
        if (!module_scpi_read(&reader, &suffixes[i], sizeof(int32_t))) {
            return MODULE_SCPI_DECODE_ERROR;
        }
    }

    uint8_t num_params;
    if (!module_scpi_read_u8(&reader, &num_params)) {
        return MODULE_SCPI_DECODE_ERROR;
    }

    return module_scpi_dispatch(req, suffixes, num_suffixes, num_params, &reader);
}

void module_scpi_poll(void) {
    if (g_module_scpi_state != MODULE_SCPI_STATE_READY) {
        return;
    }

    module_scpi_req_t *req = &g_module_scpi_req;
    memset(req, 0, sizeof(*req));

    int result = module_scpi_execute(req);

    if (req->overflow) {
        req->num_items = 0;
        req->items_length = 0;
        module_scpi_error_push(req, MODULE_SCPI_ERROR_TOO_MUCH_DATA);
    } else if (result == MODULE_SCPI_UNKNOWN_COMMAND) {
        module_scpi_error_push(req, MODULE_SCPI_ERROR_UNDEFINED_HEADER);
    } else if (result == MODULE_SCPI_DECODE_ERROR) {
        module_scpi_error_push(req, MODULE_SCPI_ERROR_DATA_TYPE_ERROR);
    } else if (result != MODULE_SCPI_OK && req->num_errors == 0) {
        module_scpi_error_push(req, MODULE_SCPI_ERROR_EXECUTION_ERROR);
    }

    // num_errors, errors and num_items are put just before the items
    uint32_t head_length = 1 + 2 * req->num_errors + 2;
    uint8_t *p = g_module_scpi_response + MODULE_SCPI_RESPONSE_HEAD_MAX - head_length;
    g_module_scpi_response_start = (uint32_t)(p - g_module_scpi_response);
    *p++ = req->num_errors;
    memcpy(p, req->errors, 2 * req->num_errors);
    p += 2 * req->num_errors;
    memcpy(p, &req->num_items, sizeof(uint16_t));

    g_module_scpi_response_length = head_length + req->items_length;
    g_module_scpi_response_sent = 0;
    g_module_scpi_state = MODULE_SCPI_STATE_RESPONDING;
}

uint32_t module_scpi_put_response(uint8_t *dst, uint32_t max_length) {
    if (g_module_scpi_state != MODULE_SCPI_STATE_RESPONDING) {
        return 0;
    }

    uint32_t header_length = MODULE_SCPI_FIELD_HEADER_SIZE + BB3_SCPI_CHUNK_HEADER_SIZE;
    if (max_length <= header_length) {
        return 0;
    }

    uint32_t offset = g_module_scpi_response_sent;
    uint32_t chunk_length = g_module_scpi_response_length - offset;
    if (chunk_length > max_length - header_length) {
        chunk_length = max_length - header_length;
    }

    uint8_t chunk_flags = 0;
    if (offset == 0) {
        chunk_flags |= BB3_SCPI_CHUNK_FIRST;
    }
    if (offset + chunk_length == g_module_scpi_response_length) {
        chunk_flags |= BB3_SCPI_CHUNK_LAST;
    }

    uint16_t tag = BB3_FIELD_TAG_SCPI_RESPONSE;
    uint32_t field_length = BB3_SCPI_CHUNK_HEADER_SIZE + chunk_length;

    uint8_t *p = dst;
    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &field_length, sizeof(field_length));
    p += sizeof(field_length);

    memcpy(p, &g_module_scpi_request_id, sizeof(uint16_t));
    p[2] = chunk_flags;
    p[3] = 0;
    memcpy(p + 4, &g_module_scpi_response_length, sizeof(uint32_t));
    memcpy(p + 8, &offset, sizeof(uint32_t));
    p += BB3_SCPI_CHUNK_HEADER_SIZE;

    memcpy(p, g_module_scpi_response + g_module_scpi_response_start + offset, chunk_length);

    g_module_scpi_response_sent += chunk_length;
    if (chunk_flags & BB3_SCPI_CHUNK_LAST) {
        g_module_scpi_state = MODULE_SCPI_STATE_IDLE;
    }

    return header_length + chunk_length;
}