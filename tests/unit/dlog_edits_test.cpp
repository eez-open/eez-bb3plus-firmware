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

// The edits at the end of a DLOG file (src/bb3/dlog/dlog_edits.h).

#include <stdio.h>
#include <string.h>

#include <filesystem>
#include <string>

#include <bb3/dlog/dlog_edits.h>
#include <bb3/storage/storage.h>

#include "test.h"

using namespace eez;
using namespace eez::dlog_file;

static const char *const FILE_NAME = "dlog_edits_test.tmp";

// the header with the number of the rows, and the rows
static std::string makeRows(uint8_t numRows) {
    std::string header("EEZ-DLOG\x02\0\0\0\x20\0\0\0\x07\0\x05", 19);
    header.resize(32, 0);
    header[19] = (char)numRows;
    return header + std::string(968, 'r');
}
static const std::string ROWS = makeRows(100);

std::string eez::storage::getRealPath(const char *path) {
    return path;
}

static void makeFile(const std::string &contents) {
    FILE *file = fopen(FILE_NAME, "wb");
    fwrite(contents.data(), 1, contents.size(), file);
    fclose(file);
}

static std::string getContents() {
    std::string contents((size_t)std::filesystem::file_size(FILE_NAME), 0);
    FILE *file = fopen(FILE_NAME, "rb");
    CHECK(fread(&contents[0], 1, contents.size(), file) == contents.size());
    fclose(file);
    return contents;
}

static Edits getEdits() {
    storage::File file;
    Edits edits;
    CHECK(file.open(FILE_NAME) && readEdits(file, edits));
    return edits;
}

static Edits makeEdits() {
    Edits edits;
    edits.hasComment = true;
    edits.comment = "Motor start";
    edits.hasBookmarks = true;
    edits.bookmarks = { { 5, "a" }, { 100000, "" } };
    edits.hasView = true;
    edits.columns[0] = { true, "#102030", false, 0 };
    edits.columns[31] = { false, "Dark=#F8B440;Light=#A05C00", true, 1u << MEASUREMENT_INTEGRAL };
    edits.traces = { 31, 0, 2 };
    edits.xSpan = 0.25;
    edits.xEnd = -1.0 / 3;
    edits.options = { true, true, false, true, false, true, 19 };
    edits.getAxis(3).mode = AXIS_MODE_GROW;
    Edits::Axis &axis = edits.getAxis(Edits::UNIT_BITS);
    axis.mode = AXIS_MODE_FIXED;
    axis.includeZero = axis.isRight = axis.hasEntered = true;
    axis.min = -5;
    axis.max = 5;
    axis.enteredMin = -4.5;
    axis.enteredMax = 4.5;
    edits.markers.isSet = edits.markers.isXShown = true;
    edits.markers.column = 2;
    edits.markers.x[1] = -0.1;
    edits.markers.y[0] = 7;
    edits.markers.selected = 3;
    edits.spectrum.isSet = edits.spectrum.isShown = edits.spectrum.isLinearAxis = edits.spectrum.thdOfTotal = true;
    edits.spectrum.window = Edits::WINDOW_FLAT_TOP;
    edits.spectrum.limitClass = 4;
    edits.spectrum.voltageColumn = 1;
    edits.spectrum.height = 0.5f;
    edits.spectrum.power = 145.5;
    edits.analysis.isSet = true;
    edits.analysis.from = 0;
    edits.analysis.to = 1;
    edits.analysis.zooms[1] = { true, 10, 20 };
    edits.analysis.cursorFrequency = 50;
    edits.analysis.selectedHarmonic = 3;
    edits.drawer = { true, true, 2, false, 1 };
    // the length, the ID and the value of a field of a later version
    edits.otherFields = std::string("\x05\x00\xc8xy", 5);
    return edits;
}

static void check(const Edits &edits) {
    CHECK(edits.hasComment && edits.comment == "Motor start");
    CHECK(edits.hasBookmarks && edits.bookmarks.size() == 2 && edits.bookmarks[0].text == "a" && edits.bookmarks[1].row == 100000);
    CHECK(edits.hasView && edits.columns.size() == 2);
    CHECK(edits.columns.at(0).isHidden && edits.columns.at(0).color == "#102030" && !edits.columns.at(0).hasMeasurements);
    CHECK(edits.columns.at(31).color == "Dark=#F8B440;Light=#A05C00" && edits.columns.at(31).measurements == 1u << 19);
    CHECK(edits.traces == std::vector<int>({ 31, 0, 2 }) && edits.xSpan == 0.25 && edits.xEnd == -1.0 / 3);
    CHECK(edits.options.isSet && edits.options.alignAxes && !edits.options.showOptions && edits.options.channelColors);
    CHECK(!edits.options.lanes && edits.options.measureMarkers && edits.options.readoutSize == 19);
    CHECK(edits.axes.size() == 2 && edits.findAxis(3)->mode == AXIS_MODE_GROW && !edits.findAxis(3)->hasEntered);
    const Edits::Axis *axis = edits.findAxis(Edits::UNIT_BITS);
    CHECK(axis->mode == AXIS_MODE_FIXED && axis->includeZero && axis->isRight && axis->min == -5 && axis->max == 5);
    CHECK(axis->hasEntered && axis->enteredMin == -4.5 && axis->enteredMax == 4.5);
    const Edits::Markers &markers = edits.markers;
    CHECK(markers.isSet && markers.isXShown && !markers.isYShown && markers.column == 2 && markers.selected == 3);
    CHECK(isnan(markers.x[0]) && markers.x[1] == -0.1 && markers.y[0] == 7 && isnan(markers.y[1]));
    const Edits::Spectrum &spectrum = edits.spectrum;
    CHECK(spectrum.isShown && !spectrum.isHarmonics && spectrum.isLinearAxis && !spectrum.isLinearScale && spectrum.thdOfTotal);
    CHECK(spectrum.window == Edits::WINDOW_FLAT_TOP && spectrum.method == Edits::METHOD_SYNCHRONOUS && spectrum.limitClass == 4);
    CHECK(spectrum.column == -1 && spectrum.voltageColumn == 1 && spectrum.harmonics == 40 && spectrum.height == 0.5f);
    CHECK(spectrum.power == 145.5 && spectrum.powerFactor == 0);
    const Edits::Analysis &analysis = edits.analysis;
    CHECK(analysis.from == 0 && analysis.to == 1 && isnan(analysis.signalCursor));
    CHECK(!analysis.zooms[0].isSet && analysis.zooms[1].isSet && analysis.zooms[1].from == 10 && analysis.zooms[1].to == 20);
    CHECK(analysis.cursorFrequency == 50 && analysis.selectedHarmonic == 3);
    CHECK(edits.drawer.isOpen && edits.drawer.tab == 2 && !edits.drawer.isAnalysisOpen && edits.drawer.analysisTab == 1);
    CHECK(edits.otherFields.size() == 5);
}

TEST(dlog_edits_are_the_same_after_they_are_read) {
    std::string fields = writeEditFields(makeEdits());
    Edits edits;
    readEditFields(fields, edits);
    check(edits);
    CHECK(writeEditFields(edits) == fields);

    readEditFields("", edits);
    CHECK(!edits.hasView && !edits.hasComment && !edits.hasBookmarks && writeEditFields(edits).empty());
}

TEST(dlog_edits_with_a_wrong_field_have_the_rest) {
    std::string fields = writeEditFields(makeEdits());
    Edits edits;
    // cut, or with any other byte
    for (size_t i = 0; i < fields.size(); i++) {
        readEditFields(fields.substr(0, i), edits);
        std::string wrong = fields;
        wrong[i] = (char)~wrong[i];
        readEditFields(wrong, edits);
        writeEditFields(edits);
    }
    // a field without a value
    readEditFields(std::string("\x03\x00\x41\x03\x00\x3f\x03\x00\x2f", 9), edits);
    CHECK(edits.spectrum.isSet && edits.axes.size() == 1 && edits.columns.empty());
}

TEST(dlog_edits_are_after_the_rows) {
    makeFile(ROWS);
    CHECK(!getEdits().hasView && getContents() == ROWS);

    auto time = std::filesystem::last_write_time(FILE_NAME) - std::chrono::hours(100);
    std::filesystem::last_write_time(FILE_NAME, time);
    CHECK(updateEdits(FILE_NAME, 0, [](Edits &edits) { edits = makeEdits(); }) == UPDATE_OK);
    check(getEdits());
    std::string first = getContents();
    CHECK(first.size() == ROWS.size() + 2 * 4096 + 16 && first.compare(0, ROWS.size(), ROWS) == 0);
    CHECK(first.substr(first.size() - 8) == "EEZ-EDIT");
    CHECK(std::filesystem::last_write_time(FILE_NAME) == time);

    // nothing is changed
    CHECK(updateEdits(FILE_NAME, 0, [](Edits &) {}) == UPDATE_OK);
    CHECK(getContents() == first);

    // the other slot
    CHECK(updateEdits(FILE_NAME, 0, [](Edits &edits) { edits.comment = "Second"; }) == UPDATE_OK);
    std::string second = getContents();
    CHECK(second.size() == first.size() && second.compare(0, ROWS.size() + 4096, first, 0, ROWS.size() + 4096) == 0);
    CHECK(getEdits().comment == "Second" && getEdits().columns.size() == 2);

    // the first one again; when it is not written to the end the second one counts
    CHECK(updateEdits(FILE_NAME, 0, [](Edits &edits) { edits.comment = "Third"; }) == UPDATE_OK);
    CHECK(getEdits().comment == "Third");
    std::string third = getContents();
    CHECK(third.compare(ROWS.size() + 4096, 4096, second, ROWS.size() + 4096, 4096) == 0);
    third[ROWS.size() + 20]++;
    makeFile(third);
    CHECK(getEdits().comment == "Second");
    CHECK(updateEdits(FILE_NAME, 0, [](Edits &edits) { edits.comment = "Fourth"; }) == UPDATE_OK);
    CHECK(getEdits().comment == "Fourth");
    remove(FILE_NAME);
}

TEST(dlog_edits_are_only_of_the_same_finished_file) {
    auto change = [](Edits &edits) { edits = makeEdits(); };
    auto getCrc = [] {
        storage::File file;
        CHECK(file.open(FILE_NAME));
        return getFileCrc(file);
    };
    // the rows are still written
    makeFile(makeRows(0));
    CHECK(getCrc() == 0);
    CHECK(updateEdits(FILE_NAME, 0, change) == UPDATE_NO_FILE);
    CHECK(getContents() == makeRows(0));

    makeFile(ROWS);
    uint32_t crc = getCrc();
    CHECK(crc != 0);
    CHECK(updateEdits(FILE_NAME, crc, change) == UPDATE_OK);
    CHECK(getCrc() == crc);
    // another one with the same name
    makeFile(makeRows(101));
    CHECK(updateEdits(FILE_NAME, crc, change) == UPDATE_NO_FILE);
    CHECK(getContents() == makeRows(101));
    makeFile("something else");
    CHECK(getCrc() == 0);
    CHECK(updateEdits(FILE_NAME, 0, change) == UPDATE_NO_FILE);
    remove(FILE_NAME);
}

TEST(dlog_edits_that_are_longer_have_new_slots) {
    makeFile(ROWS);
    CHECK(updateEdits(FILE_NAME, 0, [](Edits &edits) { edits = makeEdits(); }) == UPDATE_OK);
    size_t size = getContents().size();
    CHECK(updateEdits(FILE_NAME, 0, [](Edits &edits) {
        for (uint32_t i = 0; i < 1000; i++) {
            edits.bookmarks.push_back({ 200000 + i, "Bookmark " + std::to_string(i) });
        }
    }) == UPDATE_OK);
    Edits edits = getEdits();
    CHECK(edits.bookmarks.size() == 1002 && edits.bookmarks[1001].text == "Bookmark 999" && edits.comment == "Motor start");
    size_t longer = getContents().size();
    CHECK(longer > size + 2 * 16000);
    // they stay
    CHECK(updateEdits(FILE_NAME, 0, [](Edits &edits) { edits.bookmarks.clear(); }) == UPDATE_OK);
    CHECK(getContents().size() == longer && getEdits().hasBookmarks && getEdits().bookmarks.empty());

    CHECK(updateEdits("not here", 0, [](Edits &) {}) == UPDATE_NO_FILE);
    remove(FILE_NAME);
}
