#if 0

#include <stdbool.h>
#include <eez/core/os.h>
#include "../bb3-plus/firmware.h"

#ifdef __EMSCRIPTEN__
void startEmscripten();
#endif

void init() {
    firmware_init();
}

int main() {
#ifdef __EMSCRIPTEN__
    startEmscripten();
#else
    init();

    while (!eez::g_shutdown) {
        firmware_tick();
        osDelay(1);
    }
#endif
    return 0;
}

#ifdef __EMSCRIPTEN__
#include <stdio.h>
#include <emscripten.h>

extern void eez_system_tick();

static int g_initialized = false;

// clang-format off
void mountFileSystem() {
    EM_ASM(
        FS.mkdir("/eez-flow-template-sdl");
        FS.mount(IDBFS, {}, "/eez-flow-template-sdl");

        //Module.print("start file sync..");

        //flag to check when data are synchronized
        Module.syncdone = 0;

        FS.syncfs(true, function(err) {
            assert(!err);
            //Module.print("end file sync..");
            Module.syncdone = 1;
        });
    , 0);
}
// clang-format on

EM_PORT_API(void) mainLoop() {
    if (emscripten_run_script_int("Module.syncdone") == 1) {
        if (!g_initialized) {
            g_initialized = true;
            init();
        } else {
            eez_system_tick();

            // clang-format off
            EM_ASM(
                if (Module.syncdone) {
                    //Module.print("Start File sync..");
                    Module.syncdone = 0;

                    FS.syncfs(false, function(err) {
                        assert(!err);
                        //Module.print("End File sync..");
                        Module.syncdone = 1;
                    });
                }
            , 0);
            // clang-format on
        }
    }
}

void startEmscripten() {
    mountFileSystem();
}
#endif

#include <SDL.h>

#endif