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

#include <bb3/analysis/spectrum_limits.h>

#include <stdio.h>

#include <algorithm>
#include <functional>

namespace eez {
namespace analysis {

static const double THRESHOLD_PART = 0.006;
static const double THRESHOLD_MIN = 0.005;
static const double MAX_CURRENT = 16;
static const double NO_LIMITS_POWER = 75;
static const int FIRST_POHC_HARMONIC = 21;

// A
static double getClassALimit(int number) {
    switch (number) {
    case 2: return 1.08;
    case 3: return 2.3;
    case 4: return 0.43;
    case 5: return 1.14;
    case 6: return 0.3;
    case 7: return 0.77;
    case 9: return 0.4;
    case 11: return 0.33;
    case 13: return 0.21;
    }
    if (number % 2 == 1) {
        return number >= 15 && number <= 39 ? 0.15 * 15 / number : NAN;
    }
    return number >= 8 && number <= 40 ? 0.23 * 8 / number : NAN;
}

// A per W
static double getClassDLimit(int number) {
    switch (number) {
    case 3: return 3.4e-3;
    case 5: return 1.9e-3;
    case 7: return 1.0e-3;
    case 9: return 0.5e-3;
    case 11: return 0.35e-3;
    }
    return number % 2 == 1 && number >= 13 && number <= 39 ? 3.85e-3 / number : NAN;
}

// above 25 W: % of the fundamental current
static double getClassCLimit(int number, double powerFactor) {
    switch (number) {
    case 2: return 2;
    case 3: return 30 * powerFactor;
    case 5: return 10;
    case 7: return 7;
    case 9: return 5;
    }
    return number % 2 == 1 && number >= 11 && number <= 39 ? 3 : NAN;
}

ClassLimits getClassLimits(LimitClass limitClass, double power, double powerFactor, double fundamental) {
    ClassLimits result;
    std::fill(std::begin(result.limits), std::end(result.limits), NAN);
    auto fill = [&](const std::string &basis, std::function<double(int number)> getLimit) {
        result.basis = basis;
        for (int number = 2; number <= LAST_LIMIT_HARMONIC; number++) {
            result.limits[number] = getLimit(number);
        }
    };
    auto fail = [&](const char *basis, const char *reason) {
        result.basis = basis;
        result.reason = reason;
    };

    switch (limitClass) {
    case LIMIT_CLASS_NONE:
        fail("", "No class");
        break;

    case LIMIT_CLASS_A:
        fill("Class A", getClassALimit);
        break;

    case LIMIT_CLASS_B:
        fill("Class B: 1.5 x class A", [](int number) { return 1.5 * getClassALimit(number); });
        break;

    case LIMIT_CLASS_C:
        if (!(power > 0)) {
            fail("Class C", "Class C needs the active power: choose the voltage or enter it");
        } else if (power <= 25) {
            fill("Class C up to 25 W: the limits per watt of class D", [=](int number) { return getClassDLimit(number) * power; });
        } else if (!(powerFactor > 0)) {
            fail("Class C", "Class C above 25 W needs the power factor: choose the voltage or enter it");
        } else if (!(fundamental > 0)) {
            fail("Class C", "Class C needs the fundamental current");
        } else {
            char basis[100];
            snprintf(basis, sizeof(basis), "Class C above 25 W: %% of the fundamental, H3 %.1f %%", 30 * powerFactor);
            fill(basis, [=](int number) { return getClassCLimit(number, powerFactor) / 100 * fundamental; });
        }
        break;

    case LIMIT_CLASS_D:
        if (!(power > 0)) {
            fail("Class D", "Class D needs the active power: choose the voltage or enter it");
        } else if (power <= NO_LIMITS_POWER) {
            fail("Class D", "Class D has no limits up to 75 W");
        } else if (power > 600) {
            fill("Class D above 600 W: the limits of class A", getClassALimit);
        } else {
            fill("Class D: per watt, at most class A", [=](int number) {
                double limit = getClassDLimit(number) * power;
                return isnan(limit) ? NAN : std::min(limit, getClassALimit(number));
            });
        }
        break;
    }
    return result;
}

LimitCheck checkLimits(const SpectrumResult &result, const LimitOptions &options) {
    const std::vector<Harmonic> &harmonics = result.harmonics;
    auto getValue = [&](int number) {
        if ((size_t)number > harmonics.size()) {
            return (double)NAN;
        }
        const Harmonic &harmonic = harmonics[number - 1];
        return (isnan(harmonic.smoothedMean) ? harmonic.rms : harmonic.smoothedMean) * options.currentScale;
    };
    ClassLimits limits = getClassLimits(options.limitClass, options.power, options.powerFactor, getValue(1));

    LimitCheck check;
    check.basis = limits.basis;
    check.reason = limits.reason;
    check.threshold = std::max(THRESHOLD_PART * result.totalRms * options.currentScale, THRESHOLD_MIN);
    if (check.reason.empty() && harmonics.empty()) {
        check.reason = result.warning.empty() ? "No harmonics" : result.warning;
    }
    if (!check.reason.empty()) {
        return check;
    }

    double pohc = 0;
    double pohcLimit = 0;
    for (int number = FIRST_POHC_HARMONIC; number < LAST_LIMIT_HARMONIC; number += 2) {
        double value = getValue(number);
        if (!isnan(limits.limits[number]) && !isnan(value)) {
            pohc += value * value;
            pohcLimit += limits.limits[number] * limits.limits[number];
        }
    }
    if (pohcLimit > 0) {
        check.pohc = sqrt(pohc);
        check.pohcLimit = sqrt(pohcLimit);
    }

    int firstNotMeasured = 0;
    bool fails = false;
    double worstScore = -INFINITY;
    for (int number = 2; number <= LAST_LIMIT_HARMONIC; number++) {
        HarmonicLimit item;
        item.number = number;
        item.limit = limits.limits[number];
        item.mean = getValue(number);
        if ((size_t)number <= harmonics.size()) {
            item.max = harmonics[number - 1].smoothedMax * options.currentScale;
        }
        item.percent = item.mean / item.limit * 100;
        item.maxPercent = item.max / item.limit * 100;

        if (isnan(item.limit)) {
            item.status = LIMIT_STATUS_NONE;
        } else if (isnan(item.mean)) {
            item.status = LIMIT_STATUS_NOT_MEASURED;
            firstNotMeasured = firstNotMeasured > 0 ? firstNotMeasured : number;
        } else if (item.mean < check.threshold) {
            item.status = LIMIT_STATUS_DISREGARDED;
        } else {
            bool isAllowed = number % 2 == 1 && number >= FIRST_POHC_HARMONIC && item.percent <= MAX_LIMIT_PERCENT && pohc <= pohcLimit;
            item.status = item.maxPercent > MAX_LIMIT_PERCENT ? LIMIT_STATUS_FAIL :
                item.percent <= 100 ? LIMIT_STATUS_PASS :
                isAllowed ? LIMIT_STATUS_ALLOWED : LIMIT_STATUS_FAIL;
            fails = fails || item.status == LIMIT_STATUS_FAIL;
            double score = isnan(item.maxPercent) ? item.percent : std::max(item.percent, item.maxPercent / MAX_LIMIT_PERCENT * 100);
            if (score > worstScore) {
                worstScore = score;
                check.worst = (int)check.harmonics.size();
            }
        }
        check.harmonics.push_back(item);
    }
    check.verdict = fails ? LIMIT_VERDICT_FAIL : firstNotMeasured > 0 ? LIMIT_VERDICT_INCOMPLETE : LIMIT_VERDICT_PASS;

    if (firstNotMeasured > 0) {
        check.notes.push_back("Not checked from H" + std::to_string(firstNotMeasured) +
            " on: above half the sample rate, or fewer harmonics are measured.");
    }
    if (!(result.method == HARMONICS_IEC && result.iecValue == IEC_GROUP && result.isSmoothed)) {
        check.notes.push_back(std::string("The standard measures the groups of IEC 61000-4-7 with the 1.5 s smoothing") +
            (result.isSmoothed ? "." : " (without it no 150 % check)."));
    }
    if (result.totalRms * options.currentScale > MAX_CURRENT) {
        check.notes.push_back("The limits are for equipment up to 16 A per phase.");
    }
    if ((options.limitClass == LIMIT_CLASS_A || options.limitClass == LIMIT_CLASS_B) && options.power <= NO_LIMITS_POWER) {
        check.notes.push_back("No limits apply to equipment with a rated power of 75 W or less (other than lighting).");
    }
    return check;
}

} // namespace analysis
} // namespace eez
