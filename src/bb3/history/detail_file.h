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

/* The files of the detail

The samples of the fields of a rule (rule.h), in the folder
samples/<source>/detail/<rule> of the history folder, or of a recording, in
samples/<source>/recordings/<id>. A file is named by the UTC time of its first sample
(20261222-093354.dat), a new one is started every hour or when the file is big
(detail_writer.h).

The data chunks (chunk_file.h) are CHUNK_DETAIL, ChunkHeader::time is the time of
the first sample, UTC, microseconds since 1970:

    DetailHeader
    Record[]        of each DETAIL_BLOCK_SIZE samples, the last can have fewer
    float[]         the samples: the average of the readings in the period of
                    the sample, NAN if there are none
    SampleRange[]   with DETAIL_FLAG_RANGES: the smallest and the largest reading of each
                    sample

DetailHeader::flags tell if the samples follow the ones of the chunk before without a
gap: the time of a chunk can't tell it, it is corrected by the sync pulses.
DetailHeader::period is the one the module tells, clockError tells how much longer it
really is (sample_times.h).

A sample of a bit field has the AND of the readings in bits 0 - 7 and the OR in
bits 8 - 15.
*/

#include <math.h>
#include <stdint.h>

#include <functional>
#include <string>
#include <vector>

#include <bb3/history/chunk_file.h>
#include <bb3/history/detail_parts.h>
#include <bb3/history/detail_recorder.h>
#include <bb3/history/record.h>

namespace eez {
namespace history {

static const uint32_t DETAIL_BLOCK_SIZE = 64;

// The first sample follows the last one of the chunk before of the field, none is missing.
static const uint16_t DETAIL_FLAG_CONTINUES = 1 << 0;
// every sample has a value
static const uint16_t DETAIL_FLAG_COMPLETE = 1 << 1;
// the samples have their ranges
static const uint16_t DETAIL_FLAG_RANGES = 1 << 2;

// a chunk has at most so many
static const size_t MAX_CHUNK_SAMPLES = 65536;

struct DetailHeader {
    double period; // seconds
    uint32_t count; // of the samples
    uint16_t flags; // DETAIL_FLAG_...
    int16_t clockError; // of the period, 0.1 ppm
    Record record; // of all the samples
};
static_assert(sizeof(DetailHeader) == 32, "DetailHeader");

// the record of a sample, range: nullptr if it is not known
inline Record getSampleRecord(float sample, const SampleRange *range, double period, bool bits) {
    if (isnan(sample)) {
        return EMPTY_RECORD;
    }
    if (bits) {
        return { (float)((int)sample & 0xFF), (float)((int)sample >> 8), NAN, (float)period };
    }
    return { range ? range->min : sample, range ? range->max : sample, sample, (float)period };
}

// continues: DETAIL_FLAG_CONTINUES, realPeriod: at most MAX_CLOCK_ERROR off the period, ranges: of each
// sample or empty
bool writeDetail(ChunkWriter &writer, const FieldInfo &field, double time, double period, double realPeriod,
                 const std::vector<float> &samples, bool continues, const std::vector<SampleRange> &ranges = {});

// Writes the samples of a CHUNK_DETAIL chunk that are not in from - to, false on a write
// error. isAnyLeft is set if there are some.
bool writeDetailOutside(ChunkWriter &writer, const FieldInfo &field, int64_t chunkTime, ChunkPayload &payload, double from, double to,
                        bool &isAnyLeft);

// The samples of a chunk that are in the range.
struct DetailChunk {
    double time;
    // the one the module tells, and by the clock of BB3+
    double period;
    double realPeriod;
    uint32_t count;
    // as the flags of the chunk
    bool continues;
    bool isComplete;
    // Reads some of them, false if they can't be read.
    std::function<bool(uint32_t first, uint32_t count, float *samples)> read;
    // the same of their ranges, empty if they have none
    std::function<bool(uint32_t first, uint32_t count, SampleRange *ranges)> readRanges;
    // Reads all of them, ranges is empty if they have none.
    bool readAll(std::vector<float> &samples, std::vector<SampleRange> &ranges) const;
};

// Gets the samples that are read. A function that is empty is not needed.
struct DetailReader {
    std::function<void(const DetailChunk &chunk)> onChunk;
    // each sample, or each block or chunk of samples if it is at most maxRecordTime long and all of it is read
    std::function<void(double time, double length, const Record &record)> onRecord;
    double maxRecordTime = 0;
};
// Reads the samples of the field in the file with from <= time < to.
bool readDetailFile(const std::string &path, const FieldInfo &field, double from, double to, const DetailReader &reader);

// Samples that are not in a file yet (DetailWriter::getUnwritten), without a gap.
struct UnwrittenSamples {
    double time = 0;
    double period = 0;
    double realPeriod = 0;
    bool continues = false;
    std::vector<float> samples;
    // empty: they have none
    std::vector<SampleRange> ranges;
};
struct UnwrittenRun {
    // 0: of a rule
    int64_t recordingId;
    std::shared_ptr<const UnwrittenSamples> samples;
};
// Of a file or not written yet.
bool readDetailPart(const DetailPart &part, const FieldInfo &field, const DetailReader &reader);

// Adds samples to what a file has of the field.
void addToFields(std::vector<DetailFileField> &fields, const FieldInfo &info, double from, double to, double period, bool hasRanges);
// What the file has of its fields, false if it can't be read or has no samples.
bool getDetailFileFields(const std::string &path, std::vector<DetailFileField> &fields);

// Writes the samples of the files, given in the order of their time, to a new one with as few chunks as possible: it
// is read faster and is smaller. False if it can't be done.
bool mergeDetailFiles(const std::vector<std::string> &paths, const std::string &newPath, const SourceInfo &source);

// "20261222-093354"
std::string getDetailFileName(double time);

} // namespace history
} // namespace eez
