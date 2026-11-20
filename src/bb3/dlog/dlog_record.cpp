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

// Data logging: a recording into a DLOG file (format in dlog_file.h).
//
// A recording logs its columns (dlog_parameters.h) in one of two ways:
// - from the field sample streams of the modules (dlog_streams.cpp), the
//   usual way: INITiate:DLOG or the dlog parameters page;
// - with SENSe:DLOG:TRACe[:DATA], a row per command (INITiate:DLOG:TRACe).
//
// Everything runs in the background thread, the thread of the file
// operations:
// - the state changes (stateTransition): from the other threads they are
//   sent to it as BACKGROUND_MESSAGE_DLOG_STATE_TRANSITION;
// - tick (every 25 ms, backgroundThreadTick): dlog_streams::tick makes the
//   rows of the readings received so far, then fileWrite writes them to the
//   file;
// - the trace rows and the bookmarks: the SCPI commands are built-in
//   handlers, which run in the background thread (sequencing.h), and the
//   UART bookmarks come from uart::tick.
// Only the readings come in another thread: the control thread exchanges the
// frames with the modules and gives the readings to the streams of
// dlog_streams.cpp; it also starts and stops the streams for it.
//
// The rows go through DLOG_RECORD_BUFFER, a ring of the last
// DLOG_RECORD_BUFFER_SIZE bytes of the file (g_writer): fileWrite copies the
// bytes not saved yet to the file, and the live view of the recording reads
// the latest rows from it (getRecordedRowValue, in the GUI thread). If the
// file writes fall behind by the whole ring, the recording is aborted
// (SCPI_ERROR_BUFFER_OVERFLOW).

#include <eez/conf-internal.h>

#include <math.h>

#include <atomic>

#include <eez/core/sound.h>
#include <bb3/storage/file.h>

#include <bb3/bb3_fields.h>
#include <bb3/datetime.h>
#include <bb3/dlog/dlog_bookmarks.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/dlog/dlog_streams.h>
#include <bb3/event_queue.h>
#include <bb3/firmware.h>
#include <bb3/gui/app_context.h>
#include <bb3/io_pins.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/module/module.h>
#include <bb3/scpi/scpi.h>
#include <bb3/storage/storage.h>
#include <bb3/system.h>
#include <bb3/tasks.h>

namespace eez {

using namespace scpi;

namespace dlog_record {

////////////////////////////////////////////////////////////////////////////////

// the bytes not saved yet are written when there are this many of them, or
// after CONF_DLOG_SYNC_FILE_TIME_MS
static const uint32_t CHUNK_SIZE = 64 * 1024;

// 2.7 s of U, I and P of one channel at 128 kSPS
static const uint32_t DLOG_RECORD_BUFFER_SIZE = 4 * 1024 * 1024;
static uint8_t DLOG_RECORD_BUFFER[DLOG_RECORD_BUFFER_SIZE];
static const uint32_t CONF_DLOG_SYNC_FILE_TIME_MS = 10000;

// fileWrite writes for at most this long, the rest in the next tick
static const uint32_t CONF_WRITE_TIMEOUT_MS = 1000;
// all the rest is written at the end of a recording, for at most this long
static const uint32_t CONF_WRITE_FLUSH_TIMEOUT_MS = 10000;

enum Event {
    EVENT_INITIATE,
    EVENT_INITIATE_TRACE,
    EVENT_START,
    EVENT_TRIGGER,
    EVENT_TOGGLE_START,
    EVENT_TOGGLE_STOP,
    EVENT_FINISH,
    EVENT_ABORT,
    EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR,
    EVENT_ABORT_AFTER_MASS_STORAGE_ERROR,
    EVENT_RESET
};

Parameters g_recordingParameters;

dlog_view::Recording g_activeRecording;

State g_state = STATE_IDLE;
bool g_traceInitiated;

// set when a state change is asked for, cleared when it is done
static std::atomic<bool> g_inStateTransition;

// the time of a trace recording (updateTraceTime)
static bool g_traceTimeStarted;
static double g_traceTime;

// the period of the rows of a recording from the streams, 0 until known
static double g_rowPeriod;

static dlog_file::Writer g_writer;
static uint8_t g_saveBuffer[CHUNK_SIZE];
static uint32_t g_lastSavedBufferIndex;
static uint32_t g_lastSavedBufferTickCount;

static storage::File g_file;

////////////////////////////////////////////////////////////////////////////////

// The parts of the name and the colors of a column of BB3+ itself, as the
// Studio export writes them: no slot (FIELD_ID_Y_SLOT counts the slots from
// 1), the labels and the color of bb3_fields.h.
static void initBb3YAxisNames(const DlogItem &dlogItem, const modules::FieldStream &stream, dlog_file::YAxis &yAxis) {
    stringCopy(yAxis.module, sizeof(yAxis.module), bb3_fields::getName());
    yAxis.slot = 0;
    yAxis.channel = stream.channelIndex + 1;
    stringCopy(yAxis.slotLabel, sizeof(yAxis.slotLabel), bb3_fields::getLabel());
    stringCopy(yAxis.channelLabel, sizeof(yAxis.channelLabel), bb3_fields::getChannelLabel(stream.channelIndex));
    yAxis.pinLabel[0] = 0;
    if (dlogItem.bit != DlogItem::BIT_NONE) {
        stringCopy(yAxis.pinLabel, sizeof(yAxis.pinLabel), bb3_fields::getPinLabel(dlogItem.fieldIndex, dlogItem.bit + 1));
    }
    std::string color = bb3_fields::getColorPerTheme();
    stringCopy(yAxis.color, sizeof(yAxis.color), color.c_str());
    stringCopy(yAxis.channelColor, sizeof(yAxis.channelColor), color.c_str());
}

// The Y axis of the column of the item: the unit and the full range of the
// field (a bit column 0 - 1), the label, and the parts of the name and the
// colors of the column (see FIELD_ID_Y_MODULE in dlog_file.h).
static void initYAxis(const DlogItem &dlogItem, dlog_file::YAxis &yAxis) {
    yAxis.dataType = dlog_file::DATA_TYPE_FLOAT;
    yAxis.transformOffset = 0.0;
    yAxis.transformScale = 1.0;
    yAxis.unit = UNIT_NONE;
    yAxis.range.min = 0;
    yAxis.range.max = 1;

    auto fieldStreams = getSlotStreams(dlogItem.slotIndex);
    auto stream = getItemStream(dlogItem);
    if (!fieldStreams || !stream) {
        return;
    }

    if (dlogItem.bit != DlogItem::BIT_NONE) {
        yAxis.dataType = dlog_file::DATA_TYPE_BIT;
    } else {
        yAxis.unit = stream->unit == UNIT_UNKNOWN ? UNIT_NONE : (Unit)stream->unit;
        // the stream runs at the YT period since the module started, so its
        // range is known, else 0 - 1
        float rangeMin;
        float rangeMax;
        if (fieldStreams->getFullRange(dlogItem.fieldIndex, rangeMin, rangeMax) && rangeMin < rangeMax) {
            yAxis.range.min = rangeMin;
            yAxis.range.max = rangeMax;
        }
    }

    getItemLabel(dlogItem, yAxis.label, sizeof(yAxis.label));

    if (dlogItem.slotIndex == DlogItem::SLOT_BB3) {
        initBb3YAxisNames(dlogItem, *stream, yAxis);
        return;
    }

    auto module = modules::getModule(dlogItem.slotIndex);
    ChannelAddress channelAddress(dlogItem.slotIndex, stream->channelIndex);

    stringCopy(yAxis.module, sizeof(yAxis.module), module->moduleName);
    yAxis.slot = dlogItem.slotIndex + 1;
    yAxis.channel = stream->channelIndex + 1;
    stringCopy(yAxis.slotLabel, sizeof(yAxis.slotLabel), labels_and_colors::getSlotLabelOrDefault(dlogItem.slotIndex));
    stringCopy(yAxis.channelLabel, sizeof(yAxis.channelLabel), labels_and_colors::getChannelLabelOrDefault(channelAddress));
    yAxis.pinLabel[0] = 0;
    if (dlogItem.bit != DlogItem::BIT_NONE) {
        int pin = dlogItem.bit + 1;
        const char *pinLabel = "";
        if (labels_and_colors::getChannelPinLabel(channelAddress, pin, pinLabel) != 0 || !*pinLabel) {
            pinLabel = labels_and_colors::getChannelPinDefaultLabel(channelAddress, pin);
        }
        stringCopy(yAxis.pinLabel, sizeof(yAxis.pinLabel), pinLabel ? pinLabel : "");
    }
    stringCopy(yAxis.color, sizeof(yAxis.color), labels_and_colors::getColorPerTheme(module->assets, stream->color).c_str());
    stringCopy(yAxis.channelColor, sizeof(yAxis.channelColor), labels_and_colors::getChannelColorPerTheme(channelAddress).c_str());
}

// The value of a column of the live recording, from the ring (GUI thread).
static float getRecordedRowValue(uint32_t rowIndex, uint8_t columnIndex, float *max) {
    auto &recording = g_activeRecording;

    // a row can wrap around the end of the ring
    uint8_t rowData[1 + MAX_NUM_OF_Y_AXES * sizeof(float)];
    uint32_t offset = (recording.dataOffset + rowIndex * recording.numBytesPerRow) % DLOG_RECORD_BUFFER_SIZE;
    for (uint32_t i = 0; i < recording.numBytesPerRow && i < sizeof(rowData); i++) {
        rowData[i] = DLOG_RECORD_BUFFER[(offset + i) % DLOG_RECORD_BUFFER_SIZE];
    }

	float value = dlog_view::isValidSample(recording, rowData) ?
		dlog_view::getSample(recording, rowData, columnIndex) : NAN;

    if (recording.parameters.yAxisScaleType == dlog_file::SCALE_LOGARITHMIC) {
        float logOffset = 1 - recording.parameters.yAxes[columnIndex].range.min;
        value = log10f(logOffset + value);
    }

    *max = value;
    return value;
}

////////////////////////////////////////////////////////////////////////////////
// The file

static int fileOpen() {
    if (!g_file.open(g_recordingParameters.filePath, storage::File::MODE_CREATE)) {
        event_queue::pushEvent(event_queue::EVENT_ERROR_DLOG_FILE_OPEN_ERROR);
        return SCPI_ERROR_MASS_STORAGE_ERROR;
    }

    dlog_bookmarks::start(g_recordingParameters.filePath);

    return SCPI_ERROR_NO_ERROR;
}

// The next bytes to write to the file, copied from the ring to g_saveBuffer:
// at most CHUNK_SIZE, and nothing (bufferSize 0) if there are fewer and it is
// not time to write them yet, unless flush.
static void getNextWriteBuffer(uint32_t &bufferSize, bool flush) {
    bufferSize = 0;

	uint32_t timeDiff = millis() - g_lastSavedBufferTickCount;
	uint32_t indexDiff = g_writer.getBufferIndex() - g_lastSavedBufferIndex;

	if (indexDiff == 0 || !(flush || timeDiff >= CONF_DLOG_SYNC_FILE_TIME_MS || indexDiff >= CHUNK_SIZE)) {
        return;
    }

    bufferSize = MIN(indexDiff, CHUNK_SIZE);

    uint32_t tail = g_lastSavedBufferIndex % DLOG_RECORD_BUFFER_SIZE;
    uint32_t n = MIN(bufferSize, DLOG_RECORD_BUFFER_SIZE - tail);
    memcpy(g_saveBuffer, DLOG_RECORD_BUFFER + tail, n);
    if (n < bufferSize) {
        memcpy(g_saveBuffer + n, DLOG_RECORD_BUFFER, bufferSize - n);
    }
}

// Writes the bytes not saved yet (see getNextWriteBuffer) for at most
// CONF_WRITE_TIMEOUT_MS. False if a write failed.
static bool fileWrite(bool flush) {
    uint32_t startTime = millis();
    while (millis() - startTime < CONF_WRITE_TIMEOUT_MS) {
        uint32_t bufferSize;
        getNextWriteBuffer(bufferSize, flush);
        if (bufferSize == 0) {
            break;
        }

        if (g_file.write(g_saveBuffer, bufferSize) != bufferSize) {
            event_queue::pushEvent(event_queue::EVENT_ERROR_DLOG_WRITE_ERROR);
            return false;
        }

        g_file.sync();
        g_lastSavedBufferIndex += bufferSize;
        g_lastSavedBufferTickCount = millis();
    }

    return true;
}

// Writes all the bytes not saved yet, for at most CONF_WRITE_FLUSH_TIMEOUT_MS.
static bool flushData() {
	g_writer.flushBits();

	uint32_t startTime = millis();
    while (g_lastSavedBufferIndex < g_writer.getBufferIndex()) {
        if (!fileWrite(true)) {
            return false;
        }
        if (millis() - startTime >= CONF_WRITE_FLUSH_TIMEOUT_MS) {
            event_queue::pushEvent(event_queue::EVENT_ERROR_DLOG_WRITE_ERROR);
            return false;
        }
    }
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// The rows

void setRowPeriod(double rowPeriod) {
    g_rowPeriod = rowPeriod;

    // the live view and the file have the period of the rows
    auto &recording = g_activeRecording;
    recording.parameters.period = (float)rowPeriod;
    recording.parameters.xAxis.step = (float)rowPeriod;
    recording.viewPeriod = rowPeriod;
    recording.xAxisDiv = rowPeriod * dlog_view::WIDTH_PER_DIVISION;
}

bool writeRow(const float *values) {
    auto &recording = g_activeRecording;

    if (g_writer.getBufferIndex() + recording.numBytesPerRow - g_lastSavedBufferIndex > DLOG_RECORD_BUFFER_SIZE) {
        // the row would overwrite bytes not saved yet
        return false;
    }

    if (recording.parameters.dataContainsSampleValidityBit) {
        g_writer.writeBit(1); // a valid row
    }

    for (int i = 0; i < recording.parameters.numYAxes; i++) {
        if (recording.parameters.yAxes[i].dataType == dlog_file::DATA_TYPE_BIT) {
            g_writer.writeBit(!isNaN(values[i]) && values[i] != 0);
        } else {
            g_writer.flushBits();
            g_writer.writeFloat(values[i]);
        }
    }

    g_writer.flushBits();

    // the live recording has a row per screen column
    recording.numRows++;
    recording.viewSize = recording.numRows;

    return true;
}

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

////////////////////////////////////////////////////////////////////////////////
// The state machine

static void setState(State newState) {
    if (g_state != newState) {
        if (newState == STATE_EXECUTING) {
            setOperBits(OPER_DLOG, true);
            event_queue::pushEvent(event_queue::EVENT_INFO_DLOG_START);
        } else if (g_state == STATE_EXECUTING) {
            setOperBits(OPER_DLOG, false);
            event_queue::pushEvent(event_queue::EVENT_INFO_DLOG_FINISH);
        }

        g_state = newState;
    }
}

// The columns of a recording from the streams, from its dlog items.
static void initColumns(Parameters &parameters) {
    parameters.xAxis.unit = UNIT_SECOND;
    parameters.xAxis.step = parameters.period;
    parameters.xAxis.range.min = 0;
    parameters.xAxis.range.max = parameters.duration;

    for (int dlogItemIndex = 0; dlogItemIndex < parameters.numDlogItems; ++dlogItemIndex) {
        initYAxis(parameters.dlogItems[dlogItemIndex], parameters.yAxes[dlogItemIndex]);
    }

    parameters.numYAxes = parameters.numDlogItems;
}

static int doStartImmediately() {
    int err = checkDlogParameters(g_recordingParameters, false, g_traceInitiated);
    if (err != SCPI_ERROR_NO_ERROR) {
        return err;
    }

    if (!g_traceInitiated && !dlog_streams::init(g_recordingParameters)) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }

    err = fileOpen();
    if (err != SCPI_ERROR_NO_ERROR) {
        return err;
    }

    auto &recording = g_activeRecording;

    recording.parameters = g_recordingParameters;
    if (!g_traceInitiated) {
        initColumns(recording.parameters);
    }

    recording.numRows = 0;
    recording.viewSize = 0;
    recording.viewPeriod = recording.parameters.period;
    recording.xAxisOffset = 0.0;
    recording.xAxisDiv = recording.parameters.period * dlog_view::WIDTH_PER_DIVISION;

    dlog_view::initDlogValues(recording);

    // a validity bit in each row if there are columns of other types than float
    recording.parameters.dataContainsSampleValidityBit = false;
    for (int yAxisIndex = 0; yAxisIndex < recording.parameters.numYAxes; yAxisIndex++) {
        if (recording.parameters.yAxes[yAxisIndex].dataType != dlog_file::DATA_TYPE_FLOAT) {
            recording.parameters.dataContainsSampleValidityBit = true;
            break;
        }
    }

    dlog_view::calcColumnIndexes(recording);

    recording.getValue = getRecordedRowValue;

    recording.parameters.startTime = datetime::nowUtc();
    recording.parameters.finalDuration = 0;
    recording.parameters.bookmarksSize = 0;

    g_writer.reset();
    g_writer.writeFileHeaderAndMetaFields(recording.parameters);
    recording.dataOffset = g_writer.getDataOffset();

    g_lastSavedBufferIndex = 0;
    g_lastSavedBufferTickCount = millis();
    if (!fileWrite(true)) {
        g_file.close();
        return SCPI_ERROR_MASS_STORAGE_ERROR;
    }

    g_traceTimeStarted = false;
    g_traceTime = 0;
    g_rowPeriod = 0;

    setState(STATE_EXECUTING);

    if (!g_traceInitiated) {
        dlog_streams::start(recording.parameters.period, recording.parameters.duration);
    }

    return SCPI_ERROR_NO_ERROR;
}

static int doInitiate(bool traceInitiated) {
    int err;

    g_traceInitiated = traceInitiated;

    if (g_recordingParameters.triggerSource == trigger::SOURCE_IMMEDIATE) {
        err = doStartImmediately();
    } else {
        err = checkDlogParameters(g_recordingParameters, false, g_traceInitiated);
        if (err == SCPI_ERROR_NO_ERROR) {
            setState(STATE_INITIATED);
        }
    }

    if (err != SCPI_ERROR_NO_ERROR) {
		g_recordingParameters.filePath[0] = 0;
        g_traceInitiated = false;
    }

    return err;
}

static void resetAllParameters() {
	memset(&g_recordingParameters, 0, sizeof(g_recordingParameters));

    g_recordingParameters.yAxis.unit = UNIT_UNKNOWN;
    g_recordingParameters.yAxis.dataType = dlog_file::DATA_TYPE_FLOAT;
	g_recordingParameters.yAxis.transformOffset = 0;
	g_recordingParameters.yAxis.transformScale = 1.0;
	g_recordingParameters.period = PERIOD_DEFAULT;
	g_recordingParameters.duration = DURATION_DEFAULT;
    setTriggerSource(trigger::SOURCE_IMMEDIATE);
}

static void resetFilePath() {
    *g_recordingParameters.filePath = 0;
}

// Finishes the recording: writes the rest of the rows (unless afterError),
// the fields known only at the end, the bookmarks, and closes the file.
static void doFinish(bool afterError) {
    auto &recording = g_activeRecording;

    if (!g_traceInitiated) {
        dlog_streams::stop();
    }

    setState(STATE_IDLE);

    if (!afterError) {
        flushData();
    }

	recording.parameters.finalDuration = getCurrentTime();
	g_file.seek(g_writer.getFinalDurationFieldOffset());
	g_file.write(&recording.parameters.finalDuration, sizeof(double));

    if (g_rowPeriod > 0) {
	    g_file.seek(g_writer.getXAxisStepFieldOffset());
        float xAxisStep = (float)g_rowPeriod;
	    g_file.write(&xAxisStep, sizeof(float));
    }

	g_file.seek(g_writer.getDataSizeFieldOffset());
	g_file.write(&recording.numRows, sizeof(uint32_t));

    dlog_bookmarks::finish(g_file, g_writer.getBookmarksSizeFieldOffset(), recording.dataOffset + recording.numRows * recording.numBytesPerRow);

    g_file.close();

    onStorageFileChangeHook(g_recordingParameters.filePath);

    resetFilePath();
}

void stateTransition(int event, int *perr) {
    g_inStateTransition = true;

    if (!isBackgroundThread()) {
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_DLOG_STATE_TRANSITION, event);
        if (perr) {
            *perr = SCPI_ERROR_NO_ERROR;
        }
        return;
    }

    // the error for the events the state doesn't accept
    int err = SCPI_ERROR_DLOG_NOT_IDLE;

    if (g_state == STATE_IDLE) {
        if (event == EVENT_INITIATE || event == EVENT_INITIATE_TRACE) {
            err = doInitiate(event == EVENT_INITIATE_TRACE);
        } else if (event == EVENT_START) {
            err = doStartImmediately();
        } else if (event == EVENT_TOGGLE_START) {
            err = doInitiate(false);
        } else if (event == EVENT_ABORT || event == EVENT_RESET) {
            resetFilePath();
            err = SCPI_ERROR_NO_ERROR;
        } else if (event == EVENT_TOGGLE_STOP || event == EVENT_ABORT_AFTER_MASS_STORAGE_ERROR || event == EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR) {
            err = SCPI_ERROR_NO_ERROR;
        }
    } else if (g_state == STATE_INITIATED) {
        if (event == EVENT_START || event == EVENT_TRIGGER || event == EVENT_TOGGLE_START) {
            err = doStartImmediately();
        } else if (event == EVENT_ABORT || event == EVENT_RESET) {
            resetFilePath();
            setState(STATE_IDLE);
            err = SCPI_ERROR_NO_ERROR;
        }
    } else if (g_state == STATE_EXECUTING) {
        if (event == EVENT_TOGGLE_STOP || event == EVENT_FINISH || event == EVENT_ABORT || event == EVENT_RESET) {
            doFinish(false);
			err = SCPI_ERROR_NO_ERROR;
        } else if (event == EVENT_TOGGLE_START) {
            err = SCPI_ERROR_NO_ERROR;
        } else if (event == EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR) {
            doFinish(true);
            err = SCPI_ERROR_BUFFER_OVERFLOW;
        } else if (event == EVENT_ABORT_AFTER_MASS_STORAGE_ERROR) {
            doFinish(true);
            err = SCPI_ERROR_MASS_STORAGE_ERROR;
        }
    }

    if (event == EVENT_RESET) {
        resetAllParameters();
    }

    if (perr) {
        *perr = err;
    } else if (err != SCPI_ERROR_NO_ERROR) {
        scpi::generateError(err);
    }

    g_inStateTransition = false;
}

bool isInStateTransition() {
    return g_inStateTransition;
}

////////////////////////////////////////////////////////////////////////////////

double getCurrentTime() {
    return g_traceInitiated ? g_traceTime : g_activeRecording.numRows * g_rowPeriod;
}

uint32_t getFileLength() {
	return g_writer.getBufferIndex();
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

int initiate() {
    int err;
    stateTransition(EVENT_INITIATE, &err);
    return err;
}

int initiateTrace() {
    int err;
    stateTransition(EVENT_INITIATE_TRACE, &err);
    return err;
}

int startImmediately() {
    int err;
    stateTransition(EVENT_START, &err);
    return err;
}

void triggerGenerated() {
    stateTransition(EVENT_TRIGGER);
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
    stateTransition(EVENT_TOGGLE_START);
}

void toggleStop() {
    stateTransition(EVENT_TOGGLE_STOP);
}

void abort() {
    stateTransition(EVENT_ABORT);
}

void reset() {
	abort();
    stateTransition(EVENT_RESET);
}

////////////////////////////////////////////////////////////////////////////////

void init() {
    g_writer.setBuffer(DLOG_RECORD_BUFFER, DLOG_RECORD_BUFFER_SIZE);
}

void tick() {
    if (g_state != STATE_EXECUTING) {
        return;
    }

    if (g_traceInitiated) {
        updateTraceTime();
    } else {
        auto result = dlog_streams::tick();
        if (result == dlog_streams::RESULT_WRITE_ERROR) {
            stateTransition(EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR);
            return;
        }
        if (result != dlog_streams::RESULT_RECORDING) {
            stateTransition(EVENT_FINISH);
            return;
        }
    }

    if (!fileWrite(false)) {
        stateTransition(EVENT_ABORT_AFTER_MASS_STORAGE_ERROR);
    }
}

void logTraceRow(const float *values) {
	if (isTraceExecuting() && !writeRow(values)) {
        stateTransition(EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR);
    }
}

void logBookmark(const char *text, size_t textLen) {
    if (isExecuting()) {
        uint32_t row = g_activeRecording.numRows;
        dlog_bookmarks::log(row, text, textLen);
		dlog_view::appendLiveBookmark(row, text, textLen);
    }
}

const char *getLatestFilePath() {
    return g_activeRecording.parameters.filePath[0] != 0 ? g_activeRecording.parameters.filePath : nullptr;
}

} // namespace dlog_record
} // namespace eez
