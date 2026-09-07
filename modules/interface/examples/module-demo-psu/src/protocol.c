#include "module.h"
#include "module_assets.h"

#include <math.h>

////////////////////////////////////////////////////////////////////////////////
// The connection between the module and the runtime. A value that the GUI pages
// change comes to on_field_set(), and update_fields() copies the module state
// back to the fields. The runtime sends only what changed.

bb3_link_t module_link;

// The runtime already applied the ranges declared in the project. The value this
// function leaves in *value is stored, and BB3+ gets it if it differs from the
// value BB3+ sent.
static bool on_field_set(uint16_t index, bb3_field_value_t *value) {
    switch (index) {
    case MODULE_FIELD_U_SET:
        // The power limit depends on the module state, so the project can't
        // declare it. update_fields() sends the other value if it had to change.
        ch_set_voltage(value->f);
        return true;

    case MODULE_FIELD_I_SET:
        ch_set_current(value->f);
        return true;

    case MODULE_FIELD_OUTPUT_ENABLE:
        ch_output_enable(value->b);
        value->b = ch.output_enabled; // stays false if a protection is tripped
        return true;

    case MODULE_FIELD_OVP_STATE:
        ch.ovp_enabled = value->b;
        return true;

    case MODULE_FIELD_OVP_LEVEL:
        ch.ovp_level = value->f;
        return true;

    case MODULE_FIELD_OCP_STATE:
        ch.ocp_enabled = value->b;
        return true;

    case MODULE_FIELD_CLEAR_PROTECTION:
        // a field used as a command: the GUI sets it, and it goes back to false
        if (value->b) {
            ch_clear_protection();
        }
        value->b = false;
        return true;

    case MODULE_FIELD_TRIGGER_MODE:
        if (trigger_is_locked()) {
            return false; // refused: the field keeps its old value
        }
        trg.mode = (uint8_t)value->i32;
        return true;

    case MODULE_FIELD_LIST_STOP:
        if (trigger_is_locked()) {
            return false;
        }
        trg.list_stop = (uint8_t)value->i32;
        return true;

    default:
        // load_r and yt_rate: the runtime stores them, and that is all they need
        return true;
    }
}

// For the pages
static int32_t get_state(void) {
    if (ch.ovp_tripped) {
        return 3;
    }
    if (ch.ocp_tripped) {
        return 4;
    }
    if (!ch.output_enabled || ch.inhibited) {
        return 0;
    }
    return hw_is_cc() ? 2 : 1;
}

static void update_fields(void) {
    module_fields.u_set = ch.u_set;
    module_fields.i_set = ch.i_set;
    module_fields.output_enable = ch.output_enabled;
    module_fields.ovp_state = ch.ovp_enabled;
    module_fields.ovp_level = ch.ovp_level;
    module_fields.ocp_state = ch.ocp_enabled;
    module_fields.trigger_mode = trg.mode;
    module_fields.list_stop = trg.list_stop;
    module_fields.state = get_state();
    // one decimal is enough for the pages, and the field changes less often
    module_fields.temperature = roundf(hw_read_temperature() * 10.0f) / 10.0f;
    // u_mon, i_mon, p_mon and din are set in streams.c
}

// The sync field comes before the pulse. A command with "Apply on sync" waits for
// the pulse that follows this field.
static void on_sync_field(uint32_t seq) {
    (void)seq;
    ch_on_sync_field();
    trigger_on_sync_field();
}

static const bb3_link_callbacks_t callbacks = {
    .tick_ms = hw_tick_ms,
    .on_field_set = on_field_set,
    .update_fields = update_fields,
    .on_inhibit = ch_set_inhibited,
    .on_all_outputs_off = ch_all_outputs_off,
    .on_sync_field = on_sync_field,
};

////////////////////////////////////////////////////////////////////////////////
// What main() does on a real board

void module_init(void) {
    module_scpi_init();
    bb3_link_init(&callbacks, assets, sizeof(assets));
    streams_init();
    ch_init();
}

void module_tick(void) {
    streams_tick();
    ch_tick();
    trigger_tick();
    module_scpi_poll();
}

// The runtime, compiled with this file
#include <bb3-module.c>
