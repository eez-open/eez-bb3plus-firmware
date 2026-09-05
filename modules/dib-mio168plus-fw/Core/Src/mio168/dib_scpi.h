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
    DIB_SCPI_CMD_SENSE_NPLCYCLES = 13, // SENSe:NPLCycles
    DIB_SCPI_CMD_SENSE_NPLCYCLES_Q = 14, // SENSe:NPLCycles?
    DIB_SCPI_CMD_SENSE_APERTURE = 15, // SENSe:APERture
    DIB_SCPI_CMD_SENSE_APERTURE_Q = 16, // SENSe:APERture?
    DIB_SCPI_CMD_SENSE_VOLTAGE_DC_RANGE_UPPER_Q = 17, // SENSe:VOLTage[:DC]:RANGe:UPPer?
    DIB_SCPI_CMD_SENSE_CURRENT_DC_RANGE_UPPER_Q = 18, // SENSe:CURRent[:DC]:RANGe:UPPer?
    DIB_SCPI_CMD_SENSE_DIGITAL_RANGE = 19, // SENSe:DIGital:RANGe
    DIB_SCPI_CMD_SENSE_DIGITAL_RANGE_Q = 20, // SENSe:DIGital:RANGe?
    DIB_SCPI_CMD_SENSE_DIGITAL_SPEED = 21, // SENSe:DIGital:SPEed
    DIB_SCPI_CMD_SENSE_DIGITAL_SPEED_Q = 22, // SENSe:DIGital:SPEed?
    DIB_SCPI_CMD_SOURCE_BIAS_STATE = 23, // SOURce:BIAS[:STATe]
    DIB_SCPI_CMD_SOURCE_BIAS_STATE_Q = 24, // SOURce:BIAS[:STATe]?
    DIB_SCPI_CMD_DIAGNOSTIC_AFE_Q = 25, // DIAGnostic:AFE?
    DIB_SCPI_CMD_DIAGNOSTIC_AOUT_ALARM_Q = 26, // DIAGnostic:AOUT:ALARm?
    DIB_SCPI_CMD_SENSE_LFREQUENCY = 27, // SENSe:LFRequency
    DIB_SCPI_CMD_SENSE_LFREQUENCY_Q = 28, // SENSe:LFRequency?
    DIB_SCPI_CMD_SOURCE_FUNCTION_ON = 29, // SOURce:FUNCtion[:ON]
    DIB_SCPI_CMD_SOURCE_FUNCTION_ON_Q = 30, // SOURce:FUNCtion[:ON]?
    DIB_SCPI_CMD_SOURCE_VOLTAGE_DC_RANGE = 31, // SOURce:VOLTage[:DC]:RANGe
    DIB_SCPI_CMD_SOURCE_VOLTAGE_DC_RANGE_Q = 32, // SOURce:VOLTage[:DC]:RANGe?
    DIB_SCPI_CMD_SOURCE_CURRENT_DC_RANGE = 33, // SOURce:CURRent[:DC]:RANGe
    DIB_SCPI_CMD_SOURCE_CURRENT_DC_RANGE_Q = 34, // SOURce:CURRent[:DC]:RANGe?
    DIB_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_AMPLITUDE = 35, // [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]
    DIB_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_AMPLITUDE_Q = 36, // [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]?
    DIB_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_AMPLITUDE = 37, // [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]
    DIB_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_AMPLITUDE_Q = 38, // [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]?
    DIB_SCPI_CMD_OUTPUT_STATE = 39, // OUTPut[:STATe]
    DIB_SCPI_CMD_OUTPUT_STATE_Q = 40, // OUTPut[:STATe]?
    DIB_SCPI_CMD_SOURCE_PWM_STATE = 41, // SOURce:PWM:STATe
    DIB_SCPI_CMD_SOURCE_PWM_STATE_Q = 42, // SOURce:PWM:STATe?
    DIB_SCPI_CMD_SOURCE_PWM_FREQUENCY = 43, // SOURce:PWM:FREQuency
    DIB_SCPI_CMD_SOURCE_PWM_FREQUENCY_Q = 44, // SOURce:PWM:FREQuency?
    DIB_SCPI_CMD_SOURCE_PWM_DUTY = 45, // SOURce:PWM:DUTY
    DIB_SCPI_CMD_SOURCE_PWM_DUTY_Q = 46, // SOURce:PWM:DUTY?
    DIB_SCPI_CMD_SOURCE_VOLTAGE_MODE = 47, // [SOURce#]:VOLTage:MODE
    DIB_SCPI_CMD_SOURCE_VOLTAGE_MODE_Q = 48, // [SOURce#]:VOLTage:MODE?
    DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_SHAPE = 49, // [SOURce#]:VOLTage:FUNCtion:SHAPe
    DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_SHAPE_Q = 50, // [SOURce#]:VOLTage:FUNCtion:SHAPe?
    DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_FREQUENCY = 51, // [SOURce#]:VOLTage:FUNCtion:FREQuency
    DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_FREQUENCY_Q = 52, // [SOURce#]:VOLTage:FUNCtion:FREQuency?
    DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_PHASESHIFT = 53, // [SOURce#]:VOLTage:FUNCtion:PHASeshift
    DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_PHASESHIFT_Q = 54, // [SOURce#]:VOLTage:FUNCtion:PHASeshift?
    DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_AMPLITUDE = 55, // [SOURce#]:VOLTage:FUNCtion:AMPLitude
    DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_AMPLITUDE_Q = 56, // [SOURce#]:VOLTage:FUNCtion:AMPLitude?
    DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_OFFSET = 57, // [SOURce#]:VOLTage:FUNCtion:OFFSet
    DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_OFFSET_Q = 58, // [SOURce#]:VOLTage:FUNCtion:OFFSet?
    DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_DUTY = 59, // [SOURce#]:VOLTage:FUNCtion:DUTY
    DIB_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_DUTY_Q = 60, // [SOURce#]:VOLTage:FUNCtion:DUTY?
    DIB_SCPI_CMD_SOURCE_CURRENT_MODE = 61, // [SOURce#]:CURRent:MODE
    DIB_SCPI_CMD_SOURCE_CURRENT_MODE_Q = 62, // [SOURce#]:CURRent:MODE?
    DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_SHAPE = 63, // [SOURce#]:CURRent:FUNCtion:SHAPe
    DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_SHAPE_Q = 64, // [SOURce#]:CURRent:FUNCtion:SHAPe?
    DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_FREQUENCY = 65, // [SOURce#]:CURRent:FUNCtion:FREQuency
    DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_FREQUENCY_Q = 66, // [SOURce#]:CURRent:FUNCtion:FREQuency?
    DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_PHASESHIFT = 67, // [SOURce#]:CURRent:FUNCtion:PHASeshift
    DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_PHASESHIFT_Q = 68, // [SOURce#]:CURRent:FUNCtion:PHASeshift?
    DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_AMPLITUDE = 69, // [SOURce#]:CURRent:FUNCtion:AMPLitude
    DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_AMPLITUDE_Q = 70, // [SOURce#]:CURRent:FUNCtion:AMPLitude?
    DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_OFFSET = 71, // [SOURce#]:CURRent:FUNCtion:OFFSet
    DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_OFFSET_Q = 72, // [SOURce#]:CURRent:FUNCtion:OFFSet?
    DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_DUTY = 73, // [SOURce#]:CURRent:FUNCtion:DUTY
    DIB_SCPI_CMD_SOURCE_CURRENT_FUNCTION_DUTY_Q = 74, // [SOURce#]:CURRent:FUNCtion:DUTY?
    DIB_SCPI_CMD_SOURCE_DIGITAL_MODE = 75, // SOURce:DIGital:MODE
    DIB_SCPI_CMD_SOURCE_DIGITAL_MODE_Q = 76, // SOURce:DIGital:MODE?
    DIB_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_SHAPE = 77, // SOURce:DIGital:FUNCtion:SHAPe
    DIB_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_SHAPE_Q = 78, // SOURce:DIGital:FUNCtion:SHAPe?
    DIB_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_FREQUENCY = 79, // SOURce:DIGital:FUNCtion:FREQuency
    DIB_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_FREQUENCY_Q = 80, // SOURce:DIGital:FUNCtion:FREQuency?
    DIB_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_PHASESHIFT = 81, // SOURce:DIGital:FUNCtion:PHASeshift
    DIB_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_PHASESHIFT_Q = 82, // SOURce:DIGital:FUNCtion:PHASeshift?
    DIB_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_DUTY = 83, // SOURce:DIGital:FUNCtion:DUTY
    DIB_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_DUTY_Q = 84, // SOURce:DIGital:FUNCtion:DUTY?
    DIB_SCPI_CMD_SYSTEM_CHANNEL_FUNCTION_CATALOG_Q = 85, // SYSTem:CHANnel:FUNCtion[:CATalog]?
    DIB_SCPI_CMD_CALIBRATION_MODE = 86, // CALibration[:MODE]
    DIB_SCPI_CMD_CALIBRATION_MODE_Q = 87, // CALibration[:MODE]?
    DIB_SCPI_CMD_CALIBRATION_VOLTAGE_LEVEL = 88, // CALibration:VOLTage:LEVel
    DIB_SCPI_CMD_CALIBRATION_VOLTAGE_DATA = 89, // CALibration:VOLTage[:DATA]
    DIB_SCPI_CMD_CALIBRATION_VOLTAGE_MEASURE_Q = 90, // CALibration:VOLTage:MEASure?
    DIB_SCPI_CMD_CALIBRATION_CURRENT_LEVEL = 91, // CALibration:CURRent:LEVel
    DIB_SCPI_CMD_CALIBRATION_CURRENT_DATA = 92, // CALibration:CURRent[:DATA]
    DIB_SCPI_CMD_CALIBRATION_CURRENT_MEASURE_Q = 93, // CALibration:CURRent:MEASure?
    DIB_SCPI_CMD_CALIBRATION_REMARK = 94, // CALibration:REMark
    DIB_SCPI_CMD_CALIBRATION_REMARK_Q = 95, // CALibration:REMark?
    DIB_SCPI_CMD_CALIBRATION_SAVE = 96, // CALibration:SAVE
    DIB_SCPI_CMD_CALIBRATION_STATE = 97, // CALibration:STATe
    DIB_SCPI_CMD_CALIBRATION_STATE_Q = 98, // CALibration:STATe?
    DIB_SCPI_CMD_CALIBRATION_CLEAR = 99, // CALibration:CLEar
    DIB_SCPI_CMD_DIAGNOSTIC_INFORMATION_CALIBRATION_Q = 100, // DIAGnostic[:INFOrmation]:CALibration?
    DIB_SCPI_CMD_SENSE_ACANALYSIS_STATE = 101, // SENSe:ACANalysis[:STATe]
    DIB_SCPI_CMD_SENSE_ACANALYSIS_STATE_Q = 102, // SENSe:ACANalysis[:STATe]?
    DIB_SCPI_CMD_SENSE_ACANALYSIS_PAIR = 103, // SENSe:ACANalysis:PAIR
    DIB_SCPI_CMD_SENSE_ACANALYSIS_PAIR_Q = 104, // SENSe:ACANalysis:PAIR?
    DIB_SCPI_CMD_SENSE_ACANALYSIS_RESET = 105, // SENSe:ACANalysis:RESet
    DIB_SCPI_CMD_MEASURE_ACANALYSIS_Q = 106, // MEASure:ACANalysis?
    DIB_SCPI_CMD_MEASURE_ACANALYSIS_EFFICIENCY_Q = 107, // MEASure:ACANalysis:EFFiciency?
    DIB_SCPI_CMD_SYSTEM_CHANNEL_CATALOG_Q = 108, // SYSTem:CHANnel:CATalog?
    DIB_SCPI_CMD_CORE_STB_Q = 109, // *STB?
    DIB_SCPI_CMD_STATUS_INSTRUMENT_ISUMMARY_Q = 110, // STATus:INSTrument:ISUMmary?
    DIB_SCPI_CMD_SYSTEM_EVENT_NEXT_Q = 111, // SYSTem:EVENt[:NEXT]?
    DIB_SCPI_CMD_INITIATE_IMMEDIATE = 112, // INITiate[:IMMediate]
    DIB_SCPI_CMD_CORE_TRG = 113, // *TRG
    DIB_SCPI_CMD_ABORT = 114, // ABORt
    DIB_SCPI_CMD_TRIGGER_STATE_Q = 115, // TRIGger:STATe?
    DIB_SCPI_CMD_CORE_RST = 116, // *RST
    DIB_SCPI_CMD_SYSTEM_DATE = 117, // SYSTem:DATE
    DIB_SCPI_CMD_SYSTEM_TIME = 118, // SYSTem:TIME
    DIB_SCPI_NUM_COMMANDS = 119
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

// SENSe:NPLCycles
//   nplc: NUMBER
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseNplcycles(dib_scpi_req_t *req, dib_scpi_number_t nplc, const dib_scpi_channel_list_t *chanlist);

// SENSe:NPLCycles?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseNplcyclesQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SENSe:APERture
//   aperture: NUMBER
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseAperture(dib_scpi_req_t *req, dib_scpi_number_t aperture, const dib_scpi_channel_list_t *chanlist);

// SENSe:APERture?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseApertureQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SENSe:VOLTage[:DC]:RANGe:UPPer?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseVoltageDcRangeUpperQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SENSe:CURRent[:DC]:RANGe:UPPer?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseCurrentDcRangeUpperQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SENSe:DIGital:RANGe
//   range: CHOICE
int scpi_cmd_senseDigitalRange(dib_scpi_req_t *req, int32_t range);

// SENSe:DIGital:RANGe?
int scpi_cmd_senseDigitalRangeQ(dib_scpi_req_t *req);

// SENSe:DIGital:SPEed
//   speed: CHOICE
int scpi_cmd_senseDigitalSpeed(dib_scpi_req_t *req, int32_t speed);

// SENSe:DIGital:SPEed?
int scpi_cmd_senseDigitalSpeedQ(dib_scpi_req_t *req);

// SOURce:BIAS[:STATe]
//   state: BOOL
int scpi_cmd_sourceBiasState(dib_scpi_req_t *req, bool state);

// SOURce:BIAS[:STATe]?
int scpi_cmd_sourceBiasStateQ(dib_scpi_req_t *req);

// DIAGnostic:AFE?
int scpi_cmd_diagnosticAfeQ(dib_scpi_req_t *req);

// DIAGnostic:AOUT:ALARm?
int scpi_cmd_diagnosticAoutAlarmQ(dib_scpi_req_t *req);

// SENSe:LFRequency
//   frequency: INT32
int scpi_cmd_senseLfrequency(dib_scpi_req_t *req, int32_t frequency);

// SENSe:LFRequency?
int scpi_cmd_senseLfrequencyQ(dib_scpi_req_t *req);

// SOURce:FUNCtion[:ON]
//   mode: CHOICE
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourceFunctionOn(dib_scpi_req_t *req, int32_t mode, const dib_scpi_channel_list_t *chanlist);

// SOURce:FUNCtion[:ON]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourceFunctionOnQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SOURce:VOLTage[:DC]:RANGe
//   range: INT32
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourceVoltageDcRange(dib_scpi_req_t *req, int32_t range, const dib_scpi_channel_list_t *chanlist);

// SOURce:VOLTage[:DC]:RANGe?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourceVoltageDcRangeQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SOURce:CURRent[:DC]:RANGe
//   range: INT32
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourceCurrentDcRange(dib_scpi_req_t *req, int32_t range, const dib_scpi_channel_list_t *chanlist);

// SOURce:CURRent[:DC]:RANGe?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourceCurrentDcRangeQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   voltage: NUMBER
int scpi_cmd_sourceVoltageLevelImmediateAmplitude(dib_scpi_req_t *req, uint8_t channel, dib_scpi_number_t voltage);

// [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageLevelImmediateAmplitudeQ(dib_scpi_req_t *req, uint8_t channel, const dib_scpi_number_t *value);

// [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   current: NUMBER
int scpi_cmd_sourceCurrentLevelImmediateAmplitude(dib_scpi_req_t *req, uint8_t channel, dib_scpi_number_t current);

// [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentLevelImmediateAmplitudeQ(dib_scpi_req_t *req, uint8_t channel, const dib_scpi_number_t *value);

// OUTPut[:STATe]
//   enable: BOOL
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_outputState(dib_scpi_req_t *req, bool enable, const dib_scpi_channel_list_t *chanlist);

// OUTPut[:STATe]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_outputStateQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SOURce:PWM:STATe
//   state: BOOL
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourcePwmState(dib_scpi_req_t *req, bool state, const dib_scpi_channel_list_t *chanlist);

// SOURce:PWM:STATe?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourcePwmStateQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SOURce:PWM:FREQuency
//   frequency: NUMBER
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourcePwmFrequency(dib_scpi_req_t *req, dib_scpi_number_t frequency, const dib_scpi_channel_list_t *chanlist);

// SOURce:PWM:FREQuency?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourcePwmFrequencyQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SOURce:PWM:DUTY
//   duty: NUMBER
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourcePwmDuty(dib_scpi_req_t *req, dib_scpi_number_t duty, const dib_scpi_channel_list_t *chanlist);

// SOURce:PWM:DUTY?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourcePwmDutyQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// [SOURce#]:VOLTage:MODE
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   mode: CHOICE
int scpi_cmd_sourceVoltageMode(dib_scpi_req_t *req, uint8_t channel, int32_t mode);

// [SOURce#]:VOLTage:MODE?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceVoltageModeQ(dib_scpi_req_t *req, uint8_t channel);

// [SOURce#]:VOLTage:FUNCtion:SHAPe
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   shape: CHOICE
int scpi_cmd_sourceVoltageFunctionShape(dib_scpi_req_t *req, uint8_t channel, int32_t shape);

// [SOURce#]:VOLTage:FUNCtion:SHAPe?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceVoltageFunctionShapeQ(dib_scpi_req_t *req, uint8_t channel);

// [SOURce#]:VOLTage:FUNCtion:FREQuency
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   frequency: NUMBER
int scpi_cmd_sourceVoltageFunctionFrequency(dib_scpi_req_t *req, uint8_t channel, dib_scpi_number_t frequency);

// [SOURce#]:VOLTage:FUNCtion:FREQuency?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageFunctionFrequencyQ(dib_scpi_req_t *req, uint8_t channel, const dib_scpi_number_t *value);

// [SOURce#]:VOLTage:FUNCtion:PHASeshift
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   phaseShift: NUMBER
int scpi_cmd_sourceVoltageFunctionPhaseshift(dib_scpi_req_t *req, uint8_t channel, dib_scpi_number_t phaseShift);

// [SOURce#]:VOLTage:FUNCtion:PHASeshift?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageFunctionPhaseshiftQ(dib_scpi_req_t *req, uint8_t channel, const dib_scpi_number_t *value);

// [SOURce#]:VOLTage:FUNCtion:AMPLitude
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   amplitude: NUMBER
int scpi_cmd_sourceVoltageFunctionAmplitude(dib_scpi_req_t *req, uint8_t channel, dib_scpi_number_t amplitude);

// [SOURce#]:VOLTage:FUNCtion:AMPLitude?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageFunctionAmplitudeQ(dib_scpi_req_t *req, uint8_t channel, const dib_scpi_number_t *value);

// [SOURce#]:VOLTage:FUNCtion:OFFSet
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   offset: NUMBER
int scpi_cmd_sourceVoltageFunctionOffset(dib_scpi_req_t *req, uint8_t channel, dib_scpi_number_t offset);

// [SOURce#]:VOLTage:FUNCtion:OFFSet?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageFunctionOffsetQ(dib_scpi_req_t *req, uint8_t channel, const dib_scpi_number_t *value);

// [SOURce#]:VOLTage:FUNCtion:DUTY
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   duty: NUMBER
int scpi_cmd_sourceVoltageFunctionDuty(dib_scpi_req_t *req, uint8_t channel, dib_scpi_number_t duty);

// [SOURce#]:VOLTage:FUNCtion:DUTY?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageFunctionDutyQ(dib_scpi_req_t *req, uint8_t channel, const dib_scpi_number_t *value);

// [SOURce#]:CURRent:MODE
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   mode: CHOICE
int scpi_cmd_sourceCurrentMode(dib_scpi_req_t *req, uint8_t channel, int32_t mode);

// [SOURce#]:CURRent:MODE?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceCurrentModeQ(dib_scpi_req_t *req, uint8_t channel);

// [SOURce#]:CURRent:FUNCtion:SHAPe
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   shape: CHOICE
int scpi_cmd_sourceCurrentFunctionShape(dib_scpi_req_t *req, uint8_t channel, int32_t shape);

// [SOURce#]:CURRent:FUNCtion:SHAPe?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceCurrentFunctionShapeQ(dib_scpi_req_t *req, uint8_t channel);

// [SOURce#]:CURRent:FUNCtion:FREQuency
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   frequency: NUMBER
int scpi_cmd_sourceCurrentFunctionFrequency(dib_scpi_req_t *req, uint8_t channel, dib_scpi_number_t frequency);

// [SOURce#]:CURRent:FUNCtion:FREQuency?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentFunctionFrequencyQ(dib_scpi_req_t *req, uint8_t channel, const dib_scpi_number_t *value);

// [SOURce#]:CURRent:FUNCtion:PHASeshift
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   phaseShift: NUMBER
int scpi_cmd_sourceCurrentFunctionPhaseshift(dib_scpi_req_t *req, uint8_t channel, dib_scpi_number_t phaseShift);

// [SOURce#]:CURRent:FUNCtion:PHASeshift?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentFunctionPhaseshiftQ(dib_scpi_req_t *req, uint8_t channel, const dib_scpi_number_t *value);

// [SOURce#]:CURRent:FUNCtion:AMPLitude
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   amplitude: NUMBER
int scpi_cmd_sourceCurrentFunctionAmplitude(dib_scpi_req_t *req, uint8_t channel, dib_scpi_number_t amplitude);

// [SOURce#]:CURRent:FUNCtion:AMPLitude?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentFunctionAmplitudeQ(dib_scpi_req_t *req, uint8_t channel, const dib_scpi_number_t *value);

// [SOURce#]:CURRent:FUNCtion:OFFSet
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   offset: NUMBER
int scpi_cmd_sourceCurrentFunctionOffset(dib_scpi_req_t *req, uint8_t channel, dib_scpi_number_t offset);

// [SOURce#]:CURRent:FUNCtion:OFFSet?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentFunctionOffsetQ(dib_scpi_req_t *req, uint8_t channel, const dib_scpi_number_t *value);

// [SOURce#]:CURRent:FUNCtion:DUTY
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   duty: NUMBER
int scpi_cmd_sourceCurrentFunctionDuty(dib_scpi_req_t *req, uint8_t channel, dib_scpi_number_t duty);

// [SOURce#]:CURRent:FUNCtion:DUTY?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentFunctionDutyQ(dib_scpi_req_t *req, uint8_t channel, const dib_scpi_number_t *value);

// SOURce:DIGital:MODE
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   pin: INT32
//   mode: CHOICE
int scpi_cmd_sourceDigitalMode(dib_scpi_req_t *req, uint8_t channel, int32_t pin, int32_t mode);

// SOURce:DIGital:MODE?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   pin: INT32
int scpi_cmd_sourceDigitalModeQ(dib_scpi_req_t *req, uint8_t channel, int32_t pin);

// SOURce:DIGital:FUNCtion:SHAPe
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   pin: INT32
//   shape: CHOICE
int scpi_cmd_sourceDigitalFunctionShape(dib_scpi_req_t *req, uint8_t channel, int32_t pin, int32_t shape);

// SOURce:DIGital:FUNCtion:SHAPe?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   pin: INT32
int scpi_cmd_sourceDigitalFunctionShapeQ(dib_scpi_req_t *req, uint8_t channel, int32_t pin);

// SOURce:DIGital:FUNCtion:FREQuency
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   pin: INT32
//   frequency: NUMBER
int scpi_cmd_sourceDigitalFunctionFrequency(dib_scpi_req_t *req, uint8_t channel, int32_t pin, dib_scpi_number_t frequency);

// SOURce:DIGital:FUNCtion:FREQuency?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   pin: INT32
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceDigitalFunctionFrequencyQ(dib_scpi_req_t *req, uint8_t channel, int32_t pin, const dib_scpi_number_t *value);

// SOURce:DIGital:FUNCtion:PHASeshift
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   pin: INT32
//   phaseShift: NUMBER
int scpi_cmd_sourceDigitalFunctionPhaseshift(dib_scpi_req_t *req, uint8_t channel, int32_t pin, dib_scpi_number_t phaseShift);

// SOURce:DIGital:FUNCtion:PHASeshift?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   pin: INT32
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceDigitalFunctionPhaseshiftQ(dib_scpi_req_t *req, uint8_t channel, int32_t pin, const dib_scpi_number_t *value);

// SOURce:DIGital:FUNCtion:DUTY
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   pin: INT32
//   duty: NUMBER
int scpi_cmd_sourceDigitalFunctionDuty(dib_scpi_req_t *req, uint8_t channel, int32_t pin, dib_scpi_number_t duty);

// SOURce:DIGital:FUNCtion:DUTY?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   pin: INT32
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceDigitalFunctionDutyQ(dib_scpi_req_t *req, uint8_t channel, int32_t pin, const dib_scpi_number_t *value);

// SYSTem:CHANnel:FUNCtion[:CATalog]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_systemChannelFunctionCatalogQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// CALibration[:MODE]
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   state: BOOL
int scpi_cmd_calibrationMode(dib_scpi_req_t *req, uint8_t channel, bool state);

// CALibration[:MODE]?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_calibrationModeQ(dib_scpi_req_t *req, uint8_t channel);

// CALibration:VOLTage:LEVel
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   point: INT32
//   level: NUMBER
int scpi_cmd_calibrationVoltageLevel(dib_scpi_req_t *req, uint8_t channel, int32_t point, dib_scpi_number_t level);

// CALibration:VOLTage[:DATA]
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: NUMBER
int scpi_cmd_calibrationVoltageData(dib_scpi_req_t *req, uint8_t channel, dib_scpi_number_t value);

// CALibration:VOLTage:MEASure?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_calibrationVoltageMeasureQ(dib_scpi_req_t *req, uint8_t channel);

// CALibration:CURRent:LEVel
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   point: INT32
//   level: NUMBER
int scpi_cmd_calibrationCurrentLevel(dib_scpi_req_t *req, uint8_t channel, int32_t point, dib_scpi_number_t level);

// CALibration:CURRent[:DATA]
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   value: NUMBER
int scpi_cmd_calibrationCurrentData(dib_scpi_req_t *req, uint8_t channel, dib_scpi_number_t value);

// CALibration:CURRent:MEASure?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_calibrationCurrentMeasureQ(dib_scpi_req_t *req, uint8_t channel);

// CALibration:REMark
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   remark: STRING
int scpi_cmd_calibrationRemark(dib_scpi_req_t *req, uint8_t channel, dib_scpi_string_t remark);

// CALibration:REMark?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_calibrationRemarkQ(dib_scpi_req_t *req, uint8_t channel);

// CALibration:SAVE
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_calibrationSave(dib_scpi_req_t *req, uint8_t channel);

// CALibration:STATe
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   state: BOOL
int scpi_cmd_calibrationState(dib_scpi_req_t *req, uint8_t channel, bool state);

// CALibration:STATe?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_calibrationStateQ(dib_scpi_req_t *req, uint8_t channel);

// CALibration:CLEar
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_calibrationClear(dib_scpi_req_t *req, uint8_t channel);

// DIAGnostic[:INFOrmation]:CALibration?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_diagnosticInformationCalibrationQ(dib_scpi_req_t *req, const dib_scpi_channel_list_t *chanlist);

// SENSe:ACANalysis[:STATe]
//   state: BOOL
int scpi_cmd_senseAcanalysisState(dib_scpi_req_t *req, bool state);

// SENSe:ACANalysis[:STATe]?
int scpi_cmd_senseAcanalysisStateQ(dib_scpi_req_t *req);

// SENSe:ACANalysis:PAIR
//   pair: CHOICE
int scpi_cmd_senseAcanalysisPair(dib_scpi_req_t *req, int32_t pair);

// SENSe:ACANalysis:PAIR?
int scpi_cmd_senseAcanalysisPairQ(dib_scpi_req_t *req);

// SENSe:ACANalysis:RESet
int scpi_cmd_senseAcanalysisReset(dib_scpi_req_t *req);

// MEASure:ACANalysis?
int scpi_cmd_measureAcanalysisQ(dib_scpi_req_t *req);

// MEASure:ACANalysis:EFFiciency?
//   formula: CHOICE
int scpi_cmd_measureAcanalysisEfficiencyQ(dib_scpi_req_t *req, int32_t formula);

// SYSTem:CHANnel:CATalog?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_systemChannelCatalogQ(dib_scpi_req_t *req, uint8_t channel);

// *STB?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_coreStbQ(dib_scpi_req_t *req, uint8_t channel);

// STATus:INSTrument:ISUMmary?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_statusInstrumentIsummaryQ(dib_scpi_req_t *req, uint8_t channel);

// SYSTem:EVENt[:NEXT]?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_systemEventNextQ(dib_scpi_req_t *req, uint8_t channel);

// INITiate[:IMMediate]
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_initiateImmediate(dib_scpi_req_t *req, uint8_t channel);

// *TRG
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_coreTrg(dib_scpi_req_t *req, uint8_t channel);

// ABORt
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_abort(dib_scpi_req_t *req, uint8_t channel);

// TRIGger:STATe?
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_triggerStateQ(dib_scpi_req_t *req, uint8_t channel);

// *RST
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
int scpi_cmd_coreRst(dib_scpi_req_t *req, uint8_t channel);

// SYSTem:DATE
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   year: INT32
//   month: INT32
//   day: INT32
int scpi_cmd_systemDate(dib_scpi_req_t *req, uint8_t channel, int32_t year, int32_t month, int32_t day);

// SYSTem:TIME
//   channel: module channel index, BB3P_SCPI_NO_CHANNEL if none
//   hour: INT32
//   minute: INT32
//   second: INT32
int scpi_cmd_systemTime(dib_scpi_req_t *req, uint8_t channel, int32_t hour, int32_t minute, int32_t second);

#endif // DIB_SCPI_H