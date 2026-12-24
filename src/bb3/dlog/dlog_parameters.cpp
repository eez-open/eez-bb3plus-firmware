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

#include <mutex>
#include <vector>

#include <eez/core/util.h>

#include <bb3/dlog/dlog_parameters.h>
#include <bb3/bb3_fields.h>
#include <bb3/coupling/coupling.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/scpi/scpi.h>

#include <eez/gui/gui.h>

namespace eez {
namespace dlog_record {

////////////////////////////////////////////////////////////////////////////////
// What can be logged

struct LoggableField {
    uint16_t fieldIndex;
    uint8_t channelIndex;
    // 0: not a bit field
    uint8_t numBits;
    std::string label;

    int getNumItems() const {
        return numBits > 0 ? numBits : 1;
    }
};

// The field streams of the slot (DlogItem::SLOT_BB3: of BB3+ itself), nullptr
// if nothing can be logged in it.
static modules::FieldStreams *getSlotStreams(int slotIndex) {
    if (slotIndex == DlogItem::SLOT_BB3) {
        return bb3_fields::getNumFields() > 0 ? &bb3_fields::getFieldStreams() : nullptr;
    }
    if (slotIndex < 0 || slotIndex >= NUM_SLOTS || coupling::isFollower(slotIndex)) {
        return nullptr;
    }
    auto module = modules::getModule(slotIndex);
    return module && module->isStarted() ? &module->fieldStreams : nullptr;
}

// the sampled fields, then the products
static std::vector<LoggableField> getLoggableFields(int slotIndex) {
    std::vector<LoggableField> fields;
    auto fieldStreams = getSlotStreams(slotIndex);
    if (!fieldStreams) {
        return fields;
    }
    std::lock_guard<std::mutex> lock(fieldStreams->mutex);
    for (unsigned i = 0; i < fieldStreams->numStreams; i++) {
        const auto &stream = fieldStreams->streams[i];
        fields.push_back({ stream.fieldIndex, stream.channelIndex, stream.numBits, stream.label });
    }
    if (!fieldStreams->products.empty()) {
        const modules::Metadata *metadata = modules::getModule(slotIndex)->getMetadata();
        for (const auto &product : fieldStreams->products) {
            if (metadata && product->fieldIndex < metadata->moduleFields.count) {
                const modules::ModuleFieldMetadata *field = metadata->moduleFields[product->fieldIndex];
                const char *label = (const char *)field->label;
                fields.push_back({ product->fieldIndex, field->channel, 0, label ? label : "" });
            }
        }
    }
    return fields;
}

static bool findItemField(const DlogItem &item, LoggableField &itemField) {
    for (const auto &field : getLoggableFields(item.slotIndex)) {
        if (field.fieldIndex == item.fieldIndex) {
            itemField = field;
            return item.bit == DlogItem::BIT_NONE ? field.numBits == 0 : item.bit < field.numBits;
        }
    }
    return false;
}

bool canLogItem(const DlogItem &item) {
    LoggableField field;
    return findItemField(item, field);
}

int getNumLoggableItems(ChannelAddress channelAddress) {
    int count = 0;
    for (const auto &field : getLoggableFields(channelAddress.slotIndex)) {
        if (field.channelIndex == channelAddress.channelIndex) {
            count += field.getNumItems();
        }
    }
    return count;
}

bool getLoggableItem(ChannelAddress channelAddress, int index, DlogItem &item) {
    if (index < 0) {
        return false;
    }
    for (const auto &field : getLoggableFields(channelAddress.slotIndex)) {
        if (field.channelIndex != channelAddress.channelIndex) {
            continue;
        }
        if (index < field.getNumItems()) {
            item.slotIndex = channelAddress.slotIndex;
            item.fieldIndex = field.fieldIndex;
            item.bit = field.numBits > 0 ? (uint8_t)index : DlogItem::BIT_NONE;
            return true;
        }
        index -= field.getNumItems();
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

int getPinNumber(int slotIndex, uint16_t fieldIndex, int bit) {
    return slotIndex == DlogItem::SLOT_BB3 ? bb3_fields::getPinNumber(fieldIndex, bit) : bit + 1;
}

void getItemLabel(const DlogItem &item, char *text, size_t size) {
    LoggableField field;
    if (!findItemField(item, field)) {
        *text = 0;
    } else if (item.bit == DlogItem::BIT_NONE) {
        stringCopy(text, size, field.label.c_str());
    } else {
        snprintf(text, size, "%s%d", field.label.c_str(), getPinNumber(item.slotIndex, item.fieldIndex, item.bit));
    }
}

void setYAxisNames(dlog_file::YAxis &yAxis, const DlogItem &item, int channelIndex, const std::string &color) {
    auto set = [](auto &destination, const char *text) {
        stringCopy(destination, sizeof(destination), text ? text : "");
    };

    int pin = item.bit == DlogItem::BIT_NONE ? 0 : item.bit + 1;
    const char *pinLabel = "";
    yAxis.channel = channelIndex + 1;
    set(yAxis.color, color.c_str());

    if (item.slotIndex == DlogItem::SLOT_BB3) {
        yAxis.slot = 0;
        set(yAxis.module, bb3_fields::getName());
        set(yAxis.slotLabel, bb3_fields::getLabel());
        set(yAxis.channelLabel, bb3_fields::getChannelLabel(channelIndex));
        set(yAxis.channelColor, color.c_str());
        if (pin) {
            pinLabel = bb3_fields::getPinLabel(item.fieldIndex, pin);
        }
    } else {
        ChannelAddress channelAddress(item.slotIndex, channelIndex);
        yAxis.slot = item.slotIndex + 1;
        set(yAxis.module, modules::getModule(item.slotIndex)->moduleName);
        set(yAxis.slotLabel, labels_and_colors::getSlotLabelOrDefault(item.slotIndex));
        set(yAxis.channelLabel, labels_and_colors::getChannelLabelOrDefault(channelAddress));
        set(yAxis.channelColor, labels_and_colors::getChannelColorPerTheme(channelAddress).c_str());
        if (pin && (labels_and_colors::getChannelPinLabel(channelAddress, pin, pinLabel) != 0 || !*pinLabel)) {
            pinLabel = labels_and_colors::getChannelPinDefaultLabel(channelAddress, pin);
        }
    }
    set(yAxis.pinLabel, pinLabel);
}

bool getItemChannel(const DlogItem &item, ChannelAddress &channelAddress) {
    LoggableField field;
    if (!findItemField(item, field)) {
        return false;
    }
    channelAddress = ChannelAddress(item.slotIndex, field.channelIndex);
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
