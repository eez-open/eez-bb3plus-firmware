#ifndef BB3_MODULE_H
#define BB3_MODULE_H

// The interface between BB3+ and its modules:
//
//   Firmware info   the description of a firmware in its image
//   Protocol        the fields of the frames and the values of the SCPI
//                   commands BB3+ uses, shared by BB3+ and the modules
//   Module library  a module as a dynamic library, in the BB3+ process
//   Module runtime  the module side of the protocol, in bb3-module.c
//
// A module includes this file after module_fields.h (see bb3_link_t at the end)
// and compiles bb3-module.c by including it in one of its source files.
// bb3-module-sim.h has the helpers for a module built for the BB3+ simulator.
//
// docs/module_firmware.md: how to write a module.
// docs/module_protocol.md: the frames, the fields, the SCPI commands BB3+ uses.

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>

////////////////////////////////////////////////////////////////////////////////
// Firmware info

// The description of a firmware in its image. BB3+ finds it by the magic, so it
// knows what a firmware file is before it is uploaded: it refuses the firmware
// of another module. A module also sends it before its assets
// (BB3_FIELD_TAG_FIRMWARE_INFO): BB3+ uses the assets only if their layout is the
// one it knows (metadata_version). bb3-module.c has it for a module, from the
// identity in module_fields.h. The SYSMCU firmware has its own.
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
// Protocol: fields

// A frame is a sequence of fields (u16 tag, u32 length, value, little endian),
// ended by BB3_FIELD_TAG_NONE or the end of the frame.
#define BB3_FIELD_HEADER_SIZE (sizeof(uint16_t) + sizeof(uint32_t))

#define BB3_FIELD_TAG_NONE            0
#define BB3_FIELD_TAG_ASSETS          1  // blob
#define BB3_FIELD_TAG_SYNC            2  // u32 sequence number
#define BB3_FIELD_TAG_SYNC_ACK        3  // u32 sequence number from SYNC
#define BB3_FIELD_TAG_SCPI_REQUEST    4
#define BB3_FIELD_TAG_SCPI_RESPONSE   5
#define BB3_FIELD_TAG_SYNC_REQUEST    13 // no value, the module asks for a sync
#define BB3_FIELD_TAG_INHIBIT         14 // u8, 1 - inhibited
#define BB3_FIELD_TAG_ALL_OUTPUTS_OFF 15 // no value
#define BB3_FIELD_TAG_FIELD_STREAM    16
#define BB3_FIELD_TAG_FIELD_SAMPLES   17
#define BB3_FIELD_TAG_FIELD_SYNC      18
#define BB3_FIELD_TAG_DATETIME        19 // u32, BB3+ local time, seconds since 1970-01-01
#define BB3_FIELD_TAG_COUPLING        20 // u8 bb3_coupling_role_t, u8 bb3_coupling_type_t
#define BB3_FIELD_TAG_COUPLING_ACK    21 // u8 bb3_coupling_role_t, the role the module took
#define BB3_FIELD_TAG_FIRMWARE_INFO   22 // bb3_firmware_info_t, before the assets

// Sent by a module with streams: u32, the readings per second the runtime
// measured, shown on the BB3+ debug page.
#define BB3_FIELD_TAG_DIAG_READING_RATE 10000

// The tag of a module field is this + its index.
#define BB3_MODULE_FIELD_TAG_START 50000
#define BB3_MODULE_FIELD_TAG(index) ((uint16_t)(BB3_MODULE_FIELD_TAG_START + (index)))

////////////////////////////////////////////////////////////////////////////////
// Protocol: module fields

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
// Link fields (in the module metadata only), input-output fields: while the
// modules are the leader and the follower of a coupling, BB3+ copies the
// value the leader (FROM_LEADER) or the follower (FROM_FOLLOWER) sends to the
// field with the same name in the other one. The value the other one sends
// back is not copied, so one side writes a link field, the other reads it.
#define BB3_FIELD_FLAG_LINK_FROM_LEADER   (1U << 4)
#define BB3_FIELD_FLAG_LINK_FROM_FOLLOWER (1U << 5)

// What a sampled module field measures.
typedef enum {
    BB3_MEASUREMENT_NONE = 0,
    BB3_MEASUREMENT_VOLTAGE = 1, // MEASure:VOLTage
    BB3_MEASUREMENT_CURRENT = 2, // MEASure:CURRent
    BB3_MEASUREMENT_ANALOG = 3,  // voltage or current, by SENSe:FUNCtion
    BB3_MEASUREMENT_DIGITAL = 4  // MEASure:DIGital, bit field
} bb3_measurement_t;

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

// The role of a module in a coupling (BB3_FIELD_TAG_COUPLING, the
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
// Protocol: field sample streams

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
// Protocol: SCPI transport

#define BB3_SCPI_CHUNK_HEADER_SIZE 12
#define BB3_SCPI_CHUNK_FIRST (1U << 0)
#define BB3_SCPI_CHUNK_LAST  (1U << 1)

#define BB3_SCPI_NO_CHANNEL 0xFF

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
    BB3_SCPI_ADDRESSING_MODULE = 6,
    BB3_SCPI_ADDRESSING_INTERNAL = 7 // called only by BB3+, not in its command tree
} bb3_scpi_addressing_t;

////////////////////////////////////////////////////////////////////////////////
// Protocol: USB CDC link. Each frame is wrapped: SOF, u32 LENGTH, PAYLOAD (the
// frame), u16 CRC-16/CCITT-FALSE of LENGTH and PAYLOAD.

#define BB3_USB_SOF_0 0xEE
#define BB3_USB_SOF_1 0xB3
#define BB3_USB_HEADER_SIZE 6 // SOF and LENGTH
#define BB3_USB_CRC_SIZE 2
#define BB3_USB_MAX_PAYLOAD_SIZE 4096

////////////////////////////////////////////////////////////////////////////////
// Protocol: values of the SCPI commands BB3+ uses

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
// values. These are the values of BB3, used for the enums in the SCPI section
// of all the module projects.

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

////////////////////////////////////////////////////////////////////////////////
// Module library: a module built as a dynamic library for the BB3+ simulator,
// module-<name>.dll (.so, .dylib), see "Running in the simulator" in
// docs/module_firmware.md. BB3+ gets it with bb3_get_module_library.

typedef struct {
    // The type in the slot types of the simulator (slot_types.txt), and the
    // name in the module choice of its front panel.
    uint16_t module_type;
    const char *name;

    // The module instance (BB3+ makes one per slot), NULL if it fails.
    void *(*create_module_context)(void);
    void (*destroy_module_context)(void *module_context);

    // One frame exchange, data_length bytes each way: in_data is the frame
    // from BB3+, out_data gets the frame the module built in the previous
    // exchange (as over SPI, see bb3_sim_receive). Returns 0, or -1 if
    // data_length is not valid.
    int (*transmit)(void *module_context, uint8_t *in_data, uint8_t *out_data, int data_length);

    // The sync pulse (rising edge), as there is no sync line in the simulator.
    // NULL if the module doesn't need it.
    void (*sync_pulse)(void *module_context);
} bb3_module_library_t;

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define BB3_DLLEXPORT EMSCRIPTEN_KEEPALIVE
#elif _WIN32
#define BB3_DLLEXPORT __declspec(dllexport)
#else
#define BB3_DLLEXPORT
#endif

BB3_DLLEXPORT bb3_module_library_t *bb3_get_module_library(void);

// The simulated mainboard of the BB3+ simulator: the power outputs of the
// slots, connected by the coupling relays, and the ~DIB_FAULT line shared by
// all the slots. BB3+ gives it to a module library that exports
// bb3_sim_attach_board (bb3-module-sim.h defines it), before
// create_module_context. A power module then lets the board compute the
// voltage and current of its power stage, so the outputs of coupled modules
// work together.

// A power stage as the board sees it: it regulates the voltage at u_set
// (CV) up to the current i_set (CC), with a small output resistance; it sinks
// current only with its down programmer, up to i_sink_max. With the output
// off it is open, apart from a reverse diode.
typedef struct {
    bool output_enabled;
    float u_set;      // V
    float i_set;      // A
    float i_sink_max; // A, 0 without the down programmer
} bb3_sim_power_stage_t;

// The operating point of a power stage.
typedef struct {
    float u; // V, power stage output (In+ - In-)
    float i; // A, out of In+, negative while sinking
    bool cc; // limited by i_set
    bool cv; // regulates the voltage at u_set
} bb3_sim_power_point_t;

typedef struct {
    // The power stage of the slot changed (call it whenever the DAC values or
    // the output enable change; an equal stage costs nothing).
    void (*set_power_stage)(int slot_index, const bb3_sim_power_stage_t *stage);

    // The operating point of the slot's power stage, for the power stages of
    // all the slots, the loads and the coupling relays.
    void (*get_power_point)(int slot_index, bb3_sim_power_point_t *point);

    // The resistive load on the terminals of the slot (Out+ to Out-), ohm,
    // 0 for a short circuit, INFINITY for an open circuit. 10 ohm at the start.
    void (*set_load)(int slot_index, float ohm);
    float (*get_load)(int slot_index);

    // ~DIB_FAULT: the slot pulls the line low (true) or releases it (false).
    void (*set_dib_fault)(int slot_index, bool pull_low);

    // True while the line is low (some slot or the test pulls it).
    bool (*is_dib_fault_low)(void);

    // True if the line went low since the last call for the slot: the edge
    // interrupt of the module. Also for a pull by the slot itself, and also
    // if the line was released again in between.
    bool (*take_dib_fault_edge)(int slot_index);
} bb3_sim_board_t;

#define BB3_SIM_ATTACH_BOARD_FUNC_NAME "bb3_sim_attach_board"
typedef void (*bb3_sim_attach_board_func_t)(const bb3_sim_board_t *board, int slot_index);

////////////////////////////////////////////////////////////////////////////////
// Module runtime: the link with BB3+

// The state of one link with BB3+ (e.g. SPI or USB CDC), zero initialized,
// defined at the end of this file.
typedef struct bb3_link bb3_link_t;

// What the module provides, NULL where it has nothing to do.
typedef struct {
    // Milliseconds since the start (e.g. HAL_GetTick), required.
    uint32_t (*tick_ms)(void);

    // An input field received from BB3+, clamped to its range: index is
    // MODULE_FIELD_..., value is of the type of the field. The module applies
    // it and returns true to store it in module_fields (it can change it first)
    // or false to leave the field as it is. NULL: all the values are stored.
    bool (*on_field_set)(uint16_t index, bb3_field_value_t *value);

    // Copies the state the module keeps elsewhere into module_fields, called
    // before the fields are compared with the values sent before.
    void (*update_fields)(void);

    void (*on_inhibit)(bool inhibited);
    void (*on_all_outputs_off)(void);

    // BB3_FIELD_TAG_SYNC received, the sync pulse follows. A sync action
    // (bb3_sync_action_t) is simpler for something done at the pulse.
    void (*on_sync_field)(uint32_t sync_seq);

    // The coupling role (and type) of the module changed (BB3_FIELD_TAG_COUPLING): the
    // module switches the outputs of its power channels off before it
    // returns, and lights its coupled LED for a role other than NONE. The
    // runtime confirms the role to BB3+ after it (BB3_FIELD_TAG_COUPLING_ACK),
    // then BB3+ switches the relays. Required for a module with coupling
    // flags in its metadata.
    void (*on_coupling)(bb3_coupling_role_t role, bb3_coupling_type_t type);
} bb3_callbacks_t;

// Initializes the runtime, once before the links are used: the callbacks of
// the module, and the module assets (module_assets.c generated by EEZ Studio).
// The links are zero initialized bb3_link_t.
void bb3_init(const bb3_callbacks_t *callbacks, const uint8_t *assets, uint32_t assets_size);

// A frame received over the link.
void bb3_link_on_frame_received(bb3_link_t *link, const uint8_t *frame, uint32_t frame_size);

// Builds the next frame to send over the link, returns its length (the rest of
// the buffer is not touched, the caller zero fills it if the frame has a fixed
// size).
uint32_t bb3_link_build_frame(bb3_link_t *link, uint8_t *frame, uint32_t frame_size);

// Asks BB3+ for a sync pulse (BB3_FIELD_TAG_SYNC_REQUEST in the next frame),
// e.g. the module changed an output on its own and the hardware applies the
// change at the pulse.
void bb3_request_sync(void);

// The sync pulse (rising edge of the sync line), can be called from an
// interrupt: the sync actions waiting for it are due. A module with streams
// also calls bb3_streams_on_sync_pulse.
void bb3_on_sync_pulse(void);

// Sync action: something the module does at a sync pulse, e.g. for a command
// with "Apply on sync" or *TRG, see "Apply on sync" in docs/module_firmware.md.
// BB3+ sends the SYNC field after the command and makes the pulse when all the
// modules acknowledged it, so the action belongs to the first pulse after the
// next SYNC field. An earlier pulse can belong to another command. Zero
// initialized: not requested. The fields are private.
typedef struct {
    bool requested;
    uint32_t sync_fields; // the SYNC fields received before the request
} bb3_sync_action_t;

// From the handler of the command: the action is due at the pulse that
// follows the next SYNC field. A new request replaces the one before.
void bb3_sync_action_request(bb3_sync_action_t *action);

void bb3_sync_action_cancel(bb3_sync_action_t *action);

// Requested and not taken yet, e.g. a query returns the requested state.
bool bb3_sync_action_is_requested(const bb3_sync_action_t *action);

// From the main loop: true once, after the pulse, then the module does the
// action.
bool bb3_sync_action_take(bb3_sync_action_t *action);

// BB3+ local time, seconds since 1970-01-01, e.g. for the calibration date.
// BB3+ sends it (BB3_FIELD_TAG_DATETIME) after a connect, when its clock
// changes and every hour, the runtime counts on with tick_ms. 0 until BB3+
// sent it.
uint32_t bb3_datetime_now(void);

// Sends the field to BB3+ in the next frames even if its value did not change.
void bb3_field_resend(uint16_t index);

// The coupling role and type of the module (BB3_FIELD_TAG_COUPLING), NONE
// until BB3+ sets one.
bb3_coupling_role_t bb3_get_coupling_role(void);
bb3_coupling_type_t bb3_get_coupling_type(void);

////////////////////////////////////////////////////////////////////////////////
// Module runtime: SCPI commands, for the module with module_scpi.h (generated
// by EEZ Studio, without it define BB3_NO_SCPI). BB3+ parses the SCPI text,
// module_scpi.c checks the parameters and calls the handler of the command
// (scpi_cmd_...), implemented by the module.

// The result of a handler.
#define BB3_SCPI_OK 0
#define BB3_SCPI_ERR -1

// Standard SCPI error codes for bb3_scpi_error.
#define BB3_SCPI_ERROR_DATA_TYPE_ERROR -104
#define BB3_SCPI_ERROR_PARAMETER_NOT_ALLOWED -108
#define BB3_SCPI_ERROR_MISSING_PARAMETER -109
#define BB3_SCPI_ERROR_UNDEFINED_HEADER -113
#define BB3_SCPI_ERROR_HEADER_SUFFIX_OUT_OF_RANGE -114
#define BB3_SCPI_ERROR_INVALID_SUFFIX -131
#define BB3_SCPI_ERROR_EXECUTION_ERROR -200
#define BB3_SCPI_ERROR_INIT_IGNORED -213
#define BB3_SCPI_ERROR_SETTINGS_CONFLICT -221
#define BB3_SCPI_ERROR_DATA_OUT_OF_RANGE -222
#define BB3_SCPI_ERROR_TOO_MUCH_DATA -223
#define BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE -224
#define BB3_SCPI_ERROR_DATA_CORRUPT -230
#define BB3_SCPI_ERROR_HARDWARE_ERROR -240
#define BB3_SCPI_ERROR_HARDWARE_MISSING -241

// BB3 error codes (the SCPI error list of BB3+, scpi_user_config.h).
#define BB3_SCPI_ERROR_CALIBRATION_STATE_IS_OFF 101
#define BB3_SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS 104
#define BB3_SCPI_ERROR_INVALID_CAL_DATA 109
#define BB3_SCPI_ERROR_CAL_PARAMS_MISSING 110
#define BB3_SCPI_ERROR_POWER_LIMIT_EXCEEDED 150
#define BB3_SCPI_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION 201
// INITiate: the resources of a channel (e.g. the voltage and the current)
// are in different trigger modes
#define BB3_SCPI_ERROR_INCOMPATIBLE_TRANSIENT_MODES 304
// The trigger modes can't be changed while the trigger runs,
// see "Trigger" in docs/module_protocol.md.
#define BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER 308
// a command that changes the channel of the follower of a coupling
#define BB3_SCPI_ERROR_CHANNELS_ARE_COUPLED 312

typedef struct {
    bb3_scpi_special_number_t special; // BB3_SCPI_NUMBER_VALUE if value is set
    double value;                      // in base unit (V, A, s, ...)
} bb3_scpi_number_t;

// Not NUL terminated.
typedef struct {
    const char *data;
    uint16_t length;
} bb3_scpi_string_t;

typedef struct {
    const uint8_t *data;
    uint32_t length;
} bb3_scpi_block_t;

typedef struct {
    const uint8_t *channels; // module channel indexes
    uint8_t count;
} bb3_scpi_channel_list_t;

// A list parameter, bb3_scpi_list_get gets its values.
typedef struct {
    const uint8_t *data;
    uint32_t length;
    uint16_t count;
} bb3_scpi_list_t;

typedef struct {
    bb3_scpi_wire_type_t type;
    union {
        int32_t int32;
        bb3_scpi_number_t number;
        bool boolean;
        int32_t choice;
        bb3_scpi_string_t string; // STRING and RAW
        bb3_scpi_block_t block;
        bb3_scpi_channel_list_t channel_list;
        bb3_scpi_list_t list;
    } value;
} bb3_scpi_value_t;

typedef struct bb3_scpi_req bb3_scpi_req_t;

// Executes the received command (calls its handler), from the main loop. The
// response goes in the next frame.
void bb3_scpi_poll(void);

// The functions below are for the handlers.

bool bb3_scpi_list_get(const bb3_scpi_list_t *list, uint16_t index, bb3_scpi_value_t *value);

// Errors. A handler that fails pushes its error and returns BB3_SCPI_ERR:
//   return bb3_scpi_error(req, BB3_SCPI_ERROR_...);
void bb3_scpi_error_push(bb3_scpi_req_t *req, int16_t error);
int bb3_scpi_error(bb3_scpi_req_t *req, int16_t error);
// For a module function that returns 0 or a SCPI error: BB3_SCPI_OK for 0,
// otherwise the error is pushed and BB3_SCPI_ERR returned.
int bb3_scpi_check_error(bb3_scpi_req_t *req, int16_t error);

// Number parameters, in the unit of min and max. bb3_scpi_get_number takes
// the value, which has to be within min .. max (BB3_SCPI_ERROR_DATA_OUT_OF_RANGE),
// or MIN, MAX or DEF. UP and DOWN change *value by step, within min .. max, if
// step > 0. Anything else is BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE.
// *value is the present value (for UP and DOWN) and gets the new one.
// On an error, the error is pushed, the result is false and *value doesn't
// change.
bool bb3_scpi_get_number(bb3_scpi_req_t *req, const bb3_scpi_number_t *number, float min, float max, float def, float step, float *value);
// The response of a query with an optional MIN, MAX or DEF parameter: value if
// the parameter is not given (NULL). Another parameter is
// BB3_SCPI_ERROR_ILLEGAL_PARAMETER_VALUE. Returns the result of the handler.
int bb3_scpi_result_value(bb3_scpi_req_t *req, const bb3_scpi_number_t *param, float value, float min, float max, float def);

// Channel list parameters, the module channel indexes. false and
// BB3_SCPI_ERROR_HARDWARE_MISSING pushed if the list doesn't have exactly this
// channel, or if it is empty or has a channel outside first .. first + count - 1.
bool bb3_scpi_check_channel(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *list, uint8_t channel);
bool bb3_scpi_check_channels(bb3_scpi_req_t *req, const bb3_scpi_channel_list_t *list, uint8_t first, uint8_t count);

// The response items, one call per item, in order. false if the response is
// full (the error is reported at the end).
bool bb3_scpi_result_int32(bb3_scpi_req_t *req, int32_t value);
bool bb3_scpi_result_number(bb3_scpi_req_t *req, double value);
bool bb3_scpi_result_bool(bb3_scpi_req_t *req, bool value);
bool bb3_scpi_result_choice(bb3_scpi_req_t *req, int32_t value);
// STRING (BB3+ quotes it): the NUL terminated text, or length bytes of text.
bool bb3_scpi_result_string(bb3_scpi_req_t *req, const char *text);
bool bb3_scpi_result_string_length(bb3_scpi_req_t *req, const char *text, uint16_t length);
// RAW (BB3+ sends it as it is).
bool bb3_scpi_result_raw(bb3_scpi_req_t *req, const char *text, uint16_t length);
bool bb3_scpi_result_block(bb3_scpi_req_t *req, const void *data, uint32_t length);

// The text of a number, as printf "%f" (6 decimals) and "%g" (6 significant
// digits) write it, for a printf without float support (newlib-nano). NaN is
// "nan", infinity "inf" or "-inf", and "%f" of a value of 2^32 or more is
// written as "%g".
void bb3_format_f(char *buffer, size_t size, float value);
void bb3_format_g(char *buffer, size_t size, float value);

// The longest serial number BB3+ keeps, see "Serial number" in
// docs/module_protocol.md.
#define BB3_SERIAL_NUMBER_MAX_LENGTH 32

// The handler of SYSTem:SNO? (internal): the serial number from the unique
// device ID of the MCU, num_words words (at most 4) as 8 hexadecimal digits
// each, the first word first, e.g. HAL_GetUIDw0 to HAL_GetUIDw2 on STM32.
int bb3_scpi_serial_number(bb3_scpi_req_t *req, const uint32_t *words, uint8_t num_words);

// For module_scpi.c: module_scpi_dispatch reads the parameters of the received
// command and returns the result of its handler, or one of these.
#define BB3_SCPI_DECODE_ERROR -2
#define BB3_SCPI_UNKNOWN_COMMAND -3

#define BB3_SCPI_MAX_SUFFIXES 8

typedef struct {
    const uint8_t *p;
    const uint8_t *end;
} bb3_scpi_reader_t;

typedef struct {
    uint16_t id; // MODULE_SCPI_CMD_...
    // The module channel index (local_channel of the request),
    // BB3_SCPI_NO_CHANNEL if none.
    uint8_t channel;
    uint8_t num_suffixes;
    int32_t suffixes[BB3_SCPI_MAX_SUFFIXES];
    uint8_t num_params;
    bb3_scpi_reader_t params; // at the first parameter
} bb3_scpi_command_t;

// false if the parameter is not valid. A list is valid only if allow_list.
bool bb3_scpi_read_param(bb3_scpi_reader_t *reader, bb3_scpi_value_t *value, bool allow_list);

////////////////////////////////////////////////////////////////////////////////
// Module runtime: field sample streams, for the module with BB3_MAX_STREAMS

// The readings of the module are numbered 0, 1, 2 and so on (they wrap
// around). Each reading is one sample of a stream: the samples of a stream are
// numbered from 0, the reading the stream started at. BB3+ averages the
// samples over the periods it needs.

// The kinds of the streams.
typedef enum {
    BB3_STREAM_KIND_RAW = 0, // the ADC value of the reading, with its transform
    BB3_STREAM_KIND_BITS = 1 // bit field, the pin states of the reading
} bb3_stream_kind_t;

typedef struct {
    uint16_t field_index; // module field index
    bb3_stream_kind_t kind;
    // Which value of a reading the stream sends, e.g. an ADC channel (the
    // module chooses the numbers, the runtime passes them to the callbacks).
    // Not a module channel index.
    uint8_t reading_channel;
} bb3_stream_def_t;

// The readings of the module, the functions the runtime calls for them. The
// runtime sends the readings when it builds a frame, so the module keeps the
// readings of more than the time between two frames.
typedef struct {
    // The number of the readings taken so far, the oldest reading still kept.
    uint32_t (*get_readings_taken)(void);
    uint32_t (*get_oldest_reading)(void);
    // The value of the reading: the ADC value, or the pin states of a
    // BB3_STREAM_KIND_BITS stream (the low 8 bits). false if the reading is
    // invalid (e.g. lost or while the range settles).
    bool (*get_raw)(uint8_t reading_channel, uint32_t reading, int32_t *raw);
    // value = offset + scale * raw for the reading (by the range and the
    // calibration it was taken with), the same up to *end_reading (if
    // *has_end). false if the reading can't be converted (e.g. no range set
    // yet), then it is not valid.
    bool (*get_transform)(uint8_t reading_channel, uint32_t reading, float *offset, float *scale, uint32_t *end_reading, bool *has_end);
    // BB3_FIELD_TAG_FIELD_STREAM received in a frame, called once after all
    // its fields, before SYNC_ACK goes out in the next frame (the streams
    // armed by the frame start at the following pulse): e.g. to change the
    // reading rate. min_raw_period is the shortest period (seconds) BB3+
    // asked for of the BB3_STREAM_KIND_RAW streams that are armed or running,
    // 0 if none (BB3+ gets every reading anyway). NULL if the rate is fixed.
    void (*on_streams_changed)(float min_raw_period);
} bb3_streams_callbacks_t;

// Called together with bb3_init, before any frame is received: all the
// streams stopped until BB3+ asks for them. The readings are at
// readings_per_second, raw_format is the format of the raw samples:
// BB3_SAMPLE_FORMAT_INT24, or BB3_SAMPLE_FORMAT_INT16 (the top 16 bits of the
// signed 24-bit reading) if the readings have only 16 bits. The runtime
// measures the reading rate for the BB3+ debug page
// (BB3_FIELD_TAG_DIAG_READING_RATE).
void bb3_streams_init(const bb3_stream_def_t *defs, uint8_t num_streams, const bb3_streams_callbacks_t *callbacks, double readings_per_second, bb3_sample_format_t raw_format);

// The rate of the readings the module measured (e.g. against a crystal) at
// the same nominal rate: the streams started from now on report their period
// by it. bb3_streams_change_rate sets the rate of a switch.
void bb3_streams_set_measured_rate(double readings_per_second);

// The rate of the readings changes: the readings from reading on are at
// readings_per_second, with raw samples in raw_format (see bb3_streams_init).
// The streams continue from reading with the new period, the samples before it
// not sent yet are lost. Call it while the reading at the new rate can't be
// taken yet, e.g. between the begin and the end of the switch.
void bb3_streams_change_rate(double readings_per_second, uint32_t reading, bb3_sample_format_t raw_format);

// The sync pulse (rising edge), can be called from an interrupt: reading is the
// number of the readings taken before the pulse, fraction (0 .. 1) the part
// of the reading in progress before the pulse, 0 if not known.
void bb3_streams_on_sync_pulse(uint32_t reading, float fraction);

////////////////////////////////////////////////////////////////////////////////
// Module runtime: status of the channels, for the module with
// BB3_STATUS_NUM_CHANNELS

#define BB3_STATUS_EVENT_TEXT_MAX_LENGTH 31

// Sets (on) or clears the condition bits of the channel.
void bb3_status_set_ques(uint8_t channel, uint16_t bits, bool on);
void bb3_status_set_oper(uint8_t channel, uint16_t bits, bool on);

// Pushes the event of the channel (BB3_SCPI_NO_CHANNEL for the module), the
// text is without the channel, BB3+ adds it.
void bb3_status_push_event(bb3_event_type_t type, uint8_t channel, const char *text);

// *RST: the event queue is cleared, the conditions follow the channel state.
void bb3_status_reset(void);

// The handlers of the internal commands BB3+ polls the status with, each
// handler is one call:
//   int scpi_cmd_coreStbQ(bb3_scpi_req_t *req, uint8_t channel) {
//       return bb3_status_scpi_stb(req);
//   }
int bb3_status_scpi_stb(bb3_scpi_req_t *req);        // *STB?
int bb3_status_scpi_isummary(bb3_scpi_req_t *req);   // STATus:INSTrument:ISUMmary?
int bb3_status_scpi_event_next(bb3_scpi_req_t *req); // SYSTem:EVENt[:NEXT]?

// The parts of these handlers. *STB? bits:
uint8_t bb3_status_get_stb(void);

// The oldest event, removed from the queue, false if there is none.
bool bb3_status_pop_event(bb3_event_type_t *type, uint8_t *channel, char *text, uint32_t text_size);

////////////////////////////////////////////////////////////////////////////////
// Module runtime: the trigger, for the module with BB3_STATUS_NUM_CHANNELS and
// SCPI commands (module_protocol.md "Trigger"). BB3+ runs the trigger and
// drives the module with INITiate, *TRG, ABORt and TRIGger:STATe?. The runtime
// keeps the state (BB3_TRIGGER_STATE_...), starts the run at the sync pulse
// after *TRG and sets BB3_OPER_TRIG while INITIATED. The module checks its
// channels and runs its outputs, in these callbacks:

typedef struct {
    // INITiate (not while EXECUTING, BB3_SCPI_ERROR_INIT_IGNORED): checks the
    // channels in a non-fixed trigger mode and prepares the run (e.g. drops
    // the old list). Returns 0, or a SCPI error and the state doesn't change.
    // *channels gets the bits (1 << module channel index, channels 0 .. 31) of
    // the channels that take part in the run. With none the state is IDLE,
    // otherwise INITIATED.
    int (*initiate)(uint32_t *channels);
    // The run starts, the state is EXECUTING already. Called from
    // bb3_trigger_tick, after the sync pulse that followed *TRG.
    void (*start)(void);
    // ABORt or bb3_trigger_abort: stops the run if it is in progress, the
    // state is IDLE already.
    void (*abort)(void);
} bb3_trigger_callbacks_t;

// Call once before the first frame is handled, e.g. after bb3_init.
void bb3_trigger_init(const bb3_trigger_callbacks_t *callbacks);

// From the main loop: starts the run (the start callback) after the pulse.
void bb3_trigger_tick(void);

// The run ended by itself (e.g. the end of a list or of a ramp, or the output
// was turned off): EXECUTING goes to FINISHED, nothing in the other states.
void bb3_trigger_finish(void);

// ABORt, or the module stops the run itself (e.g. at *RST): the state goes to
// IDLE, then the abort callback stops the run.
void bb3_trigger_abort(void);

bb3_trigger_state_t bb3_trigger_get_state(void);

// INITIATED or EXECUTING: the trigger modes and what the run uses can't be
// changed (BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER).
bool bb3_trigger_is_locked(void);

// The rules every module follows while the trigger is INITIATED or EXECUTING.
// They return 0, or a SCPI error and nothing changes.
//
// OUTPut[:STATe] changes the output of a channel. in_run: the channel takes
// part in the run (its trigger mode isn't fixed). Turning such an output on
// gives BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER and the trigger stays
// as it is. Turning it off aborts the trigger (bb3_trigger_abort), then the
// module turns the output off. Call it only when the output changes.
int bb3_trigger_check_output_enable(bool in_run, bool enable);
// CALibration[:MODE] ON or OFF: BB3_SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER.
int bb3_trigger_check_calibration_mode(void);

// The handlers of the internal trigger commands, each handler is one call.
int bb3_trigger_scpi_initiate(bb3_scpi_req_t *req); // INITiate[:IMMediate]
int bb3_trigger_scpi_trg(bb3_scpi_req_t *req);      // *TRG
int bb3_trigger_scpi_abort(bb3_scpi_req_t *req);    // ABORt
int bb3_trigger_scpi_state(bb3_scpi_req_t *req);    // TRIGger:STATe?

////////////////////////////////////////////////////////////////////////////////
// Module runtime: CRC-16 and the USB CDC frames. The runtime doesn't access the
// hardware: the module receives and sends the bytes over USB.

// CRC-16/CCITT-FALSE: polynomial 0x1021, not reflected, no final XOR. crc is
// BB3_CRC16_INIT for the first part of the data, and the result of the part
// before it for the next one ("123456789" gives 0x29B1).
#define BB3_CRC16_INIT 0xFFFF
uint16_t bb3_crc16(uint16_t crc, const void *data, uint32_t length);

// Wraps the payload of length bytes at frame + BB3_USB_HEADER_SIZE (e.g. put
// there by bb3_link_build_frame): SOF and LENGTH before it, the CRC after it.
// Returns the number of bytes to send from frame.
uint32_t bb3_usb_wrap(uint8_t *frame, uint32_t length);

// Unwraps the received frames. The fields are private.
typedef struct {
    uint8_t *payload;
    uint32_t payload_size;
    uint8_t state;
    uint32_t count;
    uint32_t length;
    uint16_t crc;
    uint16_t received_crc;
} bb3_usb_receiver_t;

// buffer keeps the payload. Frames longer than size are dropped
// (BB3_USB_MAX_PAYLOAD_SIZE takes all the frames of BB3+).
void bb3_usb_receiver_init(bb3_usb_receiver_t *receiver, uint8_t *buffer, uint32_t size);

// The received bytes, in order, any number at a time. Each valid frame goes to
// bb3_link_on_frame_received(link, ...). A frame that is too long or has a
// wrong CRC is dropped, and the next SOF is searched. Returns the number of the
// frames received.
uint32_t bb3_usb_receive(bb3_usb_receiver_t *receiver, bb3_link_t *link, const uint8_t *data, uint32_t length);

////////////////////////////////////////////////////////////////////////////////
// Module runtime: function generator waveforms. BB3+ compiles the same code
// (bb3-module.c with BB3_WAVEFORM_ONLY defined) for its function generator
// page, so the preview there is what the module outputs, and the page follows
// the same rules.
//
// These functions don't use the runtime state, so they can be called from an
// interrupt. The module changes a bb3_waveform_t (init, update) with the
// interrupt that reads it masked.

// The parameters of a waveform. amplitude and offset can be in any unit (V, A,
// DAC codes), the value is in the same unit.
typedef struct {
    bb3_waveform_shape_t waveform;
    float frequency;   // Hz
    float phase_shift; // degrees, 0 .. 360
    float amplitude;   // peak to peak, for DC the level
    float offset;      // the middle, for the rectified ones the lowest value
    float duty;        // percent, for BB3_WAVEFORM_PULSE
} bb3_waveform_params_t;

// A waveform the module generates. The fields are private.
typedef struct {
    bb3_waveform_params_t params;
    float sample_rate;
    uint32_t start_phase; // at sample 0, from params.phase_shift
    uint32_t phase_step;  // from one sample to the next
} bb3_waveform_t;

// sample_rate: how many values per second the module takes from the waveform.
void bb3_waveform_init(bb3_waveform_t *waveform, const bb3_waveform_params_t *params, float sample_rate);

// Changed parameters. The waveform doesn't restart: the value at a sample
// depends only on the parameters and the number of the sample.
void bb3_waveform_update(bb3_waveform_t *waveform, const bb3_waveform_params_t *params);

// The value at the sample n, counted from the trigger start. n can wrap around,
// the waveform goes on without a jump. Waveforms with the same frequency stay
// their phase shift apart, also on different modules.
float bb3_waveform_get_value(const bb3_waveform_t *waveform, uint32_t n);

// The lowest and the highest value.
void bb3_waveform_get_range(const bb3_waveform_params_t *params, float *min, float *max);

// Sets the amplitude and the offset, so the waveform goes from min to max. DC
// gets the level in the middle.
void bb3_waveform_set_range(bb3_waveform_params_t *params, float min, float max);

// The waveform stays within min .. max, the limits of the output. The values
// come from a decimal text, so the check has a small tolerance: a millionth of
// the larger limit, at least 1e-6.
bool bb3_waveform_is_in_range(const bb3_waveform_params_t *params, float min, float max);

// A new shape, the waveform keeps its range. A DC level becomes the range from
// 0 to the level, and DC gets the level in the middle of the range.
void bb3_waveform_set_shape(bb3_waveform_params_t *params, bb3_waveform_shape_t waveform);

#endif // BB3_MODULE_H

////////////////////////////////////////////////////////////////////////////////
// bb3_link_t: sized by the module, so it is defined when this file is included
// after module_fields.h, with BB3_MAX_STREAMS already defined.

#if defined(MODULE_NUM_FIELDS) && !defined(BB3_LINK_DEFINED)
#define BB3_LINK_DEFINED

// The number of the sampled fields of the module.
#ifndef BB3_MAX_STREAMS
#define BB3_MAX_STREAMS 0
#endif

#if BB3_MAX_STREAMS > 0

// The position of a stream at a sync pulse (BB3_FIELD_TAG_FIELD_SYNC).
typedef struct {
    uint16_t field_index;
    uint8_t generation;
    uint8_t flags; // BB3_FIELD_SYNC_FLAG_...
    uint32_t sample; // the sample at the pulse
    float fraction;
} bb3_streams_sync_entry_t;

// The field sample streams sent over a link.
typedef struct {
    // The number of the next sample to send, of this generation.
    uint32_t next_sample[BB3_MAX_STREAMS];
    uint8_t generation[BB3_MAX_STREAMS];

    // FIELD_SYNC to send: the positions at the sync pulse that followed the
    // SYNC field with sync_seq received over this link.
    bool sync_pending;
    uint32_t sync_seq;
    uint8_t sync_count;
    bb3_streams_sync_entry_t sync[BB3_MAX_STREAMS];
} bb3_streams_link_t;

#endif

struct bb3_link {
    // The assets are being sent, assets_pos bytes are already in the frames.
    bool assets_sending;
    uint32_t assets_pos;

    // SYNC received, SYNC_ACK with sync_seq is sent in the next frame.
    bool sync_ack_pending;
    uint32_t sync_seq;

    // COUPLING received, COUPLING_ACK is sent in the next frame.
    bool coupling_ack_pending;

    // The versions of the module fields sent over the link, and the next field
    // sent round robin.
    uint8_t field_versions[MODULE_NUM_FIELDS > 0 ? MODULE_NUM_FIELDS : 1];
    uint16_t field_round_robin;

#if BB3_MAX_STREAMS > 0
    bb3_streams_link_t streams;
#endif
};

#endif // BB3_LINK_DEFINED
