#ifndef BB3_DIB_MODULE_H
#define BB3_DIB_MODULE_H

#include <inttypes.h>

/*
All predefined BB3+ field tags.
*/

#define BB3_FIELD_TAG_NONE    0 /* void */

#define BB3_FIELD_TAG_ASSETS   1 /* blob */

/* Power channel fields. */
#define BB3_FIELD_TAG_POWER_FLAGS_OUTPUT 2 /* u8, bitfield POWER_FLAG_OUTPUT_... */
#define BB3_FIELD_TAG_POWER_FLAGS_INPUT 3 /* u8, bitfield POWER_FLAG_INPUT_... */
#define BB3_FIELD_TAG_POWER_U_OUTPUT 4 /* struct OutputValue */
#define BB3_FIELD_TAG_POWER_I_OUTPUT 5 /* struct OutputValue */
#define BB3_FIELD_TAG_POWER_U_MON_ 6 /* uint32_t */
#define BB3_FIELD_TAG_POWER_I_MON 7 /* uint32_t */
#define BB3_FIELD_TAG_POWER_U_MON_DAC 8 /* uint32_t */
#define BB3_FIELD_TAG_POWER_I_MON_DAC 9 /* uint32_t */

/*
Custom flags starts from here.
*/
#define BB3_CUSTOM_FIELD_TAG_START   50000

/*
Power channel specific section.
*/

#define BB3_POWER_FLAG_OUTPUT_OE         (1U << 0)
#define BB3_POWER_FLAG_OUTPUT_CURR_RANGE (1U << 1)
#define BB3_POWER_FLAG_OUTPUT_OVP_EN     (1U << 2)

#define BB3_POWER_FLAG_INPUT_RSENSE_ERR  (1U << 0)
#define BB3_POWER_FLAG_INPUT_PWRGOOD     (1U << 1)
#define BB3_POWER_FLAG_INPUT_CC_ACTIVE   (1U << 2)
#define BB3_POWER_FLAG_INPUT_CV_ACTIVE   (1U << 3)
#define BB3_POWER_FLAG_INPUT_OVP_FAULT   (1U << 4)

enum {
	BB3_OUTPUT_VALUE_MODE_FIXED,
	BB3_OUTPUT_VALUE_MODE_RAMP,
	BB3_OUTPUT_VALUE_MODE_WAVEFORM,
};

enum {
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
} BB3_OutputValue;

/*
In-process communication using dynamic linking mechanisms.
*/

typedef struct {
    uint16_t module_type;
    const char* name;

    void *(*create_module_context)();
    void (*destroy_module_context)(void *module_context);

    int (*transmit)(void *module_context, uint8_t* in_data, uint8_t* out_data, int data_length);
} BB3_DIBModuleLibrary;

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define BB3_DLLEXPORT EMSCRIPTEN_KEEPALIVE
#elif _WIN32
#define BB3_DLLEXPORT __declspec(dllexport)
#else
#define BB3_DLLEXPORT
#endif

BB3_DLLEXPORT BB3_DIBModuleLibrary *BB3_get_dib_module_library();

#endif // BB3_DIB_MODULE_H