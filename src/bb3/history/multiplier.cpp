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

#include <math.h>

#include <algorithm>

#include <bb3/history/multiplier.h>

namespace eez {
namespace history {

static const size_t MAX_SYNC_POINTS = 16;

// Two streams with the same period: the offset is a whole number, and a new pulse changes it only
// if it is off by more than this. The pulse can be at the middle between two readings.
static const double MAX_OFFSET_ERROR = 0.75;

// A bit more than the half of a reading: a rounding error of two streams with the same readings
// doesn't matter.
static const double MIDDLE = 0.501;

void Multiplier::add(int field, const Block &readings) {
    if (!readings.values.empty()) {
        m_streams[field].blocks.push_back(readings);
    }
}

void Multiplier::drop(int field) {
    m_streams[field].blocks.pop_front();
    m_streams[field].isStarted = false;
}

void Multiplier::startBlock(int field) {
    Stream &stream = m_streams[field];
    const Block &block = stream.blocks.front();
    stream.isStarted = true;
    stream.next = block.reading;
    if (block.stream == 0 || block.stream != stream.id || block.period != stream.period) {
        stream.id = block.stream;
        stream.period = block.period;
        stream.startReading = block.reading;
        stream.syncPoints.clear();
        m_hasOffset = false;
    }
    for (const auto &point : block.syncPoints) {
        // (not the ones of the readings with another period)
        if (point.reading >= (double)stream.startReading - 1) {
            stream.syncPoints.push_back(point);
        }
    }
    while (stream.syncPoints.size() > MAX_SYNC_POINTS) {
        stream.syncPoints.pop_front();
    }
}

std::vector<SyncPoint> Multiplier::getSyncPoints(int field) const {
    const Stream &stream = m_streams[field];
    std::vector<SyncPoint> points(stream.syncPoints.begin(), stream.syncPoints.end());
    for (size_t i = 1; i < stream.blocks.size(); i++) {
        const Block &block = stream.blocks[i];
        if (block.stream != stream.id || block.period != stream.period) {
            break;
        }
        points.insert(points.end(), block.syncPoints.begin(), block.syncPoints.end());
    }
    return points;
}

void Multiplier::updateOffset() {
    const Block &a = m_streams[0].blocks.front();
    const Block &b = m_streams[1].blocks.front();
    double ratio = a.period / b.period;
    bool isSamePeriod = a.period == b.period;

    if (!m_hasOffset) {
        m_offset = (double)b.reading + (a.time - b.time) / b.period - (double)a.reading * ratio;
        if (isSamePeriod) {
            m_offset = round(m_offset);
        }
        m_hasOffset = true;
        m_isOffsetSynced = false;
    }

    // the last pulse both have
    std::vector<SyncPoint> pointsA = getSyncPoints(0);
    std::vector<SyncPoint> pointsB = getSyncPoints(1);
    for (auto pointA = pointsA.rbegin(); pointA != pointsA.rend(); pointA++) {
        auto pointB = std::find_if(pointsB.begin(), pointsB.end(), [&](const SyncPoint &point) { return point.syncSeq == pointA->syncSeq; });
        if (pointB != pointsB.end()) {
            double offset = pointB->reading - pointA->reading * ratio;
            if (!isSamePeriod) {
                m_offset = offset;
            } else if (!m_isOffsetSynced || fabs(offset - m_offset) > MAX_OFFSET_ERROR) {
                m_offset = round(offset);
            }
            m_isOffsetSynced = true;
            return;
        }
    }
}

void Multiplier::take(double now, std::vector<Block> &products) {
    // the blocks added since the last call can have a pulse
    bool isOffsetOld = true;
    while (!m_streams[0].blocks.empty() && !m_streams[1].blocks.empty()) {
        if (isOffsetOld || !m_streams[0].isStarted || !m_streams[1].isStarted) {
            isOffsetOld = false;
            for (int field = 0; field < 2; field++) {
                if (!m_streams[field].isStarted) {
                    startBlock(field);
                }
            }
            updateOffset();
        }

        int fast = m_streams[0].period <= m_streams[1].period ? 0 : 1;
        Stream &streamX = m_streams[fast];
        Stream &streamY = m_streams[1 - fast];
        Block &x = streamX.blocks.front();
        Block &y = streamY.blocks.front();
        int64_t endX = x.reading + (int64_t)x.values.size();
        int64_t endY = y.reading + (int64_t)y.values.size();

        // the start of a reading of x in the readings of y, and back
        double ratio = x.period / y.period;
        double offset = fast == 0 ? m_offset : -m_offset * ratio;
        auto toY = [&](double reading) { return reading * ratio + offset; };
        auto toX = [&](double reading) { return (reading - offset) / ratio; };

        // the readings of x whose middle is in y
        int64_t first = std::max(streamX.next, (int64_t)ceil(toX((double)y.reading) - MIDDLE));
        int64_t endInY = (int64_t)ceil(toX((double)endY) - MIDDLE);
        int64_t end = std::min(endX, endInY);

        // a missing reading of one of them is a missing product
        m_gap = m_gap || x.gap || y.gap;
        x.gap = false;
        y.gap = false;

        if (first < end) {
            m_gap = m_gap || (x.stream != 0 && x.stream == m_productStream && first != m_productReading);
            Block product;
            product.time = x.time + (double)(first - x.reading) * x.period;
            product.utcOffset = x.utcOffset;
            product.period = x.period;
            product.gap = m_gap;
            m_gap = false;
            // (they are its readings)
            product.stream = x.stream;
            product.reading = first;
            product.syncPoints.swap(x.syncPoints);
            product.values.reserve((size_t)(end - first));
            for (int64_t i = first; i < end; i++) {
                double position = std::clamp(floor(toY((double)i + 0.5)), (double)y.reading, (double)(endY - 1));
                product.values.push_back(x.values[(size_t)(i - x.reading)] * y.values[(size_t)((int64_t)position - y.reading)]);
            }
            products.push_back(std::move(product));
            m_productStream = x.stream;
            m_productReading = end;
            streamX.next = end;
            // it can be the faster one after the period of the other one changes
            streamY.next = std::max(streamY.next, (int64_t)ceil(toY((double)end) - MIDDLE));
        }

        // the one that ends first is done, both if they end together
        if (endInY >= endX) {
            drop(fast);
        }
        if (endInY <= endX) {
            drop(1 - fast);
        }
    }

    for (int field = 0; field < 2; field++) {
        while (!m_streams[field].blocks.empty() && m_streams[field].blocks.front().end() < now - MAX_LATE) {
            drop(field);
            m_gap = true;
        }
    }
}

} // namespace history
} // namespace eez
