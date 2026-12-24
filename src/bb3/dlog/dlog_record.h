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

#include <stddef.h>

#include <eez/gui/gui.h>

#include <bb3/dlog/dlog_parameters.h>
#include <bb3/trigger.h>

namespace eez {
namespace dlog_record {

// the parameters of the next recording
extern Parameters g_recordingParameters;

// Of a recording of the sampled fields, which the field history makes (history/history.h), or of one
// that is logged with SENSe:DLOG:TRACe[:DATA]: only one can wait for its trigger or run. Any thread.
bool isIdle();
// it waits for the trigger
bool isInitiated();
bool isExecuting();
bool isTraceExecuting();
// the last recording that ran was a trace recording
bool isLatestTrace();
// toggleStart, and it is not done yet
bool isStarting();

void setTriggerSource(trigger::Source source);

// Only in the background thread, the result is the SCPI error. The DLOG file is
// g_recordingParameters.filePath, initiate can be without one: the recording is then only in the
// field history.
int initiate();
int initiateTrace();
// Ends the recording and waits until everything is written.
int abortAndWait();

// Any thread. Something that is done later in the background thread reports its error there.
// SCPI_ERROR_EXECUTION_ERROR: no recording waits for a trigger.
int startImmediately();
// a recording waits for the trigger of the source
bool isWaitingForTrigger(trigger::Source source);
void triggerGenerated();
void toggleStart();
void abort();
// abort, and the default parameters
void reset();

// BACKGROUND_MESSAGE_DLOG_STATE_TRANSITION
void onStateTransitionMessage(int event);
// the background thread tick
void tick();

// A row of a trace recording: a value per column. The background thread.
void logTraceRow(const float *values);
// Of the recording that runs, the background thread.
void logBookmark(const char *text, size_t textLen);

eez::gui::SetPage *getParamsPage();

} // namespace dlog_record
} // namespace eez
