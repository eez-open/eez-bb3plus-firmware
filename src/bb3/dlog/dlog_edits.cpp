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

#include <eez/conf-internal.h>

#include <string.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <mutex>

#include <eez/core/util.h>

#include <bb3/dlog/dlog_edits.h>
#include <bb3/dlog/dlog_file.h>
#include <bb3/storage/storage.h>

namespace eez {
namespace dlog_file {

static const char FOOTER_MAGIC[8] = { 'E', 'E', 'Z', '-', 'E', 'D', 'I', 'T' };
static const uint32_t MIN_SLOT_SIZE = 4096;
static const uint32_t SLOT_SIZE_STEP = 1024;
// more is not from us
static const uint32_t MAX_SLOT_SIZE = 16 * 1024 * 1024;
static const uint32_t MAX_DATA_OFFSET = 1024 * 1024;

struct Footer {
    uint32_t slotSize;
    uint32_t reserved;
    char magic[sizeof(FOOTER_MAGIC)];
};
static_assert(sizeof(Footer) == 16, "Footer");

struct SlotHeader {
    uint32_t crc;
    uint32_t number;
    uint32_t length;
};
static_assert(sizeof(SlotHeader) == 12, "SlotHeader");

////////////////////////////////////////////////////////////////////////////////
// The fields

const Edits::Axis *Edits::findAxis(int unit) const {
    auto axis = std::find_if(axes.begin(), axes.end(), [&](const Axis &axis) { return axis.unit == unit; });
    return axis == axes.end() ? nullptr : &*axis;
}

Edits::Axis &Edits::getAxis(int unit) {
    for (auto &axis : axes) {
        if (axis.unit == unit) {
            return axis;
        }
    }
    axes.push_back(Axis());
    axes.back().unit = unit;
    return axes.back();
}

class FieldWriter {
public:
    std::string fields;

    void begin(uint8_t id) {
        m_start = fields.size();
        value<uint16_t>(0);
        value<uint8_t>(id);
    }
    void end() {
        // a text can't be longer
        fields.resize(std::min<size_t>(fields.size(), m_start + UINT16_MAX));
        uint16_t length = (uint16_t)(fields.size() - m_start);
        memcpy(&fields[m_start], &length, sizeof(length));
    }

    template <typename T>
    void value(T value) {
        fields.append((const char *)&value, sizeof(value));
    }
    void text(const std::string &text) {
        fields += text;
    }
    // from 1, 0: none
    void column(int column) {
        value<uint16_t>((uint16_t)(column + 1));
    }
    // 0: not set
    void number(double number) {
        value<double>(isnan(number) ? 0 : number);
    }

private:
    size_t m_start = 0;
};

class FieldReader {
public:
    FieldReader(const char *data, size_t size) : m_data(data), m_size(size) {
    }

    bool isAtEnd() const {
        return m_size == 0;
    }

    // 0 if there is no more
    template <typename T>
    T value() {
        T value = 0;
        if (m_size < sizeof(T)) {
            m_size = 0;
            return value;
        }
        memcpy(&value, m_data, sizeof(T));
        m_data += sizeof(T);
        m_size -= sizeof(T);
        return value;
    }
    std::string text() {
        std::string text(m_data, m_size);
        m_size = 0;
        return text;
    }
    int column() {
        return (int)value<uint16_t>() - 1;
    }
    double number(bool isSet = true) {
        double number = value<double>();
        return isSet && isfinite(number) ? number : NAN;
    }
    // stays as it is if it is not valid
    void choice(uint8_t &choice, int numChoices) {
        uint8_t number = value<uint8_t>();
        if (number < numChoices) {
            choice = number;
        }
    }

private:
    const char *m_data;
    size_t m_size;
};

static double orZero(double number) {
    return isnan(number) ? 0 : number;
}

static void writeColumns(FieldWriter &writer, const Edits &edits) {
    for (const auto &entry : edits.columns) {
        auto index = (uint8_t)(entry.first + 1);
        const Edits::Column &column = entry.second;
        if (column.isHidden) {
            writer.begin(FIELD_ID_Y_HIDDEN);
            writer.value<uint8_t>(index);
            writer.value<uint8_t>(1);
            writer.end();
        }
        if (!column.color.empty()) {
            writer.begin(FIELD_ID_Y_CUSTOM_COLOR);
            writer.value<uint8_t>(index);
            writer.text(column.color);
            writer.end();
        }
        if (column.hasMeasurements) {
            writer.begin(FIELD_ID_Y_MEASUREMENTS);
            writer.value<uint8_t>(index);
            writer.value<uint32_t>(column.measurements);
            writer.end();
        }
    }
    if (!edits.traces.empty()) {
        writer.begin(FIELD_ID_VIEW_TRACES);
        for (int column : edits.traces) {
            writer.column(column);
        }
        writer.end();
    }
}

static void writeAxes(FieldWriter &writer, const Edits &edits) {
    if (edits.xSpan > 0) {
        writer.begin(FIELD_ID_VIEW_X_SPAN);
        writer.value<double>(edits.xSpan);
        writer.end();
        if (!isnan(edits.xEnd)) {
            writer.begin(FIELD_ID_VIEW_X_END);
            writer.value<double>(edits.xEnd);
            writer.end();
        }
    }
    const Edits::Options &options = edits.options;
    if (options.isSet) {
        writer.begin(FIELD_ID_VIEW_OPTIONS);
        writer.value<uint8_t>((options.alignAxes ? 1 : 0) | (options.showOptions ? 2 : 0) | (options.channelColors ? 4 : 0) |
                              (options.lanes ? 8 : 0) | (options.measureMarkers ? 16 : 0));
        writer.value<uint8_t>(options.readoutSize);
        writer.end();
    }
    for (const auto &axis : edits.axes) {
        writer.begin(FIELD_ID_VIEW_Y_AXIS);
        writer.value<uint8_t>((uint8_t)axis.unit);
        writer.value<uint8_t>((uint8_t)(axis.mode | (axis.includeZero ? 4 : 0) | (axis.isRight ? 8 : 0) | (axis.hasEntered ? 16 : 0)));
        writer.value<double>(axis.min);
        writer.value<double>(axis.max);
        if (axis.hasEntered) {
            writer.value<double>(axis.enteredMin);
            writer.value<double>(axis.enteredMax);
        }
        writer.end();
    }
}

static void writeMarkers(FieldWriter &writer, const Edits::Markers &markers) {
    writer.begin(FIELD_ID_MARKERS);
    writer.value<uint8_t>((markers.isXShown ? 1 : 0) | (markers.isYShown ? 2 : 0) | (isnan(markers.x[0]) ? 0 : 4) | (isnan(markers.x[1]) ? 0 : 8) |
                          (isnan(markers.y[0]) ? 0 : 16) | (isnan(markers.y[1]) ? 0 : 32));
    writer.column(markers.column);
    // (NAN: not set)
    for (double value : { markers.x[0], markers.x[1], markers.y[0], markers.y[1] }) {
        writer.value(value);
    }
    writer.value<uint8_t>(markers.selected);
    writer.end();
}

static void writeSpectrum(FieldWriter &writer, const Edits::Spectrum &spectrum) {
    writer.begin(FIELD_ID_SPECTRUM);
    writer.value<uint8_t>((spectrum.isShown ? 1 : 0) | (spectrum.isHarmonics ? 2 : 0) | (spectrum.isLinearScale ? 4 : 0) |
                          (spectrum.isLinearAxis ? 8 : 0) | (spectrum.isHarmonicsRange ? 16 : 0) | (spectrum.iecSmoothing ? 32 : 0) |
                          (spectrum.thdOfTotal ? 64 : 0));
    writer.value<uint8_t>(spectrum.window);
    writer.value<uint8_t>(spectrum.method);
    writer.value<uint8_t>(spectrum.iecValue);
    writer.value<uint8_t>(spectrum.average);
    writer.value<uint8_t>(spectrum.limitClass);
    writer.column(spectrum.column);
    writer.column(spectrum.voltageColumn);
    writer.value<uint16_t>(spectrum.harmonics);
    writer.value<float>(spectrum.height);
    writer.value<double>(spectrum.fundamental);
    writer.value<double>(spectrum.power);
    writer.value<double>(spectrum.powerFactor);
    writer.end();
}

static void writeAnalysis(FieldWriter &writer, const Edits::Analysis &analysis) {
    bool hasRange = !isnan(analysis.from) && !isnan(analysis.to);
    writer.begin(FIELD_ID_ANALYSIS);
    writer.value<uint8_t>((hasRange ? 1 : 0) | (analysis.zooms[0].isSet ? 2 : 0) | (analysis.zooms[1].isSet ? 4 : 0) |
                          (analysis.zooms[2].isSet ? 8 : 0) | (isnan(analysis.signalCursor) ? 0 : 16) |
                          (isnan(analysis.cursorFrequency) ? 0 : 32));
    writer.number(analysis.from);
    writer.number(analysis.to);
    for (const auto &zoom : analysis.zooms) {
        writer.value<double>(zoom.from);
        writer.value<double>(zoom.to);
    }
    writer.number(analysis.signalCursor);
    writer.number(analysis.cursorFrequency);
    writer.value<uint16_t>(analysis.selectedHarmonic);
    writer.end();
}

std::string writeEditFields(const Edits &edits) {
    FieldWriter writer;
    if (edits.hasComment) {
        writer.begin(FIELD_ID_COMMENT);
        writer.text(edits.comment);
        writer.end();
    }
    if (edits.hasBookmarks) {
        writer.begin(FIELD_ID_BOOKMARKS_SIZE);
        writer.value<uint32_t>((uint32_t)edits.bookmarks.size());
        writer.end();
        for (const auto &bookmark : edits.bookmarks) {
            writer.begin(FIELD_ID_EDIT_BOOKMARK);
            writer.value<uint32_t>(bookmark.row);
            writer.text(bookmark.text);
            writer.end();
        }
    }
    writeColumns(writer, edits);
    writeAxes(writer, edits);
    if (edits.markers.isSet) {
        writeMarkers(writer, edits.markers);
    }
    if (edits.spectrum.isSet) {
        writeSpectrum(writer, edits.spectrum);
    }
    if (edits.analysis.isSet) {
        writeAnalysis(writer, edits.analysis);
    }
    const Edits::Drawer &drawer = edits.drawer;
    if (drawer.isSet) {
        writer.begin(FIELD_ID_VIEW_DRAWER);
        writer.value<uint8_t>((uint8_t)((drawer.isOpen ? 1 : 0) | (drawer.tab << 1) | (drawer.isAnalysisOpen ? 8 : 0) | (drawer.analysisTab << 4)));
        writer.end();
    }
    writer.fields += edits.otherFields;
    return writer.fields;
}

static void readAxis(FieldReader &reader, Edits &edits) {
    Edits::Axis axis;
    axis.unit = reader.value<uint8_t>();
    uint8_t flags = reader.value<uint8_t>();
    axis.mode = (AxisMode)(flags & 3);
    axis.includeZero = flags & 4;
    axis.isRight = flags & 8;
    axis.min = reader.number();
    axis.max = reader.number();
    if (flags & 16) {
        axis.enteredMin = reader.number();
        axis.enteredMax = reader.number();
        axis.hasEntered = axis.enteredMin < axis.enteredMax;
    }
    if (!(axis.min < axis.max)) {
        if (axis.mode == AXIS_MODE_FIXED) {
            return;
        }
        axis.min = 0;
        axis.max = 1;
    }
    edits.getAxis(axis.unit) = axis;
}

static void readMarkers(FieldReader &reader, Edits::Markers &markers) {
    uint8_t flags = reader.value<uint8_t>();
    markers.isSet = true;
    markers.isXShown = flags & 1;
    markers.isYShown = flags & 2;
    markers.column = reader.column();
    markers.x[0] = reader.number(flags & 4);
    markers.x[1] = reader.number(flags & 8);
    markers.y[0] = reader.number(flags & 16);
    markers.y[1] = reader.number(flags & 32);
    reader.choice(markers.selected, 5);
}

static void readSpectrum(FieldReader &reader, Edits::Spectrum &spectrum) {
    uint8_t flags = reader.value<uint8_t>();
    spectrum.isSet = true;
    spectrum.isShown = flags & 1;
    spectrum.isHarmonics = flags & 2;
    spectrum.isLinearScale = flags & 4;
    spectrum.isLinearAxis = flags & 8;
    spectrum.isHarmonicsRange = flags & 16;
    spectrum.iecSmoothing = flags & 32;
    spectrum.thdOfTotal = flags & 64;
    reader.choice(spectrum.window, Edits::NUM_WINDOWS);
    reader.choice(spectrum.method, Edits::NUM_METHODS);
    reader.choice(spectrum.iecValue, Edits::NUM_IEC_VALUES);
    reader.choice(spectrum.average, Edits::Spectrum::NUM_AVERAGES);
    reader.choice(spectrum.limitClass, Edits::Spectrum::NUM_LIMIT_CLASSES);
    spectrum.column = reader.column();
    spectrum.voltageColumn = reader.column();
    spectrum.harmonics = reader.value<uint16_t>();
    spectrum.height = reader.value<float>();
    spectrum.fundamental = orZero(reader.number());
    spectrum.power = orZero(reader.number());
    spectrum.powerFactor = orZero(reader.number());
}

static void readAnalysis(FieldReader &reader, Edits::Analysis &analysis) {
    uint8_t flags = reader.value<uint8_t>();
    analysis.isSet = true;
    analysis.from = reader.number(flags & 1);
    analysis.to = reader.number(flags & 1);
    for (int i = 0; i < Edits::Analysis::NUM_ZOOMS; i++) {
        Edits::Analysis::Zoom &zoom = analysis.zooms[i];
        zoom.from = reader.number();
        zoom.to = reader.number();
        zoom.isSet = (flags & (2 << i)) && zoom.from < zoom.to;
    }
    analysis.signalCursor = reader.number(flags & 16);
    analysis.cursorFrequency = reader.number(flags & 32);
    analysis.selectedHarmonic = reader.value<uint16_t>();
}

// False: the field is not known.
static bool readField(uint8_t id, FieldReader &reader, Edits &edits) {
    if (id == FIELD_ID_COMMENT) {
        edits.hasComment = true;
        edits.comment = reader.text();
        return true;
    }
    if (id == FIELD_ID_BOOKMARKS_SIZE) {
        edits.hasBookmarks = true;
        return true;
    }
    if (id == FIELD_ID_EDIT_BOOKMARK) {
        uint32_t row = reader.value<uint32_t>();
        edits.bookmarks.push_back({ row, reader.text() });
        return true;
    }

    if (id == FIELD_ID_Y_HIDDEN || id == FIELD_ID_Y_CUSTOM_COLOR || id == FIELD_ID_Y_MEASUREMENTS) {
        int index = reader.value<uint8_t>() - 1;
        if (index >= 0) {
            Edits::Column &column = edits.columns[index];
            if (id == FIELD_ID_Y_HIDDEN) {
                column.isHidden = reader.value<uint8_t>() != 0;
            } else if (id == FIELD_ID_Y_CUSTOM_COLOR) {
                column.color = reader.text();
            } else {
                column.hasMeasurements = true;
                column.measurements = reader.value<uint32_t>();
            }
        }
    } else if (id == FIELD_ID_VIEW_TRACES) {
        while (!reader.isAtEnd()) {
            int column = reader.column();
            if (column >= 0 && std::find(edits.traces.begin(), edits.traces.end(), column) == edits.traces.end()) {
                edits.traces.push_back(column);
            }
        }
    } else if (id == FIELD_ID_VIEW_X_SPAN) {
        edits.xSpan = std::max(orZero(reader.number()), 0.0);
    } else if (id == FIELD_ID_VIEW_X_END) {
        edits.xEnd = reader.number();
    } else if (id == FIELD_ID_VIEW_OPTIONS) {
        uint8_t flags = reader.value<uint8_t>();
        edits.options.isSet = true;
        edits.options.alignAxes = flags & 1;
        edits.options.showOptions = flags & 2;
        edits.options.channelColors = flags & 4;
        edits.options.lanes = flags & 8;
        edits.options.measureMarkers = flags & 16;
        edits.options.readoutSize = reader.value<uint8_t>();
    } else if (id == FIELD_ID_VIEW_Y_AXIS) {
        readAxis(reader, edits);
    } else if (id == FIELD_ID_MARKERS) {
        readMarkers(reader, edits.markers);
    } else if (id == FIELD_ID_SPECTRUM) {
        readSpectrum(reader, edits.spectrum);
    } else if (id == FIELD_ID_ANALYSIS) {
        readAnalysis(reader, edits.analysis);
    } else if (id == FIELD_ID_VIEW_DRAWER) {
        uint8_t flags = reader.value<uint8_t>();
        edits.drawer.isSet = true;
        edits.drawer.isOpen = flags & 1;
        edits.drawer.tab = (flags >> 1) & 3;
        edits.drawer.isAnalysisOpen = flags & 8;
        edits.drawer.analysisTab = (flags >> 4) & 1;
    } else {
        return false;
    }
    edits.hasView = true;
    return true;
}

void readEditFields(const std::string &fields, Edits &edits) {
    static const size_t FIELD_HEADER_SIZE = sizeof(uint16_t) + sizeof(uint8_t);
    edits = Edits();
    size_t offset = 0;
    while (offset + FIELD_HEADER_SIZE <= fields.size()) {
        uint16_t length;
        memcpy(&length, &fields[offset], sizeof(length));
        if (length < FIELD_HEADER_SIZE || offset + length > fields.size()) {
            break;
        }
        FieldReader reader(&fields[offset + FIELD_HEADER_SIZE], length - FIELD_HEADER_SIZE);
        if (!readField((uint8_t)fields[offset + sizeof(length)], reader, edits)) {
            edits.otherFields.append(fields, offset, length);
        }
        offset += length;
    }
    std::stable_sort(edits.bookmarks.begin(), edits.bookmarks.end(), [](const auto &a, const auto &b) { return a.row < b.row; });
}

////////////////////////////////////////////////////////////////////////////////
// The end of the file

// where the slots are and the one that counts
struct Slots {
    // 0: there are none
    uint32_t size = 0;
    uint64_t offset = 0;
    // -1: they are empty
    int current = -1;
    uint32_t number = 0;
    std::string fields;
};

static bool readSlot(storage::File &file, uint64_t offset, uint32_t slotSize, uint32_t &number, std::string &fields) {
    SlotHeader header;
    if (!file.seek((size_t)offset) || file.read(&header, sizeof(header)) != sizeof(header)) {
        return false;
    }
    if (header.number == 0 || header.length > slotSize - sizeof(header)) {
        return false;
    }
    // with the number and the length
    std::string data((const char *)&header.number, 2 * sizeof(uint32_t));
    data.resize(data.size() + header.length);
    if (file.read(&data[2 * sizeof(uint32_t)], header.length) != header.length ||
        crc32((const uint8_t *)data.data(), data.size()) != header.crc) {
        return false;
    }
    number = header.number;
    fields = data.substr(2 * sizeof(uint32_t));
    return true;
}

static bool readSlots(storage::File &file, Slots &slots) {
    uint64_t fileSize = file.size();
    Footer footer;
    if (fileSize < HEADER_SIZE + sizeof(footer)) {
        return true;
    }
    if (!file.seek((size_t)(fileSize - sizeof(footer))) || file.read(&footer, sizeof(footer)) != sizeof(footer)) {
        return false;
    }
    if (memcmp(footer.magic, FOOTER_MAGIC, sizeof(FOOTER_MAGIC)) != 0 || footer.slotSize < sizeof(SlotHeader) || footer.slotSize > MAX_SLOT_SIZE ||
        fileSize < HEADER_SIZE + sizeof(footer) + 2 * (uint64_t)footer.slotSize) {
        return true;
    }
    slots.size = footer.slotSize;
    slots.offset = fileSize - sizeof(footer) - 2 * (uint64_t)footer.slotSize;
    for (int i = 0; i < 2; i++) {
        uint32_t number;
        std::string fields;
        if (readSlot(file, slots.offset + (uint64_t)i * slots.size, slots.size, number, fields) && (slots.current == -1 || number > slots.number)) {
            slots.current = i;
            slots.number = number;
            slots.fields = fields;
        }
    }
    return true;
}

bool readEdits(storage::File &file, Edits &edits) {
    Slots slots;
    bool result = readSlots(file, slots);
    readEditFields(slots.fields, edits);
    return result;
}

static std::string makeSlot(uint32_t number, const std::string &fields, uint32_t slotSize) {
    SlotHeader header = { 0, number, (uint32_t)fields.size() };
    std::string slot((const char *)&header, sizeof(header));
    slot += fields;
    header.crc = crc32((const uint8_t *)&slot[sizeof(uint32_t)], slot.size() - sizeof(uint32_t));
    memcpy(&slot[0], &header.crc, sizeof(header.crc));
    slot.resize(slotSize, 0);
    return slot;
}

static bool writeAt(storage::File &file, uint64_t offset, const std::string &data) {
    return file.seek((size_t)offset) && file.write(data.data(), data.size()) == data.size() && file.sync();
}

bool writeEdits(storage::File &file, const Edits &edits) {
    std::string fields = writeEditFields(edits);
    if (fields.size() > MAX_SLOT_SIZE / 2) {
        return false;
    }
    Slots slots;
    if (!readSlots(file, slots)) {
        return false;
    }
    if (slots.size >= sizeof(SlotHeader) + fields.size()) {
        int other = slots.current == 0 ? 1 : 0;
        return writeAt(file, slots.offset + (uint64_t)other * slots.size, makeSlot(slots.number + 1, fields, slots.size));
    }

    uint32_t slotSize = std::max((uint32_t)((sizeof(SlotHeader) + fields.size()) * 3 / 2), MIN_SLOT_SIZE);
    slotSize = (slotSize + SLOT_SIZE_STEP - 1) / SLOT_SIZE_STEP * SLOT_SIZE_STEP;
    Footer footer = { slotSize, 0, {} };
    memcpy(footer.magic, FOOTER_MAGIC, sizeof(FOOTER_MAGIC));
    std::string data = makeSlot(slots.number + 1, fields, slotSize);
    data.resize(2 * (size_t)slotSize, 0);
    data.append((const char *)&footer, sizeof(footer));
    return writeAt(file, file.size(), data);
}

uint32_t getFileCrc(storage::File &file) {
    std::vector<uint8_t> header(HEADER_SIZE);
    if (!file.seek(0) || file.read(header.data(), HEADER_SIZE) != HEADER_SIZE) {
        return 0;
    }
    Reader headerReader(header.data());
    if (!headerReader.readHeader() || headerReader.getDataOffset() > MAX_DATA_OFFSET) {
        return 0;
    }
    header.resize(headerReader.getDataOffset());
    size_t size = header.size() - HEADER_SIZE;
    if (file.read(header.data() + HEADER_SIZE, size) != size) {
        return 0;
    }
    auto parameters = std::make_unique<Parameters>();
    Reader reader(header.data());
    // the number of the rows is written at the end
    if (!reader.readHeader() || !reader.readMetaFields(*parameters) || parameters->dataSize == 0) {
        return 0;
    }
    return crc32(header.data(), header.size());
}

UpdateResult updateEdits(const std::string &filePath, uint32_t fileCrc, const std::function<void(Edits &)> &change) {
    static std::mutex mutex;
    std::lock_guard<std::mutex> lock(mutex);

    std::filesystem::path realPath = storage::getRealPath(filePath.c_str());
    std::error_code timeError;
    auto modifiedTime = std::filesystem::last_write_time(realPath, timeError);

    storage::File file;
    if (!file.open(filePath.c_str(), storage::File::MODE_UPDATE)) {
        return std::filesystem::exists(realPath, timeError) ? UPDATE_ERROR : UPDATE_NO_FILE;
    }
    uint32_t crc = getFileCrc(file);
    if (crc == 0 || (fileCrc != 0 && crc != fileCrc)) {
        return UPDATE_NO_FILE;
    }
    Edits edits;
    if (!readEdits(file, edits)) {
        return UPDATE_ERROR;
    }
    std::string fields = writeEditFields(edits);
    change(edits);
    if (writeEditFields(edits) == fields) {
        return UPDATE_OK;
    }
    bool result = writeEdits(file, edits);
    result = file.close() && result;
    if (!timeError) {
        std::filesystem::last_write_time(realPath, modifiedTime, timeError);
    }
    return result ? UPDATE_OK : UPDATE_ERROR;
}

} // namespace dlog_file
} // namespace eez
