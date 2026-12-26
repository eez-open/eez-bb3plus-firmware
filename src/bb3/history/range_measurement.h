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

/* All the measurements of a field of the history, or of a recording, over a time range, for SCPI and the push port. The
page of the history makes the same ones of its data source (history_view.cpp). */

#include <stdint.h>

#include <array>
#include <functional>
#include <memory>
#include <string>

#include <bb3/analysis/measurements.h>
#include <bb3/history/history.h>

namespace eez {
namespace history {

class RangeMeasurement {
public:
    struct Range {
        // 0: of the history
        int64_t recordingId = 0;
        std::string sourceKey;
        std::string fieldName;
        double from = 0;
        double to = 0;
        // for the measurements that are only of samples: the RMS, the levels and the edges
        bool areSamplesNeeded = true;
    };

    // Makes the measurements that don't need the samples. Any thread, it waits for the history.
    Result start(const Range &range);
    // the ones measureSamples has to read
    uint64_t getNumSamples();
    // The other ones, until isCancelled returns true. Any thread, without the history.
    void measureSamples(const std::function<bool()> &isCancelled);

    // the mean, min, max, the integral, the time with values, the samples with a value and Measurements from the RMS on;
    // NAN for one that is not there
    static const int NUM_VALUES = 21;
    std::array<double, NUM_VALUES> getValues() const;

private:
    Statistics m_statistics;
    std::shared_ptr<analysis::SampleReader> m_samples;
    analysis::Measurements m_measurements;
};

} // namespace history
} // namespace eez
