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

#include <string>

#include <bb3/firmware.h>
#include <bb3/dlog/dlog_file.h>
#include <bb3/module/module.h>
#include <bb3/trigger.h>

namespace eez {
namespace dlog_record {

// the period can be shorter if a module samples faster, see getMinPeriod
static const float PERIOD_MIN = 1 / 128000.0f;
static const float PERIOD_MAX = 120.0f;
static const float PERIOD_DEFAULT = 0.02f;

static const float DURATION_MIN = 1.0f;
static const float DURATION_MAX = 86400000.0f;
static const float DURATION_DEFAULT = 60.0f;

// the time before the trigger, only of a recording of the field history
static const float BEFORE_MIN = 0;
static const float BEFORE_MAX = 60.0f;
static const float BEFORE_DEFAULT = 0;

static const size_t MAX_NAME_LENGTH = 128;

// What a column logs: a sampled field of the module in the slot, one bit of a
// sampled bit field, or the product of two sampled fields (the power).
struct DlogItem {
    // the whole field
    static const uint8_t BIT_NONE = 0xFF;
    // slotIndex of the fields of BB3+ itself (bb3_fields.h, the push port slot
    // 0), also in a ChannelAddress (its channel 0 has them): SCPI (@0)
    static const uint8_t SLOT_BB3 = 0xFF;

    uint8_t slotIndex;
    // the bit of a bit field (0 is the first pin), BIT_NONE for the other
    // fields
    uint8_t bit;
    uint16_t fieldIndex;

    bool operator==(const DlogItem &other) const {
        return slotIndex == other.slotIndex && bit == other.bit && fieldIndex == other.fieldIndex;
    }
};

// the item labels: at most 10 characters (with the bit number)
static const size_t ITEM_LABEL_SIZE = 16;

struct Parameters : public dlog_file::Parameters {
	char filePath[MAX_PATH_LENGTH + 1] = { 0 };

    // only of a recording of the field history
    char name[MAX_NAME_LENGTH + 1] = { 0 };
    float before = BEFORE_DEFAULT;

    // the columns, in order
    DlogItem dlogItems[MAX_NUM_OF_Y_AXES];
    int numDlogItems = 0;

    trigger::Source triggerSource = trigger::SOURCE_IMMEDIATE;

    // the index of the item in the list, -1 if it is not in it
    int findDlogItem(const DlogItem &item) const;

    // Item index (0 .. numDlogItems): replaces it or, at numDlogItems, appends
    // it. Returns SCPI_ERROR_NO_ERROR, or SCPI_ERROR_ILLEGAL_PARAMETER_VALUE if
    // the item is already another item of the list.
    int setDlogItem(int index, const DlogItem &item);
    // Removes item index, the later items move up.
    void deleteDlogItem(int index);
    void clearDlogItems();

    // The dlog parameters page: appends the item, or removes it if it is in
    // the list. The list is full: nothing is appended.
    void toggleDlogItem(const DlogItem &item);
};

// False if the item can't be logged: the module is not started, the field is
// not sampled or a product (or not a bit field for a bit item), or the slot is
// the follower of a coupling (the leader logs the coupled channel).
bool canLogItem(const DlogItem &item);

// What can be logged on a channel: every sampled field of the module channel
// (of BB3+ itself on the channel 0 of DlogItem::SLOT_BB3), a bit field gives
// an item per bit, then the product fields. In the order of the fields.
int getNumLoggableItems(ChannelAddress channelAddress);
bool getLoggableItem(ChannelAddress channelAddress, int index, DlogItem &item);
// The item of the channel with the label (compared without case), false if
// there is none.
bool findLoggableItem(ChannelAddress channelAddress, const char *label, DlogItem &item);

// The number of the pin of a bit (0 is the first) of a bit field of the slot (DlogItem::SLOT_BB3: of
// BB3+ itself).
int getPinNumber(int slotIndex, uint16_t fieldIndex, int bit);
// The label of the item: the label of its field, with the number of the pin
// for a bit item ("U", "AIN1", "DIN3"). Empty if the item can't be logged.
void getItemLabel(const DlogItem &item, char *text, size_t size);
// The parts of the name and the colors of the column of the item
// (FIELD_ID_Y_MODULE .. FIELD_ID_Y_CHANNEL_COLOR of dlog_file.h): the names the
// slot, the channel and the pin have now. A column of BB3+ itself has no slot.
// The channel is the module channel of the field, the color is the one of the field
// per theme.
void setYAxisNames(dlog_file::YAxis &yAxis, const DlogItem &item, int channelIndex, const std::string &color);
// The module channel of the item, false if the item can't be logged.
bool getItemChannel(const DlogItem &item, ChannelAddress &channelAddress);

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
