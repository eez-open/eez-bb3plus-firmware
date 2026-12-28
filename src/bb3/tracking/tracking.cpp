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

#include <math.h>

#include <atomic>
#include <chrono>
#include <thread>

#include <eez/core/os.h>

#include <bb3/tracking/tracking.h>
#include <bb3/coupling/coupling.h>

#include <bb3/event_queue.h>
#include <bb3/power_channels.h>
#include <bb3/tasks.h>
#include <bb3/trigger.h>
#include <bb3/gui/app_context.h>
#include <bb3/list/list_program.h>
#include <bb3/module/module.h>
#include <bb3/module/module-metadata.h>
#include <bb3/scpi/scpi.h>

namespace eez {
namespace tracking {

using modules::Metadata;
using modules::ModuleFieldMetadata;

static std::atomic<uint32_t> g_group{0};

// time to wait for the module fields received after a moment
static const uint32_t FIELDS_TIMEOUT_MS = 1000;

////////////////////////////////////////////////////////////////////////////////

uint32_t getGroup() {
    return g_group;
}

bool isTracked(int powerChannelIndex) {
    return powerChannelIndex >= 0 && powerChannelIndex < CH_NUM && (g_group & (1u << powerChannelIndex)) != 0;
}

bool isSlotTracked(int slotIndex) {
    for (int i = 0; i < CH_NUM; i++) {
        int channelSlotIndex;
        int channelIndex;
        if (isTracked(i) && power_channels::getChannelAddress(i, channelSlotIndex, channelIndex) && channelSlotIndex == slotIndex) {
            return true;
        }
    }
    return false;
}

static int countChannels(uint32_t group) {
    int n = 0;
    for (int i = 0; i < CH_NUM; i++) {
        if (group & (1u << i)) {
            n++;
        }
    }
    return n;
}

////////////////////////////////////////////////////////////////////////////////
// Fields by role

struct RoleField {
    Module *module;
    int fieldIndex;
    ModuleFieldMetadata *meta;
};

// The field with the role of the power channel, false if its module has
// none.
static bool findRoleField(int powerChannelIndex, bb3_tracking_role_t role, RoleField &roleField) {
    int slotIndex;
    int channelIndex;
    if (!power_channels::getChannelAddress(powerChannelIndex, slotIndex, channelIndex)) {
        return false;
    }

    Module *module = modules::getModule(slotIndex);
    Metadata *metadata = module ? module->getMetadata() : nullptr;
    if (!metadata) {
        return false;
    }

    for (uint32_t fieldIndex = 0; fieldIndex < metadata->moduleFields.count; fieldIndex++) {
        ModuleFieldMetadata *meta = metadata->moduleFields[fieldIndex];
        if (meta->trackingRole == role && meta->channel == channelIndex) {
            roleField.module = module;
            roleField.fieldIndex = (int)fieldIndex;
            roleField.meta = meta;
            return true;
        }
    }

    return false;
}

int getFieldPowerChannel(Module *module, int fieldIndex, bb3_tracking_role_t &role) {
    Metadata *metadata = module ? module->getMetadata() : nullptr;
    if (!metadata || fieldIndex < 0 || fieldIndex >= (int)metadata->moduleFields.count) {
        return -1;
    }
    ModuleFieldMetadata *meta = metadata->moduleFields[fieldIndex];
    role = (bb3_tracking_role_t)meta->trackingRole;
    if (role == BB3_TRACKING_ROLE_NONE) {
        return -1;
    }
    return power_channels::getPowerChannelIndex(ChannelAddress(module->slotIndex, meta->channel));
}

Value getRoleFieldValue(int powerChannelIndex, bb3_tracking_role_t role) {
    RoleField roleField;
    return findRoleField(powerChannelIndex, role, roleField) ? roleField.module->getModuleField(roleField.fieldIndex) : Value();
}

////////////////////////////////////////////////////////////////////////////////
// Entering the group

enum MergeRule {
    MERGE_NONE,
    // the lowest value of the group, rounded down to the coarsest resolution
    MERGE_LOWEST,
    // on in all if on in one (the protection states, the hardware OVP)
    MERGE_ANY_ON,
    // off (0) in all
    MERGE_OFF,
    // on (1) in all
    MERGE_ON,
    // the value of the first channel of the group (the lowest CHn)
    MERGE_FIRST
};

static MergeRule getMergeRule(bb3_tracking_role_t role) {
    switch (role) {
    case BB3_TRACKING_ROLE_NONE:
    case BB3_TRACKING_ROLE_REFUSED:
        return MERGE_NONE;

    case BB3_TRACKING_ROLE_OVP_STATE:
    case BB3_TRACKING_ROLE_OVP_TYPE:
    case BB3_TRACKING_ROLE_OCP_STATE:
    case BB3_TRACKING_ROLE_OPP_STATE:
    case BB3_TRACKING_ROLE_OTP_STATE:
        return MERGE_ANY_ON;

    // the lists stop with the output off (BB3_LIST_STOP_OUTPUT_OFF), as BB3
    case BB3_TRACKING_ROLE_OUTPUT_ENABLE:
    case BB3_TRACKING_ROLE_REMOTE_SENSE:
    case BB3_TRACKING_ROLE_REMOTE_PROGRAMMING:
    case BB3_TRACKING_ROLE_U_TRIGGER_MODE:
    case BB3_TRACKING_ROLE_I_TRIGGER_MODE:
    case BB3_TRACKING_ROLE_TRIGGER_ON_LIST_STOP:
        return MERGE_OFF;

    // as BB3
    case BB3_TRACKING_ROLE_TRIGGER_OUTPUT_STATE:
        return MERGE_ON;

    // a waveform is a whole (the shape, the frequency, the amplitude, ...),
    // not the lowest of each
    case BB3_TRACKING_ROLE_U_FUNC_WAVEFORM:
    case BB3_TRACKING_ROLE_U_FUNC_FREQUENCY:
    case BB3_TRACKING_ROLE_U_FUNC_PHASE_SHIFT:
    case BB3_TRACKING_ROLE_U_FUNC_AMPLITUDE:
    case BB3_TRACKING_ROLE_U_FUNC_OFFSET:
    case BB3_TRACKING_ROLE_U_FUNC_DUTY:
    case BB3_TRACKING_ROLE_I_FUNC_WAVEFORM:
    case BB3_TRACKING_ROLE_I_FUNC_FREQUENCY:
    case BB3_TRACKING_ROLE_I_FUNC_PHASE_SHIFT:
    case BB3_TRACKING_ROLE_I_FUNC_AMPLITUDE:
    case BB3_TRACKING_ROLE_I_FUNC_OFFSET:
    case BB3_TRACKING_ROLE_I_FUNC_DUTY:
        return MERGE_FIRST;

    default:
        return MERGE_LOWEST;
    }
}

static const int LAST_ROLE = BB3_TRACKING_ROLE_I_FUNC_DUTY;

// The modules of the channels in the group
static void getGroupSlots(uint32_t group, bool *slots) {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        slots[slotIndex] = false;
    }
    for (int i = 0; i < CH_NUM; i++) {
        int slotIndex;
        int channelIndex;
        if ((group & (1u << i)) && power_channels::getChannelAddress(i, slotIndex, channelIndex)) {
            slots[slotIndex] = true;
        }
    }
}

// Waits for two more frames from each module of the group: the module fields
// set before are sent and applied, the module fields the modules changed
// before (e.g. by a SCPI command) are received.
static void waitForFields(uint32_t group) {
    bool slots[NUM_SLOTS];
    getGroupSlots(group, slots);

    uint32_t start[NUM_SLOTS] = {};
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = slots[slotIndex] ? modules::getModule(slotIndex) : nullptr;
        if (module) {
            start[slotIndex] = module->comm.framesReceived;
        }
    }

    uint32_t startTime = millis();
    while (millis() - startTime < FIELDS_TIMEOUT_MS) {
        bool done = true;
        for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
            Module *module = slots[slotIndex] ? modules::getModule(slotIndex) : nullptr;
            if (module && module->comm.framesReceived - start[slotIndex] < 2) {
                done = false;
            }
        }
        if (done) {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

// Sets the fields of the roles with the rule offRules (MERGE_OFF) or the
// others in all the channels of the group.
static void mergeRoles(uint32_t group, bool offRules) {
    for (int role = BB3_TRACKING_ROLE_U_SET; role <= LAST_ROLE; role++) {
        MergeRule rule = getMergeRule((bb3_tracking_role_t)role);
        if (rule == MERGE_NONE || (rule == MERGE_OFF) != offRules) {
            continue;
        }

        RoleField fields[CH_MAX];
        int numFields = 0;
        for (int i = 0; i < CH_NUM; i++) {
            if ((group & (1u << i)) && findRoleField(i, (bb3_tracking_role_t)role, fields[numFields])) {
                numFields++;
            }
        }
        if (numFields == 0) {
            continue;
        }

        double value = 0;
        if (rule == MERGE_LOWEST) {
            float resolution = 0;
            for (int j = 0; j < numFields; j++) {
                double fieldValue = fields[j].module->getModuleField(fields[j].fieldIndex).toDouble();
                if (j == 0 || fieldValue < value) {
                    value = fieldValue;
                }
                if (fields[j].meta->resolution > resolution) {
                    resolution = fields[j].meta->resolution;
                }
            }
            if (resolution > 0) {
                value = floor(value / resolution + 1E-6) * resolution;
            }
        } else if (rule == MERGE_ANY_ON) {
            for (int j = 0; j < numFields; j++) {
                if (fields[j].module->getModuleField(fields[j].fieldIndex).toDouble() != 0) {
                    value = 1;
                }
            }
        } else if (rule == MERGE_ON) {
            value = 1;
        } else if (rule == MERGE_FIRST) {
            // the fields are in the order of the channels
            value = fields[0].module->getModuleField(fields[0].fieldIndex).toDouble();
        }

        for (int j = 0; j < numFields; j++) {
            fields[j].module->setModuleField(fields[j].fieldIndex, Value(value, VALUE_TYPE_DOUBLE));
        }
    }
}

int setGroup(uint32_t group) {
    if (group != 0) {
        if (countChannels(group) < 2) {
            return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
        }
        for (int i = 0; i < 32; i++) {
            if ((group & (1u << i)) && (i >= CH_NUM || !power_channels::isOk(i))) {
                return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
            }
        }
        // the leader and the follower of a coupling (series, parallel) are one
        // channel, they can't be tracked
        for (int i = 0; i < CH_NUM; i++) {
            int slotIndex;
            int channelIndex;
            if ((group & (1u << i)) && power_channels::getChannelAddress(i, slotIndex, channelIndex) && coupling::getPartnerSlot(slotIndex) >= 0) {
                return SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED;
            }
        }
    }

    uint32_t entering = group & ~g_group;
    if (entering == 0) {
        // leaving the group or the same group: the settings stay
        g_group = group;
        return 0;
    }

    trigger::abort();

    // the lists are set again for the group (list_program.cpp copies a list
    // set on one channel to the group)
    for (int i = 0; i < CH_NUM; i++) {
        if (group & (1u << i)) {
            list::resetChannelList(i);
        }
    }

    // the outputs, remote sense, remote programming off and the trigger modes
    // FIXED first: e.g. the voltage can't be set with remote programming on
    waitForFields(group);
    mergeRoles(group, true);
    waitForFields(group);
    mergeRoles(group, false);
    waitForFields(group);

    g_group = group;

    event_queue::pushEvent(event_queue::EVENT_INFO_CHANNELS_TRACKED);

    return 0;
}

void restoreGroup(uint32_t group) {
    for (int i = 0; i < 32; i++) {
        if ((group & (1u << i)) && (i >= CH_NUM || !power_channels::isOk(i))) {
            group &= ~(1u << i);
        }
    }
    g_group = countChannels(group) >= 2 ? group : 0;
}

void reset() {
    g_group = 0;
}

void onPowerChannelInserted(int powerChannelIndex) {
    uint32_t group = g_group;
    uint32_t below = (1u << powerChannelIndex) - 1;
    g_group = (group & below) | ((group & ~below) << 1);
}

void onPowerChannelRemoved(int powerChannelIndex) {
    uint32_t group = g_group;
    uint32_t below = (1u << powerChannelIndex) - 1;
    group = (group & below) | ((group >> 1) & ~below);
    g_group = countChannels(group) >= 2 ? group : 0;
}

////////////////////////////////////////////////////////////////////////////////

bool onSetModuleField(Module *module, int fieldIndex, const Value &value) {
    bb3_tracking_role_t role;
    int powerChannelIndex = getFieldPowerChannel(module, fieldIndex, role);
    if (!isTracked(powerChannelIndex)) {
        return true;
    }

    if (role == BB3_TRACKING_ROLE_REFUSED || role == BB3_TRACKING_ROLE_REMOTE_PROGRAMMING) {
        gui::scpiErrorMessage(SCPI_ERROR_EXECUTE_ERROR_IN_TRACKING_MODE, powerChannelIndex);
        return false;
    }

    uint32_t group = g_group;
    for (int i = 0; i < CH_NUM; i++) {
        RoleField roleField;
        if (i != powerChannelIndex && (group & (1u << i)) && findRoleField(i, role, roleField)) {
            roleField.module->setModuleField(roleField.fieldIndex, value);
        }
    }

    return true;
}

} // namespace tracking
} // namespace eez
