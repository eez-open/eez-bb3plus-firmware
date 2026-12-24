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

/* IEC 61000-3-2: the limits of the harmonic currents of equipment up to 16 A per phase, and
the check of the harmonics of a spectrum against them:

    - each harmonic from H2 to H40 with a limit: the mean of its smoothed values at most the
      limit and its highest smoothed value at most 150 % of it (as the standard measures: the
      groups of IEC 61000-4-7 with the 1.5 s smoothing; without the smoothing only its value
      against the limit)
    - the odd harmonics from H21 to H39 may be up to 150 % of their limits when their partial
      odd harmonic current (POHC: the RMS of them) is at most the POHC of their limits
    - a harmonic below 0.6 % of the input current or below 5 mA, whichever is greater, is
      disregarded

The same as in the Scope of EEZ Studio,
packages/instrument/window/waveform/ui/spectrum-limits.ts. A change here has to be made there
too; tests/unit/analysis_vectors.h has the results of Studio. */

#include <bb3/analysis/spectrum.h>

namespace eez {
namespace analysis {

enum LimitClass {
    LIMIT_CLASS_NONE,
    // fixed limits in A: balanced three-phase equipment, household appliances, tools that are
    // not portable, audio equipment and all equipment not in another class
    LIMIT_CLASS_A,
    // 1.5 x class A: portable tools, arc welding equipment that is not professional
    LIMIT_CLASS_B,
    // Lighting equipment: above 25 W in % of the fundamental current (H3: 30 x the power
    // factor), up to 25 W the limits per watt of class D. The other ways the standard allows
    // are not checked.
    LIMIT_CLASS_C,
    // Computers, monitors, television receivers, refrigerators with variable-speed drives:
    // above 75 W up to 600 W per watt, at most the limits of class A; above 600 W the limits
    // of class A; none up to 75 W
    LIMIT_CLASS_D
};

// of the limit, the most the highest smoothed value can have
static const double MAX_LIMIT_PERCENT = 150;

// the limits are of the harmonics up to this one
static const int LAST_LIMIT_HARMONIC = 40;

struct ClassLimits {
    // of each harmonic by its number (A), NAN: none
    double limits[LAST_LIMIT_HARMONIC + 1];
    // how they are made
    std::string basis;
    // without limits: why
    std::string reason;
};
// The power (W) and the power factor are for the classes C and D, NAN if not known, the
// current of the fundamental (A) for class C above 25 W.
ClassLimits getClassLimits(LimitClass limitClass, double power, double powerFactor, double fundamental);

enum LimitStatus {
    // no limit
    LIMIT_STATUS_NONE,
    LIMIT_STATUS_PASS,
    // H21 to H39 above the limit, allowed by the POHC
    LIMIT_STATUS_ALLOWED,
    LIMIT_STATUS_FAIL,
    // below the threshold
    LIMIT_STATUS_DISREGARDED,
    // above half the sample rate, or fewer harmonics are measured
    LIMIT_STATUS_NOT_MEASURED
};

struct HarmonicLimit {
    int number = 0;
    // A, NAN: none
    double limit = NAN;
    // the mean of the smoothed values (or the value) and the highest one (NAN without the
    // smoothing), A
    double mean = NAN;
    double max = NAN;
    // of the limit
    double percent = NAN;
    double maxPercent = NAN;
    LimitStatus status = LIMIT_STATUS_NONE;
};

enum LimitVerdict {
    // not checked, see LimitCheck::reason
    LIMIT_VERDICT_NONE,
    LIMIT_VERDICT_PASS,
    LIMIT_VERDICT_FAIL,
    // a harmonic with a limit is not measured
    LIMIT_VERDICT_INCOMPLETE
};

struct LimitCheck {
    LimitVerdict verdict = LIMIT_VERDICT_NONE;
    std::string basis;
    std::string reason;
    // H2 to H40
    std::vector<HarmonicLimit> harmonics;
    // the one nearest to its limit (percent, or maxPercent / 1.5), an index in harmonics; -1:
    // none
    int worst = -1;
    // H21 to H39 (A), NAN without a limit
    double pohc = NAN;
    double pohcLimit = NAN;
    // A
    double threshold = NAN;
    std::vector<std::string> notes;
};

struct LimitOptions {
    LimitClass limitClass = LIMIT_CLASS_A;
    // A per unit of the values of the result
    double currentScale = 1;
    // NAN if not known
    double power = NAN;
    double powerFactor = NAN;
};

LimitCheck checkLimits(const SpectrumResult &result, const LimitOptions &options);

} // namespace analysis
} // namespace eez
