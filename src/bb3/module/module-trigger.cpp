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

#include <scpi/scpi.h>

#include <bb3-protocol.h>

#include <bb3/coupling/coupling.h>
#include <bb3/power_channels.h>

#include "module.h"
#include "module-scpi-client.h"
#include "module-trigger.h"

namespace eez {
namespace modules {

static const uint32_t SYNC_TIMEOUT_MS = 200;

// Split rails, only one of them waits for the trigger: the power channel of the
// other one, which triggerModules switches together with the start of the run, -1 if
// none, and the output state that the run starts with.
static int g_switchedPowerChannelIndex;
static bool g_isSwitchedOn;

static void initiateSplitRails() {
    g_switchedPowerChannelIndex = -1;

    uint32_t channels = coupling::getSplitRailsChannels();
    int armedPowerChannelIndex = -1;
    int otherPowerChannelIndex = -1;
    for (int i = 0; i < CH_NUM; i++) {
        if (channels & (1u << i)) {
            Module *module = getModule(power_channels::getChannelAddress(i).slotIndex);
            if (module && module->client.triggerArmed) {
                armedPowerChannelIndex = i;
            } else {
                otherPowerChannelIndex = i;
            }
        }
    }

    int isOn;
    if (armedPowerChannelIndex >= 0 && otherPowerChannelIndex >= 0 &&
        !ScpiClient(power_channels::getChannelAddress(armedPowerChannelIndex)).queryInt("OUTP:TRIG?", isOn)) {
        g_switchedPowerChannelIndex = otherPowerChannelIndex;
        g_isSwitchedOn = isOn != 0;
    }
}

int initiateModules(bool &armed, int &errorPowerChannelIndex) {
    armed = false;

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        if (!module || !module->client.isConnected()) {
            continue;
        }

        ModuleClient &client = module->client;
        client.pollTrigger = false;
        client.triggerArmed = false;
        power_channels::stopLists(slotIndex);

        ScpiClient scpi(slotIndex);
        int err = scpi.command(BB3_RUNTIME_COMMAND_INITIATE);
        if (!err) {
            err = power_channels::startLists(slotIndex, errorPowerChannelIndex);
        }
        if (err) {
            abortModules();
            // the INIT of the module failed: its (first) power channel
            if (errorPowerChannelIndex == -1) {
                errorPowerChannelIndex = power_channels::getFirstPowerChannelIndex(slotIndex);
            }
            return err;
        }

        int state;
        if (!scpi.queryInt(BB3_RUNTIME_COMMAND_TRIGGER_STATE, state) && state == BB3_TRIGGER_STATE_INITIATED) {
            client.triggerState = (bb3_trigger_state_t)state;
            client.triggerArmed = true;
            armed = true;
        }
    }

    initiateSplitRails();

    return 0;
}

void triggerModules() {
    // until the pulse only one output of split rails can be switched
    auto splitRailsLock = coupling::lockSplitRails();

    // one sync for all of them, they start at its pulse (*TRG is "apply
    // on sync", the group joins them)
    beginSyncGroup();
    bool slots[NUM_SLOTS] = {};

    if (g_switchedPowerChannelIndex >= 0 && (coupling::getSplitRailsChannels() & (1u << g_switchedPowerChannelIndex))) {
        ChannelAddress channelAddress = power_channels::getChannelAddress(g_switchedPowerChannelIndex);
        ScpiClient(channelAddress).command("OUTP", { g_isSwitchedOn });
        slots[channelAddress.slotIndex] = true;
    }

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        if (!module || !module->client.triggerArmed) {
            continue;
        }

        ModuleClient &client = module->client;
        client.triggerArmed = false;
        if (ScpiClient(slotIndex).command(BB3_RUNTIME_COMMAND_TRG)) {
            continue;
        }
        slots[slotIndex] = true;

        power_channels::runLists(slotIndex);
        client.pollTrigger = true;
    }

    endSyncGroup(slots);

    // the outputs started when this returns
    waitSync(slots, SYNC_TIMEOUT_MS);
}

void abortModules() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        if (!module) {
            continue;
        }

        ModuleClient &client = module->client;
        client.pollTrigger = false;
        client.triggerArmed = false;
        power_channels::stopLists(slotIndex);

        if (client.isConnected()) {
            ScpiClient(slotIndex).command(BB3_RUNTIME_COMMAND_ABORT);
        }
    }
}

bool areModulesFinished() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        if (module && module->client.pollTrigger && module->client.triggerState != BB3_TRIGGER_STATE_FINISHED) {
            return false;
        }
    }
    return true;
}

} // namespace modules
} // namespace eez
