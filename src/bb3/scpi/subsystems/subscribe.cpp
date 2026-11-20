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

// SUBScribe: the subscriptions of a push port connection (bb3/push/push.h).

#include <eez/conf-internal.h>

#include <string.h>

#include <bb3/debug_log.h>
#include <bb3/module/module-metadata.h>
#include <bb3/push/push.h>
#include <bb3/scpi/params.h>
#include <bb3/scpi/scpi.h>

namespace eez {
namespace scpi {

// SUBScribe:LOG <level>
scpi_result_t scpi_cmd_subscribeLog(scpi_t *context) {
    int32_t level;
    if (!SCPI_ParamInt32(context, &level, true)) {
        return SCPI_RES_ERR;
    }
    if (level < debug_log::LEVEL_OFF || level > debug_log::LEVEL_MAX) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    if (!push::subscribeLog(context, level)) {
        SCPI_ErrorPush(context, SCPI_ERROR_PUSH_PORT_ONLY);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

// SUBScribe:LOG?
scpi_result_t scpi_cmd_subscribeLogQ(scpi_t *context) {
    int level;
    if (!push::getLogSubscription(context, level)) {
        SCPI_ErrorPush(context, SCPI_ERROR_PUSH_PORT_ONLY);
        return SCPI_RES_ERR;
    }

    SCPI_ResultInt32(context, level);
    return SCPI_RES_OK;
}

// SUBScribe:FIELds <interval>
scpi_result_t scpi_cmd_subscribeFields(scpi_t *context) {
    int32_t interval;
    if (!SCPI_ParamInt32(context, &interval, true)) {
        return SCPI_RES_ERR;
    }
    if (interval != 0 && (interval < push::MIN_FIELDS_INTERVAL || interval > push::MAX_FIELDS_INTERVAL)) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    if (!push::subscribeFields(context, interval)) {
        SCPI_ErrorPush(context, SCPI_ERROR_PUSH_PORT_ONLY);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

// SUBScribe:FIELds?
scpi_result_t scpi_cmd_subscribeFieldsQ(scpi_t *context) {
    int interval;
    if (!push::getFieldsSubscription(context, interval)) {
        SCPI_ErrorPush(context, SCPI_ERROR_PUSH_PORT_ONLY);
        return SCPI_RES_ERR;
    }

    SCPI_ResultInt32(context, interval);
    return SCPI_RES_OK;
}

// <slot>, <field name> of SUBScribe:SAMPles: the slot 0 is BB3+ itself
// (slotIndex -1, bb3_fields.h), 1 .. NUM_SLOTS a module
static bool getSampledFieldParams(scpi_t *context, int &slotIndex, char *fieldName, size_t fieldNameSize) {
    int32_t slot;
    if (!SCPI_ParamInt32(context, &slot, true)) {
        return false;
    }
    if (slot < 0 || slot > NUM_SLOTS) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return false;
    }
    slotIndex = slot - 1;
    const char *name;
    size_t nameLength;
    if (!SCPI_ParamCharacters(context, &name, &nameLength, true)) {
        return false;
    }
    if (nameLength >= fieldNameSize) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return false;
    }
    memcpy(fieldName, name, nameLength);
    fieldName[nameLength] = 0;
    return true;
}

// SUBScribe:SAMPles <slot>, <field name>, <period>
scpi_result_t scpi_cmd_subscribeSamples(scpi_t *context) {
    int slotIndex;
    char fieldName[modules::MODULE_FIELD_NAME_MAX_LENGTH + 1];
    if (!getSampledFieldParams(context, slotIndex, fieldName, sizeof(fieldName))) {
        return SCPI_RES_ERR;
    }
    double period;
    if (!SCPI_ParamDouble(context, &period, true)) {
        return SCPI_RES_ERR;
    }
    if (!(period >= 0 && period <= push::MAX_SAMPLES_PERIOD)) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    int err = push::subscribeSamples(context, slotIndex, fieldName, (float)period);
    if (err) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

// SUBScribe:SAMPles? <slot>, <field name>
scpi_result_t scpi_cmd_subscribeSamplesQ(scpi_t *context) {
    int slotIndex;
    char fieldName[modules::MODULE_FIELD_NAME_MAX_LENGTH + 1];
    if (!getSampledFieldParams(context, slotIndex, fieldName, sizeof(fieldName))) {
        return SCPI_RES_ERR;
    }

    float period;
    int err = push::getSamplesSubscription(context, slotIndex, fieldName, period);
    if (err) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultFloat(context, period);
    return SCPI_RES_OK;
}

// SUBScribe:DISPlay <fps>
scpi_result_t scpi_cmd_subscribeDisplay(scpi_t *context) {
    int32_t fps;
    if (!SCPI_ParamInt32(context, &fps, true)) {
        return SCPI_RES_ERR;
    }
    if (fps < 0 || fps > push::MAX_DISPLAY_FPS) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    if (!push::subscribeDisplay(context, fps)) {
        SCPI_ErrorPush(context, SCPI_ERROR_PUSH_PORT_ONLY);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

// SUBScribe:DISPlay?
scpi_result_t scpi_cmd_subscribeDisplayQ(scpi_t *context) {
    int fps;
    if (!push::getDisplaySubscription(context, fps)) {
        SCPI_ErrorPush(context, SCPI_ERROR_PUSH_PORT_ONLY);
        return SCPI_RES_ERR;
    }

    SCPI_ResultInt32(context, fps);
    return SCPI_RES_OK;
}

// SUBScribe:CLEar
scpi_result_t scpi_cmd_subscribeClear(scpi_t *context) {
    if (!push::clearSubscriptions(context)) {
        SCPI_ErrorPush(context, SCPI_ERROR_PUSH_PORT_ONLY);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

} // namespace scpi
} // namespace eez
