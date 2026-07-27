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
*/
#define BB3P_FIELD_TAG_TRIGGER_STATE        6 /* u8, BB3P_TRIGGER_STATE_... */
#define BB3P_FIELD_TAG_TRIGGER_MODULE_FLAGS 7 /* u8, bitfield BB3P_TRIGGER_... */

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
    Power channel fields.
    When sending channel fields, channel index (u8) is sent after field tag and before field value.
*/
#define BB3P_FIELD_TAG_POWER_FLAGS_OUTPUT 1000 /* u8, bitfield POWER_FLAG_OUTPUT_... */
#define BB3P_FIELD_TAG_POWER_FLAGS_INPUT 1001 /* u8, bitfield POWER_FLAG_INPUT_... */
#define BB3P_FIELD_TAG_POWER_U_OUTPUT 1002 /* struct OutputValue */
#define BB3P_FIELD_TAG_POWER_I_OUTPUT 1003 /* struct OutputValue */
#define BB3P_FIELD_TAG_POWER_U_MON 1004 /* int32_t, signed ADC value */
#define BB3P_FIELD_TAG_POWER_I_MON 1005 /* int32_t, signed ADC value */
#define BB3P_FIELD_TAG_POWER_U_MON_DAC 1006 /* int32_t, signed ADC value */
#define BB3P_FIELD_TAG_POWER_I_MON_DAC 1007 /* int32_t, signed ADC value */
/* 
   ADC values: <uint16_t: number of U_mon and I_mon values N><U_mon1><I_mon1><U_mon2><I_mon2>...<U_monN><I_monN>.
   Each U_mon, I_mon value data size (16bit, 24bit, 32bit, signed/usigned) depends on DIB Module.
*/
#define BB3P_FIELD_TAG_POWER_ADC_VALUES 1008
/*
   DAC values currently set by the module, sent by the module (uint32_t, raw DAC code, same scale as
   OutputValue value_dac). They differ from the last U_OUTPUT/I_OUTPUT value when the module executes a
   RAMP or WAVEFORM, so BB3+ uses them to update U set and I set while a ramp/waveform is active.
*/
#define BB3P_FIELD_TAG_POWER_U_SET_DAC 1009 /* uint32_t */
#define BB3P_FIELD_TAG_POWER_I_SET_DAC 1010 /* uint32_t */

/*
    Diagnostic fields, sent by the module.
    These are module fields, i.e. channel index is not sent.
*/
#define BB3P_FIELD_TAG_DIAG_ADC_SPS_RATE 10000 /* uint32_t, measured ADC samples per second */
#define BB3P_FIELD_TAG_DIAG_SPI_TRANSFER_RATE 10001 /* uint32_t, measured SPI transfers per second */
#define BB3P_FIELD_TAG_DIAG_ADC_SAMPLES_SKIPPED 10002 /* uint32_t, total number of ADC samples skipped (not sent in POWER_ADC_VALUES) because the module fell too far behind, wraps around */

/*
Custom flags starts from here.
*/
#define BB3P_CUSTOM_FIELD_TAG_START   50000

/*
Power channel specific section.
*/

#define BB3P_POWER_FLAG_OUTPUT_OE                 (1U << 0)
#define BB3P_POWER_FLAG_OUTPUT_CURRENT_RANGE      (1U << 1)  // 0: HI, 1: LOW
#define BB3P_POWER_FLAG_OUTPUT_OVP_EN             (1U << 2)
#define BB3P_POWER_FLAG_OUTPUT_REMOTE_SENSE       (1U << 3)
#define BB3P_POWER_FLAG_OUTPUT_REMOTE_PROGRAMMING (1U << 4)

#define BB3P_POWER_FLAG_INPUT_RSENSE_ERR  (1U << 0) /* active high: set means remote sense reverse polarity error */
#define BB3P_POWER_FLAG_INPUT_PWRGOOD     (1U << 1)
#define BB3P_POWER_FLAG_INPUT_CC_ACTIVE   (1U << 2)
#define BB3P_POWER_FLAG_INPUT_CV_ACTIVE   (1U << 3)
#define BB3P_POWER_FLAG_INPUT_OVP_FAULT   (1U << 4)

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