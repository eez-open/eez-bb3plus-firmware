/*
* EEZ PSU Firmware
* Copyright (C) 2018-present, Envox d.o.o.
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

#include <bb3/psu/trigger.h>
#include <bb3/psu/dlog_view.h>

namespace eez {
namespace psu {
namespace dlog_record {

extern dlog_view::Parameters g_recordingParameters;
extern dlog_view::Recording g_activeRecording;

enum State {
    STATE_IDLE,
    STATE_INITIATED,
    STATE_EXECUTING
};

extern State g_state;
extern bool g_inStateTransition;
extern bool g_traceInitiated;

inline State getState() { return g_state; }
inline bool isIdle() { return g_state == STATE_IDLE; }
inline bool isInitiated() { return g_state == STATE_INITIATED; }
inline bool isExecuting() { return g_state == STATE_EXECUTING; }
inline bool isTraceExecuting() { return g_state == STATE_EXECUTING && g_traceInitiated; }
inline bool isInStateTransition() { return g_inStateTransition; }

double getCurrentTime();
uint32_t getFileLength();

// What can be logged on a channel: the measurements it has sampled fields for,
// U, I and P of a power channel, the value of an analog input and the pins of
// a digital input.
int getNumResources(ChannelAddress channelAddress);
DlogResourceType getResourceType(ChannelAddress channelAddress, int resourceIndex);
const char *getResourceLabel(ChannelAddress channelAddress, int resourceIndex);

// The shortest period: dlog_view::PERIOD_MIN or shorter if a module samples
// the U and I of its power channel faster (field sample streams).
float getMinPeriod();

void setTriggerSource(trigger::Source source);

int checkDlogParameters(dlog_view::Parameters &parameters, bool doNotCheckFilePath, bool forTraceUsage);

int initiate();
int initiateTrace();
int startImmediately();
void triggerGenerated();
void toggleStart();
void toggleStop();
void abort();
void abortAfterBufferOverflowError(int detectionSource);
void reset();

void init();
void tick();
void log(float *values);
void logBookmark(const char *text, size_t textLen);

void fileWrite(bool flush = false);
void stateTransition(int event, int *perr = nullptr);

const char *getLatestFilePath();

eez::gui::SetPage *getParamsPage();

} // namespace dlog_record
} // namespace psu
} // namespace eez
