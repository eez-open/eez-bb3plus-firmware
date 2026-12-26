/*
 * EEZ DIB DCP405+ firmware
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "module.h"

#include <math.h>
#include <string.h>

#include "channel.h"
#include "hw.h"
#include "module_fields.h"

////////////////////////////////////////////////////////////////////////////////
// Series and parallel coupling: the leader (BB3_COUPLING_ROLE_LEADER) is the
// coupled channel, channel_state holds its values (e.g. 80 V in series) and the
// hardware of the leader gets its share (coupling_share_u, coupling_share_i at
// the DAC). The follower gets its share from the leader through the coupling
// fields, which BB3+ copies from one module to the other, and it sends back its
// measurement and its trips. Both apply a change of the set values at the same
// sync pulse: the leader's DAC waits for the pulse it requests
// (coupling_defer_dacs), the follower takes its share at that pulse. The output
// enable latches at the pulse anyway (do_output_enable requests the sync).
//
// ~DIB_FAULT: a module of the pair that trips pulls the line low (it is
// shared by all the slots), the other one switches its output off when it
// sees the falling edge, before BB3+ or the link could tell it; the line is
// released when the trip is cleared.
//
// Balancing (BB3 dib-dcp405.cpp voltageBalancing, currentBalancing): when
// the down programmer of a module of the pair has been sinking for
// BALANCING_DELAY_MS (its power is below -1 W, the other module pushes more
// than its share), the set value of the other module becomes the average of
// the two measurements, U in series, I in parallel. The value set before
// comes back when the sinking module leaves CV (series) or CC (parallel), or
// when the coupled value changes. In parallel the follower's down programmer
// is off (it would sink the leader's current), only the leader balances.
//
// Trigger, lists, function generator: both modules run them, started at the
// same sync pulse (*TRG). The trigger modes, ramps, output delay and the
// waveform shapes are the same in both (BB3+ copies the leader's fields), the
// follower gets its share of the trigger levels and the waveform amplitudes
// and offsets through the coupling fields, and BB3+ feeds it the leader's list
// steps, halved. A change of a running waveform waits for the sync pulse in both. While a transient runs, the leader writes its DACs at once
// and the follower doesn't take the set values of the coupling fields, and
// there is no balancing. A follower that stops early (e.g. a list underrun)
// switches the pair off.

static bb3_coupling_role_t coupling_role;
static bb3_coupling_type_t coupling_type;

static channel_rating_t rating;

// leader: the follower's share sent last, the counter of the clears
static bool coupling_sent;
static float sent_u_set, sent_i_set, sent_ovp_level, sent_opp_level;
static int32_t clear_count;
// leader: cleared, the follower hasn't reported that its trips are cleared
// yet (until then its trip bits are the ones from before the clear)
static bool clear_pending;

// leader: the DACs wait for the sync pulse; follower: the share is due at
// the pulse
static bb3_sync_action_t dac_sync;
static bb3_sync_action_t coupling_sync;

// both: a change of the running waveform is due at the pulse, of U and of I
static bb3_sync_action_t waveform_sync;
static bool waveform_changed[2];

// In a list both modules time the steps themselves, so they are not at the same time: HW OVP
// is off this long before the end of a step, see coupling_is_u_rise_ahead.
#define LIST_LOOK_AHEAD_US 10000

// the line is pulled by this module
static bool dib_fault_pulled;

// leader: the balancing
#define BALANCING_DELAY_MS 500
// sinking: the power is below this, in W (BB3 DP_NEG_LEV)
#define SINK_POWER_LEVEL -1.0f

typedef enum {
    BALANCED_NONE,
    BALANCED_LEADER,
    BALANCED_FOLLOWER
} balanced_t;

static balanced_t balanced;
// the share of the balanced module, U in series, I in parallel
static float balanced_value;
// the coupled set values the balancing is for
static float balanced_u_set, balanced_i_set;
// since when a module (0 the leader, 1 the follower) sinks, 0 if not
static uint32_t sink_start_ms[2];
// CV (series) or CC (parallel) of the modules, the last seen
static bool sink_mode[2];

// leader: the follower's output seen on since the leader's output went on
static bool follower_output_seen;
static bool leader_output_was_on;

static void update_rating(void) {
    float u = coupling_u_factor();
    float i = coupling_i_factor();
    float p = u * i;
    rating.U_MIN = channel_params.U_MIN * u;
    rating.U_DEF = channel_params.U_DEF * u;
    rating.U_MAX = channel_params.U_MAX * u;
    rating.I_MIN = channel_params.I_MIN * i;
    rating.I_DEF = channel_params.I_DEF * i;
    rating.I_MAX = channel_params.I_MAX * i;
    rating.PTOT = channel_params.PTOT * p;
    rating.OPP_MIN_LEVEL = channel_params.OPP_MIN_LEVEL * p;
    rating.OPP_DEFAULT_LEVEL = channel_params.OPP_DEFAULT_LEVEL * p;
}

const channel_rating_t *channel_rating(void) {
    if (rating.U_MAX == 0) {
        update_rating();
    }
    return &rating;
}

bool coupling_is_leader(void) {
    return coupling_role == BB3_COUPLING_ROLE_LEADER;
}

bool coupling_is_follower(void) {
    return coupling_role == BB3_COUPLING_ROLE_FOLLOWER;
}

bool coupling_is_parallel(void) {
    return (coupling_is_leader() || coupling_is_follower()) && coupling_type == BB3_COUPLING_TYPE_PARALLEL;
}

float coupling_u_factor(void) {
    return coupling_is_leader() && coupling_type == BB3_COUPLING_TYPE_SERIES ? 2.0f : 1.0f;
}

float coupling_i_factor(void) {
    return coupling_is_leader() && coupling_type == BB3_COUPLING_TYPE_PARALLEL ? 2.0f : 1.0f;
}

float coupling_share_u(float value) {
    return value / coupling_u_factor();
}

float coupling_share_i(float value) {
    return value / coupling_i_factor();
}

float coupling_set_share_u(float u_set) {
    if (balanced == BALANCED_LEADER && coupling_type == BB3_COUPLING_TYPE_SERIES) {
        return balanced_value;
    }
    return coupling_share_u(u_set);
}

float coupling_set_share_i(float i_set) {
    if (balanced == BALANCED_LEADER && coupling_type == BB3_COUPLING_TYPE_PARALLEL) {
        return balanced_value;
    }
    return coupling_share_i(i_set);
}

void coupling_mon_transform(uint8_t resource, float *offset, float *scale) {
    float factor = resource == CH_RESOURCE_U ? coupling_u_factor() : coupling_i_factor();
    *offset *= factor;
    *scale *= factor;
}

bool coupling_is_remote_sense_allowed(void) {
    return coupling_type != BB3_COUPLING_TYPE_SERIES || (!coupling_is_leader() && !coupling_is_follower());
}

float coupling_u_mon(float own) {
    return coupling_is_leader() && coupling_type == BB3_COUPLING_TYPE_SERIES ? own + module_fields.coupling.u_mon : own;
}

float coupling_i_mon(float own) {
    return coupling_is_leader() && coupling_type == BB3_COUPLING_TYPE_PARALLEL ? own + module_fields.coupling.i_mon : own;
}

static void set_dib_fault(bool pull) {
    if (pull != dib_fault_pulled) {
        dib_fault_pulled = pull;
        hw_set_dib_fault(pull);
    }
}

void coupling_set_role(bb3_coupling_role_t role, bb3_coupling_type_t type) {
    bool pair = role == BB3_COUPLING_ROLE_LEADER || role == BB3_COUPLING_ROLE_FOLLOWER;
    bool was_pair = coupling_is_leader() || coupling_is_follower();

    coupling_role = role;
    coupling_type = type;
    update_rating();

    bb3_sync_action_cancel(&dac_sync);
    bb3_sync_action_cancel(&coupling_sync);
    bb3_sync_action_cancel(&waveform_sync);
    waveform_changed[CH_RESOURCE_U] = waveform_changed[CH_RESOURCE_I] = false;
    set_dib_fault(false);
    coupling_sent = false;
    clear_pending = false;
    module_fields.coupling.output = false;
    balanced = BALANCED_NONE;
    sink_start_ms[0] = sink_start_ms[1] = 0;
    sink_mode[0] = sink_mode[1] = false;
    follower_output_seen = false;
    leader_output_was_on = false;

    // the follower's down programmer would sink the leader's current
    channel_set_dp_coupling_off(role == BB3_COUPLING_ROLE_FOLLOWER && type == BB3_COUPLING_TYPE_PARALLEL);

    // a pair starts and ends from the reset state, the output off
    if (pair || was_pair) {
        channel_reset();
    }

    if (role == BB3_COUPLING_ROLE_LEADER) {
        // the coupled channel: the limits and the protection levels of the pair
        channel_state.u_limit = rating.U_MAX;
        channel_state.i_limit = rating.I_MAX;
        channel_state.i_limit_user = rating.I_MAX;
        channel_state.p_limit = rating.PTOT;
        channel_state.ovp.level = rating.U_MAX;
        channel_state.opp.level = rating.OPP_DEFAULT_LEVEL;
    }
}

bool coupling_defer_dacs(void) {
    // a transient runs in both modules from the same pulse
    if (!coupling_is_leader() || trigger_is_running()) {
        return false;
    }
    // the follower gets its share in the same sync (coupling_tick)
    bb3_sync_action_request(&dac_sync);
    bb3_sync_request();
    return true;
}

bool coupling_defer_waveform(uint8_t resource) {
    if (!coupling_is_leader() && !coupling_is_follower()) {
        return false;
    }
    waveform_changed[resource] = true;
    bb3_sync_action_request(&waveform_sync);
    bb3_sync_request();
    return true;
}

static void waveform_sync_tick(void) {
    if (bb3_sync_action_take(&waveform_sync)) {
        for (uint8_t resource = 0; resource < 2; resource++) {
            if (waveform_changed[resource]) {
                waveform_changed[resource] = false;
                trigger_apply_waveform(resource);
            }
        }
    }
}

bool coupling_is_u_rise_ahead(void) {
    if (!coupling_is_parallel()) {
        return false;
    }
    if (bb3_trigger_is_start_pending()) {
        return true;
    }
    if (trigger_is_running()) {
        return bb3_sync_action_is_requested(&waveform_sync) || trigger_is_list_step_end(LIST_LOOK_AHEAD_US);
    }
    if (coupling_is_leader()) {
        return bb3_sync_action_is_requested(&dac_sync) && channel_is_u_dac_below_set();
    }
    return bb3_sync_action_is_requested(&coupling_sync) && module_fields.coupling.u_set > channel_state.u_set;
}

void coupling_on_trip(void) {
    if (coupling_is_leader() || coupling_is_follower()) {
        set_dib_fault(true);
    }
}

void coupling_on_clear_protection(void) {
    if (coupling_is_leader()) {
        // the follower clears its trips too
        module_fields.coupling.clear = ++clear_count;
        clear_pending = true;
    }
    set_dib_fault(false);
}

bool coupling_on_field(uint16_t index, bb3_field_value_t *value) {
    if (!coupling_is_follower()) {
        return true;
    }
    switch (index) {
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_U_SET):
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_I_SET):
        // stored, due at the sync pulse that follows
        bb3_sync_action_request(&coupling_sync);
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_OUTPUT):
        // latched at the sync pulse, together with the leader
        channel_output_enable(value->b);
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_OVP_STATE):
        channel_set_ovp_state(value->b);
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_OVP_TYPE):
        channel_set_ovp_type((uint8_t)value->i32);
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_OVP_LEVEL):
        channel_set_ovp_level(value->f);
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_OVP_DELAY):
        channel_set_ovp_delay(value->f);
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_OCP_STATE):
        channel_set_ocp_state(value->b);
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_OCP_DELAY):
        channel_set_ocp_delay(value->f);
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_OPP_STATE):
        channel_set_opp_state(value->b);
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_OPP_LEVEL):
        channel_set_opp_level(value->f);
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_OPP_DELAY):
        channel_set_opp_delay(value->f);
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_CLEAR):
        channel_clear_protection();
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_U_TRIGGER_LEVEL):
        channel_state.trigger_level[CH_RESOURCE_U] = value->f;
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_I_TRIGGER_LEVEL):
        channel_state.trigger_level[CH_RESOURCE_I] = value->f;
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_U_FUNC_AMPLITUDE):
        channel_state.funcgen[CH_RESOURCE_U].amplitude = value->f;
        trigger_funcgen_changed(CH_RESOURCE_U);
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_U_FUNC_OFFSET):
        channel_state.funcgen[CH_RESOURCE_U].offset = value->f;
        trigger_funcgen_changed(CH_RESOURCE_U);
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_I_FUNC_AMPLITUDE):
        channel_state.funcgen[CH_RESOURCE_I].amplitude = value->f;
        trigger_funcgen_changed(CH_RESOURCE_I);
        return true;
    case MODULE_FIELD_COUPLING(MODULE_COUPLING_I_FUNC_OFFSET):
        channel_state.funcgen[CH_RESOURCE_I].offset = value->f;
        trigger_funcgen_changed(CH_RESOURCE_I);
        return true;
    default:
        return true;
    }
}

#define TRIPPED_BITS (MODULE_ENUM_CHANNEL_STATUS_OVP_TRIPPED | MODULE_ENUM_CHANNEL_STATUS_OCP_TRIPPED | \
    MODULE_ENUM_CHANNEL_STATUS_OPP_TRIPPED | MODULE_ENUM_CHANNEL_STATUS_OTP_TRIPPED)

static uint32_t tripped_bits(void) {
    return (channel_state.ovp.tripped ? MODULE_ENUM_CHANNEL_STATUS_OVP_TRIPPED : 0) |
        (channel_state.ocp.tripped ? MODULE_ENUM_CHANNEL_STATUS_OCP_TRIPPED : 0) |
        (channel_state.opp.tripped ? MODULE_ENUM_CHANNEL_STATUS_OPP_TRIPPED : 0) |
        (channel_state.otp.tripped ? MODULE_ENUM_CHANNEL_STATUS_OTP_TRIPPED : 0);
}

static void end_balancing(void) {
    balanced_t was = balanced;
    balanced = BALANCED_NONE;
    sink_start_ms[0] = sink_start_ms[1] = 0;
    if (was == BALANCED_LEADER) {
        channel_write_dacs();
    }
}

// the other module than the one that sinks gets the average
static void balance(int sinking) {
    bool series = coupling_type == BB3_COUPLING_TYPE_SERIES;
    float value = series ? (channel_state.u_mon.avg + module_fields.coupling.u_mon) / 2 : (channel_state.i_mon.avg + module_fields.coupling.i_mon) / 2;
    if (value < 0) {
        value = 0;
    }
    balanced = sinking == 0 ? BALANCED_FOLLOWER : BALANCED_LEADER;
    balanced_value = value;
    balanced_u_set = channel_state.u_set;
    balanced_i_set = channel_state.i_set;
    if (balanced == BALANCED_LEADER) {
        channel_write_dacs();
    }
}

static void balancing_tick(void) {
    bool series = coupling_type == BB3_COUPLING_TYPE_SERIES;
    uint32_t status = (uint32_t)module_fields.coupling.status;
    bool active = channel_state.output_enabled && (status & MODULE_ENUM_CHANNEL_STATUS_OUTPUT_ENABLED) && !trigger_is_running();

    if (balanced != BALANCED_NONE && (!active || channel_state.u_set != balanced_u_set || channel_state.i_set != balanced_i_set)) {
        end_balancing();
    }

    // the module that sank leaves CV or CC: the other one gets its value back
    bool mode[2] = {
        series ? channel_state.cv_mode : channel_state.cc_mode,
        (status & (series ? MODULE_ENUM_CHANNEL_STATUS_CV : MODULE_ENUM_CHANNEL_STATUS_CC)) != 0
    };
    for (int m = 0; m < 2; m++) {
        if (mode[m] != sink_mode[m]) {
            sink_mode[m] = mode[m];
            if (balanced == (m == 0 ? BALANCED_FOLLOWER : BALANCED_LEADER)) {
                end_balancing();
            }
        }
    }

    if (!active) {
        return;
    }

    float power[2] = {
        channel_state.u_mon.avg * channel_state.i_mon.avg,
        module_fields.coupling.u_mon * module_fields.coupling.i_mon
    };
    uint32_t now = hw_tick_ms();
    for (int m = 0; m < 2; m++) {
        // the down programmer of the follower is off in parallel
        bool dp = m == 0 || series;
        if (!dp || power[m] >= SINK_POWER_LEVEL) {
            sink_start_ms[m] = 0;
        } else if (sink_start_ms[m] == 0) {
            sink_start_ms[m] = now ? now : 1;
        } else if (now - sink_start_ms[m] > BALANCING_DELAY_MS) {
            balance(m);
            // again after the delay, if it still sinks
            sink_start_ms[m] = now ? now : 1;
        }
    }
}

// a follower that stops early (e.g. a list underrun) switches the pair off:
// its output goes off after it was seen on since the leader's went on (an
// off from before doesn't count)
static void follower_output_tick(void) {
    bool follower_on = ((uint32_t)module_fields.coupling.status & MODULE_ENUM_CHANNEL_STATUS_OUTPUT_ENABLED) != 0;
    if (!channel_state.output_enabled) {
        leader_output_was_on = false;
        return;
    }
    if (!leader_output_was_on) {
        leader_output_was_on = true;
        follower_output_seen = false;
    }
    if (follower_on) {
        follower_output_seen = true;
    } else if (follower_output_seen) {
        follower_output_seen = false;
        channel_output_enable(false);
    }
}

static void leader_tick(void) {
    bool series = coupling_type == BB3_COUPLING_TYPE_SERIES;
    float u_set = coupling_share_u(channel_state.u_set);
    float i_set = coupling_share_i(channel_state.i_set);
    float ovp_level = series ? channel_state.ovp.level / 2 : channel_state.ovp.level;
    float opp_level = channel_state.opp.level / 2;

    follower_output_tick();
    balancing_tick();
    if (balanced == BALANCED_FOLLOWER) {
        if (series) {
            u_set = balanced_value;
        } else {
            i_set = balanced_value;
        }
    }

    // while a transient runs, both modules set their values themselves
    if (!trigger_is_running() && (!coupling_sent || u_set != sent_u_set || i_set != sent_i_set)) {
        coupling_sent = true;
        sent_u_set = u_set;
        sent_i_set = i_set;
        module_fields.coupling.u_set = u_set;
        module_fields.coupling.i_set = i_set;
        bb3_sync_request();
    }
    if (ovp_level != sent_ovp_level || opp_level != sent_opp_level) {
        sent_ovp_level = ovp_level;
        sent_opp_level = opp_level;
        module_fields.coupling.ovp_level = ovp_level;
        module_fields.coupling.opp_level = opp_level;
    }
    module_fields.coupling.output = channel_state.output_enabled;
    module_fields.coupling.ovp_state = channel_state.ovp.state;
    module_fields.coupling.ovp_type = channel_state.ovp_type;
    module_fields.coupling.ovp_delay = channel_state.ovp.delay;
    module_fields.coupling.ocp_state = channel_state.ocp.state;
    module_fields.coupling.ocp_delay = channel_state.ocp.delay;
    module_fields.coupling.opp_state = channel_state.opp.state;
    module_fields.coupling.opp_delay = channel_state.opp.delay;
    module_fields.coupling.u_trigger_level = coupling_share_u(channel_state.trigger_level[CH_RESOURCE_U]);
    module_fields.coupling.i_trigger_level = coupling_share_i(channel_state.trigger_level[CH_RESOURCE_I]);
    module_fields.coupling.u_func_amplitude = coupling_share_u(channel_state.funcgen[CH_RESOURCE_U].amplitude);
    module_fields.coupling.u_func_offset = coupling_share_u(channel_state.funcgen[CH_RESOURCE_U].offset);
    module_fields.coupling.i_func_amplitude = coupling_share_i(channel_state.funcgen[CH_RESOURCE_I].amplitude);
    module_fields.coupling.i_func_offset = coupling_share_i(channel_state.funcgen[CH_RESOURCE_I].offset);

    if (bb3_sync_action_take(&dac_sync)) {
        channel_write_dacs();
    }

    // a trip of the follower is a trip of the coupled channel
    uint32_t follower_trips = (uint32_t)module_fields.coupling.status & TRIPPED_BITS;
    if (clear_pending) {
        clear_pending = follower_trips != 0;
    } else {
        uint32_t follower_tripped = follower_trips & ~tripped_bits();
        if (follower_tripped) {
            channel_trip(follower_tripped);
        }
    }
}

static void follower_tick(void) {
    // while a transient runs, it sets the values
    if (bb3_sync_action_take(&coupling_sync) && !trigger_is_running()) {
        channel_set_voltage(module_fields.coupling.u_set);
        channel_set_current(module_fields.coupling.i_set);
    }
    module_fields.coupling.u_mon = channel_state.u_mon.avg;
    module_fields.coupling.i_mon = channel_state.i_mon.avg;
    module_fields.coupling.status = (int32_t)(tripped_bits() |
        (channel_state.output_enabled ? MODULE_ENUM_CHANNEL_STATUS_OUTPUT_ENABLED : 0) |
        (channel_state.cv_mode ? MODULE_ENUM_CHANNEL_STATUS_CV : 0) |
        (channel_state.cc_mode ? MODULE_ENUM_CHANNEL_STATUS_CC : 0));
}

void coupling_tick(void) {
    if (!coupling_is_leader() && !coupling_is_follower()) {
        return;
    }

    // the other module of the pair tripped
    if (hw_take_dib_fault_edge() && !dib_fault_pulled) {
        channel_all_outputs_off();
    }

    if (coupling_is_leader()) {
        leader_tick();
    } else {
        follower_tick();
    }

    waveform_sync_tick();
}
