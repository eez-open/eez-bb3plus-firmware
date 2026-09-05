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
/* the module implements the command, BB3+ calls it itself (e.g. *RST,
   INITiate, *STB?) with the module channel in local_channel
   (BB3P_SCPI_NO_CHANNEL for the module), it is not in the BB3+ command tree */
#define BB3P_SCPI_ADDRESSING_INTERNAL             7

/*
    Tags 6 - 12 were used by the trigger (TRIGGER_STATE, _MODULE_FLAGS,
    _EXECUTION, _FINISHED, _ERROR), DATETIME and RESET, replaced by the SCPI
    commands (see "Module SCPI used by BB3+" below).
*/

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
    Tags 1000 - 1016 were used by the power channels (POWER_STATE, events,
    lists, the channel index) and CHANNEL_VALUE, replaced by the SCPI commands.
*/

/*
    Module SCPI used by BB3+.

    SCPI is the only standard way to control and query a module: BB3+ itself
    uses the module SCPI commands, the same ones an external application
    reaches through BB3+ (BB3+ calls them directly, without its SCPI parser,
    see dib-scpi-client.h). A module that has a feature implements the
    commands of the feature, BB3+ finds them in the module metadata. The
    commands with the "internal" addressing (BB3P_SCPI_ADDRESSING_INTERNAL) are
    called only by BB3+, they are not in the BB3+ command tree (BB3+ has its
    own commands with these names, e.g. *RST, INITiate).

    The module handles everything time critical itself (protections, faults),
    BB3+ only informs the user (GUI, event log, SCPI status), with a delay.

    Channels (internal). The module channels are not in the metadata, BB3+
    reads them at boot, right after the assets, with a blocking exchange (its
    threads are not running yet):

        SYSTem:CHANnel:CATalog?      nr1 for every module channel, in the order
                                     of the module channel indexes: the type
                                     of the channel (BB3P_CHANNEL_TYPE_...)

    A module without the command has no channels (e.g. a module with only its
    GUI pages). BB3+ numbers the power channels (CHn, in the order of the
    slots) and gives the other channels their default labels (AIN1, DOUT, ...)
    from the types.

    Status and events (internal), BB3+ polls them every 100 ms and at once
    before it answers its status queries (*STB?, STATus:...:CONDition? and
    :EVENt?), so they show the module status after the preceding commands:

        *STB?                        nr1, status byte BB3P_STB_...: one round
                                     trip per poll while nothing changed
        STATus:INSTrument:ISUMmary?  4 x nr1 for every module channel: QUES
                                     condition, QUES event, OPER condition,
                                     OPER event (BB3 INSTrument summary bits,
                                     BB3P_QUES_... and BB3P_OPER_...); the
                                     event registers latch the bits that went
                                     to 1 and are cleared by this query
        SYSTem:EVENt[:NEXT]?         nr1 type (BB3P_EVENT_TYPE_..., NONE if
                                     the queue is empty), nr1 module channel
                                     (BB3P_SCPI_NO_CHANNEL for the module),
                                     quoted-string text without the channel
                                     (e.g. "OCP tripped"), BB3+ adds it

    BB3+ puts the events in its event log and publishes them on MQTT. An error
    is also shown on the display, with a button that opens the slot settings
    page of the module; if its channel is tripped (OVP, OCP, OPP) the message
    closes when the trip is cleared.

    See bb3p-status.h (the module side, shared by the modules).

    Trigger (internal). BB3+ runs the trigger subsystem (INITiate, TRIGger,
    ABORt, the delay and the sources) and drives the modules:

        INITiate[:IMMediate]   the module checks its channels in a non-fixed
                               trigger mode (lists, ramps, function generator)
                               and waits for the trigger (state INITIATED),
                               the error otherwise (e.g. tripped protection,
                               incompatible transient modes); with all the
                               channels in the fixed mode it stays IDLE
        *TRG                   "apply on DIB SYNC": the execution starts at
                               the DIB SYNC pulse that follows the next
                               DIB_SYNC field, so all the modules triggered
                               together start at the same moment
        ABORt                  stops the execution, back to IDLE
        TRIGger:STATe?         nr1, BB3P_TRIGGER_STATE_...: BB3+ polls it
                               every 10 ms while the execution runs, FINISHED
                               when all the module outputs finished (lists,
                               ramps; the function generator runs until
                               ABORt)

    The BB3+ INITiate (immediate trigger, no delay) and *TRG return after the
    DIB SYNC pulse, when the module outputs have started.

    While the state is not IDLE the trigger modes can't be changed (as in BB3,
    SCPI error 308).

    Reset and time (internal): *RST (the module resets its channels to the
    defaults, as BB3 *RST; BB3+ sends it at its own *RST and boot, its *RST
    returns after the modules reset), SYSTem:DATE <year>,<month>,<day> and
    SYSTem:TIME <hour>,<minute>,<second> (BB3+ local time, sent after connect
    and then every minute, e.g. for the calibration date).

    Lists (power channels). BB3+ keeps the lists (LIST:VOLTage, :CURRent,
    :DWELl, :COUNt, the list files) and turns them into a flat sequence of
    steps (step k is the point k % longest list length, a shorter list
    repeats), checked against the limits before INITiate. The module executes
    the steps from a small buffer in real time from the trigger start, BB3+
    keeps refilling it:

        [SOURce#]:LIST:BUFFer:CAPability?   nr1 buffer size in steps, nr3 min
                                            dwell, nr3 max dwell
        [SOURce#]:LIST:BUFFer:DEFine <steps>,<max current>,<first U>,
            <first I>,<last U>,<last I>[,<cyclic length>]
                                            before the run: steps 0 is
                                            infinite, the max current selects
                                            the current range, the first and
                                            the last step are for
                                            TRIGger:EXIT:CONDition; with the
                                            cyclic length (if the steps fit in
                                            the buffer) BB3+ sends them once
                                            and the module loops over them
        [SOURce#]:LIST:BUFFer:DATA <first step>,<block>
                                            steps from first step, block is
                                            N x (f32 U, f32 I, f32 dwell),
                                            little endian; the module takes
                                            only the steps it needs and has
                                            room for, so a chunk can be sent
                                            again
        [SOURce#]:LIST:BUFFer:STATe?        nr1 step being executed, nr1 next
                                            step needed, nr1 free steps in the
                                            buffer, boolean underrun

    Underrun: when the next step is not in the buffer at the end of a dwell,
    the module aborts the run, applies the exit condition, sets
    BB3P_QUES_LIST_UNDERRUN and pushes an error event. The output is never
    left undefined.

    Function generator. The waveforms are run by the module from its trigger
    start, BB3+ runs the function generator page and edits them with the
    module commands ({VOLTage|CURRent}:MODE, {VOLTage|CURRent}:FUNCtion:...,
    SOURce:DIGital:MODE and SOURce:DIGital:FUNCtion:... with the pin), the
    queries accept MIN, MAX and DEF (they depend on the current mode and
    range). The resources of a channel:

        SYSTem:CHANnel:FUNCtion[:CATalog]? [<channel list>]
                    pairs of quoted-string: the type ("U", "I", "UI" - voltage
                    or current by SOURce:FUNCtion, "DIG" - a digital pin) and
                    the default label

    Measurements. MEASure:TEMPerature? [<channel list>] (nr3 Celsius) where
    the module measures it, BB3+ polls it for the fan and the GUI. The live
    values (U, I, AIN, DIN) are the sampled custom fields, streamed, with the
    measurement in their metadata (BB3P_MEASUREMENT_...), so BB3+ (data
    logging, YT) finds the stream of a channel measurement without the field
    name.
*/

/* SYSTem:CHANnel:CATalog? (internal): the type of a module channel */
#define BB3P_CHANNEL_TYPE_POWER          0
#define BB3P_CHANNEL_TYPE_DIGITAL_INPUT  1
#define BB3P_CHANNEL_TYPE_DIGITAL_OUTPUT 2
#define BB3P_CHANNEL_TYPE_ANALOG_INPUT   3
#define BB3P_CHANNEL_TYPE_ANALOG_OUTPUT  4
#define BB3P_CHANNEL_TYPE_PWM_SOURCE     5
#define BB3P_CHANNEL_TYPE_RELAY          6
#define BB3P_CHANNEL_TYPE_ROUTE          7
#define BB3P_CHANNEL_TYPE_TEMPERATURE    8

/* status byte, *STB? (internal) */
#define BB3P_STB_EAV  (1U << 2) /* event queue not empty, SYSTem:EVENt? */
#define BB3P_STB_QUES (1U << 3) /* QUEStionable status of a channel changed */
#define BB3P_STB_OPER (1U << 7) /* OPERation status of a channel changed */

/* SYSTem:EVENt? (internal) */
#define BB3P_EVENT_TYPE_NONE    0
#define BB3P_EVENT_TYPE_INFO    1
#define BB3P_EVENT_TYPE_WARNING 2
#define BB3P_EVENT_TYPE_ERROR   3

/* QUEStionable INSTrument summary bits of a channel, as in BB3 */
#define BB3P_QUES_VOLT          (1U << 0)
#define BB3P_QUES_CURR          (1U << 1)
#define BB3P_QUES_TEMP          (1U << 4)
#define BB3P_QUES_RPOL          (1U << 7)  /* remote sense reverse polarity */
#define BB3P_QUES_OVP           (1U << 8)
#define BB3P_QUES_OCP           (1U << 9)
#define BB3P_QUES_OPP           (1U << 10)
#define BB3P_QUES_LIST_UNDERRUN (1U << 11)
#define BB3P_QUES_FAULT         (1U << 12) /* channel fault (e.g. power not OK) */

/* OPERation INSTrument summary bits of a channel, as in BB3 */
#define BB3P_OPER_CALI          (1U << 0)  /* calibrating */
#define BB3P_OPER_TRIG          (1U << 5)  /* waiting for trigger */
#define BB3P_OPER_CV            (1U << 8)
#define BB3P_OPER_CC            (1U << 9)
#define BB3P_OPER_OE_OFF        (1U << 10) /* output disabled */
#define BB3P_OPER_RSENS_ON      (1U << 12)
#define BB3P_OPER_RPROG_ON      (1U << 13)

/* TRIGger:STATe? (internal) */
#define BB3P_TRIGGER_STATE_IDLE      0
#define BB3P_TRIGGER_STATE_INITIATED 1
#define BB3P_TRIGGER_STATE_EXECUTING 2
#define BB3P_TRIGGER_STATE_FINISHED  3

/* measurement of a sampled custom field (in the metadata) */
#define BB3P_MEASUREMENT_NONE    0
#define BB3P_MEASUREMENT_VOLTAGE 1 /* MEASure:VOLTage */
#define BB3P_MEASUREMENT_CURRENT 2 /* MEASure:CURRent */
#define BB3P_MEASUREMENT_POWER   3 /* MEASure:POWer */
#define BB3P_MEASUREMENT_ANALOG  4 /* voltage or current, by SENSe:FUNCtion */
#define BB3P_MEASUREMENT_DIGITAL 5 /* MEASure:DIGital, bit field */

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