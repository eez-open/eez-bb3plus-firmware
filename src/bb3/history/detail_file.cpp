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

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <utility>

#include <bb3/history/detail_file.h>
#include <bb3/history/sample_times.h>

namespace eez {
namespace history {

static uint32_t getNumBlocks(uint32_t count) {
    return (count + DETAIL_BLOCK_SIZE - 1) / DETAIL_BLOCK_SIZE;
}

static constexpr double CLOCK_ERROR_UNIT = 1e-7;
static_assert(MAX_CLOCK_ERROR / CLOCK_ERROR_UNIT < INT16_MAX, "DetailHeader::clockError");

static double getRealPeriod(const DetailHeader &header) {
    return header.period * (1 + header.clockError * CLOCK_ERROR_UNIT);
}

bool writeDetail(ChunkWriter &writer, const FieldInfo &field, double time, double period, double realPeriod,
                 const std::vector<float> &samples, bool continues) {
    if (samples.empty()) {
        return true;
    }
    bool bits = field.bits > 0;
    DetailHeader header = {};
    header.period = period;
    header.clockError = (int16_t)lround(std::clamp(realPeriod / period - 1, -MAX_CLOCK_ERROR, MAX_CLOCK_ERROR) / CLOCK_ERROR_UNIT);
    header.count = (uint32_t)samples.size();
    header.flags = continues ? DETAIL_FLAG_CONTINUES : 0;
    if (std::none_of(samples.begin(), samples.end(), [](float sample) { return isnan(sample); })) {
        header.flags |= DETAIL_FLAG_COMPLETE;
    }
    header.record = EMPTY_RECORD;
    std::vector<Record> blocks(getNumBlocks(header.count), EMPTY_RECORD);
    for (uint32_t i = 0; i < header.count; i++) {
        addRecord(blocks[i / DETAIL_BLOCK_SIZE], getSampleRecord(samples[i], period, bits), bits);
    }
    for (const auto &block : blocks) {
        addRecord(header.record, block, bits);
    }

    std::vector<uint8_t> payload(sizeof(header) + blocks.size() * sizeof(Record) + samples.size() * sizeof(float));
    memcpy(payload.data(), &header, sizeof(header));
    memcpy(payload.data() + sizeof(header), blocks.data(), blocks.size() * sizeof(Record));
    memcpy(payload.data() + sizeof(header) + blocks.size() * sizeof(Record), samples.data(), samples.size() * sizeof(float));
    return writer.write(field, CHUNK_DETAIL, (int64_t)llround(time * 1e6), payload.data(), (uint32_t)payload.size());
}

static bool readHeader(ChunkPayload &payload, DetailHeader &header) {
    return payload.read(&header, 0, sizeof(header)) && header.period > 0 &&
        payload.getLength() == sizeof(header) + (uint64_t)getNumBlocks(header.count) * sizeof(Record) + (uint64_t)header.count * sizeof(float);
}

bool writeDetailOutside(ChunkWriter &writer, const FieldInfo &field, int64_t chunkTime, ChunkPayload &payload, double from, double to,
                        bool &isAnyLeft) {
    // (a damaged chunk is not there any more after it)
    DetailHeader header;
    std::vector<uint8_t> data;
    if (!readHeader(payload, header) || !payload.readAll(data)) {
        return true;
    }
    double time = (double)chunkTime / 1e6;
    double period = getRealPeriod(header);
    // the samples before begin end at from or before it, the ones from end on start at to
    // or after it
    uint32_t begin = (uint32_t)std::clamp(floor((from - time) / period + 1e-6), 0.0, (double)header.count);
    uint32_t end = (uint32_t)std::clamp(ceil((to - time) / period - 1e-6), 0.0, (double)header.count);
    if (begin >= end) {
        begin = end = header.count;
    }

    std::vector<float> samples(header.count);
    memcpy(samples.data(), data.data() + sizeof(header) + getNumBlocks(header.count) * sizeof(Record), header.count * sizeof(float));
    isAnyLeft = isAnyLeft || begin > 0 || end < header.count;
    bool continues = (header.flags & DETAIL_FLAG_CONTINUES) != 0;
    return writeDetail(writer, field, time, header.period, period, { samples.begin(), samples.begin() + begin }, continues) &&
        writeDetail(writer, field, time + end * period, header.period, period, { samples.begin() + end, samples.end() }, false);
}

// The ones of the samples from the time that are of the part: the first one, and the end of them.
static std::pair<uint32_t, uint32_t> getSamplesOfPart(const DetailPart &part, double time, double period, uint32_t count) {
    // of an UTC time in seconds in a double
    static const double TIME_RESOLUTION = 5e-7;
    auto toIndex = [&](double index) { return (uint32_t)std::clamp(index, 0.0, (double)count); };
    double tolerance = std::min(1e-6 + TIME_RESOLUTION / period, 0.25);
    uint32_t begin = std::max(toIndex(ceil((part.from - time) / period - 1e-6)), toIndex(ceil((part.firstMiddle - time) / period - 0.5 - tolerance)));
    uint32_t end = std::min(toIndex(ceil((part.to - time) / period - 1e-6)), toIndex(floor((part.lastMiddle - time) / period - 0.5 + tolerance) + 1));
    return { begin, std::max(begin, end) };
}

static bool readFilePart(const DetailPart &part, const FieldInfo &field, const DetailReader &reader) {
    ChunkReader chunks;
    chunks.onChunk = [&](const FieldInfo &chunkField, uint16_t type, int64_t chunkTime, ChunkPayload &payload) {
        double time = (double)chunkTime / 1e6;
        DetailHeader header;
        if (type != CHUNK_DETAIL || !chunkField.isSame(field) || time >= part.to || !readHeader(payload, header)) {
            return;
        }
        double period = getRealPeriod(header);
        auto samplesOfPart = getSamplesOfPart(part, time, period, header.count);
        uint32_t begin = samplesOfPart.first;
        uint32_t end = samplesOfPart.second;
        if (begin == end) {
            return;
        }
        uint32_t numBlocks = getNumBlocks(header.count);
        auto readSamples = [&](uint32_t first, uint32_t count, float *samples) {
            uint32_t offset = (uint32_t)(sizeof(header) + numBlocks * sizeof(Record) + (begin + first) * sizeof(float));
            return payload.read(samples, offset, count * (uint32_t)sizeof(float));
        };
        if (reader.onChunk) {
            reader.onChunk({ time + begin * period, header.period, period, end - begin, begin == 0 && (header.flags & DETAIL_FLAG_CONTINUES) != 0,
                             (header.flags & DETAIL_FLAG_COMPLETE) != 0, readSamples });
        }
        if (!reader.onRecord) {
            return;
        }

        if (begin == 0 && end == header.count && header.count * period <= reader.maxRecordTime) {
            reader.onRecord(time, header.count * period, header.record);
            return;
        }

        std::vector<float> samples;
        auto addSamples = [&](uint32_t first, uint32_t last) {
            samples.resize(last - first);
            if (first < last && readSamples(first - begin, last - first, samples.data())) {
                for (uint32_t i = first; i < last; i++) {
                    reader.onRecord(time + i * period, period, getSampleRecord(samples[i - first], header.period, field.bits > 0));
                }
            }
        };

        // the whole blocks, and the samples before and after them
        uint32_t firstBlock = (begin + DETAIL_BLOCK_SIZE - 1) / DETAIL_BLOCK_SIZE;
        uint32_t endBlock = end == header.count ? numBlocks : end / DETAIL_BLOCK_SIZE;
        if (DETAIL_BLOCK_SIZE * period <= reader.maxRecordTime && firstBlock < endBlock) {
            addSamples(begin, firstBlock * DETAIL_BLOCK_SIZE);
            std::vector<Record> blocks(numBlocks);
            if (payload.read(blocks.data(), sizeof(header), numBlocks * (uint32_t)sizeof(Record))) {
                for (uint32_t i = firstBlock; i < endBlock; i++) {
                    uint32_t count = std::min(DETAIL_BLOCK_SIZE, header.count - i * DETAIL_BLOCK_SIZE);
                    reader.onRecord(time + i * DETAIL_BLOCK_SIZE * period, count * period, blocks[i]);
                }
            }
            addSamples(std::min(endBlock * DETAIL_BLOCK_SIZE, end), end);
        } else {
            addSamples(begin, end);
        }
    };
    return readChunkFile(part.path, FILE_DETAIL, chunks);
}

bool readDetailFile(const std::string &path, const FieldInfo &field, double from, double to, const DetailReader &reader) {
    return readFilePart({ path, from, to }, field, reader);
}

static void readUnwrittenPart(const DetailPart &part, const FieldInfo &field, const DetailReader &reader) {
    const UnwrittenSamples &unwritten = *part.unwritten;
    const auto &samples = unwritten.samples;
    double period = unwritten.realPeriod;
    auto samplesOfPart = getSamplesOfPart(part, unwritten.time, period, (uint32_t)samples.size());
    uint32_t begin = samplesOfPart.first;
    uint32_t end = samplesOfPart.second;
    if (begin == end) {
        return;
    }
    if (reader.onChunk) {
        auto read = [&](uint32_t first, uint32_t count, float *output) {
            std::copy_n(samples.begin() + begin + first, count, output);
            return true;
        };
        bool isComplete = std::none_of(samples.begin() + begin, samples.begin() + end, [](float sample) { return isnan(sample); });
        reader.onChunk({ unwritten.time + begin * period, unwritten.period, period, end - begin, begin == 0 && unwritten.continues, isComplete, read });
    }
    if (reader.onRecord) {
        for (uint32_t i = begin; i < end; i++) {
            reader.onRecord(unwritten.time + i * period, period, getSampleRecord(samples[i], unwritten.period, field.bits > 0));
        }
    }
}

bool readDetailPart(const DetailPart &part, const FieldInfo &field, const DetailReader &reader) {
    if (!part.unwritten) {
        return readFilePart(part, field, reader);
    }
    readUnwrittenPart(part, field, reader);
    return true;
}

bool getDetailFileTime(const std::string &path, double &from, double &to) {
    bool found = false;
    ChunkReader chunks;
    chunks.onChunk = [&](const FieldInfo &, uint16_t type, int64_t chunkTime, ChunkPayload &payload) {
        DetailHeader header;
        if (type != CHUNK_DETAIL || !readHeader(payload, header)) {
            return;
        }
        double time = (double)chunkTime / 1e6;
        double end = time + header.count * getRealPeriod(header);
        from = found ? std::min(from, time) : time;
        to = found ? std::max(to, end) : end;
        found = true;
    };
    return readChunkFile(path, FILE_DETAIL, chunks) && found;
}

std::string getDetailFileName(double time) {
    int64_t seconds = (int64_t)floor(time);
    int64_t day = floorTime(seconds, SECONDS_PER_DAY);
    int year;
    unsigned month, dayOfMonth;
    getDate(day / SECONDS_PER_DAY, year, month, dayOfMonth);
    unsigned second = (unsigned)(seconds - day);
    char name[64];
    snprintf(name, sizeof(name), "%04d%02u%02u-%02u%02u%02u", year, month, dayOfMonth, second / 3600, second / 60 % 60, second % 60);
    return name;
}

} // namespace history
} // namespace eez
