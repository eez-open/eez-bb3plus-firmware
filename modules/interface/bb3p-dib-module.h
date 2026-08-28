#ifndef BB3P_DIB_MODULE_H
#define BB3P_DIB_MODULE_H

#include <inttypes.h>

/*
All predefined BB3+ field tags.
*/

#define BB3P_FIELD_TAG_NONE    0 /* void */

#define BB3P_FIELD_TAG_ASSETS   1 /* blob */

/*
    DIB SYNC handshake, module fields, i.e. channel index is not sent.
    Before DIB SYNC pulse BB3+ sends DIB_SYNC and waits for DIB_SYNC_ACK with
    the same sequence number. Module sends DIB_SYNC_ACK after it has processed
    all the fields received before DIB_SYNC.
*/
#define BB3P_FIELD_TAG_DIB_SYNC     2 /* uint32_t, sequence number */
#define BB3P_FIELD_TAG_DIB_SYNC_ACK 3 /* uint32_t, sequence number from DIB_SYNC */

/*
    SCPI command forwarded by BB3+ to the module and its response. These are
    module fields, i.e. channel index is not sent. The command definitions
    (patterns, parameters, response) are in the module metadata (assets).

    Message (request or response body) can be larger than the frame, so it is
    sent in one or more chunks, each chunk is one field:
        u16 request_id
        u8  chunk_flags   BB3P_SCPI_CHUNK_FIRST | BB3P_SCPI_CHUNK_LAST
        u8  reserved
        u32 total_length  length of the whole message body
        u32 offset        offset of this chunk in the message body
        u8  data[]        chunk of the message body

    Request body:
        u16 command_id    index in the module metadata scpiCommands
        u8  local_channel module channel index, BB3P_SCPI_NO_CHANNEL if none
        u8  num_suffixes  header suffixes not used for addressing
        i32 suffixes[num_suffixes]
        u8  num_params
        params[num_params]

    Response body:
        u8  num_errors
        i16 errors[num_errors]   SCPI error codes, pushed in this order
        u16 num_items
        items[num_items]

    Each param and item is: u8 wire type (BB3P_SCPI_WIRE_TYPE_...) + value:
        NONE          no value, optional parameter not given
        INT32         i32
        NUMBER        u8 special (BB3P_SCPI_NUMBER_...), f64 value in base unit
        BOOL          u8
        CHOICE        i32 enum member value
        STRING, RAW   u16 length + bytes (not NUL terminated)
        BLOCK         u32 length + bytes
        CHANNEL_LIST  u8 count + count x u8 module channel index
        LIST          u16 count + count x (u8 wire type + value), params only

    BB3+ translates the addressing of the command into module channel indexes:
    with POWER_CHANNEL_PARAM addressing that parameter is sent as NONE and the
    channel is in local_channel, with POWER_CHANNEL_SUFFIX and SLOT_SUFFIX
    addressing that suffix is not sent, with SELECTED addressing the selected
    channel is in local_channel, and a CHANNEL_LIST parameter contains module
    channel indexes.

    All values are little endian. BB3+ sends one request per module at a time
    and waits for the response, so module needs only one request and one
    response buffer (scpiMaxMessageSize from the metadata).
*/
#define BB3P_FIELD_TAG_SCPI_REQUEST  4
#define BB3P_FIELD_TAG_SCPI_RESPONSE 5

#define BB3P_SCPI_CHUNK_HEADER_SIZE 12
#define BB3P_SCPI_CHUNK_FIRST (1U << 0)
#define BB3P_SCPI_CHUNK_LAST  (1U << 1)

#define BB3P_SCPI_NO_CHANNEL 0xFF

#define BB3P_SCPI_WIRE_TYPE_NONE         0
#define BB3P_SCPI_WIRE_TYPE_INT32        1
#define BB3P_SCPI_WIRE_TYPE_NUMBER       2
#define BB3P_SCPI_WIRE_TYPE_BOOL         3
#define BB3P_SCPI_WIRE_TYPE_CHOICE       4
#define BB3P_SCPI_WIRE_TYPE_STRING       5
#define BB3P_SCPI_WIRE_TYPE_BLOCK        6
#define BB3P_SCPI_WIRE_TYPE_CHANNEL_LIST 7
#define BB3P_SCPI_WIRE_TYPE_RAW          8
#define BB3P_SCPI_WIRE_TYPE_LIST         9

/* same values as scpi_special_number_t in libscpi */
#define BB3P_SCPI_NUMBER_VALUE 0
#define BB3P_SCPI_NUMBER_MIN   1
#define BB3P_SCPI_NUMBER_MAX   2
#define BB3P_SCPI_NUMBER_DEF   3
#define BB3P_SCPI_NUMBER_UP    4
#define BB3P_SCPI_NUMBER_DOWN  5
#define BB3P_SCPI_NUMBER_NAN   6
#define BB3P_SCPI_NUMBER_INF   7
#define BB3P_SCPI_NUMBER_NINF  8
#define BB3P_SCPI_NUMBER_AUTO  9

/* SCPI command addressing kinds, see ScpiAddressingMetadata */
#define BB3P_SCPI_ADDRESSING_BB3                  0
#define BB3P_SCPI_ADDRESSING_CHANNEL_LIST_PARAM   1
#define BB3P_SCPI_ADDRESSING_POWER_CHANNEL_PARAM  2
#define BB3P_SCPI_ADDRESSING_POWER_CHANNEL_SUFFIX 3
#define BB3P_SCPI_ADDRESSING_SLOT_SUFFIX          4
#define BB3P_SCPI_ADDRESSING_SELECTED             5
#define BB3P_SCPI_ADDRESSING_MODULE               6

/*
    Trigger subsystem (INITiate, TRIGger, ABORt), module fields.

    TRIGGER_STATE: BB3+ sends its trigger state when it changes (and after
    (re)connect). Module outputs in a non-fixed trigger mode (e.g. function
    generator) run while the state is EXECUTING and return to their fixed
    values in the other states. While the state is not IDLE the trigger modes
    can't be changed (as in BB3, SCPI error 308).

    TRIGGER_MODULE_FLAGS: module sends it in every frame. BB3P_TRIGGER_ARMED:
    module has outputs in a non-fixed trigger mode, BB3+ needs it to accept
    INITiate when its own channels are all in the fixed mode.

    TRIGGER_EXECUTION: BB3+ sends it before TRIGGER_STATE, the number of the
    trigger execution, incremented each time the state becomes EXECUTING.

    TRIGGER_FINISHED: module sends it in every frame, the number of the last
    execution in which all the module outputs finished (e.g. lists, ramps), 0
    if none. While a module that was armed when the execution started didn't
    finish it, the BB3+ trigger stays EXECUTING. Outputs that run until ABORt
    (function generator) never finish, a module that doesn't send the field
    never finishes.

    TRIGGER_ERROR: module sends it in every frame, the SCPI error INITiate
    would give because of the module (e.g. tripped protection, incompatible
    transient modes), 0 if none.
*/
#define BB3P_FIELD_TAG_TRIGGER_STATE        6 /* u8, BB3P_TRIGGER_STATE_... */
#define BB3P_FIELD_TAG_TRIGGER_MODULE_FLAGS 7 /* u8, bitfield BB3P_TRIGGER_... */
#define BB3P_FIELD_TAG_TRIGGER_EXECUTION    9 /* u32 */
#define BB3P_FIELD_TAG_TRIGGER_FINISHED     10 /* u32 */
#define BB3P_FIELD_TAG_TRIGGER_ERROR        11 /* i16 */

#define BB3P_TRIGGER_STATE_IDLE      0
#define BB3P_TRIGGER_STATE_INITIATED 1
#define BB3P_TRIGGER_STATE_TRIGGERED 2
#define BB3P_TRIGGER_STATE_EXECUTING 3

#define BB3P_TRIGGER_ARMED (1U << 0)

/*
    DATETIME: BB3+ date and time (u32, seconds since 1970-01-01, local time as
    in BB3 datetime::now), module field. Sent after (re)connect and then every
    minute, so the module can keep time from it (e.g. calibration date).
*/
#define BB3P_FIELD_TAG_DATETIME 8 /* u32 */

/*
    RESET: BB3+ sends it on *RST (no value), module field. The module resets
    the settings of its channels to the defaults, as BB3 *RST does.
*/
#define BB3P_FIELD_TAG_RESET 12

/*
    DIB_SYNC_REQUEST: module sends it (no value) when it changed its outputs on
    its own (e.g. protection trip, end of the list, trigger output state), BB3+
    sends DIB SYNC to it, so the change is applied (e.g. the output enable is
    latched by the DIB SYNC pulse). The commands marked "apply on DIB SYNC"
    (e.g. OUTPut) are followed by one DIB SYNC to all the target modules, the
    requests received while such a command is executed are joined to it.
*/
#define BB3P_FIELD_TAG_DIB_SYNC_REQUEST 13

/*
    INHIBIT: BB3+ sends it (u8, 1 - inhibited) when the inhibit input changes
    and after (re)connect. While inhibited, the module outputs are disabled and
    they are enabled again (if they were enabled) when the inhibit is released.

    ALL_OUTPUTS_OFF: BB3+ sends it (no value) e.g. on the system OTP and power
    down, the module disables all its outputs.
*/
#define BB3P_FIELD_TAG_INHIBIT 14
#define BB3P_FIELD_TAG_ALL_OUTPUTS_OFF 15

/*
    Field sample streams, module fields. A sampled custom field (flag
    DIB_FIELD_FLAG_SAMPLED in the module metadata, with its max sample rate)
    is streamed by the module at the period BB3+ asks for. The YT graphs and
    the data logging read the same stream.

    FIELD_STREAM (BB3+): sent when the period BB3+ needs changes and after
    (re)connect:
        u16 field index   custom field index (tag - BB3P_CUSTOM_FIELD_TAG_START)
        u8  generation    incremented by BB3+ for every FIELD_STREAM of the field
        u8  flags         BB3P_FIELD_STREAM_FLAG_...
        f32 period        seconds between the samples, 0 stops the stream
    The module (re)starts the stream: it rounds the period to one it can
    produce (not shorter than 1 / max sample rate), starts the sequence
    numbers from 0 and drops the samples not sent yet. With
    BB3P_FIELD_STREAM_FLAG_START_ON_DIB_SYNC the first sample starts at the
    DIB SYNC pulse that follows the next DIB_SYNC field, so the streams of
    all the modules that got it start at the same moment (data logging).

    FIELD_SAMPLES (module): consecutive samples of one field, as many as fit
    in the frame (BB3P_FIELD_SAMPLES_HEADER_SIZE bytes of header):
        u16 field index
        u8  generation    of the FIELD_STREAM the samples belong to, BB3+
                          ignores the chunks of the other generations
        u8  format        BB3P_SAMPLE_FORMAT_...
        u8  flags         reserved, 0
        u8  reserved
        u16 count         number of samples
        u32 seq           sequence number of the first sample
        f32 period        seconds between the samples, as produced
        [raw formats only: f32 offset, f32 scale, value = offset + scale * raw]
        count x sample, little endian
    A sample is the average of the field value over its period (the value at
    the end of the period for the fields that are not measured). A sequence
    number jump means the samples in between were lost (the module buffer
    overflowed). A chunk never spans a change of the raw transform (e.g. the
    current range), the module starts a new chunk.

    An integer sampled field is a bit field (e.g. the digital input pins, bit
    0 is the first pin): its samples are BB3P_SAMPLE_FORMAT_UINT8, the state
    at the end of the period, and BB3+ asks for it at its max sample rate.

    FIELD_SYNC (module): where the streams were at the DIB SYNC pulse that
    followed a DIB_SYNC field, sent once after the pulse (BB3+ uses it to
    keep the streams of different modules, each on its own clock, aligned):
        u32 seq           sequence number from the DIB_SYNC field
        u8  count         number of streams
        u8  reserved[3]
        count x {
            u16 field index
            u8  generation
            u8  flags     BB3P_FIELD_SYNC_FLAG_...
            u32 seq       sequence number of the sample in progress at the pulse
            f32 fraction  part of that sample's period before the pulse, 0..1
        }
    A stream started at the pulse (BB3P_FIELD_STREAM_FLAG_START_ON_DIB_SYNC)
    has seq 0, fraction 0 and BB3P_FIELD_SYNC_FLAG_STARTED.
*/
#define BB3P_FIELD_TAG_FIELD_STREAM  16
#define BB3P_FIELD_TAG_FIELD_SAMPLES 17
#define BB3P_FIELD_TAG_FIELD_SYNC    18

#define BB3P_FIELD_STREAM_FLAG_START_ON_DIB_SYNC (1U << 0)

#define BB3P_FIELD_SAMPLES_HEADER_SIZE 16

#define BB3P_FIELD_SYNC_HEADER_SIZE 8
#define BB3P_FIELD_SYNC_ENTRY_SIZE 12

#define BB3P_FIELD_SYNC_FLAG_STARTED (1U << 0)

#define BB3P_SAMPLE_FORMAT_FLOAT 0 /* f32 */
#define BB3P_SAMPLE_FORMAT_INT16 1 /* i16 raw value, with the transform */
#define BB3P_SAMPLE_FORMAT_INT24 2 /* i24 raw value, with the transform */
#define BB3P_SAMPLE_FORMAT_UINT8 3 /* u8 bit pattern of a bit field */

/*
    Power channel fields.
    When sending channel fields, channel index (u8) is sent after field tag and before field value.
    The power channel is run by the module (tags 1000 - 1007, 1009 and 1010 were used when BB3+ ran it,
    1008 by the raw ADC values benchmark, replaced by FIELD_SAMPLES).
*/
/*
   State of a power channel run by the module (the module does the
   calibration, the protections, ...), sent by the module in every frame,
   struct BB3P_PowerState. The channel settings are the module custom fields.
*/
#define BB3P_FIELD_TAG_POWER_STATE 1011
/*
   Absolute channel index (u8, CH1 is 0) of a power channel, sent by BB3+ when
   the channel is created. The module uses it in the errors, e.g. CHn fault
   detected.
*/
#define BB3P_FIELD_TAG_POWER_CHANNEL_INDEX 1012
/*
   Lists (trigger mode LIST) are kept on BB3+ and streamed to the module, which
   executes them. While its output is in the LIST mode and the trigger state is
   not IDLE, the module requests the points it has room for:

     LIST_REQUEST (module): u32 first step, u8 number of points

   and BB3+ sends (zero or more points, the module takes only the next steps it
   needs, so the same points can be sent more than once):

     LIST_POINTS (BB3+): u32 number of steps (0: infinite, list count 0),
       f32 max current (of all the steps, for the current range selection),
       f32 first step voltage, f32 first step current,
       f32 last step voltage, f32 last step current (for the list stop),
       u32 first step, u8 number of points N,
       N x (f32 voltage, f32 current, f32 dwell time in seconds)

   Step k is the point k % (longest list length) of the lists, a shorter list
   repeats, as in BB3. The module starts again from step 0 in the next trigger
   execution.
*/
#define BB3P_FIELD_TAG_POWER_LIST_REQUEST 1013
#define BB3P_FIELD_TAG_POWER_LIST_POINTS 1014
/*
   Event of a power channel (module): u16 BB3P_POWER_EVENT_..., for the BB3+
   event queue (and the beeper).
*/
#define BB3P_FIELD_TAG_POWER_EVENT 1015
/*
   Range of a non-power channel (module), e.g. analog or digital input, used
   by BB3+ for the data logging: f32 value, f32 min, f32 max (the range), u8
   unit (BB3P_UNIT_...). Sent after (re)connect and when the range or the
   unit changes. The value is informative only, BB3+ takes the channel value
   from the channel field (ain<n>, din, ..., sampled for the data logging).
   For the digital inputs the value is the pins state (bit 0 is the first
   pin).
*/
#define BB3P_FIELD_TAG_CHANNEL_VALUE 1016

#define BB3P_POWER_EVENT_OVP_TRIPPED 1
#define BB3P_POWER_EVENT_OCP_TRIPPED 2
#define BB3P_POWER_EVENT_OPP_TRIPPED 3
#define BB3P_POWER_EVENT_REMOTE_SENSE_REVERSE_POLARITY 4

#define BB3P_UNIT_NONE  0
#define BB3P_UNIT_VOLT  1
#define BB3P_UNIT_AMPER 2

/*
    Diagnostic fields, sent by the module.
    These are module fields, i.e. channel index is not sent.
*/
#define BB3P_FIELD_TAG_DIAG_ADC_SPS_RATE 10000 /* uint32_t, measured ADC samples per second */
#define BB3P_FIELD_TAG_DIAG_SPI_TRANSFER_RATE 10001 /* uint32_t, measured SPI transfers per second */

/*
    Custom fields of the module, from BB3P_CUSTOM_FIELD_TAG_START: the global
    variables of the module EEZ Studio project with "DIB field" set, in their
    order, described in the module metadata (type, direction, flags, size,
    name, unit, max sample rate). The value is the type of the field (bool,
    int8 .. uint64, float, double, little endian), its size is the field
    length. BB3+ keeps a copy of all the fields and sends the input fields it
    changes, the module sends the fields it changes, see bb3p-dib-fields.h
    and bb3p-dib-link.h (the module runtime).
*/
#define BB3P_CUSTOM_FIELD_TAG_START   50000

/*
Power channel specific section.
*/

/* DAC output value of a power channel output (fixed, ramp or waveform), used
   by the power modules between the power core and the DAC driver */
enum {
	BB3P_OUTPUT_VALUE_MODE_FIXED,
	BB3P_OUTPUT_VALUE_MODE_RAMP,
	BB3P_OUTPUT_VALUE_MODE_WAVEFORM,
};

enum {
	BB3P_WAVEFORM_NONE,
	BB3P_WAVEFORM_DC,
	BB3P_WAVEFORM_SINE,
	BB3P_WAVEFORM_HALF_RECTIFIED,
	BB3P_WAVEFORM_FULL_RECTIFIED,
	BB3P_WAVEFORM_TRIANGLE,
	BB3P_WAVEFORM_SQUARE,
	BB3P_WAVEFORM_PULSE,
	BB3P_WAVEFORM_SAWTOOTH,
	BB3P_WAVEFORM_ARBITRARY
};

typedef struct {
    uint32_t mode; /* OUTPUT_VALUE_MODE_... */
    union {
        struct {
            uint32_t value_dac;
        } fixed;

        struct {
            float delay;
            float duration;
            uint32_t value_dac;
        } ramp;

        struct {
            uint32_t waveform; /* WAVEFORM_... */
            float frequency;
            float phaseShift;
            uint32_t amplitude_dac;
            uint32_t offset_dac;
            float dutyCycle;
        } waveform;
    };
} BB3P_OutputValue;

/* BB3P_PowerState flags */
#define BB3P_POWER_STATE_OUTPUT_ENABLED    (1U << 0)
#define BB3P_POWER_STATE_CV                (1U << 1)
#define BB3P_POWER_STATE_CC                (1U << 2)
#define BB3P_POWER_STATE_OVP_TRIPPED       (1U << 3)
#define BB3P_POWER_STATE_OCP_TRIPPED       (1U << 4)
#define BB3P_POWER_STATE_OPP_TRIPPED       (1U << 5)
#define BB3P_POWER_STATE_CURRENT_RANGE_LOW (1U << 6) /* current range in use */
#define BB3P_POWER_STATE_RPOL              (1U << 7) /* remote sense reverse polarity */
#define BB3P_POWER_STATE_POWER_OK          (1U << 8)
#define BB3P_POWER_STATE_TEST_OK           (1U << 9)
#define BB3P_POWER_STATE_CALIBRATING       (1U << 10)
#define BB3P_POWER_STATE_U_CAL_EXISTS      (1U << 11)
#define BB3P_POWER_STATE_I_CAL_EXISTS      (1U << 12) /* high current range */
#define BB3P_POWER_STATE_I_LOW_CAL_EXISTS  (1U << 13) /* low current range */
#define BB3P_POWER_STATE_INHIBITED         (1U << 14) /* output off by the BB3+ inhibit */
#define BB3P_POWER_STATE_TEMPERATURE_VALID (1U << 15) /* temperature is measured */

typedef struct {
    float u_set;       /* set values, follow the ramps */
    float i_set;
    float u_mon;       /* measured, calibrated and averaged (displayed) */
    float i_mon;
    float u_mon_last;  /* measured, calibrated, last measurement window */
    float i_mon_last;
    float temperature; /* C, NAN if not measured */
    uint32_t flags;    /* BB3P_POWER_STATE_... */
    uint16_t ques_bits; /* QUEStionable INSTrument summary bits, as BB3 */
    uint16_t oper_bits; /* OPERation INSTrument summary bits, as BB3 */
} BB3P_PowerState;

/*
In-process communication using dynamic linking mechanisms.
*/

typedef struct {
    uint16_t module_type;
    const char* name;

    void *(*create_module_context)();
    void (*destroy_module_context)(void *module_context);

    int (*transmit)(void *module_context, uint8_t* in_data, uint8_t* out_data, int data_length);

    /* DIB SYNC pulse (rising edge), there is no DIB SYNC line in the
       simulator. Optional, NULL if the module doesn't need it. */
    void (*dib_sync)(void *module_context);
} BB3P_DIBModuleLibrary;

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define BB3P_DLLEXPORT EMSCRIPTEN_KEEPALIVE
#elif _WIN32
#define BB3P_DLLEXPORT __declspec(dllexport)
#else
#define BB3P_DLLEXPORT
#endif

BB3P_DLLEXPORT BB3P_DIBModuleLibrary *BB3P_get_dib_module_library();

#endif // BB3P_DIB_MODULE_H