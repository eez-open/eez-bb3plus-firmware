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

/* The analysis that is started over SCPI (SENSe:ANALysis): once, of the recorded or the live
samples of a field, or of a column of a DLOG file. It has its own settings, the ones of the page
"analysis" are not changed. There is only one for all the interfaces. Any thread. */

#include <math.h>
#include <stdint.h>

#include <memory>
#include <string>

#include <eez/core/unit.h>

#include <bb3/analysis/measurements.h>
#include <bb3/analysis/spectrum.h>
#include <bb3/analysis/spectrum_limits.h>

namespace eez {
namespace analysis {
namespace remote {

enum SourceType {
    SOURCE_NONE,
    SOURCE_HISTORY,
    SOURCE_FILE,
    SOURCE_LIVE,
    // of the history
    SOURCE_RECORDING
};

struct Source {
    SourceType type = SOURCE_NONE;
    // history, recording, live: as in history::getCatalog
    std::string sourceKey;
    std::string fieldName;
    // file: the column from 0
    std::string filePath;
    int column = 0;
    int64_t recordingId = 0;
    // history, recording: UTC, seconds since 1970; file: the position on its axis
    double from = 0;
    double to = INFINITY;
    // live: per second, at most the ones of the field; seconds
    float sampleRate = 0;
    double time = 0;
};

enum VoltageType {
    VOLTAGE_NONE,
    // history, recording, live
    VOLTAGE_FIELD,
    // file
    VOLTAGE_COLUMN
};

// Of a current, for its power: the samples of the same time, in V. Not used if the source is not
// in A.
struct Voltage {
    VoltageType type = VOLTAGE_NONE;
    std::string sourceKey;
    std::string fieldName;
    // from 0
    int column = 0;
};

enum State {
    STATE_IDLE,
    STATE_RUNNING,
    STATE_DONE,
    STATE_FAILED
};

struct Result {
    // of the first sample: UTC, or the position in the file
    double time = 0;
    // seconds
    double period = 0;
    size_t numSamples = 0;
    // all of the range, more than numSamples if some are missing between them
    uint64_t numInRange = 0;
    Unit unit = UNIT_UNKNOWN;
    // of all of the range
    Measurements measurements;
    // false: too few samples for it
    bool hasSpectrum = false;
    SpectrumResult spectrum;
};

// They are used by the next start.
Source getSource();
void setSource(const Source &source);
Voltage getVoltage();
void setVoltage(const Voltage &voltage);
SpectrumOptions getOptions();
void setOptions(const SpectrumOptions &options);

// Returns at once. The one that is running is dropped. False: there is no source, or the voltage
// is of another type of source.
bool start();
// error: why it failed
State getState(std::string &error);
// nullptr: it is not done
std::shared_ptr<const Result> getResult();

// Of the harmonics of a result. Without a verdict if it is not a current.
LimitCheck checkLimits(const Result &result, LimitClass limitClass);

// *RST: the default settings, no source, no voltage and no result. What is running is dropped.
void reset();

} // namespace remote
} // namespace analysis
} // namespace eez
