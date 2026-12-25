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

/* What the user changed after a DLOG file was made: how it is shown, the comment and the bookmarks. They
are at the end of the file, so the header, the rows and the bookmarks never change. EEZ Studio reads and
writes them too (packages/instrument/window/waveform/dlog-file.ts), a change here has to be made there.

After the last byte of the file:

    slot A    S bytes
    slot B    S bytes
    U32       S, the size of a slot
    U32       0
    8 bytes   "EEZ-EDIT"

A slot:

    U32   CRC-32 of the next 8 + L bytes
    U32   number, 0: the slot is empty
    U32   L, the length of the fields
    L     the fields, as the meta fields of the header (dlog_file.h)
    ...   0 up to the end of the slot

The slot with a right CRC and the higher number counts. A change is written into the other slot with the
next number, so there is always a whole one if the power fails. If the fields don't fit, two larger slots
and a new footer are added at the end of the file.

The IDs of the fields are in dlog_file.h (FIELD_ID_COMMENT, FIELD_ID_BOOKMARKS_SIZE and FIELD_ID_Y_HIDDEN ...),
their values are described here in the order they are written. A field that is not known is kept.

A position is a value on the horizontal axis of the file: the start of its range + the row * the step, on a
logarithmic axis the decimal logarithm of the value.

This is any thread. */

#include <math.h>
#include <stdint.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

#include <bb3/dlog/dlog_bookmarks.h>
#include <bb3/storage/file.h>

namespace eez {
namespace dlog_file {

enum Measurement {
    MEASUREMENT_MEAN,
    MEASUREMENT_RMS,
    MEASUREMENT_AC_RMS,
    MEASUREMENT_MAX,
    MEASUREMENT_MIN,
    MEASUREMENT_PEAK_TO_PEAK,
    MEASUREMENT_TOP,
    MEASUREMENT_BASE,
    MEASUREMENT_AMPLITUDE,
    MEASUREMENT_OVERSHOOT,
    MEASUREMENT_UNDERSHOOT,
    MEASUREMENT_FREQUENCY,
    MEASUREMENT_PERIOD,
    MEASUREMENT_RISE_TIME,
    MEASUREMENT_FALL_TIME,
    MEASUREMENT_POSITIVE_WIDTH,
    MEASUREMENT_NEGATIVE_WIDTH,
    MEASUREMENT_POSITIVE_DUTY,
    MEASUREMENT_NEGATIVE_DUTY,
    // the sum of the values * time, only if the horizontal axis is the time
    MEASUREMENT_INTEGRAL,
    NUM_MEASUREMENTS
};

enum AxisMode {
    // of the range of the columns
    AXIS_MODE_FULL,
    AXIS_MODE_AUTO,
    // automatic, but it only grows
    AXIS_MODE_GROW,
    AXIS_MODE_FIXED
};

struct Edits {
    // instead of the one in the header
    bool hasComment = false;
    std::string comment;

    // Instead of the ones after the rows, in the order of the rows. In the file: their number
    // (FIELD_ID_BOOKMARKS_SIZE, U32) and for each one U32 row and the text.
    bool hasBookmarks = false;
    std::vector<dlog_bookmarks::Bookmark> bookmarks;

    // One of the rest is there. Otherwise a program shows the file in its own way.
    bool hasView = false;

    struct Column {
        bool isHidden = false;
        // chosen by the user: "#RRGGBB", or one for each theme (FIELD_ID_Y_COLOR)
        std::string color;
        // U32, the bits are Measurement. Not there: what a program shows if nothing is chosen.
        bool hasMeasurements = false;
        uint32_t measurements = 0;

        bool operator==(const Column &other) const {
            return isHidden == other.isHidden && color == other.color && hasMeasurements == other.hasMeasurements &&
                   (!hasMeasurements || measurements == other.measurements);
        }
    };
    // by the index of the column, from 0 (in the file from 1)
    std::map<int, Column> columns;
    // The order they are drawn in (U16 for each column). The other ones come after them.
    std::vector<int> traces;

    // doubles: how much of the horizontal axis is shown and the position of its end, 0: all of it
    double xSpan = 0;
    double xEnd = NAN;

    // U8 flags, U8 readoutSize
    struct Options {
        bool isSet = false;
        bool alignAxes = false; // 1
        bool showOptions = false; // 2
        bool channelColors = false; // 4
        // a lane for each unit, otherwise all of them in one plot
        bool lanes = false; // 8
        // the measurements and the analysis are of the time between the X markers, otherwise of the
        // time shown
        bool measureMarkers = false; // 16
        uint8_t readoutSize = 15;
    };
    Options options;

    // The scale of a unit: U8 unit, U8 flags, double min, max [, enteredMin, enteredMax]
    static const int UNIT_BITS = 254;
    struct Axis {
        int unit = 0;
        AxisMode mode = AXIS_MODE_AUTO; // the bits 0 and 1
        bool includeZero = false; // 4
        bool isRight = false; // 8
        // of AXIS_MODE_FIXED
        double min = 0;
        double max = 1;
        // what was typed in
        bool hasEntered = false; // 16
        double enteredMin = 0;
        double enteredMax = 0;
    };
    std::vector<Axis> axes;
    const Axis *findAxis(int unit) const;
    // adds one if there is none
    Axis &getAxis(int unit);

    // U8 flags, U16 column, doubles x1, x2, y1, y2, U8 selected
    struct Markers {
        bool isSet = false;
        bool isXShown = false; // 1
        bool isYShown = false; // 2
        // of the Y markers, -1: the first one
        int column = -1;
        // positions, NAN: not set (the flags 4 and 8)
        double x[2] = { NAN, NAN };
        // values (16 and 32)
        double y[2] = { NAN, NAN };
        // 0: none, 1: X1, 2: X2, 3: Y1, 4: Y2
        uint8_t selected = 0;
    };
    Markers markers;

    enum Window { WINDOW_HANN, WINDOW_FLAT_TOP, WINDOW_BLACKMAN_HARRIS, WINDOW_RECTANGULAR, NUM_WINDOWS };
    enum Method { METHOD_FFT, METHOD_SYNCHRONOUS, METHOD_IEC, NUM_METHODS };
    enum IecValue { IEC_SUBGROUP, IEC_GROUP, IEC_HARMONIC, NUM_IEC_VALUES };
    // U8 flags, window, method, iecValue, average, limitClass, U16 column, voltageColumn, harmonics, float
    // height, doubles fundamental, power, powerFactor
    struct Spectrum {
        bool isSet = false;
        bool isShown = false; // 1
        bool isHarmonics = false; // 2, otherwise the spectrum
        bool isLinearScale = false; // 4
        bool isLinearAxis = false; // 8
        // up to the last harmonic, otherwise all of it
        bool isHarmonicsRange = false; // 16
        bool iecSmoothing = false; // 32
        bool thdOfTotal = false; // 64
        uint8_t window = WINDOW_BLACKMAN_HARRIS;
        uint8_t method = METHOD_SYNCHRONOUS;
        uint8_t iecValue = IEC_GROUP;
        // off, exponential of 4, 16, 64, linear of 4, 16, 64, peak hold
        static const int NUM_AVERAGES = 8;
        uint8_t average = 0;
        // none, A - D
        static const int NUM_LIMIT_CLASSES = 5;
        uint8_t limitClass = 0;
        // -1: the first one
        int column = -1;
        // of the power, -1: it is typed in
        int voltageColumn = -1;
        uint16_t harmonics = 40;
        float height = 0.45f;
        double fundamental = 0; // Hz, 0: automatic
        double power = 0; // W, 0: none
        double powerFactor = 0; // 0: none
    };
    Spectrum spectrum;

    // U8 flags, doubles from, to, from and to of the three zooms, signalCursor, cursorFrequency, U16 selectedHarmonic
    struct Analysis {
        bool isSet = false;
        // the time that was analysed (positions), NAN: none (the flag 1)
        double from = NAN;
        double to = NAN;
        // of the signal (seconds from the first sample), the spectrum (Hz or their decimal logarithms) and the
        // harmonics (their numbers)
        static const int NUM_ZOOMS = 3;
        struct Zoom {
            bool isSet = false; // 2, 4, 8
            double from = 0;
            double to = 0;
        };
        Zoom zooms[NUM_ZOOMS];
        double signalCursor = NAN; // 16, seconds from the first sample
        double cursorFrequency = NAN; // 32
        uint16_t selectedHarmonic = 0; // 0: none
    };
    Analysis analysis;

    // of BB3+, U8 flags
    struct Drawer {
        bool isSet = false;
        bool isOpen = false; // 1
        uint8_t tab = 0; // the bits 1 and 2
        bool isAnalysisOpen = false; // 8
        uint8_t analysisTab = 0; // 16
    };
    Drawer drawer;

    // the ones that are not known, as they are in the file
    std::string otherFields;
};

std::string writeEditFields(const Edits &edits);
// What is not valid is left out.
void readEditFields(const std::string &fields, Edits &edits);

// The edits of a DLOG file. No edits is not an error. False: it can't be read.
bool readEdits(storage::File &file, Edits &edits);
// The file is open for update. False on a write error.
bool writeEdits(storage::File &file, const Edits &edits);

// The CRC-32 of the header: another file in the place of this one has another one. 0: it is not a DLOG file
// that is finished, so it can't have edits.
uint32_t getFileCrc(storage::File &file);

enum UpdateResult {
    UPDATE_OK,
    // it is not there, not finished, or it is another one
    UPDATE_NO_FILE,
    UPDATE_ERROR
};
// Reads the edits, writes what the function changes. The time of the last change of the file stays, it is
// the time of the recording. fileCrc: the one of the file that is changed, 0: any that is finished.
UpdateResult updateEdits(const std::string &filePath, uint32_t fileCrc, const std::function<void(Edits &)> &change);

} // namespace dlog_file
} // namespace eez
