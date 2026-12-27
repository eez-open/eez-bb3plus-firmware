/*
 * EEZ BB3+ module interface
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

// The module runtime: the module side of the protocol with BB3+, described in
// bb3-module.h. A module compiles this file as a regular source file.
//
// The parts of this file. Each part uses only the parts above it.
//
//   Configuration                what bb3_init got
//   Frame writer                 puts the records in a frame
//   Streams hook                 how the frames reach the sample streams and
//                                the traces
//   Module fields
//   Sync pulse and sync actions
//   Date and time, coupling
//   Status and events
//   Trigger
//   SCPI                         the functions for the handlers, the runtime
//                                commands, the transport
//   Sample streams
//   Traces
//   Links and frames             also bb3_init and bb3_tick
//   USB CDC and CRC-16
//   Text of a number

#include "bb3-module.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// Configuration

// True after bb3_init accepted the configuration. No link is ready before
// that.
static bool bb3_initialized;

// From bb3_config_t.
static const bb3_callbacks_t *bb3_callbacks;
static const bb3_firmware_info_t *bb3_firmware_info;
static const uint8_t *bb3_assets;
static uint32_t bb3_assets_size;
static const bb3_channel_type_t *bb3_channel_types;
static uint8_t bb3_num_channels;

////////////////////////////////////////////////////////////////////////////////
// Frame writer

// The frame that is being built.
typedef struct {
    uint8_t *buffer;
    uint32_t size;
    uint32_t pos;
} bb3_writer_t;

// Writes the header of a record (tag, length) at p.
static void bb3_write_record_header(uint8_t *p, uint16_t tag, uint32_t length) {
    memcpy(p, &tag, sizeof(tag));
    memcpy(p + sizeof(tag), &length, sizeof(length));
}

// Puts the header of a record with a value of length bytes in the frame.
// Returns where the caller puts the value, or NULL if the record doesn't fit:
// then nothing is put.
static uint8_t *bb3_put_record_header(bb3_writer_t *writer, uint16_t tag, uint32_t length) {
    if (writer->pos + BB3_RECORD_HEADER_SIZE + length > writer->size) {
        return NULL;
    }
    uint8_t *p = writer->buffer + writer->pos;
    bb3_write_record_header(p, tag, length);
    writer->pos += BB3_RECORD_HEADER_SIZE + length;
    return p + BB3_RECORD_HEADER_SIZE;
}

// Puts a record in the frame. Returns false if it doesn't fit: then the
// record is dropped.
static bool bb3_put_record(bb3_writer_t *writer, uint16_t tag, const void *value, uint32_t value_length) {
    uint8_t *p = bb3_put_record_header(writer, tag, value_length);
    if (!p) {
        return false;
    }
    if (value_length > 0) {
        memcpy(p, value, value_length);
    }
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// Streams hook

// The frames reach the sample streams through this pointer, which
// bb3_streams_init sets. A module that doesn't call bb3_streams_init has no
// reference to the streams, so the linker drops them (--gc-sections). The
// other parts are in every module: the runtime commands use SCPI, the status
// and the trigger.
typedef struct {
    void (*on_assets)(bb3_link_t *link);
    void (*on_stream_record)(const uint8_t *value, uint32_t length);
    void (*on_sync_record)(bb3_link_t *link, uint32_t sync_seq);
    void (*on_changed)(void);
    void (*on_sync_pulse)(void);
    void (*put_reading_rate)(bb3_writer_t *writer);
    void (*put_samples)(bb3_link_t *link, bb3_writer_t *writer);
} bb3_streams_ops_t;

// bb3_sync_on_pulse reads it in an interrupt. volatile, as bb3_streams_callbacks
// is: the compiler keeps the order of volatile stores, so bb3_streams_init
// publishes the ops only after the callbacks they call.
static const bb3_streams_ops_t *volatile bb3_streams_ops;

// The number of the sample streams (bb3_streams_init), 0 without them.
static uint8_t bb3_num_streams;

// The frames reach the traces through this pointer, which bb3_traces_send
// sets, so a module without traces doesn't have their code and RAM, as with
// the streams.
static void (*bb3_traces_put)(bb3_writer_t *writer, bb3_link_t *link);

////////////////////////////////////////////////////////////////////////////////
// Module fields

// The fields and their storage, from bb3_config_t:
//
//   bb3_fields           the values of the module (module_fields)
//   bb3_last_fields      the values as last compared: these are sent
//   bb3_field_versions   the version of each field. It changes when the
//                        value does, and is never 0 after the first
//                        comparison.
//   bb3_field_update_ms  when a field with an update period was last
//                        compared, the low 16 bits of the time: the periods
//                        are shorter
static uint8_t *bb3_fields;
static uint8_t *bb3_last_fields;
static const bb3_field_def_t *bb3_field_defs;
static uint8_t *bb3_field_versions;
static uint16_t *bb3_field_update_ms;
static uint16_t bb3_num_fields;
static uint16_t bb3_fields_scan_period_ms;
static bool bb3_fields_scanned;
static uint32_t bb3_fields_scan_ms;

// The number of unchanged fields a frame carries, in round robin order: BB3+
// gets every field again after some frames, also if a frame was lost.
#define BB3_FIELDS_ROUND_ROBIN 2

static uint8_t *bb3_field_ptr(uint16_t index) {
    return bb3_fields + bb3_field_defs[index].offset;
}

// A trace field: its value is never sent, its traces are (see "Traces").
static bool bb3_is_trace_field(uint16_t index) {
    return (bb3_field_defs[index].flags & BB3_FIELD_FLAG_TRACE) != 0;
}

static uint8_t *bb3_last_field_ptr(uint16_t index) {
    return bb3_last_fields + bb3_field_defs[index].offset;
}

static void bb3_bump_field_version(uint16_t index) {
    if (++bb3_field_versions[index] == 0) {
        bb3_field_versions[index] = 1;
    }
}

void bb3_field_resend(uint16_t index) {
    if (index < bb3_num_fields) {
        memcpy(bb3_last_field_ptr(index), bb3_field_ptr(index), bb3_field_defs[index].size);
        bb3_bump_field_version(index);
    }
}

#define BB3_CLAMP_FIELD(member) \
    do { \
        if ((def->flags & BB3_FIELD_FLAG_HAS_MIN) && value->member < def->min.member) { \
            value->member = def->min.member; \
        } \
        if ((def->flags & BB3_FIELD_FLAG_HAS_MAX) && value->member > def->max.member) { \
            value->member = def->max.member; \
        } \
    } while (0)

// Clamps the value to the range of the field. Returns false if the value is
// not a number.
static bool bb3_clamp_field(const bb3_field_def_t *def, bb3_field_value_t *value) {
    switch (def->type) {
    case BB3_FIELD_TYPE_BOOL: break;
    case BB3_FIELD_TYPE_INT8: BB3_CLAMP_FIELD(i8); break;
    case BB3_FIELD_TYPE_UINT8: BB3_CLAMP_FIELD(u8); break;
    case BB3_FIELD_TYPE_INT16: BB3_CLAMP_FIELD(i16); break;
    case BB3_FIELD_TYPE_UINT16: BB3_CLAMP_FIELD(u16); break;
    case BB3_FIELD_TYPE_INT32: BB3_CLAMP_FIELD(i32); break;
    case BB3_FIELD_TYPE_UINT32: BB3_CLAMP_FIELD(u32); break;
    case BB3_FIELD_TYPE_INT64: BB3_CLAMP_FIELD(i64); break;
    case BB3_FIELD_TYPE_UINT64: BB3_CLAMP_FIELD(u64); break;
    case BB3_FIELD_TYPE_FLOAT:
        if (isnan(value->f)) {
            return false;
        }
        BB3_CLAMP_FIELD(f);
        break;
    case BB3_FIELD_TYPE_DOUBLE:
        if (isnan(value->d)) {
            return false;
        }
        BB3_CLAMP_FIELD(d);
        break;
    }
    return true;
}

// Handles the value of a module field received from BB3+. The caller checked
// the index.
static void bb3_on_module_field(uint16_t index, const uint8_t *received, uint32_t length) {
    const bb3_field_def_t *def = &bb3_field_defs[index];
    if (length != def->size) {
        return;
    }

    // the members of the union start at its address
    bb3_field_value_t value;
    memset(&value, 0, sizeof(value));
    memcpy(&value, received, def->size);

    bool store = bb3_clamp_field(def, &value);
    if (store && bb3_callbacks->on_field_set) {
        store = bb3_callbacks->on_field_set(index, &value);
    }

    uint8_t *p = bb3_field_ptr(index);
    uint8_t *last = bb3_last_field_ptr(index);
    if (store) {
        memcpy(p, &value, def->size);
    }

    // last follows the field at once, so the next frame doesn't send an old
    // value while fields_scan_period_ms has not passed. The field is sent
    // back if it changed, or if it is not what BB3+ sent.
    if (memcmp(p, last, def->size) != 0) {
        memcpy(last, p, def->size);
        bb3_bump_field_version(index);
    } else if (memcmp(p, received, def->size) != 0) {
        bb3_bump_field_version(index);
    }
}

// Compares the fields with the values sent before. A field that changed
// gets a new version.
static void bb3_update_fields(void) {
    if (bb3_num_fields == 0) {
        return;
    }

    uint32_t now = bb3_callbacks->tick_ms();

    if (bb3_fields_scan_period_ms > 0) {
        if (bb3_fields_scanned && now - bb3_fields_scan_ms < bb3_fields_scan_period_ms) {
            return;
        }
        bb3_fields_scanned = true;
        bb3_fields_scan_ms = now;
    }

    if (bb3_callbacks->update_fields) {
        bb3_callbacks->update_fields();
    }

    for (uint16_t i = 0; i < bb3_num_fields; i++) {
        const bb3_field_def_t *def = &bb3_field_defs[i];
        bool first = bb3_field_versions[i] == 0;
        if (!first && def->update_period_ms != 0 && (uint16_t)(now - bb3_field_update_ms[i]) < def->update_period_ms) {
            continue;
        }
        bb3_field_update_ms[i] = (uint16_t)now;

        uint8_t *p = bb3_field_ptr(i);
        uint8_t *last = bb3_last_field_ptr(i);
        if (first || memcmp(p, last, def->size) != 0) {
            memcpy(last, p, def->size);
            bb3_bump_field_version(i);
        }
    }
}

// Puts the changed module fields and BB3_FIELDS_ROUND_ROBIN others in the
// frame, as many as fit. The trace fields are left out.
static void bb3_put_module_fields(bb3_writer_t *writer, bb3_link_t *link) {
    bb3_update_fields();

    for (uint16_t i = 0; i < bb3_num_fields; i++) {
        if (link->field_versions[i] != bb3_field_versions[i] && !bb3_is_trace_field(i)) {
            if (!bb3_put_record(writer, BB3_RECORD_TAG_MODULE_FIELD(i), bb3_last_field_ptr(i), bb3_field_defs[i].size)) {
                return;
            }
            link->field_versions[i] = bb3_field_versions[i];
        }
    }

    uint16_t sent = 0;
    for (uint16_t n = 0; n < bb3_num_fields && sent < BB3_FIELDS_ROUND_ROBIN; n++) {
        uint16_t i = (uint16_t)(link->field_round_robin % bb3_num_fields);
        link->field_round_robin = (uint16_t)((i + 1) % bb3_num_fields);
        if (bb3_is_trace_field(i)) {
            continue;
        }
        if (!bb3_put_record(writer, BB3_RECORD_TAG_MODULE_FIELD(i), bb3_last_field_ptr(i), bb3_field_defs[i].size)) {
            // sent in the next frame
            link->field_round_robin = i;
            return;
        }
        link->field_versions[i] = bb3_field_versions[i];
        sent++;
    }
}

////////////////////////////////////////////////////////////////////////////////
// Sync pulse and sync actions

// bb3_sync_request was called and SYNC_REQUEST is not sent yet.
static bool bb3_sync_requested;

// The link BB3+ sent the last frame over, the one it uses. SYNC_REQUEST goes
// only over it: a module has more links (SPI and USB) and a frame of a link
// BB3+ doesn't use never reaches it.
static bb3_link_t *bb3_host_link;

// For the sync actions: the number of SYNC records received (counted in the
// main loop), and what that number was at the last sync pulse (set in the
// interrupt).
static volatile uint32_t bb3_sync_records;
static volatile uint32_t bb3_sync_pulse_records;

void bb3_sync_request(void) {
    bb3_sync_requested = true;
}

void bb3_sync_on_pulse(void) {
    if (bb3_streams_ops) {
        bb3_streams_ops->on_sync_pulse();
    }
    bb3_sync_pulse_records = bb3_sync_records;
}

void bb3_sync_action_request(bb3_sync_action_t *action) {
    action->sync_records = bb3_sync_records;
    action->requested = true;
}

void bb3_sync_action_cancel(bb3_sync_action_t *action) {
    action->requested = false;
}

bool bb3_sync_action_is_requested(const bb3_sync_action_t *action) {
    return action->requested;
}

bool bb3_sync_action_take(bb3_sync_action_t *action) {
    // the last pulse came after a SYNC record received after the request
    if (action->requested && (int32_t)(bb3_sync_pulse_records - action->sync_records) > 0) {
        action->requested = false;
        return true;
    }
    return false;
}

////////////////////////////////////////////////////////////////////////////////
// Date and time, coupling

// The value of the last BB3_RECORD_TAG_DATETIME and the tick_ms when it came.
static bool bb3_datetime_received;
static uint32_t bb3_datetime_value;
static uint32_t bb3_datetime_tick;

// Handles BB3_RECORD_TAG_DATETIME.
static void bb3_on_datetime(const uint8_t *value, uint32_t length) {
    if (length == sizeof(uint32_t)) {
        memcpy(&bb3_datetime_value, value, sizeof(uint32_t));
        bb3_datetime_tick = bb3_callbacks->tick_ms();
        bb3_datetime_received = true;
    }
}

// BB3+ sends the time at least every hour, far within the 49 days tick_ms
// takes to wrap.
uint32_t bb3_datetime_now(void) {
    if (!bb3_datetime_received) {
        return 0;
    }
    return bb3_datetime_value + (bb3_callbacks->tick_ms() - bb3_datetime_tick) / 1000U;
}

// The coupling role and type from the last BB3_RECORD_TAG_COUPLING.
static bb3_coupling_role_t bb3_coupling_role = BB3_COUPLING_ROLE_NONE;
static bb3_coupling_type_t bb3_coupling_type = BB3_COUPLING_TYPE_NONE;

// Handles BB3_RECORD_TAG_COUPLING. Returns true if the record is valid: the
// link then confirms the role.
static bool bb3_on_coupling(const uint8_t *value, uint32_t length) {
    if (length != 2 * sizeof(uint8_t)) {
        return false;
    }
    bb3_coupling_role_t role = (bb3_coupling_role_t)value[0];
    bb3_coupling_type_t type = (bb3_coupling_type_t)value[1];
    // the module switches its outputs off before the role is confirmed (the
    // same role again is confirmed too)
    if ((role != bb3_coupling_role || type != bb3_coupling_type) && bb3_callbacks->on_coupling) {
        bb3_callbacks->on_coupling(role, type);
    }
    bb3_coupling_role = role;
    bb3_coupling_type = type;
    return true;
}

bb3_coupling_role_t bb3_coupling_get_role(void) {
    return bb3_coupling_role;
}

bb3_coupling_type_t bb3_coupling_get_type(void) {
    return bb3_coupling_type;
}

////////////////////////////////////////////////////////////////////////////////
// Status and events

// The registers of the bb3_num_channels channels, from bb3_config_t.
static bb3_channel_status_t *bb3_channel_status;

// A condition changed since BB3+ last read the registers.
static bool bb3_status_ques_changed;
static bool bb3_status_oper_changed;

// The event queue, from bb3_config_t. It has bb3_status_events_count events,
// the oldest at bb3_status_events_head.
static bb3_status_event_t *bb3_status_events;
static uint8_t bb3_status_event_queue_size;
static uint8_t bb3_status_events_head;
static uint8_t bb3_status_events_count;

// Returns the condition with the bits set or cleared. The bits that became
// set are latched in *event.
static uint16_t bb3_status_update(uint16_t condition, uint16_t bits, bool on, uint16_t *event, bool *changed) {
    uint16_t new_condition = on ? (uint16_t)(condition | bits) : (uint16_t)(condition & ~bits);
    if (new_condition != condition) {
        *event |= (uint16_t)(new_condition & ~condition);
        *changed = true;
    }
    return new_condition;
}

void bb3_status_set_ques(uint8_t channel, uint16_t bits, bool on) {
    if (channel < bb3_num_channels) {
        bb3_channel_status_t *status = &bb3_channel_status[channel];
        status->ques_condition = bb3_status_update(status->ques_condition, bits, on, &status->ques_event, &bb3_status_ques_changed);
    }
}

void bb3_status_set_oper(uint8_t channel, uint16_t bits, bool on) {
    if (channel < bb3_num_channels) {
        bb3_channel_status_t *status = &bb3_channel_status[channel];
        status->oper_condition = bb3_status_update(status->oper_condition, bits, on, &status->oper_event, &bb3_status_oper_changed);
    }
}

void bb3_status_push_event(bb3_event_type_t type, uint8_t channel, const char *text) {
    if (bb3_status_event_queue_size == 0 || bb3_status_events_count == bb3_status_event_queue_size) {
        return;
    }
    uint8_t i = (uint8_t)((bb3_status_events_head + bb3_status_events_count) % bb3_status_event_queue_size);
    bb3_status_event_t *event = &bb3_status_events[i];
    event->type = type;
    event->channel = channel;
    strncpy(event->text, text, BB3_STATUS_EVENT_TEXT_MAX_LENGTH);
    event->text[BB3_STATUS_EVENT_TEXT_MAX_LENGTH] = 0;
    bb3_status_events_count++;
}

////////////////////////////////////////////////////////////////////////////////
// Trigger
//
// The states, and what moves the trigger from one to the next, are in the
// "Trigger" section of bb3-module.h.

static const bb3_trigger_callbacks_t *bb3_trigger_callbacks;
static bb3_trigger_state_t bb3_trigger_state;

// The channels of the last INITiate. BB3_OPER_TRIG is set on them while
// INITIATED.
static uint32_t bb3_trigger_channels;

// Requested by *TRG: the run starts at the pulse that follows the next SYNC
// record.
static bb3_sync_action_t bb3_trigger_start_action;

static void bb3_trigger_set_oper(uint32_t channels, bool on) {
    for (uint8_t i = 0; i < bb3_num_channels && i < 32; i++) {
        if (channels & (1UL << i)) {
            bb3_status_set_oper(i, BB3_OPER_TRIG, on);
        }
    }
}

static void bb3_trigger_set_state(bb3_trigger_state_t state) {
    bb3_trigger_state = state;
    bb3_trigger_set_oper(bb3_trigger_channels, state == BB3_TRIGGER_STATE_INITIATED);
}

bb3_trigger_state_t bb3_trigger_get_state(void) {
    return bb3_trigger_state;
}

bool bb3_trigger_is_locked(void) {
    return bb3_trigger_state == BB3_TRIGGER_STATE_INITIATED || bb3_trigger_state == BB3_TRIGGER_STATE_EXECUTING;
}

bool bb3_trigger_is_start_pending(void) {
    return bb3_sync_action_is_requested(&bb3_trigger_start_action);
}

void bb3_trigger_finish(void) {
    if (bb3_trigger_state == BB3_TRIGGER_STATE_EXECUTING) {
        bb3_trigger_set_state(BB3_TRIGGER_STATE_FINISHED);
    }
}

void bb3_trigger_abort(void) {
    bb3_sync_action_cancel(&bb3_trigger_start_action);
    bb3_trigger_set_state(BB3_TRIGGER_STATE_IDLE);
    if (bb3_trigger_callbacks && bb3_trigger_callbacks->abort) {
        bb3_trigger_callbacks->abort();
    }
}

bb3_scpi_error_t bb3_trigger_check_output_enable(bool in_run, bool enable) {
    if (!in_run || !bb3_trigger_is_locked()) {
        return 0;
    }
    if (enable) {
        return BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER;
    }
    bb3_trigger_abort();
    return 0;
}

bb3_scpi_error_t bb3_trigger_check_calibration_mode(void) {
    return bb3_trigger_is_locked() ? BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER : 0;
}

// Starts the run after the sync pulse of *TRG. Called from bb3_tick.
static void bb3_trigger_tick(void) {
    if (bb3_sync_action_take(&bb3_trigger_start_action) && bb3_trigger_state == BB3_TRIGGER_STATE_INITIATED) {
        bb3_trigger_set_state(BB3_TRIGGER_STATE_EXECUTING);
        if (bb3_trigger_callbacks && bb3_trigger_callbacks->start) {
            bb3_trigger_callbacks->start();
        }
    }
}

void bb3_trigger_init(const bb3_trigger_callbacks_t *callbacks) {
    bb3_trigger_callbacks = callbacks;
    bb3_trigger_state = BB3_TRIGGER_STATE_IDLE;
    bb3_trigger_channels = 0;
    bb3_sync_action_cancel(&bb3_trigger_start_action);
}

////////////////////////////////////////////////////////////////////////////////
// SCPI

#define BB3_SCPI_MAX_ERRORS 8

// The size of what is before the items of a response: num_errors, the errors
// and num_items.
#define BB3_SCPI_RESPONSE_HEAD_SIZE(num_errors) (1 + 2 * (num_errors) + 2)

// The items start after the largest head in the response buffer, and
// bb3_scpi_poll puts the head just before them. So a response has at most
// bb3_scpi_max_message_size bytes.
#define BB3_SCPI_RESPONSE_HEAD_MAX BB3_SCPI_RESPONSE_HEAD_SIZE(BB3_SCPI_MAX_ERRORS)

// Checks BB3_SCPI_RUNTIME_MESSAGE_SIZE at compile time: the array has the
// size -1 if the longest response of a runtime command without the channels
// doesn't fit. That is SYSTem:EVENt?: two INT32 items and a STRING (type, u16
// length, text). A typedef and not _Static_assert: this file needs no more
// than C99.
typedef char bb3_scpi_runtime_message_size_check[
    BB3_SCPI_RUNTIME_MESSAGE_SIZE(0) >= BB3_SCPI_RESPONSE_HEAD_MAX + 5 + 5 + 3 + BB3_STATUS_EVENT_TEXT_MAX_LENGTH ? 1 : -1
];

// The values of bb3_scpi_state.
enum {
    BB3_SCPI_STATE_IDLE,
    BB3_SCPI_STATE_RECEIVING,
    BB3_SCPI_STATE_READY,
    BB3_SCPI_STATE_RESPONDING
};

// The request that is being executed: its errors and the items of its
// response.
struct bb3_scpi_req {
    uint8_t num_errors;
    bb3_scpi_error_t errors[BB3_SCPI_MAX_ERRORS];
    uint16_t num_items;
    uint32_t items_length;
    bool overflow;
};

static bb3_scpi_dispatch_func_t bb3_scpi_dispatch;
static uint8_t *bb3_scpi_request;
static uint8_t *bb3_scpi_response;
static uint32_t bb3_scpi_max_message_size;

static volatile uint8_t bb3_scpi_state;
// The link the request came over: its chunks and the response go only over
// this link, see bb3_host_link
static bb3_link_t *bb3_scpi_link;
static uint16_t bb3_scpi_request_id;
static uint32_t bb3_scpi_request_length;
static uint32_t bb3_scpi_request_received;

static uint32_t bb3_scpi_response_start;
static uint32_t bb3_scpi_response_length;
static uint32_t bb3_scpi_response_sent;

static bb3_scpi_req_t bb3_scpi_req;

// The parameters of a request

static bool bb3_scpi_read(bb3_scpi_reader_t *reader, void *dst, uint32_t length) {
    if ((uint32_t)(reader->end - reader->p) < length) {
        return false;
    }
    memcpy(dst, reader->p, length);
    reader->p += length;
    return true;
}

static bool bb3_scpi_skip(bb3_scpi_reader_t *reader, uint32_t length) {
    if ((uint32_t)(reader->end - reader->p) < length) {
        return false;
    }
    reader->p += length;
    return true;
}

static bool bb3_scpi_read_u8(bb3_scpi_reader_t *reader, uint8_t *value) {
    return bb3_scpi_read(reader, value, sizeof(uint8_t));
}

// Reads a parameter. Returns false if it is not valid. A list is valid only
// with allow_list.
static bool bb3_scpi_read_param(bb3_scpi_reader_t *reader, bb3_scpi_value_t *value, bool allow_list) {
    uint8_t type;
    if (!bb3_scpi_read_u8(reader, &type)) {
        return false;
    }
    value->type = (bb3_scpi_wire_type_t)type;

    switch (value->type) {
    case BB3_SCPI_WIRE_TYPE_NONE:
        return true;

    case BB3_SCPI_WIRE_TYPE_INT32:
        return bb3_scpi_read(reader, &value->value.int32, sizeof(int32_t));

    case BB3_SCPI_WIRE_TYPE_CHOICE:
        return bb3_scpi_read(reader, &value->value.choice, sizeof(int32_t));

    case BB3_SCPI_WIRE_TYPE_NUMBER: {
        uint8_t special;
        if (!bb3_scpi_read_u8(reader, &special)) {
            return false;
        }
        value->value.number.special = (bb3_scpi_special_number_t)special;
        return bb3_scpi_read(reader, &value->value.number.value, sizeof(double));
    }

    case BB3_SCPI_WIRE_TYPE_BOOL: {
        uint8_t b;
        if (!bb3_scpi_read_u8(reader, &b)) {
            return false;
        }
        value->value.boolean = b != 0;
        return true;
    }

    case BB3_SCPI_WIRE_TYPE_STRING:
    case BB3_SCPI_WIRE_TYPE_RAW:
        if (!bb3_scpi_read(reader, &value->value.string.length, sizeof(uint16_t))) {
            return false;
        }
        value->value.string.data = (const char *)reader->p;
        return bb3_scpi_skip(reader, value->value.string.length);

    case BB3_SCPI_WIRE_TYPE_BLOCK:
        if (!bb3_scpi_read(reader, &value->value.block.length, sizeof(uint32_t))) {
            return false;
        }
        value->value.block.data = reader->p;
        return bb3_scpi_skip(reader, value->value.block.length);

    case BB3_SCPI_WIRE_TYPE_CHANNEL_LIST:
        if (!bb3_scpi_read_u8(reader, &value->value.channel_list.count)) {
            return false;
        }
        value->value.channel_list.channels = reader->p;
        return bb3_scpi_skip(reader, value->value.channel_list.count);

    case BB3_SCPI_WIRE_TYPE_LIST: {
        if (!allow_list) {
            return false;
        }
        if (!bb3_scpi_read(reader, &value->value.list.count, sizeof(uint16_t))) {
            return false;
        }
        const uint8_t *data = reader->p;
        for (uint16_t i = 0; i < value->value.list.count; i++) {
            bb3_scpi_value_t element;
            if (!bb3_scpi_read_param(reader, &element, false)) {
                return false;
            }
        }
        value->value.list.data = data;
        value->value.list.length = (uint32_t)(reader->p - data);
        return true;
    }
    }

    return false;
}

bool bb3_scpi_read_params(bb3_scpi_command_t *command, const bb3_scpi_command_def_t *def, const uint16_t *param_types, bb3_scpi_value_t *values) {
    if (command->num_suffixes != def->num_suffixes) {
        return false;
    }
    const uint16_t *types = param_types + def->first_param;
    // NONE is 0
    memset(values, 0, def->num_params * sizeof(bb3_scpi_value_t));
    for (uint8_t i = 0; i < def->num_params; i++) {
        bool allow_list = (types[i] & BB3_SCPI_PARAM(LIST)) != 0;
        if (i < command->num_params && !bb3_scpi_read_param(&command->params, &values[i], allow_list)) {
            return false;
        }
        if (!(types[i] & (1u << values[i].type))) {
            return false;
        }
    }
    return true;
}

bool bb3_scpi_list_get(const bb3_scpi_list_t *list, uint16_t index, bb3_scpi_value_t *value) {
    if (index >= list->count) {
        return false;
    }
    bb3_scpi_reader_t reader = { list->data, list->data + list->length };
    for (uint16_t i = 0; i <= index; i++) {
        if (!bb3_scpi_read_param(&reader, value, false)) {
            return false;
        }
    }
    return true;
}

// For the handlers

void bb3_scpi_error_push(bb3_scpi_req_t *req, bb3_scpi_error_t error) {
    if (req->num_errors < BB3_SCPI_MAX_ERRORS) {
        req->errors[req->num_errors++] = error;
    }
}

// Puts an item in the response: its type and the one or two parts of its
// value.
static bb3_scpi_result_t bb3_scpi_result(bb3_scpi_req_t *req, bb3_scpi_wire_type_t type, const void *value1, uint32_t length1, const void *value2, uint32_t length2) {
    uint32_t length = 1 + length1 + length2;
    if (req->overflow || req->items_length + length > bb3_scpi_max_message_size - BB3_SCPI_RESPONSE_HEAD_MAX) {
        req->overflow = true;
        return BB3_SCPI_RESULT_ERROR;
    }
    uint8_t *p = bb3_scpi_response + BB3_SCPI_RESPONSE_HEAD_MAX + req->items_length;
    *p++ = (uint8_t)type;
    if (length1) {
        memcpy(p, value1, length1);
        p += length1;
    }
    if (length2) {
        memcpy(p, value2, length2);
    }
    req->items_length += length;
    req->num_items++;
    return BB3_SCPI_RESULT_OK;
}

bb3_scpi_result_t bb3_scpi_result_int32(bb3_scpi_req_t *req, int32_t value) {
    return bb3_scpi_result(req, BB3_SCPI_WIRE_TYPE_INT32, &value, sizeof(value), 0, 0);
}

bb3_scpi_result_t bb3_scpi_result_number(bb3_scpi_req_t *req, double value) {
    uint8_t special = BB3_SCPI_NUMBER_VALUE;
    return bb3_scpi_result(req, BB3_SCPI_WIRE_TYPE_NUMBER, &special, sizeof(special), &value, sizeof(value));
}

bb3_scpi_result_t bb3_scpi_result_bool(bb3_scpi_req_t *req, bool value) {
    uint8_t b = value ? 1 : 0;
    return bb3_scpi_result(req, BB3_SCPI_WIRE_TYPE_BOOL, &b, sizeof(b), 0, 0);
}

bb3_scpi_result_t bb3_scpi_result_choice(bb3_scpi_req_t *req, int32_t value) {
    return bb3_scpi_result(req, BB3_SCPI_WIRE_TYPE_CHOICE, &value, sizeof(value), 0, 0);
}

bb3_scpi_result_t bb3_scpi_result_string_length(bb3_scpi_req_t *req, const char *text, uint16_t length) {
    return bb3_scpi_result(req, BB3_SCPI_WIRE_TYPE_STRING, &length, sizeof(length), text, length);
}

bb3_scpi_result_t bb3_scpi_result_string(bb3_scpi_req_t *req, const char *text) {
    return bb3_scpi_result_string_length(req, text, (uint16_t)strlen(text));
}

bb3_scpi_result_t bb3_scpi_result_raw(bb3_scpi_req_t *req, const char *text, uint16_t length) {
    return bb3_scpi_result(req, BB3_SCPI_WIRE_TYPE_RAW, &length, sizeof(length), text, length);
}

bb3_scpi_result_t bb3_scpi_result_block(bb3_scpi_req_t *req, const void *data, uint32_t length) {
    return bb3_scpi_result(req, BB3_SCPI_WIRE_TYPE_BLOCK, &length, sizeof(length), data, length);
}

bb3_scpi_result_t bb3_scpi_error(bb3_scpi_req_t *req, bb3_scpi_error_t error) {
    bb3_scpi_error_push(req, error);
    return BB3_SCPI_RESULT_ERROR;
}

bb3_scpi_result_t bb3_scpi_check_error(bb3_scpi_req_t *req, bb3_scpi_error_t error) {
    return error ? bb3_scpi_error(req, error) : BB3_SCPI_RESULT_OK;
}

bool bb3_scpi_get_number(bb3_scpi_req_t *req, const bb3_scpi_number_t *number, float *value, float min, float max, float def, float step) {
    float new_value;

    switch (number->special) {
    case BB3_SCPI_NUMBER_VALUE:
        new_value = (float)number->value;
        if (!(new_value >= min && new_value <= max)) {
            bb3_scpi_error_push(req, BB3_SCPI_ERROR_DATA_OUT_OF_RANGE);
            return false;
        }
        break;
    case BB3_SCPI_NUMBER_MIN:
        new_value = min;
        break;
    case BB3_SCPI_NUMBER_MAX:
        new_value = max;
        break;
    case BB3_SCPI_NUMBER_DEF:
        new_value = def;
        break;
    case BB3_SCPI_NUMBER_UP:
    case BB3_SCPI_NUMBER_DOWN:
        if (!(step > 0)) {
            bb3_scpi_error_push(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return false;
        }
        if (number->special == BB3_SCPI_NUMBER_UP) {
            new_value = *value + step;
            if (new_value > max) {
                new_value = max;
            }
        } else {
            new_value = *value - step;
            if (new_value < min) {
                new_value = min;
            }
        }
        break;
    default:
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return false;
    }

    *value = new_value;
    return true;
}

bb3_scpi_result_t bb3_scpi_result_value(bb3_scpi_req_t *req, const bb3_scpi_number_t *param, float value, float min, float max, float def) {
    if (param) {
        if (param->special == BB3_SCPI_NUMBER_MIN) {
            value = min;
        } else if (param->special == BB3_SCPI_NUMBER_MAX) {
            value = max;
        } else if (param->special == BB3_SCPI_NUMBER_DEF) {
            value = def;
        } else {
            return bb3_scpi_error(req, BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        }
    }
    return bb3_scpi_result_number(req, value);
}

bool bb3_scpi_check_channel(bb3_scpi_req_t *req, bb3_scpi_channel_list_t list, uint8_t channel) {
    if (list.count != 1 || list.channels[0] != channel) {
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
        return false;
    }
    return true;
}

bool bb3_scpi_check_channels(bb3_scpi_req_t *req, bb3_scpi_channel_list_t list, uint8_t first, uint8_t count) {
    if (list.count == 0) {
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
        return false;
    }
    for (uint8_t i = 0; i < list.count; i++) {
        uint8_t channel = list.channels[i];
        if (channel < first || channel - first >= count) {
            bb3_scpi_error_push(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
            return false;
        }
    }
    return true;
}

// The runtime commands, see "Runtime commands" in docs/module_protocol.md

// *STB?
static bb3_scpi_result_t bb3_status_scpi_stb(bb3_scpi_req_t *req) {
    return bb3_scpi_result_int32(req,
        (bb3_status_events_count > 0 ? BB3_STB_EAV : 0) |
        (bb3_status_ques_changed ? BB3_STB_QUES : 0) |
        (bb3_status_oper_changed ? BB3_STB_OPER : 0));
}

// STATus:INSTrument:ISUMmary?: the four registers of every channel. Reading
// them clears the event registers, and the QUES and OPER bits of *STB?.
static bb3_scpi_result_t bb3_status_scpi_isummary(bb3_scpi_req_t *req) {
    for (uint8_t i = 0; i < bb3_num_channels; i++) {
        bb3_channel_status_t *status = &bb3_channel_status[i];
        bb3_scpi_result_int32(req, status->ques_condition);
        bb3_scpi_result_int32(req, status->ques_event);
        bb3_scpi_result_int32(req, status->oper_condition);
        bb3_scpi_result_int32(req, status->oper_event);
        status->ques_event = 0;
        status->oper_event = 0;
    }
    bb3_status_ques_changed = false;
    bb3_status_oper_changed = false;
    return BB3_SCPI_RESULT_OK;
}

// SYSTem:EVENt[:NEXT]?: takes the oldest event out of the queue. The response
// is its type, its channel and its text, the type NONE if there is no event.
static bb3_scpi_result_t bb3_status_scpi_event_next(bb3_scpi_req_t *req) {
    bb3_status_event_t event = { BB3_EVENT_TYPE_NONE, BB3_SCPI_NO_CHANNEL, "" };
    if (bb3_status_events_count > 0) {
        event = bb3_status_events[bb3_status_events_head];
        bb3_status_events_head = (uint8_t)((bb3_status_events_head + 1) % bb3_status_event_queue_size);
        bb3_status_events_count--;
    }
    bb3_scpi_result_int32(req, event.type);
    bb3_scpi_result_int32(req, event.channel);
    return bb3_scpi_result_string(req, event.text);
}

// INITiate[:IMMediate]
static bb3_scpi_result_t bb3_trigger_scpi_initiate(bb3_scpi_req_t *req) {
    if (bb3_trigger_state == BB3_TRIGGER_STATE_EXECUTING) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_INIT_IGNORED);
    }

    uint32_t channels = 0;
    if (bb3_trigger_callbacks && bb3_trigger_callbacks->initiate) {
        bb3_scpi_error_t error = bb3_trigger_callbacks->initiate(&channels);
        if (error) {
            return bb3_scpi_error(req, error);
        }
    }

    bb3_sync_action_cancel(&bb3_trigger_start_action);
    // the channels of the INITiate before that don't take part any more
    bb3_trigger_set_oper(bb3_trigger_channels & ~channels, false);
    bb3_trigger_channels = channels;
    bb3_trigger_set_state(channels ? BB3_TRIGGER_STATE_INITIATED : BB3_TRIGGER_STATE_IDLE);
    return BB3_SCPI_RESULT_OK;
}

// *TRG
static bb3_scpi_result_t bb3_trigger_scpi_trg(bb3_scpi_req_t *req) {
    (void)req;
    if (bb3_trigger_state == BB3_TRIGGER_STATE_INITIATED) {
        bb3_sync_action_request(&bb3_trigger_start_action);
    }
    return BB3_SCPI_RESULT_OK;
}

// ABORt
static bb3_scpi_result_t bb3_trigger_scpi_abort(bb3_scpi_req_t *req) {
    (void)req;
    bb3_trigger_abort();
    return BB3_SCPI_RESULT_OK;
}

// TRIGger:STATe?
static bb3_scpi_result_t bb3_trigger_scpi_state(bb3_scpi_req_t *req) {
    return bb3_scpi_result_int32(req, bb3_trigger_state);
}

// SYSTem:CHANnel:CATalog?
static bb3_scpi_result_t bb3_runtime_channel_catalog(bb3_scpi_req_t *req) {
    for (uint8_t i = 0; i < bb3_num_channels; i++) {
        bb3_scpi_result_int32(req, bb3_channel_types[i]);
    }
    return BB3_SCPI_RESULT_OK;
}

// SYSTem:SNO?: the three words of the unique device ID as 8 hexadecimal
// digits each, the first word first
static bb3_scpi_result_t bb3_runtime_sno(bb3_scpi_req_t *req) {
    if (!bb3_callbacks->get_unique_id) {
        return bb3_scpi_error(req, BB3_SCPI_ERROR_HARDWARE_MISSING);
    }
    uint32_t id[3];
    bb3_callbacks->get_unique_id(id);
    char text[3 * 8 + 1];
    snprintf(text, sizeof(text), "%08lX%08lX%08lX", (unsigned long)id[0], (unsigned long)id[1], (unsigned long)id[2]);
    return bb3_scpi_result_string(req, text);
}

// *RST. The status conditions stay: the module sets them from the state of
// its channels.
static bb3_scpi_result_t bb3_runtime_rst(bb3_scpi_req_t *req) {
    (void)req;
    bb3_trigger_abort();
    if (bb3_callbacks->on_reset) {
        bb3_callbacks->on_reset();
    }
    // the event queue is cleared
    bb3_status_events_head = 0;
    bb3_status_events_count = 0;
    return BB3_SCPI_RESULT_OK;
}

static bb3_scpi_result_t bb3_runtime_command_execute(bb3_scpi_req_t *req, const bb3_scpi_command_t *command) {
    // none of them has suffixes or parameters
    if (command->num_suffixes != 0 || command->num_params != 0) {
        return BB3_SCPI_RESULT_DECODE_ERROR;
    }

    switch ((bb3_runtime_command_t)command->id) {
    case BB3_RUNTIME_COMMAND_CHANNEL_CATALOG:
        return bb3_runtime_channel_catalog(req);
    case BB3_RUNTIME_COMMAND_SNO:
        return bb3_runtime_sno(req);
    case BB3_RUNTIME_COMMAND_STB:
        return bb3_status_scpi_stb(req);
    case BB3_RUNTIME_COMMAND_ISUMMARY:
        return bb3_status_scpi_isummary(req);
    case BB3_RUNTIME_COMMAND_EVENT_NEXT:
        return bb3_status_scpi_event_next(req);
    case BB3_RUNTIME_COMMAND_INITIATE:
        return bb3_trigger_scpi_initiate(req);
    case BB3_RUNTIME_COMMAND_TRG:
        return bb3_trigger_scpi_trg(req);
    case BB3_RUNTIME_COMMAND_ABORT:
        return bb3_trigger_scpi_abort(req);
    case BB3_RUNTIME_COMMAND_TRIGGER_STATE:
        return bb3_trigger_scpi_state(req);
    case BB3_RUNTIME_COMMAND_RST:
        return bb3_runtime_rst(req);
    }
    return BB3_SCPI_RESULT_UNKNOWN_COMMAND;
}

// The transport, see "SCPI transport" in docs/module_protocol.md

// Handles BB3_RECORD_TAG_SCPI_REQUEST, received over link: takes a chunk of a
// request. bb3_scpi_poll executes the request when it is complete.
static void bb3_scpi_on_request(bb3_link_t *link, const uint8_t *value, uint32_t length) {
    bb3_scpi_chunk_header_t chunk;
    if (length < sizeof(chunk)) {
        return;
    }
    memcpy(&chunk, value, sizeof(chunk));

    const uint8_t *data = value + sizeof(chunk);
    uint32_t data_length = length - (uint32_t)sizeof(chunk);

    if (chunk.flags & BB3_SCPI_CHUNK_FIRST) {
        if (bb3_scpi_state == BB3_SCPI_STATE_READY ||
            (bb3_scpi_state == BB3_SCPI_STATE_RESPONDING && link == bb3_scpi_link)) {
            // BB3+ sends a new request only after the response, this one
            // is dropped and BB3+ will report a timeout. A response still
            // waiting for a frame of another link is dropped instead: BB3+
            // uses this link now.
            return;
        }
        if (chunk.total_length > bb3_scpi_max_message_size) {
            bb3_scpi_state = BB3_SCPI_STATE_IDLE;
            return;
        }
        bb3_scpi_link = link;
        bb3_scpi_request_id = chunk.request_id;
        bb3_scpi_request_length = chunk.total_length;
        bb3_scpi_request_received = 0;
        bb3_scpi_state = BB3_SCPI_STATE_RECEIVING;
    } else if (bb3_scpi_state != BB3_SCPI_STATE_RECEIVING || chunk.request_id != bb3_scpi_request_id ||
               link != bb3_scpi_link) {
        return;
    }

    if (chunk.offset != bb3_scpi_request_received || chunk.offset + data_length > bb3_scpi_request_length) {
        bb3_scpi_state = BB3_SCPI_STATE_IDLE;
        return;
    }

    memcpy(bb3_scpi_request + chunk.offset, data, data_length);
    bb3_scpi_request_received += data_length;

    if (chunk.flags & BB3_SCPI_CHUNK_LAST) {
        bb3_scpi_state = bb3_scpi_request_received == bb3_scpi_request_length
            ? BB3_SCPI_STATE_READY
            : BB3_SCPI_STATE_IDLE;
    }
}

// Reads the head of the request and runs its command. Returns the result of
// the handler, BB3_SCPI_RESULT_DECODE_ERROR or
// BB3_SCPI_RESULT_UNKNOWN_COMMAND.
static bb3_scpi_result_t bb3_scpi_execute(bb3_scpi_req_t *req) {
    bb3_scpi_command_t command;
    bb3_scpi_reader_t *reader = &command.params;
    reader->p = bb3_scpi_request;
    reader->end = bb3_scpi_request + bb3_scpi_request_length;

    if (!bb3_scpi_read(reader, &command.id, sizeof(uint16_t)) ||
        !bb3_scpi_read_u8(reader, &command.channel) ||
        !bb3_scpi_read_u8(reader, &command.num_suffixes)) {
        return BB3_SCPI_RESULT_DECODE_ERROR;
    }

    if (command.num_suffixes > BB3_SCPI_MAX_SUFFIXES) {
        return BB3_SCPI_RESULT_DECODE_ERROR;
    }
    for (uint8_t i = 0; i < command.num_suffixes; i++) {
        if (!bb3_scpi_read(reader, &command.suffixes[i], sizeof(int32_t))) {
            return BB3_SCPI_RESULT_DECODE_ERROR;
        }
    }

    if (!bb3_scpi_read_u8(reader, &command.num_params)) {
        return BB3_SCPI_RESULT_DECODE_ERROR;
    }

    if (command.id >= BB3_RUNTIME_COMMAND_FIRST) {
        return bb3_runtime_command_execute(req, &command);
    }

    return bb3_scpi_dispatch ? bb3_scpi_dispatch(req, &command) : BB3_SCPI_RESULT_UNKNOWN_COMMAND;
}

// Executes the request, if one is complete, and prepares its response. Called
// from bb3_tick.
static void bb3_scpi_poll(void) {
    if (bb3_scpi_state != BB3_SCPI_STATE_READY) {
        return;
    }

    bb3_scpi_req_t *req = &bb3_scpi_req;
    memset(req, 0, sizeof(*req));

    bb3_scpi_result_t result = bb3_scpi_execute(req);

    if (req->overflow) {
        req->num_items = 0;
        req->items_length = 0;
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_TOO_MUCH_DATA);
    } else if (result == BB3_SCPI_RESULT_UNKNOWN_COMMAND) {
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_UNDEFINED_HEADER);
    } else if (result == BB3_SCPI_RESULT_DECODE_ERROR) {
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_DATA_TYPE_ERROR);
    } else if (result != BB3_SCPI_RESULT_OK && req->num_errors == 0) {
        bb3_scpi_error_push(req, BB3_SCPI_ERROR_EXECUTION_ERROR);
    }

    // num_errors, errors and num_items are put just before the items
    uint32_t head_length = BB3_SCPI_RESPONSE_HEAD_SIZE(req->num_errors);
    uint8_t *p = bb3_scpi_response + BB3_SCPI_RESPONSE_HEAD_MAX - head_length;
    bb3_scpi_response_start = (uint32_t)(p - bb3_scpi_response);
    *p++ = req->num_errors;
    memcpy(p, req->errors, 2 * req->num_errors);
    p += 2 * req->num_errors;
    memcpy(p, &req->num_items, sizeof(uint16_t));

    bb3_scpi_response_length = head_length + req->items_length;
    bb3_scpi_response_sent = 0;
    bb3_scpi_state = BB3_SCPI_STATE_RESPONDING;
}

// Puts the next chunk of the response in the frame of link
// (BB3_RECORD_TAG_SCPI_RESPONSE), as much of it as fits.
static void bb3_scpi_put_response(bb3_writer_t *writer, const bb3_link_t *link) {
    if (bb3_scpi_state != BB3_SCPI_STATE_RESPONDING || link != bb3_scpi_link) {
        return;
    }

    uint32_t header_length = BB3_RECORD_HEADER_SIZE + sizeof(bb3_scpi_chunk_header_t);
    uint32_t max_length = writer->size - writer->pos;
    if (max_length <= header_length) {
        return;
    }

    bb3_scpi_chunk_header_t chunk = {
        .request_id = bb3_scpi_request_id,
        .total_length = bb3_scpi_response_length,
        .offset = bb3_scpi_response_sent
    };
    uint32_t chunk_length = bb3_scpi_response_length - chunk.offset;
    if (chunk_length > max_length - header_length) {
        chunk_length = max_length - header_length;
    }
    if (chunk.offset == 0) {
        chunk.flags |= BB3_SCPI_CHUNK_FIRST;
    }
    if (chunk.offset + chunk_length == bb3_scpi_response_length) {
        chunk.flags |= BB3_SCPI_CHUNK_LAST;
    }

    uint8_t *p = bb3_put_record_header(writer, BB3_RECORD_TAG_SCPI_RESPONSE, (uint32_t)sizeof(chunk) + chunk_length);
    memcpy(p, &chunk, sizeof(chunk));
    memcpy(p + sizeof(chunk), bb3_scpi_response + bb3_scpi_response_start + chunk.offset, chunk_length);

    bb3_scpi_response_sent += chunk_length;
    if (chunk.flags & BB3_SCPI_CHUNK_LAST) {
        bb3_scpi_state = BB3_SCPI_STATE_IDLE;
    }
}

////////////////////////////////////////////////////////////////////////////////
// Sample streams
//
// Each reading of the module is one sample of a stream. The numbers used:
//
//   reading   a reading of the module
//   sample    a sample of a stream: the reading minus first_reading of the
//             stream
//   sync_seq  the sequence number of a SYNC record

static bb3_stream_state_t *bb3_streams;

// Read in an interrupt, see bb3_streams_ops.
static const bb3_streams_callbacks_t *volatile bb3_streams_callbacks;
static double bb3_streams_readings_per_second;
static uint8_t bb3_streams_raw_bits;
static bb3_sample_format_t bb3_streams_raw_format;

// The link the last SYNC record was received over (NULL after its pulse) and
// the sequence number of that SYNC record.
static bb3_link_t *bb3_streams_sync_link;
static uint32_t bb3_streams_sync_link_sync_seq;

// The number of sync pulses, and the reading and the fraction at the last
// one. Written only in bb3_streams_on_sync_pulse, which can run in an
// interrupt. bb3_streams_pulse_handled is the last pulse handled in the main
// loop.
static volatile uint32_t bb3_streams_pulse_seq;
static volatile uint32_t bb3_streams_pulse_reading;
static volatile float bb3_streams_pulse_fraction;
static uint32_t bb3_streams_pulse_handled;

// The number of rate changes (bb3_streams_change_rate), it wraps around. A link
// that sees it change checks if it has samples from before the change.
static uint8_t bb3_streams_rate_changes;

// The reading rate for the BB3+ debug page (BB3_RECORD_TAG_DIAG_READING_RATE)
// is measured over this time.
#define BB3_READING_RATE_PERIOD_MS 1000

static bool bb3_reading_rate_started;
static bool bb3_reading_rate_measured;
static uint32_t bb3_reading_rate;
static uint32_t bb3_reading_rate_tick;
static uint32_t bb3_reading_rate_readings;

void bb3_streams_set_measured_rate(double readings_per_second) {
    bb3_streams_readings_per_second = readings_per_second;
}

// Returns min_raw_period of on_streams_changed.
static float bb3_streams_get_min_raw_period(void) {
    float min_period = 0;
    for (uint8_t i = 0; i < bb3_num_streams; i++) {
        const bb3_stream_state_t *stream = &bb3_streams[i];
        if (stream->def.kind == BB3_STREAM_KIND_RAW && stream->running &&
            (min_period == 0 || stream->requested_period < min_period)) {
            min_period = stream->requested_period;
        }
    }
    return min_period;
}

// Called when all the FIELD_STREAM records of a frame are handled.
static void bb3_streams_on_changed(void) {
    if (bb3_streams_callbacks && bb3_streams_callbacks->on_streams_changed) {
        bb3_streams_callbacks->on_streams_changed(bb3_streams_get_min_raw_period());
    }
}

// Handles the last sync pulse, in the main loop: the positions of the streams
// at it go to the link that got the SYNC record. Called before the streams
// change, so the positions are of the streams as they were at the pulse.
static void bb3_streams_handle_pulse(void) {
    uint32_t seq = bb3_streams_pulse_seq;
    if (seq == bb3_streams_pulse_handled) {
        return;
    }
    uint32_t reading;
    float fraction;
    do {
        seq = bb3_streams_pulse_seq;
        reading = bb3_streams_pulse_reading;
        fraction = bb3_streams_pulse_fraction;
    } while (seq != bb3_streams_pulse_seq);
    bb3_streams_pulse_handled = seq;

    bb3_link_t *link = bb3_streams_sync_link;
    bb3_streams_sync_link = NULL;
    if (link) {
        link->stream_sync_seq = bb3_streams_sync_link_sync_seq;
        link->stream_sync_count = 0;
    }

    for (uint8_t i = 0; i < bb3_num_streams; i++) {
        bb3_stream_state_t *stream = &bb3_streams[i];
        bool started_after_pulse = stream->started_after_pulse;
        stream->started_after_pulse = false;
        if (!link) {
            // sync of the other modules
            continue;
        }

        bb3_stream_link_state_t *ls = &link->streams[i];
        ls->sync_valid = false;

        if (!stream->running || started_after_pulse) {
            continue;
        }

        ls->sync.field_index = stream->def.field_index;
        ls->sync.generation = stream->generation;
        ls->sync.reserved = 0;
        ls->sync.sample = reading - stream->first_reading;
        ls->sync.fraction = fraction;
        ls->sync_valid = true;
        link->stream_sync_count++;
    }

    if (link) {
        link->stream_sync_pending = link->stream_sync_count > 0;
    }
}

// Handles BB3_RECORD_TAG_ASSETS: BB3+ started, or started again, and asks for
// the streams it needs from the generation 1 on. The streams are stopped, and
// the link starts each one from the first FIELD_STREAM after this, also with
// the generation the stream had before.
static void bb3_streams_on_assets(bb3_link_t *link) {
    bb3_streams_handle_pulse();

    for (uint8_t i = 0; i < bb3_num_streams; i++) {
        bb3_stream_state_t *stream = &bb3_streams[i];
        stream->generation = 0;
        stream->running = false;
        stream->requested_period = 0;
        stream->first_sample = 0;
        link->streams[i].generation = 0;
        link->streams[i].sync_valid = false;
    }
    link->stream_sync_pending = false;
}

// Handles BB3_RECORD_TAG_FIELD_STREAM: BB3+ starts or stops a stream.
static void bb3_streams_on_stream_record(const uint8_t *value, uint32_t length) {
    bb3_field_stream_record_t record;
    if (length != sizeof(record)) {
        return;
    }

    bb3_streams_handle_pulse();

    memcpy(&record, value, sizeof(record));

    for (uint8_t i = 0; i < bb3_num_streams; i++) {
        bb3_stream_state_t *stream = &bb3_streams[i];
        if (stream->def.field_index != record.field_index) {
            continue;
        }

        // restart: the samples not sent yet are dropped, the links see the
        // new generation and start from the sample 0
        stream->generation = record.generation;
        stream->running = false;
        stream->first_sample = 0;

        if (!(record.period > 0) || !(bb3_streams_readings_per_second > 0)) {
            stream->requested_period = 0;
            return;
        }

        stream->requested_period = record.period;
        stream->running = true;
        stream->first_reading = bb3_streams_callbacks->get_readings_taken();
        stream->period = (float)(1.0 / bb3_streams_readings_per_second);
        stream->started_after_pulse = bb3_streams_pulse_seq != bb3_streams_pulse_handled;
        return;
    }
}

// Handles BB3_RECORD_TAG_SYNC received over the link: the next sync pulse
// belongs to it.
static void bb3_streams_on_sync_record(bb3_link_t *link, uint32_t sync_seq) {
    // the pulse of the previous SYNC is always before this one
    bb3_streams_handle_pulse();

    bb3_streams_sync_link = link;
    bb3_streams_sync_link_sync_seq = sync_seq;
}

// The sync pulse. It can run in an interrupt, so it only keeps the position.
static void bb3_streams_on_sync_pulse(void) {
    float fraction = 0;
    uint32_t reading = bb3_streams_callbacks->get_sync_position
        ? bb3_streams_callbacks->get_sync_position(&fraction)
        : bb3_streams_callbacks->get_readings_taken();
    bb3_streams_pulse_reading = reading;
    bb3_streams_pulse_fraction = fraction >= 0 && fraction < 1.0f ? fraction : 0;
    bb3_streams_pulse_seq++;
}

void bb3_streams_change_rate(double readings_per_second, uint32_t reading, bb3_sample_format_t raw_format) {
    // the positions at the pulse before the change are by the old rate
    bb3_streams_handle_pulse();

    bb3_streams_raw_format = raw_format;

    if (!(readings_per_second > 0)) {
        return;
    }
    bb3_streams_readings_per_second = readings_per_second;
    bb3_streams_rate_changes++;

    for (uint8_t i = 0; i < bb3_num_streams; i++) {
        bb3_stream_state_t *stream = &bb3_streams[i];
        if (stream->running) {
            // the samples continue from the reading at the new period, the
            // ones before it not sent yet are lost (bb3_streams_skip_lost)
            stream->first_sample = reading - stream->first_reading;
            stream->period = (float)(1.0 / readings_per_second);
        }
    }
}

// Moves the link past the samples that are lost. Returns true if it skipped
// samples. BB3+ sees the sample number jump. Samples are lost in two cases:
//
//   - they were taken before a rate change
//   - the link is too slow, and the module doesn't keep their readings any
//     more. The stream then continues 1/8 of the kept readings past the
//     oldest one, so they stay kept while the frame is built.
//
// The sample and reading numbers wrap around, and a stream runs for any time.
// So two numbers are compared only if they are close: the sample of the rate
// change only right after it, the reading of the link only to the readings
// kept.
static bool bb3_streams_skip_lost(bb3_link_t *link, uint8_t i) {
    bb3_stream_state_t *stream = &bb3_streams[i];
    bb3_stream_link_state_t *ls = &link->streams[i];

    if (ls->rate_changes != bb3_streams_rate_changes) {
        ls->rate_changes = bb3_streams_rate_changes;
        if ((int32_t)(ls->next_sample - stream->first_sample) < 0) {
            ls->next_sample = stream->first_sample;
            return true;
        }
    }

    uint32_t readings_taken = bb3_streams_callbacks->get_readings_taken();
    uint32_t kept = readings_taken - bb3_streams_callbacks->get_oldest_reading();
    uint32_t behind = readings_taken - stream->first_reading - ls->next_sample;
    // ahead: the first reading at a new rate is not taken yet, the link waits
    // for it
    uint32_t ahead = 0U - behind;
    if (behind <= kept || ahead <= kept) {
        return false;
    }
    ls->next_sample = readings_taken - kept + kept / 8 - stream->first_reading;
    return true;
}

// Moves the link past the next samples that have no conversion, e.g. of an
// input that is off, as far as the module knows their end. Returns how many of
// the available samples are left.
static uint32_t bb3_streams_skip_without_transform(bb3_link_t *link, uint8_t i, uint32_t available) {
    bb3_stream_state_t *stream = &bb3_streams[i];
    bb3_stream_link_state_t *ls = &link->streams[i];

    while (available > 0) {
        uint32_t reading = ls->next_sample + stream->first_reading;
        float offset;
        float scale;
        uint32_t end_reading;
        bool has_end = false;
        if (bb3_streams_callbacks->get_transform(stream->def.source, reading, &offset, &scale, &end_reading, &has_end) || !has_end) {
            break;
        }
        uint32_t count = end_reading - reading;
        if (count == 0) {
            break;
        }
        if (count > available) {
            count = available;
        }
        ls->next_sample += count;
        available -= count;
    }

    return available;
}

// Returns the number of samples of the stream not sent over the link yet.
// Moves the link past the samples that are lost or have no conversion.
static uint32_t bb3_streams_get_available(bb3_link_t *link, uint8_t i) {
    bb3_stream_state_t *stream = &bb3_streams[i];
    bb3_stream_link_state_t *ls = &link->streams[i];

    if (ls->generation != stream->generation) {
        // restarted: from the sample 0, or from the first one at the new rate
        // if the rate changed since
        ls->generation = stream->generation;
        ls->rate_changes = bb3_streams_rate_changes;
        ls->next_sample = stream->first_sample;
    }

    if (!stream->running) {
        return 0;
    }

    bb3_streams_skip_lost(link, i);

    uint32_t available = bb3_streams_callbacks->get_readings_taken() - stream->first_reading - ls->next_sample;
    if ((int32_t)available <= 0) {
        return 0;
    }
    if (stream->def.kind == BB3_STREAM_KIND_RAW) {
        return bb3_streams_skip_without_transform(link, i, available);
    }

    // bits that are not sampled at this rate: all the readings at once, not one by one
    uint32_t reading = ls->next_sample + stream->first_reading;
    int32_t raw;
    if (!bb3_streams_callbacks->get_raw(stream->def.source, reading, &raw) &&
        !bb3_streams_callbacks->get_raw(stream->def.source, reading + available - 1, &raw)
    ) {
        ls->next_sample += available;
        return 0;
    }
    return available;
}

// Puts one FIELD_SAMPLES record with samples of the stream, as many as fit
// before the position end of the frame:
//
//   RAW stream   the readings that have the transform of the first one
//   BITS stream  the pin states
//
// The record ends before a reading that is not valid. A sample that is not
// valid or has no transform is skipped: BB3+ sees it as lost. Nothing is put
// if samples were lost meanwhile (bb3_streams_skip_lost).
static void bb3_streams_put_chunk(bb3_link_t *link, uint8_t i, uint32_t available, bb3_writer_t *writer, uint32_t end) {
    if (bb3_streams_skip_lost(link, i)) {
        return;
    }

    bb3_stream_state_t *stream = &bb3_streams[i];
    bb3_stream_link_state_t *ls = &link->streams[i];
    uint8_t source = stream->def.source;
    uint32_t sample = ls->next_sample;
    uint32_t reading = sample + stream->first_reading;

    bb3_sample_format_t format;
    uint32_t sample_size;
    // the low bits of a reading that a 16-bit sample doesn't have
    uint32_t shift = 0;
    uint32_t header_size = BB3_RECORD_HEADER_SIZE + sizeof(bb3_field_samples_header_t);
    bb3_field_samples_transform_t transform = { .offset = 0, .scale = 1.0f };

    if (stream->def.kind == BB3_STREAM_KIND_BITS) {
        format = BB3_SAMPLE_FORMAT_UINT8;
        sample_size = 1;
    } else {
        uint32_t end_reading;
        bool has_end;
        if (!bb3_streams_callbacks->get_transform(source, reading, &transform.offset, &transform.scale, &end_reading, &has_end)) {
            ls->next_sample = sample + 1;
            return;
        }
        if (has_end && available > end_reading - reading) {
            // the readings with this transform
            available = end_reading - reading;
        }
        format = bb3_streams_raw_format;
        if (format == BB3_SAMPLE_FORMAT_INT16) {
            sample_size = 2;
            if (bb3_streams_raw_bits > 16) {
                shift = bb3_streams_raw_bits - 16U;
            }
        } else {
            sample_size = 3;
        }
        header_size += (uint32_t)sizeof(transform);
    }

    uint32_t pos = writer->pos;
    if (pos + header_size + sample_size > end) {
        return;
    }
    uint32_t count = (end - pos - header_size) / sample_size;
    if (count > available) {
        count = available;
    }
    // the count of the samples header is u16
    if (count > UINT16_MAX) {
        count = UINT16_MAX;
    }

    uint8_t *p = writer->buffer + pos + header_size;
    uint32_t n;
    for (n = 0; n < count; n++) {
        int32_t raw;
        if (!bb3_streams_callbacks->get_raw(source, reading + n, &raw)) {
            break;
        }
        if (format == BB3_SAMPLE_FORMAT_UINT8) {
            *p++ = (uint8_t)raw;
        } else if (format == BB3_SAMPLE_FORMAT_INT16) {
            // the top 16 bits of the reading, rounded
            int32_t value = shift ? (raw + (1 << (shift - 1))) >> shift : raw;
            if (value > INT16_MAX) {
                value = INT16_MAX;
            } else if (value < INT16_MIN) {
                value = INT16_MIN;
            }
            int16_t value16 = (int16_t)value;
            memcpy(p, &value16, sizeof(value16));
            p += sizeof(value16);
        } else {
            p[0] = (uint8_t)raw;
            p[1] = (uint8_t)(raw >> 8);
            p[2] = (uint8_t)(raw >> 16);
            p += 3;
        }
    }

    if (n == 0) {
        ls->next_sample = sample + 1;
        return;
    }

    // the record header, the samples header and the transform, before the
    // samples
    uint8_t *q = writer->buffer + pos;
    bb3_write_record_header(q, BB3_RECORD_TAG_FIELD_SAMPLES, (uint32_t)(p - q) - BB3_RECORD_HEADER_SIZE);
    q += BB3_RECORD_HEADER_SIZE;
    bb3_field_samples_header_t header = {
        .field_index = stream->def.field_index,
        .generation = stream->generation,
        .format = (uint8_t)format,
        .count = (uint16_t)n,
        .first_sample = sample,
        .period = stream->period
    };
    memcpy(q, &header, sizeof(header));
    q += sizeof(header);
    if (format != BB3_SAMPLE_FORMAT_UINT8) {
        // the scale is for the reading, a sample without its low bits is
        // that many times smaller
        transform.scale *= (float)(1U << shift);
        memcpy(q, &transform, sizeof(transform));
    }

    ls->next_sample = sample + n;
    writer->pos = (uint32_t)(p - writer->buffer);
}

// Puts FIELD_SYNC and FIELD_SAMPLES records with the samples not sent over the
// link yet, as many as fit in the rest of the frame.
static void bb3_streams_put_samples(bb3_link_t *link, bb3_writer_t *writer) {
    bb3_streams_handle_pulse();

    if (link->stream_sync_pending) {
        bb3_field_sync_header_t header = {
            .sync_seq = link->stream_sync_seq,
            .count = link->stream_sync_count
        };
        uint32_t length = (uint32_t)(sizeof(header) + header.count * sizeof(bb3_field_sync_entry_t));
        uint8_t *p = bb3_put_record_header(writer, BB3_RECORD_TAG_FIELD_SYNC, length);
        if (p) {
            memcpy(p, &header, sizeof(header));
            p += sizeof(header);

            for (uint8_t i = 0; i < bb3_num_streams; i++) {
                if (!link->streams[i].sync_valid) {
                    continue;
                }
                memcpy(p, &link->streams[i].sync, sizeof(bb3_field_sync_entry_t));
                p += sizeof(bb3_field_sync_entry_t);
            }

            link->stream_sync_pending = false;
        }
    }

    int num_with_samples = 0;
    for (uint8_t i = 0; i < bb3_num_streams; i++) {
        link->streams[i].available = bb3_streams_get_available(link, i);
        if (link->streams[i].available > 0) {
            num_with_samples++;
        }
    }

    // Each stream gets an equal part of the rest of the frame. The bits
    // streams (1 byte for a sample) go first, so the raw ones get what they
    // leave. A stream can need more than one record.
    for (int n = 0; n < 2 * bb3_num_streams && num_with_samples > 0; n++) {
        uint8_t i = (uint8_t)(n % bb3_num_streams);
        bb3_stream_link_state_t *ls = &link->streams[i];
        bool bits = bb3_streams[i].def.kind == BB3_STREAM_KIND_BITS;
        if (ls->available == 0 || bits != (n < bb3_num_streams)) {
            continue;
        }

        uint32_t end = writer->pos + (writer->size - writer->pos) / num_with_samples;
        num_with_samples--;

        while (ls->available > 0) {
            uint32_t next_sample = ls->next_sample;
            uint32_t pos = writer->pos;
            bb3_streams_put_chunk(link, i, ls->available, writer, end);
            if (writer->pos == pos) {
                if (ls->next_sample == next_sample) {
                    // no space
                    break;
                }
                // lost or invalid samples skipped
                ls->available = bb3_streams_get_available(link, i);
                continue;
            }
            ls->available -= ls->next_sample - next_sample;
        }
    }
}

// Measures the reading rate and puts BB3_RECORD_TAG_DIAG_READING_RATE in the
// frame, once the rate is measured.
static void bb3_streams_put_reading_rate(bb3_writer_t *writer) {
    uint32_t now = bb3_callbacks->tick_ms();
    uint32_t readings = bb3_streams_callbacks->get_readings_taken();
    if (!bb3_reading_rate_started) {
        bb3_reading_rate_started = true;
        bb3_reading_rate_tick = now;
        bb3_reading_rate_readings = readings;
    } else {
        uint32_t elapsed = now - bb3_reading_rate_tick;
        if (elapsed >= BB3_READING_RATE_PERIOD_MS) {
            bb3_reading_rate = (uint32_t)((uint64_t)(readings - bb3_reading_rate_readings) * 1000U / elapsed);
            bb3_reading_rate_measured = true;
            bb3_reading_rate_tick = now;
            bb3_reading_rate_readings = readings;
        }
    }

    if (bb3_reading_rate_measured) {
        bb3_put_record(writer, BB3_RECORD_TAG_DIAG_READING_RATE, &bb3_reading_rate, sizeof(bb3_reading_rate));
    }
}

static const bb3_streams_ops_t bb3_streams_ops_impl = {
    .on_assets = bb3_streams_on_assets,
    .on_stream_record = bb3_streams_on_stream_record,
    .on_sync_record = bb3_streams_on_sync_record,
    .on_changed = bb3_streams_on_changed,
    .on_sync_pulse = bb3_streams_on_sync_pulse,
    .put_reading_rate = bb3_streams_put_reading_rate,
    .put_samples = bb3_streams_put_samples,
};

void bb3_streams_init(
    bb3_stream_state_t *states,
    const bb3_stream_def_t *defs,
    uint8_t num_streams,
    const bb3_streams_callbacks_t *callbacks,
    double readings_per_second,
    uint8_t raw_bits,
    bb3_sample_format_t raw_format
) {
    bb3_streams_ops = NULL;
    bb3_streams_sync_link = NULL;
    bb3_streams_pulse_seq = 0;
    bb3_streams_pulse_handled = 0;
    bb3_streams_rate_changes = 0;
    bb3_reading_rate_started = false;
    bb3_reading_rate_measured = false;

    if (!states || !defs || num_streams == 0 || !callbacks) {
        bb3_streams = NULL;
        bb3_num_streams = 0;
        bb3_streams_callbacks = NULL;
        return;
    }

    memset(states, 0, num_streams * sizeof(states[0]));
    for (uint8_t i = 0; i < num_streams; i++) {
        states[i].def = defs[i];
    }
    bb3_streams = states;
    bb3_num_streams = num_streams;

    bb3_streams_callbacks = callbacks;
    bb3_streams_readings_per_second = readings_per_second;
    bb3_streams_raw_bits = raw_bits;
    bb3_streams_raw_format = raw_format;
    bb3_streams_ops = &bb3_streams_ops_impl;
}

////////////////////////////////////////////////////////////////////////////////
// Traces

// The last capture: its traces (the module keeps the points), its number and
// its generation, incremented by each bb3_traces_send (0: no capture yet). A
// link sends the capture again when its generation is not the link's.
static bb3_trace_t bb3_traces[BB3_MAX_TRACES];
static uint8_t bb3_traces_count;
static uint32_t bb3_traces_capture;
static uint32_t bb3_traces_generation;
// No link has sent the whole capture yet.
static bool bb3_traces_pending;

static void bb3_put_traces(bb3_writer_t *writer, bb3_link_t *link);

bool bb3_traces_send(uint32_t capture, const bb3_trace_t *traces, uint8_t count) {
    if (count > BB3_MAX_TRACES) {
        return false;
    }
    // the frames reach the traces from now on, see bb3_traces_put
    bb3_traces_put = bb3_put_traces;
    if (count > 0) {
        memcpy(bb3_traces, traces, count * sizeof(bb3_trace_t));
    }
    bb3_traces_count = count;
    bb3_traces_capture = capture;
    if (++bb3_traces_generation == 0) {
        bb3_traces_generation = 1;
    }
    bb3_traces_pending = true;
    return true;
}

bool bb3_traces_is_sending(void) {
    return bb3_traces_pending;
}

// Puts TRACE_DATA records with the points of the capture not sent over the
// link yet, as many as fit in the frame. The last record of the capture has
// BB3_TRACE_FLAG_LAST.
static void bb3_put_traces(bb3_writer_t *writer, bb3_link_t *link) {
    if (bb3_traces_generation == 0) {
        return;
    }

    // a new capture, or the capture again (after the assets): from the
    // beginning
    if (link->trace_generation != bb3_traces_generation) {
        link->trace_generation = bb3_traces_generation;
        link->trace_index = 0;
        link->trace_point = 0;
        link->trace_done = false;
    }

    while (!link->trace_done) {
        if (link->trace_index >= bb3_traces_count) {
            // a capture without traces has nothing to send
            link->trace_done = true;
            break;
        }

        const bb3_trace_t *trace = &bb3_traces[link->trace_index];
        uint16_t num_points = trace->num_points;

        uint32_t header_size = BB3_RECORD_HEADER_SIZE + (uint32_t)sizeof(bb3_trace_data_header_t);
        if (writer->pos + header_size > writer->size) {
            return;
        }
        uint32_t room = (writer->size - writer->pos - header_size) / (2 * sizeof(int16_t));

        uint32_t count = (uint32_t)(num_points - link->trace_point);
        if (count > room) {
            count = room;
        }
        // a record without points only for a trace without points
        if (count == 0 && num_points > 0) {
            return;
        }

        bool trace_end = link->trace_point + count == num_points;
        bool last = trace_end && link->trace_index + 1 == bb3_traces_count;

        bb3_trace_data_header_t header;
        header.field_index = trace->field_index;
        header.format = BB3_TRACE_FORMAT_MIN_MAX_I16;
        header.flags = last ? BB3_TRACE_FLAG_LAST : 0;
        header.capture = bb3_traces_capture;
        header.num_points = num_points;
        header.first_point = link->trace_point;
        header.count = (uint16_t)count;
        header.reserved = 0;

        uint32_t points_size = count * 2 * (uint32_t)sizeof(int16_t);
        uint8_t *p = bb3_put_record_header(writer, BB3_RECORD_TAG_TRACE_DATA, (uint32_t)sizeof(header) + points_size);
        memcpy(p, &header, sizeof(header));
        if (count > 0) {
            memcpy(p + sizeof(header), trace->points + 2 * (uint32_t)link->trace_point, points_size);
        }

        if (trace_end) {
            link->trace_index++;
            link->trace_point = 0;
            if (last) {
                link->trace_done = true;
            }
        } else {
            link->trace_point = (uint16_t)(link->trace_point + count);
        }
    }

    if (link->trace_done && link->trace_generation == bb3_traces_generation) {
        bb3_traces_pending = false;
    }
}

////////////////////////////////////////////////////////////////////////////////
// Links and frames

// Checks BB3_MIN_FRAME_SIZE at compile time: the first frame of the assets
// has the firmware info and a chunk with at least a byte of the assets
// (bb3_put_assets).
typedef char bb3_min_frame_size_check[
    BB3_MIN_FRAME_SIZE > 2 * BB3_RECORD_HEADER_SIZE + sizeof(bb3_firmware_info_t) + sizeof(bb3_assets_chunk_header_t) ? 1 : -1
];

// Makes the link send all the fields again.
static void bb3_link_resend_fields(bb3_link_t *link) {
    if (link->field_versions && link->field_versions_count > 0) {
        memset(link->field_versions, 0, link->field_versions_count * sizeof(link->field_versions[0]));
    }
}

void bb3_link_init(
    bb3_link_t *link,
    uint8_t *field_versions,
    uint16_t num_fields,
    bb3_stream_link_state_t *streams,
    uint8_t max_streams
) {
    memset(link, 0, sizeof(*link));
    link->field_versions = field_versions;
    link->field_versions_count = field_versions ? num_fields : 0;
    link->streams = streams;
    link->streams_count = streams ? max_streams : 0;

    bb3_link_resend_fields(link);
    if (link->streams && link->streams_count > 0) {
        memset(link->streams, 0, link->streams_count * sizeof(link->streams[0]));
    }
}

// Returns true if the runtime is initialized and the link has room for all
// the fields and all the streams of the module (bb3_link_init). Nothing goes
// over another link: BB3+ then doesn't start the module ("Start failed"), and
// doesn't show a module whose fields never change.
static bool bb3_link_is_ready(const bb3_link_t *link) {
    return bb3_initialized && link->field_versions_count >= bb3_num_fields && link->streams_count >= bb3_num_streams;
}

// Handles BB3_RECORD_TAG_ASSETS: BB3+ started, or started again. The assets go
// over this link from the next frame on, from the beginning even if they are
// being sent, and then all the fields again.
static void bb3_link_on_assets(bb3_link_t *link) {
    link->assets_sending = true;
    link->assets_pos = 0;
    bb3_link_resend_fields(link);
    // BB3+ dropped the traces: the last capture again
    link->trace_generation = 0;
}

// Handles BB3_RECORD_TAG_SYNC. The records received before it are processed,
// so SYNC_ACK goes in the next frame. BB3+ makes the sync pulse after it.
static void bb3_link_on_sync(bb3_link_t *link, const uint8_t *value, uint32_t length) {
    if (length != sizeof(uint32_t)) {
        return;
    }
    memcpy(&link->sync_seq, value, sizeof(uint32_t));
    link->sync_ack_pending = true;
    // the sync actions requested before take the next pulse
    bb3_sync_records = bb3_sync_records + 1;
    if (bb3_streams_ops) {
        // the streams take their positions at the pulse
        bb3_streams_ops->on_sync_record(link, link->sync_seq);
    }
}

// Handles BB3_RECORD_TAG_ACTION.
static void bb3_on_action(const uint8_t *value, uint32_t length) {
    if (length == BB3_ACTION_RECORD_SIZE && bb3_callbacks->on_action) {
        uint16_t action;
        int32_t index;
        memcpy(&action, value, sizeof(uint16_t));
        memcpy(&index, value + sizeof(uint16_t), sizeof(int32_t));
        bb3_callbacks->on_action(action, index);
    }
}

void bb3_link_on_frame_received(bb3_link_t *link, const uint8_t *frame, uint32_t frame_size) {
    if (!bb3_link_is_ready(link)) {
        return;
    }

    bb3_host_link = link;

    const bb3_callbacks_t *cb = bb3_callbacks;
    bool streams_changed = false;

    uint32_t pos = 0;
    while (pos + BB3_RECORD_HEADER_SIZE <= frame_size) {
        uint16_t tag;
        uint32_t length;
        memcpy(&tag, frame + pos, sizeof(tag));
        memcpy(&length, frame + pos + sizeof(tag), sizeof(length));

        if (tag == BB3_RECORD_TAG_NONE) {
            break;
        }

        pos += BB3_RECORD_HEADER_SIZE;

        if (length > frame_size - pos) {
            break;
        }

        const uint8_t *value = frame + pos;

        if (tag >= BB3_RECORD_TAG_MODULE_FIELD_START && tag < BB3_RECORD_TAG_MODULE_FIELD_START + bb3_num_fields) {
            bb3_on_module_field((uint16_t)(tag - BB3_RECORD_TAG_MODULE_FIELD_START), value, length);
        } else {
            switch (tag) {
            case BB3_RECORD_TAG_SCPI_REQUEST:
                bb3_scpi_on_request(link, value, length);
                break;
            case BB3_RECORD_TAG_ASSETS:
                bb3_link_on_assets(link);
                if (bb3_streams_ops) {
                    bb3_streams_ops->on_assets(link);
                    streams_changed = true;
                }
                break;
            case BB3_RECORD_TAG_SYNC:
                bb3_link_on_sync(link, value, length);
                break;
            case BB3_RECORD_TAG_FIELD_STREAM:
                if (bb3_streams_ops) {
                    bb3_streams_ops->on_stream_record(value, length);
                    streams_changed = true;
                }
                break;
            case BB3_RECORD_TAG_INHIBIT:
                if (length == sizeof(uint8_t) && cb->on_inhibit) {
                    cb->on_inhibit(value[0] != 0);
                }
                break;
            case BB3_RECORD_TAG_ALL_OUTPUTS_OFF:
                if (cb->on_all_outputs_off) {
                    cb->on_all_outputs_off();
                }
                break;
            case BB3_RECORD_TAG_ACTION:
                bb3_on_action(value, length);
                break;
            case BB3_RECORD_TAG_DATETIME:
                bb3_on_datetime(value, length);
                break;
            case BB3_RECORD_TAG_COUPLING:
                if (bb3_on_coupling(value, length)) {
                    link->coupling_ack_pending = true;
                }
                break;
            }
        }

        pos += length;
    }

    if (streams_changed && bb3_streams_ops) {
        bb3_streams_ops->on_changed();
    }
}

// Puts the next chunk of the assets in the frame: an ASSETS record with
// bb3_assets_chunk_header_t and as much of the assets as fits. The first frame
// starts with the firmware info: a frame of BB3_MIN_FRAME_SIZE bytes has room
// for it and a chunk. The frames with the assets have nothing else.
static void bb3_put_assets(bb3_writer_t *writer, bb3_link_t *link) {
    if (link->assets_pos == 0) {
        bb3_put_record(writer, BB3_RECORD_TAG_FIRMWARE_INFO, bb3_firmware_info, sizeof(*bb3_firmware_info));
    }

    bb3_assets_chunk_header_t header;
    header.total_length = bb3_assets_size;
    header.offset = link->assets_pos;

    uint32_t n = bb3_assets_size - link->assets_pos;
    uint32_t room = writer->size - writer->pos - BB3_RECORD_HEADER_SIZE - (uint32_t)sizeof(header);
    if (n > room) {
        n = room;
    }

    uint8_t *p = bb3_put_record_header(writer, BB3_RECORD_TAG_ASSETS, (uint32_t)sizeof(header) + n);
    memcpy(p, &header, sizeof(header));
    memcpy(p + sizeof(header), bb3_assets + link->assets_pos, n);
    link->assets_pos += n;

    if (link->assets_pos == bb3_assets_size) {
        link->assets_sending = false;
    }
}

uint32_t bb3_link_build_frame(bb3_link_t *link, uint8_t *frame, uint32_t frame_size) {
    if (!bb3_link_is_ready(link) || frame_size < BB3_MIN_FRAME_SIZE) {
        return 0;
    }

    bb3_writer_t writer = { frame, frame_size, 0 };

    // the first record, so it always fits, after the frames with the assets
    // (they contain nothing else)
    if (link->sync_ack_pending && !link->assets_sending) {
        bb3_put_record(&writer, BB3_RECORD_TAG_SYNC_ACK, &link->sync_seq, sizeof(link->sync_seq));
        link->sync_ack_pending = false;
    }

    if (link->assets_sending) {
        bb3_put_assets(&writer, link);
        return writer.pos;
    }

    // the SCPI response first: the module fields are sent in every frame
    // anyway
    bb3_scpi_put_response(&writer, link);

    // stays requested until it fits in a frame of the link BB3+ uses
    if (bb3_sync_requested && link == bb3_host_link && bb3_put_record(&writer, BB3_RECORD_TAG_SYNC_REQUEST, NULL, 0)) {
        bb3_sync_requested = false;
    }

    if (link->coupling_ack_pending) {
        uint8_t role = (uint8_t)bb3_coupling_role;
        if (bb3_put_record(&writer, BB3_RECORD_TAG_COUPLING_ACK, &role, sizeof(role))) {
            link->coupling_ack_pending = false;
        }
    }

    if (bb3_streams_ops) {
        bb3_streams_ops->put_reading_rate(&writer);
    }

    bb3_put_module_fields(&writer, link);

    // a capture takes a few frames, the samples wait
    if (bb3_traces_put) {
        bb3_traces_put(&writer, link);
    }

    if (bb3_streams_ops) {
        // the samples fill the rest of the frame, the others are sent in the
        // next frames
        bb3_streams_ops->put_samples(link, &writer);
    }

    return writer.pos;
}

// Returns true if the configuration has all that the runtime needs, see
// bb3_init in bb3-module.h.
static bool bb3_config_is_valid(const bb3_config_t *config) {
    if (!config->callbacks || !config->callbacks->tick_ms) {
        return false;
    }
    if (!config->firmware_info || !config->assets || config->assets_size == 0) {
        return false;
    }
    if (config->num_fields > 0 &&
        (!config->fields || !config->fields_last || !config->field_defs || !config->field_versions || !config->field_update_ms)) {
        return false;
    }
    if (config->num_channels > 0 && (!config->channel_types || !config->status_channels)) {
        return false;
    }
    if (config->status_event_queue_size > 0 && !config->status_events) {
        return false;
    }
    return config->scpi_request && config->scpi_response &&
        config->scpi_max_message_size >= BB3_SCPI_RUNTIME_MESSAGE_SIZE(config->num_channels);
}

bool bb3_init(const bb3_config_t *config) {
    bb3_initialized = bb3_config_is_valid(config);
    if (!bb3_initialized) {
        return false;
    }

    bb3_callbacks = config->callbacks;
    bb3_firmware_info = config->firmware_info;
    bb3_assets = config->assets;
    bb3_assets_size = config->assets_size;

    bb3_fields = (uint8_t *)config->fields;
    bb3_last_fields = (uint8_t *)config->fields_last;
    bb3_field_defs = config->field_defs;
    bb3_field_versions = config->field_versions;
    bb3_field_update_ms = config->field_update_ms;
    bb3_num_fields = config->num_fields;
    bb3_fields_scan_period_ms = config->fields_scan_period_ms;
    bb3_fields_scanned = false;
    bb3_fields_scan_ms = 0;
    if (bb3_num_fields > 0) {
        memset(bb3_field_versions, 0, bb3_num_fields * sizeof(bb3_field_versions[0]));
        memset(bb3_field_update_ms, 0, bb3_num_fields * sizeof(bb3_field_update_ms[0]));
    }

    bb3_sync_requested = false;
    bb3_host_link = NULL;
    bb3_sync_records = 0;
    bb3_sync_pulse_records = 0;
    bb3_datetime_received = false;
    bb3_datetime_value = 0;
    bb3_datetime_tick = 0;
    bb3_coupling_role = BB3_COUPLING_ROLE_NONE;
    bb3_coupling_type = BB3_COUPLING_TYPE_NONE;

    bb3_channel_types = config->channel_types;
    bb3_num_channels = config->num_channels;
    bb3_channel_status = config->status_channels;
    if (bb3_num_channels > 0) {
        memset(bb3_channel_status, 0, bb3_num_channels * sizeof(bb3_channel_status[0]));
    }
    bb3_status_ques_changed = false;
    bb3_status_oper_changed = false;
    bb3_status_events = config->status_events;
    bb3_status_event_queue_size = config->status_event_queue_size;
    bb3_status_events_head = 0;
    bb3_status_events_count = 0;

    bb3_scpi_dispatch = config->scpi_dispatch;
    bb3_scpi_request = config->scpi_request;
    bb3_scpi_response = config->scpi_response;
    bb3_scpi_max_message_size = config->scpi_max_message_size;
    bb3_scpi_state = BB3_SCPI_STATE_IDLE;
    bb3_scpi_link = NULL;

    // nothing is sent until the next bb3_traces_send
    bb3_traces_put = NULL;

    return true;
}

void bb3_tick(void) {
    bb3_trigger_tick();
    bb3_scpi_poll();
}

////////////////////////////////////////////////////////////////////////////////
// USB CDC and CRC-16, see "USB CDC" in docs/module_protocol.md

static const uint16_t bb3_crc16_table[256] = {
    0x0000, 0x1021, 0x2042, 0x3063, 0x4084, 0x50A5, 0x60C6, 0x70E7,
    0x8108, 0x9129, 0xA14A, 0xB16B, 0xC18C, 0xD1AD, 0xE1CE, 0xF1EF,
    0x1231, 0x0210, 0x3273, 0x2252, 0x52B5, 0x4294, 0x72F7, 0x62D6,
    0x9339, 0x8318, 0xB37B, 0xA35A, 0xD3BD, 0xC39C, 0xF3FF, 0xE3DE,
    0x2462, 0x3443, 0x0420, 0x1401, 0x64E6, 0x74C7, 0x44A4, 0x5485,
    0xA56A, 0xB54B, 0x8528, 0x9509, 0xE5EE, 0xF5CF, 0xC5AC, 0xD58D,
    0x3653, 0x2672, 0x1611, 0x0630, 0x76D7, 0x66F6, 0x5695, 0x46B4,
    0xB75B, 0xA77A, 0x9719, 0x8738, 0xF7DF, 0xE7FE, 0xD79D, 0xC7BC,
    0x48C4, 0x58E5, 0x6886, 0x78A7, 0x0840, 0x1861, 0x2802, 0x3823,
    0xC9CC, 0xD9ED, 0xE98E, 0xF9AF, 0x8948, 0x9969, 0xA90A, 0xB92B,
    0x5AF5, 0x4AD4, 0x7AB7, 0x6A96, 0x1A71, 0x0A50, 0x3A33, 0x2A12,
    0xDBFD, 0xCBDC, 0xFBBF, 0xEB9E, 0x9B79, 0x8B58, 0xBB3B, 0xAB1A,
    0x6CA6, 0x7C87, 0x4CE4, 0x5CC5, 0x2C22, 0x3C03, 0x0C60, 0x1C41,
    0xEDAE, 0xFD8F, 0xCDEC, 0xDDCD, 0xAD2A, 0xBD0B, 0x8D68, 0x9D49,
    0x7E97, 0x6EB6, 0x5ED5, 0x4EF4, 0x3E13, 0x2E32, 0x1E51, 0x0E70,
    0xFF9F, 0xEFBE, 0xDFDD, 0xCFFC, 0xBF1B, 0xAF3A, 0x9F59, 0x8F78,
    0x9188, 0x81A9, 0xB1CA, 0xA1EB, 0xD10C, 0xC12D, 0xF14E, 0xE16F,
    0x1080, 0x00A1, 0x30C2, 0x20E3, 0x5004, 0x4025, 0x7046, 0x6067,
    0x83B9, 0x9398, 0xA3FB, 0xB3DA, 0xC33D, 0xD31C, 0xE37F, 0xF35E,
    0x02B1, 0x1290, 0x22F3, 0x32D2, 0x4235, 0x5214, 0x6277, 0x7256,
    0xB5EA, 0xA5CB, 0x95A8, 0x8589, 0xF56E, 0xE54F, 0xD52C, 0xC50D,
    0x34E2, 0x24C3, 0x14A0, 0x0481, 0x7466, 0x6447, 0x5424, 0x4405,
    0xA7DB, 0xB7FA, 0x8799, 0x97B8, 0xE75F, 0xF77E, 0xC71D, 0xD73C,
    0x26D3, 0x36F2, 0x0691, 0x16B0, 0x6657, 0x7676, 0x4615, 0x5634,
    0xD94C, 0xC96D, 0xF90E, 0xE92F, 0x99C8, 0x89E9, 0xB98A, 0xA9AB,
    0x5844, 0x4865, 0x7806, 0x6827, 0x18C0, 0x08E1, 0x3882, 0x28A3,
    0xCB7D, 0xDB5C, 0xEB3F, 0xFB1E, 0x8BF9, 0x9BD8, 0xABBB, 0xBB9A,
    0x4A75, 0x5A54, 0x6A37, 0x7A16, 0x0AF1, 0x1AD0, 0x2AB3, 0x3A92,
    0xFD2E, 0xED0F, 0xDD6C, 0xCD4D, 0xBDAA, 0xAD8B, 0x9DE8, 0x8DC9,
    0x7C26, 0x6C07, 0x5C64, 0x4C45, 0x3CA2, 0x2C83, 0x1CE0, 0x0CC1,
    0xEF1F, 0xFF3E, 0xCF5D, 0xDF7C, 0xAF9B, 0xBFBA, 0x8FD9, 0x9FF8,
    0x6E17, 0x7E36, 0x4E55, 0x5E74, 0x2E93, 0x3EB2, 0x0ED1, 0x1EF0,
};

uint16_t bb3_crc16(uint16_t crc, const void *data, uint32_t length) {
    const uint8_t *p = (const uint8_t *)data;
    while (length--) {
        crc = (uint16_t)((crc << 8) ^ bb3_crc16_table[(uint8_t)((crc >> 8) ^ *p++)]);
    }
    return crc;
}

uint32_t bb3_usb_wrap(uint8_t *frame, uint32_t length) {
    frame[0] = BB3_USB_SOF_0;
    frame[1] = BB3_USB_SOF_1;
    memcpy(frame + 2, &length, sizeof(length));
    uint16_t crc = bb3_crc16(BB3_CRC16_INIT, frame + 2, sizeof(length) + length);
    memcpy(frame + BB3_USB_HEADER_SIZE + length, &crc, sizeof(crc));
    return BB3_USB_HEADER_SIZE + length + BB3_USB_CRC_SIZE;
}

// The values of bb3_usb_receiver_t.state.
enum {
    BB3_USB_RX_SOF_0,
    BB3_USB_RX_SOF_1,
    BB3_USB_RX_LENGTH,
    BB3_USB_RX_PAYLOAD,
    BB3_USB_RX_CRC
};

void bb3_usb_receiver_init(bb3_usb_receiver_t *receiver, uint8_t *buffer, uint32_t size) {
    memset(receiver, 0, sizeof(*receiver));
    receiver->payload = buffer;
    receiver->payload_size = size;
    receiver->state = BB3_USB_RX_SOF_0;
}

uint32_t bb3_usb_receive(bb3_usb_receiver_t *receiver, bb3_link_t *link, const uint8_t *data, uint32_t length) {
    bb3_usb_receiver_t *rx = receiver;
    uint32_t frames = 0;

    for (uint32_t i = 0; i < length; i++) {
        uint8_t byte = data[i];

        switch (rx->state) {
        case BB3_USB_RX_SOF_0:
            if (byte == BB3_USB_SOF_0) {
                rx->state = BB3_USB_RX_SOF_1;
            }
            break;

        case BB3_USB_RX_SOF_1:
            if (byte == BB3_USB_SOF_1) {
                rx->state = BB3_USB_RX_LENGTH;
                rx->count = 0;
                rx->length = 0;
                rx->crc = BB3_CRC16_INIT;
            } else if (byte != BB3_USB_SOF_0) {
                rx->state = BB3_USB_RX_SOF_0;
            }
            break;

        case BB3_USB_RX_LENGTH:
            rx->crc = bb3_crc16(rx->crc, &byte, 1);
            rx->length |= (uint32_t)byte << (8 * rx->count);
            if (++rx->count == sizeof(uint32_t)) {
                rx->count = 0;
                rx->received_crc = 0;
                if (rx->length > rx->payload_size) {
                    rx->state = BB3_USB_RX_SOF_0;
                } else {
                    rx->state = rx->length == 0 ? BB3_USB_RX_CRC : BB3_USB_RX_PAYLOAD;
                }
            }
            break;

        case BB3_USB_RX_PAYLOAD: {
            // the rest of the payload in these bytes, at once
            uint32_t n = rx->length - rx->count;
            if (n > length - i) {
                n = length - i;
            }
            memcpy(rx->payload + rx->count, data + i, n);
            rx->crc = bb3_crc16(rx->crc, data + i, n);
            rx->count += n;
            i += n - 1;
            if (rx->count == rx->length) {
                rx->count = 0;
                rx->state = BB3_USB_RX_CRC;
            }
            break;
        }

        case BB3_USB_RX_CRC:
            rx->received_crc |= (uint16_t)(byte << (8 * rx->count));
            if (++rx->count == BB3_USB_CRC_SIZE) {
                if (rx->received_crc == rx->crc) {
                    bb3_link_on_frame_received(link, rx->payload, rx->length);
                    frames++;
                }
                rx->state = BB3_USB_RX_SOF_0;
            }
            break;
        }
    }

    return frames;
}

////////////////////////////////////////////////////////////////////////////////
// Text of a number

// Writes nan, inf or -inf as printf does. Returns false for a finite value.
static bool bb3_format_special(char *buffer, size_t size, float value) {
    if (isnan(value)) {
        snprintf(buffer, size, "nan");
    } else if (isinf(value)) {
        snprintf(buffer, size, value < 0 ? "-inf" : "inf");
    } else {
        return false;
    }
    return true;
}

// Float arithmetic only: the double arithmetic of the soft float library
// takes more flash than some modules have.
void bb3_format_g(char *buffer, size_t size, float value) {
    if (bb3_format_special(buffer, size, value)) {
        return;
    }

    if (value == 0) {
        snprintf(buffer, size, "0");
        return;
    }

    const char *sign = value < 0 ? "-" : "";
    float v = fabsf(value);

    // 6 significant digits: digits is d.ddddd * 10^exponent
    int exponent = 0;
    while (v >= 10.0f) {
        v /= 10.0f;
        exponent++;
    }
    while (v < 1.0f) {
        v *= 10.0f;
        exponent--;
    }
    uint32_t digits = (uint32_t)(v * 100000.0f + 0.5f);
    if (digits >= 1000000) {
        digits /= 10;
        exponent++;
    }

    if (exponent < -4 || exponent >= 6) {
        // d.ddddde+XX, without the trailing zeros
        char mantissa[16];
        snprintf(mantissa, sizeof(mantissa), "%06lu", (unsigned long)digits);
        int n = 6;
        while (n > 1 && mantissa[n - 1] == '0') {
            n--;
        }
        mantissa[n] = 0;
        snprintf(buffer, size, "%s%c%s%se%c%02d", sign, mantissa[0], n > 1 ? "." : "", mantissa + 1,
            exponent < 0 ? '-' : '+', exponent < 0 ? -exponent : exponent);
        return;
    }

    int decimals = 5 - exponent;
    uint32_t divisor = 1;
    for (int i = 0; i < decimals; i++) {
        divisor *= 10;
    }
    uint32_t integer = digits / divisor;
    uint32_t fraction = digits % divisor;

    if (decimals == 0 || fraction == 0) {
        snprintf(buffer, size, "%s%lu", sign, (unsigned long)integer);
        return;
    }

    // without the trailing zeros
    char fraction_text[16];
    snprintf(fraction_text, sizeof(fraction_text), "%0*lu", decimals, (unsigned long)fraction);
    int n = decimals;
    while (n > 0 && fraction_text[n - 1] == '0') {
        n--;
    }
    fraction_text[n] = 0;
    snprintf(buffer, size, "%s%lu.%s", sign, (unsigned long)integer, fraction_text);
}

// Writes the exact decimal value of the float, rounded half up to 6
// decimals. Integer arithmetic only: the float is m * 2^e with m < 2^24, so
// m * 10^6 fits in 64 bits.
void bb3_format_f(char *buffer, size_t size, float value) {
    if (bb3_format_special(buffer, size, value)) {
        return;
    }

    float v = fabsf(value);
    if (v >= 4294967296.0f) {
        bb3_format_g(buffer, size, value);
        return;
    }

    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    uint32_t biased_exponent = (bits >> 23) & 0xFF;
    uint64_t mantissa = bits & 0x7FFFFF;
    if (biased_exponent != 0) {
        mantissa |= 0x800000;
    } else {
        biased_exponent = 1; // subnormal
    }
    int exponent = (int)biased_exponent - 127 - 23; // v = mantissa * 2^exponent

    uint64_t x = mantissa * 1000000ULL; // < 2^44
    uint64_t scaled; // v * 10^6, rounded half up
    if (exponent >= 0) {
        scaled = x << exponent; // v < 2^32, so exponent <= 8
    } else if (exponent > -64) {
        int shift = -exponent;
        scaled = (x + (1ULL << (shift - 1))) >> shift;
    } else {
        scaled = 0;
    }

    snprintf(buffer, size, "%s%lu.%06lu", value < 0 ? "-" : "",
        (unsigned long)(scaled / 1000000), (unsigned long)(scaled % 1000000));
}
