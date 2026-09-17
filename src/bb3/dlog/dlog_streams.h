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

// The rows of a recording from the field sample streams of the modules (see
// "Field sample streams" in module_protocol.md). Used by dlog_record, in the
// background thread; see the overview in dlog_record.cpp.

#include <bb3/dlog/dlog_parameters.h>

namespace eez {
namespace dlog_streams {

// Finds the field sample streams of the columns, before the recording starts.
// False if a column has no stream: the channel doesn't sample its measurement
// (e.g. the module is gone) or there is no memory for the samples.
bool init(const dlog_record::Parameters &parameters);

// The recording with the streams found by init started: tick starts the
// streams. The duration and the period asked for.
void start(float period, float duration);

enum Result {
    RESULT_RECORDING,
    // all the rows are written
    RESULT_FINISHED,
    // the streams didn't start, or a stream stopped sending samples
    RESULT_NO_SAMPLES,
    // dlog_record::writeRow refused a row
    RESULT_WRITE_ERROR
};

// Starts the streams, then writes the rows of the samples received so far
// (dlog_record::writeRow).
Result tick();

// Stops the streams of the recording.
void stop();

// The control thread part of start and stop: the control thread sends the
// fields to the modules and gets the samples from them (called from
// onControlThreadMessage).
void startInControlThread();
void stopInControlThread();

} // namespace dlog_streams
} // namespace eez
