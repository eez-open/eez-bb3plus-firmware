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

static int error(module_scpi_req_t *req, int16_t code) {
    module_scpi_error_push(req, code);
    return MODULE_SCPI_ERR;
}

static int result(module_scpi_req_t *req, int code) {
    return code ? error(req, (int16_t)code) : MODULE_SCPI_OK;
}

static bool is_channel(const module_scpi_channel_list_t *chanlist, uint8_t channel) {
    return chanlist && chanlist->count == 1 && chanlist->channels[0] == channel;
}

// A number parameter: the value, or what MIN, MAX or DEF stand for. On an
// error value doesn't change.
static bool get_number(module_scpi_req_t *req, const module_scpi_number_t *number, float min, float max, float def, float *value) {
    switch (number->special) {
    case BB3_SCPI_NUMBER_VALUE: {
        float number_value = (float)number->value;
        if (!(number_value >= min && number_value <= max)) {
            module_scpi_error_push(req, MODULE_SCPI_ERROR_DATA_OUT_OF_RANGE);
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
        module_scpi_error_push(req, MODULE_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return false;
    }
}

static int set_value(module_scpi_req_t *req, const module_scpi_number_t *number, float min, float max, float def, float *target) {
    return get_number(req, number, min, max, def, target) ? MODULE_SCPI_OK : MODULE_SCPI_ERR;
}

// A query: the value, or MIN, MAX or DEF if the parameter is given
static int result_value(module_scpi_req_t *req, const module_scpi_number_t *special, float value, float min, float max, float def) {
    if (special && !get_number(req, special, min, max, def, &value)) {
        return MODULE_SCPI_ERR;
    }
    module_scpi_result_number(req, value);
    return MODULE_SCPI_OK;
}

static void result_text(module_scpi_req_t *req, const char *text) {
    module_scpi_result_text(req, text, (uint16_t)strlen(text));
}

////////////////////////////////////////////////////////////////////////////////
// The set values and their limits

int scpi_cmd_sourceVoltageLevel(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value) {
    float voltage;
    if (!get_number(req, &value, 0, U_MAX, U_DEF, &voltage)) {
        return MODULE_SCPI_ERR;
    }
    if (trigger_is_locked()) {
        return error(req, ERROR_TRIGGER_ACTIVE);
    }
    if (voltage > ch_get_max_voltage()) {
        return error(req, ERROR_POWER_LIMIT_EXCEEDED);
    }
    ch.u_set = voltage;
    return MODULE_SCPI_OK;
}

int scpi_cmd_sourceVoltageLevelQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, ch.u_set, 0, U_MAX, U_DEF);
}

int scpi_cmd_sourceCurrentLevel(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value) {
    float current;
    if (!get_number(req, &value, 0, I_MAX, I_DEF, &current)) {
        return MODULE_SCPI_ERR;
    }
    if (trigger_is_locked()) {
        return error(req, ERROR_TRIGGER_ACTIVE);
    }
    if (current > ch_get_max_current()) {
        return error(req, ERROR_POWER_LIMIT_EXCEEDED);
    }
    ch.i_set = current;
    return MODULE_SCPI_OK;
}

int scpi_cmd_sourceCurrentLevelQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, ch.i_set, 0, I_MAX, I_DEF);
}

int scpi_cmd_sourceVoltageLimitQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, U_MAX, 0, U_MAX, U_MAX);
}

int scpi_cmd_sourceCurrentLimitQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, I_MAX, 0, I_MAX, I_MAX);
}

int scpi_cmd_sourcePowerLimitQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, P_MAX, 0, P_MAX, P_MAX);
}

////////////////////////////////////////////////////////////////////////////////
// Protections

int scpi_cmd_sourceVoltageProtectionLevel(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value) {
    return set_value(req, &value, 0, OVP_LEVEL_MAX, OVP_LEVEL_MAX, &ch.ovp_level);
}

int scpi_cmd_sourceVoltageProtectionLevelQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, ch.ovp_level, 0, OVP_LEVEL_MAX, OVP_LEVEL_MAX);
}

int scpi_cmd_sourceVoltageProtectionState(module_scpi_req_t *req, uint8_t channel, bool state) {
    ch.ovp_enabled = state;
    return MODULE_SCPI_OK;
}

int scpi_cmd_sourceVoltageProtectionStateQ(module_scpi_req_t *req, uint8_t channel) {
    module_scpi_result_bool(req, ch.ovp_enabled);
    return MODULE_SCPI_OK;
}

int scpi_cmd_sourceVoltageProtectionTrippedQ(module_scpi_req_t *req, uint8_t channel) {
    module_scpi_result_bool(req, ch.ovp_tripped);
    return MODULE_SCPI_OK;
}

int scpi_cmd_sourceCurrentProtectionState(module_scpi_req_t *req, uint8_t channel, bool state) {
    ch.ocp_enabled = state;
    return MODULE_SCPI_OK;
}

int scpi_cmd_sourceCurrentProtectionStateQ(module_scpi_req_t *req, uint8_t channel) {
    module_scpi_result_bool(req, ch.ocp_enabled);
    return MODULE_SCPI_OK;
}

int scpi_cmd_sourceCurrentProtectionTrippedQ(module_scpi_req_t *req, uint8_t channel) {
    module_scpi_result_bool(req, ch.ocp_tripped);
    return MODULE_SCPI_OK;
}

int scpi_cmd_outputProtectionClear(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, MODULE_SCPI_ERROR_HARDWARE_MISSING);
    }
    ch_clear_protection();
    return MODULE_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The output

// This command has "Apply on sync" set: BB3+ follows it with a sync pulse, so
// all the modules change their outputs at the same moment. The handler only
// checks the command and prepares the change.
int scpi_cmd_outputState(module_scpi_req_t *req, bool enable, const module_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, MODULE_SCPI_ERROR_HARDWARE_MISSING);
    }
    if (enable && ch_is_tripped()) {
        return error(req, ERROR_CLEAR_PROTECTION_FIRST);
    }
    ch_output_enable_on_sync(enable);
    return MODULE_SCPI_OK;
}

int scpi_cmd_outputStateQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, MODULE_SCPI_ERROR_HARDWARE_MISSING);
    }
    module_scpi_result_bool(req, ch_is_output_enabled());
    return MODULE_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// Measurements

static int result_measurement(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist, float value) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, MODULE_SCPI_ERROR_HARDWARE_MISSING);
    }
    module_scpi_result_number(req, value);
    return MODULE_SCPI_OK;
}

int scpi_cmd_measureScalarVoltageDcQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist) {
    return result_measurement(req, chanlist, module_fields.u_mon);
}

int scpi_cmd_measureScalarCurrentDcQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist) {
    return result_measurement(req, chanlist, module_fields.i_mon);
}

int scpi_cmd_measureScalarPowerDcQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist) {
    return result_measurement(req, chanlist, module_fields.p_mon);
}

int scpi_cmd_measureScalarTemperatureDcQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist) {
    return result_measurement(req, chanlist, hw_read_temperature());
}

int scpi_cmd_measureDigitalByteQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_DIN)) {
        return error(req, MODULE_SCPI_ERROR_HARDWARE_MISSING);
    }
    module_scpi_result_int32(req, module_fields.din);
    return MODULE_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The simulation. These commands also show the addressing kinds, see "Addressing"
// in docs/module_firmware.md.

// Auto addressing: no channel list and no # suffix, so this is for the selected
// channel (INSTrument CH1, then SIMulation:LOAD 10)
int scpi_cmd_simulationLoad(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value) {
    if (channel != CHANNEL_POWER) {
        return error(req, MODULE_SCPI_ERROR_HARDWARE_MISSING);
    }
    // writing a field is enough, the runtime sends the change to BB3+
    return set_value(req, &value, LOAD_MIN, LOAD_MAX, LOAD_DEF, &module_fields.load_r);
}

int scpi_cmd_simulationLoadQ(module_scpi_req_t *req, uint8_t channel) {
    if (channel != CHANNEL_POWER) {
        return error(req, MODULE_SCPI_ERROR_HARDWARE_MISSING);
    }
    module_scpi_result_number(req, module_fields.load_r);
    return MODULE_SCPI_OK;
}

// Module addressing: this is about the whole module, so there is no channel
int scpi_cmd_simulationTemperatureAmbient(module_scpi_req_t *req, module_scpi_number_t value) {
    sim_ambient_temperature = (float)value.value;
    return MODULE_SCPI_OK;
}

int scpi_cmd_simulationTemperatureAmbientQ(module_scpi_req_t *req) {
    module_scpi_result_number(req, sim_ambient_temperature);
    return MODULE_SCPI_OK;
}

// Slot suffix addressing: SIMulation1:READings? is for the module in slot 1
int scpi_cmd_simulationReadingsQ(module_scpi_req_t *req) {
    module_scpi_result_int32(req, (int32_t)hw_readings_taken());
    return MODULE_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The trigger settings

static int set_trigger_mode(module_scpi_req_t *req, int32_t mode) {
    if (trigger_is_locked()) {
        return error(req, ERROR_TRIGGER_ACTIVE);
    }
    trg.mode = (uint8_t)mode;
    return MODULE_SCPI_OK;
}

int scpi_cmd_sourceVoltageMode(module_scpi_req_t *req, uint8_t channel, int32_t mode) {
    return set_trigger_mode(req, mode);
}

int scpi_cmd_sourceVoltageModeQ(module_scpi_req_t *req, uint8_t channel) {
    module_scpi_result_choice(req, trg.mode);
    return MODULE_SCPI_OK;
}

int scpi_cmd_sourceCurrentMode(module_scpi_req_t *req, uint8_t channel, int32_t mode) {
    return set_trigger_mode(req, mode);
}

int scpi_cmd_sourceCurrentModeQ(module_scpi_req_t *req, uint8_t channel) {
    module_scpi_result_choice(req, trg.mode);
    return MODULE_SCPI_OK;
}

int scpi_cmd_sourceVoltageTriggered(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value) {
    return set_value(req, &value, 0, U_MAX, U_DEF, &trg.u_level);
}

int scpi_cmd_sourceVoltageTriggeredQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, trg.u_level, 0, U_MAX, U_DEF);
}

int scpi_cmd_sourceCurrentTriggered(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value) {
    return set_value(req, &value, 0, I_MAX, I_DEF, &trg.i_level);
}

int scpi_cmd_sourceCurrentTriggeredQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, trg.i_level, 0, I_MAX, I_DEF);
}

int scpi_cmd_sourceVoltageRampDuration(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value) {
    return set_value(req, &value, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF, &trg.u_ramp);
}

int scpi_cmd_sourceVoltageRampDurationQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, trg.u_ramp, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF);
}

int scpi_cmd_sourceCurrentRampDuration(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value) {
    return set_value(req, &value, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF, &trg.i_ramp);
}

int scpi_cmd_sourceCurrentRampDurationQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, trg.i_ramp, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF);
}

int scpi_cmd_outputDelayDuration(module_scpi_req_t *req, module_scpi_number_t duration, const module_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, MODULE_SCPI_ERROR_HARDWARE_MISSING);
    }
    return set_value(req, &duration, 0, OUTPUT_DELAY_MAX, 0, &trg.output_delay);
}

int scpi_cmd_outputDelayDurationQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist, const module_scpi_number_t *value) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, MODULE_SCPI_ERROR_HARDWARE_MISSING);
    }
    return result_value(req, value, trg.output_delay, 0, OUTPUT_DELAY_MAX, 0);
}

int scpi_cmd_outputStateTriggered(module_scpi_req_t *req, bool enable, const module_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, MODULE_SCPI_ERROR_HARDWARE_MISSING);
    }
    trg.output_state = enable;
    return MODULE_SCPI_OK;
}

int scpi_cmd_outputStateTriggeredQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, MODULE_SCPI_ERROR_HARDWARE_MISSING);
    }
    module_scpi_result_bool(req, trg.output_state);
    return MODULE_SCPI_OK;
}

int scpi_cmd_triggerSequenceExitCondition(module_scpi_req_t *req, int32_t condition, const module_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, MODULE_SCPI_ERROR_HARDWARE_MISSING);
    }
    if (trigger_is_locked()) {
        return error(req, ERROR_TRIGGER_ACTIVE);
    }
    trg.list_stop = (uint8_t)condition;
    return MODULE_SCPI_OK;
}

int scpi_cmd_triggerSequenceExitConditionQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, MODULE_SCPI_ERROR_HARDWARE_MISSING);
    }
    module_scpi_result_choice(req, trg.list_stop);
    return MODULE_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// Lists: BB3+ keeps the lists and feeds the steps to the module during the run

int scpi_cmd_sourceListBufferCapabilityQ(module_scpi_req_t *req, uint8_t channel) {
    module_scpi_result_int32(req, LIST_BUFFER_STEPS);
    module_scpi_result_number(req, LIST_DWELL_MIN);
    module_scpi_result_number(req, LIST_DWELL_MAX);
    return MODULE_SCPI_OK;
}

// This module has one current range, so it doesn't need maxCurrent
int scpi_cmd_sourceListBufferDefine(module_scpi_req_t *req, uint8_t channel, int32_t steps, module_scpi_number_t maxCurrent,
    module_scpi_number_t firstVoltage, module_scpi_number_t firstCurrent, module_scpi_number_t lastVoltage, module_scpi_number_t lastCurrent,
    const int32_t *cyclicLength)
{
    if (steps < 0 || (cyclicLength && *cyclicLength < 0)) {
        return error(req, MODULE_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    }
    return result(req, list_define((uint32_t)steps, (float)firstVoltage.value, (float)firstCurrent.value,
        (float)lastVoltage.value, (float)lastCurrent.value, cyclicLength ? (uint32_t)*cyclicLength : 0));
}

int scpi_cmd_sourceListBufferData(module_scpi_req_t *req, uint8_t channel, int32_t firstStep, module_scpi_block_t data) {
    if (firstStep < 0) {
        return error(req, MODULE_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    }
    return result(req, list_data((uint32_t)firstStep, data.data, data.length));
}

int scpi_cmd_sourceListBufferStateQ(module_scpi_req_t *req, uint8_t channel) {
    uint32_t step, next_step, free_steps;
    bool underrun;
    list_get_state(&step, &next_step, &free_steps, &underrun);
    module_scpi_result_int32(req, (int32_t)step);
    module_scpi_result_int32(req, (int32_t)next_step);
    module_scpi_result_int32(req, (int32_t)free_steps);
    module_scpi_result_bool(req, underrun);
    return MODULE_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The function generator. It drives the voltage, the current stays at its set
// value. BB3+ runs the page and sets the parameters with these commands.

// Pairs of the resource type and its default label
int scpi_cmd_systemChannelFunctionCatalogQ(module_scpi_req_t *req, const module_scpi_channel_list_t *chanlist) {
    if (!is_channel(chanlist, CHANNEL_POWER)) {
        return error(req, MODULE_SCPI_ERROR_HARDWARE_MISSING);
    }
    result_text(req, "U");
    result_text(req, "U");
    return MODULE_SCPI_OK;
}

// The handlers change one parameter in a copy, trigger_set_funcgen() checks it

int scpi_cmd_sourceVoltageFunctionShape(module_scpi_req_t *req, uint8_t channel, int32_t shape) {
    bb3_waveform_params_t params = trg.funcgen;
    bb3_waveform_set_shape(&params, (uint8_t)shape);
    return result(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionShapeQ(module_scpi_req_t *req, uint8_t channel) {
    module_scpi_result_choice(req, trg.funcgen.waveform);
    return MODULE_SCPI_OK;
}

int scpi_cmd_sourceVoltageFunctionFrequency(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    if (!get_number(req, &value, FUNCGEN_FREQUENCY_MIN, FUNCGEN_FREQUENCY_MAX, FUNCGEN_FREQUENCY_DEF, &params.frequency)) {
        return MODULE_SCPI_ERR;
    }
    return result(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionFrequencyQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, trg.funcgen.frequency, FUNCGEN_FREQUENCY_MIN, FUNCGEN_FREQUENCY_MAX, FUNCGEN_FREQUENCY_DEF);
}

int scpi_cmd_sourceVoltageFunctionPhaseshift(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    if (!get_number(req, &value, 0, 360.0f, 0, &params.phase_shift)) {
        return MODULE_SCPI_ERR;
    }
    return result(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionPhaseshiftQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, trg.funcgen.phase_shift, 0, 360.0f, 0);
}

int scpi_cmd_sourceVoltageFunctionAmplitude(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    if (!get_number(req, &value, 0, U_MAX, U_MAX / 2.0f, &params.amplitude)) {
        return MODULE_SCPI_ERR;
    }
    return result(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionAmplitudeQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, trg.funcgen.amplitude, 0, U_MAX, U_MAX / 2.0f);
}

int scpi_cmd_sourceVoltageFunctionOffset(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    if (!get_number(req, &value, 0, U_MAX, 0, &params.offset)) {
        return MODULE_SCPI_ERR;
    }
    return result(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionOffsetQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, trg.funcgen.offset, 0, U_MAX, 0);
}

int scpi_cmd_sourceVoltageFunctionDuty(module_scpi_req_t *req, uint8_t channel, module_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    if (!get_number(req, &value, 0, 100.0f, FUNCGEN_DUTY_DEF, &params.duty)) {
        return MODULE_SCPI_ERR;
    }
    return result(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionDutyQ(module_scpi_req_t *req, uint8_t channel, const module_scpi_number_t *value) {
    return result_value(req, value, trg.funcgen.duty, 0, 100.0f, FUNCGEN_DUTY_DEF);
}

////////////////////////////////////////////////////////////////////////////////
// The commands only BB3+ calls ("Internal" addressing). The first group is the
// same in every module with channels: the runtime keeps the status registers
// and the event queue.

int scpi_cmd_systemChannelCatalogQ(module_scpi_req_t *req, uint8_t channel) {
    module_scpi_result_int32(req, MODULE_CHANNEL_TYPE_POWER);
    module_scpi_result_int32(req, MODULE_CHANNEL_TYPE_DIGITAL_INPUT);
    return MODULE_SCPI_OK;
}

int scpi_cmd_coreStbQ(module_scpi_req_t *req, uint8_t channel) {
    module_scpi_result_int32(req, bb3_status_get_stb());
    return MODULE_SCPI_OK;
}

int scpi_cmd_statusInstrumentIsummaryQ(module_scpi_req_t *req, uint8_t channel) {
    for (uint8_t i = 0; i < BB3_STATUS_NUM_CHANNELS; i++) {
        uint16_t ques_condition, ques_event, oper_condition, oper_event;
        bb3_status_read_channel(i, &ques_condition, &ques_event, &oper_condition, &oper_event);
        module_scpi_result_int32(req, ques_condition);
        module_scpi_result_int32(req, ques_event);
        module_scpi_result_int32(req, oper_condition);
        module_scpi_result_int32(req, oper_event);
    }
    return MODULE_SCPI_OK;
}

int scpi_cmd_systemEventNextQ(module_scpi_req_t *req, uint8_t channel) {
    uint8_t type = BB3_EVENT_TYPE_NONE;
    uint8_t event_channel = BB3_SCPI_NO_CHANNEL;
    char text[BB3_STATUS_EVENT_TEXT_MAX_LENGTH + 1] = { 0 };
    bb3_status_pop_event(&type, &event_channel, text, sizeof(text));
    module_scpi_result_int32(req, type);
    module_scpi_result_int32(req, event_channel);
    result_text(req, text);
    return MODULE_SCPI_OK;
}

int scpi_cmd_initiateImmediate(module_scpi_req_t *req, uint8_t channel) {
    return result(req, trigger_initiate());
}

// This command has "Apply on sync" set, the run starts at the sync pulse
int scpi_cmd_coreTrg(module_scpi_req_t *req, uint8_t channel) {
    trigger_start_on_sync();
    return MODULE_SCPI_OK;
}

int scpi_cmd_abort(module_scpi_req_t *req, uint8_t channel) {
    trigger_abort();
    return MODULE_SCPI_OK;
}

int scpi_cmd_triggerStateQ(module_scpi_req_t *req, uint8_t channel) {
    module_scpi_result_int32(req, trigger_get_state());
    return MODULE_SCPI_OK;
}

int scpi_cmd_coreRst(module_scpi_req_t *req, uint8_t channel) {
    ch_reset();
    bb3_status_reset();
    return MODULE_SCPI_OK;
}

// BB3+ sends its local time after it connects and then every minute. This module
// has no use for it. A module with calibration would store the date with it.
int scpi_cmd_systemDate(module_scpi_req_t *req, uint8_t channel, int32_t year, int32_t month, int32_t day) {
    return MODULE_SCPI_OK;
}

int scpi_cmd_systemTime(module_scpi_req_t *req, uint8_t channel, int32_t hour, int32_t minute, int32_t second) {
    return MODULE_SCPI_OK;
}
