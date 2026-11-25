/*
 * EEZ BB3+ Demo PSU module
 *
 * MIT License
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#include "module.h"
#include "hw.h"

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

bb3_scpi_result_t scpi_cmd_sourceVoltageLevelImmediateAmplitude(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    if (channel_is_follower()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CHANNELS_ARE_COUPLED);
    }
    float voltage;
    if (!bb3_scpi_get_number(req, &value, &voltage, 0, U_MAX, U_DEF, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    if (bb3_trigger_is_locked()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
    }
    if (voltage > channel_get_max_voltage()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_POWER_LIMIT_EXCEEDED);
    }
    channel_set_voltage(voltage);
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_sourceVoltageLevelImmediateAmplitudeQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, channel_state.u_set, 0, U_MAX, U_DEF);
}

bb3_scpi_result_t scpi_cmd_sourceCurrentLevelImmediateAmplitude(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    if (channel_is_follower()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CHANNELS_ARE_COUPLED);
    }
    float current;
    if (!bb3_scpi_get_number(req, &value, &current, 0, I_MAX, I_DEF, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    if (bb3_trigger_is_locked()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
    }
    if (current > channel_get_max_current()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_POWER_LIMIT_EXCEEDED);
    }
    channel_state.i_set = current;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_sourceCurrentLevelImmediateAmplitudeQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, channel_state.i_set, 0, I_MAX, I_DEF);
}

bb3_scpi_result_t scpi_cmd_sourceVoltageLimitPositiveImmediateAmplitudeQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, U_MAX, 0, U_MAX, U_MAX);
}

bb3_scpi_result_t scpi_cmd_sourceCurrentLimitPositiveImmediateAmplitudeQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, I_MAX, 0, I_MAX, I_MAX);
}

bb3_scpi_result_t scpi_cmd_sourcePowerLimitQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, P_MAX, 0, P_MAX, P_MAX);
}

////////////////////////////////////////////////////////////////////////////////
// Protections

// from the set voltage to the maximum voltage, as in the DCP405+
bb3_scpi_result_t scpi_cmd_sourceVoltageProtectionLevel(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return bb3_scpi_get_number(req, &value, &channel_state.ovp_level, channel_state.u_set, U_MAX, U_MAX, 0) ? BB3_SCPI_RESULT_OK : BB3_SCPI_RESULT_ERROR;
}

bb3_scpi_result_t scpi_cmd_sourceVoltageProtectionLevelQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, channel_state.ovp_level, channel_state.u_set, U_MAX, U_MAX);
}

bb3_scpi_result_t scpi_cmd_sourceVoltageProtectionState(bb3_scpi_req_t *req, uint8_t channel, bool state) {
    channel_state.ovp_enabled = state;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_sourceVoltageProtectionStateQ(bb3_scpi_req_t *req, uint8_t channel) {
    return bb3_scpi_result_bool(req, channel_state.ovp_enabled);
}

bb3_scpi_result_t scpi_cmd_sourceVoltageProtectionTrippedQ(bb3_scpi_req_t *req, uint8_t channel) {
    return bb3_scpi_result_bool(req, channel_state.ovp_tripped);
}

bb3_scpi_result_t scpi_cmd_sourceCurrentProtectionState(bb3_scpi_req_t *req, uint8_t channel, bool state) {
    channel_state.ocp_enabled = state;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_sourceCurrentProtectionStateQ(bb3_scpi_req_t *req, uint8_t channel) {
    return bb3_scpi_result_bool(req, channel_state.ocp_enabled);
}

bb3_scpi_result_t scpi_cmd_sourceCurrentProtectionTrippedQ(bb3_scpi_req_t *req, uint8_t channel) {
    return bb3_scpi_result_bool(req, channel_state.ocp_tripped);
}

bb3_scpi_result_t scpi_cmd_outputProtectionClear(bb3_scpi_req_t *req, bb3_scpi_channel_list_t chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    channel_clear_protection();
    return BB3_SCPI_RESULT_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The output

// This command has "Apply on sync" set: BB3+ follows it with a sync pulse, so
// all the modules change their outputs at the same moment. The handler only
// checks the command and prepares the change.
bb3_scpi_result_t scpi_cmd_outputState(bb3_scpi_req_t *req, bool enable, bb3_scpi_channel_list_t chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    if (channel_is_follower()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CHANNELS_ARE_COUPLED);
    }
    if (enable && channel_is_tripped()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION);
    }
    // the rules of the trigger, the same in all the modules
    if (enable != channel_is_output_enabled()) {
        bb3_scpi_error_t err = bb3_trigger_check_output_enable(trigger_is_armed_mode(), enable);
        if (err) {
            return bb3_scpi_error(req, err);
        }
    }
    channel_output_enable_on_sync(enable);
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_outputStateQ(bb3_scpi_req_t *req, bb3_scpi_channel_list_t chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_bool(req, channel_is_output_enabled());
}

////////////////////////////////////////////////////////////////////////////////
// Measurements

static bb3_scpi_result_t result_measurement(bb3_scpi_req_t *req, bb3_scpi_channel_list_t chanlist, float value) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_number(req, value);
}

bb3_scpi_result_t scpi_cmd_measureScalarVoltageDcQ(bb3_scpi_req_t *req, bb3_scpi_channel_list_t chanlist) {
    return result_measurement(req, chanlist, module_fields.u.mon);
}

bb3_scpi_result_t scpi_cmd_measureScalarCurrentDcQ(bb3_scpi_req_t *req, bb3_scpi_channel_list_t chanlist) {
    return result_measurement(req, chanlist, module_fields.i.mon);
}

bb3_scpi_result_t scpi_cmd_measureScalarPowerDcQ(bb3_scpi_req_t *req, bb3_scpi_channel_list_t chanlist) {
    return result_measurement(req, chanlist, module_fields.p.mon);
}

bb3_scpi_result_t scpi_cmd_measureScalarTemperatureDcQ(bb3_scpi_req_t *req, bb3_scpi_channel_list_t chanlist) {
    return result_measurement(req, chanlist, hw_read_temperature());
}

bb3_scpi_result_t scpi_cmd_measureDigitalByteQ(bb3_scpi_req_t *req, bb3_scpi_channel_list_t chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_DIN)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_int32(req, module_fields.din);
}

////////////////////////////////////////////////////////////////////////////////
// The simulation. These commands also show the addressing kinds, see "Addressing"
// in docs/module_firmware.md.

// Auto addressing: no channel list and no # suffix, so this is for the selected
// channel (INSTrument CH1, then SIMUlator:LOAD 10)
bb3_scpi_result_t scpi_cmd_simulatorLoad(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    if (channel != CHANNEL_POWER) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    // writing a field is enough, the runtime sends the change to BB3+
    return bb3_scpi_get_number(req, &value, &module_fields.load_r, LOAD_MIN, LOAD_MAX, LOAD_DEF, 0) ? BB3_SCPI_RESULT_OK : BB3_SCPI_RESULT_ERROR;
}

bb3_scpi_result_t scpi_cmd_simulatorLoadQ(bb3_scpi_req_t *req, uint8_t channel) {
    if (channel != CHANNEL_POWER) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    return bb3_scpi_result_number(req, module_fields.load_r);
}

// Module addressing: this is about the whole module, so there is no channel
bb3_scpi_result_t scpi_cmd_simulatorTemperatureAmbient(bb3_scpi_req_t *req, bb3_scpi_number_t value) {
    sim_ambient_temperature = (float)value.value;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_simulatorTemperatureAmbientQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_number(req, sim_ambient_temperature);
}

// Slot suffix addressing: SIMUlator1:READings? is for the module in slot 1
bb3_scpi_result_t scpi_cmd_simulatorReadingsQ(bb3_scpi_req_t *req) {
    return bb3_scpi_result_int32(req, (int32_t)bb3_readings_taken());
}

////////////////////////////////////////////////////////////////////////////////
// The trigger settings
//
// A CHOICE parameter is the value of a member of its enum (SCPI_... in
// module_scpi.h). BB3+ sends the commands with the enums TriggerMode, ListStop
// and Waveform itself, so EEZ Studio checks that their members have the values
// of bb3_trigger_mode_t, bb3_list_stop_t and bb3_waveform_shape_t.

static bb3_scpi_result_t set_trigger_mode(bb3_scpi_req_t *req, bb3_trigger_mode_t *resource_mode, int32_t mode) {
    if (bb3_trigger_is_locked()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
    }
    *resource_mode = (bb3_trigger_mode_t)mode;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_sourceVoltageMode(bb3_scpi_req_t *req, uint8_t channel, int32_t mode) {
    return set_trigger_mode(req, &trigger_settings.u_mode, mode);
}

bb3_scpi_result_t scpi_cmd_sourceVoltageModeQ(bb3_scpi_req_t *req, uint8_t channel) {
    return bb3_scpi_result_choice(req, trigger_settings.u_mode);
}

bb3_scpi_result_t scpi_cmd_sourceCurrentMode(bb3_scpi_req_t *req, uint8_t channel, int32_t mode) {
    return set_trigger_mode(req, &trigger_settings.i_mode, mode);
}

bb3_scpi_result_t scpi_cmd_sourceCurrentModeQ(bb3_scpi_req_t *req, uint8_t channel) {
    return bb3_scpi_result_choice(req, trigger_settings.i_mode);
}

bb3_scpi_result_t scpi_cmd_sourceVoltageLevelTriggeredAmplitude(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return bb3_scpi_get_number(req, &value, &trigger_settings.u_level, 0, U_MAX, U_DEF, 0) ? BB3_SCPI_RESULT_OK : BB3_SCPI_RESULT_ERROR;
}

bb3_scpi_result_t scpi_cmd_sourceVoltageLevelTriggeredAmplitudeQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trigger_settings.u_level, 0, U_MAX, U_DEF);
}

bb3_scpi_result_t scpi_cmd_sourceCurrentLevelTriggeredAmplitude(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return bb3_scpi_get_number(req, &value, &trigger_settings.i_level, 0, I_MAX, I_DEF, 0) ? BB3_SCPI_RESULT_OK : BB3_SCPI_RESULT_ERROR;
}

bb3_scpi_result_t scpi_cmd_sourceCurrentLevelTriggeredAmplitudeQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trigger_settings.i_level, 0, I_MAX, I_DEF);
}

bb3_scpi_result_t scpi_cmd_sourceVoltageRampDuration(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return bb3_scpi_get_number(req, &value, &trigger_settings.u_ramp, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF, 0) ? BB3_SCPI_RESULT_OK : BB3_SCPI_RESULT_ERROR;
}

bb3_scpi_result_t scpi_cmd_sourceVoltageRampDurationQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trigger_settings.u_ramp, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF);
}

bb3_scpi_result_t scpi_cmd_sourceCurrentRampDuration(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    return bb3_scpi_get_number(req, &value, &trigger_settings.i_ramp, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF, 0) ? BB3_SCPI_RESULT_OK : BB3_SCPI_RESULT_ERROR;
}

bb3_scpi_result_t scpi_cmd_sourceCurrentRampDurationQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trigger_settings.i_ramp, RAMP_DURATION_MIN, RAMP_DURATION_MAX, RAMP_DURATION_DEF);
}

bb3_scpi_result_t scpi_cmd_outputDelayDuration(bb3_scpi_req_t *req, bb3_scpi_number_t duration, bb3_scpi_channel_list_t chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_get_number(req, &duration, &trigger_settings.output_delay, 0, OUTPUT_DELAY_MAX, 0, 0) ? BB3_SCPI_RESULT_OK : BB3_SCPI_RESULT_ERROR;
}

bb3_scpi_result_t scpi_cmd_outputDelayDurationQ(bb3_scpi_req_t *req, bb3_scpi_channel_list_t chanlist, const bb3_scpi_number_t *value) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_value(req, value, trigger_settings.output_delay, 0, OUTPUT_DELAY_MAX, 0);
}

bb3_scpi_result_t scpi_cmd_outputStateTriggered(bb3_scpi_req_t *req, bool enable, bb3_scpi_channel_list_t chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    trigger_settings.output_state = enable;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_outputStateTriggeredQ(bb3_scpi_req_t *req, bb3_scpi_channel_list_t chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_bool(req, trigger_settings.output_state);
}

bb3_scpi_result_t scpi_cmd_triggerSequenceExitCondition(bb3_scpi_req_t *req, int32_t condition, bb3_scpi_channel_list_t chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    if (bb3_trigger_is_locked()) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER);
    }
    trigger_settings.list_stop = (bb3_list_stop_t)condition;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t scpi_cmd_triggerSequenceExitConditionQ(bb3_scpi_req_t *req, bb3_scpi_channel_list_t chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_result_choice(req, trigger_settings.list_stop);
}

////////////////////////////////////////////////////////////////////////////////
// Lists: BB3+ keeps the lists and feeds the steps to the module during the run

bb3_scpi_result_t scpi_cmd_sourceListBufferCapabilityQ(bb3_scpi_req_t *req, uint8_t channel) {
    bb3_scpi_result_int32(req, LIST_BUFFER_STEPS);
    bb3_scpi_result_number(req, LIST_DWELL_MIN);
    return bb3_scpi_result_number(req, LIST_DWELL_MAX);
}

// This module has one current range, so it doesn't need maxCurrent
bb3_scpi_result_t scpi_cmd_sourceListBufferDefine(bb3_scpi_req_t *req, uint8_t channel, int32_t steps, bb3_scpi_number_t maxCurrent,
    bb3_scpi_number_t firstVoltage, bb3_scpi_number_t firstCurrent, bb3_scpi_number_t lastVoltage, bb3_scpi_number_t lastCurrent,
    const int32_t *cyclicLength)
{
    if (steps < 0 || (cyclicLength && *cyclicLength < 0)) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    }
    return bb3_scpi_check_error(req, trigger_list_define((uint32_t)steps, (float)firstVoltage.value, (float)firstCurrent.value,
        (float)lastVoltage.value, (float)lastCurrent.value, cyclicLength ? (uint32_t)*cyclicLength : 0));
}

bb3_scpi_result_t scpi_cmd_sourceListBufferData(bb3_scpi_req_t *req, uint8_t channel, int32_t firstStep, bb3_scpi_block_t data) {
    if (firstStep < 0) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
    }
    return bb3_scpi_check_error(req, trigger_list_data((uint32_t)firstStep, data.data, data.length));
}

bb3_scpi_result_t scpi_cmd_sourceListBufferStateQ(bb3_scpi_req_t *req, uint8_t channel) {
    uint32_t step, next_step, free_steps;
    bool underrun;
    trigger_list_get_state(&step, &next_step, &free_steps, &underrun);
    bb3_scpi_result_int32(req, (int32_t)step);
    bb3_scpi_result_int32(req, (int32_t)next_step);
    bb3_scpi_result_int32(req, (int32_t)free_steps);
    return bb3_scpi_result_bool(req, underrun);
}

////////////////////////////////////////////////////////////////////////////////
// The function generator. It drives the voltage, the current stays at its set
// value. BB3+ runs the page and sets the parameters with these commands.

// Pairs of the resource type and its default label
bb3_scpi_result_t scpi_cmd_systemChannelFunctionCatalogQ(bb3_scpi_req_t *req, bb3_scpi_channel_list_t chanlist) {
    if (!bb3_scpi_check_channel(req, chanlist, CHANNEL_POWER)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    bb3_scpi_result_string(req, "U");
    return bb3_scpi_result_string(req, "U");
}

// The handlers change one parameter in a copy, trigger_set_funcgen() checks it

bb3_scpi_result_t scpi_cmd_sourceVoltageFunctionShape(bb3_scpi_req_t *req, uint8_t channel, int32_t shape) {
    bb3_waveform_params_t params = trigger_settings.funcgen;
    bb3_waveform_set_shape(&params, (bb3_waveform_shape_t)shape);
    return bb3_scpi_check_error(req, trigger_set_funcgen(&params));
}

bb3_scpi_result_t scpi_cmd_sourceVoltageFunctionShapeQ(bb3_scpi_req_t *req, uint8_t channel) {
    return bb3_scpi_result_choice(req, trigger_settings.funcgen.waveform);
}

bb3_scpi_result_t scpi_cmd_sourceVoltageFunctionFrequency(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trigger_settings.funcgen;
    if (!bb3_scpi_get_number(req, &value, &params.frequency, FUNCGEN_FREQUENCY_MIN, FUNCGEN_FREQUENCY_MAX, FUNCGEN_FREQUENCY_DEF, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_check_error(req, trigger_set_funcgen(&params));
}

bb3_scpi_result_t scpi_cmd_sourceVoltageFunctionFrequencyQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trigger_settings.funcgen.frequency, FUNCGEN_FREQUENCY_MIN, FUNCGEN_FREQUENCY_MAX, FUNCGEN_FREQUENCY_DEF);
}

bb3_scpi_result_t scpi_cmd_sourceVoltageFunctionPhaseshift(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trigger_settings.funcgen;
    if (!bb3_scpi_get_number(req, &value, &params.phase_shift, 0, 360.0f, 0, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_check_error(req, trigger_set_funcgen(&params));
}

bb3_scpi_result_t scpi_cmd_sourceVoltageFunctionPhaseshiftQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trigger_settings.funcgen.phase_shift, 0, 360.0f, 0);
}

bb3_scpi_result_t scpi_cmd_sourceVoltageFunctionAmplitude(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trigger_settings.funcgen;
    if (!bb3_scpi_get_number(req, &value, &params.amplitude, 0, U_MAX, U_MAX / 2.0f, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_check_error(req, trigger_set_funcgen(&params));
}

bb3_scpi_result_t scpi_cmd_sourceVoltageFunctionAmplitudeQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trigger_settings.funcgen.amplitude, 0, U_MAX, U_MAX / 2.0f);
}

bb3_scpi_result_t scpi_cmd_sourceVoltageFunctionOffset(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trigger_settings.funcgen;
    // the DC level is the amplitude, as in the other modules
    if (params.waveform == BB3_WAVEFORM_DC) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_EXECUTION_ERROR);
    }
    if (!bb3_scpi_get_number(req, &value, &params.offset, 0, U_MAX, 0, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_check_error(req, trigger_set_funcgen(&params));
}

bb3_scpi_result_t scpi_cmd_sourceVoltageFunctionOffsetQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trigger_settings.funcgen.offset, 0, U_MAX, 0);
}

bb3_scpi_result_t scpi_cmd_sourceVoltageFunctionDuty(bb3_scpi_req_t *req, uint8_t channel, bb3_scpi_number_t value) {
    bb3_waveform_params_t params = trigger_settings.funcgen;
    if (!bb3_scpi_get_number(req, &value, &params.duty, 0, 100.0f, FUNCGEN_DUTY_DEF, 0)) {
        return BB3_SCPI_RESULT_ERROR;
    }
    return bb3_scpi_check_error(req, trigger_set_funcgen(&params));
}

bb3_scpi_result_t scpi_cmd_sourceVoltageFunctionDutyQ(bb3_scpi_req_t *req, uint8_t channel, const bb3_scpi_number_t *value) {
    return bb3_scpi_result_value(req, value, trigger_settings.funcgen.duty, 0, 100.0f, FUNCGEN_DUTY_DEF);
}
