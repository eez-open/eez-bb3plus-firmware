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
// The power channel: the set values, the output and the protections.
//
// The module handles everything time critical on its own, here the OVP and the
// OCP. It only tells BB3+ what happened, through the status bits and the events.

// How long the channel can stay in constant current before the OCP trips
#define OCP_DELAY_MS 100

channel_t channel_state;

// OUTPut[:STATe] waits for the sync pulse, channel_tick() applies the change
static bb3_sync_action_t output_sync;
static bool output_sync_value;

// parallel coupling, see below
static bb3_coupling_role_t coupling_role;

static uint32_t cc_start_ms;
static bool cc_active;

////////////////////////////////////////////////////////////////////////////////

// The hardware output is off while BB3+ inhibits the outputs, but the output
// stays enabled, so it comes back on after that.
static void apply_output(void) {
    hw_set_output(channel_state.output_enabled && !channel_state.inhibited);

    // BB3+ learns that the output is off only from this bit
    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_OE_OFF, !channel_state.output_enabled);
}

bb3_scpi_error_t channel_output_enable(bool enable) {
    if (enable && channel_is_tripped()) {
        return BB3_SCPI_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION;
    }

    if (enable != channel_state.output_enabled) {
        channel_state.output_enabled = enable;
        apply_output();

        if (!enable) {
            trigger_on_output_disabled();
        }
    }

    return 0;
}

// The runtime takes care of the sync: the change is due at the pulse that
// follows the next SYNC record. A module that switches the output in hardware
// at the pulse would do it in its sync interrupt instead.
void channel_output_enable_on_sync(bool enable) {
    output_sync_value = enable;
    bb3_sync_action_request(&output_sync);
    // the follower switches at the same pulse: the command has "Apply on sync",
    // and the sync goes to both modules of the pair
    if (coupling_role == BB3_COUPLING_ROLE_LEADER) {
        module_fields.coupling.output = enable;
    }
}

// OUTPut? right after OUTPut has to see the new state
bool channel_is_output_enabled(void) {
    return bb3_sync_action_is_requested(&output_sync) ? output_sync_value : channel_state.output_enabled;
}

void channel_set_inhibited(bool inhibited) {
    channel_state.inhibited = inhibited;
    apply_output();
}

void channel_all_outputs_off(void) {
    bb3_sync_action_cancel(&output_sync);
    channel_output_enable(false);
}

////////////////////////////////////////////////////////////////////////////////
// Parallel coupling, the example of the coupling fields (coupling.u_set,
// coupling.i_set, coupling.output: leader to follower, coupling.i_mon:
// follower to leader). BB3+ copies a coupling field the module changes to the
// other module of the pair and sends a sync requested by one of them to both.
// So the leader writes the follower's share and requests a sync, and the
// follower applies it at the pulse. The leader applies its own share at once
// here, the DCP405+ does it at the same pulse.

// leader: the share sent to the follower last
static bool coupling_sent;
static float coupling_sent_u_set;
static float coupling_sent_i_set;

// follower: the share received, due at the pulse
static bb3_sync_action_t coupling_sync;

void channel_set_coupling_role(bb3_coupling_role_t role, bb3_coupling_type_t type) {
    // the demo supports only parallel (its metadata)
    (void)type;
    // the mainboard relays switch only while the output is off
    channel_all_outputs_off();
    bb3_sync_action_cancel(&coupling_sync);
    coupling_role = role;
    coupling_sent = false;
    module_fields.coupling.output = false;
}

bool channel_is_follower(void) {
    return coupling_role == BB3_COUPLING_ROLE_FOLLOWER;
}

float channel_get_i_set_share(void) {
    return coupling_role == BB3_COUPLING_ROLE_LEADER ? channel_state.i_set / 2 : channel_state.i_set;
}

float channel_get_i_mon(float own) {
    if (coupling_role == BB3_COUPLING_ROLE_FOLLOWER) {
        module_fields.coupling.i_mon = own;
    }
    return coupling_role == BB3_COUPLING_ROLE_LEADER ? own + module_fields.coupling.i_mon : own;
}

void channel_on_coupling_field(void) {
    if (coupling_role == BB3_COUPLING_ROLE_FOLLOWER) {
        bb3_sync_action_request(&coupling_sync);
    }
}

static void coupling_tick(void) {
    if (coupling_role == BB3_COUPLING_ROLE_LEADER) {
        float i_share = channel_state.i_set / 2;
        if (!coupling_sent || coupling_sent_u_set != channel_state.u_set || coupling_sent_i_set != i_share) {
            coupling_sent = true;
            coupling_sent_u_set = channel_state.u_set;
            coupling_sent_i_set = i_share;
            module_fields.coupling.u_set = channel_state.u_set;
            module_fields.coupling.i_set = i_share;
            bb3_sync_request();
        }
        // the output changed from the page or by a trip (OUTPut sets
        // coupling.output when it is requested, see channel_output_enable_on_sync)
        bool output = channel_is_output_enabled();
        if (module_fields.coupling.output != output) {
            module_fields.coupling.output = output;
            bb3_sync_request();
        }
    } else if (coupling_role == BB3_COUPLING_ROLE_FOLLOWER && bb3_sync_action_take(&coupling_sync)) {
        channel_state.u_set = module_fields.coupling.u_set;
        channel_state.i_set = module_fields.coupling.i_set;
        channel_output_enable(module_fields.coupling.output);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The power limit depends on both of the set values, so the fields can't declare
// it in the project.

float channel_get_max_voltage(void) {
    if (channel_state.i_set * U_MAX <= P_MAX) {
        return U_MAX;
    }
    return P_MAX / channel_state.i_set;
}

float channel_get_max_current(void) {
    if (channel_state.u_set * I_MAX <= P_MAX) {
        return I_MAX;
    }
    return P_MAX / channel_state.u_set;
}

// A profile sends the two values one after the other. So each one has to go
// through as it is, whatever the other value is at that moment, and the pair
// ends up as it was saved.
void channel_set_voltage(float voltage) {
    channel_state.u_set = voltage;
    if (channel_state.i_set > channel_get_max_current()) {
        channel_state.i_set = channel_get_max_current();
    }
    if (channel_state.ovp_level < channel_state.u_set) {
        channel_state.ovp_level = channel_state.u_set;
    }
}

void channel_set_current(float current) {
    channel_state.i_set = current;
    if (channel_state.u_set > channel_get_max_voltage()) {
        channel_state.u_set = channel_get_max_voltage();
    }
}

////////////////////////////////////////////////////////////////////////////////
// Protections

void channel_set_ovp_level(float level) {
    channel_state.ovp_level = level < channel_state.u_set ? channel_state.u_set : level > U_MAX ? U_MAX : level;
}

bool channel_is_tripped(void) {
    return channel_state.ovp_tripped || channel_state.ocp_tripped;
}

void channel_clear_protection(void) {
    channel_state.ovp_tripped = false;
    channel_state.ocp_tripped = false;
    bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_OVP | BB3_QUES_OCP, false);
}

static void trip(bool *tripped, uint16_t ques_bit, const char *text) {
    *tripped = true;
    channel_output_enable(false);

    bb3_status_set_ques(CHANNEL_POWER, ques_bit, true);

    // BB3+ puts this in the event log and shows it, with the channel name added,
    // until the user confirms it
    bb3_status_push_event(BB3_EVENT_TYPE_FAULT, CHANNEL_POWER, text);
}

static void check_protections(bool cc) {
    if (channel_state.ovp_enabled && module_fields.u.mon > channel_state.ovp_level && !channel_state.ovp_tripped) {
        trip(&channel_state.ovp_tripped, BB3_QUES_OVP, "OVP tripped");
    }

    uint32_t now = hw_tick_ms();
    if (!cc || !channel_state.ocp_enabled) {
        cc_active = false;
    } else if (!cc_active) {
        cc_active = true;
        cc_start_ms = now;
    } else if (now - cc_start_ms >= OCP_DELAY_MS && !channel_state.ocp_tripped) {
        trip(&channel_state.ocp_tripped, BB3_QUES_OCP, "OCP tripped");
    }
}

////////////////////////////////////////////////////////////////////////////////

void channel_tick(void) {
    if (bb3_sync_action_take(&output_sync)) {
        channel_output_enable(output_sync_value);
    }

    coupling_tick();

    bool output_on = channel_state.output_enabled && !channel_state.inhibited;
    bool cc = output_on && hw_is_cc();
    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_CC, cc);
    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_CV, output_on && !cc);

    check_protections(cc);
}

// *RST and the start of the module
void channel_reset(void) {
    bb3_sync_action_cancel(&output_sync);
    channel_output_enable(false);
    channel_clear_protection();

    channel_state.u_set = U_DEF;
    channel_state.i_set = I_DEF;
    channel_state.ovp_enabled = false;
    channel_state.ovp_level = U_MAX;
    channel_state.ocp_enabled = false;

    trigger_reset();
}

void channel_init(void) {
    // the output starts disabled, the status has to say so
    apply_output();
    channel_reset();
}
