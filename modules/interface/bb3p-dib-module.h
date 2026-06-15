#ifndef BB3P_DIB_MODULE_H
#define BB3P_DIB_MODULE_H

#include <inttypes.h>

/*
All predefined BB3+ field tags.
*/

#define BB3P_FIELD_TAG_NONE    0 /* void */

#define BB3P_FIELD_TAG_ASSETS   1 /* blob */

/*
    Power channel fields.
    When sending channel fields, channel index (u8) is sent after field tag and before field value.
*/
#define BB3P_FIELD_TAG_POWER_FLAGS_OUTPUT 2 /* u8, bitfield POWER_FLAG_OUTPUT_... */
#define BB3P_FIELD_TAG_POWER_FLAGS_INPUT 3 /* u8, bitfield POWER_FLAG_INPUT_... */
#define BB3P_FIELD_TAG_POWER_U_OUTPUT 4 /* struct OutputValue */
#define BB3P_FIELD_TAG_POWER_I_OUTPUT 5 /* struct OutputValue */
#define BB3P_FIELD_TAG_POWER_U_MON 6 /* int32_t, signed ADC value */
#define BB3P_FIELD_TAG_POWER_I_MON 7 /* int32_t, signed ADC value */
#define BB3P_FIELD_TAG_POWER_U_MON_DAC 8 /* int32_t, signed ADC value */
#define BB3P_FIELD_TAG_POWER_I_MON_DAC 9 /* int32_t, signed ADC value */
#define BB3P_FIELD_TAG_POWER_ADC_VALUES 10 /* signed ADC values: <uint16_t: number of U_mon and I_mon values N><U_mon1><I_mon1><U_mon2><I_mon2>...<U_monN><I_monN>, each U_mon, I_mon value is int32_t*/

/*
    Diagnostic fields, sent by the module.
    These are module fields, i.e. channel index is not sent.
*/
#define BB3P_FIELD_TAG_DIAG_ADC_SPS_RATE 10000 /* uint32_t, measured ADC samples per second */
#define BB3P_FIELD_TAG_DIAG_SPI_TRANSFER_RATE 10001 /* uint32_t, measured SPI transfers per second */

/*
Custom flags starts from here.
*/
#define BB3P_CUSTOM_FIELD_TAG_START   50000

/*
Power channel specific section.
*/

#define BB3P_POWER_FLAG_OUTPUT_OE         (1U << 0)
#define BB3P_POWER_FLAG_OUTPUT_CURR_RANGE (1U << 1)
#define BB3P_POWER_FLAG_OUTPUT_OVP_EN     (1U << 2)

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