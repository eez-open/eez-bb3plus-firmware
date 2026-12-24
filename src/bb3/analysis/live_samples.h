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

/* The newest samples of a live signal, for the measurements and the spectrum. */

#include <math.h>
#include <stddef.h>

#include <vector>

#include <bb3/history/detail_recorder.h>
#include <bb3/history/sample_times.h>
#include <bb3/history/samples.h>

namespace eez {
namespace analysis {

class LiveSamples {
public:
    // the most that are analysed
    static const size_t MAX_SAMPLES = 1 << 18;

    // The next readings. It starts again after a missing one (also without a value), and with
    // another period.
    void add(const history::Block &readings);

    // The last reading added has no value.
    bool isWithoutValue() const {
        return m_isWithoutValue;
    }

    // How many samples of the last period the length is (seconds, 0: as many as possible).
    size_t getCount(double length) const;

    // the ones without a gap
    size_t getSize() const {
        return m_values.size();
    }

    // UTC, of the last one
    double getEnd() const {
        return m_end;
    }

    // The newest samples of the length, or fewer if there are not enough yet. endsAtRise: they end
    // where the signal rises through its middle, if it did so not long ago: then a periodic signal
    // is at the same place on a chart every time. The ones after maxEnd (UTC) are left out.
    void get(double length, bool endsAtRise, history::Samples &samples, double maxEnd = INFINITY) const;

private:
    // more than are analysed: as many are left also if the newest ones are not used
    static const size_t MAX_KEPT = MAX_SAMPLES + MAX_SAMPLES / 4;

    void clear();

    std::vector<float> m_values;
    // the position of the first one of them, and the times of the blocks
    double m_firstPosition = 0;
    std::vector<history::SampleTime> m_times;
    double m_period = 0;
    double m_end = 0;
    bool m_isWithoutValue = false;
};

// The number of the first sample after the last rise through the middle between the lowest and
// the highest value, 0: there is none. Noise around the middle is not a rise.
size_t findLastRise(const float *values, size_t count);

} // namespace analysis
} // namespace eez
