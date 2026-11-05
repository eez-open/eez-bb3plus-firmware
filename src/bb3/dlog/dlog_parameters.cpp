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

#include <eez/conf-internal.h>

#include <stdio.h>
#include <string.h>

#include <eez/core/util.h>

#include <bb3/dlog/dlog_parameters.h>
#include <bb3/coupling/coupling.h>
#include <bb3/scpi/scpi.h>

#include <eez/gui/gui.h>

namespace eez {
namespace dlog_record {

////////////////////////////////////////////////////////////////////////////////
// What can be logged

modules::FieldStream *getItemStream(const DlogItem &item) {
    if (item.slotIndex >= NUM_SLOTS || coupling::isFollower(item.slotIndex)) {
        return nullptr;
    }
    auto module = modules::getModule(item.slotIndex);
    if (!module || !module->isStarted()) {
        return nullptr;
    }
    auto stream = module->fieldStreams.findStream(item.fieldIndex);
    if (!stream) {
        return nullptr;
    }
    if (item.bit == DlogItem::BIT_NONE ? stream->numBits != 0 : item.bit >= stream->numBits) {
        return nullptr;
    }
    return stream;
}

// The streams of the module in the slot, nullptr if nothing can be logged in
// it.
static modules::FieldStreams *getSlotStreams(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= NUM_SLOTS || coupling::isFollower(slotIndex)) {
        return nullptr;
    }
    auto module = modules::getModule(slotIndex);
    return module && module->isStarted() ? &module->fieldStreams : nullptr;
}

int getNumLoggableItems(ChannelAddress channelAddress) {
    auto fieldStreams = getSlotStreams(channelAddress.slotIndex);
    if (!fieldStreams) {
        return 0;
    }
    int count = 0;
    for (unsigned i = 0; i < fieldStreams->numStreams; i++) {
        auto &stream = fieldStreams->streams[i];
        if (stream.channelIndex == channelAddress.channelIndex) {
            count += stream.numBits > 0 ? stream.numBits : 1;
        }
    }
    return count;
}

bool getLoggableItem(ChannelAddress channelAddress, int index, DlogItem &item) {
    auto fieldStreams = getSlotStreams(channelAddress.slotIndex);
    if (!fieldStreams || index < 0) {
        return false;
    }
    for (unsigned i = 0; i < fieldStreams->numStreams; i++) {
        auto &stream = fieldStreams->streams[i];
        if (stream.channelIndex != channelAddress.channelIndex) {
            continue;
        }
        int numItems = stream.numBits > 0 ? stream.numBits : 1;
        if (index < numItems) {
            item.slotIndex = channelAddress.slotIndex;
            item.fieldIndex = stream.fieldIndex;
            item.bit = stream.numBits > 0 ? (uint8_t)index : DlogItem::BIT_NONE;
            return true;
        }
        index -= numItems;
    }
    return false;
}

bool findLoggableItem(ChannelAddress channelAddress, const char *label, DlogItem &item) {
    int numItems = getNumLoggableItems(channelAddress);
    for (int i = 0; i < numItems; i++) {
        if (getLoggableItem(channelAddress, i, item)) {
            char itemLabel[ITEM_LABEL_SIZE];
            getItemLabel(item, itemLabel, sizeof(itemLabel));
            if (*itemLabel && strcicmp(itemLabel, label) == 0) {
                return true;
            }
        }
    }
    return false;
}

void getItemLabel(const DlogItem &item, char *text, size_t size) {
    auto stream = getItemStream(item);
    if (!stream) {
        *text = 0;
    } else if (item.bit == DlogItem::BIT_NONE) {
        stringCopy(text, size, stream->label);
    } else {
        snprintf(text, size, "%s%d", stream->label, item.bit + 1);
    }
}

bool getItemChannel(const DlogItem &item, ChannelAddress &channelAddress) {
    auto stream = getItemStream(item);
    if (!stream) {
        return false;
    }
    channelAddress = ChannelAddress(item.slotIndex, stream->channelIndex);
    return true;
}

float getMinPeriod() {
    float minPeriod = PERIOD_MIN;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        auto module = modules::getModule(slotIndex);
        float rate = module ? module->fieldStreams.getMaxSampleRate() : 0;
        if (rate > 0 && 1.0f / rate < minPeriod) {
            minPeriod = 1.0f / rate;
        }
    }
    return minPeriod;
}

int checkDlogParameters(const Parameters &parameters, bool doNotCheckFilePath, bool forTraceUsage) {
    if (forTraceUsage) {
        if (parameters.xAxis.step <= 0) {
            // TODO replace with more specific error
            return SCPI_ERROR_EXECUTION_ERROR;
        }

        if (parameters.xAxis.range.min >= parameters.xAxis.range.max) {
            return SCPI_ERROR_DATA_OUT_OF_RANGE;
        }

        if (parameters.numYAxes == 0) {
            // TODO replace with more specific error
            return SCPI_ERROR_EXECUTION_ERROR;
        }

        for (int i = 0; i < parameters.numYAxes; i++) {
            if (parameters.yAxes[i].range.min >= parameters.yAxes[i].range.max) {
                return SCPI_ERROR_DATA_OUT_OF_RANGE;
            }
        }
    } else {
        if (parameters.numDlogItems == 0) {
            // TODO replace with more specific error
            return SCPI_ERROR_EXECUTION_ERROR;
        }
    }

    if (!doNotCheckFilePath) {
        if (!parameters.filePath[0]) {
            // TODO replace with more specific error
            return SCPI_ERROR_EXECUTION_ERROR;
        }
    }

    return SCPI_ERROR_NO_ERROR;
}

////////////////////////////////////////////////////////////////////////////////
// The columns

int Parameters::findDlogItem(const DlogItem &item) const {
    for (int i = 0; i < numDlogItems; i++) {
        if (dlogItems[i] == item) {
            return i;
        }
    }
    return -1;
}

int Parameters::setDlogItem(int index, const DlogItem &item) {
    int existing = findDlogItem(item);
    if (existing != -1 && existing != index) {
        return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }

    if (index < 0 || index > numDlogItems || index >= MAX_NUM_OF_Y_AXES) {
        return SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE;
    }

    dlogItems[index] = item;
    if (index == numDlogItems) {
        numDlogItems++;
    }

    eez::gui::refreshScreen();

    return SCPI_ERROR_NO_ERROR;
}

void Parameters::deleteDlogItem(int index) {
    if (index < 0 || index >= numDlogItems) {
        return;
    }

    for (int i = index + 1; i < numDlogItems; i++) {
        dlogItems[i - 1] = dlogItems[i];
    }

    numDlogItems--;

    dlogItems[numDlogItems] = DlogItem{};

    eez::gui::refreshScreen();
}

void Parameters::clearDlogItems() {
    for (int i = 0; i < MAX_NUM_OF_Y_AXES; i++) {
        dlogItems[i] = DlogItem{};
    }
    numDlogItems = 0;

    eez::gui::refreshScreen();
}

void Parameters::toggleDlogItem(const DlogItem &item) {
    int index = findDlogItem(item);
    if (index != -1) {
        deleteDlogItem(index);
    } else if (numDlogItems < MAX_NUM_OF_Y_AXES) {
        setDlogItem(numDlogItems, item);
    }
}

} // namespace dlog_record
} // namespace eez
