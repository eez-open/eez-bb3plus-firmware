/*
* EEZ Generic Firmware
* Copyright (C) 2018-present, Envox d.o.o.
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

#include <string.h>
#include <stdlib.h>

#include <bb3/index.h>
#include <bb3/scripting/scripting.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/trigger.h>
#include <bb3/psu/dlog_record.h>

#include <scpi/scpi.h>

#ifdef _MSC_VER
#pragma warning( push )
#pragma warning( disable : 4200)
#endif

extern "C" {
#include "modeez.h"
#include <py/objtuple.h>
#include <py/runtime.h>
}

#ifdef _MSC_VER
#pragma warning( pop ) 
#endif

using namespace eez::scripting;
using namespace eez::psu;

mp_obj_t modeez_scpi(mp_obj_t commandOrQueryText) {
    const char *resultText;
    size_t resultTextLen;
    if (!executeScpiFromMP(mp_obj_str_get_str(commandOrQueryText), &resultText, &resultTextLen)) {
        return mp_const_false;
    }

    if (resultTextLen == 0) {
        return mp_const_none;
    }

    if (resultTextLen >= 2 && resultText[0] == '"' && resultText[resultTextLen-1] == '"') {
        return mp_obj_new_str(resultText + 1, resultTextLen - 2);    
    }

    char *strEnd;
    long num = strtol(resultText, &strEnd, 10);
    if (*strEnd == 0) {
        return mp_obj_new_int(num);
    }

    return mp_obj_new_str(resultText, resultTextLen);
}

// The power channels are run by the modules, the settings are the module
// fields (see eez::psu::power_channels).

static int getPowerChannelIndex(mp_obj_t channelIndexObj) {
    int powerChannelIndex = mp_obj_get_int(channelIndexObj) - 1;
    if (powerChannelIndex < 0 || powerChannelIndex >= CH_NUM) {
        mp_raise_ValueError("Invalid channel index");
    }
    return powerChannelIndex;
}

mp_obj_t modeez_getU(mp_obj_t channelIndexObj) {
    int powerChannelIndex = getPowerChannelIndex(channelIndexObj);
    return mp_obj_new_float(power_channels::getUMonLast(powerChannelIndex));
}

mp_obj_t modeez_setU(mp_obj_t channelIndexObj, mp_obj_t value) {
    int powerChannelIndex = getPowerChannelIndex(channelIndexObj);

    if (power_channels::getTriggerMode(powerChannelIndex, 0) != eez::TRIGGER_MODE_FIXED && !trigger::isIdle()) {
        mp_raise_ValueError("Can not change transient trigger");
    }

    float voltage = (float)mp_obj_get_float(value);

    if (voltage > power_channels::get(powerChannelIndex, power_channels::SETTING_U_LIMIT)) {
        mp_raise_ValueError("Voltage limit exceeded");
    }

    if (voltage * power_channels::get(powerChannelIndex, power_channels::SETTING_I_SET) > power_channels::get(powerChannelIndex, power_channels::SETTING_P_LIMIT)) {
        mp_raise_ValueError(SCPI_ErrorTranslate(SCPI_ERROR_POWER_LIMIT_EXCEEDED));
    }

    power_channels::set(powerChannelIndex, power_channels::SETTING_U_SET, voltage);

    return mp_const_none;
}

mp_obj_t modeez_getI(mp_obj_t channelIndexObj) {
    int powerChannelIndex = getPowerChannelIndex(channelIndexObj);
    return mp_obj_new_float(power_channels::getIMonLast(powerChannelIndex));
}

mp_obj_t modeez_setI(mp_obj_t channelIndexObj, mp_obj_t value) {
    int powerChannelIndex = getPowerChannelIndex(channelIndexObj);

    if (power_channels::getTriggerMode(powerChannelIndex, 1) != eez::TRIGGER_MODE_FIXED && !trigger::isIdle()) {
        mp_raise_ValueError("Can not change transient trigger");
    }

    float current = (float)mp_obj_get_float(value);

    if (current > power_channels::get(powerChannelIndex, power_channels::SETTING_I_LIMIT)) {
        mp_raise_ValueError("Current limit exceeded");
    }

    if (power_channels::get(powerChannelIndex, power_channels::SETTING_U_SET) * current > power_channels::get(powerChannelIndex, power_channels::SETTING_P_LIMIT)) {
        mp_raise_ValueError(SCPI_ErrorTranslate(SCPI_ERROR_POWER_LIMIT_EXCEEDED));
    }

    power_channels::set(powerChannelIndex, power_channels::SETTING_I_SET, current);

    return mp_const_none;
}

mp_obj_t modeez_getOutputMode(mp_obj_t channelIndexObj) {
    int powerChannelIndex = getPowerChannelIndex(channelIndexObj);

    const char *modeStr = power_channels::isCcMode(powerChannelIndex) ? "CC" : power_channels::isCvMode(powerChannelIndex) ? "CV" : "UR";

    return mp_obj_new_str(modeStr, strlen(modeStr));
}

mp_obj_t modeez_dlogTraceData(size_t n_args, const mp_obj_t *args) {
    if (!dlog_record::isTraceExecuting()) {
        mp_raise_ValueError("DLOG trace data not started");
    }

    if (n_args == 1 && mp_obj_is_type(args[0], &mp_type_list)) {
        mp_obj_get_array(args[0], &n_args, (mp_obj_t **)&args);
    }

    if (n_args < dlog_record::g_activeRecording.parameters.numYAxes) {
        mp_raise_ValueError("Too few values");
    }

    if (n_args > dlog_record::g_activeRecording.parameters.numYAxes) {
        mp_raise_ValueError("Too many values");
    }

    float values[MAX_NUM_OF_Y_AXES];

    for (size_t i = 0; i < MIN(n_args, MAX_NUM_OF_Y_AXES); i++) {
        if (!mp_obj_is_type(args[i], &mp_type_float)) {
            mp_raise_ValueError("Argument is not float");
        }
        values[i] = (float)mp_obj_get_float(args[i]);
    }

    dlog_record::log(values);

    return mp_const_none;
}
