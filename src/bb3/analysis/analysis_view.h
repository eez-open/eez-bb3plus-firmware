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

/* What the page "analysis" shows: the samples of a trace of the history page between its
cursors, or of its field now (live), their measurements, the spectrum and the harmonics. The
recorded samples are read in the thread of their source, the live ones come from the stream of
the field (live_stream.h). They are analysed in the thread of analysis.h. The scene of the chart
is made in analysis_chart.cpp, the data and the actions of the page are in
analysis_view_gui.cpp. Everything here is for the GUI thread. */

#include <math.h>

#include <memory>
#include <string>

#include <eez/gui/gui.h>
#include <eez/gui/chart_scene.h>

#include <bb3/analysis/analysis_axes.h>
#include <bb3/analysis/envelope.h>
#include <bb3/analysis/measurements.h>
#include <bb3/analysis/spectrum.h>
#include <bb3/analysis/spectrum_average.h>
#include <bb3/analysis/spectrum_limits.h>
#include <bb3/dlog/dlog_file.h>
#include <bb3/history/history_view.h>
#include <bb3/persist_conf.h>

namespace eez {
namespace analysis_view {

enum View {
    VIEW_SIGNAL,
    VIEW_SPECTRUM,
    VIEW_HARMONICS,
    NUM_VIEWS
};

enum DrawerTab {
    DRAWER_TAB_VALUES,
    DRAWER_TAB_SETUP
};

// a trace of the history page
struct AnalysedTrace {
    std::string sourceKey;
    std::string fieldName;
    std::string name; // "DCP405+ #1 U"
    Unit unit = UNIT_NONE;
    // history_view::Trace::color, 0: the color with the text
    uint8_t color = 0;
    std::string colorText;
    // -1: it can't be live
    int slotIndex = -1;
    // of a file with its samples
    dlog_file::YAxis yAxis = {};
    // UTC of the time 0 of its samples: not 0 of a recording
    double startTime = 0;
};

// of the live analyses, one after another
struct Average {
    const char *name;
    bool isOn;
    analysis::AverageMode mode;
    int count;
};
static const int NUM_AVERAGES = 8;
const Average &getAverage(int index);

// the samples with what doesn't depend on the settings
struct Signal {
    history::Samples samples;
    // of the voltage at the same times, empty: there is no voltage
    std::vector<float> voltage;
    analysis::Envelope envelope;
    // of these samples
    analysis::Measurements measurements;

    double getLength() const {
        return (double)samples.values.size() * samples.period;
    }
};

struct Result {
    std::shared_ptr<const Signal> signal;
    // false: too few samples for it
    bool hasSpectrum = false;
    analysis::SpectrumResult spectrum;
    float noiseFloor = 0;
    // live: fewer samples than asked for, they are still coming
    bool isGrowing = false;
    // how many analyses are in the spectrum, 0: it is not an average
    int averageCount = 0;

    // up to the last one below half the sample rate
    int getNumHarmonics() const;
    // nullptr: it was not measured or is not there
    const analysis::Harmonic *getHarmonic(int number) const;
};

// A trace of bits, or with another horizontal axis than the time, has no spectrum.
bool canAnalyze(const history_view::Trace &trace);
// Reads the samples of the trace in the range of the history page (history_view::getRange).
void open(int traceIndex);
// Another trace, live if it was live and the trace can be.
void setTrace(int traceIndex);
const AnalysedTrace &getTrace();
// The trace of what the history page shows that was analysed the last time.
bool isLastTrace(int traceIndex);
uint16_t getTraceColor();

// The power and the limits of the harmonics (IEC 61000-3-2) are only of a current.
bool isCurrent();
// The voltage of the power, another trace of the history page: its name, empty: none.
const std::string &getVoltageName();
bool isVoltage(int traceIndex);
bool canBeVoltage(const history_view::Trace &trace);
// -1: none
void setVoltage(int traceIndex);
// Of the result with the class of the settings, nullptr: there is no class or no result.
const analysis::LimitCheck *getLimitCheck();
// of getValuesResult
const analysis::LimitCheck *getValuesLimitCheck();
// nullptr: it has no limit, or there is no check
const analysis::HarmonicLimit *getHarmonicLimit(const analysis::LimitCheck *check, int number);

// Live: the field is sampled now and analysed several times a second. Otherwise the samples are
// the recorded ones.
bool canBeLive();
bool isLive();
void setLive(bool isLive);
// The live samples stay as they are, the stream is stopped.
bool isHeld();
void setHeld(bool isHeld);
// The average of the live analyses starts again.
bool canRestartAverage();
void restartAverage();
// per second, the highest one of the field and the one asked for
float getMaxLiveSampleRate();
float getLiveSampleRate();

// In every frame while the page is shown.
void update();
// In every frame, also while the page is not shown: then its stream is stopped.
void tick();
// nullptr: getMessage is shown, or nothing yet
const Result *getResult();
// The one for the numbers: live it changes less often than getResult, so they can be read.
const Result *getValuesResult();
// Of all the samples in the range, the result can have only a part of them. Without values until they are measured.
const analysis::Measurements &getMeasurements();
// also of a view that can't show the result
const std::string &getMessage();
// With the message: there are no recorded samples, or too few, but it can be live.
bool isLiveOffered();
// The samples shown (of the signal) as a DLOG file with the time in its name. A message tells
// when it is saved.
bool canSave();
void save();
// The spectrum shown, with the frequency as the horizontal axis.
bool canSaveSpectrum();
void saveSpectrum();
// It is another one after every change of what is shown.
uint32_t getRevision();

// for the Chart widget
gui::chart::Source *getChartSource(const gui::WidgetCursor &widgetCursor);
// in pixels, as drawn the last time
int getChartWidth();

////////////////////////////////////////////////////////////////////////////////
// The view

// the ones of what the history page shows (history_view::getAnalysisSettings)
const persist_conf::AnalysisView &getSettings();
// Saves them and analyses again if the results depend on what is changed.
void setSettings(const persist_conf::AnalysisView &settings);

View getView();
void setView(View view);

// what the chart shows of the horizontal axis: seconds from the first sample, Hz or their
// decimal logarithms, the numbers of the harmonics
analysis::AxisRange &getAxisRange();
bool canZoomIn();
bool canZoomOut();
// around the cursor if it is shown
void zoom(double factor);
// The harmonics are in dB of the first one, else in % of it, or of their limits.
bool areHarmonicsInDecibels();
// after a change of getAxisRange
void onAxisRangeChanged();

// The cursor of the view on its axis, NAN: not set. In the spectrum it is on a bin or on a
// harmonic.
double getCursor();
// The position of a tap: a harmonic or the highest bin not farther than the distance.
void setCursor(double position, double distance);
void clearCursor();
// By so many steps, a step is a pixel, a bin or a harmonic.
void moveCursor(int steps);
// Hz, of the spectrum
double getCursorFrequency();
double getCursorRms(const Result &result);
// 0: none, the same one in the spectrum and in the harmonics
int getSelectedHarmonic();
void selectHarmonic(int number);

} // namespace analysis_view
} // namespace eez
