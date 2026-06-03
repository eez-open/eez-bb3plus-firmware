#ifndef BB3_DIB_MODULE_H
#define BB3_DIB_MODULE_H

#include <inttypes.h>

#define FIELD_TAG_ASSETS   1

typedef struct {
    uint16_t module_type;
    const char* name;

    void *(*create_module_context)();
    void (*destroy_module_context)(void *module_context);

    int (*transmit)(void *module_context, uint8_t* in_data, uint8_t* out_data, int data_length);
} dib_module_library_t;

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define DLLEXPORT EMSCRIPTEN_KEEPALIVE
#elif _WIN32
#define DLLEXPORT __declspec(dllexport)
#else
#define DLLEXPORT
#endif

DLLEXPORT dib_module_library_t *get_dib_module_library();

#endif // BB3_DIB_MODULE_H