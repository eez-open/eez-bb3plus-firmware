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

#include <eez/conf-internal.h>

#if defined(EEZ_PLATFORM_SIMULATOR)

#include <eez/core/os.h>

#include <bb3/platform/firmware_upload.h>

// The simulator has no MCU to program: the upload only goes through the
// steps, so the system update sequence (system_update.cpp) and its page can
// be tried. A module library is replaced by changing slot_types.txt, the
// resync after the update reads it again.

namespace eez {
namespace platform {
namespace firmware_upload {

static void simulateStep(const Listener &listener, const char *step, uint32_t total, uint32_t durationMs) {
    listener.onStep(step);
    static const uint32_t NUM_PARTS = 20;
    for (uint32_t part = 1; part <= NUM_PARTS; part++) {
        sleepMs(durationMs / NUM_PARTS);
        listener.onProgress(total * part / NUM_PARTS, total);
    }
}

bool uploadModuleFirmware(int slotIndex, const system_update::FirmwareImage &image, const Listener &listener, std::string &error) {
    (void)slotIndex;

    listener.onStep("Starting the bootloader");
    sleepMs(300);
    simulateStep(listener, "Erasing", image.size(), 500);
    simulateStep(listener, "Writing", image.size(), 1500);
    simulateStep(listener, "Verifying", image.size(), 1000);
    listener.onStep("Starting the firmware");
    sleepMs(100);
    return true;
}

bool uploadSysmcuFirmware(const uint8_t *data, uint32_t size, const Listener &listener, std::string &error) {
    (void)data;

    if (size == 0 || size > SYSMCU_APP_MAX_SIZE) {
        error = "Invalid SYSMCU firmware size";
        return false;
    }

    simulateStep(listener, "Uploading", size, 1500);
    listener.onStep("Verifying");
    sleepMs(100);
    return true;
}

} // namespace firmware_upload
} // namespace platform
} // namespace eez

#endif
