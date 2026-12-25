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

// How a recording, a DLOG file or the history of a module is shown on the history page and on the
// analysis page. It is kept as a text (getRecordingView and getSourceView of history.h), so it is
// shown the same way the next time.

#include <math.h>
#include <stdint.h>

#include <string>
#include <vector>

#include <bb3/persist_conf.h>

namespace eez {
namespace history_view {

// What the analysis page shows of the trace that was analysed last.
struct AnalysisZoom {
    static const int NUM_AXES = 3; // analysis_view::View

    // As in SavedView::Trace, without a name: none.
    std::string sourceKey;
    std::string fieldName;
    // the recorded samples that were analysed, NAN: they were live
    double from = NAN;
    double to = NAN;
    // the part of a horizontal axis that is shown
    struct Axis {
        // by the user, otherwise it is made for the result
        bool isSet = false;
        double from = 0;
        double to = 0;
    };
    Axis axes[NUM_AXES];
    // NAN: not set
    double signalCursor = NAN;
    double cursorFrequency = NAN;
    int selectedHarmonic = 0;

    // The same time is analysed again.
    bool isOf(double from, double to) const;
};

struct SavedView {
    // of a DLOG file: another recording can have the same path later
    uint32_t startTime = 0;

    enum Position {
        // of a recording
        POSITION_ALL,
        // of a recording in progress and of the history
        POSITION_NEWEST,
        POSITION_FIXED
    };
    int position = POSITION_ALL;
    double start = 0; // only of POSITION_FIXED
    double perDivision = 0; // not of POSITION_ALL
    double cursors[2] = { NAN, NAN };
    int activeCursor = 0;

    // The traces are only for a recording with so many columns.
    int numColumns = 0;
    struct Trace {
        // Of a recording only the name, it is the number of the column.
        std::string sourceKey;
        std::string fieldName;
        int color = 0; // as in persist_conf::HistoryTrace
    };
    std::vector<Trace> traces;
    // set by the user
    struct Scale {
        int unit = 0;
        float div = 0;
        float offset = 0;
    };
    std::vector<Scale> scales;
    bool channelColors = false;
    bool isOverlay = false;
    bool isDrawerOpen = false;
    int drawerTab = 0;

    // The voltage is as in Trace.
    persist_conf::AnalysisView analysis = {};
    AnalysisZoom zoom;
};

// a line "name=value" for everything
std::string writeSavedView(const SavedView &view);
// What is missing or not valid stays as it is in the view. False: there is nothing in the text.
bool readSavedView(const std::string &text, SavedView &view);

} // namespace history_view
} // namespace eez
