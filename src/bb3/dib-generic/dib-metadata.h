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

    float I_LOW_RANGE_MAX;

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

enum {
    DIB_FIELD_DIRECTION_INPUT,
    DIB_FIELD_DIRECTION_OUTPUT,
    DIB_FIELD_DIRECTION_INPUT_OUTPUT
};

// DibCustomFieldsMetadata flags
enum {
    // saved in the profile
    DIB_FIELD_FLAG_PERSISTENT = 1 << 0,
    // the module streams the field samples (YT history, data logging), see
    // BB3P_FIELD_TAG_FIELD_STREAM and dib-field-stream.h
    DIB_FIELD_FLAG_SAMPLED = 1 << 1
};

struct DibCustomFieldsMetadata {
    uint16_t valueType;
    uint8_t direction;
    uint8_t flags; // DIB_FIELD_FLAG_...
    uint32_t offset;
    uint32_t size;
    AssetsPtr<const char> name;
    uint16_t unit; // eez Unit (UNIT_UNKNOWN if not set) of the float field
    // the channel measurement of a sampled field (BB3P_MEASUREMENT_...) and
    // its module channel index
    uint8_t measurement;
    uint8_t measurementChannel;
    // samples per second, the module can stream the sampled field up to this
    // rate (0 if not sampled)
    float maxSampleRate;
};

////////////////////////////////////////////////////////////////////////////////
// SCPI commands forwarded to the module, see BB3P_FIELD_TAG_SCPI_REQUEST in
// bb3p-dib-module.h

enum {
    SCPI_PARAM_FLAG_OPTIONAL = 1 << 0,
    SCPI_PARAM_FLAG_LIST = 1 << 1,
    // checked against the BB3+ calibration password, not sent to the module
    SCPI_PARAM_FLAG_CALIBRATION_PASSWORD = 1 << 2
};

enum {
    SCPI_RESPONSE_ITEM_FLAG_LIST = 1 << 0
};

enum {
    SCPI_COMMAND_FLAG_QUERY = 1 << 0,
    // DIB SYNC is sent to the target modules after the command is executed
    SCPI_COMMAND_FLAG_APPLY_ON_DIB_SYNC = 1 << 1
};

static const uint16_t SCPI_ENUM_INDEX_NONE = 0xFFFF;

struct ScpiEnumMemberMetadata {
    AssetsPtr<const char> name;
    int32_t value;
};

struct ScpiEnumMetadata {
    ListOfAssetsPtr<ScpiEnumMemberMetadata> members;
};

struct ScpiParamMetadata {
    uint16_t wireTypeMask; // bit per BB3P_SCPI_WIRE_TYPE_..., more than one bit: any of them
    uint16_t flags; // SCPI_PARAM_FLAG_...
    uint16_t unit; // scpi_unit_t
    uint16_t specialMask; // bit per scpi_special_number_t
    uint16_t enumIndex; // index in scpiEnums or SCPI_ENUM_INDEX_NONE
    uint16_t reserved;
};

struct ScpiResponseItemMetadata {
    uint16_t wireTypeMask;
    uint16_t flags; // SCPI_RESPONSE_ITEM_FLAG_...
    uint16_t unit; // scpi_unit_t
    uint16_t enumIndex;
};

struct ScpiAddressingMetadata {
    uint8_t kind; // BB3P_SCPI_ADDRESSING_...
    uint8_t index; // parameter or header suffix index, depends on kind
    uint16_t reserved;
};

struct ScpiCommandMetadata {
    AssetsPtr<const char> pattern; // libscpi pattern, '#' for header suffix
    uint16_t flags; // SCPI_COMMAND_FLAG_...
    uint16_t timeoutMs;
    ScpiAddressingMetadata addressing;
    ListOfAssetsPtr<ScpiParamMetadata> params;
    ListOfAssetsPtr<ScpiResponseItemMetadata> response;
};

////////////////////////////////////////////////////////////////////////////////

struct Metadata {
    uint16_t version;
    uint16_t moduleType;
    uint16_t moduleRevision;
    uint16_t firmwareVersion;
    AssetsPtr<const char> moduleName;
    AssetsPtr<const char> moduleBrand;
    ListOfAssetsPtr<DibChannelMetadata> channels;
    ListOfAssetsPtr<DibCustomFieldsMetadata> customFields;
    uint32_t scpiMaxMessageSize;
    ListOfAssetsPtr<ScpiCommandMetadata> scpiCommands; // index is command id on the wire
    ListOfAssetsPtr<ScpiEnumMetadata> scpiEnums;
    // names of the pages, index is page id - 1 (empty for a page without
    // name)
    ListOfAssetsPtr<const char> pageNames;
    // name of the custom field with the seconds per value of the YT history
    // (e.g. ch_yt_view_rate), empty if none
    AssetsPtr<const char> ytRateField;
};

} // namespace dib_generic
} // namespace eez
