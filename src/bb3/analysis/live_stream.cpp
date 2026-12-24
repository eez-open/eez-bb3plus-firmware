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
#include <bb3/analysis/live_stream.h>

#include <algorithm>
#include <mutex>

#include <bb3/module/module.h>

namespace eez {
namespace analysis {

// The sync pulses are requested this often, before the first one too: a pulse can be missed.
static const double SYNC_PERIOD = 1;
static const double FIRST_SYNC_PERIOD = 0.2;
// Then the readings are taken also without a pulse.
static const double MAX_SYNC_WAIT = 1;

// The thread that reloaded a module can still be in their onFieldStreamLost: they are never
// freed.
static std::mutex g_lostRecordersMutex;
static std::vector<std::shared_ptr<history::FieldRecorder>> &getLostRecorders() {
    static auto &recorders = *new std::vector<std::shared_ptr<history::FieldRecorder>>;
    return recorders;
}

bool findLiveField(int slotIndex, const std::string &name, LiveField &field) {
    Module *module = slotIndex >= 0 ? modules::getModule(slotIndex) : nullptr;
    if (!module || !module->isStarted()) {
        return false;
    }
    int fieldIndex = module->findModuleField(name.c_str());
    if (fieldIndex < 0) {
        return false;
    }
    const modules::ModuleFieldMetadata *metadata = module->getMetadata()->moduleFields[fieldIndex];
    field = LiveField();
    field.slotIndex = slotIndex;
    field.streams = &module->fieldStreams;
    if (metadata->isProduct()) {
        field.fieldIndexes = { metadata->productFields[0], metadata->productFields[1] };
    } else {
        field.fieldIndexes = { fieldIndex };
    }
    std::lock_guard<std::mutex> lock(field.streams->mutex);
    for (int index : field.fieldIndexes) {
        const modules::FieldStream *stream = field.streams->findStream(index);
        if (!stream || stream->numBits > 0) {
            return false;
        }
        field.maxSampleRate = std::max(field.maxSampleRate, stream->maxSampleRate);
    }
    return true;
}

LiveStream::LiveStream(const LiveField &field, float sampleRate) : m_field(field) {
    for (size_t i = 0; i < m_field.fieldIndexes.size(); i++) {
        auto recorder = std::make_shared<history::FieldRecorder>(false, false);
        recorder->setKeepReadings(true);
        m_recorders.push_back(recorder);
    }
    m_wasDropped.resize(m_recorders.size());
    setSampleRate(sampleRate);
}

LiveStream::~LiveStream() {
    stop();
}

void LiveStream::setSampleRate(float sampleRate) {
    if (isLost()) {
        return;
    }
    for (size_t i = 0; i < m_recorders.size(); i++) {
        m_field.streams->addFollower(m_field.fieldIndexes[i], m_recorders[i].get(), 1 / sampleRate);
    }
}

void LiveStream::stop() {
    if (m_isStopped.exchange(true)) {
        return;
    }
    for (size_t i = 0; i < m_recorders.size(); i++) {
        if (!m_field.streams->removeFollower(m_field.fieldIndexes[i], m_recorders[i].get())) {
            std::lock_guard<std::mutex> lock(g_lostRecordersMutex);
            getLostRecorders().push_back(m_recorders[i]);
        }
    }
}

bool LiveStream::isLost() const {
    return std::any_of(m_recorders.begin(), m_recorders.end(), [](const auto &recorder) { return recorder->isLost(); });
}

void LiveStream::requestSync(double now, bool isSynced) {
    if (m_isStopped || isLost() || now - m_syncRequestTime < (isSynced ? SYNC_PERIOD : FIRST_SYNC_PERIOD)) {
        return;
    }
    m_syncRequestTime = now;
    bool slots[NUM_SLOTS] = {};
    slots[m_field.slotIndex] = true;
    modules::requestSync(slots);
}

bool LiveStream::isTimeExact(double now, bool isSynced) {
    if (!isSynced) {
        m_wasSynced = false;
        if (isnan(m_waitingSince)) {
            m_waitingSince = now;
        }
        return now - m_waitingSince > MAX_SYNC_WAIT;
    }
    m_waitingSince = NAN;
    // the readings kept since the last call can be from before the first pulse
    bool wasSynced = m_wasSynced;
    m_wasSynced = true;
    return wasSynced;
}

bool LiveStream::take(LiveSamples &samples) {
    double now = history::getMonotonicTime();
    bool isSynced = std::all_of(m_recorders.begin(), m_recorders.end(), [](const auto &recorder) { return recorder->getSyncTime() != -INFINITY; });
    requestSync(now, isSynced);
    bool isExact = isTimeExact(now, isSynced);

    std::vector<history::Block> readings;
    for (size_t i = 0; i < m_recorders.size(); i++) {
        std::vector<history::Block> taken;
        m_recorders[i]->takeReadings(taken);
        if (taken.empty()) {
            continue;
        }
        if (!isExact) {
            m_wasDropped[i] = true;
            continue;
        }
        taken.front().gap = taken.front().gap || m_wasDropped[i];
        m_wasDropped[i] = false;
        if (m_recorders.size() == 1) {
            readings.swap(taken);
        } else {
            for (const auto &block : taken) {
                m_multiplier.add((int)i, block);
            }
        }
    }
    if (m_recorders.size() > 1) {
        m_multiplier.take(now, readings);
    }
    for (const auto &block : readings) {
        samples.add(block);
    }
    return !readings.empty();
}

} // namespace analysis
} // namespace eez
