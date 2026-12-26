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

/* All the samples of a time range, for the measurements and the voltage of a power: there can be too many of
them to have them in memory at once. */

#include <stddef.h>
#include <stdint.h>

#include <functional>

namespace eez {
namespace analysis {

// Samples one after another, NAN for a missing one.
struct SampleBlock {
    const float *values;
    size_t count;
    // of the first one, as the time of history::Samples
    double time;
    double period; // seconds
    // The first one doesn't follow the last one of the block before.
    bool isAfterGap;
};

// It can be used by any thread, but only by one at a time.
class SampleReader {
public:
    virtual ~SampleReader() {
    }
    // how many samples there are, also the missing ones
    virtual uint64_t getCount() = 0;
    // of the last sample, seconds
    virtual double getPeriod() = 0;
    // The lowest and the highest value, false if there are none.
    virtual bool getRange(float &min, float &max) = 0;
    // Gives all the samples from the first one on, each time it is called, until onBlock returns false. False: the
    // samples can't be read. If some are added meanwhile a value can be out of getRange.
    using OnBlock = std::function<bool(const SampleBlock &block)>;
    virtual bool read(const OnBlock &onBlock) = 0;
};

} // namespace analysis
} // namespace eez
