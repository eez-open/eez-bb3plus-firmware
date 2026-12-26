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

// The data logging: a recording is made in one of two ways:
// - of the sampled fields, the usual way: INITiate:DLOG or the dlog parameters page. The field
//   history records it (history/recordings.cpp), with a DLOG file if one is asked for;
// - with SENSe:DLOG:TRACe[:DATA], a row per command (INITiate:DLOG:TRACe). It is only a DLOG
//   file (recording_file.h), written here.
// Only one of them can wait for its trigger or run.
//
// The background thread starts and stops them: the SCPI commands are built-in handlers, which run in it
// (sequencing.h), the other threads send it BACKGROUND_MESSAGE_DLOG_STATE_TRANSITION.

#include <eez/conf-internal.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <atomic>

#include <bb3/datetime.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/dlog/recording_file.h>
#include <bb3/event_queue.h>
#include <bb3/firmware.h>
#include <bb3/gui/app_context.h>
#include <bb3/history/history.h>
#include <bb3/io_pins.h>
#include <bb3/scpi/scpi.h>
#include <bb3/system.h>
#include <bb3/tasks.h>

namespace eez {

using namespace scpi;

namespace dlog_record {

enum Event {
    EVENT_START,
    EVENT_TRIGGER,
    EVENT_ABORT,
    EVENT_RESET
};

Parameters g_recordingParameters;

// of a trace recording
enum TraceState {
    TRACE_IDLE,
    // it waits for the trigger
    TRACE_INITIATED,
    TRACE_EXECUTING
};
static std::atomic<TraceState> g_traceState;
// its time (updateTraceTime)
static bool g_traceTimeStarted;
static double g_traceTime;

// set when the GUI asks for a start, cleared when it is done
static std::atomic<bool> g_isStarting;

static std::atomic<bool> g_isLatestTrace;

////////////////////////////////////////////////////////////////////////////////

bool isIdle() {
    return g_traceState == TRACE_IDLE && !history::isRecordingActive();
}

bool isInitiated() {
    return g_traceState == TRACE_INITIATED || history::isRecordingArmed();
}

bool isExecuting() {
    return g_traceState == TRACE_EXECUTING || history::isRecordingRunning();
}

bool isTraceExecuting() {
    return g_traceState == TRACE_EXECUTING;
}

bool isLatestTrace() {
    return g_isLatestTrace;
}

bool isStarting() {
    return g_isStarting;
}

// Tells it to the others when a recording starts and ends.
static void updateState() {
    static bool g_wasExecuting;
    bool executing = isExecuting();
    if (executing != g_wasExecuting) {
        g_wasExecuting = executing;
        setOperBits(OPER_DLOG, executing);
        event_queue::pushEvent(executing ? event_queue::EVENT_INFO_DLOG_START : event_queue::EVENT_INFO_DLOG_FINISH);
    }
}

////////////////////////////////////////////////////////////////////////////////
// A recording of the sampled fields

// The number the user entered: 0.02, not 0.0199999996.
static double toDouble(float value) {
    char text[32];
    snprintf(text, sizeof(text), "%.7g", value);
    return strtod(text, nullptr);
}

int initiate() {
    if (!isIdle()) {
        return SCPI_ERROR_DLOG_NOT_IDLE;
    }

    const Parameters &parameters = g_recordingParameters;
    history::RecordingParameters recording;
    recording.filePath = parameters.filePath;
    // the next one has its own
    g_recordingParameters.filePath[0] = 0;
    int err = checkDlogParameters(parameters, true, false);
    if (err != SCPI_ERROR_NO_ERROR) {
        return err;
    }

    recording.name = parameters.name;
    recording.comment = parameters.comment;
    recording.period = toDouble(parameters.period);
    recording.before = toDouble(parameters.before);
    recording.duration = toDouble(parameters.duration);
    recording.isImmediate = parameters.triggerSource == trigger::SOURCE_IMMEDIATE;
    for (int i = 0; i < parameters.numDlogItems; i++) {
        const DlogItem &item = parameters.dlogItems[i];
        if (!canLogItem(item)) {
            return SCPI_ERROR_EXECUTION_ERROR;
        }
        recording.columns.push_back({ item.slotIndex == DlogItem::SLOT_BB3 ? -1 : item.slotIndex, item.fieldIndex,
                                      item.bit == DlogItem::BIT_NONE ? -1 : item.bit });
    }

    int64_t id;
    history::Result result = history::startRecording(recording, id);
    if (result == history::RESULT_OK) {
        g_isLatestTrace = false;
        // the next one has its own
        g_recordingParameters.name[0] = 0;
    }
    updateState();
    switch (result) {
    case history::RESULT_OK:
        return SCPI_ERROR_NO_ERROR;
    case history::RESULT_BUSY:
        return SCPI_ERROR_DLOG_NOT_IDLE;
    case history::RESULT_NOT_FOUND:
        return SCPI_ERROR_EXECUTION_ERROR;
    case history::RESULT_TOO_BIG:
        return SCPI_ERROR_TOO_MUCH_DATA;
    case history::RESULT_DISK_FULL:
        return SCPI_ERROR_MEDIA_FULL;
    default:
        return SCPI_ERROR_MASS_STORAGE_ERROR;
    }
}

////////////////////////////////////////////////////////////////////////////////
// A trace recording

// The time of a trace recording: the time since it started.
static void updateTraceTime() {
	static uint32_t g_seconds;
	static double g_subsecond;
	static uint32_t g_lastTickCountMs;

	uint32_t tickCountMs = millis();

    if (!g_traceTimeStarted) {
        g_seconds = 0;
        g_subsecond = 0;
        g_traceTimeStarted = true;
        g_lastTickCountMs = tickCountMs;
    }

	uint32_t diff = tickCountMs - g_lastTickCountMs;
	g_subsecond += diff / 1000.0;

	g_lastTickCountMs = tickCountMs;

    if (g_subsecond >= 1.0) {
        ++g_seconds;
        g_subsecond -= 1.0;
    }

    g_traceTime = g_seconds + g_subsecond;
}

static int startTrace() {
    Parameters &parameters = g_recordingParameters;
    parameters.startTime = datetime::nowUtc();
    if (!recording_file::create(parameters.filePath, parameters)) {
        g_traceState = TRACE_IDLE;
        parameters.filePath[0] = 0;
        return SCPI_ERROR_MASS_STORAGE_ERROR;
    }
    g_traceTimeStarted = false;
    g_traceTime = 0;
    g_isLatestTrace = true;
    g_traceState = TRACE_EXECUTING;
    updateState();
    return SCPI_ERROR_NO_ERROR;
}

static void stopTrace() {
    if (g_traceState == TRACE_EXECUTING) {
        recording_file::close(g_traceTime, recording_file::getParameters().xAxis.step);
    }
    g_traceState = TRACE_IDLE;
    g_recordingParameters.filePath[0] = 0;
    updateState();
}

int initiateTrace() {
    if (!isIdle()) {
        return SCPI_ERROR_DLOG_NOT_IDLE;
    }
    int err = checkDlogParameters(g_recordingParameters, false, true);
    if (err != SCPI_ERROR_NO_ERROR) {
        g_recordingParameters.filePath[0] = 0;
        return err;
    }
    if (g_recordingParameters.triggerSource == trigger::SOURCE_IMMEDIATE) {
        return startTrace();
    }
    g_traceState = TRACE_INITIATED;
    return SCPI_ERROR_NO_ERROR;
}

void logTraceRow(const float *values) {
    if (isTraceExecuting() && !recording_file::writeRow(values)) {
        stopTrace();
        scpi::generateError(SCPI_ERROR_MASS_STORAGE_ERROR);
    }
}

////////////////////////////////////////////////////////////////////////////////

static void resetAllParameters() {
    memset((void *)&g_recordingParameters, 0, sizeof(g_recordingParameters));

    // of a trace recording: a row is what one command gives
    g_recordingParameters.xAxis.rowType = dlog_file::ROW_TYPE_POINT;
    g_recordingParameters.yAxis.unit = UNIT_UNKNOWN;
    g_recordingParameters.yAxis.dataType = dlog_file::DATA_TYPE_FLOAT;
    g_recordingParameters.yAxis.transformOffset = 0;
    g_recordingParameters.yAxis.transformScale = 1.0;
    g_recordingParameters.period = PERIOD_DEFAULT;
    g_recordingParameters.duration = DURATION_DEFAULT;
    setTriggerSource(trigger::SOURCE_IMMEDIATE);
}

void onStateTransitionMessage(int event) {
    int err = SCPI_ERROR_NO_ERROR;
    if (event == EVENT_START) {
        err = initiate();
        g_isStarting = false;
    } else if (event == EVENT_TRIGGER) {
        if (g_traceState == TRACE_INITIATED) {
            err = startTrace();
        }
    } else {
        stopTrace();
        if (event == EVENT_RESET) {
            resetAllParameters();
        }
    }
    if (err != SCPI_ERROR_NO_ERROR) {
        scpi::generateError(err);
    }
}

// Now in the background thread, from the other threads a little later.
static void doEvent(Event event) {
    if (isBackgroundThread()) {
        onStateTransitionMessage(event);
    } else {
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_DLOG_STATE_TRANSITION, event);
    }
}

void setTriggerSource(trigger::Source source) {
	g_recordingParameters.triggerSource = source;

    // the input pin of the source gets the function, another input loses it
    int sourcePin = io_pins::getTriggerSourcePin(source);
    if (sourcePin != -1) {
        if (io_pins::g_ioPins[sourcePin].function != io_pins::FUNCTION_DLOGTRIG) {
            io_pins::setPinFunction(sourcePin, io_pins::FUNCTION_DLOGTRIG);
        }
    } else {
        for (int pin = DIN1; pin < DOUT1; pin++) {
            if (io_pins::g_ioPins[pin].function == io_pins::FUNCTION_DLOGTRIG) {
                io_pins::setPinFunction(pin, io_pins::FUNCTION_NONE);
            }
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

int startImmediately() {
    if (isInitiated()) {
        triggerGenerated();
        return SCPI_ERROR_NO_ERROR;
    }
    return isIdle() ? SCPI_ERROR_EXECUTION_ERROR : SCPI_ERROR_DLOG_NOT_IDLE;
}

bool isWaitingForTrigger(trigger::Source source) {
    return g_recordingParameters.triggerSource == source && isInitiated();
}

void triggerGenerated() {
    if (history::isRecordingArmed()) {
        history::triggerRecording();
    } else {
        doEvent(EVENT_TRIGGER);
    }
}

void toggleStart() {
    if (trigger::g_triggerInitiateAll) {
        if (trigger::isIdle() && trigger::g_triggerSource == trigger::SOURCE_IMMEDIATE) {
            int err = trigger::startImmediately();
            if (err != SCPI_ERROR_NO_ERROR && err != SCPI_ERROR_CANNOT_INITIATE_WHILE_IN_FIXED_MODE) {
                g_recordingParameters.filePath[0] = 0;
                eez::gui::scpiErrorMessage(err);
                return;
            }
        }
    }
    g_isStarting = true;
    doEvent(EVENT_START);
}

void abort() {
    history::endRecording();
    doEvent(EVENT_ABORT);
}

int abortAndWait() {
    stopTrace();
    history::Result result = history::stopRecording();
    updateState();
    // (no history: there is no recording to stop)
    return result == history::RESULT_OK || result == history::RESULT_OFF ? SCPI_ERROR_NO_ERROR : SCPI_ERROR_MASS_STORAGE_ERROR;
}

void reset() {
    history::endRecording();
    doEvent(EVENT_RESET);
}

void tick() {
    updateState();
    if (isTraceExecuting()) {
        updateTraceTime();
        if (!recording_file::write()) {
            stopTrace();
            scpi::generateError(SCPI_ERROR_MASS_STORAGE_ERROR);
        }
    }
}

void logBookmark(const char *text, size_t textLen) {
    if (isTraceExecuting()) {
        recording_file::logBookmark(recording_file::getNumRows(), std::string(text, textLen));
    }
    if (history::isRecordingRunning()) {
        history::addEvent(history::EVENT_BOOKMARK, -1, -1, std::string(text, textLen).c_str());
    }
}

} // namespace dlog_record
} // namespace eez
