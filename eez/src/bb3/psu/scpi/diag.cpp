/*
 * EEZ Modular Firmware
 * Copyright (C) 2015-present, Envox d.o.o.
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

#include <stdio.h>

#include <bb3/system.h>
#include <bb3/index.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/datetime.h>
#include <bb3/psu/devices.h>
#include <bb3/psu/scpi/psu.h>
#include <bb3/psu/temperature.h>

#if OPTION_FAN
#include <bb3/fan.h>
#endif

namespace eez {
namespace psu {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_diagnosticInformationTestQ(scpi_t *context) {
    int32_t deviceId = -1;
    if (!SCPI_ParamChoice(context, devices::g_deviceChoice, &deviceId, false)) {
        if (SCPI_ParamErrorOccurred(context)) {
            return SCPI_RES_ERR;
        }
    }

    if (deviceId == -1) {
        char buffer[128] = { 0 };
        devices::Device device;
        for (int i = 0; devices::getDevice(i, device); ++i) {
            snprintf(buffer, sizeof(buffer), "%d, %s, %s, %s",
                device.testResult ? (int)device.testResult : TEST_SKIPPED, device.name,
                devices::getInstalledString(device.installed),
                devices::getTestResultString(device.testResult));
            SCPI_ResultText(context, buffer);
        }
    } else {
        devices::Device device;
        for (int i = 0; devices::getDevice(i, device); ++i) {
            if (device.id == (devices::DeviceId)deviceId) {
                SCPI_ResultInt(context, device.testResult);
                return SCPI_RES_OK;
            }
        }
        SCPI_ResultInt(context, TEST_NONE);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_diagnosticInformationRegsQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
    return SCPI_RES_ERR;
}

} // namespace scpi
} // namespace psu
} // namespace eez
