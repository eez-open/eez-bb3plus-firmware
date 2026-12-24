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

#include <eez/core/assets.h>

#include <bb3-protocol.h>

// The metadata of a module, in its assets (written by EEZ Studio). The members
// have the sizes of the assets layout, so the values of the bb3-protocol.h enums
// are stored in integers.

namespace eez {
namespace modules {

// The longest module field name, without the ending zero: EEZ Studio checks
// it, and the profiles keep the names of this length. A field of a field
// group is named by its path, e.g. funcgen[11].phase_shift.
static constexpr size_t MODULE_FIELD_NAME_MAX_LENGTH = 99;

// productFields of a field that is not a product
static constexpr uint16_t MODULE_FIELD_NO_PRODUCT = 0xFFFF;

struct ModuleFieldMetadata {
    uint16_t valueType; // bb3_field_type_t
    // BB3_FIELD_FLAG_PERSISTENT (saved in the profile), BB3_FIELD_FLAG_SAMPLED
    // (the module streams the field samples, see module-field-stream.h),
    // BB3_FIELD_FLAG_TRACE (the module sends traces of it, see
    // module-traces.h), BB3_FIELD_FLAG_SET_VALUE (its changes are in the
    // history) and the coupling flags
    uint8_t flags;
    // the module channel index of a sampled field, a product field or a field
    // with a tracking role
    uint8_t channel;
    uint32_t offset;
    uint32_t size;
    AssetsPtr<const char> name;
    // the name of a sampled or product field in BB3+ and in its views ("U",
    // "AIN1", "DIN"), empty for the other fields; unique among these fields of
    // the module channel (with the bit numbers of a bit field: "DIN1")
    AssetsPtr<const char> label;
    uint16_t unit; // eez Unit (UNIT_UNKNOWN if not set) of the float field
    // what the field is for a power channel in a tracking group (bb3_tracking_role_t, tracking.h)
    uint8_t trackingRole;
    // the number of bits of a sampled bit field (1 - 8, bit 0 is the first), 0 for the other fields
    uint8_t bits;
    // samples per second, the module can stream the sampled field up to this
    // rate (0 if not sampled)
    float maxSampleRate;
    // the smallest step of a float field in its unit (0 if not set): its values
    // are shown with the decimals of it (FLOAT_OPTIONS_FIXED_DECIMALS), the
    // default of the widgets without a precision (see getValueInUnit)
    float resolution;
    // the color of a sampled, product or trace field: a color index of the
    // module assets (as their widgets have it, see getThemeColorRGBA),
    // TRANSPARENT_COLOR_INDEX for the other fields
    uint16_t color;
    // the number of points of a trace field (2 - BB3_TRACE_MAX_POINTS), 0 for the other fields
    uint16_t tracePoints;
    // a float field that is the product of two sampled fields of the module
    // (e.g. the power): their indexes. The history computes it from all the
    // readings of the two. MODULE_FIELD_NO_PRODUCT for the other fields.
    uint16_t productFields[2];

    bool isProduct() const {
        return productFields[0] != MODULE_FIELD_NO_PRODUCT && productFields[1] != MODULE_FIELD_NO_PRODUCT;
    }
};

// A rule of the detail of the history (history/rule.h) of the module, used
// until the user changes it.
struct HistoryRuleMetadata {
    AssetsPtr<const char> name;
    AssetsPtr<const char> fields; // the names, separated by commas
    AssetsPtr<const char> condition;
    float period; // seconds
    float before;
    float after;
    float keep;
};

////////////////////////////////////////////////////////////////////////////////
// SCPI commands forwarded to the module, see "SCPI transport" in
// docs/module_protocol.md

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
    // Sync is sent to the target modules after the command is executed
    SCPI_COMMAND_FLAG_APPLY_ON_SYNC = 1 << 1,
    // sent to all the power channels of the tracking group of the addressed
    // channel (tracking.h)
    SCPI_COMMAND_FLAG_TRACKING_GROUP = 1 << 2,
    // refused for a power channel in a tracking group (313)
    SCPI_COMMAND_FLAG_TRACKING_REFUSED = 1 << 3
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
    uint16_t wireTypeMask; // bit per BB3_SCPI_WIRE_TYPE_..., more than one bit: any of them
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
    uint8_t kind; // bb3_scpi_addressing_t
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

// The version of the module interface this BB3+ knows: the layout of the
// metadata and of the assets, and the records of the frames
// (BB3_MODULE_METADATA_VERSION in EEZ Studio). Changed when one of them
// changes.
static const uint16_t MODULE_METADATA_VERSION = 10;

// The native action index of module action 0 in the module assets
// (BB3_MODULE_ACTION_INDEX_FIRST in EEZ Studio). A module flow calls a module
// action (a native action of the module project, run by the module firmware)
// with it, and a native action of BB3+ (from the master project) with its id,
// which is smaller.
static const int MODULE_ACTION_INDEX_FIRST = 0x4000;

struct Metadata {
    uint16_t version; // MODULE_METADATA_VERSION
    uint16_t moduleType;
    uint16_t moduleRevision;
    uint16_t firmwareVersion;
    AssetsPtr<const char> moduleName;
    AssetsPtr<const char> moduleBrand;
    ListOfAssetsPtr<ModuleFieldMetadata> moduleFields;
    uint32_t scpiMaxMessageSize;
    ListOfAssetsPtr<ScpiCommandMetadata> scpiCommands; // index is command id on the wire
    ListOfAssetsPtr<ScpiEnumMetadata> scpiEnums;
    // names of the pages, index is page id - 1 (empty for a page without
    // name)
    ListOfAssetsPtr<const char> pageNames;
    // name of the module field with the seconds per value of the YT history
    // (e.g. ch_yt_view_rate), empty if none
    AssetsPtr<const char> ytRateField;
    // the coupling types the module supports (BB3_COUPLING_FLAG_...)
    uint32_t couplingFlags;
    // the names of the module actions, index is the action id
    // (BB3_RECORD_TAG_ACTION)
    ListOfAssetsPtr<const char> actionNames;
    ListOfAssetsPtr<HistoryRuleMetadata> historyRules;
};

// the metadata in the assets of a module
inline Metadata *getMetadata(Assets *assets) {
    return (Metadata *)(void *)assets->metadata;
}

} // namespace modules
} // namespace eez
