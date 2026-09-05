#ifndef MODULE_SCPI_H
#define MODULE_SCPI_H

#include "../../../../eez-bb3plus-cm5-firmware/eez-bb3plus-module-interface/bb3-module.h"

#include <stdbool.h>
#include <stdint.h>

#define MODULE_SCPI_MAX_MESSAGE_SIZE 1024
#define MODULE_SCPI_MAX_ERRORS 8

// handler result
#define MODULE_SCPI_OK 0
#define MODULE_SCPI_ERR -1

// standard SCPI error codes for module_scpi_error_push
#define MODULE_SCPI_ERROR_DATA_TYPE_ERROR -104
#define MODULE_SCPI_ERROR_PARAMETER_NOT_ALLOWED -108
#define MODULE_SCPI_ERROR_MISSING_PARAMETER -109
#define MODULE_SCPI_ERROR_UNDEFINED_HEADER -113
#define MODULE_SCPI_ERROR_INVALID_SUFFIX -131
#define MODULE_SCPI_ERROR_EXECUTION_ERROR -200
#define MODULE_SCPI_ERROR_SETTINGS_CONFLICT -221
#define MODULE_SCPI_ERROR_DATA_OUT_OF_RANGE -222
#define MODULE_SCPI_ERROR_TOO_MUCH_DATA -223
#define MODULE_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE -224
#define MODULE_SCPI_ERROR_HARDWARE_ERROR -240
#define MODULE_SCPI_ERROR_HARDWARE_MISSING -241

typedef struct {
    uint8_t special; // BB3_SCPI_NUMBER_..., BB3_SCPI_NUMBER_VALUE if value is set
    double value;    // in base unit (V, A, s, ...)
} module_scpi_number_t;

// not NUL terminated
typedef struct {
    const char *data;
    uint16_t length;
} module_scpi_string_t;

typedef struct {
    const uint8_t *data;
    uint32_t length;
} module_scpi_block_t;

typedef struct {
    const uint8_t *channels; // module channel indexes
    uint8_t count;
} module_scpi_channel_list_t;

// list parameter, use module_scpi_list_get to get the values
typedef struct {
    const uint8_t *data;
    uint32_t length;
    uint16_t count;
} module_scpi_list_t;

typedef struct {
    uint8_t type; // BB3_SCPI_WIRE_TYPE_...
    union {
        int32_t int32;
        module_scpi_number_t number;
        bool boolean;
        int32_t choice;
        module_scpi_string_t string; // STRING and RAW
        module_scpi_block_t block;
        module_scpi_channel_list_t channel_list;
        module_scpi_list_t list;
    } value;
} module_scpi_value_t;

typedef struct module_scpi_req module_scpi_req_t;

enum ModuleScpiCommandId {
    MODULE_SCPI_CMD_MEASURE_DIGITAL_BYTE_Q = 0, // MEASure:DIGital[:BYTE]?
    MODULE_SCPI_CMD_SOURCE_DIGITAL_DATA_BYTE = 1, // SOURce:DIGital:DATA[:BYTE]
    MODULE_SCPI_CMD_SOURCE_DIGITAL_DATA_BYTE_Q = 2, // SOURce:DIGital:DATA[:BYTE]?
    MODULE_SCPI_CMD_MEASURE_SCALAR_VOLTAGE_DC_Q = 3, // MEASure[:SCALar][:VOLTage][:DC]?
    MODULE_SCPI_CMD_MEASURE_SCALAR_CURRENT_DC_Q = 4, // MEASure[:SCALar]:CURRent[:DC]?
    MODULE_SCPI_CMD_SENSE_FUNCTION_ON = 5, // SENSe:FUNCtion[:ON]
    MODULE_SCPI_CMD_SENSE_FUNCTION_ON_Q = 6, // SENSe:FUNCtion[:ON]?
    MODULE_SCPI_CMD_SENSE_VOLTAGE_DC_RANGE = 7, // SENSe:VOLTage[:DC]:RANGe
    MODULE_SCPI_CMD_SENSE_VOLTAGE_DC_RANGE_Q = 8, // SENSe:VOLTage[:DC]:RANGe?
    MODULE_SCPI_CMD_SENSE_CURRENT_DC_RANGE = 9, // SENSe:CURRent[:DC]:RANGe
    MODULE_SCPI_CMD_SENSE_CURRENT_DC_RANGE_Q = 10, // SENSe:CURRent[:DC]:RANGe?
    MODULE_SCPI_CMD_SENSE_AVERAGE_COUNT = 11, // SENSe:AVERage:COUNt
    MODULE_SCPI_CMD_SENSE_AVERAGE_COUNT_Q = 12, // SENSe:AVERage:COUNt?
    MODULE_SCPI_CMD_SENSE_NPLCYCLES = 13, // SENSe:NPLCycles
    MODULE_SCPI_CMD_SENSE_NPLCYCLES_Q = 14, // SENSe:NPLCycles?
    MODULE_SCPI_CMD_SENSE_APERTURE = 15, // SENSe:APERture
    MODULE_SCPI_CMD_SENSE_APERTURE_Q = 16, // SENSe:APERture?
    MODULE_SCPI_CMD_SENSE_VOLTAGE_DC_RANGE_UPPER_Q = 17, // SENSe:VOLTage[:DC]:RANGe:UPPer?
    MODULE_SCPI_CMD_SENSE_CURRENT_DC_RANGE_UPPER_Q = 18, // SENSe:CURRent[:DC]:RANGe:UPPer?
    MODULE_SCPI_CMD_SENSE_DIGITAL_RANGE = 19, // SENSe:DIGital:RANGe
    MODULE_SCPI_CMD_SENSE_DIGITAL_RANGE_Q = 20, // SENSe:DIGital:RANGe?
    MODULE_SCPI_CMD_SENSE_DIGITAL_SPEED = 21, // SENSe:DIGital:SPEed
    MODULE_SCPI_CMD_SENSE_DIGITAL_SPEED_Q = 22, // SENSe:DIGital:SPEed?
    MODULE_SCPI_CMD_SOURCE_BIAS_STATE = 23, // SOURce:BIAS[:STATe]
    MODULE_SCPI_CMD_SOURCE_BIAS_STATE_Q = 24, // SOURce:BIAS[:STATe]?
    MODULE_SCPI_CMD_DIAGNOSTIC_AFE_Q = 25, // DIAGnostic:AFE?
    MODULE_SCPI_CMD_DIAGNOSTIC_AOUT_ALARM_Q = 26, // DIAGnostic:AOUT:ALARm?
    MODULE_SCPI_CMD_SENSE_LFREQUENCY = 27, // SENSe:LFRequency
    MODULE_SCPI_CMD_SENSE_LFREQUENCY_Q = 28, // SENSe:LFRequency?
    MODULE_SCPI_CMD_SOURCE_FUNCTION_ON = 29, // SOURce:FUNCtion[:ON]
    MODULE_SCPI_CMD_SOURCE_FUNCTION_ON_Q = 30, // SOURce:FUNCtion[:ON]?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_DC_RANGE = 31, // SOURce:VOLTage[:DC]:RANGe
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_DC_RANGE_Q = 32, // SOURce:VOLTage[:DC]:RANGe?
    MODULE_SCPI_CMD_SOURCE_CURRENT_DC_RANGE = 33, // SOURce:CURRent[:DC]:RANGe
    MODULE_SCPI_CMD_SOURCE_CURRENT_DC_RANGE_Q = 34, // SOURce:CURRent[:DC]:RANGe?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_AMPLITUDE = 35, // [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_AMPLITUDE_Q = 36, // [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]?
    MODULE_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_AMPLITUDE = 37, // [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]
    MODULE_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_AMPLITUDE_Q = 38, // [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]?
    MODULE_SCPI_CMD_OUTPUT_STATE = 39, // OUTPut[:STATe]
    MODULE_SCPI_CMD_OUTPUT_STATE_Q = 40, // OUTPut[:STATe]?
    MODULE_SCPI_CMD_SOURCE_PWM_STATE = 41, // SOURce:PWM:STATe
    MODULE_SCPI_CMD_SOURCE_PWM_STATE_Q = 42, // SOURce:PWM:STATe?
    MODULE_SCPI_CMD_SOURCE_PWM_FREQUENCY = 43, // SOURce:PWM:FREQuency
    MODULE_SCPI_CMD_SOURCE_PWM_FREQUENCY_Q = 44, // SOURce:PWM:FREQuency?
    MODULE_SCPI_CMD_SOURCE_PWM_DUTY = 45, // SOURce:PWM:DUTY
    MODULE_SCPI_CMD_SOURCE_PWM_DUTY_Q = 46, // SOURce:PWM:DUTY?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_MODE = 47, // [SOURce#]:VOLTage:MODE
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_MODE_Q = 48, // [SOURce#]:VOLTage:MODE?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_SHAPE = 49, // [SOURce#]:VOLTage:FUNCtion:SHAPe
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_SHAPE_Q = 50, // [SOURce#]:VOLTage:FUNCtion:SHAPe?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_FREQUENCY = 51, // [SOURce#]:VOLTage:FUNCtion:FREQuency
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_FREQUENCY_Q = 52, // [SOURce#]:VOLTage:FUNCtion:FREQuency?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_PHASESHIFT = 53, // [SOURce#]:VOLTage:FUNCtion:PHASeshift
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_PHASESHIFT_Q = 54, // [SOURce#]:VOLTage:FUNCtion:PHASeshift?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_AMPLITUDE = 55, // [SOURce#]:VOLTage:FUNCtion:AMPLitude
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_AMPLITUDE_Q = 56, // [SOURce#]:VOLTage:FUNCtion:AMPLitude?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_OFFSET = 57, // [SOURce#]:VOLTage:FUNCtion:OFFSet
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_OFFSET_Q = 58, // [SOURce#]:VOLTage:FUNCtion:OFFSet?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_DUTY = 59, // [SOURce#]:VOLTage:FUNCtion:DUTY
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_DUTY_Q = 60, // [SOURce#]:VOLTage:FUNCtion:DUTY?
    MODULE_SCPI_CMD_SOURCE_CURRENT_MODE = 61, // [SOURce#]:CURRent:MODE
    MODULE_SCPI_CMD_SOURCE_CURRENT_MODE_Q = 62, // [SOURce#]:CURRent:MODE?
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_SHAPE = 63, // [SOURce#]:CURRent:FUNCtion:SHAPe
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_SHAPE_Q = 64, // [SOURce#]:CURRent:FUNCtion:SHAPe?
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_FREQUENCY = 65, // [SOURce#]:CURRent:FUNCtion:FREQuency
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_FREQUENCY_Q = 66, // [SOURce#]:CURRent:FUNCtion:FREQuency?
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_PHASESHIFT = 67, // [SOURce#]:CURRent:FUNCtion:PHASeshift
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_PHASESHIFT_Q = 68, // [SOURce#]:CURRent:FUNCtion:PHASeshift?
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_AMPLITUDE = 69, // [SOURce#]:CURRent:FUNCtion:AMPLitude
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_AMPLITUDE_Q = 70, // [SOURce#]:CURRent:FUNCtion:AMPLitude?
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_OFFSET = 71, // [SOURce#]:CURRent:FUNCtion:OFFSet
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_OFFSET_Q = 72, // [SOURce#]:CURRent:FUNCtion:OFFSet?
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_DUTY = 73, // [SOURce#]:CURRent:FUNCtion:DUTY
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_DUTY_Q = 74, // [SOURce#]:CURRent:FUNCtion:DUTY?
    MODULE_SCPI_CMD_SOURCE_DIGITAL_MODE = 75, // SOURce:DIGital:MODE
    MODULE_SCPI_CMD_SOURCE_DIGITAL_MODE_Q = 76, // SOURce:DIGital:MODE?
    MODULE_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_SHAPE = 77, // SOURce:DIGital:FUNCtion:SHAPe
    MODULE_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_SHAPE_Q = 78, // SOURce:DIGital:FUNCtion:SHAPe?
    MODULE_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_FREQUENCY = 79, // SOURce:DIGital:FUNCtion:FREQuency
    MODULE_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_FREQUENCY_Q = 80, // SOURce:DIGital:FUNCtion:FREQuency?
    MODULE_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_PHASESHIFT = 81, // SOURce:DIGital:FUNCtion:PHASeshift
    MODULE_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_PHASESHIFT_Q = 82, // SOURce:DIGital:FUNCtion:PHASeshift?
    MODULE_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_DUTY = 83, // SOURce:DIGital:FUNCtion:DUTY
    MODULE_SCPI_CMD_SOURCE_DIGITAL_FUNCTION_DUTY_Q = 84, // SOURce:DIGital:FUNCtion:DUTY?
    MODULE_SCPI_CMD_SYSTEM_CHANNEL_FUNCTION_CATALOG_Q = 85, // SYSTem:CHANnel:FUNCtion[:CATalog]?
    MODULE_SCPI_CMD_CALIBRATION_MODE = 86, // CALibration[:MODE]
    MODULE_SCPI_CMD_CALIBRATION_MODE_Q = 87, // CALibration[:MODE]?
    MODULE_SCPI_CMD_CALIBRATION_VOLTAGE_LEVEL = 88, // CALibration:VOLTage:LEVel
    MODULE_SCPI_CMD_CALIBRATION_VOLTAGE_DATA = 89, // CALibration:VOLTage[:DATA]
    MODULE_SCPI_CMD_CALIBRATION_VOLTAGE_MEASURE_Q = 90, // CALibration:VOLTage:MEASure?
    MODULE_SCPI_CMD_CALIBRATION_CURRENT_LEVEL = 91, // CALibration:CURRent:LEVel
    MODULE_SCPI_CMD_CALIBRATION_CURRENT_DATA = 92, // CALibration:CURRent[:DATA]
    MODULE_SCPI_CMD_CALIBRATION_CURRENT_MEASURE_Q = 93, // CALibration:CURRent:MEASure?
    MODULE_SCPI_CMD_CALIBRATION_REMARK = 94, // CALibration:REMark
    MODULE_SCPI_CMD_CALIBRATION_REMARK_Q = 95, // CALibration:REMark?
    MODULE_SCPI_CMD_CALIBRATION_SAVE = 96, // CALibration:SAVE
    MODULE_SCPI_CMD_CALIBRATION_STATE = 97, // CALibration:STATe
    MODULE_SCPI_CMD_CALIBRATION_STATE_Q = 98, // CALibration:STATe?
    MODULE_SCPI_CMD_CALIBRATION_CLEAR = 99, // CALibration:CLEar
    MODULE_SCPI_CMD_DIAGNOSTIC_INFORMATION_CALIBRATION_Q = 100, // DIAGnostic[:INFOrmation]:CALibration?
    MODULE_SCPI_CMD_SENSE_ACANALYSIS_STATE = 101, // SENSe:ACANalysis[:STATe]
    MODULE_SCPI_CMD_SENSE_ACANALYSIS_STATE_Q = 102, // SENSe:ACANalysis[:STATe]?
    MODULE_SCPI_CMD_SENSE_ACANALYSIS_PAIR = 103, // SENSe:ACANalysis:PAIR
    MODULE_SCPI_CMD_SENSE_ACANALYSIS_PAIR_Q = 104, // SENSe:ACANalysis:PAIR?
    MODULE_SCPI_CMD_SENSE_ACANALYSIS_RESET = 105, // SENSe:ACANalysis:RESet
    MODULE_SCPI_CMD_MEASURE_ACANALYSIS_Q = 106, // MEASure:ACANalysis?
    MODULE_SCPI_CMD_MEASURE_ACANALYSIS_EFFICIENCY_Q = 107, // MEASure:ACANalysis:EFFiciency?
    MODULE_SCPI_CMD_SYSTEM_CHANNEL_CATALOG_Q = 108, // SYSTem:CHANnel:CATalog?
    MODULE_SCPI_CMD_CORE_STB_Q = 109, // *STB?
    MODULE_SCPI_CMD_STATUS_INSTRUMENT_ISUMMARY_Q = 110, // STATus:INSTrument:ISUMmary?
    MODULE_SCPI_CMD_SYSTEM_EVENT_NEXT_Q = 111, // SYSTem:EVENt[:NEXT]?
    MODULE_SCPI_CMD_INITIATE_IMMEDIATE = 112, // INITiate[:IMMediate]
    MODULE_SCPI_CMD_CORE_TRG = 113, // *TRG
    MODULE_SCPI_CMD_ABORT = 114, // ABORt
    MODULE_SCPI_CMD_TRIGGER_STATE_Q = 115, // TRIGger:STATe?
    MODULE_SCPI_CMD_CORE_RST = 116, // *RST
    MODULE_SCPI_CMD_SYSTEM_DATE = 117, // SYSTem:DATE
    MODULE_SCPI_CMD_SYSTEM_TIME = 118, // SYSTem:TIME
    MODULE_SCPI_NUM_COMMANDS = 119
};

// Runtime. module_scpi_on_field and module_scpi_put_response are called while
// handling the frames exchanged with BB3+, module_scpi_poll from the main loop
// (it executes the command handler).
void module_scpi_init(void);
// returns true if the field was BB3_FIELD_TAG_SCPI_REQUEST
bool module_scpi_on_field(uint16_t tag, const uint8_t *value, uint32_t length);
void module_scpi_poll(void);
// Puts the next BB3_FIELD_TAG_SCPI_RESPONSE field (field header included) in
// dst if there is a response to send, returns the number of bytes written.
uint32_t module_scpi_put_response(uint8_t *dst, uint32_t max_length);

// For use in the handlers
uint16_t module_scpi_command_id(const module_scpi_req_t *req);
bool module_scpi_list_get(const module_scpi_list_t *list, uint16_t index, module_scpi_value_t *value);
void module_scpi_error_push(module_scpi_req_t *req, int16_t error);
bool module_scpi_result_int32(module_scpi_req_t *req, int32_t value);
bool module_scpi_result_number(module_scpi_req_t *req, double value);
bool module_scpi_result_bool(module_scpi_req_t *req, bool value);
bool module_scpi_result_choice(module_scpi_req_t *req, int32_t value);
bool module_scpi_result_text(module_scpi_req_t *req, const char *text, uint16_t length);
bool module_scpi_result_raw(module_scpi_req_t *req, const char *text, uint16_t length);
bool module_scpi_result_block(module_scpi_req_t *req, const void *data, uint32_t length);

// Command handlers, implemented by the module. Return MODULE_SCPI_OK or
// MODULE_SCPI_ERR (after module_scpi_error_push). Query handlers write the response
// with module_scpi_result_..., in the order of the response items.
// MEASure:DIGital[:BYTE]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_measureDigitalByteQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SOURce:DIGital:DATA[:BYTE]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: INT32
int scpi_cmd_sourceDigitalDataByte(module_scpi_req_t *req, uint8_t channel, int32_t value);

// SOURce:DIGital:DATA[:BYTE]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceDigitalDataByteQ(module_scpi_req_t *req, uint8_t channel);

// MEASure[:SCALar][:VOLTage][:DC]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_measureScalarVoltageDcQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// MEASure[:SCALar]:CURRent[:DC]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_measureScalarCurrentDcQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SENSe:FUNCtion[:ON]
//   function: CHOICE
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseFunctionOn(module_scpi_req_t *req, int32_t function, const module_scpi_channel_list_t *chanlist);

// SENSe:FUNCtion[:ON]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseFunctionOnQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SENSe:VOLTage[:DC]:RANGe
//   range: INT32
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseVoltageDcRange(module_scpi_req_t *req, int32_t range, const module_scpi_channel_list_t *chanlist);

// SENSe:VOLTage[:DC]:RANGe?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseVoltageDcRangeQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SENSe:CURRent[:DC]:RANGe
//   range: INT32
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseCurrentDcRange(module_scpi_req_t *req, int32_t range, const module_scpi_channel_list_t *chanlist);

// SENSe:CURRent[:DC]:RANGe?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseCurrentDcRangeQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SENSe:AVERage:COUNt
//   count: INT32
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseAverageCount(module_scpi_req_t *req, int32_t count, const module_scpi_channel_list_t *chanlist);

// SENSe:AVERage:COUNt?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseAverageCountQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SENSe:NPLCycles
//   nplc: NUMBER
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseNplcycles(module_scpi_req_t *req, module_scpi_number_t nplc, const module_scpi_channel_list_t *chanlist);

// SENSe:NPLCycles?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseNplcyclesQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SENSe:APERture
//   aperture: NUMBER
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseAperture(module_scpi_req_t *req, module_scpi_number_t aperture, const module_scpi_channel_list_t *chanlist);

// SENSe:APERture?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseApertureQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SENSe:VOLTage[:DC]:RANGe:UPPer?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseVoltageDcRangeUpperQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SENSe:CURRent[:DC]:RANGe:UPPer?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseCurrentDcRangeUpperQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SENSe:DIGital:RANGe
//   range: CHOICE
int scpi_cmd_senseDigitalRange(module_scpi_req_t *req, int32_t range);

// SENSe:DIGital:RANGe?
int scpi_cmd_senseDigitalRangeQ(module_scpi_req_t *req);

// SENSe:DIGital:SPEed
//   speed: CHOICE
int scpi_cmd_senseDigitalSpeed(module_scpi_req_t *req, int32_t speed);

// SENSe:DIGital:SPEed?
int scpi_cmd_senseDigitalSpeedQ(module_scpi_req_t *req);

// SOURce:BIAS[:STATe]
//   state: BOOL
int scpi_cmd_sourceBiasState(module_scpi_req_t *req, bool state);

// SOURce:BIAS[:STATe]?
int scpi_cmd_sourceBiasStateQ(module_scpi_req_t *req);

// DIAGnostic:AFE?
int scpi_cmd_diagnosticAfeQ(module_scpi_req_t *req);

// DIAGnostic:AOUT:ALARm?
int scpi_cmd_diagnosticAoutAlarmQ(module_scpi_req_t *req);

// SENSe:LFRequency
//   frequency: INT32
int scpi_cmd_senseLfrequency(module_scpi_req_t *req, int32_t frequency);

// SENSe:LFRequency?
int scpi_cmd_senseLfrequencyQ(module_scpi_req_t *req);

// SOURce:FUNCtion[:ON]
//   mode: CHOICE
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourceFunctionOn(module_scpi_req_t *req, int32_t mode, const module_scpi_channel_list_t *chanlist);

// SOURce:FUNCtion[:ON]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourceFunctionOnQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SOURce:VOLTage[:DC]:RANGe
//   range: INT32
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourceVoltageDcRange(module_scpi_req_t *req, int32_t range, const module_scpi_channel_list_t *chanlist);

// SOURce:VOLTage[:DC]:RANGe?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourceVoltageDcRangeQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SOURce:CURRent[:DC]:RANGe
//   range: INT32
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourceCurrentDcRange(module_scpi_req_t *req, int32_t range, const module_scpi_channel_list_t *chanlist);

// SOURce:CURRent[:DC]:RANGe?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourceCurrentDcRangeQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   voltage: NUMBER
int scpi_cmd_sourceVoltageLevelImmediateAmplitude(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t voltage);

// [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageLevelImmediateAmplitudeQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   current: NUMBER
int scpi_cmd_sourceCurrentLevelImmediateAmplitude(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t current);

// [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentLevelImmediateAmplitudeQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// OUTPut[:STATe]
//   enable: BOOL
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_outputState(module_scpi_req_t *req, bool enable, const module_scpi_channel_list_t *chanlist);

// OUTPut[:STATe]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_outputStateQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SOURce:PWM:STATe
//   state: BOOL
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourcePwmState(module_scpi_req_t *req, bool state, const module_scpi_channel_list_t *chanlist);

// SOURce:PWM:STATe?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourcePwmStateQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SOURce:PWM:FREQuency
//   frequency: NUMBER
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourcePwmFrequency(module_scpi_req_t *req, module_scpi_number_t frequency, const module_scpi_channel_list_t *chanlist);

// SOURce:PWM:FREQuency?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourcePwmFrequencyQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SOURce:PWM:DUTY
//   duty: NUMBER
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourcePwmDuty(module_scpi_req_t *req, module_scpi_number_t duty, const module_scpi_channel_list_t *chanlist);

// SOURce:PWM:DUTY?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_sourcePwmDutyQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// [SOURce#]:VOLTage:MODE
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   mode: CHOICE
int scpi_cmd_sourceVoltageMode(module_scpi_req_t *req, uint8_t channel, int32_t mode);

// [SOURce#]:VOLTage:MODE?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceVoltageModeQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:VOLTage:FUNCtion:SHAPe
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   shape: CHOICE
int scpi_cmd_sourceVoltageFunctionShape(module_scpi_req_t *req, uint8_t channel, int32_t shape);

// [SOURce#]:VOLTage:FUNCtion:SHAPe?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceVoltageFunctionShapeQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:VOLTage:FUNCtion:FREQuency
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   frequency: NUMBER
int scpi_cmd_sourceVoltageFunctionFrequency(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t frequency);

// [SOURce#]:VOLTage:FUNCtion:FREQuency?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageFunctionFrequencyQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:VOLTage:FUNCtion:PHASeshift
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   phaseShift: NUMBER
int scpi_cmd_sourceVoltageFunctionPhaseshift(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t phaseShift);

// [SOURce#]:VOLTage:FUNCtion:PHASeshift?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageFunctionPhaseshiftQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:VOLTage:FUNCtion:AMPLitude
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   amplitude: NUMBER
int scpi_cmd_sourceVoltageFunctionAmplitude(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t amplitude);

// [SOURce#]:VOLTage:FUNCtion:AMPLitude?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageFunctionAmplitudeQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:VOLTage:FUNCtion:OFFSet
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   offset: NUMBER
int scpi_cmd_sourceVoltageFunctionOffset(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t offset);

// [SOURce#]:VOLTage:FUNCtion:OFFSet?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageFunctionOffsetQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:VOLTage:FUNCtion:DUTY
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   duty: NUMBER
int scpi_cmd_sourceVoltageFunctionDuty(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t duty);

// [SOURce#]:VOLTage:FUNCtion:DUTY?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageFunctionDutyQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:CURRent:MODE
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   mode: CHOICE
int scpi_cmd_sourceCurrentMode(module_scpi_req_t *req, uint8_t channel, int32_t mode);

// [SOURce#]:CURRent:MODE?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceCurrentModeQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:CURRent:FUNCtion:SHAPe
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   shape: CHOICE
int scpi_cmd_sourceCurrentFunctionShape(module_scpi_req_t *req, uint8_t channel, int32_t shape);

// [SOURce#]:CURRent:FUNCtion:SHAPe?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceCurrentFunctionShapeQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:CURRent:FUNCtion:FREQuency
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   frequency: NUMBER
int scpi_cmd_sourceCurrentFunctionFrequency(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t frequency);

// [SOURce#]:CURRent:FUNCtion:FREQuency?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentFunctionFrequencyQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:CURRent:FUNCtion:PHASeshift
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   phaseShift: NUMBER
int scpi_cmd_sourceCurrentFunctionPhaseshift(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t phaseShift);

// [SOURce#]:CURRent:FUNCtion:PHASeshift?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentFunctionPhaseshiftQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:CURRent:FUNCtion:AMPLitude
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   amplitude: NUMBER
int scpi_cmd_sourceCurrentFunctionAmplitude(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t amplitude);

// [SOURce#]:CURRent:FUNCtion:AMPLitude?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentFunctionAmplitudeQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:CURRent:FUNCtion:OFFSet
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   offset: NUMBER
int scpi_cmd_sourceCurrentFunctionOffset(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t offset);

// [SOURce#]:CURRent:FUNCtion:OFFSet?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentFunctionOffsetQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:CURRent:FUNCtion:DUTY
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   duty: NUMBER
int scpi_cmd_sourceCurrentFunctionDuty(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t duty);

// [SOURce#]:CURRent:FUNCtion:DUTY?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentFunctionDutyQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// SOURce:DIGital:MODE
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   pin: INT32
//   mode: CHOICE
int scpi_cmd_sourceDigitalMode(module_scpi_req_t *req, uint8_t channel, int32_t pin, int32_t mode);

// SOURce:DIGital:MODE?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   pin: INT32
int scpi_cmd_sourceDigitalModeQ(module_scpi_req_t *req, uint8_t channel, int32_t pin);

// SOURce:DIGital:FUNCtion:SHAPe
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   pin: INT32
//   shape: CHOICE
int scpi_cmd_sourceDigitalFunctionShape(module_scpi_req_t *req, uint8_t channel, int32_t pin, int32_t shape);

// SOURce:DIGital:FUNCtion:SHAPe?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   pin: INT32
int scpi_cmd_sourceDigitalFunctionShapeQ(module_scpi_req_t *req, uint8_t channel, int32_t pin);

// SOURce:DIGital:FUNCtion:FREQuency
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   pin: INT32
//   frequency: NUMBER
int scpi_cmd_sourceDigitalFunctionFrequency(module_scpi_req_t *req, uint8_t channel, int32_t pin, module_scpi_number_t frequency);

// SOURce:DIGital:FUNCtion:FREQuency?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   pin: INT32
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceDigitalFunctionFrequencyQ(module_scpi_req_t *req, uint8_t channel, int32_t pin, const module_scpi_number_t *value);

// SOURce:DIGital:FUNCtion:PHASeshift
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   pin: INT32
//   phaseShift: NUMBER
int scpi_cmd_sourceDigitalFunctionPhaseshift(module_scpi_req_t *req, uint8_t channel, int32_t pin, module_scpi_number_t phaseShift);

// SOURce:DIGital:FUNCtion:PHASeshift?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   pin: INT32
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceDigitalFunctionPhaseshiftQ(module_scpi_req_t *req, uint8_t channel, int32_t pin, const module_scpi_number_t *value);

// SOURce:DIGital:FUNCtion:DUTY
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   pin: INT32
//   duty: NUMBER
int scpi_cmd_sourceDigitalFunctionDuty(module_scpi_req_t *req, uint8_t channel, int32_t pin, module_scpi_number_t duty);

// SOURce:DIGital:FUNCtion:DUTY?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   pin: INT32
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceDigitalFunctionDutyQ(module_scpi_req_t *req, uint8_t channel, int32_t pin, const module_scpi_number_t *value);

// SYSTem:CHANnel:FUNCtion[:CATalog]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_systemChannelFunctionCatalogQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// CALibration[:MODE]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   state: BOOL
int scpi_cmd_calibrationMode(module_scpi_req_t *req, uint8_t channel, bool state);

// CALibration[:MODE]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_calibrationModeQ(module_scpi_req_t *req, uint8_t channel);

// CALibration:VOLTage:LEVel
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   point: INT32
//   level: NUMBER
int scpi_cmd_calibrationVoltageLevel(module_scpi_req_t *req, uint8_t channel, int32_t point, module_scpi_number_t level);

// CALibration:VOLTage[:DATA]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER
int scpi_cmd_calibrationVoltageData(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value);

// CALibration:VOLTage:MEASure?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_calibrationVoltageMeasureQ(module_scpi_req_t *req, uint8_t channel);

// CALibration:CURRent:LEVel
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   point: INT32
//   level: NUMBER
int scpi_cmd_calibrationCurrentLevel(module_scpi_req_t *req, uint8_t channel, int32_t point, module_scpi_number_t level);

// CALibration:CURRent[:DATA]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER
int scpi_cmd_calibrationCurrentData(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value);

// CALibration:CURRent:MEASure?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_calibrationCurrentMeasureQ(module_scpi_req_t *req, uint8_t channel);

// CALibration:REMark
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   remark: STRING
int scpi_cmd_calibrationRemark(module_scpi_req_t *req, uint8_t channel, module_scpi_string_t remark);

// CALibration:REMark?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_calibrationRemarkQ(module_scpi_req_t *req, uint8_t channel);

// CALibration:SAVE
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_calibrationSave(module_scpi_req_t *req, uint8_t channel);

// CALibration:STATe
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   state: BOOL
int scpi_cmd_calibrationState(module_scpi_req_t *req, uint8_t channel, bool state);

// CALibration:STATe?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_calibrationStateQ(module_scpi_req_t *req, uint8_t channel);

// CALibration:CLEar
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_calibrationClear(module_scpi_req_t *req, uint8_t channel);

// DIAGnostic[:INFOrmation]:CALibration?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_diagnosticInformationCalibrationQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SENSe:ACANalysis[:STATe]
//   state: BOOL
int scpi_cmd_senseAcanalysisState(module_scpi_req_t *req, bool state);

// SENSe:ACANalysis[:STATe]?
int scpi_cmd_senseAcanalysisStateQ(module_scpi_req_t *req);

// SENSe:ACANalysis:PAIR
//   pair: CHOICE
int scpi_cmd_senseAcanalysisPair(module_scpi_req_t *req, int32_t pair);

// SENSe:ACANalysis:PAIR?
int scpi_cmd_senseAcanalysisPairQ(module_scpi_req_t *req);

// SENSe:ACANalysis:RESet
int scpi_cmd_senseAcanalysisReset(module_scpi_req_t *req);

// MEASure:ACANalysis?
int scpi_cmd_measureAcanalysisQ(module_scpi_req_t *req);

// MEASure:ACANalysis:EFFiciency?
//   formula: CHOICE
int scpi_cmd_measureAcanalysisEfficiencyQ(module_scpi_req_t *req, int32_t formula);

// SYSTem:CHANnel:CATalog?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_systemChannelCatalogQ(module_scpi_req_t *req, uint8_t channel);

// *STB?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_coreStbQ(module_scpi_req_t *req, uint8_t channel);

// STATus:INSTrument:ISUMmary?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_statusInstrumentIsummaryQ(module_scpi_req_t *req, uint8_t channel);

// SYSTem:EVENt[:NEXT]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_systemEventNextQ(module_scpi_req_t *req, uint8_t channel);

// INITiate[:IMMediate]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_initiateImmediate(module_scpi_req_t *req, uint8_t channel);

// *TRG
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_coreTrg(module_scpi_req_t *req, uint8_t channel);

// ABORt
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_abort(module_scpi_req_t *req, uint8_t channel);

// TRIGger:STATe?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_triggerStateQ(module_scpi_req_t *req, uint8_t channel);

// *RST
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_coreRst(module_scpi_req_t *req, uint8_t channel);

// SYSTem:DATE
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   year: INT32
//   month: INT32
//   day: INT32
int scpi_cmd_systemDate(module_scpi_req_t *req, uint8_t channel, int32_t year, int32_t month, int32_t day);

// SYSTem:TIME
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   hour: INT32
//   minute: INT32
//   second: INT32
int scpi_cmd_systemTime(module_scpi_req_t *req, uint8_t channel, int32_t hour, int32_t minute, int32_t second);

#endif // MODULE_SCPI_H