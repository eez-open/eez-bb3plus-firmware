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

// The analysis of samples: SENSe:ANALysis (bb3/analysis/remote_analysis.h).

#include <eez/conf-internal.h>

#include <math.h>

#include <algorithm>
#include <iterator>
#include <memory>
#include <string>

#include <eez/core/unit.h>

#include <bb3/firmware.h>
#include <bb3/analysis/live_samples.h>
#include <bb3/analysis/remote_analysis.h>
#include <bb3/dlog/dlog_file.h>
#include <bb3/scpi/params.h>
#include <bb3/scpi/scpi.h>

using namespace eez::analysis;

namespace eez {
namespace scpi {

static const size_t MAX_NAME_LENGTH = 200;

// samples per second and seconds, live
static const double MIN_SAMPLE_RATE = 1;
static const double MAX_SAMPLE_RATE = 1e6;
static const double MIN_TIME = 1e-6;

static const int MIN_HARMONICS = 2;
static const int MAX_HARMONICS = 100;

static const float MIN_FUNDAMENTAL = 0.1f;
static const float MAX_FUNDAMENTAL = 1e6f;

// bytes of a block written at once
static const size_t BLOCK_PART_SIZE = 16 * 1024;

static const scpi_choice_def_t sourceChoice[] = {
    { "NONE", remote::SOURCE_NONE },
    { "HISTory", remote::SOURCE_HISTORY },
    { "FILE", remote::SOURCE_FILE },
    { "LIVE", remote::SOURCE_LIVE },
    { "RECording", remote::SOURCE_RECORDING },
    SCPI_CHOICE_LIST_END
};

static const scpi_choice_def_t voltageChoice[] = {
    { "NONE", remote::VOLTAGE_NONE },
    { "FIELd", remote::VOLTAGE_FIELD },
    { "COLumn", remote::VOLTAGE_COLUMN },
    SCPI_CHOICE_LIST_END
};

static const scpi_choice_def_t windowChoice[] = {
    { "RECTangular", WINDOW_RECTANGULAR },
    { "HANN", WINDOW_HANN },
    { "BHARris", WINDOW_BLACKMAN_HARRIS },
    { "FLATtop", WINDOW_FLAT_TOP },
    SCPI_CHOICE_LIST_END
};

static const scpi_choice_def_t methodChoice[] = {
    { "FFT", HARMONICS_FFT },
    { "SYNChronous", HARMONICS_SYNCHRONOUS },
    { "IEC", HARMONICS_IEC },
    SCPI_CHOICE_LIST_END
};

static const scpi_choice_def_t fundamentalChoice[] = {
    { "AUTO", 0 },
    SCPI_CHOICE_LIST_END
};

static const scpi_choice_def_t stateChoice[] = {
    { "IDLE", remote::STATE_IDLE },
    { "RUNNING", remote::STATE_RUNNING },
    { "DONE", remote::STATE_DONE },
    { "FAILED", remote::STATE_FAILED },
    SCPI_CHOICE_LIST_END
};

static const scpi_choice_def_t limitClassChoice[] = {
    { "A", LIMIT_CLASS_A },
    { "B", LIMIT_CLASS_B },
    { "C", LIMIT_CLASS_C },
    { "D", LIMIT_CLASS_D },
    SCPI_CHOICE_LIST_END
};

static const scpi_choice_def_t limitVerdictChoice[] = {
    { "NONE", LIMIT_VERDICT_NONE },
    { "PASS", LIMIT_VERDICT_PASS },
    { "FAIL", LIMIT_VERDICT_FAIL },
    { "INCOMPLETE", LIMIT_VERDICT_INCOMPLETE },
    SCPI_CHOICE_LIST_END
};

// without LIMIT_STATUS_NONE
static const scpi_choice_def_t limitStatusChoice[] = {
    { "PASS", LIMIT_STATUS_PASS },
    { "ALLOWED", LIMIT_STATUS_ALLOWED },
    { "FAIL", LIMIT_STATUS_FAIL },
    { "DISREGARDED", LIMIT_STATUS_DISREGARDED },
    { "UNMEASURED", LIMIT_STATUS_NOT_MEASURED },
    SCPI_CHOICE_LIST_END
};

// the tag is the index in MEASUREMENTS
static const scpi_choice_def_t measurementChoice[] = {
    { "MEAN", 0 },
    { "RMS", 1 },
    { "ACRMS", 2 },
    { "MINimum", 3 },
    { "MAXimum", 4 },
    { "PTPeak", 5 },
    { "TOP", 6 },
    { "BASE", 7 },
    { "AMPLitude", 8 },
    { "OVERshoot", 9 },
    { "UNDershoot", 10 },
    { "FREQuency", 11 },
    { "PERiod", 12 },
    { "RISE", 13 },
    { "FALL", 14 },
    { "PWIDth", 15 },
    { "NWIDth", 16 },
    { "PDUTy", 17 },
    { "NDUTy", 18 },
    SCPI_CHOICE_LIST_END
};

static double getPeakToPeak(const Measurements &measurements) {
    return measurements.max - measurements.min;
}

typedef double (*GetMeasurement)(const Measurements &measurements);
static const GetMeasurement MEASUREMENTS[] = {
    [](const Measurements &m) { return m.mean; },
    [](const Measurements &m) { return m.rms; },
    [](const Measurements &m) { return m.acRms; },
    [](const Measurements &m) { return m.min; },
    [](const Measurements &m) { return m.max; },
    getPeakToPeak,
    [](const Measurements &m) { return m.top; },
    [](const Measurements &m) { return m.base; },
    [](const Measurements &m) { return m.amplitude; },
    [](const Measurements &m) { return m.overshoot; },
    [](const Measurements &m) { return m.undershoot; },
    [](const Measurements &m) { return m.frequency; },
    [](const Measurements &m) { return m.period; },
    [](const Measurements &m) { return m.riseTime; },
    [](const Measurements &m) { return m.fallTime; },
    [](const Measurements &m) { return m.positiveWidth; },
    [](const Measurements &m) { return m.negativeWidth; },
    [](const Measurements &m) { return m.positiveDuty; },
    [](const Measurements &m) { return m.negativeDuty; }
};
static_assert(std::size(measurementChoice) == std::size(MEASUREMENTS) + 1, "measurementChoice");

// nullptr: there is none, with the error
static std::shared_ptr<const remote::Result> getResult(scpi_t *context, bool withSpectrum = false) {
    auto result = remote::getResult();
    if (!result || (withSpectrum && !result->hasSpectrum)) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_CORRUPT);
        return nullptr;
    }
    return result;
}

////////////////////////////////////////////////////////////////////////////////
// The source and the settings

static bool getFieldParams(scpi_t *context, std::string &sourceKey, std::string &fieldName) {
    return getStringParam(context, sourceKey, MAX_NAME_LENGTH) && getStringParam(context, fieldName, MAX_NAME_LENGTH);
}

static bool getColumnParam(scpi_t *context, int &column) {
    double number;
    if (!getRangeParam(context, number, 1, MAX_NUM_OF_Y_AXES)) {
        return false;
    }
    column = (int)number - 1;
    return true;
}

// from and to, of all of it if they are not there
static bool getOptionalRangeParams(scpi_t *context, remote::Source &source) {
    if (!SCPI_ParamDouble(context, &source.from, false)) {
        return !SCPI_ParamErrorOccurred(context);
    }
    if (!SCPI_ParamDouble(context, &source.to, true)) {
        return false;
    }
    if (!(source.to >= source.from)) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return false;
    }
    return true;
}

static bool getFileParams(scpi_t *context, remote::Source &source) {
    char filePath[MAX_PATH_LENGTH + 1];
    if (!getFilePath(context, filePath, true) || !getColumnParam(context, source.column)) {
        return false;
    }
    source.filePath = filePath;
    return getOptionalRangeParams(context, source);
}

static bool getRecordingParams(scpi_t *context, remote::Source &source) {
    return SCPI_ParamInt64(context, &source.recordingId, true) && getFieldParams(context, source.sourceKey, source.fieldName) &&
        getOptionalRangeParams(context, source);
}

static bool getLiveParams(scpi_t *context, remote::Source &source) {
    double sampleRate;
    if (!getFieldParams(context, source.sourceKey, source.fieldName) || !getRangeParam(context, sampleRate, MIN_SAMPLE_RATE, MAX_SAMPLE_RATE)) {
        return false;
    }
    source.sampleRate = (float)sampleRate;
    return getRangeParam(context, source.time, MIN_TIME, (double)LiveSamples::MAX_SAMPLES / sampleRate);
}

scpi_result_t scpi_cmd_senseAnalysisSource(scpi_t *context) {
    // without NONE
    int32_t type;
    if (!SCPI_ParamChoice(context, sourceChoice + 1, &type, true)) {
        return SCPI_RES_ERR;
    }
    remote::Source source;
    source.type = (remote::SourceType)type;
    bool ok;
    if (type == remote::SOURCE_HISTORY) {
        ok = getFieldParams(context, source.sourceKey, source.fieldName) && getTimeRangeParams(context, source.from, source.to);
    } else if (type == remote::SOURCE_FILE) {
        ok = getFileParams(context, source);
    } else if (type == remote::SOURCE_RECORDING) {
        ok = getRecordingParams(context, source);
    } else {
        ok = getLiveParams(context, source);
    }
    if (!ok) {
        return SCPI_RES_ERR;
    }
    remote::setSource(source);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisSourceQ(scpi_t *context) {
    remote::Source source = remote::getSource();
    resultChoiceName(context, sourceChoice, source.type);
    if (source.type == remote::SOURCE_FILE) {
        SCPI_ResultText(context, source.filePath.c_str());
        SCPI_ResultInt(context, source.column + 1);
    } else if (source.type != remote::SOURCE_NONE) {
        if (source.type == remote::SOURCE_RECORDING) {
            SCPI_ResultInt64(context, source.recordingId);
        }
        SCPI_ResultText(context, source.sourceKey.c_str());
        SCPI_ResultText(context, source.fieldName.c_str());
    }
    if (source.type == remote::SOURCE_LIVE) {
        resultNumber(context, source.sampleRate);
        resultNumber(context, source.time);
    } else if (source.type != remote::SOURCE_NONE && !isinf(source.to)) {
        resultNumber(context, source.from);
        resultNumber(context, source.to);
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisVoltage(scpi_t *context) {
    int32_t type;
    if (!SCPI_ParamChoice(context, voltageChoice, &type, true)) {
        return SCPI_RES_ERR;
    }
    remote::Voltage voltage;
    voltage.type = (remote::VoltageType)type;
    bool ok = type == remote::VOLTAGE_NONE ||
        (type == remote::VOLTAGE_FIELD ? getFieldParams(context, voltage.sourceKey, voltage.fieldName) : getColumnParam(context, voltage.column));
    if (!ok) {
        return SCPI_RES_ERR;
    }
    remote::setVoltage(voltage);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisVoltageQ(scpi_t *context) {
    remote::Voltage voltage = remote::getVoltage();
    resultChoiceName(context, voltageChoice, voltage.type);
    if (voltage.type == remote::VOLTAGE_FIELD) {
        SCPI_ResultText(context, voltage.sourceKey.c_str());
        SCPI_ResultText(context, voltage.fieldName.c_str());
    } else if (voltage.type == remote::VOLTAGE_COLUMN) {
        SCPI_ResultInt(context, voltage.column + 1);
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisWindow(scpi_t *context) {
    int32_t window;
    if (!SCPI_ParamChoice(context, windowChoice, &window, true)) {
        return SCPI_RES_ERR;
    }
    SpectrumOptions options = remote::getOptions();
    options.window = (Window)window;
    remote::setOptions(options);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisWindowQ(scpi_t *context) {
    resultChoiceName(context, windowChoice, remote::getOptions().window);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisHarmonicsMethod(scpi_t *context) {
    int32_t method;
    if (!SCPI_ParamChoice(context, methodChoice, &method, true)) {
        return SCPI_RES_ERR;
    }
    SpectrumOptions options = remote::getOptions();
    options.method = (HarmonicsMethod)method;
    remote::setOptions(options);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisHarmonicsMethodQ(scpi_t *context) {
    resultChoiceName(context, methodChoice, remote::getOptions().method);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisHarmonicsCount(scpi_t *context) {
    int32_t count;
    if (!SCPI_ParamInt32(context, &count, true)) {
        return SCPI_RES_ERR;
    }
    if (count < MIN_HARMONICS || count > MAX_HARMONICS) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }
    SpectrumOptions options = remote::getOptions();
    options.harmonics = count;
    remote::setOptions(options);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisHarmonicsCountQ(scpi_t *context) {
    SCPI_ResultInt(context, remote::getOptions().harmonics);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisHarmonicsSmoothing(scpi_t *context) {
    bool isOn;
    if (!SCPI_ParamBool(context, &isOn, true)) {
        return SCPI_RES_ERR;
    }
    SpectrumOptions options = remote::getOptions();
    options.iecSmoothing = isOn;
    remote::setOptions(options);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisHarmonicsSmoothingQ(scpi_t *context) {
    SCPI_ResultBool(context, remote::getOptions().iecSmoothing);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisFundamental(scpi_t *context) {
    scpi_number_t param;
    if (!SCPI_ParamNumber(context, fundamentalChoice, &param, true)) {
        return SCPI_RES_ERR;
    }
    double fundamental = 0;
    if (!param.special) {
        if (param.unit != SCPI_UNIT_NONE && param.unit != SCPI_UNIT_HERTZ) {
            SCPI_ErrorPush(context, SCPI_ERROR_INVALID_SUFFIX);
            return SCPI_RES_ERR;
        }
        fundamental = param.content.value;
        if (!(fundamental >= MIN_FUNDAMENTAL && fundamental <= MAX_FUNDAMENTAL)) {
            SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
            return SCPI_RES_ERR;
        }
    }
    SpectrumOptions options = remote::getOptions();
    options.fundamental = fundamental;
    remote::setOptions(options);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisFundamentalQ(scpi_t *context) {
    double fundamental = remote::getOptions().fundamental;
    if (fundamental > 0) {
        resultNumber(context, fundamental);
    } else {
        resultChoiceName(context, fundamentalChoice, 0);
    }
    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The analysis

scpi_result_t scpi_cmd_senseAnalysisStart(scpi_t *context) {
    if (!remote::start()) {
        // no source, or the voltage doesn't fit it
        SCPI_ErrorPush(context, SCPI_ERROR_SETTINGS_CONFLICT);
        return SCPI_RES_ERR;
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisStateQ(scpi_t *context) {
    std::string error;
    remote::State state = remote::getState(error);
    resultChoiceName(context, stateChoice, state);
    SCPI_ResultText(context, error.c_str());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisSamplesQ(scpi_t *context) {
    auto result = getResult(context);
    if (!result) {
        return SCPI_RES_ERR;
    }
    SCPI_ResultUInt32(context, (uint32_t)result->numSamples);
    // the period of a stream is a float: 16000 again, not 15999.999
    double sampleRate = 1 / result->period;
    double rounded = round(sampleRate);
    resultNumber(context, fabs(rounded * result->period - 1) < 1e-6 ? rounded : sampleRate);
    // microseconds, as in the files of the history
    resultNumber(context, round(result->time * 1e6) / 1e6);
    resultNumber(context, (double)result->numInRange);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisMeasurementQ(scpi_t *context) {
    int32_t index;
    bool isOne = SCPI_ParamChoice(context, measurementChoice, &index, false);
    if (SCPI_ParamErrorOccurred(context)) {
        return SCPI_RES_ERR;
    }
    auto result = getResult(context);
    if (!result) {
        return SCPI_RES_ERR;
    }
    if (isOne) {
        resultNumber(context, MEASUREMENTS[index](result->measurements));
        return SCPI_RES_OK;
    }
    for (const scpi_choice_def_t *choice = measurementChoice; choice->name; choice++) {
        resultChoiceName(context, measurementChoice, choice->tag);
        resultNumber(context, MEASUREMENTS[choice->tag](result->measurements));
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisHarmonicsQ(scpi_t *context) {
    auto result = getResult(context);
    if (!result) {
        return SCPI_RES_ERR;
    }
    // without the ones at or above half the sample rate
    const auto &harmonics = result->spectrum.harmonics;
    auto isMeasured = [](const Harmonic &harmonic) { return !isnan(harmonic.rms); };
    SCPI_ResultInt(context, (int)std::count_if(harmonics.begin(), harmonics.end(), isMeasured));
    for (const Harmonic &harmonic : harmonics) {
        if (isMeasured(harmonic)) {
            SCPI_ResultInt(context, harmonic.number);
            resultNumber(context, harmonic.frequency);
            resultNumber(context, harmonic.rms);
            resultNumber(context, harmonic.percent);
            resultNumber(context, harmonic.phase);
        }
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisThdQ(scpi_t *context) {
    auto result = getResult(context);
    if (!result) {
        return SCPI_RES_ERR;
    }
    resultNumber(context, result->spectrum.thd);
    resultNumber(context, result->spectrum.thdN);
    resultNumber(context, result->spectrum.fundamental);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisPowerQ(scpi_t *context) {
    auto result = getResult(context);
    if (!result) {
        return SCPI_RES_ERR;
    }
    const SpectrumPower &power = result->spectrum.power;
    resultNumber(context, power.active);
    resultNumber(context, power.voltageRms);
    resultNumber(context, power.currentRms);
    resultNumber(context, power.powerFactor);
    return SCPI_RES_OK;
}

// False: with the error.
static bool getLimitCheck(scpi_t *context, LimitCheck &check) {
    int32_t limitClass;
    if (!SCPI_ParamChoice(context, limitClassChoice, &limitClass, true)) {
        return false;
    }
    auto result = getResult(context);
    if (!result) {
        return false;
    }
    check = remote::checkLimits(*result, (LimitClass)limitClass);
    return true;
}

scpi_result_t scpi_cmd_senseAnalysisLimitsQ(scpi_t *context) {
    LimitCheck check;
    if (!getLimitCheck(context, check)) {
        return SCPI_RES_ERR;
    }
    HarmonicLimit worst;
    if (check.worst >= 0) {
        worst = check.harmonics[check.worst];
    }
    std::string text = check.reason;
    for (const std::string &note : check.notes) {
        text += (text.empty() ? "" : " ") + note;
    }
    resultChoiceName(context, limitVerdictChoice, check.verdict);
    SCPI_ResultInt(context, worst.number);
    resultNumber(context, worst.percent);
    resultNumber(context, worst.maxPercent);
    resultNumber(context, check.pohc);
    resultNumber(context, check.pohcLimit);
    resultNumber(context, check.threshold);
    SCPI_ResultText(context, check.basis.c_str());
    SCPI_ResultText(context, text.c_str());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisLimitsHarmonicsQ(scpi_t *context) {
    LimitCheck check;
    if (!getLimitCheck(context, check)) {
        return SCPI_RES_ERR;
    }
    auto hasLimit = [](const HarmonicLimit &harmonic) { return harmonic.status != LIMIT_STATUS_NONE; };
    SCPI_ResultInt(context, (int)std::count_if(check.harmonics.begin(), check.harmonics.end(), hasLimit));
    for (const HarmonicLimit &harmonic : check.harmonics) {
        if (hasLimit(harmonic)) {
            SCPI_ResultInt(context, harmonic.number);
            resultNumber(context, harmonic.mean);
            resultNumber(context, harmonic.limit);
            resultNumber(context, harmonic.percent);
            resultNumber(context, harmonic.maxPercent);
            resultChoiceName(context, limitStatusChoice, harmonic.status);
        }
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_senseAnalysisSpectrumQ(scpi_t *context) {
    auto result = getResult(context, true);
    if (!result) {
        return SCPI_RES_ERR;
    }
    resultNumber(context, result->spectrum.binWidth);
    // (a float is little-endian on all the platforms)
    const char *data = (const char *)result->spectrum.rms.data();
    size_t size = result->spectrum.rms.size() * sizeof(float);
    SCPI_ResultArbitraryBlockHeader(context, size);
    for (size_t offset = 0; offset < size; offset += BLOCK_PART_SIZE) {
        SCPI_ResultArbitraryBlockData(context, data + offset, std::min(BLOCK_PART_SIZE, size - offset));
    }
    return SCPI_RES_OK;
}

} // namespace scpi
} // namespace eez
