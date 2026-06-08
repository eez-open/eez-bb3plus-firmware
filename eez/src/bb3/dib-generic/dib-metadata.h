/*
 * Copyright (C) 2026-present, Envox d.o.o.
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

#pragma once

#include <eez/core/assets.h>

namespace eez {
namespace dib_generic {

enum DibChannelType {
    DIB_CHANNEL_TYPE_POWER = 0,
    DIB_CHANNEL_TYPE_DIGITAL_INPUT = 1,
    DIB_CHANNEL_TYPE_DIGITAL_OUTPUT = 2,
    DIB_CHANNEL_TYPE_ANALOG_INPUT = 3,
    DIB_CHANNEL_TYPE_ANALOG_OUTPUT = 4,
    DIB_CHANNEL_TYPE_PWM_SOURCE = 5,
    DIB_CHANNEL_TYPE_RELAY = 6,
    DIB_CHANNEL_TYPE_ROUTE = 7,
    DIB_CHANNEL_TYPE_TEMPERATURE = 8,
    DIB_CHANNEL_TYPE_USER = 1000,
};

enum ChannelFeatures {
    CH_FEATURE_VOLT = (1 << 0),
    CH_FEATURE_CURRENT = (1 << 1),
    CH_FEATURE_POWER = (1 << 2),
    CH_FEATURE_OE = (1 << 3),
    CH_FEATURE_RPROG = (1 << 5),
    CH_FEATURE_RPOL = (1 << 6),
    CH_FEATURE_CURRENT_DUAL_RANGE = (1 << 7),
    CH_FEATURE_HW_OVP = (1 << 8),
    CH_FEATURE_COUPLING = (1 << 9),
    CH_FEATURE_DINPUT = (1 << 10),
    CH_FEATURE_DOUTPUT = (1 << 11)
};

enum ChannelProtectionDefaultState {
    OVP_DEFAULT_STATE = 1 << 0,
    OCP_DEFAULT_STATE = 1 << 1,
    OPP_DEFAULT_STATE = 1 << 2
};

struct DibChannelMetadata {
    uint16_t type;
    uint8_t subchannelIndex;
    uint8_t reserved;
};

struct PowerChannelMetadata : public DibChannelMetadata {
    uint32_t FEATURES;

    float U_MIN;
    float U_DEF;
    float U_MAX;
    
    float U_MIN_STEP;
    float U_DEF_STEP;
    float U_MAX_STEP;

    float I_MIN;
    float I_DEF;
    float I_MAX;
    
    float I_MON_MIN;

    float I_MIN_STEP;
    float I_DEF_STEP;
    float I_MAX_STEP;

    ListOfFundamentalType<float> U_CAL_POINTS;
    float U_CAL_I_SET;

    ListOfFundamentalType<float> I_CAL_POINTS;
    float I_CAL_U_SET;

    ListOfFundamentalType<float> I_LOW_RANGE_CAL_POINTS;
    float I_LOW_RANGE_CAL_U_SET;

    uint32_t PROTECTION_DEFAULT_STATE;

    float OVP_MIN_DELAY;
    float OVP_DEFAULT_DELAY;
    float OVP_MAX_DELAY;

    float OCP_MIN_DELAY;
    float OCP_DEFAULT_DELAY;
    float OCP_MAX_DELAY;

    float OPP_MIN_DELAY;
    float OPP_DEFAULT_DELAY;
    float OPP_MAX_DELAY;
    float OPP_MIN_LEVEL;
    float OPP_DEFAULT_LEVEL;

    float PTOT;

    float U_RESOLUTION;
    float U_RESOLUTION_DURING_CALIBRATION;
    float I_RESOLUTION;
    float I_RESOLUTION_DURING_CALIBRATION;
    float I_LOW_RESOLUTION;
    float I_LOW_RESOLUTION_DURING_CALIBRATION;
    float P_RESOLUTION;

    float VOLTAGE_GND_OFFSET;
    float CURRENT_GND_OFFSET;

    float CALIBRATION_DATA_TOLERANCE_PERCENT;

    float CALIBRATION_MID_TOLERANCE_PERCENT;

    uint32_t MON_REFRESH_RATE_MS;

    float U_RAMP_DURATION_MIN_VALUE;

    float OCP_TRIP_LEVEL_PERCENT;
    float OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE;
    float OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE;
};

struct PWMSourceChannelMetadata : public DibChannelMetadata {
    float MIN_FREQUENCY;
    float MAX_FREQUENCY;
};

struct Metadata {
    uint16_t version;
    uint16_t moduleType;
    uint16_t moduleRevision;
    uint16_t firmwareVersion;
    AssetsPtr<const char> moduleName;
    AssetsPtr<const char> moduleBrand;
    ListOfAssetsPtr<DibChannelMetadata> channels;
};

} // namespace dib_generic
} // namespace eez
