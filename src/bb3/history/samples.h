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

/* The samples of a field: all of them for the measurements, the ones without a gap for the spectrum. */

#include <math.h>
#include <stdint.h>

#include <functional>
#include <string>
#include <vector>

#include <bb3/analysis/sample_reader.h>
#include <bb3/history/chunk_file.h>
#include <bb3/history/detail_parts.h>
#include <bb3/history/record.h>

namespace eez {
namespace history {

struct TimeRange {
    double from;
    double to;
};

struct DataPoint {
    double time = 0; // UTC, seconds since 1970
    double length = 0; // seconds
    Record record = EMPTY_RECORD;
    // a sample of the detail with only its value: not made of more of them, and without the minimum and the
    // maximum of its readings
    bool isSample = false;
};

struct Samples {
    // of the first one: UTC, seconds since 1970, or the position in a recording
    double time = 0;
    // seconds, on the clock of BB3+ if the sync pulses tell it (sample_times.h), otherwise the one
    // of the stream
    double period = 0;
    // none is missing between them
    std::vector<float> values;
    // all the samples of the range with a value
    uint64_t numInRange = 0;
    // Of a DLOG file: a sample is the value at its time, else it is from there to the next one.
    bool arePoints = false;
};

// The longest one of the parts without a missing sample, the newest maxCount samples of it: of the
// field in the parts of the detail, given in the order of their time. values is empty if there are none.
// False if a file can't be read.
bool readSamples(const std::vector<DetailPart> &parts, const FieldInfo &field, uint32_t maxCount, Samples &samples);

// The samples of the field in the parts of the detail, given in the order of their time, the newest maxCount of them.
// Their times are given from the origin on.
class DetailSampleReader : public analysis::SampleReader {
public:
    DetailSampleReader(const std::vector<DetailPart> &parts, const FieldInfo &field, uint64_t maxCount, double origin = 0);

    uint64_t getCount() override;
    double getPeriod() override;
    bool getRange(float &min, float &max) override;
    bool read(const OnBlock &onBlock) override;

private:
    std::vector<DetailPart> m_parts;
    FieldInfo m_field;
    uint64_t m_maxCount;
    double m_origin;
    // the parts are only of the newest ones
    bool m_isSelected = false;
    uint64_t m_count = 0;
    double m_period = NAN;

    void select();
};

// The longest sample: of a rule or of a recording.
static const double MAX_SAMPLE_PERIOD = 120;

// Leaves only the samples that have their middle in the range, both ends included. The parts have to be from
// MAX_SAMPLE_PERIOD before it.
void selectMiddles(std::vector<DetailPart> &parts, double from, double to);

// The sample at the time, EMPTY_RECORD if it is missing. False if there is no detail. The parts have to be from
// MAX_SAMPLE_PERIOD before the time.
bool readSampleAt(const std::vector<DetailPart> &parts, const FieldInfo &field, double time, DataPoint &point);

// See extendToSamples of history.h. getParts: the parts with the samples of the field in from <= time < to, false
// if they can't be read.
using GetParts = std::function<bool(double from, double to, std::vector<DetailPart> &parts)>;
bool extendToSamples(const GetParts &getParts, const FieldInfo &info, double period, bool before, bool after, TimeRange &range);

} // namespace history
} // namespace eez
