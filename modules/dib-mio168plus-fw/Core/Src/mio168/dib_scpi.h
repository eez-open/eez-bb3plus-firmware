#ifndef DIB_SCPI_H
#define DIB_SCPI_H

#include "../../../../eez-bb3plus-cm5-firmware/bb3-plus-dib-interface/bb3p-dib-module.h"

#include <stdbool.h>
#include <stdint.h>

#define DIB_SCPI_MAX_MESSAGE_SIZE 1024
#define DIB_SCPI_MAX_ERRORS 8

// handler result
#define DIB_SCPI_OK 0
#define DIB_SCPI_ERR -1

// standard SCPI error codes for dib_scpi_error_push
#define DIB_SCPI_ERROR_DATA_TYPE_ERROR -104
#define DIB_SCPI_ERROR_PARAMETER_NOT_ALLOWED -108
#define DIB_SCPI_ERROR_MISSING_PARAMETER -109
#define DIB_SCPI_ERROR_UNDEFINED_HEADER -113
#define DIB_SCPI_ERROR_INVALID_SUFFIX -131
#define DIB_SCPI_ERROR_EXECUTION_ERROR -200
#define DIB_SCPI_ERROR_SETTINGS_CONFLICT -221
#define DIB_SCPI_ERROR_DATA_OUT_OF_RANGE -222
#define DIB_SCPI_ERROR_TOO_MUCH_DATA -223
#define DIB_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE -224
#define DIB_SCPI_ERROR_HARDWARE_ERROR -240
#define DIB_SCPI_ERROR_HARDWARE_MISSING -241

typedef struct {
    uint8_t special; // BB3P_SCPI_NUMBER_..., BB3P_SCPI_NUMBER_VALUE if value is set
    double value;    // in base unit (V, A, s, ...)
} dib_scpi_number_t;

// not NUL terminated
typedef struct {
    const char *data;
    uint16_t length;
} dib_scpi_string_t;

typedef struct {
    const uint8_t *data;
    uint32_t length;
} dib_scpi_block_t;

typedef struct {
    const uint8_t *channels; // module channel indexes
    uint8_t count;
} dib_scpi_channel_list_t;

// list parameter, use dib_scpi_list_get to get the values
typedef struct {
    const uint8_t *data;
    uint32_t length;
    uint16_t count;
} dib_scpi_list_t;

typedef struct {
    uint8_t type; // BB3P_SCPI_WIRE_TYPE_...
    union {
        int32_t int32;
        dib_scpi_number_t number;
        bool boolean;
        int32_t choice;
        dib_scpi_string_t string; // STRING and RAW
        dib_scpi_block_t block;
        dib_scpi_channel_list_t channel_list;
        dib_scpi_list_t list;
    } value;
} dib_scpi_value_t;

typedef struct dib_scpi_req dib_scpi_req_t;

enum DibScpiCommandId {
    DIB_SCPI_CMD_MEASURE_DIGITAL_BYTE_Q = 0, // MEASure:DIGital[:BYTE]?
    DIB_SCPI_CMD_SOURCE_DIGITAL_DATA_BYTE = 1, // SOURce:DIGital:DATA[:BYTE]
    DIB_SCPI_CMD_SOURCE_DIGITAL_DATA_BYTE_Q = 2, // SOURce:DIGital:DATA[:BYTE]?
    DIB_SCPI_CMD_MEASURE_SCALAR_VOLTAGE_DC_Q = 3, // MEASure[:SCALar][:VOLTage][:DC]?
    DIB_SCPI_CMD_MEASURE_SCALAR_CURRENT_DC_Q = 4, // MEASure[:SCALar]:CURRent[:DC]?
    DIB_SCPI_CMD_SENSE_FUNCTION_ON = 5, // SENSe:FUNCtion[:ON]
    DIB_SCPI_CMD_SENSE_FUNCTION_ON_Q = 6, // SENSe:FUNCtion[:ON]?
    DIB_SCPI_CMD_SENSE_VOLTAGE_DC_RANGE = 7, // SENSe:VOLTage[:DC]:RANGe
    DIB_SCPI_CMD_SENSE_VOLTAGE_DC_RANGE_Q = 8, // SENSe:VOLTage[:DC]:RANGe?
    DIB_SCPI_CMD_SENSE_CURRENT_DC_RANGE = 9, // SENSe:CURRent[:DC]:RANGe
    DIB_SCPI_CMD_SENSE_CURRENT_DC_RANGE_Q = 10, // SENSe:CURRent[:DC]:RANGe?
    DIB_SCPI_CMD_SENSE_AVERAGE_COUNT = 11, // SENSe:AVERage:COUNt
    DIB_SCPI_CMD_SENSE_AVERAGE_COUNT_Q = 12, // SENSe:AVERage:COUNt?
    DIB_SCPI_NUM_COMMANDS = 13
};

// Runtime. dib_scpi_on_field and dib_scpi_put_response are called while
// handling the frames exchanged with BB3+, dib_scpi_poll from the main loop
// (it executes the command handler).
void dib_scpi_init(void);
// returns true if the field was BB3P_FIELD_TAG_SCPI_REQUEST
bool dib_scpi_on_field(uint16_t tag, const uint8_t *value, uint32_t length);
void dib_scpi_poll(void);
// Puts the next BB3P_FIELD_TAG_SCPI_RESPONSE field (field header included) in
// dst if there is a response to send, returns the number of bytes written.
uint32_t dib_scpi_put_response(uint8_t *dst, uint32_t max_length);

// For use in the handlers
uint16_t dib_scpi_command_id(const dib_scpi_req_t *req);
bool dib_scpi_list_get(const dib_scpi_list_t *list, uint16_t index, dib_scpi_value_t *value);
void dib_scpi_error_push(dib_scpi_req_t *req, int16_t error);
bool dib_scpi_result_int32(dib_scpi_req_t *req, int32_t value);
bool dib_scpi_result_number(dib_scpi_req_t *req, double value);
bool dib_scpi_result_bool(dib_scpi_req_t *req, bool value);
bool dib_scpi_result_choice(dib_scpi_req_t *req, int32_t value);
bool dib_scpi_result_text(dib_scpi_req_t *req, const char *text, uint16_t length);
bool dib_scpi_result_raw(dib_scpi_req_t *req, const char *text, uint16_t length);
bool dib_scpi_result_block(dib_scpi_req_t *req, const void *data, uint32_t length);

// Command handlers, implemented by the module. Return DIB_SCPI_OK or
// DIB_SCPI_ERR (after dib_scpi_error_push). Query handlers write the response
// with dib_scpi_result_..., in the order of the response items.
// MEASure:DIGital[:BYTE]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_measureDigitalByteQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SOURce:DIGital:DATA[:BYTE]
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: INT32
int scpi_cmd_sourceDigitalDataByte(dib_scpi_req_t *req, uint8_t channel, int32_t value);

// SOURce:DIGital:DATA[:BYTE]?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceDigitalDataByteQ(dib_scpi_req_t *req, uint8_t channel);

// MEASure[:SCALar][:VOLTage][:DC]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_measureScalarVoltageDcQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// MEASure[:SCALar]:CURRent[:DC]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_measureScalarCurrentDcQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SENSe:FUNCtion[:ON]
//   function: CHOICE
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseFunctionOn(dib_scpi_req_t *req, int32_t function, const dib_scpi_channel_list_t *chanlist);

// SENSe:FUNCtion[:ON]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseFunctionOnQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SENSe:VOLTage[:DC]:RANGe
//   range: INT32
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseVoltageDcRange(dib_scpi_req_t *req, int32_t range, const dib_scpi_channel_list_t *chanlist);

// SENSe:VOLTage[:DC]:RANGe?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseVoltageDcRangeQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SENSe:CURRent[:DC]:RANGe
//   range: INT32
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseCurrentDcRange(dib_scpi_req_t *req, int32_t range, const dib_scpi_channel_list_t *chanlist);

// SENSe:CURRent[:DC]:RANGe?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseCurrentDcRangeQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SENSe:AVERage:COUNt
//   count: INT32
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseAverageCount(dib_scpi_req_t *req, int32_t count, const dib_scpi_channel_list_t *chanlist);

// SENSe:AVERage:COUNt?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseAverageCountQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

#endif // DIB_SCPI_H