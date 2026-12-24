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

/* The readings of a field of a module, as fast as asked for, while they are analysed: a follower
of its stream (FieldStreams::addFollower), or of the streams of the two fields of a product
field. */

#include <math.h>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include <bb3/analysis/live_samples.h>
#include <bb3/history/field_recorder.h>
#include <bb3/history/multiplier.h>
#include <bb3/module/module-field-stream.h>

namespace eez {
namespace analysis {

// A sampled field of a module in a slot, or a product of two.
struct LiveField {
    int slotIndex = -1;
    modules::FieldStreams *streams = nullptr;
    // of the module, one or the two of a product
    std::vector<int> fieldIndexes;
    // per second
    float maxSampleRate = 0;
};

// False: the module is not started, or it has no such field with numbers.
bool findLiveField(int slotIndex, const std::string &name, LiveField &field);

class LiveStream {
public:
    // The stream is as fast as this or faster, e.g. for the history. While a recording runs it
    // has the period of the recording.
    LiveStream(const LiveField &field, float sampleRate);
    ~LiveStream();
    LiveStream(const LiveStream &) = delete;
    LiveStream &operator=(const LiveStream &) = delete;

    // Any thread.
    void setSampleRate(float sampleRate);
    // No more readings come.
    void stop();
    // The module was reloaded, no more readings come.
    bool isLost() const;

    // Moves the readings since the last call to samples. False: there are none. The first ones
    // wait for a sync pulse, it is requested here: before it their time is not exact. One thread.
    bool take(LiveSamples &samples);

private:
    LiveField m_field;
    std::vector<std::shared_ptr<history::FieldRecorder>> m_recorders;
    history::Multiplier m_multiplier;
    std::atomic<bool> m_isStopped{false};
    // seconds, history::getMonotonicTime
    double m_syncRequestTime = -INFINITY;
    double m_waitingSince = NAN;
    // the readings before the next ones were dropped, of each recorder
    std::vector<bool> m_wasDropped;
    bool m_wasSynced = false;

    void requestSync(double now, bool isSynced);
    bool isTimeExact(double now, bool isSynced);
};

} // namespace analysis
} // namespace eez
