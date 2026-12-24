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
#include <string.h>

#include <algorithm>
#include <string>

#include <eez/gui/thread.h>

#include <bb3/firmware.h>
#include <bb3/gui/app_context.h>
#include <bb3/debug_log.h>
#include <bb3/event_queue.h>
#include <bb3/scpi/scpi.h>

#include <bb3/module/module.h>

namespace eez {
namespace scpi {

scpi_result_t scpi_cmd_debugEvent(scpi_t *context) {
    int32_t eventId;
    if (!SCPI_ParamInt(context, &eventId, TRUE)) {
        return SCPI_RES_ERR;
    }

    event_queue::pushEvent(eventId);

    return SCPI_RES_OK;
}

// <slot>, <field name> parameters: the module in the slot and the index of
// its module field
static bool getModuleFieldParams(scpi_t *context, Module *&module, int &fieldIndex) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return false;
    }

    const char *name;
    size_t nameLength;
    if (!SCPI_ParamCharacters(context, &name, &nameLength, true)) {
        return false;
    }
    char fieldName[modules::MODULE_FIELD_NAME_MAX_LENGTH + 1];
    if (nameLength >= sizeof(fieldName)) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return false;
    }
    memcpy(fieldName, name, nameLength);
    fieldName[nameLength] = 0;

    module = modules::getModule(slotIndex);
    if (!module) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return false;
    }

    fieldIndex = module->findModuleField(fieldName);
    if (fieldIndex == -1) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return false;
    }

    return true;
}

// DEBUg:MODule:FIELd <slot>, <field name>, <value>
// Sets the module field of the module in the slot, as the module flows do.
scpi_result_t scpi_cmd_debugModuleField(scpi_t *context) {
    Module *module;
    int fieldIndex;
    if (!getModuleFieldParams(context, module, fieldIndex)) {
        return SCPI_RES_ERR;
    }

    double value;
    if (!SCPI_ParamDouble(context, &value, true)) {
        return SCPI_RES_ERR;
    }

    // the module field id of the flows, so it is also set in the channels of
    // the tracking group (tracking.h)
    modules::setModuleField(((uint32_t)module->slotIndex << 16) | (uint32_t)fieldIndex, Value((float)value, VALUE_TYPE_FLOAT));

    return SCPI_RES_OK;
}

// DEBUg:MODule:FIELd? <slot>, <field name>
scpi_result_t scpi_cmd_debugModuleFieldQ(scpi_t *context) {
    Module *module;
    int fieldIndex;
    if (!getModuleFieldParams(context, module, fieldIndex)) {
        return SCPI_RES_ERR;
    }

    resultNumber(context, module->getModuleField(fieldIndex).toFloat());

    return SCPI_RES_OK;
}

// DEBUg:MODule:SAMPles? <slot>, <field name>[, <count>]
// YT history of a sampled or a product field of the module in the slot (see
// module/module-field-stream.h): the YT period in seconds, the YT position
// (number of values since the history was cleared) and the last count averages
// (default 10, at most 1024), the oldest first, NAN where there is no value. Of
// a bit field the AND of the readings in bits 0 - 7 and the OR in bits 8 - 15.
scpi_result_t scpi_cmd_debugModuleSamplesQ(scpi_t *context) {
    Module *module;
    int fieldIndex;
    if (!getModuleFieldParams(context, module, fieldIndex)) {
        return SCPI_RES_ERR;
    }

    int32_t count = 10;
    if (!SCPI_ParamInt32(context, &count, false)) {
        if (SCPI_ParamErrorOccurred(context)) {
            return SCPI_RES_ERR;
        }
    }
    if (count < 1 || count > (int32_t)modules::YtHistory::SIZE) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    flow::YtHistoryValue history[modules::YtHistory::SIZE];
    uint32_t position;
    float period;
    if (!module->fieldStreams.getYtHistory(fieldIndex, flow::YT_HISTORY_NEWEST, history, count, position, period)) {
        // not a sampled or a product field
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    const modules::FieldStream *stream = module->fieldStreams.findStream(fieldIndex);
    bool bits = stream && stream->numBits > 0;
    float values[modules::YtHistory::SIZE];
    for (int32_t i = 0; i < count; i++) {
        const auto &value = history[i];
        values[i] = !bits || isnan(value.min) ? value.avg : (float)((int)value.min | ((int)value.max << 8));
    }

    resultNumber(context, period);
    SCPI_ResultUInt32(context, position);
    resultNumbers(context, values, count);

    return SCPI_RES_OK;
}

// DEBUg:MODule:TRACe? <slot>, <field name>
// The trace a trace field of the module in the slot shows (see
// module/module-traces.h): the capture, the number of points, then the min
// and the max of each point.
scpi_result_t scpi_cmd_debugModuleTraceQ(scpi_t *context) {
    Module *module;
    int fieldIndex;
    if (!getModuleFieldParams(context, module, fieldIndex)) {
        return SCPI_RES_ERR;
    }

    static int16_t points[2 * BB3_TRACE_MAX_POINTS];
    uint16_t numPoints;
    uint32_t capture;
    if (!module->traces.getTrace(fieldIndex, points, BB3_TRACE_MAX_POINTS, numPoints, capture)) {
        // not a trace field
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    SCPI_ResultUInt32(context, capture);
    SCPI_ResultUInt32(context, numPoints);
    for (uint32_t i = 0; i < 2u * numPoints; i++) {
        SCPI_ResultInt32(context, points[i]);
    }

    return SCPI_RES_OK;
}

// DEBUg:MODule:RESYnc <slot>
// The same as the Resync button of the slot in error: the communication with
// the module starts again, e.g. after its firmware was flashed over SWD; if
// the firmware has other assets they are loaded first (Module::resync).
// Not for a slot without the module firmware. A module that failed to start
// (Module::startFailed) is started again in the GUI thread, as by the button.
scpi_result_t scpi_cmd_debugModuleResync(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    Module *module = modules::getModule(slotIndex);
    if (module && !module->isStarted() && module->startFailed) {
        gui::sendMessageToGuiThread(gui::GUI_QUEUE_MESSAGE_TYPE_MODULE_RESYNC, slotIndex);
        return SCPI_RES_OK;
    }
    if (!module || !module->isStarted()) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    module->resync(true);

    return SCPI_RES_OK;
}

// DEBUg:MODule:RELoad <slot>
// The assets of the module (pages, flows, fields, SCPI commands) are loaded
// again as after a firmware update with other assets, without a restart of
// BB3+ (Module::reloadIfAssetsChanged), also if they are the same. Done when
// the command returns, then the slot is resynced. For the tests and the module
// development.
scpi_result_t scpi_cmd_debugModuleReload(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    Module *module = modules::getModule(slotIndex);
    if (!module || !module->isStarted()) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    if (!module->startReloadCheck(true)) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }
    while (module->reloadCheckRunning) {
        sleepMs(10);
    }

    return SCPI_RES_OK;
}

// DEBUg:LOG:LEVel <level>
// Debug log level (0 - 4, see bb3/debug_log.h), saved in the device
// configuration.
scpi_result_t scpi_cmd_debugLogLevel(scpi_t *context) {
    int32_t level;
    if (!SCPI_ParamInt32(context, &level, true)) {
        return SCPI_RES_ERR;
    }
    if (level < debug_log::LEVEL_OFF || level > debug_log::LEVEL_MAX) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    debug_log::setLevel(level);

    return SCPI_RES_OK;
}

// DEBUg:LOG:LEVel?
scpi_result_t scpi_cmd_debugLogLevelQ(scpi_t *context) {
    SCPI_ResultInt32(context, debug_log::getLevel());
    return SCPI_RES_OK;
}

// DEBUg:PAGE?
// The id of the active page of the GUI as of the last frame (PAGE_ID_* of
// gui/document.h, negative for a page of a module or a script), for the GUI
// tests: they wait for a page instead of a fixed time.
scpi_result_t scpi_cmd_debugPageQ(scpi_t *context) {
    SCPI_ResultInt32(context, gui::getLastActivePageId());
    return SCPI_RES_OK;
}

// DEBUg:TOASt?
// The message (toast) the GUI shows above its pages as of the last frame, its
// lines separated with a space, empty if none, for the GUI tests.
scpi_result_t scpi_cmd_debugToastQ(scpi_t *context) {
    std::string message = gui::getLastToastMessage();
    std::replace(message.begin(), message.end(), '\n', ' ');
    SCPI_ResultText(context, message.c_str());
    return SCPI_RES_OK;
}

} // namespace scpi
} // namespace eez
