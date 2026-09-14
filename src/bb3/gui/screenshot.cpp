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

#include <stdio.h>

#include <atomic>

#include <eez/core/os.h>
#include <eez/core/sound.h>
#include <eez/fs/fs.h>
#include <eez/gui/gui.h>

#include <bb3/firmware.h>
#include <bb3/tasks.h>
#include <bb3/datetime.h>
#include <bb3/event_queue.h>
#include <bb3/sd_card.h>
#include <bb3/scpi/scpi.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/libs/image/jpeg.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/screenshot.h>

namespace eez {
namespace gui {

// how long saving the file is retried
static const uint32_t SAVE_TIMEOUT_MS = 2000;

static std::atomic<bool> g_screenshotGenerating;

void takeScreenshot() {
    if (!g_screenshotGenerating.exchange(true)) {
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_SCREENSHOT);
    }
}

static bool writeFile(const char *filePath, const unsigned char *imageData, size_t imageDataSize) {
    File file;
    if (!file.open(filePath, FILE_CREATE_ALWAYS | FILE_WRITE)) {
        return false;
    }
    if (file.write(imageData, imageDataSize) != imageDataSize) {
        file.close();
        return false;
    }
    return file.close();
}

static void doSaveScreenshot() {
    if (!sd_card::isMounted(nullptr, nullptr)) {
        scpi::generateError(SCPI_ERROR_MISSING_MASS_MEDIA);
        return;
    }

    if (dlog_record::isExecuting() && dlog_record::g_recordingParameters.period < 1.0f) {
        g_deviceAppContext.infoMessage("Taking a screenshot is not possible during DLOG recording.");
        return;
    }

    sound::playShutter();

    const uint8_t *screenshotPixels = display::takeScreenshot();

    unsigned char *imageData;
    size_t imageDataSize;
    if (jpegEncode(screenshotPixels, &imageData, &imageDataSize)) {
        event_queue::pushEvent(SCPI_ERROR_OUT_OF_MEMORY_FOR_REQ_OP);
        display::releaseScreenshot();
        return;
    }

    char fileName[64];
    if (!datetime::getDateTimeAsFileName(fileName, sizeof(fileName))) {
        snprintf(fileName, sizeof(fileName), "screenshot_%u", (unsigned)millis());
    }

    char filePath[MAX_PATH_LENGTH + 1];
    snprintf(filePath, sizeof(filePath), "%s/%s.jpg", SCREENSHOTS_DIR, fileName);

    uint32_t startMs = millis();
    while (!writeFile(filePath, imageData, imageDataSize)) {
        if (millis() - startMs >= SAVE_TIMEOUT_MS) {
            display::releaseScreenshot();
            event_queue::pushEvent(SCPI_ERROR_MASS_STORAGE_ERROR);
            return;
        }
        sleepMs(10);
    }

    display::releaseScreenshot();
    g_deviceAppContext.infoMessage("Screenshot saved");
    event_queue::pushEvent(event_queue::EVENT_INFO_SCREENSHOT_SAVED);
    onSdCardFileChangeHook(filePath);
}

void saveScreenshot() {
    doSaveScreenshot();
    g_screenshotGenerating = false;
}

} // namespace gui
} // namespace eez
