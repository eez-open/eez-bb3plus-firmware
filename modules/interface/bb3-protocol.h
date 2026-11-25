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

// The protocol between BB3+ and its modules: the description of a firmware,
// the records of the frames and the values of the SCPI commands BB3+ uses.
// BB3+ and the module runtime (bb3-module.h) include this file.
// docs/module_protocol.md describes the protocol.

#ifndef BB3_PROTOCOL_H
#define BB3_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>

// Checks at compile time that a layout on the wire has the size the protocol
// gives it: the array has the size -1 if not. A typedef and not
// _Static_assert: this file needs no more than C99.
#define BB3_CHECK_WIRE_SIZE(type, size) typedef char type##_wire_size_check[sizeof(type) == (size) ? 1 : -1]

////////////////////////////////////////////////////////////////////////////////
// Firmware info

// The description of a firmware, stored in its image. BB3+ reads it twice:
//
//   - in a firmware file, found by the magic: BB3+ refuses to upload the
//     firmware of another module
//   - from the module, before its assets (BB3_RECORD_TAG_FIRMWARE_INFO): BB3+
//     uses the assets only if it knows their layout (metadata_version)
//
// Never change the layout, only add members at the end: every BB3+ has to
// read it. A module defines it with BB3_FIRMWARE_INFO_INIT() (bb3-module.h).
// The SYSMCU firmware has its own.
#define BB3_FIRMWARE_INFO_MAGIC_SIZE 16
#define BB3_FIRMWARE_INFO_MAGIC \
    { 0x42, 0x42, 0x33, 0x2B, 0x46, 0x57, 0x49, 0x4E, 0x46, 0x4F, 0xE7, 0x2C, 0x91, 0x5A, 0x0D, 0x01 }

#define BB3_FIRMWARE_TARGET_MODULE 1
#define BB3_FIRMWARE_TARGET_SYSMCU 2

#define BB3_FIRMWARE_INFO_NAME_SIZE  24
#define BB3_FIRMWARE_INFO_BUILD_SIZE 32

typedef struct {
    uint8_t magic[BB3_FIRMWARE_INFO_MAGIC_SIZE]; // BB3_FIRMWARE_INFO_MAGIC
    uint16_t size;                               // of this structure
    uint8_t target;                              // BB3_FIRMWARE_TARGET_...
    uint8_t reserved;
    uint16_t module_type;      // 0xFFFF for SYSMCU
    uint16_t module_revision;  // 0xFFFF for SYSMCU
    uint16_t firmware_version; // (major << 8) | minor
    uint16_t metadata_version; // the layout of the assets, 0 for SYSMCU
    char name[BB3_FIRMWARE_INFO_NAME_SIZE];   // zero terminated
    char brand[BB3_FIRMWARE_INFO_NAME_SIZE];  // zero terminated
    char build[BB3_FIRMWARE_INFO_BUILD_SIZE]; // zero terminated: the commit, or the date and time of the build
} bb3_firmware_info_t;

////////////////////////////////////////////////////////////////////////////////
// Records

// A frame is a sequence of records. A record is a u16 tag, a u32 length and
// the value, little endian. BB3_RECORD_TAG_NONE or the end of the frame ends
// the sequence. "Records" in docs/module_protocol.md has the values that are
// not described here.
//
// The fixed parts of the values are structs (bb3_scpi_chunk_header_t, ...).
// Each member is at an offset that is a multiple of its size, so a struct has
// no padding and is the layout on the wire for a little endian CPU, as BB3+
// and the modules are. A value can start at any byte of a frame: copy it into
// a struct with memcpy, don't cast the pointer.
#define BB3_RECORD_HEADER_SIZE (sizeof(uint16_t) + sizeof(uint32_t))

#define BB3_RECORD_TAG_NONE            0
#define BB3_RECORD_TAG_ASSETS          1  // blob
#define BB3_RECORD_TAG_SYNC            2  // u32 sequence number
#define BB3_RECORD_TAG_SYNC_ACK        3  // u32 sequence number from SYNC
#define BB3_RECORD_TAG_SCPI_REQUEST    4
#define BB3_RECORD_TAG_SCPI_RESPONSE   5
#define BB3_RECORD_TAG_SYNC_REQUEST    13 // no value, the module asks for a sync
#define BB3_RECORD_TAG_INHIBIT         14 // u8, 1 - inhibited
#define BB3_RECORD_TAG_ALL_OUTPUTS_OFF 15 // no value
#define BB3_RECORD_TAG_FIELD_STREAM    16
#define BB3_RECORD_TAG_FIELD_SAMPLES   17
#define BB3_RECORD_TAG_FIELD_SYNC      18
#define BB3_RECORD_TAG_DATETIME        19 // u32, BB3+ local time, seconds since 1970-01-01
#define BB3_RECORD_TAG_COUPLING        20 // u8 bb3_coupling_role_t, u8 bb3_coupling_type_t
#define BB3_RECORD_TAG_COUPLING_ACK    21 // u8 bb3_coupling_role_t, the role the module took
#define BB3_RECORD_TAG_FIRMWARE_INFO   22 // bb3_firmware_info_t, before the assets
#define BB3_RECORD_TAG_ACTION          23 // u16 action id, i32 index: a module action (on_action in bb3-module.h)

// The length of the value of BB3_RECORD_TAG_ACTION.
#define BB3_ACTION_RECORD_SIZE 6

// u32, the readings per second the runtime measured. A module with streams
// sends it, BB3+ shows it on its debug page.
#define BB3_RECORD_TAG_DIAG_READING_RATE 10000

// The record with the value of a module field has the tag
// BB3_RECORD_TAG_MODULE_FIELD_START + the index of the field.
#define BB3_RECORD_TAG_MODULE_FIELD_START 50000
#define BB3_RECORD_TAG_MODULE_FIELD(index) ((uint16_t)(BB3_RECORD_TAG_MODULE_FIELD_START + (index)))

////////////////////////////////////////////////////////////////////////////////
// Module fields

// The type of a field. The values are those of valueType in the module
// metadata.
typedef enum {
    BB3_FIELD_TYPE_BOOL = 2,
    BB3_FIELD_TYPE_INT8 = 3,
    BB3_FIELD_TYPE_UINT8 = 4,
    BB3_FIELD_TYPE_INT16 = 5,
    BB3_FIELD_TYPE_UINT16 = 6,
    BB3_FIELD_TYPE_INT32 = 7,
    BB3_FIELD_TYPE_UINT32 = 8,
    BB3_FIELD_TYPE_INT64 = 9,
    BB3_FIELD_TYPE_UINT64 = 10,
    BB3_FIELD_TYPE_FLOAT = 11,
    BB3_FIELD_TYPE_DOUBLE = 12
} bb3_field_type_t;

// Who sets the value of a field.
typedef enum {
    BB3_FIELD_DIRECTION_INPUT = 0,       // BB3+
    BB3_FIELD_DIRECTION_OUTPUT = 1,      // the module
    BB3_FIELD_DIRECTION_INPUT_OUTPUT = 2 // both
} bb3_field_direction_t;

#define BB3_FIELD_FLAG_PERSISTENT (1U << 0) // saved in the BB3+ profiles
#define BB3_FIELD_FLAG_SAMPLED    (1U << 1) // streamed
#define BB3_FIELD_FLAG_HAS_MIN    (1U << 2) // min of bb3_field_def_t is set
#define BB3_FIELD_FLAG_HAS_MAX    (1U << 3) // max of bb3_field_def_t is set

// Coupling fields (input-output). While two modules are the leader and the
// follower of a coupling, BB3+ copies the value one of them sends to the
// field with the same name in the other. In the metadata only, not in
// bb3_field_def_t.
#define BB3_FIELD_FLAG_COUPLING_FROM_LEADER   (1U << 4) // the leader writes, the follower reads
#define BB3_FIELD_FLAG_COUPLING_FROM_FOLLOWER (1U << 5) // the follower writes, the leader reads

// The value of a field, in the member of its type.
typedef union {
    bool b;
    int8_t i8;
    uint8_t u8;
    int16_t i16;
    uint16_t u16;
    int32_t i32;
    uint32_t u32;
    int64_t i64;
    uint64_t u64;
    float f;
    double d;
} bb3_field_value_t;

// The definition of a field, an element of module_field_defs (generated by
// EEZ Studio). The type and the direction are bytes to keep the table small.
typedef struct {
    uint8_t type;      // bb3_field_type_t
    uint8_t direction; // bb3_field_direction_t
    uint8_t flags;     // BB3_FIELD_FLAG_...
    uint8_t size;      // bytes, of the type
    uint16_t offset;   // of the member in module_fields_t
    // An output field: the time between two comparisons with the value last
    // sent. 0: compared for every frame.
    uint16_t update_period_ms;
    // An input field: the range, where BB3_FIELD_FLAG_HAS_MIN and
    // BB3_FIELD_FLAG_HAS_MAX are set.
    bb3_field_value_t min;
    bb3_field_value_t max;
} bb3_field_def_t;

////////////////////////////////////////////////////////////////////////////////
// Tracking and coupling

// The tracking role of a power channel field ("BB3 module field tracking
// role" in EEZ Studio), in the module metadata. BB3+ keeps the fields with
// the same role equal on all the channels of a tracking group (OUTPut:TRACk),
// see "Tracking" in docs/module_firmware.md.
//
//   NONE                         not tracked
//   REFUSED, REMOTE_PROGRAMMING  can't be set while the channel is in a group
//   the others                   a value set on one channel goes to all of them
typedef enum {
    BB3_TRACKING_ROLE_NONE = 0,
    BB3_TRACKING_ROLE_REFUSED = 1,
    BB3_TRACKING_ROLE_U_SET = 2,
    BB3_TRACKING_ROLE_I_SET = 3,
    BB3_TRACKING_ROLE_U_LIMIT = 4,
    BB3_TRACKING_ROLE_I_LIMIT = 5,
    BB3_TRACKING_ROLE_P_LIMIT = 6,
    BB3_TRACKING_ROLE_OVP_STATE = 7,
    BB3_TRACKING_ROLE_OVP_TYPE = 8, // 0 software, 1 hardware
    BB3_TRACKING_ROLE_OVP_LEVEL = 9,
    BB3_TRACKING_ROLE_OVP_DELAY = 10,
    BB3_TRACKING_ROLE_OCP_STATE = 11,
    BB3_TRACKING_ROLE_OCP_DELAY = 12,
    BB3_TRACKING_ROLE_OPP_STATE = 13,
    BB3_TRACKING_ROLE_OPP_LEVEL = 14,
    BB3_TRACKING_ROLE_OPP_DELAY = 15,
    BB3_TRACKING_ROLE_U_RAMP_DURATION = 16,
    BB3_TRACKING_ROLE_I_RAMP_DURATION = 17,
    BB3_TRACKING_ROLE_OUTPUT_DELAY = 18,
    BB3_TRACKING_ROLE_U_TRIGGER_MODE = 19, // bb3_trigger_mode_t
    BB3_TRACKING_ROLE_I_TRIGGER_MODE = 20,
    BB3_TRACKING_ROLE_U_TRIGGER_LEVEL = 21,
    BB3_TRACKING_ROLE_I_TRIGGER_LEVEL = 22,
    BB3_TRACKING_ROLE_OUTPUT_ENABLE = 23,
    BB3_TRACKING_ROLE_REMOTE_SENSE = 24,
    BB3_TRACKING_ROLE_REMOTE_PROGRAMMING = 25,
    BB3_TRACKING_ROLE_OTP_STATE = 26,
    BB3_TRACKING_ROLE_OTP_LEVEL = 27,
    BB3_TRACKING_ROLE_OTP_DELAY = 28,
    BB3_TRACKING_ROLE_TRIGGER_OUTPUT_STATE = 29, // OUTPut:STATe:TRIGgered
    BB3_TRACKING_ROLE_TRIGGER_ON_LIST_STOP = 30, // bb3_list_stop_t
    BB3_TRACKING_ROLE_U_FUNC_WAVEFORM = 31, // bb3_waveform_shape_t
    BB3_TRACKING_ROLE_U_FUNC_FREQUENCY = 32,
    BB3_TRACKING_ROLE_U_FUNC_PHASE_SHIFT = 33,
    BB3_TRACKING_ROLE_U_FUNC_AMPLITUDE = 34,
    BB3_TRACKING_ROLE_U_FUNC_OFFSET = 35,
    BB3_TRACKING_ROLE_U_FUNC_DUTY = 36,
    BB3_TRACKING_ROLE_I_FUNC_WAVEFORM = 37,
    BB3_TRACKING_ROLE_I_FUNC_FREQUENCY = 38,
    BB3_TRACKING_ROLE_I_FUNC_PHASE_SHIFT = 39,
    BB3_TRACKING_ROLE_I_FUNC_AMPLITUDE = 40,
    BB3_TRACKING_ROLE_I_FUNC_OFFSET = 41,
    BB3_TRACKING_ROLE_I_FUNC_DUTY = 42
} bb3_tracking_role_t;

// Coupling (INSTrument:COUPle:TRACking): the relays of the mainboard connect
// the outputs of the power modules in slots 1, 2 and 4, see "Coupling" in
// docs/module_firmware.md.

// The coupling types a module supports ("Coupling" in the BB3 module metadata
// of EEZ Studio), in the module metadata. BB3+ refuses the others.
#define BB3_COUPLING_FLAG_COMMON_GROUND (1U << 0) // the output negatives connected
#define BB3_COUPLING_FLAG_SPLIT_RAILS   (1U << 1) // CH1 Out- to CH2 Out+, a +/- supply
#define BB3_COUPLING_FLAG_PARALLEL      (1U << 2) // two outputs in parallel
#define BB3_COUPLING_FLAG_SERIES        (1U << 3) // two outputs in series

// The role of a module in a coupling (BB3_RECORD_TAG_COUPLING).
typedef enum {
    BB3_COUPLING_ROLE_NONE = 0,
    BB3_COUPLING_ROLE_LEADER = 1,   // series or parallel: the module that is the coupled channel
    BB3_COUPLING_ROLE_FOLLOWER = 2, // series or parallel: the module driven by the leader
    BB3_COUPLING_ROLE_COMMON_GROUND = 3,
    BB3_COUPLING_ROLE_SPLIT_RAILS = 4
} bb3_coupling_role_t;

// The type of the coupling a module is in (BB3_RECORD_TAG_COUPLING).
typedef enum {
    BB3_COUPLING_TYPE_NONE = 0,
    BB3_COUPLING_TYPE_COMMON_GROUND = 1,
    BB3_COUPLING_TYPE_SPLIT_RAILS = 2,
    BB3_COUPLING_TYPE_PARALLEL = 3,
    BB3_COUPLING_TYPE_SERIES = 4
} bb3_coupling_type_t;

////////////////////////////////////////////////////////////////////////////////
// Field sample streams
//
// The records BB3_RECORD_TAG_FIELD_STREAM, _FIELD_SAMPLES and _FIELD_SYNC, see
// "Field sample streams" in docs/module_protocol.md.

// The value of BB3_RECORD_TAG_FIELD_STREAM: BB3+ starts or stops the stream
// of a field.
typedef struct {
    uint16_t field_index;
    uint8_t generation; // BB3+ increments it for every FIELD_STREAM of the field
    uint8_t flags;      // BB3_FIELD_STREAM_FLAG_...
    float period;       // seconds between the samples BB3+ needs, 0 stops the stream
} bb3_field_stream_record_t;
BB3_CHECK_WIRE_SIZE(bb3_field_stream_record_t, 8);

#define BB3_FIELD_STREAM_FLAG_START_ON_SYNC (1U << 0)

// The value of BB3_RECORD_TAG_FIELD_SAMPLES is this header, the transform for
// a raw format, then count samples.
typedef struct {
    uint16_t field_index;
    uint8_t generation; // of the FIELD_STREAM the samples belong to
    uint8_t format;     // bb3_sample_format_t
    uint8_t flags;      // 0
    uint8_t reserved;
    uint16_t count;        // of the samples
    uint32_t first_sample; // the number of the first sample
    float period;          // seconds between the samples, as produced
} bb3_field_samples_header_t;
BB3_CHECK_WIRE_SIZE(bb3_field_samples_header_t, 16);

// The transform of a raw format: value = offset + scale * sample.
typedef struct {
    float offset;
    float scale;
} bb3_field_samples_transform_t;
BB3_CHECK_WIRE_SIZE(bb3_field_samples_transform_t, 8);

typedef enum {
    BB3_SAMPLE_FORMAT_INT16 = 1, // raw: i16, with the transform
    BB3_SAMPLE_FORMAT_INT24 = 2, // raw: i24, with the transform
    BB3_SAMPLE_FORMAT_UINT8 = 3  // u8 bit pattern of a bit field
} bb3_sample_format_t;

// The value of BB3_RECORD_TAG_FIELD_SYNC is this header, then count entries.
typedef struct {
    uint32_t sync_seq; // the sequence number of the SYNC record
    uint8_t count;     // of the entries, one for each stream
    uint8_t reserved[3];
} bb3_field_sync_header_t;
BB3_CHECK_WIRE_SIZE(bb3_field_sync_header_t, 8);

// Where a stream was at the sync pulse.
typedef struct {
    uint16_t field_index;
    uint8_t generation;
    uint8_t flags;   // BB3_FIELD_SYNC_FLAG_...
    uint32_t sample; // the number of the sample in progress at the pulse
    float fraction;  // the part of the period of that sample before the pulse, 0 to 1
} bb3_field_sync_entry_t;
BB3_CHECK_WIRE_SIZE(bb3_field_sync_entry_t, 12);

#define BB3_FIELD_SYNC_FLAG_STARTED (1U << 0)

////////////////////////////////////////////////////////////////////////////////
// SCPI transport
//
// The records BB3_RECORD_TAG_SCPI_REQUEST and _SCPI_RESPONSE, see "SCPI
// transport" in docs/module_protocol.md.

// The value of BB3_RECORD_TAG_SCPI_REQUEST and _SCPI_RESPONSE is this header,
// then the data of the chunk. A message larger than a frame goes in more
// chunks.
typedef struct {
    uint16_t request_id;
    uint8_t flags; // BB3_SCPI_CHUNK_FIRST, BB3_SCPI_CHUNK_LAST
    uint8_t reserved;
    uint32_t total_length; // of the whole message
    uint32_t offset;       // of this chunk in the message
} bb3_scpi_chunk_header_t;
BB3_CHECK_WIRE_SIZE(bb3_scpi_chunk_header_t, 12);

#define BB3_SCPI_CHUNK_FIRST (1U << 0)
#define BB3_SCPI_CHUNK_LAST  (1U << 1)

// The channel of a request or an event that has no channel.
#define BB3_SCPI_NO_CHANNEL 0xFF

// BB3+ matches at most this many numeric suffixes of a command header (e.g.
// the 2 of OUTPut2) and sends them to the module.
#define BB3_SCPI_MAX_SUFFIXES 8

// The type of a parameter or of a response item.
typedef enum {
    BB3_SCPI_WIRE_TYPE_NONE = 0,
    BB3_SCPI_WIRE_TYPE_INT32 = 1,
    BB3_SCPI_WIRE_TYPE_NUMBER = 2,
    BB3_SCPI_WIRE_TYPE_BOOL = 3,
    BB3_SCPI_WIRE_TYPE_CHOICE = 4,
    BB3_SCPI_WIRE_TYPE_STRING = 5,
    BB3_SCPI_WIRE_TYPE_BLOCK = 6,
    BB3_SCPI_WIRE_TYPE_CHANNEL_LIST = 7,
    BB3_SCPI_WIRE_TYPE_RAW = 8,
    BB3_SCPI_WIRE_TYPE_LIST = 9
} bb3_scpi_wire_type_t;

// What a numeric parameter is: a value or a keyword. The values are those of
// scpi_special_number_t in libscpi.
typedef enum {
    BB3_SCPI_NUMBER_VALUE = 0,
    BB3_SCPI_NUMBER_MIN = 1,
    BB3_SCPI_NUMBER_MAX = 2,
    BB3_SCPI_NUMBER_DEF = 3,
    BB3_SCPI_NUMBER_UP = 4,
    BB3_SCPI_NUMBER_DOWN = 5,
    BB3_SCPI_NUMBER_NAN = 6,
    BB3_SCPI_NUMBER_INF = 7,
    BB3_SCPI_NUMBER_NINF = 8,
    BB3_SCPI_NUMBER_AUTO = 9
} bb3_scpi_special_number_t;

// How a SCPI command says which channel or module it is for, in the module
// metadata, see "Addressing" in docs/module_protocol.md.
typedef enum {
    BB3_SCPI_ADDRESSING_BB3 = 0,
    BB3_SCPI_ADDRESSING_CHANNEL_LIST_PARAM = 1,
    BB3_SCPI_ADDRESSING_POWER_CHANNEL_PARAM = 2,
    BB3_SCPI_ADDRESSING_POWER_CHANNEL_SUFFIX = 3,
    BB3_SCPI_ADDRESSING_SLOT_SUFFIX = 4,
    BB3_SCPI_ADDRESSING_SELECTED = 5,
    BB3_SCPI_ADDRESSING_MODULE = 6
} bb3_scpi_addressing_t;

// The runtime commands. BB3+ sends them to every module and the runtime
// answers them, see "Runtime commands" in docs/module_protocol.md. They are
// not in the module metadata: their command ids are fixed. The id of a module
// command is its index in the metadata, below BB3_RUNTIME_COMMAND_FIRST.
#define BB3_RUNTIME_COMMAND_FIRST 0xFF00

typedef enum {
    BB3_RUNTIME_COMMAND_CHANNEL_CATALOG = BB3_RUNTIME_COMMAND_FIRST, // SYSTem:CHANnel:CATalog?
    BB3_RUNTIME_COMMAND_SNO = 0xFF01,           // SYSTem:SNO?
    BB3_RUNTIME_COMMAND_STB = 0xFF02,           // *STB?
    BB3_RUNTIME_COMMAND_ISUMMARY = 0xFF03,      // STATus:INSTrument:ISUMmary?
    BB3_RUNTIME_COMMAND_EVENT_NEXT = 0xFF04,    // SYSTem:EVENt[:NEXT]?
    BB3_RUNTIME_COMMAND_INITIATE = 0xFF05,      // INITiate[:IMMediate]
    BB3_RUNTIME_COMMAND_TRG = 0xFF06,           // *TRG, apply on sync
    BB3_RUNTIME_COMMAND_ABORT = 0xFF07,         // ABORt
    BB3_RUNTIME_COMMAND_TRIGGER_STATE = 0xFF08, // TRIGger:STATe?
    BB3_RUNTIME_COMMAND_RST = 0xFF09            // *RST
} bb3_runtime_command_t;

////////////////////////////////////////////////////////////////////////////////
// USB CDC link
//
// Each frame is wrapped: SOF, u32 LENGTH, PAYLOAD (the frame), u16
// CRC-16/CCITT-FALSE of LENGTH and PAYLOAD.

#define BB3_USB_SOF_0 0xEE
#define BB3_USB_SOF_1 0xB3
#define BB3_USB_HEADER_SIZE 6 // SOF and LENGTH
#define BB3_USB_CRC_SIZE 2
#define BB3_USB_MAX_PAYLOAD_SIZE 4096

////////////////////////////////////////////////////////////////////////////////
// Values of the SCPI commands BB3+ uses

// SYSTem:CHANnel:CATalog?
typedef enum {
    BB3_CHANNEL_TYPE_POWER = 0,
    BB3_CHANNEL_TYPE_DIGITAL_INPUT = 1,
    BB3_CHANNEL_TYPE_DIGITAL_OUTPUT = 2,
    BB3_CHANNEL_TYPE_ANALOG_INPUT = 3,
    BB3_CHANNEL_TYPE_ANALOG_OUTPUT = 4,
    BB3_CHANNEL_TYPE_PWM_SOURCE = 5,
    BB3_CHANNEL_TYPE_RELAY = 6,
    BB3_CHANNEL_TYPE_ROUTE = 7,
    BB3_CHANNEL_TYPE_TEMPERATURE = 8
} bb3_channel_type_t;

// SYSTem:SNO?: the longest serial number BB3+ keeps, see "Serial number" in
// docs/module_protocol.md.
#define BB3_SERIAL_NUMBER_MAX_LENGTH 32

// *STB?
#define BB3_STB_EAV  (1U << 2) // event queue not empty, SYSTem:EVENt?
#define BB3_STB_QUES (1U << 3) // QUEStionable status of a channel changed
#define BB3_STB_OPER (1U << 7) // OPERation status of a channel changed

// SYSTem:EVENt?
typedef enum {
    BB3_EVENT_TYPE_NONE = 0,
    BB3_EVENT_TYPE_INFO = 1,
    BB3_EVENT_TYPE_WARNING = 2,
    BB3_EVENT_TYPE_ERROR = 3
} bb3_event_type_t;

// STATus:INSTrument:ISUMmary?: the QUEStionable bits of a channel, as in BB3
#define BB3_QUES_VOLT          (1U << 0)
#define BB3_QUES_CURR          (1U << 1)
#define BB3_QUES_TEMP          (1U << 4)
#define BB3_QUES_RPOL          (1U << 7)  // remote sense reverse polarity
#define BB3_QUES_OVP           (1U << 8)
#define BB3_QUES_OCP           (1U << 9)
#define BB3_QUES_OPP           (1U << 10)
#define BB3_QUES_LIST_UNDERRUN (1U << 11)
#define BB3_QUES_FAULT         (1U << 12) // channel fault (e.g. power not OK)

// STATus:INSTrument:ISUMmary?: the OPERation bits of a channel, as in BB3
#define BB3_OPER_CALI          (1U << 0)  // calibrating
#define BB3_OPER_TRIG          (1U << 5)  // waiting for trigger
#define BB3_OPER_CV            (1U << 8)
#define BB3_OPER_CC            (1U << 9)
#define BB3_OPER_OE_OFF        (1U << 10) // output disabled
#define BB3_OPER_RSENS_ON      (1U << 12)
#define BB3_OPER_RPROG_ON      (1U << 13)

// TRIGger:STATe?
typedef enum {
    BB3_TRIGGER_STATE_IDLE = 0,
    BB3_TRIGGER_STATE_INITIATED = 1,
    BB3_TRIGGER_STATE_EXECUTING = 2,
    BB3_TRIGGER_STATE_FINISHED = 3
} bb3_trigger_state_t;

// The three enums below have the values of BB3. The enums of these commands in
// the SCPI section of a module project have the same values: EEZ Studio
// doesn't build a module with another member name or value
// (BB3_STANDARD_ENUMS in scpi-wire.ts). BB3+ reads the members by their names,
// not by their values.

// VOLTage:MODE, CURRent:MODE (BB3 TriggerMode)
typedef enum {
    BB3_TRIGGER_MODE_FIXED = 0,
    BB3_TRIGGER_MODE_LIST = 1,
    BB3_TRIGGER_MODE_STEP = 2,
    BB3_TRIGGER_MODE_FUNCGEN = 3
} bb3_trigger_mode_t;

// TRIGger:EXIT:CONDition (BB3 TriggerOnListStop)
typedef enum {
    BB3_LIST_STOP_OUTPUT_OFF = 0,
    BB3_LIST_STOP_SET_TO_FIRST_STEP = 1,
    BB3_LIST_STOP_SET_TO_LAST_STEP = 2,
    BB3_LIST_STOP_STANDBY = 3 // BB3+ goes to standby by itself
} bb3_list_stop_t;

// ...:FUNCtion:SHAPe (BB3 function_generator::Waveform)
typedef enum {
    BB3_WAVEFORM_NONE = 0,
    BB3_WAVEFORM_DC = 1,
    BB3_WAVEFORM_SINE = 2,
    BB3_WAVEFORM_HALF_RECTIFIED = 3,
    BB3_WAVEFORM_FULL_RECTIFIED = 4,
    BB3_WAVEFORM_TRIANGLE = 5,
    BB3_WAVEFORM_SQUARE = 6,
    BB3_WAVEFORM_PULSE = 7,
    BB3_WAVEFORM_SAWTOOTH = 8,
    BB3_WAVEFORM_ARBITRARY = 9
} bb3_waveform_shape_t;

#endif // BB3_PROTOCOL_H
