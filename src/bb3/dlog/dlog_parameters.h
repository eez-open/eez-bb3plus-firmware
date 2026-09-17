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

// The parameters of a recording: what is logged (the columns), the period,
// the duration, the file and the trigger. Set by SCPI (SENSe:DLOG...) and the
// dlog parameters page, used by dlog_record.

#include <bb3/firmware.h>
#include <bb3/dlog/dlog_file.h>
#include <bb3/module/module.h>
#include <bb3/trigger.h>

namespace eez {

enum DlogResourceType {
    DLOG_RESOURCE_TYPE_NONE,

    DLOG_RESOURCE_TYPE_U,
    DLOG_RESOURCE_TYPE_I,
    DLOG_RESOURCE_TYPE_P,

    DLOG_RESOURCE_TYPE_DIN0,
    DLOG_RESOURCE_TYPE_DIN1,
    DLOG_RESOURCE_TYPE_DIN2,
    DLOG_RESOURCE_TYPE_DIN3,
    DLOG_RESOURCE_TYPE_DIN4,
    DLOG_RESOURCE_TYPE_DIN5,
    DLOG_RESOURCE_TYPE_DIN6,
    DLOG_RESOURCE_TYPE_DIN7,
};

namespace dlog_record {

// the period can be shorter if a module samples faster, see getMinPeriod
static const float PERIOD_MIN = 1 / 128000.0f;
static const float PERIOD_MAX = 120.0f;
static const float PERIOD_DEFAULT = 0.02f;

static const float DURATION_MIN = 1.0f;
static const float DURATION_MAX = 86400000.0f;
static const float DURATION_DEFAULT = 60.0f;

// A logged resource of a channel, a column of the recording.
struct DlogItem {
	uint8_t slotIndex;
	uint8_t channelIndex;
	uint8_t resourceIndex;
	uint8_t resourceType; // DlogResourceType
};

struct Parameters : public dlog_file::Parameters {
	char filePath[MAX_PATH_LENGTH + 1] = { 0 };

    // sorted by slot, module channel and resource index
    DlogItem dlogItems[MAX_NUM_OF_Y_AXES];
    int numDlogItems = 0;

    trigger::Source triggerSource = trigger::SOURCE_IMMEDIATE;

    // The resource can be checked: it is checked already or there is room
    // for one more column.
    bool isDlogItemAvailable(ChannelAddress channelAddress, int resourceIndex);

    // Return SCPI_ERROR_NO_ERROR or the SCPI error.
    int enableDlogItem(ChannelAddress channelAddress, int resourceIndex, bool enable);
    int enableDlogItem(ChannelAddress channelAddress, DlogResourceType resourceType, bool enable);

    bool isDlogItemEnabled(ChannelAddress channelAddress, int resourceIndex);
    bool isDlogItemEnabled(ChannelAddress channelAddress, DlogResourceType resourceType);

private:
    bool findDlogItemIndex(ChannelAddress channelAddress, int resourceIndex, int &dlogItemIndex);
};

// The field sample stream of the measurement of the channel, nullptr if the
// module doesn't sample it.
modules::FieldStream *findMeasurementStream(ChannelAddress channelAddress, bb3_measurement_t measurement);

// What can be logged on a channel: the measurements it has sampled fields for,
// U, I and P of a power channel, the value of an analog input and the pins of
// a digital input.
int getNumResources(ChannelAddress channelAddress);
DlogResourceType getResourceType(ChannelAddress channelAddress, int resourceIndex);
const char *getResourceLabel(ChannelAddress channelAddress, int resourceIndex);

// The shortest period: PERIOD_MIN, or shorter if a module samples a field
// faster (the fastest max sample rate of the field sample streams).
float getMinPeriod();

// SCPI_ERROR_NO_ERROR or the SCPI error why a recording can't start with
// these parameters. forTraceUsage: the recording is logged with
// SENSe:DLOG:TRACe[:DATA] (the columns come from the Y axes), otherwise from
// the dlog items.
int checkDlogParameters(const Parameters &parameters, bool doNotCheckFilePath, bool forTraceUsage);

} // namespace dlog_record
} // namespace eez
