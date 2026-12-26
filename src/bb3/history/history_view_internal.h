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

// Shared by history_view.cpp (what is shown and read) and history_chart.cpp (the scene of the
// chart and its touch).

#include <map>

#include <bb3/history/data_source.h>
#include <bb3/history/followed_end.h>
#include <bb3/history/history_view.h>

namespace eez {
namespace history_view {

// what is read of the events
struct Events {
    double from = 0;
    double to = 0;
    std::vector<history::Event> events; // the newest first
    std::vector<history::TimeRange> detail;
};

// What the page shows of a source, it stays while another one is shown.
struct View {
    uint32_t id = 0;
    DataSource *source = nullptr;
    history::HorizontalAxis axis;

    double start = 0;
    int timeStep = 0;
    // The time shown is as long as it was in the file, whatever the width of the chart. The time step is then
    // the distance of the grid lines. 0: the time step sets how long it is.
    double fixedSpan = 0;
    bool isFollowing = false;
    FollowedEnd followedEnd;
    // All of a recording is shown, over the whole width of the chart. The time step is then the
    // distance of the grid lines.
    bool isWhole = false;
    double cursors[NUM_CURSORS] = { NAN, NAN };
    int activeCursor = 0;
    // of a trace, as in SavedView
    double valueCursors[NUM_CURSORS] = { NAN, NAN };
    std::string valueCursorSource;
    std::string valueCursorField;
    // -1: the active cursor is the selected one
    int selectedValueCursor = -1;
    // the values are measured in the time shown, also with both cursors
    bool isShownMeasured = false;

    std::vector<Trace> traces;
    // of a recording: the ones the user removed
    std::vector<SavedView::Trace> hiddenTraces;
    std::map<Unit, SavedView::Scale> scales; // set by the user
    std::map<Unit, LaneScale> laneScales;
    // of AXIS_MODE_GROW
    struct ShownRange {
        float min;
        float max;
    };
    std::map<Unit, ShownRange> grownRanges;
    bool isOverlay = false;
    bool isDrawerOpen = false;
    DrawerTab drawerTab = DRAWER_TAB_TRACES;

    // of the analysis page
    persist_conf::AnalysisView analysis = {};
    AnalysisZoom zoom;

    bool hasCatalog = false;
    std::vector<CatalogField> catalog;
    uint32_t catalogRevision = 0;

    Events events;
    bool areEventsRequested = false;
    bool reloadEvents = false;
    double eventsTime = 0;
    double eventsFrom = 0; // of the last request
    double eventsTo = 0;

    // what the statistics are of
    double statisticsFrom = NAN;
    double statisticsTo = NAN;
    // how far it was recorded then
    double statisticsEnd = NAN;
    // of the last request
    double statisticsTime = 0;
    bool areStatisticsRequested = false;
    // The ones that are only of samples take some time, the other ones are already here.
    bool areSamplesMeasured = false;
    // see updateCursorSamples
    bool areCursorsRequested = false;
};
extern View *g_view;

extern std::string g_message;
// something of the scene is changed
extern bool g_isSceneChanged;
extern int g_chartWidth;
extern int g_numDivisions;

static const double PIXELS_PER_DIVISION = 80;

double getSpan();
// from a grid line to the next one, PIXELS_PER_DIVISION or more
inline double getTimePerDivision() {
    return history::getAxisSteps(g_view->axis.type)[g_view->timeStep];
}
// the pixels from the left edge of the chart
inline float getX(double time) {
    return (float)((time - g_view->start) / getSecondsPerPixel());
}

// The point before the time, or the first one if there is none.
std::vector<history::DataPoint>::const_iterator findFirstPoint(const Trace &trace, double time);
// The point at the time, or the sample nearest to it. nullptr if there is none.
const history::DataPoint *getPointAt(const Trace &trace, double time);
// What the cursor shows, false: nothing. If it is already read it is one sample (or a second of the summary), also
// where a point is longer: as in EEZ Studio.
bool getCursorRecord(const Trace &trace, int cursor, history::Record &record);
// of the values of the unit in the time shown, false if there are none
bool getShownRange(Unit unit, float &min, float &max);
// The same for a logarithmic lane, the decimal logarithms.
bool getShownLogarithmicRange(Unit unit, float &min, float &max);
void updateLaneScale(Unit unit);
// The width of the chart is known: a fixed span that is the one of a time step is shown with it.
void checkFixedSpan();
// the position in its lane, the decimal logarithm in a logarithmic one, and back
float toLaneValue(const Trace &trace, double value);
double fromLaneValue(const Trace &trace, float value);

struct ShownEventType {
    const char *type;
    const char *title;
    uint16_t color;
};
// nullptr: it is not shown
const ShownEventType *findEventType(const history::Event &event);
void makeEventItems();

} // namespace history_view
} // namespace eez
