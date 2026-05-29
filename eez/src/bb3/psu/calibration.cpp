/*
 * EEZ Modular Firmware
 * Copyright (C) 2015-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <eez/conf-internal.h>

#include <bb3/psu/psu.h>

#include <math.h>
#include <stdio.h>

#include <bb3/firmware.h>
#include <bb3/hmi.h>

#include <bb3/psu/calibration.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/datetime.h>
#include <bb3/psu/profile.h>
#include <bb3/psu/trigger.h>
#include <bb3/psu/scpi/psu.h>

#include <bb3/psu/gui/psu.h>
#include <bb3/psu/gui/channel_calibration.h>

#include <bb3/gui/document.h>

namespace eez {
namespace psu {
namespace calibration {

////////////////////////////////////////////////////////////////////////////////

CalibrationEditor g_editor;
CalibrationViewer g_viewer;

////////////////////////////////////////////////////////////////////////////////

Value::Value(CalibrationEditor &editor_, CalibrationValueType type_)
    : editor(editor_)
    , type(type_)
{
}

void Value::reset() {
    currentPointIndex = -1;

    float *points;

    if (channel_dispatcher::isPowerChannel(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex})) {
        const ChannelParams *params = channel_dispatcher::getChannelParams(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex});
        if (type == CALIBRATION_VALUE_U) {
            configuration.numPoints = params->U_CAL_NUM_POINTS;
            points = params->U_CAL_POINTS;
        } else if (type == CALIBRATION_VALUE_I_HI_RANGE) {
            configuration.numPoints = params->I_CAL_NUM_POINTS;
            points = params->I_CAL_POINTS;
        } else {
            configuration.numPoints = params->I_LOW_RANGE_CAL_NUM_POINTS;
            points = params->I_LOW_RANGE_CAL_POINTS;
        }
    } else {
        channel_dispatcher::getDefaultCalibrationPoints(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex}, type, configuration.numPoints, points);
    }

    for (unsigned int i = 0; i < configuration.numPoints; i++) {
        isPointSet[i] = true;
        configuration.points[i].dac = points[i];
        configuration.points[i].value = points[i];
        configuration.points[i].adc = points[i];
    }
}

void Value::setCurrentPointIndex(int currentPointIndex_) {
    if (currentPointIndex_ < (int)g_editor.getMaxCalibrationPoints()) {
        currentPointIndex = currentPointIndex_;
        while (currentPointIndex >= (int)configuration.numPoints) {
            isPointSet[configuration.numPoints] = false;
            configuration.points[configuration.numPoints].dac = 0;
            configuration.points[configuration.numPoints].value = 0;
            configuration.points[configuration.numPoints].adc = 0;
            configuration.numPoints++;
        }
    }
}

void Value::setDacValue(float value) {
    if (currentPointIndex != -1) {
        configuration.points[currentPointIndex].dac = value;
    }

    bool isPower = channel_dispatcher::isPowerChannel(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex});

    if (type == CALIBRATION_VALUE_U) {
        if (isPower) {
            const ChannelParams *params = channel_dispatcher::getChannelParams(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex});
            channel_dispatcher::setVoltage(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex}, value);
            channel_dispatcher::setCurrent(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex}, params->U_CAL_I_SET);
        } else {
            channel_dispatcher::setVoltage(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex}, value, nullptr);
        }
    } else {
        if (isPower) {
            const ChannelParams *params = channel_dispatcher::getChannelParams(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex});
            if (type == CALIBRATION_VALUE_I_HI_RANGE) {
                channel_dispatcher::setCurrent(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex}, value);
                channel_dispatcher::setVoltage(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex}, params->I_CAL_U_SET);
            } else {
                // prevent false power fault detection (#275)
                channel_dispatcher::setCurrent(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex}, 0.015f);
                channel_dispatcher::setVoltage(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex}, params->I_LOW_RANGE_CAL_U_SET);
                osDelay(3);
                channel_dispatcher::setCurrent(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex}, value);
            }
        } else {
            channel_dispatcher::setCurrent(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex}, value, nullptr);
        }
    }
}

float Value::getDacValue() {
    if (currentPointIndex == -1) {
        return NAN;
    }

    return configuration.points[currentPointIndex].dac;
}

bool Value::readAdcValue(float &adcValue, int *err) {
    if (channel_dispatcher::isPowerChannel(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex})) {
    	adcValue = type == CALIBRATION_VALUE_U ?
            channel_dispatcher::getUValue(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex})->mon_last :
            channel_dispatcher::getIValue(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex})->mon_last;
    	return true;
    }
    return channel_dispatcher::calibrationReadAdcValue(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex}, adcValue, err);
}

bool Value::checkValueAndAdc(float value, float adc) {
    if (currentPointIndex == -1) {
        return false;
    }

    if (channel_dispatcher::isPowerChannel(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex})) {
        float range = configuration.points[configuration.numPoints - 1].dac - configuration.points[0].dac;
        float allowedDiff = range * channel_dispatcher::getChannelParams(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex})->CALIBRATION_DATA_TOLERANCE_PERCENT / 100;
        float diff;

        float dac = configuration.points[currentPointIndex].dac;

        diff = fabsf(dac - value);
        if (diff > allowedDiff) {
            DebugTrace("Data check failed: level=%f, data=%f, diff=%f, allowedDiff=%f\n", dac, value, diff, allowedDiff);
            return false;
        }

        if (channel_dispatcher::getModuleType(editor.slotAndSubchannelIndex.slotIndex) != MODULE_TYPE_DCM220 && channel_dispatcher::getModuleType(editor.slotAndSubchannelIndex.slotIndex) != MODULE_TYPE_DCM224) {
            diff = fabsf(dac - adc);
            if (diff > allowedDiff) {
                DebugTrace("ADC check failed: level=%f, adc=%f, diff=%f, allowedDiff=%f\n", dac, adc, diff, allowedDiff);
                return false;
            }
        }
    }

    return true;
}

void Value::setValueAndAdc(float value, float adc) {
    if (currentPointIndex == -1) {
        return;
    }

    isPointSet[currentPointIndex] = true;
    configuration.points[currentPointIndex].value = value;
    configuration.points[currentPointIndex].adc = adc;
}

bool Value::checkPoints() {
    //for (int i = 0; i < numPoints; i++) {
    //    if (i > 1) {
    //        const char *prefix = type == CALIBRATION_VALUE_U ? "Volt" : (type == CALIBRATION_VALUE_I_HI_RANGE ? "HI Curr" : "LO Curr");

    //        if (points[i].dac < points[i - 1].dac) {
    //            DebugTrace("%s DAC at point %d < DAC at point %d\n", prefix, i + 1, i);
    //            return false;
    //        }

    //        if (points[i].value < points[i - 1].value) {
    //            DebugTrace("%s data at point %d < data at point %d\n", prefix, i + 1, i);
    //            return false;
    //        }

    //        if (points[i].adc < points[i - 1].adc) {
    //            DebugTrace("%s ADC at point %d < ADC at point %d\n", prefix, i + 1, i);
    //            return false;
    //        }
    //    }
    //}

    return true;
}

bool Value::measure(float &measuredValue, int *err) {
    return channel_dispatcher::calibrationMeasure(SlotAndSubchannelIndex{editor.slotAndSubchannelIndex.slotIndex, editor.slotAndSubchannelIndex.subchannelIndex}, measuredValue, err);
}

////////////////////////////////////////////////////////////////////////////////

bool CalibrationBase::hasSupportForCurrentDualRange() {
    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        return channel_dispatcher::hasSupportForCurrentDualRange(slotAndSubchannelIndex);
    }
    return false;
}

CalibrationValueType CalibrationBase::getInitialCalibrationValueType() {
    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        return CALIBRATION_VALUE_U;
    } else {
        return channel_dispatcher::getCalibrationValueType(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex});
    }
}

CalibrationValueType CalibrationBase::getCalibrationValueType() {
    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        auto editPage = (eez::psu::gui::ChSettingsCalibrationEditPage *)eez::psu::gui::getPage(eez::gui::PAGE_ID_CH_SETTINGS_CALIBRATION_EDIT);
        if (editPage) {
            return editPage->getCalibrationValueType();
        }

        auto viewPage = (eez::psu::gui::ChSettingsCalibrationViewPage *)eez::psu::gui::getPage(eez::gui::PAGE_ID_CH_SETTINGS_CALIBRATION_VIEW);
        return viewPage->getCalibrationValueType();
    }
	return channel_dispatcher::getCalibrationValueType(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex});
}

bool CalibrationBase::isCalibrationValueSource() {
    return channel_dispatcher::isCalibrationValueSource(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex});
}

bool CalibrationBase::isCalibrationExists() {
    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        return channel_dispatcher::isCalibrationExists(slotAndSubchannelIndex);
    } else {
        return channel_dispatcher::isVoltageCalibrationExists(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}) || channel_dispatcher::isCurrentCalibrationExists(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex});
    }
}

void CalibrationBase::getMinValue(CalibrationValueType valueType, float &value, Unit &unit) {
    bool isPower = channel_dispatcher::isPowerChannel(slotAndSubchannelIndex);

    if (valueType == CALIBRATION_VALUE_U) {
        value = isPower ? channel_dispatcher::getUValue(slotAndSubchannelIndex)->min : channel_dispatcher::getVoltageMinValue(slotAndSubchannelIndex);
        unit = UNIT_VOLT;
        return;
    }

    if (valueType == CALIBRATION_VALUE_I_HI_RANGE) {
        value = isPower ? channel_dispatcher::getIValue(slotAndSubchannelIndex)->min : channel_dispatcher::getCurrentMinValue(slotAndSubchannelIndex);
        unit = UNIT_AMPER;
        return;
    }

    value = 0.0f;
    unit = UNIT_AMPER;
}

void CalibrationBase::getMaxValue(CalibrationValueType valueType, float &value, Unit &unit) {
    bool isPower = channel_dispatcher::isPowerChannel(slotAndSubchannelIndex);

    if (valueType == CALIBRATION_VALUE_U) {
        value = isPower ? channel_dispatcher::getUValue(slotAndSubchannelIndex)->max : channel_dispatcher::getVoltageMaxValue(slotAndSubchannelIndex);
        unit = UNIT_VOLT;
        return;
    }

    if (valueType == CALIBRATION_VALUE_I_HI_RANGE) {
        value = isPower ? channel_dispatcher::getIValue(slotAndSubchannelIndex)->max : channel_dispatcher::getCurrentMaxValue(slotAndSubchannelIndex);
        unit = UNIT_AMPER;
        return;
    }

    value = 0.05f;
    unit = UNIT_AMPER;
}

float CalibrationBase::roundCalibrationValue(Unit unit, float value) {
    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        return channel_dispatcher::roundChannelValue(slotAndSubchannelIndex, unit, value);
    }

    return roundPrec(value, unit == UNIT_VOLT ?
        channel_dispatcher::getVoltageResolution(slotAndSubchannelIndex) :
        channel_dispatcher::getCurrentResolution(slotAndSubchannelIndex));
}

bool CalibrationBase::isCalibrationValueTypeSelectable() {
    return channel_dispatcher::isPowerChannel(slotAndSubchannelIndex);
}

float CalibrationBase::getDacValue(CalibrationValueType valueType) {
    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        if (valueType == CALIBRATION_VALUE_U) {
            return channel_dispatcher::getUValue(slotAndSubchannelIndex)->set;
        } else {
            return channel_dispatcher::getIValue(slotAndSubchannelIndex)->set;
        }
    }
    
    float value;
    if (valueType == CALIBRATION_VALUE_U) {
        channel_dispatcher::getVoltage(slotAndSubchannelIndex, value, nullptr);
    } else {
        channel_dispatcher::getCurrent(slotAndSubchannelIndex, value, nullptr);
    }
    return value;
}

////////////////////////////////////////////////////////////////////////////////

void CalibrationEditor::doStart() {
    trigger::abort();

    channel_dispatcher::initChannelCalibration(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex});

    bool isPower = channel_dispatcher::isPowerChannel(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex});

    if (isPower) {
        channel_dispatcher::outputEnable(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, false, nullptr);
        channel_dispatcher::setVoltage(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, channel_dispatcher::getUValue(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex})->min);
        channel_dispatcher::setCurrent(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, channel_dispatcher::getIValue(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex})->min);
        m_savedCurrentRangeSelectionMode = channel_dispatcher::getCurrentRangeSelectionMode(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex});
    } else {
        channel_dispatcher::outputEnable(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, false, nullptr);
        channel_dispatcher::setVoltage(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, channel_dispatcher::getVoltageMinValue(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}), nullptr);
        channel_dispatcher::setCurrent(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, channel_dispatcher::getCurrentMinValue(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}), nullptr);
    }

    profile::setFreezeState(true);

    selectCurrentRange(0);

    m_enabled = true;

    if (isPower) {
        channel_dispatcher::setOvpState(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, 0);
        channel_dispatcher::setOcpState(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, 0);
        channel_dispatcher::setOppState(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, 0);

        channel_dispatcher::calibrationEnable(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, false);
        channel_dispatcher::outputEnable(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, true, nullptr);
        channel_dispatcher::setChannelOperBits(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, OPER_ISUM_CALI, true);

        m_maxCalibrationPoints = MAX_CALIBRATION_POINTS;
    } else {
        channel_dispatcher::enableVoltageCalibration(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, false);
        channel_dispatcher::enableCurrentCalibration(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, false);
        channel_dispatcher::outputEnable(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, true, nullptr);
        channel_dispatcher::startChannelCalibration(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex});

        m_maxCalibrationPoints = channel_dispatcher::getMaxCalibrationPoints(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex});;
    }

    m_voltageValue.reset();
    m_currentsValue[0].reset();
    if (hasSupportForCurrentDualRange()) {
        m_currentsValue[1].reset();
    }

    m_remarkSet = false;
    m_remark[0] = 0;
}

void CalibrationEditor::start(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    if (!isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_CALIBRATION_START, (slotIndex << 8) | subchannelIndex);
        return;
    }

    if (!m_enabled) {
        slotAndSubchannelIndex.slotIndex = slotIndex;
        slotAndSubchannelIndex.subchannelIndex = subchannelIndex;
        doStart();
    }
}

void CalibrationEditor::stop() {
    if (!isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_CALIBRATION_STOP);
        return;
    }

    if (!m_enabled) {
        return;
    }

    m_enabled = false;

    bool isPower = channel_dispatcher::isPowerChannel(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex});

    if (isPower) {
        channel_dispatcher::setChannelOperBits(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, OPER_ISUM_CALI, false);
    }

    profile::setFreezeState(false);

    if (isPower) {
        if (channel_dispatcher::isCalibrationExists(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex})) {
            channel_dispatcher::calibrationEnable(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, true);
        }

        channel_dispatcher::outputEnable(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, false, nullptr);
        channel_dispatcher::setVoltage(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, channel_dispatcher::getUValue(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex})->min);
        channel_dispatcher::setCurrent(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, channel_dispatcher::getIValue(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex})->min);
        channel_dispatcher::setCurrentRangeSelectionMode(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, m_savedCurrentRangeSelectionMode);
    } else {
        if (channel_dispatcher::isVoltageCalibrationExists(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex})) {
            channel_dispatcher::enableVoltageCalibration(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, true);
        }

        if (channel_dispatcher::isCurrentCalibrationExists(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex})) {
            channel_dispatcher::enableCurrentCalibration(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, true);
        }

        channel_dispatcher::stopChannelCalibration(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex});

        channel_dispatcher::outputEnable(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, false, nullptr);
        channel_dispatcher::setVoltage(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, channel_dispatcher::getVoltageMinValue(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}), nullptr);
        channel_dispatcher::setCurrent(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, channel_dispatcher::getCurrentMinValue(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}), nullptr);
    }
}

unsigned int CalibrationEditor::getMaxCalibrationPoints() {
    return m_maxCalibrationPoints;
}

bool CalibrationEditor::isPowerChannel() {
    return channel_dispatcher::isPowerChannel(slotAndSubchannelIndex);
}

ChannelMode CalibrationEditor::getChannelMode() {
    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        return channel_dispatcher::getMode(slotAndSubchannelIndex);
    }

    if (channel_dispatcher::isConstantVoltageMode(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex})) {
        return CHANNEL_MODE_CV;
    }

    return CHANNEL_MODE_UR;
}

float CalibrationEditor::getAdcValue(CalibrationValueType valueType) {
    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        if (valueType == CALIBRATION_VALUE_U) {
            return channel_dispatcher::getUValue(slotAndSubchannelIndex)->mon_last;
        } else {
            return channel_dispatcher::getIValue(slotAndSubchannelIndex)->mon_last;
        }
    }
    return NAN;
}

void CalibrationEditor::selectCurrentRange(int8_t range) {
    if (!channel_dispatcher::isPowerChannel(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex})) {
        return;
    }

    if (!isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_CALIBRATION_SELECT_CURRENT_RANGE, range);
        return;
    }

    m_currentRangeSelected = range;
    channel_dispatcher::setCurrentRange(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, range);
    channel_dispatcher::setCurrentRangeSelectionMode(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, range == CURRENT_RANGE_LOW ? CURRENT_RANGE_SELECTION_ALWAYS_LOW : CURRENT_RANGE_SELECTION_ALWAYS_HIGH);
}

Value &CalibrationEditor::getVoltage() {
    return m_voltageValue;
}

Value &CalibrationEditor::getCurrent() {
    return m_currentsValue[m_currentRangeSelected];
}

void CalibrationEditor::setVoltage(float value) {
    if (channel_dispatcher::isPowerChannel(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex})) {
        channel_dispatcher::setVoltage(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, value);
    } else {
        channel_dispatcher::setVoltage(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, value, nullptr);
    }
}

void CalibrationEditor::setCurrent(float value) {
    if (channel_dispatcher::isPowerChannel(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex})) {
        channel_dispatcher::setCurrent(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, value);
    } else {
        channel_dispatcher::setCurrent(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, value, nullptr);
    }
}

static void copyValueFromChannel(CalibrationValueConfiguration &channelValue, Value &value) {
    value.configuration.numPoints = channelValue.numPoints;
    for (unsigned int i = 0; i < channelValue.numPoints; i++) {
        value.isPointSet[i] = true;
        value.configuration.points[i].dac = channelValue.points[i].dac;
        value.configuration.points[i].value = channelValue.points[i].value;
        value.configuration.points[i].adc = channelValue.points[i].adc;
    }
}

void CalibrationEditor::copyValuesFromChannel() {
	CalibrationConfiguration calConf;
	channel_dispatcher::getCalibrationConfiguration(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, calConf, nullptr);

	if (calConf.u.numPoints > 1) {
		copyValueFromChannel(calConf.u, m_voltageValue);
	}

	if (calConf.i[0].numPoints > 1) {
		copyValueFromChannel(calConf.i[0], m_currentsValue[0]);
	}

    if (hasSupportForCurrentDualRange()) {
    	if (calConf.i[1].numPoints > 1) {
    		copyValueFromChannel(calConf.i[1], m_currentsValue[1]);
    	}
    }
}

bool CalibrationEditor::isRemarkSet() {
    return m_remarkSet;
}

const char *CalibrationEditor::getRemark() {
    return m_remark;
}

void CalibrationEditor::setRemark(const char *value, size_t len) {
    m_remarkSet = true;
    memset(m_remark, 0, sizeof(m_remark));
    memcpy(m_remark, value, len);
}

static bool checkCalibrationValue(Value &calibrationValue, int16_t &scpiErr) {
    if (calibrationValue.configuration.numPoints < 2) {
        scpiErr = SCPI_ERROR_TOO_FEW_CAL_POINTS;
        return false;
    }

    if (!calibrationValue.checkPoints()) {
        scpiErr = SCPI_ERROR_INVALID_CAL_DATA;
        return false;
    }

    return true;
}

static bool isCalibrated(Value &value) {
    for (unsigned int i = 0; i < value.configuration.numPoints; i++) {
        if (!value.isPointSet[i]) {
            return false;
        }
    }

    return true;
}

bool CalibrationEditor::canSave(int16_t &scpiErr, int16_t *uiErr) {
    if (!isEnabled()) {
        scpiErr = SCPI_ERROR_CALIBRATION_STATE_IS_OFF;
        if (uiErr) {
            *uiErr = scpiErr;
        }
        return false;
    }

    // at least one value should be calibrated
    bool valueCalibrated = false;

    if (calibration::g_editor.isCalibrationValueTypeSelectable() || calibration::g_editor.getCalibrationValueType() == CALIBRATION_VALUE_U) {
        if (isCalibrated(m_voltageValue)) {
            if (!checkCalibrationValue(m_voltageValue, scpiErr)) {
                if (uiErr) {
                    if (scpiErr == SCPI_ERROR_TOO_FEW_CAL_POINTS) {
                        *uiErr = SCPI_ERROR_CALIBRATION_TOO_FEW_VOLTAGE_CAL_POINTS;
                    } else {
                        *uiErr = SCPI_ERROR_CALIBRATION_INVALID_VOLTAGE_CAL_DATA;
                    }
                }
                return false;
            }
            valueCalibrated = true;
        }
    }

    if (calibration::g_editor.isCalibrationValueTypeSelectable() || calibration::g_editor.getCalibrationValueType() == CALIBRATION_VALUE_I_HI_RANGE) {
        if (isCalibrated(m_currentsValue[0])) {
            if (!checkCalibrationValue(m_currentsValue[0], scpiErr)) {
                if (uiErr) {
                    if (scpiErr == SCPI_ERROR_TOO_FEW_CAL_POINTS) {
                        *uiErr = hasSupportForCurrentDualRange() ? SCPI_ERROR_CALIBRATION_TOO_FEW_CURRENT_H_CAL_POINTS : SCPI_ERROR_CALIBRATION_TOO_FEW_CURRENT_CAL_POINTS;
                    } else {
                        *uiErr = hasSupportForCurrentDualRange() ? SCPI_ERROR_CALIBRATION_INVALID_CURRENT_H_CAL_DATA : SCPI_ERROR_CALIBRATION_INVALID_CURRENT_CAL_DATA;
                    }
                }
                return false;
            }
            valueCalibrated = true;
        }
    }

    if (hasSupportForCurrentDualRange()) {
        if (isCalibrated(m_currentsValue[1])) {
            if (!checkCalibrationValue(m_currentsValue[1], scpiErr)) {
                if (uiErr) {
                    if (scpiErr == SCPI_ERROR_TOO_FEW_CAL_POINTS) {
                        *uiErr = SCPI_ERROR_CALIBRATION_TOO_FEW_CURRENT_L_CAL_POINTS;
                    } else {
                        *uiErr = SCPI_ERROR_CALIBRATION_INVALID_CURRENT_L_CAL_DATA;
                    }
                }
                return false;
            }
            valueCalibrated = true;
        }
    }

    if (!valueCalibrated) {
        scpiErr = SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
        if (uiErr) {
            *uiErr = SCPI_ERROR_CALIBRATION_NO_CAL_DATA;
        }
        return false;
    }

    if (!isRemarkSet()) {
        scpiErr = SCPI_ERROR_BAD_SEQUENCE_OF_CALIBRATION_COMMANDS;
        if (uiErr) {
            *uiErr = SCPI_ERROR_CALIBRATION_REMARK_NOT_SET;
        }
        return false;
    }

    return true;
}

static bool doSave(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    static bool result;

    result = false;

    if (!isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_SAVE_CHANNEL_CALIBRATION, (slotIndex << 8) | subchannelIndex);
        return result;
    }

    result = persist_conf::saveChannelCalibration(slotAndSubchannelIndex);
    return result;
}

bool CalibrationEditor::save() {
    CalibrationConfiguration calConf;

    calConf.calibrationDate = datetime::now();

    memset(&calConf.calibrationRemark, 0, sizeof(calConf.calibrationRemark));
    stringCopy(calConf.calibrationRemark, sizeof(calConf.calibrationRemark), m_remark);

    if (isCalibrated(m_voltageValue)) {
        memcpy(&calConf.u, &m_voltageValue.configuration, sizeof(CalibrationValueConfiguration));
    }

    if (isCalibrated(m_currentsValue[0])) {
        memcpy(&calConf.i[0], &m_currentsValue[0].configuration, sizeof(CalibrationValueConfiguration));
    }

    if (hasSupportForCurrentDualRange() && isCalibrated(m_currentsValue[1])) {
        memcpy(&calConf.i[1], &m_currentsValue[1].configuration, sizeof(CalibrationValueConfiguration));
    }

    if (!channel_dispatcher::setCalibrationConfiguration(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex}, calConf, nullptr)) {
        return false;
    }

    return doSave(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex});
}

////////////////////////////////////////////////////////////////////////////////

void CalibrationViewer::start(SlotAndSubchannelIndex slotAndSubchannelIndex) {
    int slotIndex = slotAndSubchannelIndex.slotIndex;
    int subchannelIndex = slotAndSubchannelIndex.subchannelIndex;
    slotAndSubchannelIndex.slotIndex = slotIndex;
    slotAndSubchannelIndex.subchannelIndex = subchannelIndex;

    channel_dispatcher::initChannelCalibration(SlotAndSubchannelIndex{slotAndSubchannelIndex.slotIndex, slotAndSubchannelIndex.subchannelIndex});
}

////////////////////////////////////////////////////////////////////////////////

bool clear(SlotAndSubchannelIndex slotAndSubchannelIndex, int *err) {
    CalibrationConfiguration calConf;
    clearCalibrationConf(&calConf);

    if (channel_dispatcher::isPowerChannel(slotAndSubchannelIndex)) {
        channel_dispatcher::calibrationEnable(slotAndSubchannelIndex, false);
    } else {
        channel_dispatcher::enableVoltageCalibration(slotAndSubchannelIndex, false);
        channel_dispatcher::enableCurrentCalibration(slotAndSubchannelIndex, false);
    }

    if (!channel_dispatcher::setCalibrationConfiguration(slotAndSubchannelIndex, calConf, err)) {
        return false;
    }

    if (!doSave(slotAndSubchannelIndex)) {
        if (err) {
            *err = SCPI_ERROR_EXECUTION_ERROR;
        }
        return false;
    }

    return true;
}

void clearCalibrationConf(CalibrationConfiguration *calConf) {
    calConf->u.numPoints = 0;
    calConf->i[0].numPoints = 0;
    calConf->i[1].numPoints = 0;
    
    calConf->calibrationDate = 0;
    stringCopy(calConf->calibrationRemark, sizeof(calConf->calibrationRemark), CALIBRATION_REMARK_INIT);
}

float remapValue(float value, CalibrationValueConfiguration &cal) {
    unsigned i;
    unsigned j;

    if (cal.numPoints == 2) {
        i = 0;
        j = 1;
    } else {
        for (j = 1; j < cal.numPoints - 1 && value > cal.points[j].value; j++) {
        }
        i = j - 1;
    }

    if (cal.points[i].value == cal.points[j].value) {
    	return value;
    }

    return remap(value,
        cal.points[i].value,
        cal.points[i].dac,
        cal.points[j].value,
        cal.points[j].dac);
}

bool onHighPriorityThreadMessage(uint8_t type, uint32_t param) {
    if (type == PSU_MESSAGE_CALIBRATION_START) {
        int slotIndex = param >> 8;
        int subchannelIndex = param & 0xFF;
        g_editor.start(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    } else if (type == PSU_MESSAGE_CALIBRATION_SELECT_CURRENT_RANGE) {
        g_editor.selectCurrentRange((int8_t)param);
    } else if (type == PSU_MESSAGE_SAVE_CHANNEL_CALIBRATION) {
        int slotIndex = param >> 8;
        int subchannelIndex = param & 0xFF;
        doSave(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    } else if (type == PSU_MESSAGE_CALIBRATION_STOP) {
        g_editor.stop();
    } else {
        // not handled
        return false;
    }

    // handled
    return true;
}

} // namespace calibration
} // namespace psu
} // namespace eez
