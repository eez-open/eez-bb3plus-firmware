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

#include <bb3/analysis/recorded_samples.h>

namespace eez {
namespace analysis {

std::string readRecordedSamples(history_view::DataSource &source, const std::string &sourceKey, const std::string &fieldName,
                                double from, double to, history::Samples &samples) {
    history::Result result = source.getSamples(sourceKey, fieldName, from, to, MAX_RECORDED_SAMPLES, samples);
    if (result == history::RESULT_NOT_FOUND) {
        return "There is no history of this trace";
    }
    if (result != history::RESULT_OK) {
        return result == history::RESULT_OFF ? "The history is off" : "The samples can't be read";
    }
    if (!samples.values.empty()) {
        return "";
    }
    history::Statistics statistics;
    bool hasSummary = source.getStatistics(sourceKey, fieldName, from, to, statistics) == history::RESULT_OK && statistics.time > 0;
    return hasSummary ? "Only the 1 s summary was recorded in this time" : "Nothing was recorded in this time";
}

} // namespace analysis
} // namespace eez
