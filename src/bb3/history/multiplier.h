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

// Computes a product field (ModuleFieldMetadata::productFields), e.g. the power,
// from the readings of its two fields. The product of each two readings of the same
// time: the average of it is right also when both fields change fast, the product
// of two averages is not.
//
// The two fields are read by the same clock, so which readings are of the same time
// doesn't change while their streams run. It is known from the pulses both streams
// have, before the first one from the times of the blocks. The times can't be used all
// the time: they are corrected by each pulse, also back by some readings.

#include <deque>
#include <vector>

#include <bb3/history/detail_recorder.h>

namespace eez {
namespace history {

class Multiplier {
public:
    // The readings of the first (0) or the second (1) field, in the order of their
    // time. Without a stream (Block::stream 0) only their times are used, which must
    // be exact.
    void add(int field, const Block &readings);

    // Adds the products of the readings that both fields have to the end of
    // products. The field with the shorter period gives their times. A reading
    // whose other one doesn't come until MAX_LATE has no product.
    void take(double now, std::vector<Block> &products);

    static constexpr double MAX_LATE = 1.5;

private:
    struct Stream {
        std::deque<Block> blocks;

        // the first of the blocks is used already, up to the reading next
        bool isStarted = false;
        int64_t next = 0;
        // of the last block that was started, and its first reading with this period
        uint32_t id = 0;
        double period = 0;
        int64_t startReading = 0;
        // the last pulses since then
        std::deque<SyncPoint> syncPoints;
    };

    Stream m_streams[2];
    // The start of the reading i of the field 0 is at the reading i * ratio + m_offset of the
    // field 1, ratio is the one of the periods.
    double m_offset = 0;
    bool m_hasOffset = false;
    bool m_isOffsetSynced = false;
    // the stream of the last product, and the reading after it
    uint32_t m_productStream = 0;
    int64_t m_productReading = 0;
    bool m_gap = true;

    void drop(int field);
    void startBlock(int field);
    // The last pulses of the stream, also of the blocks that wait.
    std::vector<SyncPoint> getSyncPoints(int field) const;
    void updateOffset();
};

} // namespace history
} // namespace eez
