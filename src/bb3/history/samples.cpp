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

// Tells if a chunk follows the one before.
class ChunkSequence {
public:
    bool isAfterGap(const DetailChunk &chunk) {
        bool isAfterGap = !chunk.continues || chunk.period != m_period || fabs(chunk.time - m_end) > MAX_TIME_STEP;
        m_period = chunk.period;
        m_end = chunk.time + chunk.count * chunk.realPeriod;
        return isAfterGap;
    }

private:
    double m_period = 0;
    double m_end = 0;
};

bool readSamples(const std::vector<DetailPart> &parts, const FieldInfo &field, uint32_t maxCount, Samples &samples) {
    samples = Samples();

    // of the first sample of each chunk
    std::vector<SampleTime> times;
    std::vector<double> realPeriods;
    // and of each part
    std::vector<uint64_t> positions;

    analysis::LongestRun run;
    ChunkSequence sequence;
    std::vector<float> buffer;
    DetailReader reader;
    reader.onChunk = [&](const DetailChunk &chunk) {
        if (sequence.isAfterGap(chunk)) {
            run.end();
        }
        times.push_back({ (double)run.getPosition(), chunk.time });
        realPeriods.push_back(chunk.realPeriod);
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

DetailSampleReader::DetailSampleReader(const std::vector<DetailPart> &parts, const FieldInfo &field, uint64_t maxCount, double origin)
    : m_parts(parts), m_field(field), m_maxCount(maxCount), m_origin(origin) {
}

void DetailSampleReader::select() {
    if (m_isSelected) {
        return;
    }
    m_isSelected = true;
    // the newest part first: there can be a lot of older ones
    for (size_t i = m_parts.size(); i-- > 0;) {
        struct Chunk {
            double time;
            double period;
            uint32_t count;
        };
        std::vector<Chunk> chunks;
        DetailReader reader;
        reader.onChunk = [&](const DetailChunk &chunk) { chunks.push_back({ chunk.time, chunk.realPeriod, chunk.count }); };
        readDetailPart(m_parts[i], m_field, reader);
        if (isnan(m_period) && !chunks.empty()) {
            m_period = chunks.back().period;
        }
        for (auto chunk = chunks.rbegin(); chunk != chunks.rend(); ++chunk) {
            uint64_t count = std::min<uint64_t>(chunk->count, m_maxCount - m_count);
            m_count += count;
            if (count < chunk->count) {
                m_parts[i].firstMiddle = chunk->time + (chunk->count - count + 0.5) * chunk->period;
                m_parts.erase(m_parts.begin(), m_parts.begin() + i);
                return;
            }
        }
    }
}

uint64_t DetailSampleReader::getCount() {
    select();
    return m_count;
}

double DetailSampleReader::getPeriod() {
    select();
    return m_period;
}

bool DetailSampleReader::getRange(float &min, float &max) {
    select();
    min = INFINITY;
    max = -INFINITY;
    // of the samples, the records of the ones with ranges have the range of their readings
    bool hasRanges = false;
    std::vector<float> samples;
    DetailReader reader;
    reader.maxRecordTime = INFINITY;
    reader.onChunk = [&](const DetailChunk &chunk) {
        hasRanges = (bool)chunk.readRanges;
        samples.resize(hasRanges ? chunk.count : 0);
        if (hasRanges && chunk.read(0, chunk.count, samples.data())) {
            for (float sample : samples) {
                min = fminf(min, sample);
                max = fmaxf(max, sample);
            }
        }
    };
    reader.onRecord = [&](double, double, const Record &record) {
        if (!hasRanges) {
            min = fminf(min, record.min);
            max = fmaxf(max, record.max);
        }
    };
    for (const auto &part : m_parts) {
        readDetailPart(part, m_field, reader);
    }
    return min <= max;
}

bool DetailSampleReader::read(const OnBlock &onBlock) {
    select();
    ChunkSequence sequence;
    std::vector<float> values;
    bool isStopped = false;
    DetailReader reader;
    reader.onChunk = [&](const DetailChunk &chunk) {
        if (isStopped) {
            return;
        }
        values.resize(chunk.count);
        if (!chunk.read(0, chunk.count, values.data())) {
            sequence = ChunkSequence();
            return;
        }
        isStopped = !onBlock({ values.data(), values.size(), chunk.time - m_origin, chunk.realPeriod, sequence.isAfterGap(chunk) });
    };
    for (size_t i = 0; i < m_parts.size() && !isStopped; i++) {
        // (a file that was deleted meanwhile has no samples)
        readDetailPart(m_parts[i], m_field, reader);
    }
    return true;
}

void selectMiddles(std::vector<DetailPart> &parts, double from, double to) {
    for (auto &part : parts) {
        part.firstMiddle = std::max(part.firstMiddle, from);
        part.lastMiddle = std::min(part.lastMiddle, to);
    }
}

bool readSampleAt(const std::vector<DetailPart> &parts, const FieldInfo &field, double time, DataPoint &point) {
    bool isFound = false;
    // of a sample; the times are corrected, so there can be a bit of time between two of them
    double nearest = 0.5;
    DetailReader reader;
    reader.onChunk = [&](const DetailChunk &chunk) {
        double position = (time - chunk.time) / chunk.realPeriod;
        uint32_t index = (uint32_t)std::clamp(floor(position + 1e-6), 0.0, chunk.count - 1.0);
        double distance = std::max({ index - position, position - (index + 1.0), 0.0 });
        // where two rules meet a longer sample can be over the shorter ones
        bool isShorter = isFound && chunk.realPeriod < 0.99 * point.length && distance <= 0.5;
        bool isLonger = isFound && chunk.realPeriod > 1.01 * point.length;
        float sample;
        SampleRange range;
        if ((isShorter || (!isLonger && distance <= nearest)) && chunk.read(index, 1, &sample) && (!chunk.readRanges || chunk.readRanges(index, 1, &range))) {
            nearest = distance;
            isFound = true;
            Record record = getSampleRecord(sample, chunk.readRanges ? &range : nullptr, chunk.period, field.bits > 0);
            point = { chunk.time + index * chunk.realPeriod, chunk.realPeriod, record, !chunk.readRanges };
        }
    };
    for (const auto &part : parts) {
        readDetailPart(part, field, reader);
    }
    return isFound;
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
