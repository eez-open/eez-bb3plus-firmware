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

// Where the history page reads its data: the field history (history.h) or a recording
// (recording_source.h).

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <bb3/history/history.h>

namespace eez {
namespace history_view {

// The positions are the ones on the horizontal axis: UTC, or of the axis of a recording.
class DataSource {
public:
    virtual ~DataSource() {
    }

    // Runs the job in the thread of the source (history::post). False: it can't be read.
    virtual bool post(const std::string &key, std::function<void()> job) = 0;

    // In a job. The field is one of the source, with its key and name.

    // the points of a period (seconds) in from <= position < to
    virtual history::Result getPoints(const std::string &sourceKey, const std::string &fieldName, double from, double to,
                                      double period, std::vector<history::DataPoint> &points) = 0;
    // see history::extendToSamples
    virtual history::Result extendToSamples(const std::string &sourceKey, const std::string &fieldName, double period, bool before,
                                            bool after, history::TimeRange &range) = 0;
    virtual history::Result getStatistics(const std::string &sourceKey, const std::string &fieldName, double from, double to,
                                          history::Statistics &statistics) = 0;
    // What a cursor there shows: the sample at the position (see history::getSampleAt), EMPTY_RECORD if there is none.
    virtual history::Result getSampleAt(const std::string &sourceKey, const std::string &fieldName, double position, history::Record &record) = 0;
    // For the spectrum: see history::getSamples.
    virtual history::Result getSamples(const std::string &sourceKey, const std::string &fieldName, double from, double to,
                                       uint32_t maxCount, history::Samples &samples) = 0;
    // For the measurements: all the samples, see history::openSamples. The reader can be used by any thread, also when
    // something else is open.
    virtual history::Result openSamples(const std::string &sourceKey, const std::string &fieldName, double from, double to,
                                        std::shared_ptr<analysis::SampleReader> &reader) = 0;
    // The events of the sources and of BB3+ itself, the newest first, and where there is
    // detail of the sources.
    virtual history::Result getEvents(const std::vector<std::string> &sourceKeys, const std::vector<std::string> &types,
                                      double from, double to, uint32_t maxCount, std::vector<history::Event> &events,
                                      std::vector<history::TimeRange> &detail) = 0;
};

// the field history, also while a recording is shown; any thread
DataSource &getHistorySource();

} // namespace history_view
} // namespace eez
