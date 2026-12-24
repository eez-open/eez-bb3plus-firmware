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

#include <bb3/history/samples.h>

#include <algorithm>

#include <bb3/analysis/longest_run.h>
#include <bb3/history/detail_file.h>
#include <bb3/history/detail_writer.h>
#include <bb3/history/rule.h>
#include <bb3/history/sample_times.h>

namespace eez {
namespace history {

// The time of the samples is corrected by the sync pulses, so a chunk that continues the one
// before can start a little earlier or later. After more than this (seconds) the one before it
// was deleted.
static const double MAX_TIME_STEP = 0.5;

bool readSamples(const std::vector<DetailPart> &parts, const FieldInfo &field, uint32_t maxCount, Samples &samples) {
    samples = Samples();

    // of the first sample of each chunk
    std::vector<SampleTime> times;
    std::vector<double> realPeriods;
    // and of each part
    std::vector<uint64_t> positions;

    analysis::LongestRun run;
    double end = 0;
    double period = 0;
    std::vector<float> buffer;
    DetailReader reader;
    reader.onChunk = [&](const DetailChunk &chunk) {
        if (!chunk.continues || chunk.period != period || fabs(chunk.time - end) > MAX_TIME_STEP) {
            run.end();
        }
        times.push_back({ (double)run.getPosition(), chunk.time });
        realPeriods.push_back(chunk.realPeriod);
        period = chunk.period;
        end = chunk.time + chunk.count * chunk.realPeriod;
        if (chunk.isComplete) {
            run.add(chunk.count);
            return;
        }
        buffer.resize(chunk.count);
        if (chunk.read(0, chunk.count, buffer.data())) {
            run.add(buffer.data(), chunk.count);
        } else {
            run.addMissing(chunk.count);
        }
    };
    for (const auto &part : parts) {
        positions.push_back(run.getPosition());
        // (a file that was deleted meanwhile has no samples)
        readDetailPart(part, field, reader);
    }
    positions.push_back(run.getPosition());

    samples.numInRange = run.getNumValues();
    if (run.getCount() == 0 || maxCount == 0) {
        return true;
    }

    uint64_t count = std::min<uint64_t>(run.getCount(), maxCount);
    uint64_t first = run.getFirst() + run.getCount() - count;
    auto next = std::upper_bound(times.begin(), times.end(), (double)first, [](double position, const SampleTime &other) { return position < other.position; });
    samples.period = realPeriods[next - 1 - times.begin()];
    samples.time = fitSampleTimes(times, (double)first, (double)(first + count), samples.period);
    samples.values.resize((size_t)count);

    // read only now, the range can be much longer than what is needed of it
    uint64_t position = 0;
    uint64_t numRead = 0;
    reader.onChunk = [&](const DetailChunk &chunk) {
        uint64_t begin = std::max(position, first);
        uint64_t chunkEnd = std::min(position + chunk.count, first + count);
        if (begin < chunkEnd && chunk.read((uint32_t)(begin - position), (uint32_t)(chunkEnd - begin), samples.values.data() + (begin - first))) {
            numRead += chunkEnd - begin;
        }
        position += chunk.count;
    };
    for (size_t i = 0; i < parts.size(); i++) {
        if (positions[i] < first + count && positions[i + 1] > first) {
            position = positions[i];
            readDetailPart(parts[i], field, reader);
        }
    }
    if (numRead != count) {
        samples.values.clear();
        return false;
    }
    return true;
}

bool extendToSamples(const GetParts &getParts, const FieldInfo &info, double period, bool before, bool after, TimeRange &range) {
    if (period >= MAX_RULE_PERIOD) {
        return true;
    }
    // the middle of the next sample is not farther
    static const double MAX_DISTANCE = 1.5 * MAX_RULE_PERIOD + MAX_DETAIL_TIME_STEP;
    auto readChunks = [&](double from, double to, const std::function<void(const DetailChunk &)> &onChunk) {
        std::vector<DetailPart> parts;
        if (!getParts(from, to, parts)) {
            return false;
        }
        DetailReader reader;
        reader.onChunk = onChunk;
        for (const auto &part : parts) {
            readDetailPart(part, info, reader);
        }
        return true;
    };
    // Half a sample more than the distance: a period can be shorter than the resolution of the times.
    auto getExtension = [&](double distance, double length) { return ceil((std::max(distance, 0.0) + length / 2) / period) * period; };

    TimeRange extended = range;
    if (before) {
        double start = -INFINITY;
        double length = 0;
        bool ok = readChunks(range.from - MAX_DISTANCE, range.from, [&](const DetailChunk &chunk) {
            double index = floor((range.from - chunk.time) / chunk.realPeriod - 0.5);
            double sample = chunk.time + std::min(index, chunk.count - 1.0) * chunk.realPeriod;
            if (index >= 0 && sample > start) {
                start = sample;
                length = chunk.realPeriod;
            }
        });
        if (!ok) {
            return false;
        }
        if (length > period) {
            extended.from -= getExtension(range.from - start, length);
        }
    }
    if (after) {
        double start = INFINITY;
        double length = 0;
        bool ok = readChunks(range.to - MAX_RULE_PERIOD, range.to + MAX_DISTANCE, [&](const DetailChunk &chunk) {
            double index = std::max(ceil((range.to - chunk.time) / chunk.realPeriod - 0.5), 0.0);
            double sample = chunk.time + index * chunk.realPeriod;
            if (index < chunk.count && sample < start) {
                start = sample;
                length = chunk.realPeriod;
            }
        });
        if (!ok) {
            return false;
        }
        if (length > period) {
            // (all of the sample: a shorter part of the next file is not read, see selectDetailParts)
            extended.to += getExtension(start + length - range.to, length);
        }
    }
    range = extended;
    return true;
}

} // namespace history
} // namespace eez
