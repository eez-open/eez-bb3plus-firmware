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

// How a recording or the history of a module is shown, as the text that is kept with it (src/bb3/history/saved_view.h).

#include <string.h>

#include <string>

#include <bb3/history/saved_view.h>

#include "test.h"

using namespace eez::history_view;

static SavedView makeView() {
    SavedView view;
    view.position = SavedView::POSITION_FIXED;
    view.start = -0.1;
    view.span = 0.5;
    view.cursors[1] = 1.0 / 3;
    view.valueCursors[0] = -0.1;
    view.valueCursorField = "2";
    view.activeCursor = 2;
    view.isShownMeasured = true;
    view.numColumns = 3;
    view.traces = { { "", "2", 5 }, { "DCP405+-1", "u.mon", 0, "#102030", SavedView::NO_MEASUREMENTS } };
    view.hiddenTraces = { { "", "0", 1, "", 7 } };
    view.scales = { { 1, eez::dlog_file::AXIS_MODE_FIXED, false, -3e-5f, 0.1f }, { 7, eez::dlog_file::AXIS_MODE_GROW, true } };
    view.channelColors = true;
    view.isOverlay = true;
    view.isDrawerOpen = true;
    view.drawerTab = 2;
    view.analysis.view = 1;
    view.analysis.window = 3;
    view.analysis.harmonics = 50;
    view.analysis.fundamental = 49.95f;
    view.analysis.logarithmicAxis = true;
    view.analysis.limitClass = 4;
    view.analysis.powerFactor = 0.95f;
    view.analysis.liveSampleRate = 2000;
    view.analysis.liveTime = 0.5f;
    view.analysis.liveAverage = 3;
    strcpy(view.analysis.voltageSource, "DCP405+-1");
    strcpy(view.analysis.voltageField, "u.mon");
    view.zoom.sourceKey = "DCP405+-1";
    view.zoom.fieldName = "i.mon";
    view.zoom.from = -0.1;
    view.zoom.to = 0.9;
    view.zoom.axes[1] = { true, 1.5, 3.25 };
    view.zoom.cursorFrequency = 150.1;
    view.zoom.selectedHarmonic = 3;
    return view;
}

TEST(saved_view_is_the_same_after_it_is_read) {
    std::string text = writeSavedView(makeView());
    SavedView view;
    CHECK(readSavedView(text, view));
    CHECK(writeSavedView(view) == text);
    CHECK(view.position == SavedView::POSITION_FIXED && view.start == -0.1 && view.span == 0.5);
    CHECK(isnan(view.cursors[0]) && view.cursors[1] == 1.0 / 3 && view.activeCursor == 2);
    CHECK(view.valueCursors[0] == -0.1 && isnan(view.valueCursors[1]) && view.valueCursorField == "2" && view.isShownMeasured);
    CHECK(view.numColumns == 3 && view.traces.size() == 2);
    CHECK(view.traces[0].sourceKey.empty() && view.traces[0].fieldName == "2" && view.traces[0].color == 5);
    CHECK(view.traces[1].sourceKey == "DCP405+-1" && view.traces[1].fieldName == "u.mon" && view.traces[1].color == 0);
    CHECK(view.traces[1].customColor == "#102030" && view.traces[1].measurements == SavedView::NO_MEASUREMENTS);
    CHECK(view.hiddenTraces.size() == 1 && view.hiddenTraces[0].fieldName == "0" && view.hiddenTraces[0].measurements == 7);
    CHECK(view.scales.size() == 2 && view.scales[0].unit == 1 && view.scales[0].min == -3e-5f && view.scales[0].max == 0.1f);
    CHECK(!view.scales[0].includeZero && view.scales[1].mode == eez::dlog_file::AXIS_MODE_GROW && view.scales[1].includeZero);
    CHECK(view.channelColors && view.isOverlay && view.isDrawerOpen && view.drawerTab == 2);
    CHECK(view.analysis.window == 3 && view.analysis.fundamental == 49.95f && !view.analysis.linearScale);
    CHECK(view.analysis.powerFactor == 0.95f && view.analysis.power == 0);
    CHECK(view.analysis.liveSampleRate == 2000 && view.analysis.liveTime == 0.5f && view.analysis.liveAverage == 3);
    CHECK(!strcmp(view.analysis.voltageSource, "DCP405+-1") && !strcmp(view.analysis.voltageField, "u.mon"));
    CHECK(view.zoom.sourceKey == "DCP405+-1" && view.zoom.fieldName == "i.mon" && view.zoom.from == -0.1 && view.zoom.to == 0.9);
    CHECK(view.zoom.axes[1].isSet && view.zoom.axes[1].to == 3.25 && !view.zoom.axes[0].isSet);
    CHECK(isnan(view.zoom.signalCursor) && view.zoom.cursorFrequency == 150.1 && view.zoom.selectedHarmonic == 3);
}

TEST(saved_view_ignores_what_is_not_valid) {
    SavedView view = makeView();
    CHECK(!readSavedView("", view));
    CHECK(view.traces.size() == 2);

    CHECK(readSavedView("drawerTab=3\nactiveCursor=x\ncursorB=nan\nstart=\nposition=0\nnew=1\nno value\n"
                            "analysis.harmonics=1000\nanalysis.window=1\nscale1.unit=1\nscale1.mode=3\nscale1.min=1\nscale1.max=1\ntrace1=1\ntrace3=2\n"
                            "analysis.voltage=" + std::string(100, 'x'), view));
    // it stays as it was
    CHECK(view.drawerTab == 2 && view.activeCursor == 2 && view.cursors[1] == 1.0 / 3 && view.start == -0.1);
    CHECK(view.analysis.harmonics == 50);
    CHECK(view.position == SavedView::POSITION_ALL && view.analysis.window == 1);
    CHECK(view.scales.empty() && view.traces.size() == 1 && view.traces[0].fieldName == "1" && view.traces[0].color == 0);
    // it is too long
    CHECK(view.analysis.voltageField[0] == 0);
}

TEST(saved_view_span_is_the_same_after_it_is_rounded) {
    // 0.2 s per division on a chart of 1187 pixels
    double span = 0.2 * 1187 / 80;
    double rounded = roundSpan(span);
    CHECK(fabs(rounded / span - 1) < 1e-8 && roundSpan(rounded) == rounded);
}

TEST(saved_view_zoom_is_of_a_time) {
    AnalysisZoom zoom;
    CHECK(!zoom.isOf(0, 0));
    zoom.from = 10;
    zoom.to = 20;
    CHECK(zoom.isOf(10, 20) && zoom.isOf(10 + 1e-7, 20 - 1e-7));
    CHECK(!zoom.isOf(10.1, 20) && !zoom.isOf(10, 21));
}
