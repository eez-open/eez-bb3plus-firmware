#include "module.h"

////////////////////////////////////////////////////////////////////////////////
// The SCPI commands. They are defined in the SCPI section of
// module-demo-psu.eez-project, and Studio generates the prototypes in
// module_scpi.h. The commands BB3+ itself calls are listed in "SCPI used by BB3+"
// in docs/module_protocol.md.
//
// The module has one power channel, so the handlers of the [SOURce#] commands
// don't look at their channel parameter: BB3+ only sends them to that channel.
// The commands with a channel list can name the digital input too, so they check.
//
// The helpers bb3_scpi_... are in bb3-module.h: bb3_scpi_get_number takes a
// number parameter or what MIN, MAX and DEF stand for, bb3_scpi_result_value
// answers a query with an optional MIN, MAX or DEF.

////////////////////////////////////////////////////////////////////////////////
// The set values and their limits

int scpi_cmd_sourceVoltageLevel(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    if (ch_is_follower()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CHANNELS_ARE_COUPLED);
    }
    float voltage;
    if (!bb3_scpi_get_number(req, &value, 0, U_MAX, U_DEF, 0, &voltage)) {
        return BB3_SCPI_ERR;
    }
    if (bb3_trigger_is_locked()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
    }
    if (voltage > ch_get_max_voltage()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_POWER_LIMIT_EXCEEDED);
    }
    ch_set_voltage(voltage);
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceVoltageLevelQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, ch.u_set, 0, U_MAX, U_DEF);
}

int scpi_cmd_sourceCurrentLevel(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    if (ch_is_follower()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CHANNELS_ARE_COUPLED);
    }
    float current;
    if (!bb3_scpi_get_number(req, &value, 0, I_MAX, I_DEF, 0, &current)) {
        return BB3_SCPI_ERR;
    }
    if (bb3_trigger_is_locked()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
    }
    if (current > ch_get_max_current()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_POWER_LIMIT_EXCEEDED);
    }
    ch.i_set = current;
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceCurrentLevelQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, ch.i_set, 0, I_MAX, I_DEF);
}

int scpi_cmd_sourceVoltageLimitQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, U_MAX, 0, U_MAX, U_MAX);
}

int scpi_cmd_sourceCurrentLimitQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, I_MAX, 0, I_MAX, I_MAX);
}

int scpi_cmd_sourcePowerLimitQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, P_MAX, 0, P_MAX, P_MAX);
}

////////////////////////////////////////////////////////////////////////////////
// Protections

// from the set voltage to the maximum voltage, as in the DCP405+
int scpi_cmd_sourceVoltageProtectionLevel(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return bb3_scpi_get_number(req, &value, ch.u_set, U_MAX, U_MAX, 0, &ch.ovp_level) ? BB3_SCPI_OK : BB3_SCPI_ERR;
}

int scpi_cmd_sourceVoltageProtectionLevelQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, ch.ovp_level, ch.u_set, U_MAX, U_MAX);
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
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_ERR;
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
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_ERR;
    }
    if (ch_is_follower()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CHANNELS_ARE_COUPLED);
    }
    if (enable && ch_is_tripped()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION);
    }
    // the rules of the trigger, the same in all the modules
    if (enable != ch_is_output_enabled()) {
        int err = bb3_trigger_check_output_enable(trigger_is_armed_mode(), enable);
        if (err) {
            return bb3_scpi_error(req, (int16_t)err);
        }
    }
    ch_output_enable_on_sync(enable);
    return BB3_SCPI_OK;
}

int scpi_cmd_outputStateQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_ERR;
    }
    bb3_scpi_result_bool(req, ch_is_output_enabled());
    return BB3_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// Measurements

static int result_measurement(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist, float value) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_ERR;
    }
    bb3_scpi_result_number(req, value);
    return BB3_SCPI_OK;
}

int scpi_cmd_measureScalarVoltageDcQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    return result_measurement(req, chanlist, module_fields.u.mon);
}

int scpi_cmd_measureScalarCurrentDcQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    return result_measurement(req, chanlist, module_fields.i.mon);
}

int scpi_cmd_measureScalarPowerDcQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    return result_measurement(req, chanlist, module_fields.p.mon);
}

int scpi_cmd_measureScalarTemperatureDcQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    return result_measurement(req, chanlist, hw_read_temperature());
}

int scpi_cmd_measureDigitalByteQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_DIN)) {
        return BB3_SCPI_ERR;
    }
    bb3_scpi_result_int32(req, module_fields.din);
    return BB3_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The simulation. These commands also show the addressing kinds, see "Addressing"
// in docs/module_firmware.md.

// Auto addressing: no channel list and no # suffix, so this is for the selected
// channel (INSTrument CH1, then SIMUlator:LOAD 10)
int scpi_cmd_simulatorLoad(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    if (channel != CHANNEL_POWER) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    // writing a field is enough, the runtime sends the change to BB3+
    return bb3_scpi_get_number(req, &value, LOAD_MIN, LOAD_MAX, LOAD_DEF, 0, &module_fields.load_r) ? BB3_SCPI_OK : BB3_SCPI_ERR;
}

int scpi_cmd_simulatorLoadQ(bb3_scpi_req_t *req, uint8_t channel) {
    if (channel != CHANNEL_POWER) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    bb3_scpi_result_number(req, module_fields.load_r);
    return BB3_SCPI_OK;
}

// Module addressing: this is about the whole module, so there is no channel
int scpi_cmd_simulatorTemperatureAmbient(bb3_scpi_req_t *req, bb3_scpi_number_t value) {
    sim_ambient_temperature = (float)value.value;
    return BB3_SCPI_OK;
}

int scpi_cmd_simulatorTemperatureAmbientQ(bb3_scpi_req_t *req) {
    bb3_scpi_result_number(req, sim_ambient_temperature);
    return BB3_SCPI_OK;
}

// Slot suffix addressing: SIMUlator1:READings? is for the module in slot 1
int scpi_cmd_simulatorReadingsQ(bb3_scpi_req_t *req) {
    bb3_scpi_result_int32(req, (int32_t)hw_readings_taken());
    return BB3_SCPI_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The trigger settings

static int set_trigger_mode(bb3_scpi_req_t *req, bb3_trigger_mode_t *resource_mode, int32_t mode) {
    if (bb3_trigger_is_locked()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
    }
    *resource_mode = (bb3_trigger_mode_t)mode;
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceVoltageMode(bb3_scpi_req_t *req, uint8_t channel, int32_t mode) {
    return set_trigger_mode(req, &trg.u_mode, mode);
}

int scpi_cmd_sourceVoltageModeQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_choice(req, trg.u_mode);
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceCurrentMode(bb3_scpi_req_t *req, uint8_t channel, int32_t mode) {
    return set_trigger_mode(req, &trg.i_mode, mode);
}

int scpi_cmd_sourceCurrentModeQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_choice(req, trg.i_mode);
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceVoltageTriggered(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return bb3_scpi_get_number(req, &value, 0, U_MAX, U_DEF, 0, &trg.u_level) ? BB3_SCPI_OK : BB3_SCPI_ERR;
}

int scpi_cmd_sourceVoltageTriggeredQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trg.u_level, 0, U_MAX, U_DEF);
}

int scpi_cmd_sourceCurrentTriggered(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return bb3_scpi_get_number(req, &value, 0, I_MAX, I_DEF, 0, &trg.i_level) ? BB3_SCPI_OK : BB3_SCPI_ERR;
}

int scpi_cmd_sourceCurrentTriggeredQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trg.i_level, 0, I_MAX, I_DEF);
}

int scpi_cmd_sourceVoltageRampDuration(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return bb3_scpi_get_number(req, &value, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF, 0, &trg.u_ramp) ? BB3_SCPI_OK : BB3_SCPI_ERR;
}

int scpi_cmd_sourceVoltageRampDurationQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trg.u_ramp, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF);
}

int scpi_cmd_sourceCurrentRampDuration(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return bb3_scpi_get_number(req, &value, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF, 0, &trg.i_ramp) ? BB3_SCPI_OK : BB3_SCPI_ERR;
}

int scpi_cmd_sourceCurrentRampDurationQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trg.i_ramp, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF);
}

int scpi_cmd_outputDelayDuration(bb3_scpi_req_t *req, bb3_scpi_number_t duration, const bb3_scpi_channel_list_t *chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_ERR;
    }
    return bb3_scpi_get_number(req, &duration, 0, OUTPUT_DELAY_MAX, 0, 0, &trg.output_delay) ? BB3_SCPI_OK : BB3_SCPI_ERR;
}

int scpi_cmd_outputDelayDurationQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist, const bb3_scpi_number_t *value) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_ERR;
    }
    return bb3_scpi_result_value(req, value, trg.output_delay, 0, OUTPUT_DELAY_MAX, 0);
}

int scpi_cmd_outputStateTriggered(bb3_scpi_req_t *req, bool enable, const bb3_scpi_channel_list_t *chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_ERR;
    }
    trg.output_state = enable;
    return BB3_SCPI_OK;
}

int scpi_cmd_outputStateTriggeredQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_ERR;
    }
    bb3_scpi_result_bool(req, trg.output_state);
    return BB3_SCPI_OK;
}

int scpi_cmd_triggerSequenceExitCondition(bb3_scpi_req_t *req, int32_t condition, const bb3_scpi_channel_list_t *chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_ERR;
    }
    if (bb3_trigger_is_locked()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
    }
    trg.list_stop = (bb3_list_stop_t)condition;
    return BB3_SCPI_OK;
}

int scpi_cmd_triggerSequenceExitConditionQ(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_ERR;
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
        return bb3_scpi_error(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    }
    return bb3_scpi_check_error(req, list_define((uint32_t)steps, (float)firstVoltage.value, (float)firstCurrent.value,
        (float)lastVoltage.value, (float)lastCurrent.value, cyclicLength ? (uint32_t)*cyclicLength : 0));
}

int scpi_cmd_sourceListBufferData(bb3_scpi_req_t *req, uint8_t channel, int32_t firstStep, bb3_scpi_block_t data) {
    if (firstStep < 0) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    }
    return bb3_scpi_check_error(req, list_data((uint32_t)firstStep, data.data, data.length));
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
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_ERR;
    }
    bb3_scpi_result_string(req, "U");
    bb3_scpi_result_string(req, "U");
    return BB3_SCPI_OK;
}

// The handlers change one parameter in a copy, trigger_set_funcgen() checks it

int scpi_cmd_sourceVoltageFunctionShape(bb3_scpi_req_t *req, uint8_t channel, int32_t shape) {
    bb3_waveform_params_t params = trg.funcgen;
    bb3_waveform_set_shape(&params, (bb3_waveform_shape_t)shape);
    return bb3_scpi_check_error(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionShapeQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_choice(req, trg.funcgen.waveform);
    return BB3_SCPI_OK;
}

int scpi_cmd_sourceVoltageFunctionFrequency(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    if (!bb3_scpi_get_number(req, &value, FUNCGEN_FREQUENCY_MIN, FUNCGEN_FREQUENCY_MAX, FUNCGEN_FREQUENCY_DEF, 0, &params.frequency)) {
        return BB3_SCPI_ERR;
    }
    return bb3_scpi_check_error(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionFrequencyQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trg.funcgen.frequency, FUNCGEN_FREQUENCY_MIN, FUNCGEN_FREQUENCY_MAX, FUNCGEN_FREQUENCY_DEF);
}

int scpi_cmd_sourceVoltageFunctionPhaseshift(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    if (!bb3_scpi_get_number(req, &value, 0, 360.0f, 0, 0, &params.phase_shift)) {
        return BB3_SCPI_ERR;
    }
    return bb3_scpi_check_error(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionPhaseshiftQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trg.funcgen.phase_shift, 0, 360.0f, 0);
}

int scpi_cmd_sourceVoltageFunctionAmplitude(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    if (!bb3_scpi_get_number(req, &value, 0, U_MAX, U_MAX / 2.0f, 0, &params.amplitude)) {
        return BB3_SCPI_ERR;
    }
    return bb3_scpi_check_error(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionAmplitudeQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trg.funcgen.amplitude, 0, U_MAX, U_MAX / 2.0f);
}

int scpi_cmd_sourceVoltageFunctionOffset(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    // the DC level is the amplitude, as in the other modules
    if (params.waveform == BB3_WAVEFORM_DC) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_EXECUTION_ERROR);
    }
    if (!bb3_scpi_get_number(req, &value, 0, U_MAX, 0, 0, &params.offset)) {
        return BB3_SCPI_ERR;
    }
    return bb3_scpi_check_error(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionOffsetQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trg.funcgen.offset, 0, U_MAX, 0);
}

int scpi_cmd_sourceVoltageFunctionDuty(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trg.funcgen;
    if (!bb3_scpi_get_number(req, &value, 0, 100.0f, FUNCGEN_DUTY_DEF, 0, &params.duty)) {
        return BB3_SCPI_ERR;
    }
    return bb3_scpi_check_error(req, trigger_set_funcgen(&params));
}

int scpi_cmd_sourceVoltageFunctionDutyQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trg.funcgen.duty, 0, 100.0f, FUNCGEN_DUTY_DEF);
}

////////////////////////////////////////////////////////////////////////////////
// The commands only BB3+ calls ("Internal" addressing). The status and the
// trigger handlers are the same in every module: the runtime keeps the status
// registers, the event queue and the trigger state.

int scpi_cmd_systemChannelCatalogQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_int32(req, BB3_CHANNEL_TYPE_POWER);
    bb3_scpi_result_int32(req, BB3_CHANNEL_TYPE_DIGITAL_INPUT);
    return BB3_SCPI_OK;
}

int scpi_cmd_systemSnoQ(bb3_scpi_req_t *req, uint8_t channel) {
    uint32_t id[3];
    hw_get_unique_id(id);
    return bb3_scpi_serial_number(req, id, 3);
}

int scpi_cmd_coreStbQ(bb3_scpi_req_t *req, uint8_t channel) {
    return bb3_status_scpi_stb(req);
}

int scpi_cmd_statusInstrumentIsummaryQ(bb3_scpi_req_t *req, uint8_t channel) {
    return bb3_status_scpi_isummary(req);
}

int scpi_cmd_systemEventNextQ(bb3_scpi_req_t *req, uint8_t channel) {
    return bb3_status_scpi_event_next(req);
}

// The runtime calls initiate() of trigger.c
int scpi_cmd_initiateImmediate(bb3_scpi_req_t *req, uint8_t channel) {
    return bb3_trigger_scpi_initiate(req);
}

// This command has "Apply on sync" set, the run starts at the sync pulse
int scpi_cmd_coreTrg(bb3_scpi_req_t *req, uint8_t channel) {
    return bb3_trigger_scpi_trg(req);
}

int scpi_cmd_abort(bb3_scpi_req_t *req, uint8_t channel) {
    return bb3_trigger_scpi_abort(req);
}

int scpi_cmd_triggerStateQ(bb3_scpi_req_t *req, uint8_t channel) {
    return bb3_trigger_scpi_state(req);
}

int scpi_cmd_coreRst(bb3_scpi_req_t *req, uint8_t channel) {
    ch_reset();
    bb3_status_reset();
    return BB3_SCPI_OK;
}
