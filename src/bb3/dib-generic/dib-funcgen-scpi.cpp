/*
 * Copyright (C) 2026-present, Envox d.o.o.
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

#include <stdio.h>

#include <eez/conf-internal.h>

#include <scpi/scpi.h>

#include "dib-funcgen-scpi.h"

namespace eez {
namespace dib_generic {

// The SCPI mnemonics BB3+ uses for the enums of the modules (the values
// differ by module, the names don't)

// by TriggerMode
static const char *const TRIGGER_MODE_MNEMONICS[] = { "FIX", "LIST", "STEP", "FUNC" };

// by function_generator::Waveform
static const char *const WAVEFORM_MNEMONICS[] = { "NONE", "DC", "SIN", "HALF", "FULL", "TRI", "SQU", "PULS", "SAWT", "ARB" };

// by FuncgenScpi::Parameter
static const char *const PARAMETER_COMMANDS[] = { "FUNC:FREQ", "FUNC:PHAS", "FUNC:AMPL", "FUNC:OFFS", "FUNC:DUTY" };

FuncgenScpi::FuncgenScpi(ChannelAddress channelAddress, int resourceIndex, FunctionGeneratorResourceType type)
    : scpi(channelAddress)
{
    if (type == FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
        prefix = "SOUR:DIG";
        pin = resourceIndex + 1;
    } else {
        prefix = type == FUNCTION_GENERATOR_RESOURCE_TYPE_I ? "CURR" : "VOLT";
        pin = 0;
    }
}

const char *FuncgenScpi::header(const char *command, char *buffer, size_t size) const {
    snprintf(buffer, size, "%s:%s", prefix, command);
    return buffer;
}

int FuncgenScpi::set(const char *command, ScpiArg value) const {
    char buffer[32];
    if (pin) {
        return scpi.command(header(command, buffer, sizeof(buffer)), { pin, value });
    }
    return scpi.command(header(command, buffer, sizeof(buffer)), { value });
}

int FuncgenScpi::query(const char *command, const ScpiArg *special, ScpiResult &result) const {
    char buffer[32];
    header(command, buffer, sizeof(buffer));
    if (pin) {
        return special ? scpi.query(buffer, { pin, *special }, result) : scpi.query(buffer, { pin }, result);
    }
    return special ? scpi.query(buffer, { *special }, result) : scpi.query(buffer, result);
}

int FuncgenScpi::getTriggerMode(TriggerMode &triggerMode) const {
    ScpiResult result;
    int err = query("MODE?", nullptr, result);
    if (err) {
        return err;
    }
    int value;
    if (!result.getChoice(0, TRIGGER_MODE_MNEMONICS, sizeof(TRIGGER_MODE_MNEMONICS) / sizeof(TRIGGER_MODE_MNEMONICS[0]), value)) {
        return SCPI_ERROR_HARDWARE_ERROR;
    }
    triggerMode = (TriggerMode)value;
    return 0;
}

int FuncgenScpi::setTriggerMode(TriggerMode triggerMode) const {
    return set("MODE", TRIGGER_MODE_MNEMONICS[triggerMode]);
}

int FuncgenScpi::getWaveform(int &waveform) const {
    ScpiResult result;
    int err = query("FUNC:SHAP?", nullptr, result);
    if (err) {
        return err;
    }
    if (!result.getChoice(0, WAVEFORM_MNEMONICS, sizeof(WAVEFORM_MNEMONICS) / sizeof(WAVEFORM_MNEMONICS[0]), waveform)) {
        return SCPI_ERROR_HARDWARE_ERROR;
    }
    return 0;
}

int FuncgenScpi::setWaveform(int waveform) const {
    return set("FUNC:SHAP", WAVEFORM_MNEMONICS[waveform]);
}

int FuncgenScpi::getParameter(Parameter parameter, float &value) const {
    char command[32];
    snprintf(command, sizeof(command), "%s?", PARAMETER_COMMANDS[parameter]);
    ScpiResult result;
    int err = query(command, nullptr, result);
    if (err) {
        return err;
    }
    return result.getNumber(0, value) ? 0 : SCPI_ERROR_HARDWARE_ERROR;
}

int FuncgenScpi::setParameter(Parameter parameter, float value) const {
    return set(PARAMETER_COMMANDS[parameter], value);
}

int FuncgenScpi::getParameterLimit(Parameter parameter, ScpiArg::Special special, float &value) const {
    char command[32];
    snprintf(command, sizeof(command), "%s?", PARAMETER_COMMANDS[parameter]);
    ScpiArg arg(special);
    ScpiResult result;
    int err = query(command, &arg, result);
    if (err) {
        return err;
    }
    return result.getNumber(0, value) ? 0 : SCPI_ERROR_HARDWARE_ERROR;
}

int FuncgenScpi::getParameters(FuncgenResource &resource) const {
    int err = getWaveform(resource.waveform);
    if (!err) err = getParameter(FREQUENCY, resource.frequency);
    if (!err) err = getParameter(PHASE_SHIFT, resource.phaseShift);
    if (!err) err = getParameter(DUTY, resource.dutyCycle);
    if (err) {
        return err;
    }

    if (pin) {
        // digital: low (0) and high (1)
        resource.amplitude = 1.0f;
        resource.offset = 0.5f;
        return 0;
    }

    err = getParameter(AMPLITUDE, resource.amplitude);
    if (!err) err = getParameter(OFFSET, resource.offset);
    return err;
}

} // namespace dib_generic
} // namespace eez
