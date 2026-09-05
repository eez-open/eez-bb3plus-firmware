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

#include <bb3p-dib-module.h>

#include <bb3/power_channels.h>

#include "dib-generic.h"
#include "dib-scpi-client.h"
#include "dib-trigger.h"

namespace eez {
namespace dib_generic {

static const uint32_t DIB_SYNC_TIMEOUT_MS = 200;

int initiateModules(bool &armed) {
    armed = false;

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        GenericModule *module = getGenericModule(slotIndex);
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
            err = power_channels::startLists(slotIndex);
        }
        if (err) {
            abortModules();
            return power_channels::toChannelError(err, power_channels::getFirstPowerChannelIndex(slotIndex));
        }

        int state;
        if (!scpi.queryInt("TRIG:STAT?", state) && state == BB3P_TRIGGER_STATE_INITIATED) {
            client.triggerState = (uint8_t)state;
            client.triggerArmed = true;
            armed = true;
        }
    }

    return 0;
}

void triggerModules() {
    // one DIB SYNC for all of them, they start at its pulse (*TRG is "apply
    // on DIB SYNC", the group joins them)
    beginDibSyncGroup();
    bool slots[NUM_SLOTS] = {};

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        GenericModule *module = getGenericModule(slotIndex);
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

    endDibSyncGroup(slots);

    // the outputs started when this returns
    waitDibSync(slots, DIB_SYNC_TIMEOUT_MS);
}

void abortModules() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        GenericModule *module = getGenericModule(slotIndex);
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
        GenericModule *module = getGenericModule(slotIndex);
        if (module && module->client.pollTrigger && module->client.triggerState != BB3P_TRIGGER_STATE_FINISHED) {
            return false;
        }
    }
    return true;
}

} // namespace dib_generic
} // namespace eez
