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
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_AMPLITUDE = 0, // [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_AMPLITUDE_Q = 1, // [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]?
    MODULE_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_AMPLITUDE = 2, // [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]
    MODULE_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_AMPLITUDE_Q = 3, // [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_STEP_INCREMENT = 4, // [SOURce#]:VOLTage[:LEVel][:IMMediate]:STEP[:INCRement]
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_IMMEDIATE_STEP_INCREMENT_Q = 5, // [SOURce#]:VOLTage[:LEVel][:IMMediate]:STEP[:INCRement]?
    MODULE_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_STEP_INCREMENT = 6, // [SOURce#]:CURRent[:LEVel][:IMMediate]:STEP[:INCRement]
    MODULE_SCPI_CMD_SOURCE_CURRENT_LEVEL_IMMEDIATE_STEP_INCREMENT_Q = 7, // [SOURce#]:CURRent[:LEVel][:IMMediate]:STEP[:INCRement]?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_LIMIT_POSITIVE_IMMEDIATE_AMPLITUDE = 8, // [SOURce#]:VOLTage:LIMit[:POSitive][:IMMediate][:AMPLitude]
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_LIMIT_POSITIVE_IMMEDIATE_AMPLITUDE_Q = 9, // [SOURce#]:VOLTage:LIMit[:POSitive][:IMMediate][:AMPLitude]?
    MODULE_SCPI_CMD_SOURCE_CURRENT_LIMIT_POSITIVE_IMMEDIATE_AMPLITUDE = 10, // [SOURce#]:CURRent:LIMit[:POSitive][:IMMediate][:AMPLitude]
    MODULE_SCPI_CMD_SOURCE_CURRENT_LIMIT_POSITIVE_IMMEDIATE_AMPLITUDE_Q = 11, // [SOURce#]:CURRent:LIMit[:POSitive][:IMMediate][:AMPLitude]?
    MODULE_SCPI_CMD_SOURCE_POWER_LIMIT = 12, // [SOURce#]:POWer:LIMit
    MODULE_SCPI_CMD_SOURCE_POWER_LIMIT_Q = 13, // [SOURce#]:POWer:LIMit?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_SENSE_SOURCE = 14, // [SOURce#]:VOLTage:SENSe[:SOURce]
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_SENSE_SOURCE_Q = 15, // [SOURce#]:VOLTage:SENSe[:SOURce]?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROGRAM_SOURCE = 16, // [SOURce#]:VOLTage:PROGram[:SOURce]
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROGRAM_SOURCE_Q = 17, // [SOURce#]:VOLTage:PROGram[:SOURce]?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_LEVEL = 18, // [SOURce#]:VOLTage:PROTection[:LEVel]
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_LEVEL_Q = 19, // [SOURce#]:VOLTage:PROTection[:LEVel]?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_DELAY_TIME = 20, // [SOURce#]:VOLTage:PROTection:DELay[:TIME]
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_DELAY_TIME_Q = 21, // [SOURce#]:VOLTage:PROTection:DELay[:TIME]?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_STATE = 22, // [SOURce#]:VOLTage:PROTection:STATe
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_STATE_Q = 23, // [SOURce#]:VOLTage:PROTection:STATe?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_TRIPPED_Q = 24, // [SOURce#]:VOLTage:PROTection:TRIPped?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_TYPE = 25, // [SOURce#]:VOLTage:PROTection:TYPE
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_PROTECTION_TYPE_Q = 26, // [SOURce#]:VOLTage:PROTection:TYPE?
    MODULE_SCPI_CMD_SOURCE_CURRENT_PROTECTION_DELAY_TIME = 27, // [SOURce#]:CURRent:PROTection:DELay[:TIME]
    MODULE_SCPI_CMD_SOURCE_CURRENT_PROTECTION_DELAY_TIME_Q = 28, // [SOURce#]:CURRent:PROTection:DELay[:TIME]?
    MODULE_SCPI_CMD_SOURCE_CURRENT_PROTECTION_STATE = 29, // [SOURce#]:CURRent:PROTection:STATe
    MODULE_SCPI_CMD_SOURCE_CURRENT_PROTECTION_STATE_Q = 30, // [SOURce#]:CURRent:PROTection:STATe?
    MODULE_SCPI_CMD_SOURCE_CURRENT_PROTECTION_TRIPPED_Q = 31, // [SOURce#]:CURRent:PROTection:TRIPped?
    MODULE_SCPI_CMD_SOURCE_POWER_PROTECTION_LEVEL = 32, // [SOURce#]:POWer:PROTection[:LEVel]
    MODULE_SCPI_CMD_SOURCE_POWER_PROTECTION_LEVEL_Q = 33, // [SOURce#]:POWer:PROTection[:LEVel]?
    MODULE_SCPI_CMD_SOURCE_POWER_PROTECTION_DELAY_TIME = 34, // [SOURce#]:POWer:PROTection:DELay[:TIME]
    MODULE_SCPI_CMD_SOURCE_POWER_PROTECTION_DELAY_TIME_Q = 35, // [SOURce#]:POWer:PROTection:DELay[:TIME]?
    MODULE_SCPI_CMD_SOURCE_POWER_PROTECTION_STATE = 36, // [SOURce#]:POWer:PROTection:STATe
    MODULE_SCPI_CMD_SOURCE_POWER_PROTECTION_STATE_Q = 37, // [SOURce#]:POWer:PROTection:STATe?
    MODULE_SCPI_CMD_SOURCE_POWER_PROTECTION_TRIPPED_Q = 38, // [SOURce#]:POWer:PROTection:TRIPped?
    MODULE_SCPI_CMD_OUTPUT_STATE = 39, // OUTPut[:STATe]
    MODULE_SCPI_CMD_OUTPUT_STATE_Q = 40, // OUTPut[:STATe]?
    MODULE_SCPI_CMD_OUTPUT_MODE_Q = 41, // OUTPut:MODE?
    MODULE_SCPI_CMD_OUTPUT_PROTECTION_CLEAR = 42, // OUTPut:PROTection:CLEar
    MODULE_SCPI_CMD_APPLY = 43, // APPLy
    MODULE_SCPI_CMD_APPLY_Q = 44, // APPLy?
    MODULE_SCPI_CMD_MEASURE_SCALAR_VOLTAGE_DC_Q = 45, // MEASure[:SCALar][:VOLTage][:DC]?
    MODULE_SCPI_CMD_MEASURE_SCALAR_CURRENT_DC_Q = 46, // MEASure[:SCALar]:CURRent[:DC]?
    MODULE_SCPI_CMD_MEASURE_SCALAR_POWER_DC_Q = 47, // MEASure[:SCALar]:POWer[:DC]?
    MODULE_SCPI_CMD_SENSE_CURRENT_DC_RANGE = 48, // SENSe:CURRent[:DC]:RANGe
    MODULE_SCPI_CMD_SENSE_CURRENT_DC_RANGE_Q = 49, // SENSe:CURRent[:DC]:RANGe?
    MODULE_SCPI_CMD_MEASURE_SCALAR_TEMPERATURE_DC_Q = 50, // MEASure[:SCALar]:TEMPerature[:DC]?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_MODE = 51, // [SOURce#]:VOLTage:MODE
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_MODE_Q = 52, // [SOURce#]:VOLTage:MODE?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_TRIGGERED_AMPLITUDE = 53, // [SOURce#]:VOLTage[:LEVel]:TRIGgered[:AMPLitude]
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_LEVEL_TRIGGERED_AMPLITUDE_Q = 54, // [SOURce#]:VOLTage[:LEVel]:TRIGgered[:AMPLitude]?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_RAMP_DURATION = 55, // [SOURce#]:VOLTage:RAMP:DURation
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_RAMP_DURATION_Q = 56, // [SOURce#]:VOLTage:RAMP:DURation?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_SHAPE = 57, // [SOURce#]:VOLTage:FUNCtion:SHAPe
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_SHAPE_Q = 58, // [SOURce#]:VOLTage:FUNCtion:SHAPe?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_FREQUENCY = 59, // [SOURce#]:VOLTage:FUNCtion:FREQuency
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_FREQUENCY_Q = 60, // [SOURce#]:VOLTage:FUNCtion:FREQuency?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_PHASESHIFT = 61, // [SOURce#]:VOLTage:FUNCtion:PHASeshift
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_PHASESHIFT_Q = 62, // [SOURce#]:VOLTage:FUNCtion:PHASeshift?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_AMPLITUDE = 63, // [SOURce#]:VOLTage:FUNCtion:AMPLitude
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_AMPLITUDE_Q = 64, // [SOURce#]:VOLTage:FUNCtion:AMPLitude?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_OFFSET = 65, // [SOURce#]:VOLTage:FUNCtion:OFFSet
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_OFFSET_Q = 66, // [SOURce#]:VOLTage:FUNCtion:OFFSet?
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_DUTY = 67, // [SOURce#]:VOLTage:FUNCtion:DUTY
    MODULE_SCPI_CMD_SOURCE_VOLTAGE_FUNCTION_DUTY_Q = 68, // [SOURce#]:VOLTage:FUNCtion:DUTY?
    MODULE_SCPI_CMD_SOURCE_CURRENT_MODE = 69, // [SOURce#]:CURRent:MODE
    MODULE_SCPI_CMD_SOURCE_CURRENT_MODE_Q = 70, // [SOURce#]:CURRent:MODE?
    MODULE_SCPI_CMD_SOURCE_CURRENT_LEVEL_TRIGGERED_AMPLITUDE = 71, // [SOURce#]:CURRent[:LEVel]:TRIGgered[:AMPLitude]
    MODULE_SCPI_CMD_SOURCE_CURRENT_LEVEL_TRIGGERED_AMPLITUDE_Q = 72, // [SOURce#]:CURRent[:LEVel]:TRIGgered[:AMPLitude]?
    MODULE_SCPI_CMD_SOURCE_CURRENT_RAMP_DURATION = 73, // [SOURce#]:CURRent:RAMP:DURation
    MODULE_SCPI_CMD_SOURCE_CURRENT_RAMP_DURATION_Q = 74, // [SOURce#]:CURRent:RAMP:DURation?
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_SHAPE = 75, // [SOURce#]:CURRent:FUNCtion:SHAPe
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_SHAPE_Q = 76, // [SOURce#]:CURRent:FUNCtion:SHAPe?
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_FREQUENCY = 77, // [SOURce#]:CURRent:FUNCtion:FREQuency
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_FREQUENCY_Q = 78, // [SOURce#]:CURRent:FUNCtion:FREQuency?
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_PHASESHIFT = 79, // [SOURce#]:CURRent:FUNCtion:PHASeshift
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_PHASESHIFT_Q = 80, // [SOURce#]:CURRent:FUNCtion:PHASeshift?
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_AMPLITUDE = 81, // [SOURce#]:CURRent:FUNCtion:AMPLitude
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_AMPLITUDE_Q = 82, // [SOURce#]:CURRent:FUNCtion:AMPLitude?
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_OFFSET = 83, // [SOURce#]:CURRent:FUNCtion:OFFSet
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_OFFSET_Q = 84, // [SOURce#]:CURRent:FUNCtion:OFFSet?
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_DUTY = 85, // [SOURce#]:CURRent:FUNCtion:DUTY
    MODULE_SCPI_CMD_SOURCE_CURRENT_FUNCTION_DUTY_Q = 86, // [SOURce#]:CURRent:FUNCtion:DUTY?
    MODULE_SCPI_CMD_OUTPUT_STATE_TRIGGERED = 87, // OUTPut[:STATe]:TRIGgered
    MODULE_SCPI_CMD_OUTPUT_STATE_TRIGGERED_Q = 88, // OUTPut[:STATe]:TRIGgered?
    MODULE_SCPI_CMD_OUTPUT_DELAY_DURATION = 89, // OUTPut:DELay:DURation
    MODULE_SCPI_CMD_OUTPUT_DELAY_DURATION_Q = 90, // OUTPut:DELay:DURation?
    MODULE_SCPI_CMD_TRIGGER_SEQUENCE_EXIT_CONDITION = 91, // TRIGger[:SEQuence]:EXIT:CONDition
    MODULE_SCPI_CMD_TRIGGER_SEQUENCE_EXIT_CONDITION_Q = 92, // TRIGger[:SEQuence]:EXIT:CONDition?
    MODULE_SCPI_CMD_SOURCE_LIST_BUFFER_CAPABILITY_Q = 93, // [SOURce#]:LIST:BUFFer:CAPability?
    MODULE_SCPI_CMD_SOURCE_LIST_BUFFER_DEFINE = 94, // [SOURce#]:LIST:BUFFer:DEFine
    MODULE_SCPI_CMD_SOURCE_LIST_BUFFER_DATA = 95, // [SOURce#]:LIST:BUFFer:DATA
    MODULE_SCPI_CMD_SOURCE_LIST_BUFFER_STATE_Q = 96, // [SOURce#]:LIST:BUFFer:STATe?
    MODULE_SCPI_CMD_SYSTEM_CHANNEL_FUNCTION_CATALOG_Q = 97, // SYSTem:CHANnel:FUNCtion[:CATalog]?
    MODULE_SCPI_CMD_CALIBRATION_MODE = 98, // CALibration[:MODE]
    MODULE_SCPI_CMD_CALIBRATION_MODE_Q = 99, // CALibration[:MODE]?
    MODULE_SCPI_CMD_CALIBRATION_VOLTAGE_LEVEL = 100, // CALibration:VOLTage:LEVel
    MODULE_SCPI_CMD_CALIBRATION_VOLTAGE_DATA = 101, // CALibration:VOLTage[:DATA]
    MODULE_SCPI_CMD_CALIBRATION_CURRENT_LEVEL = 102, // CALibration:CURRent:LEVel
    MODULE_SCPI_CMD_CALIBRATION_CURRENT_DATA = 103, // CALibration:CURRent[:DATA]
    MODULE_SCPI_CMD_CALIBRATION_CURRENT_RANGE = 104, // CALibration:CURRent:RANGe
    MODULE_SCPI_CMD_CALIBRATION_REMARK = 105, // CALibration:REMark
    MODULE_SCPI_CMD_CALIBRATION_REMARK_Q = 106, // CALibration:REMark?
    MODULE_SCPI_CMD_CALIBRATION_SAVE = 107, // CALibration:SAVE
    MODULE_SCPI_CMD_CALIBRATION_STATE = 108, // CALibration:STATe
    MODULE_SCPI_CMD_CALIBRATION_STATE_Q = 109, // CALibration:STATe?
    MODULE_SCPI_CMD_CALIBRATION_CLEAR = 110, // CALibration:CLEar
    MODULE_SCPI_CMD_DIAGNOSTIC_INFORMATION_CALIBRATION_Q = 111, // DIAGnostic[:INFOrmation]:CALibration?
    MODULE_SCPI_CMD_DIAGNOSTIC_INFORMATION_ADC_Q = 112, // DIAGnostic[:INFOrmation]:ADC?
    MODULE_SCPI_CMD_SYSTEM_CHANNEL_CATALOG_Q = 113, // SYSTem:CHANnel:CATalog?
    MODULE_SCPI_CMD_CORE_STB_Q = 114, // *STB?
    MODULE_SCPI_CMD_STATUS_INSTRUMENT_ISUMMARY_Q = 115, // STATus:INSTrument:ISUMmary?
    MODULE_SCPI_CMD_SYSTEM_EVENT_NEXT_Q = 116, // SYSTem:EVENt[:NEXT]?
    MODULE_SCPI_CMD_INITIATE_IMMEDIATE = 117, // INITiate[:IMMediate]
    MODULE_SCPI_CMD_CORE_TRG = 118, // *TRG
    MODULE_SCPI_CMD_ABORT = 119, // ABORt
    MODULE_SCPI_CMD_TRIGGER_STATE_Q = 120, // TRIGger:STATe?
    MODULE_SCPI_CMD_CORE_RST = 121, // *RST
    MODULE_SCPI_CMD_SYSTEM_DATE = 122, // SYSTem:DATE
    MODULE_SCPI_CMD_SYSTEM_TIME = 123, // SYSTem:TIME
    MODULE_SCPI_NUM_COMMANDS = 124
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
// [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER
int scpi_cmd_sourceVoltageLevelImmediateAmplitude(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value);

// [SOURce#]:VOLTage[:LEVel][:IMMediate][:AMPLitude]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageLevelImmediateAmplitudeQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER
int scpi_cmd_sourceCurrentLevelImmediateAmplitude(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value);

// [SOURce#]:CURRent[:LEVel][:IMMediate][:AMPLitude]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentLevelImmediateAmplitudeQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:VOLTage[:LEVel][:IMMediate]:STEP[:INCRement]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   step: NUMBER
int scpi_cmd_sourceVoltageLevelImmediateStepIncrement(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t step);

// [SOURce#]:VOLTage[:LEVel][:IMMediate]:STEP[:INCRement]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageLevelImmediateStepIncrementQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:CURRent[:LEVel][:IMMediate]:STEP[:INCRement]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   step: NUMBER
int scpi_cmd_sourceCurrentLevelImmediateStepIncrement(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t step);

// [SOURce#]:CURRent[:LEVel][:IMMediate]:STEP[:INCRement]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentLevelImmediateStepIncrementQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:VOLTage:LIMit[:POSitive][:IMMediate][:AMPLitude]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER
int scpi_cmd_sourceVoltageLimitPositiveImmediateAmplitude(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value);

// [SOURce#]:VOLTage:LIMit[:POSitive][:IMMediate][:AMPLitude]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageLimitPositiveImmediateAmplitudeQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:CURRent:LIMit[:POSitive][:IMMediate][:AMPLitude]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER
int scpi_cmd_sourceCurrentLimitPositiveImmediateAmplitude(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value);

// [SOURce#]:CURRent:LIMit[:POSitive][:IMMediate][:AMPLitude]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentLimitPositiveImmediateAmplitudeQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:POWer:LIMit
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER
int scpi_cmd_sourcePowerLimit(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value);

// [SOURce#]:POWer:LIMit?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourcePowerLimitQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:VOLTage:SENSe[:SOURce]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   source: CHOICE
int scpi_cmd_sourceVoltageSenseSource(module_scpi_req_t *req, uint8_t channel, int32_t source);

// [SOURce#]:VOLTage:SENSe[:SOURce]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceVoltageSenseSourceQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:VOLTage:PROGram[:SOURce]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   source: CHOICE
int scpi_cmd_sourceVoltageProgramSource(module_scpi_req_t *req, uint8_t channel, int32_t source);

// [SOURce#]:VOLTage:PROGram[:SOURce]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceVoltageProgramSourceQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:VOLTage:PROTection[:LEVel]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER
int scpi_cmd_sourceVoltageProtectionLevel(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value);

// [SOURce#]:VOLTage:PROTection[:LEVel]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageProtectionLevelQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:VOLTage:PROTection:DELay[:TIME]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   delay: NUMBER
int scpi_cmd_sourceVoltageProtectionDelayTime(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t delay);

// [SOURce#]:VOLTage:PROTection:DELay[:TIME]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceVoltageProtectionDelayTimeQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:VOLTage:PROTection:STATe
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   state: BOOL
int scpi_cmd_sourceVoltageProtectionState(module_scpi_req_t *req, uint8_t channel, bool state);

// [SOURce#]:VOLTage:PROTection:STATe?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceVoltageProtectionStateQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:VOLTage:PROTection:TRIPped?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceVoltageProtectionTrippedQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:VOLTage:PROTection:TYPE
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   type: CHOICE
int scpi_cmd_sourceVoltageProtectionType(module_scpi_req_t *req, uint8_t channel, int32_t type);

// [SOURce#]:VOLTage:PROTection:TYPE?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceVoltageProtectionTypeQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:CURRent:PROTection:DELay[:TIME]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   delay: NUMBER
int scpi_cmd_sourceCurrentProtectionDelayTime(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t delay);

// [SOURce#]:CURRent:PROTection:DELay[:TIME]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceCurrentProtectionDelayTimeQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:CURRent:PROTection:STATe
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   state: BOOL
int scpi_cmd_sourceCurrentProtectionState(module_scpi_req_t *req, uint8_t channel, bool state);

// [SOURce#]:CURRent:PROTection:STATe?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceCurrentProtectionStateQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:CURRent:PROTection:TRIPped?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceCurrentProtectionTrippedQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:POWer:PROTection[:LEVel]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER
int scpi_cmd_sourcePowerProtectionLevel(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value);

// [SOURce#]:POWer:PROTection[:LEVel]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourcePowerProtectionLevelQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:POWer:PROTection:DELay[:TIME]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   delay: NUMBER
int scpi_cmd_sourcePowerProtectionDelayTime(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t delay);

// [SOURce#]:POWer:PROTection:DELay[:TIME]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourcePowerProtectionDelayTimeQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:POWer:PROTection:STATe
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   state: BOOL
int scpi_cmd_sourcePowerProtectionState(module_scpi_req_t *req, uint8_t channel, bool state);

// [SOURce#]:POWer:PROTection:STATe?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourcePowerProtectionStateQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:POWer:PROTection:TRIPped?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourcePowerProtectionTrippedQ(module_scpi_req_t *req, uint8_t channel);

// OUTPut[:STATe]
//   enable: BOOL
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_outputState(module_scpi_req_t *req, bool enable, const module_scpi_channel_list_t *chanlist);

// OUTPut[:STATe]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_outputStateQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// OUTPut:MODE?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_outputModeQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// OUTPut:PROTection:CLEar
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_outputProtectionClear(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// APPLy
//   chanlist: CHANNEL_LIST
//   voltage: NUMBER
//   current: NUMBER, optional (NULL if not given)
int scpi_cmd_apply(module_scpi_req_t *req, module_scpi_channel_list_t chanlist, module_scpi_number_t voltage, const module_scpi_number_t *current);

// APPLy?
//   chanlist: CHANNEL_LIST
//   value: CHOICE, optional (NULL if not given)
int scpi_cmd_applyQ(module_scpi_req_t *req, module_scpi_channel_list_t chanlist, const int32_t *value);

// MEASure[:SCALar][:VOLTage][:DC]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_measureScalarVoltageDcQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// MEASure[:SCALar]:CURRent[:DC]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_measureScalarCurrentDcQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// MEASure[:SCALar]:POWer[:DC]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_measureScalarPowerDcQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// SENSe:CURRent[:DC]:RANGe
//   range: one of NUMBER | CHOICE
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseCurrentDcRange(module_scpi_req_t *req, const module_scpi_value_t *range, const module_scpi_channel_list_t *chanlist);

// SENSe:CURRent[:DC]:RANGe?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_senseCurrentDcRangeQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// MEASure[:SCALar]:TEMPerature[:DC]?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_measureScalarTemperatureDcQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// [SOURce#]:VOLTage:MODE
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   mode: CHOICE
int scpi_cmd_sourceVoltageMode(module_scpi_req_t *req, uint8_t channel, int32_t mode);

// [SOURce#]:VOLTage:MODE?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceVoltageModeQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:VOLTage[:LEVel]:TRIGgered[:AMPLitude]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER
int scpi_cmd_sourceVoltageLevelTriggeredAmplitude(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value);

// [SOURce#]:VOLTage[:LEVel]:TRIGgered[:AMPLitude]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageLevelTriggeredAmplitudeQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:VOLTage:RAMP:DURation
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   duration: NUMBER
int scpi_cmd_sourceVoltageRampDuration(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t duration);

// [SOURce#]:VOLTage:RAMP:DURation?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceVoltageRampDurationQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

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

// [SOURce#]:CURRent[:LEVel]:TRIGgered[:AMPLitude]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER
int scpi_cmd_sourceCurrentLevelTriggeredAmplitude(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value);

// [SOURce#]:CURRent[:LEVel]:TRIGgered[:AMPLitude]?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentLevelTriggeredAmplitudeQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

// [SOURce#]:CURRent:RAMP:DURation
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   duration: NUMBER
int scpi_cmd_sourceCurrentRampDuration(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t duration);

// [SOURce#]:CURRent:RAMP:DURation?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_sourceCurrentRampDurationQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value);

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

// OUTPut[:STATe]:TRIGgered
//   enable: BOOL
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_outputStateTriggered(module_scpi_req_t *req, bool enable, const module_scpi_channel_list_t *chanlist);

// OUTPut[:STATe]:TRIGgered?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_outputStateTriggeredQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// OUTPut:DELay:DURation
//   duration: NUMBER
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_outputDelayDuration(module_scpi_req_t *req, module_scpi_number_t duration, const module_scpi_channel_list_t *chanlist);

// OUTPut:DELay:DURation?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
//   value: NUMBER, optional (NULL if not given)
int scpi_cmd_outputDelayDurationQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist, const module_scpi_number_t *value);

// TRIGger[:SEQuence]:EXIT:CONDition
//   condition: CHOICE
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_triggerSequenceExitCondition(module_scpi_req_t *req, int32_t condition, const module_scpi_channel_list_t *chanlist);

// TRIGger[:SEQuence]:EXIT:CONDition?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_triggerSequenceExitConditionQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

// [SOURce#]:LIST:BUFFer:CAPability?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceListBufferCapabilityQ(module_scpi_req_t *req, uint8_t channel);

// [SOURce#]:LIST:BUFFer:DEFine
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   steps: INT32
//   maxCurrent: NUMBER
//   firstVoltage: NUMBER
//   firstCurrent: NUMBER
//   lastVoltage: NUMBER
//   lastCurrent: NUMBER
//   cyclicLength: INT32, optional (NULL if not given)
int scpi_cmd_sourceListBufferDefine(module_scpi_req_t *req, uint8_t channel, int32_t steps, module_scpi_number_t maxCurrent, module_scpi_number_t firstVoltage, module_scpi_number_t firstCurrent, module_scpi_number_t lastVoltage, module_scpi_number_t lastCurrent, const int32_t *cyclicLength);

// [SOURce#]:LIST:BUFFer:DATA
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   firstStep: INT32
//   data: BLOCK
int scpi_cmd_sourceListBufferData(module_scpi_req_t *req, uint8_t channel, int32_t firstStep, module_scpi_block_t data);

// [SOURce#]:LIST:BUFFer:STATe?
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
int scpi_cmd_sourceListBufferStateQ(module_scpi_req_t *req, uint8_t channel);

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

// CALibration:CURRent:LEVel
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   point: INT32
//   level: NUMBER
int scpi_cmd_calibrationCurrentLevel(module_scpi_req_t *req, uint8_t channel, int32_t point, module_scpi_number_t level);

// CALibration:CURRent[:DATA]
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   value: NUMBER
int scpi_cmd_calibrationCurrentData(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value);

// CALibration:CURRent:RANGe
//   channel: module channel index, BB3_SCPI_NO_CHANNEL if none
//   range: CHOICE
int scpi_cmd_calibrationCurrentRange(module_scpi_req_t *req, uint8_t channel, int32_t range);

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

// DIAGnostic[:INFOrmation]:ADC?
//   chanlist: CHANNEL_LIST, optional (NULL if not given)
int scpi_cmd_diagnosticInformationAdcQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist);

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