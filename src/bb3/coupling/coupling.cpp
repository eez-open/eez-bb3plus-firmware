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

#include <atomic>
#include <chrono>
#include <thread>

#include <eez/core/os.h>

#include <bb3-protocol.h>

#include <bb3/coupling/coupling.h>
#include <eez-bb3plus-sysmcu-firmware/src/coupling_relays.h>

#include <bb3/event_queue.h>
#include <bb3/firmware.h>
#include <bb3/power_channels.h>
#include <bb3/tasks.h>
#include <bb3/trigger.h>
#include <bb3/module/module.h>
#include <bb3/module/module-metadata.h>
#include <bb3/module/module-scpi-client.h>
#include <bb3/platform/platform.h>
#include <bb3/scpi/regs.h>
#include <bb3/scpi/scpi.h>
#include <bb3/tracking/tracking.h>
#include <bb3/gui/app_context.h>

namespace eez {
namespace coupling {

namespace {

// the modules confirm their roles, the relays switch (COUPLING_RELAYS_DEAD_TIME_MS
// + COUPLING_RELAYS_SETTLE_MS) within these
const uint32_t ROLES_TIMEOUT_MS = 1000;
const uint32_t RELAYS_TIMEOUT_MS = 500;
// setType waits for the switching at most this long
const uint32_t SET_TYPE_TIMEOUT_MS = 5000;

// the slot of the module of CH3 of the relay nets (slot 4)
const int CH3_SLOT_INDEX = 3;

std::atomic<int> g_current{ TYPE_NONE };

// The requests (setType, restoreType, reset, a failed module): the type to
// switch to and a sequence number; the request done and its result.
std::atomic<int> g_target{ TYPE_NONE };
std::atomic<uint32_t> g_requestSeq{ 0 };
std::atomic<uint32_t> g_doneSeq{ 0 };
std::atomic<int> g_result{ 0 };

// control thread
enum Phase {
    PHASE_IDLE,
    PHASE_RELEASE_RELAYS, // uncoupling: the relays off
    PHASE_ROLES_NONE,     // uncoupling: the modules confirm NONE
    PHASE_ROLES,          // coupling: the modules confirm their roles, the outputs are off
    PHASE_RELAYS          // coupling: the relays switch
};
Phase g_phase = PHASE_IDLE;
uint32_t g_phaseStartMs;
uint32_t g_handledSeq;
Type g_switchingTo = TYPE_NONE;
// restoreType: called when its coupling is made
void (*g_onSwitched)() = nullptr;

// Split rails: the outputs are different this long and in this many frames of both
// modules, so it is not the time between the frame of one module and of the other
// one after both switched
const uint32_t OUTPUTS_DIFFERENT_MS = 5;
const uint32_t OUTPUTS_DIFFERENT_FRAMES = 3;
// lockSplitRails
std::recursive_mutex g_splitRailsMutex;
// control thread
bool g_areOutputsDifferent;
uint32_t g_outputsDifferentStartMs;
uint32_t g_outputsDifferentFrames[NUM_SLOTS];

uint32_t getRequiredFlag(Type type) {
    switch (type) {
    case TYPE_COMMON_GROUND: return BB3_COUPLING_FLAG_COMMON_GROUND;
    case TYPE_SPLIT_RAILS: return BB3_COUPLING_FLAG_SPLIT_RAILS;
    case TYPE_PARALLEL:
    case TYPE_PARALLEL_1_3: return BB3_COUPLING_FLAG_PARALLEL;
    case TYPE_SERIES: return BB3_COUPLING_FLAG_SERIES;
    default: return 0;
    }
}

uint8_t getRelays(Type type) {
    switch (type) {
    case TYPE_COMMON_GROUND: return COUPLING_MODE_CGND;
    case TYPE_SPLIT_RAILS: return COUPLING_MODE_SRA;
    case TYPE_PARALLEL: return COUPLING_MODE_PAR1_2;
    case TYPE_PARALLEL_1_3: return COUPLING_MODE_PAR1_3;
    case TYPE_SERIES: return COUPLING_MODE_SER;
    default: return COUPLING_MODE_NONE;
    }
}

bb3_coupling_type_t getModuleType(Type type) {
    switch (type) {
    case TYPE_COMMON_GROUND: return BB3_COUPLING_TYPE_COMMON_GROUND;
    case TYPE_SPLIT_RAILS: return BB3_COUPLING_TYPE_SPLIT_RAILS;
    case TYPE_PARALLEL:
    case TYPE_PARALLEL_1_3: return BB3_COUPLING_TYPE_PARALLEL;
    case TYPE_SERIES: return BB3_COUPLING_TYPE_SERIES;
    default: return BB3_COUPLING_TYPE_NONE;
    }
}

bool isPair(Type type) {
    return type == TYPE_PARALLEL || type == TYPE_PARALLEL_1_3 || type == TYPE_SERIES;
}

// The role of the module in the slot, which is in the coupling: in series and
// parallel the module in slot 1 is the leader, the other one the follower.
bb3_coupling_role_t getRole(Type type, int slotIndex) {
    switch (type) {
    case TYPE_COMMON_GROUND: return BB3_COUPLING_ROLE_COMMON_GROUND;
    case TYPE_SPLIT_RAILS: return BB3_COUPLING_ROLE_SPLIT_RAILS;
    case TYPE_PARALLEL:
    case TYPE_PARALLEL_1_3:
    case TYPE_SERIES: return slotIndex == 0 ? BB3_COUPLING_ROLE_LEADER : BB3_COUPLING_ROLE_FOLLOWER;
    default: return BB3_COUPLING_ROLE_NONE;
    }
}

bool hasPowerChannel(int slotIndex) {
    return power_channels::getFirstPowerChannelIndex(slotIndex) >= 0;
}

// The slots that the relays of the type connect, required (a power module
// must be there) or optional (a power module there is connected too: common
// ground also reaches the negative of CH3).
void getSlots(Type type, bool *required, bool *optional) {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        required[slotIndex] = false;
        optional[slotIndex] = false;
    }
    switch (type) {
    case TYPE_COMMON_GROUND:
        required[0] = required[1] = true;
        optional[CH3_SLOT_INDEX] = true;
        break;
    case TYPE_SPLIT_RAILS:
    case TYPE_PARALLEL:
    case TYPE_SERIES:
        required[0] = required[1] = true;
        break;
    case TYPE_PARALLEL_1_3:
        required[0] = required[CH3_SLOT_INDEX] = true;
        break;
    default:
        break;
    }
}

// the modules of the coupling: the required slots and the optional ones with a
// power module
void getCoupledSlots(Type type, bool *slots) {
    bool optional[NUM_SLOTS];
    getSlots(type, slots, optional);
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (optional[slotIndex] && hasPowerChannel(slotIndex)) {
            slots[slotIndex] = true;
        }
    }
}

int checkSlot(int slotIndex, uint32_t flag) {
    int powerChannelIndex = power_channels::getFirstPowerChannelIndex(slotIndex);
    if (powerChannelIndex < 0) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }
    Module *module = modules::getModule(slotIndex);
    modules::Metadata *metadata = module ? module->getMetadata() : nullptr;
    if (!metadata || !power_channels::isOk(powerChannelIndex) || !(metadata->couplingFlags & flag)) {
        return SCPI_ERROR_HARDWARE_ERROR;
    }
    return 0;
}

// the modules of the coupling are still OK
bool areSlotsOk(Type type) {
    bool slots[NUM_SLOTS];
    getCoupledSlots(type, slots);
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (slots[slotIndex] && checkSlot(slotIndex, getRequiredFlag(type)) != 0) {
            return false;
        }
    }
    return true;
}

void setOperBitsOf(Type type, bool on) {
    switch (type) {
    case TYPE_COMMON_GROUND: setOperBits(OPER_GROUP_COMMON_GND, on); break;
    case TYPE_SPLIT_RAILS: setOperBits(OPER_GROUP_SPLIT_RAILS, on); break;
    case TYPE_PARALLEL:
    case TYPE_PARALLEL_1_3: setOperBits(OPER_GROUP_PARALLEL, on); break;
    case TYPE_SERIES: setOperBits(OPER_GROUP_SERIAL, on); break;
    default: break;
    }
}

void pushCoupledEvent(Type type) {
    switch (type) {
    case TYPE_COMMON_GROUND: event_queue::pushEvent(event_queue::EVENT_INFO_COUPLED_IN_COMMON_GND); break;
    case TYPE_SPLIT_RAILS: event_queue::pushEvent(event_queue::EVENT_INFO_COUPLED_IN_SPLIT_RAILS); break;
    case TYPE_PARALLEL:
    case TYPE_PARALLEL_1_3: event_queue::pushEvent(event_queue::EVENT_INFO_COUPLED_IN_PARALLEL); break;
    case TYPE_SERIES: event_queue::pushEvent(event_queue::EVENT_INFO_COUPLED_IN_SERIES); break;
    default: break;
    }
}

uint32_t request(Type type) {
    g_target = type;
    return ++g_requestSeq;
}

////////////////////////////////////////////////////////////////////////////////
// The state machine (control thread)

void startPhase(Phase phase) {
    g_phase = phase;
    g_phaseStartMs = millis();
}

bool isPhaseTimeout(uint32_t timeoutMs) {
    return millis() - g_phaseStartMs >= timeoutMs;
}

void finish(int result) {
    g_phase = PHASE_IDLE;
    g_result = result;
    g_doneSeq = g_handledSeq;
}

// The roles of the type to the modules in its slots, NONE to the others.
void setRoles(Type type) {
    bool slots[NUM_SLOTS];
    getCoupledSlots(type, slots);
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = modules::getModule(slotIndex);
        if (module) {
            module->couplingType = (uint8_t)(slots[slotIndex] ? getModuleType(type) : BB3_COUPLING_TYPE_NONE);
            module->couplingRole = (uint8_t)(slots[slotIndex] ? getRole(type, slotIndex) : BB3_COUPLING_ROLE_NONE);
        }
    }
}

// The modules of the coupling of the type confirmed their roles, and the sync
// pulse that latches their outputs off came. A module that is not started has
// no role.
bool areRolesConfirmed(Type type) {
    bool slots[NUM_SLOTS];
    getCoupledSlots(type, slots);
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = modules::getModule(slotIndex);
        if (!slots[slotIndex] || !module || !module->isStarted()) {
            continue;
        }
        if (module->couplingRoleAck != module->couplingRole) {
            return false;
        }
        if ((int32_t)(module->syncDoneSeq - module->couplingRoleAckSyncSeq) < 0) {
            return false;
        }
    }
    return true;
}

bool areRelaysSwitched(uint8_t relays) {
    uint8_t switched;
    return platform::getCouplingRelays(switched) && switched == relays;
}

void startCoupling(Type type) {
    g_switchingTo = type;
    trigger::abort();
    setRoles(type);
    startPhase(PHASE_ROLES);
}

void startUncoupling() {
    platform::requestCouplingRelays(COUPLING_MODE_NONE);
    startPhase(PHASE_RELEASE_RELAYS);
}

// coupling failed: everything uncoupled
void fail() {
    platform::requestCouplingRelays(COUPLING_MODE_NONE);
    setRoles(TYPE_NONE);
    g_current = TYPE_NONE;
    finish(SCPI_ERROR_HARDWARE_ERROR);
}

////////////////////////////////////////////////////////////////////////////////
// Split rails: the outputs are both on or both off

void switchSplitRailsOff(uint32_t channels) {
    modules::beginSyncGroup();
    for (int i = 0; i < CH_NUM; i++) {
        if (channels & (1u << i)) {
            modules::ScpiClient(power_channels::getChannelAddress(i)).command("OUTP", { false });
        }
    }
    const bool slots[NUM_SLOTS] = {};
    modules::endSyncGroup(slots);
}

// An output of split rails that its module switched by itself takes the other one
// with it. The module field of the output comes in every frame, the status is polled.
bool isSplitRailsOutputOn(int powerChannelIndex) {
    Value value = tracking::getRoleFieldValue(powerChannelIndex, BB3_TRACKING_ROLE_OUTPUT_ENABLE);
    return value.getType() != VALUE_TYPE_UNDEFINED ? value.toBool() : power_channels::isOutputEnabled(powerChannelIndex);
}

void splitRailsTick() {
    uint32_t channels = getSplitRailsChannels();
    if (!channels) {
        return;
    }

    bool isAnyOn = false;
    bool isAnyOff = false;
    bool areFramesReceived = true;
    for (int i = 0; i < CH_NUM; i++) {
        if (channels & (1u << i)) {
            bool isOn = isSplitRailsOutputOn(i);
            isAnyOn = isAnyOn || isOn;
            isAnyOff = isAnyOff || !isOn;

            int slotIndex = power_channels::getChannelAddress(i).slotIndex;
            if (modules::getModule(slotIndex)->comm.framesReceived - g_outputsDifferentFrames[slotIndex] < OUTPUTS_DIFFERENT_FRAMES) {
                areFramesReceived = false;
            }
        }
    }

    // while a command switches them they can be different
    std::unique_lock<std::recursive_mutex> lock(g_splitRailsMutex, std::try_to_lock);
    bool areDifferent = lock && isAnyOn && isAnyOff;

    if (areDifferent && g_areOutputsDifferent) {
        if (!areFramesReceived || millis() - g_outputsDifferentStartMs < OUTPUTS_DIFFERENT_MS) {
            return;
        }
        for (int i = 0; i < CH_NUM; i++) {
            if (channels & (1u << i)) {
                modules::getModule(power_channels::getChannelAddress(i).slotIndex)->allOutputsOffPending = true;
            }
        }
    }

    // different from now on, after the outputs were switched off here too
    g_areOutputsDifferent = areDifferent;
    if (areDifferent) {
        g_outputsDifferentStartMs = millis();
        for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
            Module *module = modules::getModule(slotIndex);
            g_outputsDifferentFrames[slotIndex] = module ? module->comm.framesReceived.load() : 0;
        }
    }
}

} // namespace

////////////////////////////////////////////////////////////////////////////////

Type getType() {
    return (Type)g_current.load();
}

bool isSlotCoupled(int slotIndex) {
    Type type = getType();
    if (type == TYPE_NONE || slotIndex < 0 || slotIndex >= NUM_SLOTS) {
        return false;
    }
    bool slots[NUM_SLOTS];
    getCoupledSlots(type, slots);
    return slots[slotIndex];
}

bool isSlotNeeded(Type type, int slotIndex) {
    bool required[NUM_SLOTS];
    bool optional[NUM_SLOTS];
    getSlots(type, required, optional);
    return required[slotIndex];
}

bool isParallel(Type type) {
    return type == TYPE_PARALLEL || type == TYPE_PARALLEL_1_3;
}

uint32_t getSplitRailsChannels() {
    if (getType() != TYPE_SPLIT_RAILS) {
        return 0;
    }
    uint32_t channels = 0;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (isSlotCoupled(slotIndex)) {
            int powerChannelIndex = power_channels::getFirstPowerChannelIndex(slotIndex);
            if (powerChannelIndex >= 0) {
                channels |= 1u << powerChannelIndex;
            }
        }
    }
    return channels;
}

// both split rails if the command switches one of them, else 0
static uint32_t getSwitchedSplitRails(const char *commandPattern, uint32_t powerChannels) {
    if (strcmp(commandPattern, "OUTPut[:STATe]") != 0) {
        return 0;
    }
    uint32_t channels = getSplitRailsChannels();
    return powerChannels & channels ? channels : 0;
}

uint32_t addSplitRailsChannels(const char *commandPattern, uint32_t powerChannels) {
    return powerChannels | getSwitchedSplitRails(commandPattern, powerChannels);
}

std::unique_lock<std::recursive_mutex> lockSplitRails() {
    return std::unique_lock<std::recursive_mutex>(g_splitRailsMutex);
}

SplitRailsSwitch::SplitRailsSwitch(const char *commandPattern, uint32_t powerChannels)
    : splitRailsChannels(getSwitchedSplitRails(commandPattern, powerChannels)) {
    if (splitRailsChannels) {
        lock = lockSplitRails();
        modules::beginSyncGroup();
    }
}

SplitRailsSwitch::~SplitRailsSwitch() {
    if (splitRailsChannels) {
        if (sentChannels && succeededChannels != splitRailsChannels) {
            switchSplitRailsOff(splitRailsChannels);
        }
        const bool slots[NUM_SLOTS] = {};
        modules::endSyncGroup(slots);
    }
}

void SplitRailsSwitch::onSent(uint32_t powerChannels, bool isSucceeded) {
    sentChannels |= powerChannels & splitRailsChannels;
    if (isSucceeded) {
        succeededChannels |= powerChannels & splitRailsChannels;
    }
}

int check(Type type) {
    if (type == TYPE_NONE) {
        return 0;
    }

    if (!platform::hasCouplingRelays()) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }

    if (coupling_relays_check(getRelays(type), platform::getCouplingBoardFlags()) != COUPLING_RELAYS_OK) {
        // PAR1_3 on a board with the swapped K3C contacts
        return SCPI_ERROR_HARDWARE_ERROR;
    }

    bool required[NUM_SLOTS];
    bool optional[NUM_SLOTS];
    getSlots(type, required, optional);

    // a missing module first, then the modules that are not OK or don't
    // support the type
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (required[slotIndex] && !hasPowerChannel(slotIndex)) {
            return SCPI_ERROR_HARDWARE_MISSING;
        }
    }

    uint32_t flag = getRequiredFlag(type);
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (required[slotIndex] || (optional[slotIndex] && hasPowerChannel(slotIndex))) {
            int err = checkSlot(slotIndex, flag);
            if (err) {
                return err;
            }
        }
    }

    if (isPair(type)) {
        // the leader and the follower are the same module type (they talk
        // over their coupling fields)
        int otherSlotIndex = type == TYPE_PARALLEL_1_3 ? CH3_SLOT_INDEX : 1;
        if (modules::getModule(0)->moduleType != modules::getModule(otherSlotIndex)->moduleType) {
            return SCPI_ERROR_HARDWARE_ERROR;
        }

        // a tracked channel can't be the leader or the follower
        if (tracking::isSlotTracked(0) || tracking::isSlotTracked(otherSlotIndex)) {
            return SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED;
        }
    }

    return 0;
}

int setType(Type type) {
    if (isControlThread()) {
        return SCPI_ERROR_EXECUTION_ERROR;
    }

    int err = check(type);
    if (err) {
        return err;
    }

    uint32_t seq = request(type);

    uint32_t startTime = millis();
    while ((int32_t)(g_doneSeq - seq) < 0) {
        if (millis() - startTime >= SET_TYPE_TIMEOUT_MS) {
            return SCPI_ERROR_HARDWARE_ERROR;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    return g_doneSeq == seq ? g_result.load() : (getType() == type ? 0 : SCPI_ERROR_EXECUTION_ERROR);
}

void restoreType(Type type, void (*onSwitched)()) {
    if (check(type) != 0) {
        type = TYPE_NONE;
    }
    g_onSwitched = type != getType() ? onSwitched : nullptr;
    request(type);
}

bool isFollowerSlotOfType(Type type, int slotIndex) {
    return isPair(type) && slotIndex != 0 && slotIndex == (type == TYPE_PARALLEL_1_3 ? CH3_SLOT_INDEX : 1);
}

void reset() {
    request(TYPE_NONE);
}

void waitUntilSwitched() {
    uint32_t seq = g_requestSeq;
    uint32_t startTime = millis();
    while ((int32_t)(g_doneSeq - seq) < 0 && millis() - startTime < SET_TYPE_TIMEOUT_MS) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void tick() {
    if (g_phase == PHASE_IDLE) {
        Type current = getType();

        // a module of the coupling failed (no communication, error): uncoupled
        if (current != TYPE_NONE && g_requestSeq == g_handledSeq && !areSlotsOk(current)) {
            request(TYPE_NONE);
        }

        uint32_t seq = g_requestSeq;
        if (seq == g_handledSeq) {
            splitRailsTick();
            return;
        }
        g_handledSeq = seq;

        Type target = (Type)g_target.load();
        if (target == current) {
            finish(0);
        } else if (current != TYPE_NONE) {
            startUncoupling();
        } else {
            startCoupling(target);
        }
        return;
    }

    switch (g_phase) {
    case PHASE_RELEASE_RELAYS:
        if (areRelaysSwitched(COUPLING_MODE_NONE) || isPhaseTimeout(RELAYS_TIMEOUT_MS)) {
            // the roles NONE only after the relays are off, also if they didn't
            // confirm it
            setRoles(TYPE_NONE);
            startPhase(PHASE_ROLES_NONE);
        }
        break;

    case PHASE_ROLES_NONE:
        if (areRolesConfirmed(getType()) || isPhaseTimeout(ROLES_TIMEOUT_MS)) {
            Type previous = getType();
            g_current = TYPE_NONE;
            setOperBitsOf(previous, false);
            event_queue::pushEvent(event_queue::EVENT_INFO_CHANNELS_UNCOUPLED);

            Type target = (Type)g_target.load();
            if (target != TYPE_NONE && check(target) == 0) {
                startCoupling(target);
            } else {
                finish(target == TYPE_NONE ? 0 : SCPI_ERROR_HARDWARE_ERROR);
            }
        }
        break;

    case PHASE_ROLES:
        if (areRolesConfirmed(g_switchingTo)) {
            platform::requestCouplingRelays(getRelays(g_switchingTo));
            startPhase(PHASE_RELAYS);
        } else if (isPhaseTimeout(ROLES_TIMEOUT_MS)) {
            fail();
        }
        break;

    case PHASE_RELAYS:
        if (areRelaysSwitched(getRelays(g_switchingTo))) {
            g_current = g_switchingTo;
            setOperBitsOf(g_switchingTo, true);
            pushCoupledEvent(g_switchingTo);
            // before the request is done: *RCL returns when it is
            if (g_onSwitched && g_target == g_switchingTo) {
                void (*onSwitched)() = g_onSwitched;
                g_onSwitched = nullptr;
                onSwitched();
            }
            finish(0);
        } else if (isPhaseTimeout(RELAYS_TIMEOUT_MS)) {
            fail();
        }
        break;

    default:
        break;
    }
}

int getPartnerSlot(int slotIndex) {
    Module *module = modules::getModule(slotIndex);
    if (!module) {
        return -1;
    }
    uint8_t role = module->couplingRole;
    if (role != BB3_COUPLING_ROLE_LEADER && role != BB3_COUPLING_ROLE_FOLLOWER) {
        return -1;
    }
    uint8_t partnerRole = role == BB3_COUPLING_ROLE_LEADER ? BB3_COUPLING_ROLE_FOLLOWER : BB3_COUPLING_ROLE_LEADER;
    for (int otherSlotIndex = 0; otherSlotIndex < NUM_SLOTS; otherSlotIndex++) {
        Module *other = otherSlotIndex != slotIndex ? modules::getModule(otherSlotIndex) : nullptr;
        if (other && other->couplingRole == partnerRole) {
            return otherSlotIndex;
        }
    }
    return -1;
}

int checkCommand(int slotIndex, uint16_t commandFlags) {
    if (commandFlags & modules::SCPI_COMMAND_FLAG_QUERY) {
        return 0;
    }
    Module *module = modules::getModule(slotIndex);
    if (!module || getPartnerSlot(slotIndex) < 0) {
        return 0;
    }
    // calibration, remote programming, current range: not in a pair; the
    // settings of the follower: only from the leader
    if ((commandFlags & modules::SCPI_COMMAND_FLAG_TRACKING_REFUSED) ||
        ((commandFlags & modules::SCPI_COMMAND_FLAG_TRACKING_GROUP) && module->couplingRole == BB3_COUPLING_ROLE_FOLLOWER)) {
        return SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED;
    }
    return 0;
}

int checkCalibration(int slotIndex) {
    if (isSlotCoupled(slotIndex)) {
        return SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED;
    }
    if (tracking::isSlotTracked(slotIndex)) {
        return SCPI_ERROR_EXECUTE_ERROR_IN_TRACKING_MODE;
    }
    return 0;
}

bool onSetModuleField(Module *module, int fieldIndex, const Value &value) {
    bb3_tracking_role_t role = BB3_TRACKING_ROLE_NONE;
    int powerChannelIndex = tracking::getFieldPowerChannel(module, fieldIndex, role);
    if (role == BB3_TRACKING_ROLE_OUTPUT_ENABLE && powerChannelIndex >= 0) {
        uint32_t channels = 1u << powerChannelIndex;
        if (tracking::isTracked(powerChannelIndex)) {
            channels |= tracking::getGroup();
        }
        if (channels & getSplitRailsChannels()) {
            int errorPowerChannelIndex = powerChannelIndex;
            int err = power_channels::outputEnable(powerChannelIndex, value.toBool(), true, &errorPowerChannelIndex);
            if (err) {
                gui::scpiErrorMessage((int16_t)err, errorPowerChannelIndex);
            }
            return false;
        }
    }

    if (getPartnerSlot(module->slotIndex) < 0) {
        return true;
    }
    if (role == BB3_TRACKING_ROLE_REFUSED || role == BB3_TRACKING_ROLE_REMOTE_PROGRAMMING ||
        (role != BB3_TRACKING_ROLE_NONE && module->couplingRole == BB3_COUPLING_ROLE_FOLLOWER)) {
        gui::scpiErrorMessage(SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED, power_channels::getFirstPowerChannelIndex(module->slotIndex));
        return false;
    }
    return true;
}

bool isFollower(int slotIndex) {
    Module *module = modules::getModule(slotIndex);
    return module && module->couplingRole == BB3_COUPLING_ROLE_FOLLOWER && getPartnerSlot(slotIndex) >= 0;
}

bool getFollowerList(int slotIndex, int &leaderPowerChannelIndex, float &uScale, float &iScale) {
    if (!isFollower(slotIndex)) {
        return false;
    }
    Module *module = modules::getModule(slotIndex);
    leaderPowerChannelIndex = power_channels::getFirstPowerChannelIndex(getPartnerSlot(slotIndex));
    bool series = module->couplingType == BB3_COUPLING_TYPE_SERIES;
    uScale = series ? 0.5f : 1.0f;
    iScale = series ? 1.0f : 0.5f;
    return leaderPowerChannelIndex >= 0;
}

void addPartnerSlots(bool *slots) {
    bool partners[NUM_SLOTS] = {};
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (slots[slotIndex]) {
            int partnerSlotIndex = getPartnerSlot(slotIndex);
            if (partnerSlotIndex >= 0) {
                partners[partnerSlotIndex] = true;
            }
        }
    }
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (partners[slotIndex]) {
            slots[slotIndex] = true;
        }
    }
}

void onChannelOverTemperature(int powerChannelIndex) {
    int slotIndex;
    int channelIndex;
    if (!power_channels::getChannelAddress(powerChannelIndex, slotIndex, channelIndex) || !isSlotCoupled(slotIndex)) {
        return;
    }
    for (int i = 0; i < CH_NUM; i++) {
        int otherSlotIndex;
        if (i != powerChannelIndex && power_channels::getChannelAddress(i, otherSlotIndex, channelIndex) && isSlotCoupled(otherSlotIndex)) {
            power_channels::outputEnable(i, false);
        }
    }
}

} // namespace coupling
} // namespace eez
