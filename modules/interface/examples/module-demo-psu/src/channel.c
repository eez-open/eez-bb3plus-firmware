#include "module.h"

////////////////////////////////////////////////////////////////////////////////
// The power channel: the set values, the output and the protections.
//
// The module handles everything time critical on its own, here the OVP and the
// OCP. It only tells BB3+ what happened, through the status bits and the events.

// How long the channel can stay in constant current before the OCP trips
#define OCP_DELAY_MS 100

channel_t ch;

// The states of a change that waits for the sync pulse
enum {
    SYNC_NONE,
    SYNC_PENDING, // the command was received, the SYNC field comes next
    SYNC_ARMED,   // the SYNC field was received, the sync pulse comes next
    SYNC_APPLY    // the pulse came, ch_tick() applies the change
};

static volatile uint8_t output_sync;
static bool output_sync_value;

static uint32_t cc_start_ms;
static bool cc_active;

////////////////////////////////////////////////////////////////////////////////

// The hardware output is off while BB3+ inhibits the outputs, but the output
// stays enabled, so it comes back on after that.
static void apply_output(void) {
    hw_set_output(ch.output_enabled && !ch.inhibited);

    // BB3+ learns that the output is off only from this bit
    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_OE_OFF, !ch.output_enabled);
}

bool ch_output_enable(bool enable) {
    if (enable && ch_is_tripped()) {
        return false;
    }

    if (enable != ch.output_enabled) {
        ch.output_enabled = enable;
        apply_output();

        if (!enable) {
            trigger_on_output_disabled();
        }
    }

    return true;
}

void ch_output_enable_on_sync(bool enable) {
    output_sync_value = enable;
    output_sync = SYNC_PENDING;
}

// OUTPut? right after OUTPut has to see the new state
bool ch_is_output_enabled(void) {
    return output_sync == SYNC_NONE ? ch.output_enabled : output_sync_value;
}

// BB3+ sends the SYNC field after the command, all the modules acknowledge it,
// and then it makes the pulse. So only the pulse after this field counts. An
// earlier pulse could belong to another command.
void ch_on_sync_field(void) {
    if (output_sync == SYNC_PENDING) {
        output_sync = SYNC_ARMED;
    }
}

// This runs like an interrupt, so it only records the pulse. A module that
// switches the output in hardware would do it here.
void ch_on_sync_pulse(void) {
    if (output_sync == SYNC_ARMED) {
        output_sync = SYNC_APPLY;
    }
}

void ch_set_inhibited(bool inhibited) {
    ch.inhibited = inhibited;
    apply_output();
}

void ch_all_outputs_off(void) {
    output_sync = SYNC_NONE;
    ch_output_enable(false);
}

////////////////////////////////////////////////////////////////////////////////
// The power limit depends on both of the set values, so the fields can't declare
// it in the project.

float ch_get_max_voltage(void) {
    if (ch.i_set * U_MAX <= P_MAX) {
        return U_MAX;
    }
    return P_MAX / ch.i_set;
}

float ch_get_max_current(void) {
    if (ch.u_set * I_MAX <= P_MAX) {
        return I_MAX;
    }
    return P_MAX / ch.u_set;
}

// A profile sends the two values one after the other. So each one has to go
// through as it is, whatever the other value is at that moment, and the pair
// ends up as it was saved.
void ch_set_voltage(float voltage) {
    ch.u_set = voltage;
    if (ch.i_set > ch_get_max_current()) {
        ch.i_set = ch_get_max_current();
    }
}

void ch_set_current(float current) {
    ch.i_set = current;
    if (ch.u_set > ch_get_max_voltage()) {
        ch.u_set = ch_get_max_voltage();
    }
}

////////////////////////////////////////////////////////////////////////////////
// Protections

bool ch_is_tripped(void) {
    return ch.ovp_tripped || ch.ocp_tripped;
}

void ch_clear_protection(void) {
    ch.ovp_tripped = false;
    ch.ocp_tripped = false;
    bb3_status_set_ques(CHANNEL_POWER, BB3_QUES_OVP | BB3_QUES_OCP, false);
}

static void trip(bool *tripped, uint16_t ques_bit, const char *text) {
    *tripped = true;
    ch_output_enable(false);

    bb3_status_set_ques(CHANNEL_POWER, ques_bit, true);

    // BB3+ puts this in the event log and shows it, with the channel name added
    bb3_status_push_event(BB3_EVENT_TYPE_ERROR, CHANNEL_POWER, text);
}

static void check_protections(bool cc) {
    if (ch.ovp_enabled && module_fields.u_mon > ch.ovp_level && !ch.ovp_tripped) {
        trip(&ch.ovp_tripped, BB3_QUES_OVP, "OVP tripped");
    }

    uint32_t now = hw_tick_ms();
    if (!cc || !ch.ocp_enabled) {
        cc_active = false;
    } else if (!cc_active) {
        cc_active = true;
        cc_start_ms = now;
    } else if (now - cc_start_ms >= OCP_DELAY_MS && !ch.ocp_tripped) {
        trip(&ch.ocp_tripped, BB3_QUES_OCP, "OCP tripped");
    }
}

////////////////////////////////////////////////////////////////////////////////

void ch_tick(void) {
    if (output_sync == SYNC_APPLY) {
        output_sync = SYNC_NONE;
        ch_output_enable(output_sync_value);
    }

    bool output_on = ch.output_enabled && !ch.inhibited;
    bool cc = output_on && hw_is_cc();
    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_CC, cc);
    bb3_status_set_oper(CHANNEL_POWER, BB3_OPER_CV, output_on && !cc);

    check_protections(cc);
}

// *RST and the start of the module
void ch_reset(void) {
    output_sync = SYNC_NONE;
    ch_output_enable(false);
    ch_clear_protection();

    ch.u_set = U_DEF;
    ch.i_set = I_DEF;
    ch.ovp_enabled = false;
    ch.ovp_level = OVP_LEVEL_MAX;
    ch.ocp_enabled = false;

    trigger_reset();
}

void ch_init(void) {
    // the output starts disabled, the status has to say so
    apply_output();
    ch_reset();
}
