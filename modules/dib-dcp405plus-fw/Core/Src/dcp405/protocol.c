#include "dcp405.h"

#include <math.h>
#include <string.h>

#include "assets.h"
#include "channel.h"
#include "dib_scpi.h"

#define FIELD_HEADER_SIZE (sizeof(uint16_t) + sizeof(uint32_t))

// DCP405 has only one power channel
#define CHANNEL_INDEX 0

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// Channel settings, custom fields (BB3P_CUSTOM_FIELD_TAG_CH_..., see assets.h).
// BB3+ sets them (e.g. from its GUI), the module applies them as the SCPI
// commands do (within the limits) and sends them back: the changed ones and,
// round robin, a few others in every frame.

static float clamp(float value, float min, float max) {
    if (isnan(value) || value < min) {
        return min;
    }
    if (value > max) {
        return max;
    }
    return value;
}

static void on_custom_field(uint16_t tag, int32_t i, float f) {
    switch (tag) {
    case BB3P_CUSTOM_FIELD_TAG_CH_U_SET:
        if (!ch.rprog_enabled) {
            ch_set_voltage(clamp(f, ch_params.U_MIN, ch.u_limit));
        }
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_SET:
        ch_set_current(clamp(f, ch_params.I_MIN, ch.i_limit));
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_U_STEP:
        ch_set_voltage_step(clamp(f, ch_params.U_MIN_STEP, ch_params.U_MAX_STEP));
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_STEP:
        ch_set_current_step(clamp(f, ch_params.I_MIN_STEP, ch_params.I_MAX_STEP));
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_U_LIMIT:
        ch_set_voltage_limit(clamp(f, ch_params.U_MIN, ch_params.U_MAX));
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_LIMIT:
        ch_set_current_limit(clamp(f, ch_params.I_MIN, ch_get_max_current_limit()));
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_P_LIMIT:
        if (!ch.rprog_enabled) {
            ch_set_power_limit(clamp(f, 0, ch_params.PTOT));
        }
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OVP_STATE:
        ch_set_ovp_state(i != 0);
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OVP_TYPE:
        ch_set_ovp_type(i ? CH_OVP_TYPE_HW : CH_OVP_TYPE_SW);
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OVP_LEVEL:
        ch_set_ovp_level(clamp(f, ch.u_set, ch_params.U_MAX));
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OVP_DELAY:
        ch_set_ovp_delay(clamp(f, ch_params.OVP_MIN_DELAY, ch_params.OVP_MAX_DELAY));
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OCP_STATE:
        ch_set_ocp_state(i != 0);
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OCP_DELAY:
        ch_set_ocp_delay(clamp(f, ch_params.OCP_MIN_DELAY, ch_params.OCP_MAX_DELAY));
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OPP_STATE:
        ch_set_opp_state(i != 0);
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OPP_LEVEL:
        ch_set_opp_level(clamp(f, ch_params.OPP_MIN_LEVEL, ch_params.PTOT));
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OPP_DELAY:
        ch_set_opp_delay(clamp(f, ch_params.OPP_MIN_DELAY, ch_params.OPP_MAX_DELAY));
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OUTPUT_ENABLE:
        // not changed on error (e.g. tripped protection), BB3+ gets the
        // value back
        ch_output_enable(i != 0);
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_RSENSE:
        ch_set_remote_sense(i != 0);
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_RPROG:
        ch_set_remote_programming(i != 0);
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_CURRENT_RANGE_SELECTION:
        if (i >= CH_CURRENT_RANGE_SELECTION_USE_BOTH && i <= CH_CURRENT_RANGE_SELECTION_ALWAYS_LOW) {
            ch_set_current_range_selection_mode((uint8_t)i);
        }
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_AUTO_RANGE:
        ch_set_auto_select_current_range(i != 0);
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_CAL_ENABLED:
        if ((i != 0) != ch.cal_enabled) {
            cal_set_state(i != 0);
        }
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_CLEAR_PROTECTION:
        if (i) {
            ch_clear_protection();
        }
        break;
    // transient settings, the trigger modes can be changed only while the
    // trigger is idle (BB3 error 308 in the SCPI commands)
    case BB3P_CUSTOM_FIELD_TAG_CH_U_TRIGGER_MODE:
    case BB3P_CUSTOM_FIELD_TAG_CH_I_TRIGGER_MODE:
        if (i >= CH_TRIGGER_MODE_FIXED && i <= CH_TRIGGER_MODE_FUNCGEN) {
            tr_set_trigger_mode(tag == BB3P_CUSTOM_FIELD_TAG_CH_U_TRIGGER_MODE ? CH_RESOURCE_U : CH_RESOURCE_I, (uint8_t)i);
        }
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_U_TRIGGER_LEVEL:
        ch.trigger_level[CH_RESOURCE_U] = clamp(f, ch_params.U_MIN, ch_params.U_MAX);
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_TRIGGER_LEVEL:
        ch.trigger_level[CH_RESOURCE_I] = clamp(f, ch_params.I_MIN, ch_params.I_MAX);
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_U_RAMP_DURATION:
        ch.ramp_duration[CH_RESOURCE_U] = clamp(f, 0, CH_RAMP_DURATION_MAX_VALUE);
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_RAMP_DURATION:
        ch.ramp_duration[CH_RESOURCE_I] = clamp(f, 0, CH_RAMP_DURATION_MAX_VALUE);
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OUTPUT_DELAY:
        ch.output_delay = clamp(f, 0, CH_OUTPUT_DELAY_DURATION_MAX_VALUE);
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_TRIGGER_OUTPUT_STATE:
        ch.trigger_output_state = i != 0;
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_TRIGGER_ON_LIST_STOP:
        if (i >= CH_LIST_STOP_OUTPUT_OFF && i <= CH_LIST_STOP_STANDBY) {
            ch.trigger_on_list_stop = (uint8_t)i;
        }
        break;
    // display view settings, only stored
    case BB3P_CUSTOM_FIELD_TAG_CH_DV1_TYPE:
    case BB3P_CUSTOM_FIELD_TAG_CH_DV2_TYPE:
        if (i >= CH_DISPLAY_VALUE_VOLTAGE && i <= CH_DISPLAY_VALUE_POWER) {
            ch.display_values[tag == BB3P_CUSTOM_FIELD_TAG_CH_DV1_TYPE ? 0 : 1].type = (uint8_t)i;
        }
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_DV1_SCALE:
    case BB3P_CUSTOM_FIELD_TAG_CH_DV2_SCALE:
        if (i >= CH_DISPLAY_VALUE_SCALE_LIMIT && i <= CH_DISPLAY_VALUE_SCALE_CUSTOM) {
            ch.display_values[tag == BB3P_CUSTOM_FIELD_TAG_CH_DV1_SCALE ? 0 : 1].scale = (uint8_t)i;
        }
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_DV1_RANGE:
    case BB3P_CUSTOM_FIELD_TAG_CH_DV2_RANGE:
        if (!isnan(f) && f > 0) {
            ch.display_values[tag == BB3P_CUSTOM_FIELD_TAG_CH_DV1_RANGE ? 0 : 1].range = f;
        }
        break;
    case BB3P_CUSTOM_FIELD_TAG_CH_YT_VIEW_RATE:
        ch.yt_view_rate = clamp(f, 0.001f, 300.0f);
        break;
    default:
        // function generator parameters, set directly (they come from the
        // module, e.g. from a profile), the waveform values are checked by
        // INITiate
        if (tag >= BB3P_CUSTOM_FIELD_TAG_CH_U_FUNC_WAVEFORM && tag <= BB3P_CUSTOM_FIELD_TAG_CH_I_FUNC_DUTY) {
            uint8_t resource = tag >= BB3P_CUSTOM_FIELD_TAG_CH_I_FUNC_WAVEFORM ? CH_RESOURCE_I : CH_RESOURCE_U;
            ch_funcgen_t *params = &ch.funcgen[resource];
            switch (tag - (resource == CH_RESOURCE_I ? BB3P_CUSTOM_FIELD_TAG_CH_I_FUNC_WAVEFORM : BB3P_CUSTOM_FIELD_TAG_CH_U_FUNC_WAVEFORM)) {
            case 0:
                if (i >= CH_WAVEFORM_DC && i <= CH_WAVEFORM_SAWTOOTH) {
                    params->waveform = (uint8_t)i;
                }
                break;
            case 1: params->frequency = clamp(f, 0.01f, 200.0f); break;
            case 2: params->phase_shift = clamp(f, 0, 360.0f); break;
            case 3: params->amplitude = isnan(f) ? 0 : f; break;
            case 4: params->offset = isnan(f) ? 0 : f; break;
            case 5: params->duty = clamp(f, 0, 100.0f); break;
            }
            tr_funcgen_changed(resource);
        }
        break;
    }
}

#define FIRST_FIELD_TAG BB3P_CUSTOM_FIELD_TAG_CH_U_SET
#define LAST_FIELD_TAG BB3P_CUSTOM_FIELD_TAG_CH_I_FUNC_FREQ_MAX
#define NUM_FIELDS (LAST_FIELD_TAG - FIRST_FIELD_TAG + 1)

_Static_assert(NUM_FIELDS <= sizeof(((dcp405_link_t *)0)->field_versions), "dcp405_link_t field_versions is too small");

// output fields (sent by the module only) with the measured values, updated
// at most every MON_FIELDS_PERIOD_MS
#define MON_FIELDS_PERIOD_MS 20

static uint32_t power_state_flags(void) {
    return
        (ch.output_enabled ? BB3P_POWER_STATE_OUTPUT_ENABLED : 0) |
        (ch.cv_mode ? BB3P_POWER_STATE_CV : 0) |
        (ch.cc_mode ? BB3P_POWER_STATE_CC : 0) |
        (ch.ovp.tripped ? BB3P_POWER_STATE_OVP_TRIPPED : 0) |
        (ch.ocp.tripped ? BB3P_POWER_STATE_OCP_TRIPPED : 0) |
        (ch.opp.tripped ? BB3P_POWER_STATE_OPP_TRIPPED : 0) |
        (ch.current_range == CH_CURRENT_RANGE_LOW ? BB3P_POWER_STATE_CURRENT_RANGE_LOW : 0) |
        (ch.rpol ? BB3P_POWER_STATE_RPOL : 0) |
        (ch.power_ok ? BB3P_POWER_STATE_POWER_OK : 0) |
        (ch.test_ok ? BB3P_POWER_STATE_TEST_OK : 0) |
        (cal_is_calibrating() ? BB3P_POWER_STATE_CALIBRATING : 0) |
        (ch_is_voltage_calibration_exists() ? BB3P_POWER_STATE_U_CAL_EXISTS : 0) |
        (ch_is_current_calibration_exists(CH_CURRENT_RANGE_HIGH) ? BB3P_POWER_STATE_I_CAL_EXISTS : 0) |
        (ch_is_current_calibration_exists(CH_CURRENT_RANGE_LOW) ? BB3P_POWER_STATE_I_LOW_CAL_EXISTS : 0) |
        (ch.inhibited ? BB3P_POWER_STATE_INHIBITED : 0) |
        (!isnan(ch.temperature) ? BB3P_POWER_STATE_TEMPERATURE_VALID : 0);
}

// Set value reported to BB3+: the value on the DAC while the function
// generator runs
static float reported_set_value(uint8_t resource) {
    float value;
    if (tr_get_funcgen_value(resource, &value)) {
        return value;
    }
    return resource == CH_RESOURCE_U ? ch.u_set : ch.i_set;
}

// Value (float or int32) of the field
static uint32_t get_custom_field(uint16_t tag) {
    float f = 0;
    int32_t i = 0;
    bool is_float = true;

    switch (tag) {
    case BB3P_CUSTOM_FIELD_TAG_CH_U_SET: f = reported_set_value(CH_RESOURCE_U); break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_SET: f = reported_set_value(CH_RESOURCE_I); break;
    case BB3P_CUSTOM_FIELD_TAG_CH_U_STEP: f = ch.u_step; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_STEP: f = ch.i_step; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_U_LIMIT: f = ch.u_limit; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_LIMIT: f = ch.i_limit; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_P_LIMIT: f = ch.p_limit; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OVP_LEVEL: f = ch.ovp.level; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OVP_DELAY: f = ch.ovp.delay; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OCP_DELAY: f = ch.ocp.delay; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OPP_LEVEL: f = ch.opp.level; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OPP_DELAY: f = ch.opp.delay; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_U_TRIGGER_LEVEL: f = ch.trigger_level[CH_RESOURCE_U]; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_TRIGGER_LEVEL: f = ch.trigger_level[CH_RESOURCE_I]; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_U_RAMP_DURATION: f = ch.ramp_duration[CH_RESOURCE_U]; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_RAMP_DURATION: f = ch.ramp_duration[CH_RESOURCE_I]; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_OUTPUT_DELAY: f = ch.output_delay; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_U_FUNC_FREQUENCY: f = ch.funcgen[CH_RESOURCE_U].frequency; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_U_FUNC_PHASE_SHIFT: f = ch.funcgen[CH_RESOURCE_U].phase_shift; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_U_FUNC_AMPLITUDE: f = ch.funcgen[CH_RESOURCE_U].amplitude; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_U_FUNC_OFFSET: f = ch.funcgen[CH_RESOURCE_U].offset; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_U_FUNC_DUTY: f = ch.funcgen[CH_RESOURCE_U].duty; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_FUNC_FREQUENCY: f = ch.funcgen[CH_RESOURCE_I].frequency; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_FUNC_PHASE_SHIFT: f = ch.funcgen[CH_RESOURCE_I].phase_shift; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_FUNC_AMPLITUDE: f = ch.funcgen[CH_RESOURCE_I].amplitude; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_FUNC_OFFSET: f = ch.funcgen[CH_RESOURCE_I].offset; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_FUNC_DUTY: f = ch.funcgen[CH_RESOURCE_I].duty; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_DV1_RANGE: f = ch.display_values[0].range; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_DV2_RANGE: f = ch.display_values[1].range; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_YT_VIEW_RATE: f = ch.yt_view_rate; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_U_MON: f = ch.u_mon.avg; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_MON: f = ch.i_mon.avg; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_P_MON: f = ch.u_mon.avg * ch.i_mon.avg; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_TEMPERATURE: f = ch.temperature; break;
    case BB3P_CUSTOM_FIELD_TAG_CH_I_MAX_LIMIT: f = ch_get_max_current_limit(); break;
    // function generator frequency limit (BB3+ function generator page)
    case BB3P_CUSTOM_FIELD_TAG_CH_U_FUNC_FREQ_MAX:
    case BB3P_CUSTOM_FIELD_TAG_CH_I_FUNC_FREQ_MAX: f = tr_get_frequency_max(); break;
    default:
        is_float = false;
        switch (tag) {
        case BB3P_CUSTOM_FIELD_TAG_CH_OVP_STATE: i = ch.ovp.state; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_OVP_TYPE: i = ch.ovp_type; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_OCP_STATE: i = ch.ocp.state; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_OPP_STATE: i = ch.opp.state; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_OUTPUT_ENABLE: i = ch.output_enabled; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_RSENSE: i = ch.rsense_enabled; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_RPROG: i = ch.rprog_enabled; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_CURRENT_RANGE_SELECTION: i = ch.current_range_selection_mode; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_AUTO_RANGE: i = ch.auto_select_current_range; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_CAL_ENABLED: i = ch.cal_enabled; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_U_TRIGGER_MODE: i = ch.trigger_mode[CH_RESOURCE_U]; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_I_TRIGGER_MODE: i = ch.trigger_mode[CH_RESOURCE_I]; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_TRIGGER_OUTPUT_STATE: i = ch.trigger_output_state; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_TRIGGER_ON_LIST_STOP: i = ch.trigger_on_list_stop; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_U_FUNC_WAVEFORM: i = ch.funcgen[CH_RESOURCE_U].waveform; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_I_FUNC_WAVEFORM: i = ch.funcgen[CH_RESOURCE_I].waveform; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_DV1_TYPE: i = ch.display_values[0].type; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_DV1_SCALE: i = ch.display_values[0].scale; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_DV2_TYPE: i = ch.display_values[1].type; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_DV2_SCALE: i = ch.display_values[1].scale; break;
        case BB3P_CUSTOM_FIELD_TAG_CH_STATUS: i = (int32_t)power_state_flags(); break;
        case BB3P_CUSTOM_FIELD_TAG_CH_CHANNEL_NUMBER: i = ch.abs_index + 1; break;
        // CH_CLEAR_PROTECTION: always 0
        }
        break;
    }

    uint32_t value;
    if (is_float) {
        memcpy(&value, &f, sizeof(value));
    } else {
        memcpy(&value, &i, sizeof(value));
    }
    return value;
}

// Last values of the fields and their versions (incremented when the value
// changes), each link sends the fields whose version it didn't send yet.
static uint32_t field_values[NUM_FIELDS];
static uint8_t field_versions[NUM_FIELDS];

static void update_custom_fields(void) {
    static uint32_t mon_fields_ms;
    bool update_mon_fields = hw_tick_ms() - mon_fields_ms >= MON_FIELDS_PERIOD_MS;
    if (update_mon_fields) {
        mon_fields_ms = hw_tick_ms();
    }

    for (uint16_t i = 0; i < NUM_FIELDS; i++) {
        uint16_t tag = FIRST_FIELD_TAG + i;
        if (!update_mon_fields && field_versions[i] != 0 &&
            (tag == BB3P_CUSTOM_FIELD_TAG_CH_U_MON || tag == BB3P_CUSTOM_FIELD_TAG_CH_I_MON ||
             tag == BB3P_CUSTOM_FIELD_TAG_CH_P_MON || tag == BB3P_CUSTOM_FIELD_TAG_CH_TEMPERATURE)) {
            continue;
        }
        uint32_t value = get_custom_field(tag);
        if (value != field_values[i] || field_versions[i] == 0) {
            field_values[i] = value;
            if (++field_versions[i] == 0) {
                field_versions[i] = 1;
            }
        }
    }
}

// fields sent round robin in each frame, besides the changed ones
#define ROUND_ROBIN_FIELDS 2

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// Frame content, common to all links with the master (SPI1 in spi.c and USB
// CDC in usb.c). A frame contains fields (u16 tag, u32 length, data), see
// dcp405.h.

void on_frame_received(dcp405_link_t *link, const uint8_t *frame, uint32_t frame_size) {
    uint32_t pos = 0;
    while (pos + FIELD_HEADER_SIZE <= frame_size) {
        uint16_t tag;
        uint32_t length;
        memcpy(&tag, frame + pos, sizeof(tag));
        memcpy(&length, frame + pos + sizeof(tag), sizeof(length));

        if (tag == BB3P_FIELD_TAG_NONE) {
            break;
        }

        pos += FIELD_HEADER_SIZE;

        if (length > frame_size - pos) {
            break;
        }

        const uint8_t *value = frame + pos;

        if (dib_scpi_on_field(tag, value, length)) {
            // SCPI request chunk, executed in dib_scpi_poll()
        } else if (tag == BB3P_FIELD_TAG_ASSETS) {
            // Assets request, the assets are sent over the same link starting
            // in the next frame. (Re)start from the beginning even if already
            // sending.
            link->assets_sending = true;
            link->assets_pos = 0;
        } else if (tag == BB3P_FIELD_TAG_DIB_SYNC) {
            // Fields are handled in order and completely (e.g. IOEXP outputs
            // are written before ioexp_update() returns), so all the fields
            // received before DIB_SYNC are already processed and DIB_SYNC_ACK
            // is sent in the next frame. The master sends DIB SYNC pulse after
            // DIB_SYNC_ACK.
            if (length == sizeof(uint32_t)) {
                memcpy(&link->dib_sync_seq, value, sizeof(uint32_t));
                link->dib_sync_ack_pending = true;
            }
        } else if (tag == BB3P_FIELD_TAG_DATETIME) {
            if (length == sizeof(uint32_t)) {
                uint32_t now;
                memcpy(&now, value, sizeof(now));
                datetime_set(now);
            }
        } else if (tag == BB3P_FIELD_TAG_RESET) {
            ch_reset();
        } else if (tag == BB3P_FIELD_TAG_INHIBIT) {
            if (length == sizeof(uint8_t)) {
                ch_set_inhibited(value[0] != 0);
            }
        } else if (tag == BB3P_FIELD_TAG_ALL_OUTPUTS_OFF) {
            ch_all_outputs_off();
        } else if (tag == BB3P_FIELD_TAG_TRIGGER_STATE) {
            if (length == sizeof(uint8_t)) {
                tr_set_trigger_state(value[0]);
            }
        } else if (tag == BB3P_FIELD_TAG_TRIGGER_EXECUTION) {
            if (length == sizeof(uint32_t)) {
                uint32_t execution;
                memcpy(&execution, value, sizeof(execution));
                tr_set_trigger_execution(execution);
            }
        } else if (tag == BB3P_FIELD_TAG_POWER_LIST_POINTS) {
            // channel index (u8) is before the field value
            if (length > sizeof(uint8_t) && value[0] == CHANNEL_INDEX) {
                tr_on_list_points(value + 1, length - 1);
            }
        } else if (tag == BB3P_FIELD_TAG_POWER_CHANNEL_INDEX) {
            // channel index (u8) is before the field value
            if (length == 2 * sizeof(uint8_t) && value[0] == CHANNEL_INDEX) {
                ch.abs_index = value[1];
            }
        } else if (
            tag >= BB3P_CUSTOM_FIELD_TAG_CH_U_SET &&
            tag <= LAST_FIELD_TAG &&
            length == sizeof(int32_t)
        ) {
            int32_t i;
            float f;
            memcpy(&i, value, sizeof(i));
            memcpy(&f, value, sizeof(f));
            on_custom_field(tag, i, f);
        }

        pos += length;
    }
}

// Frame being built by build_frame()
typedef struct {
    uint8_t *buffer;
    uint32_t size;
    uint32_t pos;
} frame_writer_t;

// Puts the next part of the assets field (tag, length, data) in the frame.
// The field starts at the beginning of the first frame and can span multiple
// frames, frames carrying the assets contain nothing else.
static void put_assets(frame_writer_t *writer, dcp405_link_t *link) {
    uint8_t *frame = writer->buffer;
    uint32_t pos = 0;

    if (link->assets_pos == 0) {
        uint16_t tag = BB3P_FIELD_TAG_ASSETS;
        uint32_t length = sizeof(assets);
        memcpy(frame, &tag, sizeof(tag));
        memcpy(frame + sizeof(tag), &length, sizeof(length));
        pos = FIELD_HEADER_SIZE;
    }

    uint32_t n = sizeof(assets) - link->assets_pos;
    if (n > writer->size - pos) {
        n = writer->size - pos;
    }
    memcpy(frame + pos, assets + link->assets_pos, n);
    link->assets_pos += n;

    if (link->assets_pos == sizeof(assets)) {
        link->assets_sending = false;
    }

    writer->pos = pos + n;
}

// Puts field (tag, length, value) in the frame, the field is dropped if it
// doesn't fit.
static bool put_field(frame_writer_t *writer, uint16_t tag, const void *value, uint32_t value_length) {
    if (writer->pos + FIELD_HEADER_SIZE + value_length > writer->size) {
        return false;
    }

    uint8_t *p = writer->buffer + writer->pos;
    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &value_length, sizeof(value_length));
    p += sizeof(value_length);
    if (value_length > 0) {
        memcpy(p, value, value_length);
    }

    writer->pos += FIELD_HEADER_SIZE + value_length;
    return true;
}

// Puts the changed custom fields and ROUND_ROBIN_FIELDS others, as many as
// fit in the frame.
static void put_custom_fields(frame_writer_t *writer, dcp405_link_t *link) {
    update_custom_fields();

    for (uint16_t i = 0; i < NUM_FIELDS; i++) {
        if (link->field_versions[i] != field_versions[i]) {
            if (!put_field(writer, FIRST_FIELD_TAG + i, &field_values[i], sizeof(uint32_t))) {
                return;
            }
            link->field_versions[i] = field_versions[i];
        }
    }

    for (int n = 0; n < ROUND_ROBIN_FIELDS; n++) {
        uint16_t i = link->field_round_robin;
        if (!put_field(writer, FIRST_FIELD_TAG + i, &field_values[i], sizeof(uint32_t))) {
            return;
        }
        link->field_round_robin = (uint8_t)((i + 1) % NUM_FIELDS);
    }
}

// Puts channel field (tag, length, channel index, value) in the frame, the
// field is dropped if it doesn't fit.
static void put_channel_field(frame_writer_t *writer, uint16_t tag, const void *value, uint32_t value_length) {
    uint32_t length = sizeof(uint8_t) + value_length;
    if (writer->pos + FIELD_HEADER_SIZE + length > writer->size) {
        return;
    }

    uint8_t channel_index = CHANNEL_INDEX;

    uint8_t *p = writer->buffer + writer->pos;
    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &length, sizeof(length));
    p += sizeof(length);
    memcpy(p, &channel_index, sizeof(channel_index));
    p += sizeof(channel_index);
    memcpy(p, value, value_length);

    writer->pos += FIELD_HEADER_SIZE + length;
}

// Puts BB3P_FIELD_TAG_POWER_ADC_VALUES channel field (tag, length, channel
// index, u16 N, N x (i24 U_mon, i24 I_mon), little endian) in the frame with the ADC values
// captured since the last time, as many as fit in the rest of the frame (the
// others are sent in the next frame). The field is not put if there are no
// new values.
static void put_adc_values(frame_writer_t *writer, dcp405_link_t *link) {
    const uint32_t value_header_size = sizeof(uint8_t) + sizeof(uint16_t); // channel index + N
    const uint32_t sample_size = ADC_SAMPLE_SIZE;

    if (writer->pos + FIELD_HEADER_SIZE + value_header_size + sample_size > writer->size) {
        return;
    }

    uint32_t max_samples = (writer->size - writer->pos - FIELD_HEADER_SIZE - value_header_size) / sample_size;
    if (max_samples > UINT16_MAX) {
        max_samples = UINT16_MAX;
    }

    uint8_t *p = writer->buffer + writer->pos;
    uint8_t *samples = p + FIELD_HEADER_SIZE + value_header_size;
    uint16_t n = (uint16_t)adc_read_samples(&link->adc_values_seq, samples, max_samples, &link->adc_values_skipped);
    if (n == 0) {
        return;
    }

    uint16_t tag = BB3P_FIELD_TAG_POWER_ADC_VALUES;
    uint32_t length = value_header_size + n * sample_size;
    uint8_t channel_index = CHANNEL_INDEX;

    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &length, sizeof(length));
    p += sizeof(length);
    memcpy(p, &channel_index, sizeof(channel_index));
    p += sizeof(channel_index);
    memcpy(p, &n, sizeof(n));

    writer->pos += FIELD_HEADER_SIZE + length;
}

// Puts the power channel state and settings fields in the frame.
static void put_power_channel_state(frame_writer_t *writer, dcp405_link_t *link) {
    BB3P_PowerState state;
    state.u_set = reported_set_value(CH_RESOURCE_U);
    state.i_set = reported_set_value(CH_RESOURCE_I);
    state.u_mon = ch.u_mon.avg;
    state.i_mon = ch.i_mon.avg;
    state.u_mon_last = ch.u_mon.last;
    state.i_mon_last = ch.i_mon.last;
    state.temperature = ch.temperature;
    state.flags = power_state_flags();
    state.ques_bits = ch.ques_bits;
    state.oper_bits = ch.oper_bits;

    put_channel_field(writer, BB3P_FIELD_TAG_POWER_STATE, &state, sizeof(state));

    // trigger
    uint8_t trigger_flags = tr_is_armed() ? BB3P_TRIGGER_ARMED : 0;
    put_field(writer, BB3P_FIELD_TAG_TRIGGER_MODULE_FLAGS, &trigger_flags, sizeof(trigger_flags));
    uint32_t finished = tr_get_finished_execution();
    put_field(writer, BB3P_FIELD_TAG_TRIGGER_FINISHED, &finished, sizeof(finished));
    int16_t trigger_error = (int16_t)tr_get_init_error();
    put_field(writer, BB3P_FIELD_TAG_TRIGGER_ERROR, &trigger_error, sizeof(trigger_error));

    uint32_t list_first_step;
    uint8_t list_num_points;
    if (tr_get_list_request(&list_first_step, &list_num_points)) {
        uint8_t request[sizeof(uint32_t) + sizeof(uint8_t)];
        memcpy(request, &list_first_step, sizeof(list_first_step));
        request[sizeof(uint32_t)] = list_num_points;
        put_channel_field(writer, BB3P_FIELD_TAG_POWER_LIST_REQUEST, request, sizeof(request));
    }

    if (ch.dib_sync_request && put_field(writer, BB3P_FIELD_TAG_DIB_SYNC_REQUEST, NULL, 0)) {
        ch.dib_sync_request = false;
    }

    uint16_t event;
    while (writer->pos + FIELD_HEADER_SIZE + sizeof(uint8_t) + sizeof(event) <= writer->size && ch_pop_event(&event)) {
        put_channel_field(writer, BB3P_FIELD_TAG_POWER_EVENT, &event, sizeof(event));
    }

    put_custom_fields(writer, link);

    put_field(writer, BB3P_FIELD_TAG_DIAG_ADC_SPS_RATE, &global_vars.adc_sps_rate, sizeof(global_vars.adc_sps_rate));
    // transfer rate of the link this frame is sent over
    put_field(writer, BB3P_FIELD_TAG_DIAG_SPI_TRANSFER_RATE, &link->transfer_rate, sizeof(link->transfer_rate));
    // ADC values skipped on this link, updated by put_adc_values() below, so
    // this is the total before this frame
    put_field(writer, BB3P_FIELD_TAG_DIAG_ADC_SAMPLES_SKIPPED, &link->adc_values_skipped, sizeof(link->adc_values_skipped));

    put_adc_values(writer, link);
}

uint32_t build_frame(dcp405_link_t *link, uint8_t *frame, uint32_t frame_size) {
    frame_writer_t writer = { frame, frame_size, 0 };

    // Frames carrying the assets contain nothing else (see put_assets), so
    // DIB_SYNC_ACK waits for the frame after the assets. It goes first so it
    // always fits.
    if (link->dib_sync_ack_pending && !link->assets_sending) {
        put_field(&writer, BB3P_FIELD_TAG_DIB_SYNC_ACK, &link->dib_sync_seq, sizeof(link->dib_sync_seq));
        link->dib_sync_ack_pending = false;
    }

    if (link->assets_sending) {
        put_assets(&writer, link);
    } else {
        // SCPI response before the state fields, which are sent in every
        // frame anyway
        writer.pos += dib_scpi_put_response(writer.buffer + writer.pos, writer.size - writer.pos);
        put_power_channel_state(&writer, link);
    }
    return writer.pos;
}
