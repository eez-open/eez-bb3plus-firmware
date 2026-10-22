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

#include <bb3/dlog/dlog_parameters.h>
#include <bb3/coupling/coupling.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/power_channels.h>
#include <bb3/scpi/scpi.h>

#include <eez/gui/gui.h>

namespace eez {
namespace dlog_record {

////////////////////////////////////////////////////////////////////////////////
// What can be logged

modules::FieldStream *findMeasurementStream(ChannelAddress channelAddress, bb3_measurement_t measurement) {
    // the follower of a coupling: the leader logs the coupled channel
    if (coupling::isFollower(channelAddress.slotIndex)) {
        return nullptr;
    }
    auto module = modules::getModule(channelAddress.slotIndex);
    return module ? module->fieldStreams.findMeasurement(channelAddress.channelIndex, measurement) : nullptr;
}

int getNumResources(ChannelAddress channelAddress) {
    if (power_channels::isPowerChannel(channelAddress)) {
        // U, I and P = U * I
        bool sampled = findMeasurementStream(channelAddress, BB3_MEASUREMENT_VOLTAGE) && findMeasurementStream(channelAddress, BB3_MEASUREMENT_CURRENT);
        return sampled ? 3 : 0;
    }
    if (findMeasurementStream(channelAddress, BB3_MEASUREMENT_DIGITAL)) {
        return modules::NUM_DIGITAL_PINS;
    }
    return findMeasurementStream(channelAddress, BB3_MEASUREMENT_ANALOG) ? 1 : 0;
}

DlogResourceType getResourceType(ChannelAddress channelAddress, int resourceIndex) {
    if (power_channels::isPowerChannel(channelAddress)) {
        static const DlogResourceType RESOURCE_TYPES[] = { DLOG_RESOURCE_TYPE_U, DLOG_RESOURCE_TYPE_I, DLOG_RESOURCE_TYPE_P };
        return RESOURCE_TYPES[resourceIndex];
    }
    if (findMeasurementStream(channelAddress, BB3_MEASUREMENT_DIGITAL)) {
        return (DlogResourceType)(DLOG_RESOURCE_TYPE_DIN0 + resourceIndex);
    }
    auto analogInput = findMeasurementStream(channelAddress, BB3_MEASUREMENT_ANALOG);
    if (analogInput) {
        return analogInput->unit == UNIT_AMPER ? DLOG_RESOURCE_TYPE_I : DLOG_RESOURCE_TYPE_U;
    }
    return DLOG_RESOURCE_TYPE_NONE;
}

const char *getResourceLabel(ChannelAddress channelAddress, int resourceIndex) {
    static char g_label[20];

    int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
    if (powerChannelIndex != -1) {
        static const char *RESOURCE_LABELS[] = { "U", "I", "P" };
        snprintf(g_label, sizeof(g_label), "%s %s", labels_and_colors::getChannelLabelOrDefault(channelAddress), RESOURCE_LABELS[resourceIndex]);
    } else if (findMeasurementStream(channelAddress, BB3_MEASUREMENT_DIGITAL)) {
        snprintf(g_label, sizeof(g_label), "%s %d", labels_and_colors::getChannelLabelOrDefault(channelAddress), resourceIndex + 1);
    } else {
        snprintf(g_label, sizeof(g_label), "%s", labels_and_colors::getChannelLabelOrDefault(channelAddress));
    }
    return g_label;
}

// the resource of the channel with the type, -1 if none
static int findResourceIndex(ChannelAddress channelAddress, DlogResourceType resourceType) {
	int numResources = getNumResources(channelAddress);
	for (int resourceIndex = 0; resourceIndex < numResources; resourceIndex++) {
		if (getResourceType(channelAddress, resourceIndex) == resourceType) {
			return resourceIndex;
		}
	}
	return -1;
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

bool Parameters::isDlogItemAvailable(ChannelAddress channelAddress, int resourceIndex) {
	return isDlogItemEnabled(channelAddress, resourceIndex) || numDlogItems < MAX_NUM_OF_Y_AXES;
}

int Parameters::enableDlogItem(ChannelAddress channelAddress, int resourceIndex, bool enable) {
	int dlogItemIndex;
	bool enabled = findDlogItemIndex(channelAddress, resourceIndex, dlogItemIndex);
	if (enable) {
		if (!enabled) {
			if (numDlogItems == MAX_NUM_OF_Y_AXES) {
				return SCPI_ERROR_TOO_MUCH_DATA;
			}

			if (resourceIndex >= getNumResources(channelAddress)) {
				return SCPI_ERROR_HARDWARE_MISSING;
			}

			for (int i = numDlogItems - 1; i >= dlogItemIndex; i--) {
				dlogItems[i + 1] = dlogItems[i];
			}

			dlogItems[dlogItemIndex].slotIndex = channelAddress.slotIndex;
			dlogItems[dlogItemIndex].channelIndex = channelAddress.channelIndex;
			dlogItems[dlogItemIndex].resourceIndex = resourceIndex;
			dlogItems[dlogItemIndex].resourceType = getResourceType(channelAddress, resourceIndex);

			numDlogItems++;

			eez::gui::refreshScreen();
		}
	} else {
		if (enabled) {
			for (int i = dlogItemIndex + 1; i < numDlogItems; i++) {
				dlogItems[i - 1] = dlogItems[i];
			}

			numDlogItems--;

			dlogItems[numDlogItems] = DlogItem{};

			eez::gui::refreshScreen();
		}
	}

	return SCPI_ERROR_NO_ERROR;
}

int Parameters::enableDlogItem(ChannelAddress channelAddress, DlogResourceType resourceType, bool enable) {
	int resourceIndex = findResourceIndex(channelAddress, resourceType);
	return resourceIndex != -1 ? enableDlogItem(channelAddress, resourceIndex, enable) : SCPI_ERROR_HARDWARE_MISSING;
}

bool Parameters::isDlogItemEnabled(ChannelAddress channelAddress, int resourceIndex) {
	int dlogItemIndex;
	return findDlogItemIndex(channelAddress, resourceIndex, dlogItemIndex);
}

bool Parameters::isDlogItemEnabled(ChannelAddress channelAddress, DlogResourceType resourceType) {
	int resourceIndex = findResourceIndex(channelAddress, resourceType);
	return resourceIndex != -1 && isDlogItemEnabled(channelAddress, resourceIndex);
}

// True if the item is in the list, dlogItemIndex is its index or the index
// where it would be inserted.
bool Parameters::findDlogItemIndex(ChannelAddress channelAddress, int resourceIndex, int &dlogItemIndex) {
    int slotIndex = channelAddress.slotIndex;
    int channelIndex = channelAddress.channelIndex;
	for (dlogItemIndex = 0; dlogItemIndex < numDlogItems; dlogItemIndex++) {
		if (slotIndex < dlogItems[dlogItemIndex].slotIndex) {
			return false;
		}

		if (slotIndex == dlogItems[dlogItemIndex].slotIndex) {
			if (channelIndex < dlogItems[dlogItemIndex].channelIndex) {
				return false;
			}

			if (channelIndex == dlogItems[dlogItemIndex].channelIndex) {
				if (resourceIndex < dlogItems[dlogItemIndex].resourceIndex) {
					return false;
				}

				if (resourceIndex == dlogItems[dlogItemIndex].resourceIndex) {
					return true;
				}
			}
		}
	}
	return false;
}

} // namespace dlog_record
} // namespace eez
