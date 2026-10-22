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

#include <string.h>

#include <vector>

#include <eez/conf-internal.h>
#include <eez/core/util.h>

#include <scpi/scpi.h>

#include <bb3/system.h>
#include <bb3/firmware.h>
#include <bb3/list/list_program.h>
#include <bb3/list/list_feeder.h>
#include <bb3/power_channels.h>

#include <bb3/module/module.h>
#include <bb3/module/module-scpi-client.h>

namespace eez {
namespace list {

using namespace modules;

// bytes of one step in LIST:BUFFer:DATA: f32 voltage, current and dwell
static const uint32_t STEP_SIZE = 3 * sizeof(float);

// bytes of the LIST:BUFFer:DATA request besides the steps (the request
// header, the step index and the block header), with a margin
static const uint32_t DATA_REQUEST_OVERHEAD = 32;

void ListFeeder::getStep(uint32_t step, float &u, float &i, float &dwell) {
    uint16_t voltageListLength, currentListLength, dwellListLength;
    float *voltageList = list::getVoltageList(powerChannelIndex, &voltageListLength);
    float *currentList = list::getCurrentList(powerChannelIndex, &currentListLength);
    float *dwellList = list::getDwellList(powerChannelIndex, &dwellListLength);

    // step k is the point k % (longest list length), a shorter list repeats
    uint32_t point = step % numSteps;
    u = voltageList[point % voltageListLength] * uScale;
    i = currentList[point % currentListLength] * iScale;
    dwell = dwellList[point % dwellListLength];
}

int ListFeeder::sendSteps(uint32_t count) {
    if (totalSteps != 0 && nextStep + count > totalSteps) {
        count = totalSteps - nextStep;
    }
    if (count == 0) {
        return 0;
    }

    std::vector<uint8_t> data(count * STEP_SIZE);
    for (uint32_t j = 0; j < count; j++) {
        float step[3];
        getStep(nextStep + j, step[0], step[1], step[2]);
        memcpy(data.data() + j * STEP_SIZE, step, STEP_SIZE);
    }

    ScpiClient scpi(channelAddress);
    int err = scpi.command("LIST:BUFF:DATA", { (int)nextStep, ScpiArg::block(data.data(), (uint32_t)data.size()) });
    if (err) {
        return err;
    }

    nextStep += count;
    return 0;
}

int ListFeeder::start(ChannelAddress channelAddress_, int listPowerChannelIndex, float uScale_, float iScale_) {
    std::lock_guard<std::mutex> lock(mutex);

    channelAddress = channelAddress_;
    powerChannelIndex = listPowerChannelIndex;
    uScale = uScale_;
    iScale = iScale_;

    uint16_t voltageListLength, currentListLength, dwellListLength;
    float *currentList = list::getCurrentList(powerChannelIndex, &currentListLength);
    float *dwellList = list::getDwellList(powerChannelIndex, &dwellListLength);
    list::getVoltageList(powerChannelIndex, &voltageListLength);
    if (voltageListLength == 0 || currentListLength == 0 || dwellListLength == 0) {
        return SCPI_ERROR_LIST_IS_EMPTY;
    }

    numSteps = MAX(MAX(voltageListLength, currentListLength), dwellListLength);
    uint16_t count = list::getListCount(powerChannelIndex);
    totalSteps = count == 0 ? 0 : count * numSteps;

    ScpiClient scpi(channelAddress);

    // the module buffer and the time to refill it
    ScpiResult capability;
    uint32_t startTime = millis();
    int err = scpi.query("LIST:BUFF:CAP?", capability);
    uint32_t roundTripTime = millis() - startTime;
    if (err) {
        return err;
    }
    int size;
    float minDwell, maxDwell;
    if (!capability.getInt(0, size) || !capability.getNumber(1, minDwell) || !capability.getNumber(2, maxDwell) || size <= 0) {
        return SCPI_ERROR_HARDWARE_ERROR;
    }
    bufferSize = (uint32_t)size;

    Module *module = getModule(channelAddress.slotIndex);
    uint32_t maxMessageSize = module ? module->scpiTransport.maxMessageSize : 0;
    maxStepsPerChunk = maxMessageSize > DATA_REQUEST_OVERHEAD ? (maxMessageSize - DATA_REQUEST_OVERHEAD) / STEP_SIZE : 1;
    if (maxStepsPerChunk > bufferSize) {
        maxStepsPerChunk = bufferSize;
    }

    // all the steps of one pass fit in the buffer: the module loops over them
    cyclic = numSteps <= bufferSize;

    // the shortest dwell the module can be fed with, BB3+ keeps the steps
    // queued for SAFETY_FACTOR x (poll period + round trip time)
    float minFeedDwell = cyclic ? 0 : SAFETY_FACTOR * (POLL_PERIOD_MS + roundTripTime) / 1000.0f / bufferSize;

    float maxCurrent = 0;
    for (uint16_t j = 0; j < currentListLength; j++) {
        if (j == 0 || currentList[j] > maxCurrent) {
            maxCurrent = currentList[j];
        }
    }
    maxCurrent *= iScale;

    for (uint16_t j = 0; j < dwellListLength; j++) {
        if (dwellList[j] < minDwell || dwellList[j] > maxDwell || dwellList[j] < minFeedDwell) {
            return SCPI_ERROR_CANNOT_SET_LIST_VALUE;
        }
    }

    float firstU, firstI, lastU, lastI, dwell;
    getStep(0, firstU, firstI, dwell);
    getStep(numSteps - 1, lastU, lastI, dwell);

    if (cyclic) {
        err = scpi.command("LIST:BUFF:DEF", { (int)totalSteps, maxCurrent, firstU, firstI, lastU, lastI, (int)numSteps });
    } else {
        err = scpi.command("LIST:BUFF:DEF", { (int)totalSteps, maxCurrent, firstU, firstI, lastU, lastI });
    }
    if (err) {
        return err;
    }

    // fill the buffer (all the steps if cyclic)
    nextStep = 0;
    uint32_t fill = cyclic ? numSteps : bufferSize;
    if (totalSteps != 0 && fill > totalSteps) {
        fill = totalSteps;
    }
    while (nextStep < fill) {
        err = sendSteps(MIN(maxStepsPerChunk, fill - nextStep));
        if (err) {
            return err;
        }
    }

    active = !cyclic;
    return 0;
}

void ListFeeder::stop() {
    active = false;
}

void ListFeeder::tick() {
    if (!active) {
        return;
    }

    std::lock_guard<std::mutex> lock(mutex);

    if (totalSteps != 0 && nextStep >= totalSteps) {
        // all the steps are sent
        active = false;
        return;
    }

    ScpiClient scpi(channelAddress);
    ScpiResult state;
    if (scpi.query("LIST:BUFF:STAT?", state)) {
        return;
    }

    int step, nextNeeded, free;
    bool underrun;
    if (!state.getInt(0, step) || !state.getInt(1, nextNeeded) || !state.getInt(2, free) || !state.getBool(3, underrun)) {
        return;
    }

    if (underrun) {
        // the module stopped the run (exit condition, QUES bit, event)
        active = false;
        return;
    }

    // the module takes the steps from nextNeeded, the ones sent and not
    // taken (e.g. it had no room) are sent again
    if ((uint32_t)nextNeeded < nextStep) {
        nextStep = (uint32_t)nextNeeded;
    }
    if (free > 0) {
        sendSteps(MIN((uint32_t)free, maxStepsPerChunk));
    }
}

} // namespace list
} // namespace eez
