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

#pragma once

#include <bb3/trigger.h>
#include <bb3/dlog/dlog_parameters.h>
#include <bb3/dlog/dlog_view.h>

namespace eez {
namespace dlog_record {

// the parameters of the next recording
extern Parameters g_recordingParameters;
// the recording in progress, or the last one (the live view shows it)
extern dlog_view::Recording g_activeRecording;

enum State {
    STATE_IDLE,
    STATE_INITIATED,
    STATE_EXECUTING
};

extern State g_state;
// the recording is logged with SENSe:DLOG:TRACe[:DATA]
extern bool g_traceInitiated;

inline State getState() { return g_state; }
inline bool isIdle() { return g_state == STATE_IDLE; }
inline bool isInitiated() { return g_state == STATE_INITIATED; }
inline bool isExecuting() { return g_state == STATE_EXECUTING; }
inline bool isTraceExecuting() { return g_state == STATE_EXECUTING && g_traceInitiated; }
// a state change asked for in another thread is not done yet
bool isInStateTransition();

double getCurrentTime();
uint32_t getFileLength();

void setTriggerSource(trigger::Source source);

// The state changes are done in the background thread: from another thread
// they are sent to it, then the result is SCPI_ERROR_NO_ERROR and an error is
// reported later (scpi::generateError).
int initiate();
int initiateTrace();
int startImmediately();
void triggerGenerated();
void toggleStart();
void toggleStop();
void abort();
void reset();

void init();
// the background thread tick
void tick();

// A row of a recording logged with SENSe:DLOG:TRACe[:DATA]: a value per
// column.
void logTraceRow(const float *values);
void logBookmark(const char *text, size_t textLen);

// BACKGROUND_MESSAGE_DLOG_STATE_TRANSITION
void stateTransition(int event, int *perr = nullptr);

const char *getLatestFilePath();

eez::gui::SetPage *getParamsPage();

// For dlog_streams.cpp: the period of the rows is known, and a row: a value
// per column (0 or 1 for a bit column, NAN for a lost value). writeRow
// returns false if the file writes don't keep up (the buffer is full).
void setRowPeriod(double rowPeriod);
bool writeRow(const float *values);

} // namespace dlog_record
} // namespace eez
