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

#include <stdint.h>

#include <atomic>
#include <mutex>

#include <bb3/module/module.h>

namespace eez {
namespace list {

/// Feeds the steps of the lists of a power channel (kept on BB3+,
/// list_program.h) to the module while the trigger runs, see "Lists" in
/// docs/module_protocol.md: LIST:BUFFer:DEFine and the first steps at INITiate,
/// then LIST:BUFFer:STATe? and :DATA with the steps the module has room for.
/// If all the steps of one pass through the lists fit in the module buffer,
/// they are sent once and the module loops over them (the cyclic length).
/// Driven by power_channels (startLists, runLists, stopLists).
struct ListFeeder {
    // poll period while the list runs
    static const uint32_t POLL_PERIOD_MS = 10;
    // the steps queued in the module, by their dwell time, are at least
    // SAFETY_FACTOR x (POLL_PERIOD_MS + round trip time)
    static const int SAFETY_FACTOR = 3;

    // INITiate, the channel is in the trigger mode LIST: 0 or the SCPI error
    // (e.g. a dwell shorter than the module can be fed)
    // the list of the power channel listPowerChannelIndex, its voltages and
    // currents scaled (the follower of a coupling gets the leader's list
    // halved, coupling.h)
    int start(ChannelAddress channelAddress, int listPowerChannelIndex, float uScale = 1.0f, float iScale = 1.0f);
    void stop();
    bool isActive() { return active; }

    // the module thread, every POLL_PERIOD_MS while the trigger runs
    void tick();

private:
    std::atomic<bool> active{false};
    std::mutex mutex;

    ChannelAddress channelAddress;
    int powerChannelIndex = -1;
    float uScale = 1.0f;
    float iScale = 1.0f;

    // one pass through the lists and all the passes (0: infinite)
    uint32_t numSteps = 0;
    uint32_t totalSteps = 0;
    bool cyclic = false;

    uint32_t bufferSize = 0;
    uint32_t maxStepsPerChunk = 0;
    // first step not sent yet
    uint32_t nextStep = 0;

    void getStep(uint32_t step, float &u, float &i, float &dwell);
    // sends the steps from nextStep, at most count
    int sendSteps(uint32_t count);
};

} // namespace list
} // namespace eez
