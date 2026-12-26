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

#include <bb3/analysis/samples_file.h>

#include <math.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <vector>

#include <eez/core/util.h>

#include <bb3/storage/file.h>
#include <bb3/storage/storage.h>

namespace eez {
namespace analysis {

static const size_t HEADER_BUFFER_SIZE = 16 * 1024;

// A row for each value, the first one at 0 of the horizontal axis.
struct Column {
    const char *comment;
    Unit xUnit;
    double step;
    dlog_file::RowType rowType;
    dlog_file::ScaleType yScaleType;
    // of what is analysed, seconds
    double duration;
    const std::vector<float> &values;
};

static std::vector<uint8_t> makeHeader(const Column &column, double startTime, const dlog_file::YAxis &yAxis) {
    auto parameters = std::make_unique<dlog_file::Parameters>();
    memset((void *)parameters.get(), 0, sizeof(*parameters));
    stringCopy(parameters->comment, sizeof(parameters->comment), column.comment);
    parameters->startTime = (uint32_t)std::max(floor(startTime), 0.0);
    parameters->finalDuration = column.duration;
    parameters->xAxis.unit = column.xUnit;
    parameters->xAxis.step = (float)column.step;
    parameters->xAxis.rowType = column.rowType;
    parameters->xAxis.range = { 0, (float)((double)column.values.size() * column.step) };
    parameters->yAxis.unit = UNIT_UNKNOWN;
    parameters->yAxis.dataType = dlog_file::DATA_TYPE_FLOAT;
    parameters->yAxis.transformScale = 1;
    parameters->yAxisScaleType = column.yScaleType;

    parameters->numYAxes = 1;
    dlog_file::YAxis &fileAxis = parameters->yAxes[0];
    fileAxis = yAxis;
    fileAxis.dataType = dlog_file::DATA_TYPE_FLOAT;
    fileAxis.transformOffset = 0;
    fileAxis.transformScale = 1;
    auto range = std::minmax_element(column.values.begin(), column.values.end());
    fileAxis.range = { *range.first, *range.first < *range.second ? *range.second : *range.first + 1 };

    std::vector<uint8_t> header(HEADER_BUFFER_SIZE);
    dlog_file::Writer writer;
    writer.setBuffer(header.data(), (uint32_t)header.size());
    writer.reset();
    writer.writeFileHeaderAndMetaFields(*parameters);
    uint32_t numRows = (uint32_t)column.values.size();
    memcpy(header.data() + writer.getDataSizeFieldOffset(), &numRows, sizeof(numRows));
    header.resize(writer.getDataOffset());
    return header;
}

static bool writeFile(const std::string &filePath, const Column &column, double startTime, const dlog_file::YAxis &yAxis) {
    if (column.values.empty()) {
        return false;
    }
    std::vector<uint8_t> header = makeHeader(column, startTime, yAxis);
    storage::File file;
    if (!file.open(filePath.c_str(), storage::File::MODE_CREATE)) {
        return false;
    }
    // a row is a float
    size_t size = column.values.size() * sizeof(float);
    bool ok = file.write(header.data(), header.size()) == header.size() && file.write(column.values.data(), size) == size;
    ok = file.close() && ok;
    if (!ok) {
        storage::deleteFile(filePath.c_str(), nullptr);
        return false;
    }
    onStorageFileChangeHook(filePath.c_str());
    return true;
}

bool writeSamplesFile(const std::string &filePath, const history::Samples &samples, double startTime, const dlog_file::YAxis &yAxis) {
    double duration = (double)samples.values.size() * samples.period;
    dlog_file::RowType rowType = samples.arePoints ? dlog_file::ROW_TYPE_POINT : dlog_file::ROW_TYPE_INTERVAL;
    return writeFile(filePath, { "Analysis", UNIT_SECOND, samples.period, rowType, dlog_file::SCALE_LINEAR, duration, samples.values }, startTime, yAxis);
}

bool writeSpectrumFile(const std::string &filePath, const SpectrumResult &spectrum, double startTime, const dlog_file::YAxis &yAxis,
                       dlog_file::ScaleType yScaleType) {
    double duration = (double)spectrum.numUsedSamples / spectrum.sampleRate;
    return writeFile(filePath, { "Spectrum", UNIT_HERTZ, spectrum.binWidth, dlog_file::ROW_TYPE_POINT, yScaleType, duration, spectrum.rms }, startTime, yAxis);
}

} // namespace analysis
} // namespace eez
