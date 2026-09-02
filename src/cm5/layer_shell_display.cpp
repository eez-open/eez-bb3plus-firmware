/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "layer_shell_display.h"

#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>
#include <vector>

#include <wayland-client.h>
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

#include <eez/platform/simulator/events.h>

namespace eez::cm5 {

struct Output {
    wl_output *handle;
    std::string name;
};

struct LayerShellDisplay {
    wl_display *display;
    wl_registry *registry;
    wl_compositor *compositor;
    wl_shm *shm;
    zwlr_layer_shell_v1 *layerShell;
    wl_seat *seat;
    wl_pointer *pointer;
    std::vector<Output> outputs;
    wl_surface *surface;
    zwlr_layer_surface_v1 *layerSurface;
    wl_buffer *buffer;
    void *bufferData;
    size_t bufferSize;
    bool configured;
    bool bufferBusy;
};

static LayerShellDisplay g_layerShellDisplay;

static void outputGeometry(void *, wl_output *, int32_t, int32_t, int32_t, int32_t, int32_t, const char *, const char *, int32_t) {}
static void outputMode(void *, wl_output *, uint32_t, int32_t, int32_t, int32_t) {}
static void outputDone(void *, wl_output *) {}
static void outputScale(void *, wl_output *, int32_t) {}
static void outputName(void *data, wl_output *output, const char *name) {
    auto &outputs = static_cast<LayerShellDisplay *>(data)->outputs;
    for (auto &entry : outputs) {
        if (entry.handle == output) {
            entry.name = name;
            return;
        }
    }
}
static void outputDescription(void *, wl_output *, const char *) {}

static const wl_output_listener g_outputListener = {
    outputGeometry,
    outputMode,
    outputDone,
    outputScale,
    outputName,
    outputDescription
};

static void pointerEnter(void *, wl_pointer *, uint32_t, wl_surface *, wl_fixed_t x, wl_fixed_t y) {
    platform::simulator::g_mouseX = wl_fixed_to_int(x);
    platform::simulator::g_mouseY = wl_fixed_to_int(y);
}
static void pointerLeave(void *, wl_pointer *, uint32_t, wl_surface *) {}
static void pointerMotion(void *, wl_pointer *, uint32_t, wl_fixed_t x, wl_fixed_t y) {
    platform::simulator::g_mouseX = wl_fixed_to_int(x);
    platform::simulator::g_mouseY = wl_fixed_to_int(y);
}
static void pointerButton(void *, wl_pointer *, uint32_t, uint32_t, uint32_t button, uint32_t state) {
    if (button == BTN_LEFT) {
        platform::simulator::g_mouseButton1IsPressed = state == WL_POINTER_BUTTON_STATE_PRESSED;
    }
}
static void pointerAxis(void *, wl_pointer *, uint32_t, uint32_t, wl_fixed_t) {}
static void pointerFrame(void *, wl_pointer *) {}
static void pointerAxisSource(void *, wl_pointer *, uint32_t) {}
static void pointerAxisStop(void *, wl_pointer *, uint32_t, uint32_t) {}
static void pointerAxisDiscrete(void *, wl_pointer *, uint32_t, int32_t) {}
static void pointerAxisValue120(void *, wl_pointer *, uint32_t, int32_t) {}
static void pointerAxisRelativeDirection(void *, wl_pointer *, uint32_t, uint32_t) {}

static const wl_pointer_listener g_pointerListener = {
    pointerEnter,
    pointerLeave,
    pointerMotion,
    pointerButton,
    pointerAxis,
    pointerFrame,
    pointerAxisSource,
    pointerAxisStop,
    pointerAxisDiscrete,
    pointerAxisValue120,
    pointerAxisRelativeDirection
};

static void seatCapabilities(void *data, wl_seat *seat, uint32_t capabilities) {
    auto *state = static_cast<LayerShellDisplay *>(data);
    if ((capabilities & WL_SEAT_CAPABILITY_POINTER) && !state->pointer) {
        state->pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(state->pointer, &g_pointerListener, state);
    } else if (!(capabilities & WL_SEAT_CAPABILITY_POINTER) && state->pointer) {
        wl_pointer_destroy(state->pointer);
        state->pointer = nullptr;
    }
}
static void seatName(void *, wl_seat *, const char *) {}

static const wl_seat_listener g_seatListener = {
    seatCapabilities,
    seatName
};

static void registryGlobal(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version) {
    auto *state = static_cast<LayerShellDisplay *>(data);
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        state->compositor = static_cast<wl_compositor *>(wl_registry_bind(registry, name, &wl_compositor_interface, version < 4 ? version : 4));
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        state->shm = static_cast<wl_shm *>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
    } else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
        state->layerShell = static_cast<zwlr_layer_shell_v1 *>(wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, version < 4 ? version : 4));
    } else if (strcmp(interface, wl_seat_interface.name) == 0) {
        state->seat = static_cast<wl_seat *>(wl_registry_bind(registry, name, &wl_seat_interface, version < 5 ? version : 5));
        wl_seat_add_listener(state->seat, &g_seatListener, state);
    } else if (strcmp(interface, wl_output_interface.name) == 0) {
        uint32_t outputVersion = version < 4 ? version : 4;
        auto *output = static_cast<wl_output *>(wl_registry_bind(registry, name, &wl_output_interface, outputVersion));
        state->outputs.push_back({ output, "" });
        wl_output_add_listener(output, &g_outputListener, state);
    }
}

static void registryGlobalRemove(void *, wl_registry *, uint32_t) {}

static const wl_registry_listener g_registryListener = {
    registryGlobal,
    registryGlobalRemove
};

static void layerSurfaceConfigure(void *data, zwlr_layer_surface_v1 *surface, uint32_t serial, uint32_t, uint32_t) {
    auto *state = static_cast<LayerShellDisplay *>(data);
    zwlr_layer_surface_v1_ack_configure(surface, serial);
    state->configured = true;
}

static void layerSurfaceClosed(void *data, zwlr_layer_surface_v1 *) {
    static_cast<LayerShellDisplay *>(data)->configured = false;
}

static const zwlr_layer_surface_v1_listener g_layerSurfaceListener = {
    layerSurfaceConfigure,
    layerSurfaceClosed
};

static void bufferRelease(void *data, wl_buffer *) {
    static_cast<LayerShellDisplay *>(data)->bufferBusy = false;
}

static const wl_buffer_listener g_bufferListener = {
    bufferRelease
};

static int createSharedMemoryFile(size_t size) {
    char path[] = "/tmp/bb3-plus-wayland-XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) {
        return -1;
    }
    unlink(path);
    if (ftruncate(fd, size) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

bool initLayerShellDisplay(int width, int height) {
    auto &state = g_layerShellDisplay;
    state.display = wl_display_connect(nullptr);
    if (!state.display) {
        printf("Unable to connect to the Wayland display.\n");
        return false;
    }

    state.registry = wl_display_get_registry(state.display);
    wl_registry_add_listener(state.registry, &g_registryListener, &state);
    if (wl_display_roundtrip(state.display) < 0 || !state.compositor || !state.shm || !state.layerShell) {
        printf("Wayland compositor does not provide the required layer-shell interfaces.\n");
        return false;
    }
    if (wl_display_roundtrip(state.display) < 0) {
        printf("Unable to enumerate Wayland outputs.\n");
        return false;
    }

    wl_output *tftOutput = nullptr;
    for (const auto &output : state.outputs) {
        if (output.name == "HDMI-A-2") {
            tftOutput = output.handle;
            break;
        }
    }
    if (!tftOutput) {
        printf("Wayland output HDMI-A-2 was not found.\n");
        for (const auto &output : state.outputs) {
            printf("Available Wayland output: %s\n", output.name.c_str());
        }
        return false;
    }

    state.surface = wl_compositor_create_surface(state.compositor);
    state.layerSurface = zwlr_layer_shell_v1_get_layer_surface(state.layerShell, state.surface, tftOutput, ZWLR_LAYER_SHELL_V1_LAYER_TOP, "eez-bb3plus");
    zwlr_layer_surface_v1_set_size(state.layerSurface, width, height);
    zwlr_layer_surface_v1_set_anchor(state.layerSurface, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
    zwlr_layer_surface_v1_set_exclusive_zone(state.layerSurface, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(state.layerSurface, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    zwlr_layer_surface_v1_add_listener(state.layerSurface, &g_layerSurfaceListener, &state);
    wl_surface_commit(state.surface);
    if (wl_display_roundtrip(state.display) < 0 || !state.configured) {
        printf("Wayland layer-shell surface configuration failed.\n");
        return false;
    }

    state.bufferSize = (size_t)width * height * sizeof(uint32_t);
    int fd = createSharedMemoryFile(state.bufferSize);
    if (fd < 0) {
        printf("Unable to allocate the Wayland shared-memory buffer.\n");
        return false;
    }
    state.bufferData = mmap(nullptr, state.bufferSize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (state.bufferData == MAP_FAILED) {
        state.bufferData = nullptr;
        close(fd);
        printf("Unable to map the Wayland shared-memory buffer.\n");
        return false;
    }
    wl_shm_pool *pool = wl_shm_create_pool(state.shm, fd, state.bufferSize);
    state.buffer = wl_shm_pool_create_buffer(pool, 0, width, height, width * (int)sizeof(uint32_t), WL_SHM_FORMAT_ABGR8888);
    wl_buffer_add_listener(state.buffer, &g_bufferListener, &state);
    wl_shm_pool_destroy(pool);
    close(fd);
    return true;
}

void presentLayerShellDisplay(const uint32_t *pixels, int width, int height) {
    presentLayerShellDisplay(pixels, width, height, 0, 0, width, height);
}

void presentLayerShellDisplay(const uint32_t *pixels, int width, int height, int x, int y, int w, int h) {
    auto &state = g_layerShellDisplay;
    if (!state.surface || !state.buffer) {
        return;
    }

    while (state.bufferBusy) {
        if (wl_display_dispatch(state.display) < 0) {
            return;
        }
    }

    // shared-memory buffer still holds the previous frame, copy only the changed rectangle
    if (x == 0 && w == width) {
        memcpy((uint32_t *)state.bufferData + y * width, pixels + y * width, (size_t)width * h * sizeof(uint32_t));
    } else {
        for (int row = y; row < y + h; row++) {
            memcpy((uint32_t *)state.bufferData + row * width + x, pixels + row * width + x, (size_t)w * sizeof(uint32_t));
        }
    }
    wl_surface_attach(state.surface, state.buffer, 0, 0);
    wl_surface_damage_buffer(state.surface, x, y, w, h);
    wl_surface_commit(state.surface);
    state.bufferBusy = true;
    wl_display_dispatch_pending(state.display);
    wl_display_flush(state.display);
}

void pollLayerShellDisplay() {
    auto &state = g_layerShellDisplay;
    if (!state.display) {
        return;
    }

    wl_display_dispatch_pending(state.display);
    pollfd fd = { wl_display_get_fd(state.display), POLLIN, 0 };
    if (poll(&fd, 1, 0) > 0 && (fd.revents & POLLIN)) {
        wl_display_dispatch(state.display);
    } else {
        wl_display_flush(state.display);
    }
}

} // namespace eez::cm5