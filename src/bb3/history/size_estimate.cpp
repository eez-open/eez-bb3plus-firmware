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

#include <bb3/history/detail_file.h>
#include <bb3/history/size_estimate.h>

namespace eez {
namespace history {

static const double MIN_DETAIL_FILE_TIME = 60;
static const uint64_t MIN_DETAIL_FILE_SIZE = 64 * 1024;
static const int DETAIL_FILES_PER_LIMIT = 8;

DetailFileLimits getDetailFileLimits(const Rule &rule) {
    bool isMerged = rule.period >= MIN_RANGE_PERIOD;
    DetailFileLimits limits = { MAX_DETAIL_FILE_TIME, MAX_DETAIL_FILE_SIZE, isMerged ? MAX_MERGED_FILE_TIME : 0, isMerged ? MAX_MERGED_FILE_SIZE : 0 };
    if (rule.keep > 0) {
        double time = std::max(rule.keep / DETAIL_FILES_PER_LIMIT, MIN_DETAIL_FILE_TIME);
        limits.time = std::min(limits.time, time);
        limits.mergedTime = std::min(limits.mergedTime, time);
    }
    if (rule.maxSize > 0) {
        uint64_t size = std::max((uint64_t)rule.maxSize / DETAIL_FILES_PER_LIMIT, MIN_DETAIL_FILE_SIZE);
        limits.size = std::min(limits.size, size);
        limits.mergedSize = std::min(limits.mergedSize, size);
    }
    return limits;
}

// Bytes per second of the samples of a field: a chunk (detail_file.h) at each write.
static double getDetailRate(double period, const Rule &rule) {
    double chunkTime = WRITE_PERIOD;
    double sampleSize = sizeof(float);
    if (rule.period >= MIN_RANGE_PERIOD) {
        // the most of them are in merged files
        chunkTime = std::min(MAX_DETAIL_FILE_TIME, MAX_CHUNK_SAMPLES * period);
        sampleSize += sizeof(SampleRange);
    }
    double count = chunkTime / period;
    double numBlocks = ceil(count / DETAIL_BLOCK_SIZE);
    return (sizeof(ChunkIndexEntry) + INDEXED_PAYLOAD_SIZE + sizeof(ChunkHeader) + sizeof(DetailHeader) + numBlocks * sizeof(Record) + count * sampleSize) / chunkTime;
}

double estimateDetailSize(const Rule &rule, const std::vector<double> &periods) {
    double rate = 0;
    for (double period : periods) {
        rate += getDetailRate(period, rule);
    }
    if (rate == 0) {
        return 0;
    }
    double size = INFINITY;
    if (rule.keep > 0) {
        // a file is deleted when all of it is too old
        DetailFileLimits limits = getDetailFileLimits(rule);
        double fileTime = std::max(std::min(limits.time, (double)limits.size / rate), std::min(limits.mergedTime, (double)limits.mergedSize / rate));
        size = rate * (rule.keep + fileTime);
    }
    return rule.maxSize > 0 ? std::min(size, (double)rule.maxSize) : size;
}

} // namespace history
} // namespace eez
