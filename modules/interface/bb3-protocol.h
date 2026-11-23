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

// The protocol between BB3+ and its modules: the description of a firmware in
// its image, the records of the frames and the values of the SCPI commands
// BB3+ uses. BB3+ and the module runtime (bb3-module.h) include it.
//
// docs/module_protocol.md: the frames, the records, the SCPI commands BB3+
// uses.

#ifndef BB3_PROTOCOL_H
#define BB3_PROTOCOL_H

#include <inttypes.h>
#include <stdbool.h>

////////////////////////////////////////////////////////////////////////////////
// Firmware info

// The description of a firmware in its image. BB3+ finds it by the magic, so it
// knows what a firmware file is before it is uploaded: it refuses the firmware
// of another module. A module also sends it before its assets
// (BB3_RECORD_TAG_FIRMWARE_INFO): BB3+ uses the assets only if their layout is
// the one it knows (metadata_version). A module defines one with
// BB3_FIRMWARE_INFO_INIT() (bb3-module.h) from the identity in module_fields.h
// and passes it in bb3_config_t. The SYSMCU firmware has its own.
//
// Its layout must never change, only new members at the end: every BB3+ has to
// be able to read it.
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
    uint16_t module_type;      // the type and the revision are 0xFFFF for SYSMCU
    uint16_t module_revision;
    uint16_t firmware_version; // (major << 8) | minor
    uint16_t metadata_version; // the layout of the assets, 0 for SYSMCU
    char name[BB3_FIRMWARE_INFO_NAME_SIZE]; // zero terminated
    char brand[BB3_FIRMWARE_INFO_NAME_SIZE];
    char build[BB3_FIRMWARE_INFO_BUILD_SIZE]; // what tells two builds apart: the commit, or the date and time
} bb3_firmware_info_t;

////////////////////////////////////////////////////////////////////////////////
// Records

// A frame is a sequence of records (u16 tag, u32 length, value, little endian),
// ended by BB3_RECORD_TAG_NONE or the end of the frame.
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
#define BB3_RECORD_TAG_ACTION          23 // u16 action id, i32 index: a module action, see on_action in bb3-module.h

// The length of the BB3_RECORD_TAG_ACTION value
#define BB3_ACTION_RECORD_SIZE 6

// Sent by a module with streams: u32, the readings per second the runtime
// measured, shown on the BB3+ debug page.
#define BB3_RECORD_TAG_DIAG_READING_RATE 10000

// The tag of the record with the value of a module field is this + the field
// index.
#define BB3_RECORD_TAG_MODULE_FIELD_START 50000
#define BB3_RECORD_TAG_MODULE_FIELD(index) ((uint16_t)(BB3_RECORD_TAG_MODULE_FIELD_START + (index)))

////////////////////////////////////////////////////////////////////////////////
// Module fields

// The same values as the valueType in the module metadata.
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

typedef enum {
    BB3_FIELD_DIRECTION_INPUT = 0,       // BB3+ sets it
    BB3_FIELD_DIRECTION_OUTPUT = 1,      // the module sets it
    BB3_FIELD_DIRECTION_INPUT_OUTPUT = 2 // both
} bb3_field_direction_t;

#define BB3_FIELD_FLAG_PERSISTENT (1U << 0) // saved in the BB3+ profiles
#define BB3_FIELD_FLAG_SAMPLED    (1U << 1) // streamed
#define BB3_FIELD_FLAG_HAS_MIN    (1U << 2)
#define BB3_FIELD_FLAG_HAS_MAX    (1U << 3)
// Coupling fields (in the module metadata only), input-output fields: while the
// modules are the leader and the follower of a coupling, BB3+ copies the
// value the leader (FROM_LEADER) or the follower (FROM_FOLLOWER) sends to the
// field with the same name in the other one. The value the other one sends
// back is not copied, so one side writes a coupling field, the other reads it.
#define BB3_FIELD_FLAG_COUPLING_FROM_LEADER   (1U << 4)
#define BB3_FIELD_FLAG_COUPLING_FROM_FOLLOWER (1U << 5)

// The tracking role of a power channel field (module metadata, "BB3 module
// field tracking role" in EEZ Studio, with the module channel index of the
// field). BB3+ tracking (OUTPut:TRACk) gives the power channels of the group
// the same settings: when they enter the group, every role is set to the
// lowest value of the group (the protection states and the OVP type: on in
// one channel, on in all), the output enable, remote sense, remote
// programming and trigger modes to off (FIXED), the exit condition of the
// lists to OUTPUT_OFF, the output trigger state on (as BB3) and the function
// generator settings to those of the first channel of the group, then a field
// with a role set from a module page on one channel of the group is set to
// the field with the same role of the other channels. A field with the role
// REFUSED (e.g. the calibration, the current range) or REMOTE_PROGRAMMING
// can't be set on a channel in the group.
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

// The coupling of the power modules (INSTrument:COUPle:TRACking): the relays
// of the mainboard connect the outputs of the modules in slots 1, 2 and 4.
// A module declares the types it supports in its metadata ("Coupling" in the
// BB3 module metadata of EEZ Studio), BB3+ refuses the others.
#define BB3_COUPLING_FLAG_COMMON_GROUND (1U << 0) // the output negatives connected
#define BB3_COUPLING_FLAG_SPLIT_RAILS   (1U << 1) // CH1 Out- to CH2 Out+, a +/- supply
#define BB3_COUPLING_FLAG_PARALLEL      (1U << 2) // two outputs in parallel
#define BB3_COUPLING_FLAG_SERIES        (1U << 3) // two outputs in series

// The role of a module in a coupling (BB3_RECORD_TAG_COUPLING, the
// on_coupling callback). The module switches the outputs of its power
// channels off when its role changes, BB3+ switches the relays only while
// they are off, and shows the role on its coupled LED.
typedef enum {
    BB3_COUPLING_ROLE_NONE = 0,
    BB3_COUPLING_ROLE_LEADER = 1,   // series or parallel: the module that is the coupled channel
    BB3_COUPLING_ROLE_FOLLOWER = 2, // series or parallel: the module driven by the leader
    BB3_COUPLING_ROLE_COMMON_GROUND = 3,
    BB3_COUPLING_ROLE_SPLIT_RAILS = 4
} bb3_coupling_role_t;

// The type of the coupling the module is in, with its role.
typedef enum {
    BB3_COUPLING_TYPE_NONE = 0,
    BB3_COUPLING_TYPE_COMMON_GROUND = 1,
    BB3_COUPLING_TYPE_SPLIT_RAILS = 2,
    BB3_COUPLING_TYPE_PARALLEL = 3,
    BB3_COUPLING_TYPE_SERIES = 4
} bb3_coupling_type_t;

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

// The definition of a field (module_field_defs, generated by EEZ Studio). type
// and direction are bytes to keep the table small.
typedef struct {
    uint8_t type;      // bb3_field_type_t
    uint8_t direction; // bb3_field_direction_t
    uint8_t flags;     // BB3_FIELD_FLAG_...
    uint8_t size;      // bytes, of the type
    uint16_t offset;   // of the member in module_fields_t
    // An output field is compared with the value sent at most this often,
    // 0: for every frame.
    uint16_t update_period_ms;
    // The range of an input field (BB3_FIELD_FLAG_HAS_MIN, _MAX).
    bb3_field_value_t min;
    bb3_field_value_t max;
} bb3_field_def_t;

////////////////////////////////////////////////////////////////////////////////
// Field sample streams

#define BB3_FIELD_STREAM_FLAG_START_ON_SYNC (1U << 0)

#define BB3_FIELD_SAMPLES_HEADER_SIZE 16
// The raw formats: f32 offset, f32 scale after the samples header.
#define BB3_FIELD_SAMPLES_TRANSFORM_SIZE 8

typedef enum {
    BB3_SAMPLE_FORMAT_INT16 = 1, // i16 raw value, with the transform
    BB3_SAMPLE_FORMAT_INT24 = 2, // i24 raw value, with the transform
    BB3_SAMPLE_FORMAT_UINT8 = 3  // u8 bit pattern of a bit field
} bb3_sample_format_t;

#define BB3_FIELD_SYNC_HEADER_SIZE 8
#define BB3_FIELD_SYNC_ENTRY_SIZE 12

#define BB3_FIELD_SYNC_FLAG_STARTED (1U << 0)

////////////////////////////////////////////////////////////////////////////////
// SCPI transport

#define BB3_SCPI_CHUNK_HEADER_SIZE 12
#define BB3_SCPI_CHUNK_FIRST (1U << 0)
#define BB3_SCPI_CHUNK_LAST  (1U << 1)

#define BB3_SCPI_NO_CHANNEL 0xFF

// BB3+ matches and sends to the module at most this many numeric suffixes of a
// command header (e.g. the 2 of OUTPut2).
#define BB3_SCPI_MAX_SUFFIXES 8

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

// The same values as scpi_special_number_t in libscpi.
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

// The addressing of a SCPI command, see ScpiAddressingMetadata.
typedef enum {
    BB3_SCPI_ADDRESSING_BB3 = 0,
    BB3_SCPI_ADDRESSING_CHANNEL_LIST_PARAM = 1,
    BB3_SCPI_ADDRESSING_POWER_CHANNEL_PARAM = 2,
    BB3_SCPI_ADDRESSING_POWER_CHANNEL_SUFFIX = 3,
    BB3_SCPI_ADDRESSING_SLOT_SUFFIX = 4,
    BB3_SCPI_ADDRESSING_SELECTED = 5,
    BB3_SCPI_ADDRESSING_MODULE = 6
} bb3_scpi_addressing_t;

// The runtime commands: BB3+ sends them to every module and the runtime answers
// them, see "Runtime commands" in docs/module_protocol.md. They are not in the
// module metadata, their command ids are fixed. The ids of the module commands
// (the index in the metadata) are below BB3_RUNTIME_COMMAND_FIRST.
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
// USB CDC link. Each frame is wrapped: SOF, u32 LENGTH, PAYLOAD (the frame),
// u16 CRC-16/CCITT-FALSE of LENGTH and PAYLOAD.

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

// SYSTem:SNO?, the longest serial number BB3+ keeps, see "Serial number" in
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

// STATus:INSTrument:ISUMmary?, QUEStionable bits of a channel, as in BB3
#define BB3_QUES_VOLT          (1U << 0)
#define BB3_QUES_CURR          (1U << 1)
#define BB3_QUES_TEMP          (1U << 4)
#define BB3_QUES_RPOL          (1U << 7)  // remote sense reverse polarity
#define BB3_QUES_OVP           (1U << 8)
#define BB3_QUES_OCP           (1U << 9)
#define BB3_QUES_OPP           (1U << 10)
#define BB3_QUES_LIST_UNDERRUN (1U << 11)
#define BB3_QUES_FAULT         (1U << 12) // channel fault (e.g. power not OK)

// STATus:INSTrument:ISUMmary?, OPERation bits of a channel, as in BB3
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

// BB3+ reads the enums below by the names of their members, not by their
// values. These are the values of BB3, and the enums in the SCPI section of a
// module project have them: EEZ Studio doesn't build a module with another
// member name or value (BB3_STANDARD_ENUMS in scpi-wire.ts).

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
    BB3_WAVEFORM_NONE,
    BB3_WAVEFORM_DC,
    BB3_WAVEFORM_SINE,
    BB3_WAVEFORM_HALF_RECTIFIED,
    BB3_WAVEFORM_FULL_RECTIFIED,
    BB3_WAVEFORM_TRIANGLE,
    BB3_WAVEFORM_SQUARE,
    BB3_WAVEFORM_PULSE,
    BB3_WAVEFORM_SAWTOOTH,
    BB3_WAVEFORM_ARBITRARY
} bb3_waveform_shape_t;

#endif // BB3_PROTOCOL_H
