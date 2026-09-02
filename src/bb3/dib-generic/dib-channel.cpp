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

#include "dib-channel.h"

namespace eez {
namespace dib_generic {

////////////////////////////////////////////////////////////////////////////////

static const char *getTypeLabel(DibChannelType channelType) {
    switch (channelType) {
    case DIB_CHANNEL_TYPE_DIGITAL_INPUT: return "DIN";
    case DIB_CHANNEL_TYPE_DIGITAL_OUTPUT: return "DOUT";
    case DIB_CHANNEL_TYPE_ANALOG_INPUT: return "AIN";
    case DIB_CHANNEL_TYPE_ANALOG_OUTPUT: return "AOUT";
    case DIB_CHANNEL_TYPE_PWM_SOURCE: return "PWM";
    case DIB_CHANNEL_TYPE_RELAY: return "REL";
    case DIB_CHANNEL_TYPE_ROUTE: return "RT";
    case DIB_CHANNEL_TYPE_TEMPERATURE: return "TEMP";
    default: return "CH";
    }
}

const char *DibChannel::getDefaultLabel() {
    static char defaultLabel[CHANNEL_LABEL_MAX_LENGTH + 1];
    if (typeCount > 1) {
        snprintf(defaultLabel, sizeof(defaultLabel), "%s%d", getTypeLabel(channelType), typeIndex + 1);
    } else {
        snprintf(defaultLabel, sizeof(defaultLabel), "%s", getTypeLabel(channelType));
    }
    return defaultLabel;
}

const char *DibChannel::getDefaultPinLabel(int pin) {
    static char defaultLabel[CHANNEL_LABEL_MAX_LENGTH + 1];
    char channelLabel[CHANNEL_LABEL_MAX_LENGTH + 1];
    snprintf(channelLabel, sizeof(channelLabel), "%s", getDefaultLabel());
    snprintf(defaultLabel, sizeof(defaultLabel), "%s%d", channelLabel, pin);
    return defaultLabel;
}

} // namespace dib_generic
} // namespace eez
