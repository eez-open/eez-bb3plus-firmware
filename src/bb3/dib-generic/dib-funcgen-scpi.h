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

#pragma once

#include <bb3/index.h>

#include "dib-channel.h"
#include "dib-scpi-client.h"

namespace eez {
namespace dib_generic {

/// The SCPI commands of a function generator resource of a module channel:
/// {VOLTage|CURRent}:MODE and :FUNCtion:... of the channel (by the resource
/// type, U or I), or SOURce:DIGital:MODE and :FUNCtion:... with the pin (the
/// resource index + 1) for a digital resource. The methods return 0 or the
/// SCPI error, the waveform is function_generator::Waveform.
class FuncgenScpi {
public:
    enum Parameter {
        FREQUENCY,
        PHASE_SHIFT,
        AMPLITUDE,
        OFFSET,
        DUTY
    };

    // type is U, I (U_AND_I resources: the current mode) or DIGITAL
    FuncgenScpi(ChannelAddress channelAddress, int resourceIndex, FunctionGeneratorResourceType type);

    int getTriggerMode(TriggerMode &triggerMode) const;
    int setTriggerMode(TriggerMode triggerMode) const;

    int getWaveform(int &waveform) const;
    int setWaveform(int waveform) const;

    int getParameter(Parameter parameter, float &value) const;
    int setParameter(Parameter parameter, float value) const;
    // MIN, MAX or DEF of the parameter in the current mode and range
    int getParameterLimit(Parameter parameter, ScpiArg::Special special, float &value) const;

    // the waveform and all the parameters (a digital resource: amplitude 1,
    // offset 0.5)
    int getParameters(FuncgenResource &resource) const;

private:
    ScpiClient scpi;
    const char *prefix;
    // 1 .. 8 for a digital resource, 0 otherwise
    int pin;

    const char *header(const char *command, char *buffer, size_t size) const;
    int set(const char *command, ScpiArg value) const;
    int query(const char *command, const ScpiArg *special, ScpiResult &result) const;
};

} // namespace dib_generic
} // namespace eez
