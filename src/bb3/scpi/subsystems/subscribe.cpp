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

#include <bb3/debug_log.h>
#include <bb3/push/push.h>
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
