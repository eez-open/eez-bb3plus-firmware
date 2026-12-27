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

/* The average of the live analyses. The page analyses often, so the picture moves smoothly, but
its averages count analyses: with more of them in the same time they would be of a shorter time,
of samples that are mostly the same. So only one analysis in AVERAGE_INTERVAL is added to them. */

#include <bb3/analysis/pacer.h>
#include <bb3/analysis/spectrum_average.h>

namespace eez {
namespace analysis {

class LiveAverager {
public:
    // Seconds between two analyses that are added. Shorter samples are added as often as they
    // are long, so none of them are left out.
    static constexpr double AVERAGE_INTERVAL = 0.25;

    void reset();

    // Gives the average with the newest result, or the same one as the last time if it is not
    // time yet to add one. The peak hold has all of them, so it doesn't miss a short event.
    // time: of the analysis, length: of its samples, seconds.
    void add(const SpectrumResult &result, AverageMode mode, int count, double time, double length, SpectrumResult &average);

    // of the analyses added since the start
    int getCount() const {
        return m_averager.getCount();
    }

private:
    SpectrumAverager m_averager;
    SpectrumResult m_average;
    Pacer m_pacer;
};

} // namespace analysis
} // namespace eez
