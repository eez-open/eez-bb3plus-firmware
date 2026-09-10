#include "module.h"

#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// The SCPI commands. They are defined in the SCPI section of
// module-demo-psu.eez-project, and Studio generates the prototypes in
// module_scpi.h. The commands BB3+ itself calls are listed in "SCPI used by BB3+"
// in docs/module_protocol.md.
//
// The module has one power channel, so the handlers of the [SOURce#] commands
// don't look at their channel parameter: BB3+ only sends them to that channel.
// The commands with a channel list can name the digital input too, so they check.

static int error(bb3_scpi_req_t *req, int16_t code) {
    bb3_scpi_error_push(req, code);
    return BB3_SCPI_ERR;
}

static int result(bb3_scpi_req_t *req, int code) {
    return code ? error(req, (int16_t)code) : BB3_SCPI_OK;
}

static bool is_channel(const bb3_scpi_channel_list_t *chanlist, uint8_t channel) {
    return chanlist && chanlist->count == 1 && chanlist->channels[0] == channel;
}

// A number parameter: the value, or what MIN, MAX or DEF stand for. On an
// error value doesn't change.
static bool get_number(bb3_scpi_req_t *req, const bb3_scpi_number_t *number, float min, float max, float def, float *value) {
    switch (number->special) {
    case BB3_SCPI_NUMBER_VALUE: {
        float number_value = (float)number->value;
        if (!(number_value >= min && number_value <= max)) {
            bb3_scpi_error_push(req, BB3_SCPI_ERROR_DATA_OUT_OF_RANGE);
            return false;
        }
        *value = number_value;
        return true;
    }
    case BB3_SCPI_NUMBER_MIN:
        *value = min;
        return true;
    case BB3_SCPI_NUMBER_MAX:
        *value = max;
        return true;
    case BB3_SCPI_NUMBER_DEF:
        *value = def;
        return true;
    default:
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return false;
    }
}

static int set_value(bb3_scpi_req_t *req, const bb3_scpi_number_t *number, float min, float max, float def, float *target) {
    return get_number(req, number, min, max, def, target) ? BB3_SCPI_OK : BB3_SCPI_ERR;
}

// A query: the value, or MIN, MAX or DEF if the parameter is given
static int result_value(bb3_scpi_req_t *req, const bb3_scpi_number_t *special, float value, float min, float max, float def) {
    if (special && !get_number(req, special, min, max, def, &value)) {
        return BB3_SCPI_ERR;
    }
    bb3_scpi_result_number(req, value);
    return BB3_SCPI_OK;
}

static void result_text(bb3_scpi_req_t *req, const char *text) {
    bb3_scpi_result_text(req, text, (uint16_t)strlen(text));
}

////////////////////////////////////////////////////////////////////////////////
// The set values and their limits

int scpi_cmd_sourceVoltageLevel(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    float voltage;
    if (!get_number(req, &value, 0, U_MAX, U_DEF, &voltage)) {
        return BB3_SCPI_ERR;
    }
    if (trigger_is_locked()) {
        return error(req, ERROR_TRIGGER_ACTIVE);
    }
    if (voltage > ch_get_max_voltage()) {
        return error(req, ERROR_POWER_LIMIT_EXCEEDED);
    }
    ch.u_set = voltage;
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceVoltageLevelQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, ch.u_set, 0, U_MAX, U_DEF);
}

int scpi_cmd_sourceCurrentLevel(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    float current;
    if (!get_number(req, &value, 0, I_MAX, I_DEF, &current)) {
        return BB3_SCPI_ERR;
    }
    if (trigger_is_locked()) {
        return error(req, ERROR_TRIGGER_ACTIVE);
    }
    if (current > ch_get_max_current()) {
        return error(req, ERROR_POWER_LIMIT_EXCEEDED);
    }
    ch.i_set = current;
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceCurrentLevelQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, ch.i_set, 0, I_MAX, I_DEF);
}

int scpi_cmd_sourceVoltageLimitQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, U_MAX, 0, U_MAX, U_MAX);
}

int scpi_cmd_sourceCurrentLimitQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, I_MAX, 0, I_MAX, I_MAX);
}

int scpi_cmd_sourcePowerLimitQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, P_MAX, 0, P_MAX, P_MAX);
}

////////////////////////////////////////////////////////////////////////////////
// Protections

int scpi_cmd_sourceVoltageProtectionLevel(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return set_value(req, &value, 0, OVP_LEVEL_MAX, OVP_LEVEL_MAX, &ch.ovp_level);
}

int scpi_cmd_sourceVoltageProtectionLevelQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, ch.ovp_level, 0, OVP_LEVEL_MAX, OVP_LEVEL_MAX);
}

int scpi_cmd_sourceVoltageProtectionState(bb3_scpi_req_t *req, uint8_t channel, bool state) {
    ch.ovp_enabled = state;
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceVoltageProtectionStateQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_bool(req, ch.ovp_enabled);
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceVoltageProtectionTrippedQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_bool(req, ch.ovp_tripped);
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceCurrentProtectionState(bb3_scpi_req_t *req, uint8_t channel, bool state) {
    ch.ocp_enabled = state;
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceCurrentProtectionStateQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_bool(req, ch.ocp_enabled);
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceCurrentProtectionTrippedQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_bool(req, ch.ocp_tripped);
    return BB3_SCPI_OK;
}

int scpi_cmd_outputProtectionClear(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    ch_clear_protection();
    return BB3_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The output

// This command has "Apply on sync" set: BB3+ follows it with a sync pulse, so
// all the modules change their outputs at the same moment. The handler only
// checks the command and prepares the change.
int scpi_cmd_outputState(bb3_scpi_req_t *req, bool enable, const bb3_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    if (enable && ch_is_tripped()) {
        return error(req, ERROR_CLEAR_PROTECTION_FIRST);
    }
    ch_output_enable_on_sync(enable);
    return BB3_SCPI_OK;
}

int scpi_cmd_outputStateQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    bb3_scpi_result_bool(req, ch_is_output_enabled());
    return BB3_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// Measurements

static int result_measurement(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist, float value) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    bb3_scpi_result_number(req, value);
    return BB3_SCPI_OK;
}

int scpi_cmd_measureScalarVoltageDcQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    return result_measurement(req, chanlist, module_fields.u_mon);
}

int scpi_cmd_measureScalarCurrentDcQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    return result_measurement(req, chanlist, module_fields.i_mon);
}

int scpi_cmd_measureScalarPowerDcQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    return result_measurement(req, chanlist, module_fields.p_mon);
}

int scpi_cmd_measureScalarTemperatureDcQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    return result_measurement(req, chanlist, hw_read_temperature());
}

int scpi_cmd_measureDigitalByteQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_DIN)) {
        return error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    bb3_scpi_result_int32(req, module_fields.din);
    return BB3_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The simulation. These commands also show the addressing kinds, see "Addressing"
// in docs/module_firmware.md.

// Auto addressing: no channel list and no # suffix, so this is for the selected
// channel (INSTrument CH1, then SIMulation:LOAD 10)
int scpi_cmd_simulationLoad(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    if (channel != CHANNEL_POWER) {
        return error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    // writing a field is enough, the runtime sends the change to BB3+
    return set_value(req, &value, LOAD_MIN, LOAD_MAX, LOAD_DEF, &module_fields.load_r);
}

int scpi_cmd_simulationLoadQ(bb3_scpi_req_t *req, uint8_t channel) {
    if (channel != CHANNEL_POWER) {
        return error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    bb3_scpi_result_number(req, module_fields.load_r);
    return BB3_SCPI_OK;
}

// Module addressing: this is about the whole module, so there is no channel
int scpi_cmd_simulationTemperatureAmbient(bb3_scpi_req_t *req, bb3_scpi_number_t value) {
    sim_ambient_temperature = (float)value.value;
    return BB3_SCPI_OK;
}

int scpi_cmd_simulationTemperatureAmbientQ(bb3_scpi_req_t *req) {
    bb3_scpi_result_number(req, sim_ambient_temperature);
    return BB3_SCPI_OK;
}

// Slot suffix addressing: SIMulation1:READings? is for the module in slot 1
int scpi_cmd_simulationReadingsQ(bb3_scpi_req_t *req) {
    bb3_scpi_result_int32(req, (int32_t)hw_readings_taken());
    return BB3_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The trigger settings

static int set_trigger_mode(bb3_scpi_req_t *req, int32_t mode) {
    if (trigger_is_locked()) {
        return error(req, ERROR_TRIGGER_ACTIVE);
    }
    trg.mode = (uint8_t)mode;
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceVoltageMode(bb3_scpi_req_t *req, uint8_t channel, int32_t mode) {
    return set_trigger_mode(req, mode);
}

int scpi_cmd_sourceVoltageModeQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_choice(req, trg.mode);
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceCurrentMode(bb3_scpi_req_t *req, uint8_t channel, int32_t mode) {
    return set_trigger_mode(req, mode);
}

int scpi_cmd_sourceCurrentModeQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_choice(req, trg.mode);
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceVoltageTriggered(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return set_value(req, &value, 0, U_MAX, U_DEF, &trg.u_level);
}

int scpi_cmd_sourceVoltageTriggeredQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, trg.u_level, 0, U_MAX, U_DEF);
}

int scpi_cmd_sourceCurrentTriggered(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return set_value(req, &value, 0, I_MAX, I_DEF, &trg.i_level);
}

int scpi_cmd_sourceCurrentTriggeredQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, trg.i_level, 0, I_MAX, I_DEF);
}

int scpi_cmd_sourceVoltageRampDuration(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return set_value(req, &value, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF, &trg.u_ramp);
}

int scpi_cmd_sourceVoltageRampDurationQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, trg.u_ramp, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF);
}

int scpi_cmd_sourceCurrentRampDuration(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return set_value(req, &value, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF, &trg.i_ramp);
}

int scpi_cmd_sourceCurrentRampDurationQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, trg.i_ramp, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF);
}

int scpi_cmd_outputDelayDuration(bb3_scpi_req_t *req, bb3_scpi_number_t duration, const bb3_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    return set_value(req, &duration, 0, OUTPUT_DELAY_MAX, 0, &trg.output_delay);
}

int scpi_cmd_outputDelayDurationQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist, const bb3_scpi_number_t *value) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    return result_value(req, value, trg.output_delay, 0, OUTPUT_DELAY_MAX, 0);
}

int scpi_cmd_outputStateTriggered(bb3_scpi_req_t *req, bool enable, const bb3_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    trg.output_state = enable;
    return BB3_SCPI_OK;
}

int scpi_cmd_outputStateTriggeredQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    bb3_scpi_result_bool(req, trg.output_state);
    return BB3_SCPI_OK;
}

int scpi_cmd_triggerSequenceExitCondition(bb3_scpi_req_t *req, int32_t condition, const bb3_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    if (trigger_is_locked()) {
        return error(req, ERROR_TRIGGER_ACTIVE);
    }
    trg.list_stop = (uint8_t)condition;
    return BB3_SCPI_OK;
}

int scpi_cmd_triggerSequenceExitConditionQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    bb3_scpi_result_choice(req, trg.list_stop);
    return BB3_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// Lists: BB3+ keeps the lists and feeds the steps to the module during the run

int scpi_cmd_sourceListBufferCapabilityQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_int32(req, LIST_BUFFER_STEPS);
    bb3_scpi_result_number(req, LIST_DWELL_MIN);
    bb3_scpi_result_number(req, LIST_DWELL_MAX);
    return BB3_SCPI_OK;
}

// This module has one current range, so it doesn't need maxCurrent
int scpi_cmd_sourceListBufferDefine(bb3_scpi_req_t *req, uint8_t channel, int32_t steps, bb3_scpi_number_t maxCurrent,
    bb3_scpi_number_t firstVoltage, bb3_scpi_number_t firstCurrent, bb3_scpi_number_t lastVoltage, bb3_scpi_number_t lastCurrent,
    const int32_t *cyclicLength)
{
    if (steps < 0 || (cyclicLength && *cyclicLength < 0)) {
        return error(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    }
    return result(req, list_define((uint32_t)steps, (float)firstVoltage.value, (float)firstCurrent.value,
        (float)lastVoltage.value, (float)lastCurrent.value, cyclicLength ? (uint32_t)*cyclicLength : 0));
}

int scpi_cmd_sourceListBufferData(bb3_scpi_req_t *req, uint8_t channel, int32_t firstStep, bb3_scpi_block_t data) {
    if (firstStep < 0) {
        return error(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    }
    return result(req, list_data((uint32_t)firstStep, data.data, data.length));
}

int scpi_cmd_sourceListBufferStateQ(bb3_scpi_req_t *req, uint8_t channel) {
    uint32_t step, next_step, free_steps;
    bool underrun;
    list_get_state(&step, &next_step, &free_steps, &underrun);
    bb3_scpi_result_int32(req, (int32_t)step);
    bb3_scpi_result_int32(req, (int32_t)next_step);
    bb3_scpi_result_int32(req, (int32_t)free_steps);
    bb3_scpi_result_bool(req, underrun);
    return BB3_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The function generator. It drives the voltage, the current stays at its set
// value. BB3+ runs the page and sets the parameters with these commands.

// Pairs of the resource type and its default label
int scpi_cmd_systemChannelFunctionCatalogQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    result_text(req, "U");
    result_text(req, "U");
    return BB3_SCPI_OK;
}

// The handlers change one parameter in a copy, trigger_set_funcgen() checks it

int scpi_cmd_sourceVoltageFunctionShape(bb3_scpi_req_t *req, uint8_t channel, int32_t shape) {
    bb3_waveform_params_t params = trg.funcgen;
    bb3_waveform_set_shape(&params, (uint8_t)shape);
    return result(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionShapeQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_choice(req, trg.funcgen.waveform);
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceVoltageFunctionFrequency(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    if (!get_number(req, &value, FUNCGEN_FREQUENCY_MIN, FUNCGEN_FREQUENCY_MAX, FUNCGEN_FREQUENCY_DEF, &params.frequency)) {
        return BB3_SCPI_ERR;
    }
    return result(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionFrequencyQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, trg.funcgen.frequency, FUNCGEN_FREQUENCY_MIN, FUNCGEN_FREQUENCY_MAX, FUNCGEN_FREQUENCY_DEF);
}

int scpi_cmd_sourceVoltageFunctionPhaseshift(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    if (!get_number(req, &value, 0, 360.0f, 0, &params.phase_shift)) {
        return BB3_SCPI_ERR;
    }
    return result(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionPhaseshiftQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, trg.funcgen.phase_shift, 0, 360.0f, 0);
}

int scpi_cmd_sourceVoltageFunctionAmplitude(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    if (!get_number(req, &value, 0, U_MAX, U_MAX / 2.0f, &params.amplitude)) {
        return BB3_SCPI_ERR;
    }
    return result(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionAmplitudeQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, trg.funcgen.amplitude, 0, U_MAX, U_MAX / 2.0f);
}

int scpi_cmd_sourceVoltageFunctionOffset(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    if (!get_number(req, &value, 0, U_MAX, 0, &params.offset)) {
        return BB3_SCPI_ERR;
    }
    return result(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionOffsetQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, trg.funcgen.offset, 0, U_MAX, 0);
}

int scpi_cmd_sourceVoltageFunctionDuty(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    if (!get_number(req, &value, 0, 100.0f, FUNCGEN_DUTY_DEF, &params.duty)) {
        return BB3_SCPI_ERR;
    }
    return result(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionDutyQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return result_value(req, value, trg.funcgen.duty, 0, 100.0f, FUNCGEN_DUTY_DEF);
}

////////////////////////////////////////////////////////////////////////////////
// The commands only BB3+ calls ("Internal" addressing). The first group is the
// same in every module with channels: the runtime keeps the status registers
// and the event queue.

int scpi_cmd_systemChannelCatalogQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_int32(req, MODULE_CHANNEL_TYPE_POWER);
    bb3_scpi_result_int32(req, MODULE_CHANNEL_TYPE_DIGITAL_INPUT);
    return BB3_SCPI_OK;
}

int scpi_cmd_coreStbQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_int32(req, bb3_status_get_stb());
    return BB3_SCPI_OK;
}

int scpi_cmd_statusInstrumentIsummaryQ(bb3_scpi_req_t *req, uint8_t channel) {
    for (uint8_t i = 0; i < BB3_STATUS_NUM_CHANNELS; i++) {
        uint16_t ques_condition, ques_event, oper_condition, oper_event;
        bb3_status_read_channel(i, &ques_condition, &ques_event, &oper_condition, &oper_event);
        bb3_scpi_result_int32(req, ques_condition);
        bb3_scpi_result_int32(req, ques_event);
        bb3_scpi_result_int32(req, oper_condition);
        bb3_scpi_result_int32(req, oper_event);
    }
    return BB3_SCPI_OK;
}

int scpi_cmd_systemEventNextQ(bb3_scpi_req_t *req, uint8_t channel) {
    uint8_t type = BB3_EVENT_TYPE_NONE;
    uint8_t event_channel = BB3_SCPI_NO_CHANNEL;
    char text[BB3_STATUS_EVENT_TEXT_MAX_LENGTH + 1] = { 0 };
    bb3_status_pop_event(&type, &event_channel, text, sizeof(text));
    bb3_scpi_result_int32(req, type);
    bb3_scpi_result_int32(req, event_channel);
    result_text(req, text);
    return BB3_SCPI_OK;
}

int scpi_cmd_initiateImmediate(bb3_scpi_req_t *req, uint8_t channel) {
    return result(req, trigger_initiate());
}

// This command has "Apply on sync" set, the run starts at the sync pulse
int scpi_cmd_coreTrg(bb3_scpi_req_t *req, uint8_t channel) {
    trigger_start_on_sync();
    return BB3_SCPI_OK;
}

int scpi_cmd_abort(bb3_scpi_req_t *req, uint8_t channel) {
    trigger_abort();
    return BB3_SCPI_OK;
}

int scpi_cmd_triggerStateQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_int32(req, trigger_get_state());
    return BB3_SCPI_OK;
}

int scpi_cmd_coreRst(bb3_scpi_req_t *req, uint8_t channel) {
    ch_reset();
    bb3_status_reset();
    return BB3_SCPI_OK;
}

// BB3+ sends its local time after it connects and then every minute. This module
// has no use for it. A module with calibration would store the date with it.
int scpi_cmd_systemDate(bb3_scpi_req_t *req, uint8_t channel, int32_t year, int32_t month, int32_t day) {
    return BB3_SCPI_OK;
}

int scpi_cmd_systemTime(bb3_scpi_req_t *req, uint8_t channel, int32_t hour, int32_t minute, int32_t second) {
    return BB3_SCPI_OK;
}
