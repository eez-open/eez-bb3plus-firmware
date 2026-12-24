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

#include <bb3/analysis/matched_samples.h>

#include <math.h>

namespace eez {
namespace analysis {

std::vector<float> matchSamples(const history::Samples &samples, const history::Samples &times) {
    std::vector<float> values(times.values.size(), NAN);
    if (samples.values.empty()) {
        return values;
    }
    for (size_t i = 0; i < values.size(); i++) {
        double time = times.time + ((double)i + 0.5) * times.period;
        double index = floor((time - samples.time) / samples.period);
        if (index >= 0 && index < (double)samples.values.size()) {
            values[i] = samples.values[(size_t)index];
        }
    }
    return values;
}

} // namespace analysis
} // namespace eez
