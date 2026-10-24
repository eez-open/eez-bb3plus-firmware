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

#include <bb3-module.h>

#include <bb3/power_channels.h>

#include "module.h"
#include "module-scpi-client.h"
#include "module-trigger.h"

namespace eez {
namespace modules {

static const uint32_t SYNC_TIMEOUT_MS = 200;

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
        if (!scpi.has("INIT")) {
            continue;
        }

        int err = scpi.command("INIT");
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
        if (!scpi.queryInt("TRIG:STAT?", state) && state == BB3_TRIGGER_STATE_INITIATED) {
            client.triggerState = (bb3_trigger_state_t)state;
            client.triggerArmed = true;
            armed = true;
        }
    }

    return 0;
}

void triggerModules() {
    // one sync for all of them, they start at its pulse (*TRG is "apply
    // on sync", the group joins them)
    beginSyncGroup();
    bool slots[NUM_SLOTS] = {};

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        if (!module || !module->client.triggerArmed) {
            continue;
        }

        ModuleClient &client = module->client;
        client.triggerArmed = false;
        if (ScpiClient(slotIndex).command("*TRG")) {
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

        ScpiClient scpi(slotIndex);
        if (client.isConnected() && scpi.has("ABOR")) {
            scpi.command("ABOR");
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
