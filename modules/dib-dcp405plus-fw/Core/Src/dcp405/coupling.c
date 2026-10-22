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

#include "dcp405.h"

#include <math.h>
#include <string.h>

#include "channel.h"
#include "module_fields.h"

////////////////////////////////////////////////////////////////////////////////
// Series and parallel coupling: the leader (BB3_COUPLING_ROLE_LEADER) is the
// coupled channel, ch holds its values (e.g. 80 V in series) and the hardware
// of the leader gets its share (cpl_share_u, cpl_share_i at the DAC). The
// follower gets its share from the leader through the link fields, which BB3+
// copies from one module to the other, and it sends back its measurement and
// its trips. Both apply a change of the set values at the same sync pulse: the
// leader's DAC waits for the pulse it requests (cpl_defer_dacs), the follower
// takes its share at that pulse. The output enable latches at the pulse
// anyway (do_output_enable requests the sync).
//
// ~DIB_FAULT: a module of the pair that trips pulls the line low (it is
// shared by all the slots), the other one switches its output off when it
// sees the falling edge, before BB3+ or the link could tell it; the line is
// released when the trip is cleared.
//
// Lists and the function generator are not split yet: the trigger modes stay
// FIXED while coupled (tr_set_trigger_mode).

static bb3_coupling_role_t cpl_role;
static bb3_coupling_type_t cpl_type;

static ch_rating_t rating;

// leader: the follower's share sent last, the counter of the clears
static bool link_sent;
static float sent_u_set, sent_i_set, sent_ovp_level, sent_opp_level;
static int32_t clear_count;
// leader: cleared, the follower hasn't reported that its trips are cleared
// yet (until then its trip bits are the ones from before the clear)
static bool clear_pending;

// leader: the DACs wait for the sync pulse; follower: the share is due at
// the pulse
static bb3_sync_action_t dac_sync;
static bb3_sync_action_t link_sync;

// the line is pulled by this module
static bool dib_fault_pulled;

static void update_rating(void) {
    float u = cpl_u_factor();
    float i = cpl_i_factor();
    float p = u * i;
    rating.U_MIN = ch_params.U_MIN * u;
    rating.U_DEF = ch_params.U_DEF * u;
    rating.U_MAX = ch_params.U_MAX * u;
    rating.I_MIN = ch_params.I_MIN * i;
    rating.I_DEF = ch_params.I_DEF * i;
    rating.I_MAX = ch_params.I_MAX * i;
    rating.PTOT = ch_params.PTOT * p;
    rating.OPP_MIN_LEVEL = ch_params.OPP_MIN_LEVEL * p;
    rating.OPP_DEFAULT_LEVEL = ch_params.OPP_DEFAULT_LEVEL * p;
}

const ch_rating_t *ch_rating(void) {
    if (rating.U_MAX == 0) {
        update_rating();
    }
    return &rating;
}

bool cpl_is_leader(void) {
    return cpl_role == BB3_COUPLING_ROLE_LEADER;
}

bool cpl_is_follower(void) {
    return cpl_role == BB3_COUPLING_ROLE_FOLLOWER;
}

float cpl_u_factor(void) {
    return cpl_is_leader() && cpl_type == BB3_COUPLING_TYPE_SERIES ? 2.0f : 1.0f;
}

float cpl_i_factor(void) {
    return cpl_is_leader() && cpl_type == BB3_COUPLING_TYPE_PARALLEL ? 2.0f : 1.0f;
}

float cpl_share_u(float value) {
    return value / cpl_u_factor();
}

float cpl_share_i(float value) {
    return value / cpl_i_factor();
}

float cpl_u_mon(float own) {
    return cpl_is_leader() && cpl_type == BB3_COUPLING_TYPE_SERIES ? own + module_fields.link_u_mon : own;
}

float cpl_i_mon(float own) {
    return cpl_is_leader() && cpl_type == BB3_COUPLING_TYPE_PARALLEL ? own + module_fields.link_i_mon : own;
}

static void set_dib_fault(bool pull) {
    if (pull != dib_fault_pulled) {
        dib_fault_pulled = pull;
        hw_set_dib_fault(pull);
    }
}

void cpl_set_role(bb3_coupling_role_t role, bb3_coupling_type_t type) {
    bool pair = role == BB3_COUPLING_ROLE_LEADER || role == BB3_COUPLING_ROLE_FOLLOWER;
    bool was_pair = cpl_is_leader() || cpl_is_follower();

    cpl_role = role;
    cpl_type = type;
    update_rating();

    bb3_sync_action_cancel(&dac_sync);
    bb3_sync_action_cancel(&link_sync);
    set_dib_fault(false);
    link_sent = false;
    clear_pending = false;
    module_fields.link_output = false;

    // a pair starts and ends from the reset state, the output off
    if (pair || was_pair) {
        ch_reset();
    }

    if (role == BB3_COUPLING_ROLE_LEADER) {
        // the coupled channel: the limits and the protection levels of the pair
        ch.u_limit = rating.U_MAX;
        ch.i_limit = rating.I_MAX;
        ch.p_limit = rating.PTOT;
        ch.ovp.level = rating.U_MAX;
        ch.opp.level = rating.OPP_DEFAULT_LEVEL;
    }
}

bool cpl_defer_dacs(void) {
    if (!cpl_is_leader()) {
        return false;
    }
    // the follower gets its share in the same sync (cpl_tick)
    bb3_sync_action_request(&dac_sync);
    bb3_request_sync();
    return true;
}

void cpl_on_trip(void) {
    if (cpl_is_leader() || cpl_is_follower()) {
        set_dib_fault(true);
    }
}

void cpl_on_clear_protection(void) {
    if (cpl_is_leader()) {
        // the follower clears its trips too
        module_fields.link_clear = ++clear_count;
        clear_pending = true;
    }
    set_dib_fault(false);
}

bool cpl_on_link_field(uint16_t index, bb3_field_value_t *value) {
    if (!cpl_is_follower()) {
        return true;
    }
    switch (index) {
    case MODULE_FIELD_LINK_U_SET:
    case MODULE_FIELD_LINK_I_SET:
        // stored, due at the sync pulse that follows
        bb3_sync_action_request(&link_sync);
        return true;
    case MODULE_FIELD_LINK_OUTPUT:
        // latched at the sync pulse, together with the leader
        ch_output_enable(value->b);
        return true;
    case MODULE_FIELD_LINK_OVP_STATE:
        ch_set_ovp_state(value->b);
        return true;
    case MODULE_FIELD_LINK_OVP_TYPE:
        ch_set_ovp_type((uint8_t)value->i32);
        return true;
    case MODULE_FIELD_LINK_OVP_LEVEL:
        ch_set_ovp_level(value->f);
        return true;
    case MODULE_FIELD_LINK_OVP_DELAY:
        ch_set_ovp_delay(value->f);
        return true;
    case MODULE_FIELD_LINK_OCP_STATE:
        ch_set_ocp_state(value->b);
        return true;
    case MODULE_FIELD_LINK_OCP_DELAY:
        ch_set_ocp_delay(value->f);
        return true;
    case MODULE_FIELD_LINK_OPP_STATE:
        ch_set_opp_state(value->b);
        return true;
    case MODULE_FIELD_LINK_OPP_LEVEL:
        ch_set_opp_level(value->f);
        return true;
    case MODULE_FIELD_LINK_OPP_DELAY:
        ch_set_opp_delay(value->f);
        return true;
    case MODULE_FIELD_LINK_CLEAR:
        ch_clear_protection();
        return true;
    default:
        return true;
    }
}

static uint32_t tripped_bits(void) {
    return (ch.ovp.tripped ? CH_STATUS_OVP_TRIPPED : 0) |
        (ch.ocp.tripped ? CH_STATUS_OCP_TRIPPED : 0) |
        (ch.opp.tripped ? CH_STATUS_OPP_TRIPPED : 0);
}

static void leader_tick(void) {
    bool series = cpl_type == BB3_COUPLING_TYPE_SERIES;
    float u_set = series ? ch.u_set / 2 : ch.u_set;
    float i_set = series ? ch.i_set : ch.i_set / 2;
    float ovp_level = series ? ch.ovp.level / 2 : ch.ovp.level;
    float opp_level = ch.opp.level / 2;

    if (!link_sent || u_set != sent_u_set || i_set != sent_i_set) {
        link_sent = true;
        sent_u_set = u_set;
        sent_i_set = i_set;
        module_fields.link_u_set = u_set;
        module_fields.link_i_set = i_set;
        bb3_request_sync();
    }
    if (ovp_level != sent_ovp_level || opp_level != sent_opp_level) {
        sent_ovp_level = ovp_level;
        sent_opp_level = opp_level;
        module_fields.link_ovp_level = ovp_level;
        module_fields.link_opp_level = opp_level;
    }
    module_fields.link_output = ch.output_enabled;
    module_fields.link_ovp_state = ch.ovp.state;
    module_fields.link_ovp_type = ch.ovp_type;
    module_fields.link_ovp_delay = ch.ovp.delay;
    module_fields.link_ocp_state = ch.ocp.state;
    module_fields.link_ocp_delay = ch.ocp.delay;
    module_fields.link_opp_state = ch.opp.state;
    module_fields.link_opp_delay = ch.opp.delay;

    if (bb3_sync_action_take(&dac_sync)) {
        ch_write_dacs();
    }

    // a trip of the follower is a trip of the coupled channel
    if (clear_pending) {
        clear_pending = module_fields.link_tripped != 0;
    } else {
        uint32_t follower_tripped = (uint32_t)module_fields.link_tripped & ~tripped_bits();
        if (follower_tripped) {
            ch_trip(follower_tripped);
        }
    }
}

static void follower_tick(void) {
    if (bb3_sync_action_take(&link_sync)) {
        ch_set_voltage(module_fields.link_u_set);
        ch_set_current(module_fields.link_i_set);
    }
    module_fields.link_u_mon = ch.u_mon.avg;
    module_fields.link_i_mon = ch.i_mon.avg;
    module_fields.link_tripped = (int32_t)tripped_bits();
}

void cpl_tick(void) {
    if (!cpl_is_leader() && !cpl_is_follower()) {
        return;
    }

    // the other module of the pair tripped
    if (hw_take_dib_fault_edge() && !dib_fault_pulled) {
        ch_all_outputs_off();
    }

    if (cpl_is_leader()) {
        leader_tick();
    } else {
        follower_tick();
    }
}
