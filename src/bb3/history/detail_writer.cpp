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
#include <filesystem>
#include <system_error>

#include <bb3/history/detail_file.h>
#include <bb3/history/detail_writer.h>
#include <bb3/history/field_recorder.h>

namespace eez {
namespace history {

namespace fs = std::filesystem;

DetailWriter::DetailWriter(const std::string &historyFolder, const std::string &folder, const DetailFile &file, const SourceInfo &source,
                           const std::vector<FieldInfo> &fields)
    : m_historyFolder(historyFolder), m_folder(folder), m_source(source), m_file(file) {
    for (const auto &info : fields) {
        m_fields.emplace_back();
        m_fields.back().info = info;
    }
}

bool DetailWriter::add(int fieldIndex, const Block &block) {
    Field &field = m_fields[fieldIndex];
    double time = block.time + block.utcOffset;
    double expected = field.time + field.samples.size() * field.period;
    bool ok = true;
    if (!field.samples.empty() &&
        (block.gap || block.period != field.period || block.ranges.empty() != field.ranges.empty() ||
         fabs(time - expected) > MAX_DETAIL_TIME_STEP ||
         field.samples.size() + block.values.size() > MAX_CHUNK_SAMPLES)) {
        ok = write(field);
    }
    if (field.samples.empty()) {
        field.continues = field.canContinue && !block.gap && block.period == field.period;
        field.time = time;
        field.period = block.period;
    }
    field.canContinue = true;
    field.times.push_back({ (double)field.samples.size(), time });
    field.samples.insert(field.samples.end(), block.values.begin(), block.values.end());
    field.ranges.insert(field.ranges.end(), block.ranges.begin(), block.ranges.end());
    return ok;
}

void DetailWriter::skip(int field) {
    m_fields[field].canContinue = false;
}

bool DetailWriter::copy(int field, double time, double period, double realPeriod, const std::vector<float> &samples, bool continues,
                        const std::vector<SampleRange> &ranges) {
    return writeSamples(m_fields[field], time, period, realPeriod, samples, continues, ranges);
}

// Their time, realPeriod: by the clock of BB3+.
double DetailWriter::getTime(const Field &field, double &realPeriod) {
    realPeriod = field.period;
    return fitSampleTimes(field.times, 0, (double)field.samples.size(), realPeriod);
}

bool DetailWriter::getUnwritten(const FieldInfo &info, UnwrittenSamples &unwritten) const {
    for (const auto &field : m_fields) {
        if (field.info.isSame(info) && !field.samples.empty()) {
            unwritten.time = getTime(field, unwritten.realPeriod);
            unwritten.period = field.period;
            unwritten.continues = field.continues;
            unwritten.samples = field.samples;
            unwritten.ranges = field.ranges;
            return true;
        }
    }
    return false;
}

bool DetailWriter::write(Field &field) {
    if (field.samples.empty()) {
        return true;
    }
    double realPeriod;
    double time = getTime(field, realPeriod);
    bool ok = writeSamples(field, time, field.period, realPeriod, field.samples, field.continues, field.ranges);
    field.canContinue = ok;
    field.samples.clear();
    field.ranges.clear();
    field.times.clear();
    return ok;
}

// The first samples open the file.
bool DetailWriter::writeSamples(Field &field, double time, double period, double realPeriod, const std::vector<float> &samples, bool continues,
                                const std::vector<SampleRange> &ranges) {
    double end = time + samples.size() * realPeriod;
    if (!m_writer.isOpen()) {
        std::string path = m_folder + "/" + getDetailFileName(time);
        // e.g. the clock was changed
        std::string suffix;
        std::error_code ec;
        for (int i = 2; fs::exists(fs::u8path(m_historyFolder + "/" + path + suffix + ".dat"), ec); i++) {
            suffix = "-" + std::to_string(i);
        }
        m_file.path = path + suffix + ".dat";
        m_file.from = time;
        m_file.to = end;
        m_file.size = 0;
        m_file.fields.clear();
        m_openTime = getMonotonicTime();
        if (!m_writer.open(m_historyFolder + "/" + m_file.path, (int64_t)floor(time), m_source)) {
            return false;
        }
    }
    bool ok = writeDetail(m_writer, field.info, time, period, realPeriod, samples, continues, ranges);
    addToFields(m_file.fields, field.info, time, end, period, !ranges.empty());
    m_file.from = std::min(m_file.from, time);
    m_file.to = std::max(m_file.to, end);
    m_isChanged = true;
    return ok;
}

bool DetailWriter::finishWrite() {
    bool ok = true;
    for (auto &field : m_fields) {
        ok = write(field) && ok;
    }
    m_file.size = m_writer.isOpen() ? m_writer.getSize() : m_file.size;
    return ok;
}

double DetailWriter::getEnd() const {
    double end = m_file.to;
    for (const auto &field : m_fields) {
        if (!field.samples.empty()) {
            end = std::max(end, field.time + field.samples.size() * field.period);
        }
    }
    return end;
}

bool DetailWriter::getTimeRange(double &from, double &to) const {
    from = m_writer.isOpen() ? m_file.from : INFINITY;
    to = m_writer.isOpen() ? m_file.to : -INFINITY;
    for (const auto &field : m_fields) {
        if (!field.samples.empty()) {
            from = std::min(from, field.time);
            to = std::max(to, field.time + field.samples.size() * field.period);
        }
    }
    return from < to;
}

bool DetailWriter::getTimeRange(const FieldInfo &info, double &from, double &to) const {
    from = INFINITY;
    to = -INFINITY;
    for (const auto &field : m_file.fields) {
        if (m_writer.isOpen() && field.info.isSame(info)) {
            from = field.from;
            to = field.to;
        }
    }
    for (const auto &field : m_fields) {
        if (field.info.isSame(info) && !field.samples.empty()) {
            from = std::min(from, field.time);
            to = std::max(to, field.time + field.samples.size() * field.period);
        }
    }
    return from < to;
}

bool DetailWriter::flushFile() {
    if (!m_writer.isOpen()) {
        return true;
    }
    m_file.size = m_writer.getSize();
    return m_writer.flush();
}

bool DetailWriter::flush() {
    bool ok = finishWrite();
    return flushFile() && ok;
}

bool DetailWriter::sync() {
    bool ok = finishWrite();
    return (!m_writer.isOpen() || !m_isChanged || m_writer.sync()) && ok;
}

bool DetailWriter::finish() {
    bool ok = finishWrite();
    if (m_writer.isOpen()) {
        ok = m_writer.finish() && ok;
        m_file.size = m_writer.getSize();
        close();
    }
    return ok;
}

void DetailWriter::close() {
    m_writer.close();
}

} // namespace history
} // namespace eez
