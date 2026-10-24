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

#include <string.h>
#include <stdio.h>


#include <bb3/module/module.h>
#include <bb3/firmware.h>
#include <bb3/devices.h>
#include <bb3/storage/storage.h>
#include <bb3/ethernet_scpi.h>
#include <bb3/temp_sensor.h>
#include <bb3/fan.h>
#include <bb3/module/module-scpi-client.h>

namespace eez {
namespace devices {

static_assert(DEVICE_ID_SLOT1 + NUM_SLOTS - 1 == DEVICE_ID_SLOT5, "a DEVICE_ID_SLOTn for each slot");
static_assert(DEVICE_ID_CH1 + CH_MAX - 1 == DEVICE_ID_CH6, "a DEVICE_ID_CHn for each channel");

scpi_choice_def_t g_deviceChoice[] = {
    { "STORage", DEVICE_ID_STORAGE },
    { "ETHernet", DEVICE_ID_ETHERNET },
    { "FAN", DEVICE_ID_FAN },
    { "SYSMCUTemp", DEVICE_ID_SYSMCU_TEMP },
    { "CM5Temp", DEVICE_ID_CM5_TEMP },
    { "CH1Temp", DEVICE_ID_CH1_TEMP },
    { "CH2Temp", DEVICE_ID_CH2_TEMP },
    { "CH3Temp", DEVICE_ID_CH3_TEMP },
    { "CH4Temp", DEVICE_ID_CH4_TEMP },
    { "CH5Temp", DEVICE_ID_CH5_TEMP },
    { "CH6Temp", DEVICE_ID_CH6_TEMP },
    { "CH1", DEVICE_ID_CH1 },
    { "CH2", DEVICE_ID_CH2 },
    { "CH3", DEVICE_ID_CH3 },
    { "CH4", DEVICE_ID_CH4 },
    { "CH5", DEVICE_ID_CH5 },
    { "CH6", DEVICE_ID_CH6 },
    { "SLOT1", DEVICE_ID_SLOT1 },
    { "SLOT2", DEVICE_ID_SLOT2 },
    { "SLOT3", DEVICE_ID_SLOT3 },
    { "SLOT4", DEVICE_ID_SLOT4 },
    { "SLOT5", DEVICE_ID_SLOT5 },
    SCPI_CHOICE_LIST_END    
};

bool getDevice(int deviceIndex, Device &device) {
    int i = 0;

    if (deviceIndex == i++) {
        device.id = DEVICE_ID_STORAGE;
        stringCopy(device.name, sizeof(device.name), "Storage");
        device.installed = true;
        device.testResult = storage::g_testResult;
        return true;
    } 
    
    if (deviceIndex == i++) {
        device.id = DEVICE_ID_ETHERNET;
        stringCopy(device.name, sizeof(device.name), "Ethernet");
        device.installed = true;
        device.testResult = ethernet::g_testResult;
        return true;
    } 
    
    if (deviceIndex == i++) {
        device.id = DEVICE_ID_FAN;
        stringCopy(device.name, sizeof(device.name), "Fan");
        device.installed = fan::g_testResult != TEST_SKIPPED;
        device.testResult = fan::g_testResult;
        return true;
    }

    if (deviceIndex == i++) {
        device.id = DEVICE_ID_SYSMCU_TEMP;
        stringCopy(device.name, sizeof(device.name), "SYSMCU temp");
        device.installed = temp_sensor::sensors[temp_sensor::SYSMCU].isInstalled();
        device.testResult = temp_sensor::sensors[temp_sensor::SYSMCU].testResult;
        return true;
    }

    if (deviceIndex == i++) {
        device.id = DEVICE_ID_CM5_TEMP;
        stringCopy(device.name, sizeof(device.name), "CM5 temp");
        device.installed = temp_sensor::sensors[temp_sensor::CM5].isInstalled();
        device.testResult = temp_sensor::sensors[temp_sensor::CM5].testResult;
        return true;
    }

    for (int powerChannelIndex = 0; powerChannelIndex < CH_MAX; powerChannelIndex++) {
        if (deviceIndex == i++) {
            device.id = (DeviceId)(DEVICE_ID_CH1_TEMP + powerChannelIndex);
            snprintf(device.name, sizeof(device.name), "CH%d temp", powerChannelIndex + 1);
            if (powerChannelIndex < CH_NUM) {
                // measured by the module, NAN if it can't
                float temperature;
                bool measured = !modules::ScpiClient(power_channels::getChannelAddress(powerChannelIndex)).queryNumber("MEAS:TEMP?", temperature) && !isNaN(temperature);
                device.installed = true;
                device.testResult = measured ? TEST_OK : TEST_NONE;
            } else {
                device.installed = false;
                device.testResult = TEST_NONE;
            }
            return true;
        }
    }

    for (int powerChannelIndex = 0; powerChannelIndex < CH_MAX; powerChannelIndex++) {
        if (deviceIndex == i++) {
            device.id = (DeviceId)(DEVICE_ID_CH1 + powerChannelIndex);
            snprintf(device.name, sizeof(device.name), "CH%d", powerChannelIndex + 1);
            if (powerChannelIndex < CH_NUM) {
                device.installed = true;
                device.testResult = power_channels::isOk(powerChannelIndex) ? TEST_OK : TEST_FAILED;
            } else {
                device.installed = false;
                device.testResult = TEST_NONE;
            }
            return true;
        }
    }

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (deviceIndex == i++) {
            device.id = (DeviceId)(DEVICE_ID_SLOT1 + slotIndex);
            snprintf(device.name, sizeof(device.name), "SLOT%d", slotIndex + 1);
            device.installed = g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE;
            device.testResult = g_slots[slotIndex]->getTestResult();
            return true;
        }
    }

    return false;
}

const char *getInstalledString(bool installed) {
    if (installed)
        return "installed";
    return "not installed";
}

const char *getTestResultString(TestResult testResult) {
    if (testResult == TEST_FAILED)
        return "failed";
    if (testResult == TEST_OK)
        return "passed";
    if (testResult == TEST_CONNECTING)
        return "testing";
    if (testResult == TEST_SKIPPED)
        return "skipped";
    if (testResult == TEST_WARNING)
        return "warning";
    return "none";
}

} // namespace devices
} // namespace eez
