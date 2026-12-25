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

// The view of the history page from the edits of a DLOG file and back (src/bb3/history/dlog_view.h).

#include <string.h>

#include <string>

#include <bb3/analysis/spectrum.h>
#include <bb3/history/dlog_view.h>

#include "test.h"

using namespace eez;
using namespace eez::history_view;
using eez::dlog_file::Edits;

static const uint32_t MEAN = 1u << dlog_file::MEASUREMENT_MEAN;

static std::string getPaletteColor(int color) {
    return "Dark=#00000" + std::to_string(color % 10) + ";Light=#10000" + std::to_string(color % 10);
}

// U, I, a bit, U
static dlog_file::Parameters &getParameters() {
    static dlog_file::Parameters parameters;
    parameters.numYAxes = 4;
    parameters.xAxis.unit = UNIT_SECOND;
    Unit units[] = { UNIT_VOLT, UNIT_AMPER, UNIT_NONE, UNIT_VOLT };
    for (int i = 0; i < 4; i++) {
        parameters.yAxes[i].unit = units[i];
        parameters.yAxes[i].dataType = i == 2 ? dlog_file::DATA_TYPE_BIT : dlog_file::DATA_TYPE_FLOAT;
    }
    return parameters;
}

static SavedView makeView() {
    SavedView view;
    view.position = SavedView::POSITION_FIXED;
    view.span = 2.5;
    view.start = 10;
    view.cursors[0] = 10.5;
    view.cursors[1] = 11.25;
    view.valueCursors[1] = 3.25;
    view.valueCursorField = "3";
    view.activeCursor = 3;
    view.numColumns = 4;
    view.traces = { { "", "3", 0, "#A0B0C0", MEAN }, { "", "1", 4 }, { "", "2" } };
    view.hiddenTraces = { { "", "0", 0, "", SavedView::NO_MEASUREMENTS } };
    view.scales = { { UNIT_VOLT, dlog_file::AXIS_MODE_FIXED, false, -0.1f, 3.3f }, { UNIT_AMPER, dlog_file::AXIS_MODE_GROW, false, 0, 1 } };
    view.channelColors = true;
    view.isOverlay = true;
    view.isDrawerOpen = true;
    view.drawerTab = 1;
    view.analysis.view = 2;
    view.analysis.window = analysis::WINDOW_FLAT_TOP;
    view.analysis.harmonicsMethod = analysis::HARMONICS_IEC;
    view.analysis.iecValue = analysis::IEC_SUBGROUP;
    view.analysis.harmonics = 50;
    view.analysis.fundamental = 49.95f;
    view.analysis.limitClass = 3;
    view.analysis.powerFactor = 0.9f;
    strcpy(view.analysis.voltageField, "0");
    view.zoom.fieldName = "1";
    view.zoom.from = 10.5;
    view.zoom.to = 11.25;
    view.zoom.axes[2] = { true, 0, 10 };
    view.zoom.selectedHarmonic = 3;
    return view;
}

TEST(dlog_view_is_the_same_after_it_is_read) {
    SavedView view = makeView();
    Edits written;
    writeDlogView(view, getParameters(), getFileColumns(4), getPaletteColor, written);
    Edits edits;
    dlog_file::readEditFields(dlog_file::writeEditFields(written), edits);
    SavedView read;
    // what is only of the live analysis is not in the file
    read.analysis = view.analysis;
    CHECK(readDlogView(edits, getParameters(), getPaletteColor, read));
    // the one without a choice is there too
    CHECK_EQ(read.scales.size(), 2);
    CHECK(writeSavedView(read) == writeSavedView(view));

    // only what is changed is written
    std::string fields = dlog_file::writeEditFields(edits);
    writeDlogView(read, getParameters(), getFileColumns(4), getPaletteColor, edits);
    CHECK(dlog_file::writeEditFields(edits) == fields);
}

TEST(dlog_view_of_a_file_without_changes) {
    Edits edits;
    SavedView view = makeView();
    CHECK(!readDlogView(edits, getParameters(), getPaletteColor, view));
    CHECK(view.traces.size() == 3);
    // only a comment
    edits.hasComment = true;
    CHECK(!readDlogView(edits, getParameters(), getPaletteColor, view));
}

TEST(dlog_view_of_studio) {
    Edits edits;
    edits.hasView = true;
    edits.xSpan = 0.5;
    edits.columns[1] = { false, getPaletteColor(7), true, 0 };
    edits.columns[3] = { true, "#123456" };
    // a column the file doesn't have
    edits.traces = { 2, 9, 1 };
    edits.getAxis(UNIT_VOLT).mode = dlog_file::AXIS_MODE_FULL;
    edits.getAxis(UNIT_VOLT).isRight = true;
    edits.markers.isSet = true;
    edits.markers.isYShown = true;
    edits.markers.y[0] = 1;
    edits.markers.x[0] = 0.25;
    edits.spectrum.isSet = true;
    edits.spectrum.height = 0.6f;
    edits.spectrum.fundamental = 1.0 / 3;
    edits.spectrum.voltageColumn = 0;
    edits.options.readoutSize = 40;
    edits.options.isSet = true;

    SavedView view;
    CHECK(readDlogView(edits, getParameters(), getPaletteColor, view));
    // the newest part
    CHECK(view.position == SavedView::POSITION_FIXED && view.span == 0.5 && view.start > 1e9);
    CHECK_EQ(view.traces.size(), 3);
    CHECK(view.traces[0].fieldName == "2" && view.traces[1].fieldName == "1" && view.traces[2].fieldName == "0");
    CHECK(view.traces[1].color == 7 && view.traces[1].customColor.empty() && view.traces[1].measurements == SavedView::NO_MEASUREMENTS);
    CHECK(view.hiddenTraces.size() == 1 && view.hiddenTraces[0].customColor == "#123456");
    // the marker is not shown, the first trace of values has the other ones
    CHECK(isnan(view.cursors[0]) && view.valueCursors[0] == 1 && view.valueCursorField == "1");
    CHECK(view.isOverlay && view.isShownMeasured && view.analysis.view == 0 && !strcmp(view.analysis.voltageField, "0"));

    // what BB3+ doesn't have stays
    view.isOverlay = false;
    writeDlogView(view, getParameters(), getFileColumns(4), getPaletteColor, edits);
    CHECK(edits.options.lanes && edits.options.readoutSize == 40);
    CHECK(edits.getAxis(UNIT_VOLT).isRight && edits.getAxis(UNIT_VOLT).mode == dlog_file::AXIS_MODE_FULL);
    CHECK(edits.markers.x[0] == 0.25 && !edits.markers.isXShown && edits.markers.isYShown);
    CHECK(edits.spectrum.height == 0.6f && edits.spectrum.fundamental == 1.0 / 3 && edits.spectrum.voltageColumn == 0);
    CHECK(edits.columns[1].hasMeasurements && edits.columns[1].measurements == 0 && edits.columns[1].color == getPaletteColor(7));
    CHECK((edits.traces == std::vector<int>{ 2, 1, 0, 9 }));
}

TEST(dlog_view_keeps_the_time_and_the_order_of_studio) {
    Edits edits;
    edits.hasView = true;
    edits.xSpan = 1.0 / 3;
    edits.xEnd = 2.0 / 3;
    // the hidden one is between the other ones
    edits.traces = { 2, 3, 1, 0 };
    edits.columns[3].isHidden = true;
    SavedView view;
    CHECK(readDlogView(edits, getParameters(), getPaletteColor, view));
    writeDlogView(view, getParameters(), getFileColumns(4), getPaletteColor, edits);
    CHECK(edits.xSpan == 1.0 / 3 && edits.xEnd == 2.0 / 3);
    CHECK((edits.traces == std::vector<int>{ 2, 3, 1, 0 }));

    // changed by the user
    view.start += 0.01;
    std::swap(view.traces[0], view.traces[1]);
    writeDlogView(view, getParameters(), getFileColumns(4), getPaletteColor, edits);
    CHECK(fabs(edits.xEnd - 2.0 / 3 - 0.01) < 1e-5);
    CHECK((edits.traces == std::vector<int>{ 1, 2, 0, 3 }));
}

TEST(dlog_view_writes_the_usual_measurements_while_they_are_shown) {
    SavedView view;
    view.numColumns = 4;
    view.traces = { { "", "0" }, { "", "1" }, { "", "2" } };
    view.isDrawerOpen = true;
    view.drawerTab = 2;
    Edits edits;
    writeDlogView(view, getParameters(), getFileColumns(4), getPaletteColor, edits);
    CHECK(edits.columns[0].measurements == getDefaultMeasurements(UNIT_VOLT) && edits.columns[0].hasMeasurements);
    CHECK(edits.columns[1].measurements == getDefaultMeasurements(UNIT_AMPER));
    CHECK(edits.columns[1].measurements & 1u << dlog_file::MEASUREMENT_INTEGRAL);
    CHECK(!edits.columns[2].hasMeasurements);
    view.isDrawerOpen = false;
    writeDlogView(view, getParameters(), getFileColumns(4), getPaletteColor, edits);
    CHECK(!edits.columns[0].hasMeasurements && !edits.columns[1].hasMeasurements);
}

TEST(dlog_view_of_a_bit_field_is_of_all_of_its_columns) {
    // the bits 1 and 2 are one trace, as in a recording of the history
    SavedView view;
    view.numColumns = 2;
    view.traces = { { "", "1", 3 }, { "", "0" } };
    dlog_file::Parameters &parameters = getParameters();
    std::vector<FileColumns> columns = { { 0, 1 }, { 1, 3 } };
    Edits edits;
    writeDlogView(view, parameters, columns, getPaletteColor, edits);
    CHECK((edits.traces == std::vector<int>{ 1, 2, 3, 0 }));
    CHECK(edits.columns[3].color == getPaletteColor(3) && edits.columns[0].color.empty());
}
