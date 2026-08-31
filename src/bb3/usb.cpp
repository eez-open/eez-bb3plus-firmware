/*
* EEZ Generic Firmware
* Copyright (C) 2020-present, Envox d.o.o.
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.

* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.

* You should have received a copy of the GNU General Public License
* along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <eez/conf-internal.h>

#include <bb3/keyboard.h>
#include <bb3/mouse.h>
#include <bb3/debug_log.h>
#include <bb3/usb.h>

#include <eez/gui/gui.h>
#include <eez/gui/thread.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/persist_conf.h>
#include <bb3/psu/serial_psu.h>

#include <bb3/psu/gui/psu.h>

int g_usbMode = USB_MODE_DISABLED;
int g_otgMode = USB_MODE_DISABLED;
int g_usbDeviceClass = USB_DEVICE_CLASS_VIRTUAL_COM_PORT;

namespace eez {
namespace usb {

void init() {
    psu::serial::g_testResult = TEST_SKIPPED;
    selectUsbMode(psu::persist_conf::getUsbMode(), g_otgMode);
}

void selectUsbMode(int usbMode, int otgMode) {
    if (g_usbMode == usbMode && g_otgMode == otgMode) {
        return;
    }

#if defined(EEZ_PLATFORM_SIMULATOR) && !defined(__EMSCRIPTEN__)
    if (g_usbMode == USB_MODE_HOST || g_usbMode == USB_MODE_OTG) {
        SDL_ShowCursor(SDL_ENABLE);
        SDL_CaptureMouse(SDL_FALSE);
    }
#endif

#if EEZ_PLATFORM_CM5_RASPI
    g_usbMode = USB_MODE_DISABLED;
#else
    g_usbMode = usbMode;
#endif
    g_otgMode = otgMode;

#if defined(EEZ_PLATFORM_SIMULATOR) && !defined(__EMSCRIPTEN__)
    if (g_usbMode == USB_MODE_HOST || g_usbMode == USB_MODE_OTG) {
        SDL_ShowCursor(SDL_DISABLE);
        SDL_CaptureMouse(SDL_TRUE);
    }
#endif

    psu::persist_conf::setUsbMode(g_usbMode);

    if (isVirtualComPortActive()) {
        psu::serial::initScpi();
    }

    psu::serial::g_testResult = g_usbMode != USB_MODE_DISABLED ? TEST_OK : TEST_SKIPPED;

    using namespace eez::gui;
    sendMessageToGuiThread(eez::psu::gui::GUI_QUEUE_MESSAGE_MOUSE_DISCONNECTED);
}

void selectUsbDeviceClass(int usbDeviceClass) {
    if (g_usbDeviceClass == usbDeviceClass) {
        return;
    }
    
    if (g_usbMode == USB_MODE_DEVICE || (g_usbMode == USB_MODE_OTG && g_otgMode == USB_MODE_DEVICE)) {

        g_usbDeviceClass = usbDeviceClass;

        if (g_usbDeviceClass == USB_DEVICE_CLASS_VIRTUAL_COM_PORT) {
            psu::serial::initScpi();
        }
    } else {
        g_usbDeviceClass = usbDeviceClass;
    }
}

bool isVirtualComPortActive() {
    return (g_usbMode == USB_MODE_DEVICE || (g_usbMode == USB_MODE_OTG && g_otgMode == USB_MODE_DEVICE)) && g_usbDeviceClass == USB_DEVICE_CLASS_VIRTUAL_COM_PORT;
}

bool isMassStorageActive() {
    return (g_usbMode == USB_MODE_DEVICE || (g_usbMode == USB_MODE_OTG && g_otgMode == USB_MODE_DEVICE)) && g_usbDeviceClass == USB_DEVICE_CLASS_MASS_STORAGE_CLIENT;
}

bool isOtgHostModeDetected() {
    return false;
}

} // usb
} // eez
