/*
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <eez/conf-internal.h>

#include <scpi/scpi.h>

#include <bb3p-dib-module.h>

#include <bb3/psu/power_channels.h>

#include "dib-generic.h"
#include "dib-funcgen-scpi.h"
#include "dib-scpi-client.h"
#include "dib-trigger.h"

namespace eez {
namespace dib_generic {

using namespace psu;

static bool g_listExitStandby;

static const uint32_t DIB_SYNC_TIMEOUT_MS = 200;

// TRIGger:EXIT:CONDition, by TriggerOnListStop
static const char *const EXIT_CONDITION_MNEMONICS[] = { "OFF", "FIRS", "LAST", "STAN" };

static int getFirstPowerChannelIndex(GenericModule *module) {
    for (unsigned i = 0; i < module->numChannels; i++) {
        if (module->channels[i]->powerChannelIndex != -1) {
            return module->channels[i]->powerChannelIndex;
        }
    }
    return -1;
}

// The lists of the power channels of the module in the trigger mode LIST:
// LIST:BUFFer:DEFine and the first steps. Returns 0 or the SCPI error.
static int startLists(GenericModule *module) {
    int listIndex = 0;
    for (unsigned i = 0; i < module->numChannels; i++) {
        DibChannel *channel = module->channels[i];
        if (channel->powerChannelIndex == -1 || listIndex >= (int)(sizeof(module->client.listFeeders) / sizeof(ListFeeder))) {
            continue;
        }
        ListFeeder &listFeeder = module->client.listFeeders[listIndex++];

        ScpiClient scpi(channel->channelAddress);
        if (!scpi.has("LIST:BUFF:DEF")) {
            continue;
        }

        TriggerMode triggerMode;
        if (FuncgenScpi(channel->channelAddress, 0, FUNCTION_GENERATOR_RESOURCE_TYPE_U).getTriggerMode(triggerMode) || triggerMode != TRIGGER_MODE_LIST) {
            continue;
        }

        int err = listFeeder.start(channel->channelAddress, channel->powerChannelIndex);
        if (err) {
            return err;
        }

        // the STANDBY exit condition is done by BB3+ (trigger.cpp)
        ScpiResult result;
        int exitCondition;
        if (
            !scpi.query("TRIG:EXIT:COND?", result) &&
            result.getChoice(0, EXIT_CONDITION_MNEMONICS, 4, exitCondition) &&
            exitCondition == TRIGGER_ON_LIST_STOP_STANDBY
        ) {
            g_listExitStandby = true;
        }
    }
    return 0;
}

int initiateModules(bool &armed) {
    armed = false;
    g_listExitStandby = false;

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        GenericModule *module = getGenericModule(slotIndex);
        if (!module || !module->client.isConnected()) {
            continue;
        }

        ModuleClient &client = module->client;
        client.pollTrigger = false;
        client.feedLists = false;
        client.triggerArmed = false;
        for (auto &listFeeder : client.listFeeders) {
            listFeeder.stop();
        }

        ScpiClient scpi(slotIndex);
        if (!scpi.has("INIT")) {
            continue;
        }

        int err = scpi.command("INIT");
        if (!err) {
            err = startLists(module);
        }
        if (err) {
            abortModules();
            return toPowerChannelError(err, getFirstPowerChannelIndex(module));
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

        bool feedLists = false;
        for (auto &listFeeder : client.listFeeders) {
            if (listFeeder.isActive()) {
                feedLists = true;
            }
        }
        client.feedLists = feedLists;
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
        client.feedLists = false;
        client.triggerArmed = false;
        for (auto &listFeeder : client.listFeeders) {
            listFeeder.stop();
        }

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

bool isListExitStandby() {
    return g_listExitStandby;
}

} // namespace dib_generic
} // namespace eez
