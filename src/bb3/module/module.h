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
#include <stdlib.h>

#include <atomic>
#include <mutex>
#include <vector>

#include <eez/core/os.h>
#include <eez/core/value.h>

#include <bb3-protocol.h>

namespace eez {

namespace profile {
class WriteContext;
class ReadContext;
}

static const uint16_t MODULE_TYPE_NONE = 0;
// a module without firmware, its real type comes from the module metadata
static const uint16_t MODULE_TYPE_UNKNOWN = 1;

static const int MAX_NUM_CH_IN_CH_LIST = 32;

struct ChannelAddress {
    uint8_t slotIndex;
    uint8_t channelIndex;

    ChannelAddress(int slotIndex_ = 0, int channelIndex_ = 0)
        : slotIndex((uint8_t)slotIndex_), channelIndex((uint8_t)channelIndex_)
    {
    }
};

struct ChannelList {
    int numChannels;
    ChannelAddress channels[MAX_NUM_CH_IN_CH_LIST];
};

namespace modules {
struct Module;
struct ModuleChannel;
}
using modules::Module;

namespace gui {
struct WidgetCursor;
}

static const int NUM_SLOTS = 5;
extern Module *g_slots[NUM_SLOTS];

} // namespace eez

// after the types above: the module headers need them, module-channel.h and
// module-scpi-client.h include this file
#include "module-comm.h"
#include "module-metadata.h"
#include "module-scpi-transport.h"
#include "module-channel.h"
#include "module-field-stream.h"
#include "module-traces.h"
#include "module-client.h"

namespace eez {
namespace modules {

// An error of the module in the slot (fields, field streams, SCPI, sync): on
// stderr, also while the debug log is off (its default), and in the debug log
// (LEVEL_BASIC, category "module"). The link errors go through
// ModuleComm::reportError.
void reportModuleError(int slotIndex, const char *format, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;

Module *createModule(uint16_t moduleType);

// Called every tick of the control thread, after all the modules ticks.
void tick();
// All the modules were reset by the mainboard (SYSMCU, see the watchdog in
// cm5/command_line.h), not by BB3+: they are in their default state, with the
// outputs off. The slots are in error until the modules have started, then they
// are resynced. Only from the control thread.
void onModulesReset();

/// Module: the general mechanism for extending BB3+, like a plugin. A module
/// brings its GUI pages, flows, module fields, sample streams and SCPI commands,
/// the bridge only carries its frames (module-bridge.h), so it can be a DIB
/// hardware module or a module library. BB3+ talks to it with the frames of the
/// module fields (the module GUI pages), the field sample streams, sync, INHIBIT
/// and ALL_OUTPUTS_OFF, everything else is the module SCPI (module-scpi-client.h,
/// module-client.h). An empty slot has a module of the type MODULE_TYPE_NONE: it
/// is never started and has no channels.
struct ScpiResult;

struct Module : FieldStreamsOwner {
    // MODULE_TYPE_NONE, MODULE_TYPE_UNKNOWN or the type from the module metadata
    uint16_t moduleType = MODULE_TYPE_NONE;
    const char *moduleName = "None";
    const char *moduleBrand = "None";
    // the channels of the type BB3_CHANNEL_TYPE_POWER
    uint8_t numPowerChannels = 0;

    uint8_t slotIndex = 0;
    bool enabled = false;
    // from the module metadata, set in start()
    uint16_t moduleRevision = 0;
    uint8_t firmwareMajorVersion = 0;
    uint8_t firmwareMinorVersion = 0;
    // from the module (SYSTem:SNO?, read in start()), empty if the module
    // doesn't have the command
    char serialNumber[BB3_SERIAL_NUMBER_MAX_LENGTH + 1] = "";
    TestResult testResult = TEST_NONE;

    ModuleComm comm;

    // SCPI commands forwarded to the module (bb3/scpi/dispatch.cpp) and the
    // ones BB3+ sends itself (module-scpi-client.h)
    ModuleScpiTransport scpiTransport;

    // the thread that talks to the module over SCPI in the background
    ModuleClient client;

    Assets *assets;

    // the module metadata, nullptr before the assets are received
    Metadata *getMetadata() const {
        return assets ? modules::getMetadata(assets) : nullptr;
    }

    // the module channels (SYSTem:CHANnel:CATalog?, read in start()), the
    // index is the module channel index (ChannelAddress::channelIndex)
    // TODO: free this once we add support to dynamically create/destroy modules
    ModuleChannel **channels;
    unsigned numChannels;

    // the channel with the module channel index, nullptr if none
    ModuleChannel *getChannel(int channelIndex) const {
        return channelIndex >= 0 && channelIndex < (int)numChannels ? channels[channelIndex] : nullptr;
    }

    uint8_t *moduleFields;
    unsigned moduleFieldsSize;

    // setModuleField can be called from the GUI thread, so it only stores the
    // value and marks the field dirty. Dirty fields are queued for sending
    // in queueFields(), from the control thread. moduleFieldsMutex protects
    // moduleFields, moduleFieldsDirty and their sizes: a reload (reload())
    // replaces them, so the field of the metadata taken before the lock is
    // checked against them under the lock (fieldValueLocked).
    bool *moduleFieldsDirty;
    unsigned moduleFieldsCount;
    // The module sent the value or it was set here since the metadata was read, before it the value
    // is 0. Also under moduleFieldsMutex.
    std::vector<bool> moduleFieldsKnown;
    std::mutex moduleFieldsMutex;

    // The value of the field in moduleFields, nullptr if the field isn't in
    // the buffer (the metadata was taken before a reload). Under
    // moduleFieldsMutex.
    uint8_t *fieldValueLocked(int fieldIndex, const ModuleFieldMetadata *moduleField) {
        if (!moduleFields || fieldIndex < 0 || (unsigned)fieldIndex >= moduleFieldsCount ||
            moduleField->offset + moduleField->size > moduleFieldsSize) {
            return nullptr;
        }
        return moduleFields + moduleField->offset;
    }

    // Sync requests (BB3_RECORD_TAG_SYNC_REQUEST received, BB3+
    // requests), counted. tick() sends sync when syncRequestSeq
    // changed since syncSentSeq, syncDoneSeq is syncSentSeq after
    // the pulse.
    std::atomic<uint32_t> syncRequestSeq{0};
    uint32_t syncSentSeq = 0;
    std::atomic<uint32_t> syncDoneSeq{0};

    // The module actions the module pages ran (queueAction, GUI thread), not
    // sent yet: queueFields (control thread) sends them with
    // BB3_RECORD_TAG_ACTION after the module fields set before them.
    // actionsMutex protects them.
    struct PendingAction {
        uint16_t action; // index in actionNames of the metadata
        int32_t index;
    };
    static const unsigned MAX_PENDING_ACTIONS = 8;
    PendingAction pendingActions[MAX_PENDING_ACTIONS];
    unsigned numPendingActions = 0;
    std::mutex actionsMutex;

    // BB3_RECORD_TAG_INHIBIT last sent, 0xFF - not sent yet (sent again after
    // resync)
    uint8_t inhibitSent = 0xFF;
    // BB3_RECORD_TAG_ALL_OUTPUTS_OFF is to be sent
    std::atomic<bool> allOutputsOffPending{false};

    // The coupling role (bb3_coupling_role_t, coupling.h): set by the
    // coupling service, sent with BB3_RECORD_TAG_COUPLING when it changes
    // (couplingRoleSent, 0xFF - not sent yet, sent again after resync), the
    // role the module confirmed (BB3_RECORD_TAG_COUPLING_ACK, 0xFF - none)
    // and syncRequestSeq when it came: the outputs the module switched off
    // are off after the sync pulse of that request.
    std::atomic<uint8_t> couplingRole{BB3_COUPLING_ROLE_NONE};
    std::atomic<uint8_t> couplingType{BB3_COUPLING_TYPE_NONE}; // bb3_coupling_type_t, sent with the role
    uint8_t couplingRoleSent = 0xFF;
    uint8_t couplingTypeSent = 0xFF;
    std::atomic<uint8_t> couplingRoleAck{0xFF};
    std::atomic<uint32_t> couplingRoleAckSyncSeq{0};

    // BB3_RECORD_TAG_DATETIME is to be sent (after a connect or resync), the
    // value last sent and the millis() when, the last check of the clock
    std::atomic<bool> dateTimeRequested{true};
    uint32_t dateTimeSent = 0;
    uint32_t dateTimeSentMs = 0;
    uint32_t dateTimeCheckMs = 0;

    // Set when the module responded, see start(): the assets, the channels and
    // the module fields are set, the client thread runs. The module has
    // firmware: a module without it is never started.
    std::atomic<bool> started{false};

    // The module answered, but it isn't started: its firmware description has
    // another layout than the one BB3+ knows (MODULE_METADATA_VERSION), or its
    // assets came without a description (AssetsRead::isUpdateNeeded). The slot
    // shows that a firmware update is needed, the rest of BB3+ takes it as a
    // module that is not started.
    std::atomic<bool> firmwareUpdateNeeded{false};
    // The bridge found the firmware, but its assets didn't arrive or can't be
    // loaded (getAssetsFailure), or the module didn't answer
    // SYSTem:CHANnel:CATalog? or SYSTem:SNO? (or sent channels BB3+ doesn't
    // know, see queryAtStart), or its assets lack a page every module has.
    // It isn't started, the slot is in error, Resync starts it again.
    std::atomic<bool> startFailed{false};
    // one more at the end of each start()
    std::atomic<uint32_t> startCount{0};
    // moduleName and moduleBrand until the module is started
    char moduleNameBuffer[BB3_FIRMWARE_INFO_NAME_SIZE] = "";
    char moduleBrandBuffer[BB3_FIRMWARE_INFO_NAME_SIZE] = "";

    // An error in the module flow that the flow didn't catch (onFlowError):
    // the flow stops, the module gets *RST and the slot is put in error.
    // Set in the GUI thread, cleared by the resync in tick(), which has the
    // GUI thread start the flow again (flowRestartPending).
    std::atomic<bool> flowError{false};
    char flowErrorMessage[256];
    // GUI thread: stopFlowAfterError is to be called
    bool flowStopPending = false;
    // the resync after a flow error: the GUI thread starts the flow again (the
    // global variables have their initial values, as after *RST the module)
    std::atomic<bool> flowRestartPending{false};
    // the module thread sent *RST and the sync after it, tick() puts the slot
    // in error
    std::atomic<bool> flowErrorResetDone{false};

    // Firmware update of a module (system_update.h): no frames are exchanged
    // with the module and the devices of its link are closed, a started
    // module is in error. Requested by stopLink, done in tick() (control
    // thread), until resumeLink.
    std::atomic<bool> linkStopRequested{false};
    std::atomic<bool> linkStopped{false};

    // sample streams and YT histories of the sampled module fields
    FieldStreams fieldStreams;

    // the traces of the trace fields (Chart widget)
    ModuleTraces traces;

    Module();

    void setEnabled(bool value);

    TestResult getTestResult();
    void setTestResult(TestResult testResult);

    // the module responded, see started
    bool isStarted() const {
        return started;
    }
    // frames can be exchanged with the module now: it is started and the
    // slot is not in error
    bool canTalk() const {
        return started && comm.bridgeContext && !comm.slotInError;
    }
    // the serial number from the module, "N/A" if none
    const char *getSerialNumber() const {
        return serialNumber[0] ? serialNumber : "N/A";
    }

    void boot();
    void start();
    const char *queryAtStart(ScpiResult &catalog, ScpiResult &serialNumberResult, int &serialNumberErr);
    const char *getAssetsFailure(const AssetsRead &read);
    // the identity of the module and the default label of the slot, from the
    // description of its firmware
    void setIdentity();
    // The Resync button (GUI thread). A started module in error with
    // checkAssets (the button, DEBUg:MODule:RESYnc) is checked for other
    // assets in the background first (startReloadCheck), e.g. after its
    // firmware was flashed over SWD.
    void resync(bool checkAssets = false);
    void initChannels();
    void tick();

    // Reload: a started module whose firmware now has other assets (pages,
    // flows, fields, SCPI commands) gets them without a restart of BB3+, as
    // long as it has the same type and channels (SYSTem:CHANnel:CATalog?).
    enum ReloadResult {
        // the assets are the same, nothing was done
        RELOAD_SAME,
        // the new assets are in use
        RELOAD_DONE,
        // other assets that can't be used without a restart of BB3+ (another
        // module type or other channels, a layout BB3+ doesn't know, the safe
        // mode): the link stays stopped
        RELOAD_RESTART_NEEDED,
        // the module didn't send its assets
        RELOAD_NO_RESPONSE
    };
    // With the link stopped (stopLink), not from the GUI or the control
    // thread: reads the assets of the module, and if they differ from the
    // ones in use (or force) the GUI thread replaces them (reload()), this
    // waits for it. The assets are asked for until retryTimeoutMs (0: once),
    // the module can still be starting after a firmware update.
    ReloadResult reloadIfAssetsChanged(bool force, uint32_t retryTimeoutMs);
    // stopLink, reloadIfAssetsChanged and resumeLink (not after
    // RELOAD_RESTART_NEEDED) in a thread of its own, with an event for the
    // result; false if a check is already running
    bool startReloadCheck(bool force);
    // GUI thread, before the flow tick: replaces the assets with the ones
    // reloadIfAssetsChanged received
    void reload();
    // GUI thread, before the flow tick: the module is taken out of its slot
    // (module-slot-change.h), its link and its client are stopped. Its pages and
    // flows end, the assets and the buffers are freed later
    // (freeRetiredModuleData). The object itself and its channels stay, without
    // anything large: other threads can have the pointer.
    void retire();
    std::atomic<bool> reloadCheckRunning{false};
    std::atomic<bool> reloadPending{false};
    std::mutex reloadMutex;
    Assets *reloadAssets = nullptr;
    uint32_t reloadAssetsCrc32 = 0;

    // Firmware update (system_update.h), not from the control thread:
    // stopLink waits until the link is stopped (false on timeout),
    // resumeLink resyncs a started module (Module::tick), a module that was
    // not started is started by the resync of the GUI thread.
    bool stopLink(uint32_t timeoutMs);
    void resumeLink();
    void doStopLink();
    void registerScpiCommands();
    int getSlotView();
    int getSlotSettingsPageId();
    int getLabelsAndColorsPageId();

    void onFlowError(const char *errorMessage);
    void stopFlowAfterError();
    void resetAfterFlowError();

    void queueFields();
    void queueDateTime();
    void queueModuleFields();
    // GUI thread: the module action (an index in actionNames of the metadata)
    // with the index of the list element of the widget that ran it (-1 if
    // none), for the module; dropped if the module can't talk
    void queueAction(uint16_t action, int32_t index);
    void clearPendingActions();
    // *RST, sent to the module
    void resetConfiguration();
    void resetModule();

    // Persistent global variables of the module flows (not the module fields)
    // stored in the profile: the integer and float variables and the
    // position of the struct:$ScrollbarState variables. Collected in start(),
    // before the flows start: the variables are assigned in place (external
    // assets), so the first assignment clears VALUE_OPTIONS_PERSISTENT.
    struct ProfileVariable {
        // index in assets->flowDefinition->globalVariables
        uint16_t globalVariableIndex;
        // PROFILE_VARIABLE_TYPE_...
        uint8_t type;
    };
    ProfileVariable *profileVariables = nullptr;
    unsigned numProfileVariables = 0;
    void initProfileVariables();
    const char *getProfileVariableName(int profileVariableIndex, char *name, size_t nameSize);
    uint32_t getProfileVariableValue(int profileVariableIndex);
    void setProfileVariableValue(int profileVariableIndex, uint32_t value);

    // profile: the persistent module fields and the persistent global
    // variables (the labels and colors are in labels-and-colors.h)
    void resetProfileToDefaults(uint8_t *buffer);
    void getProfileParameters(uint8_t *buffer);
    void setProfileParameters(uint8_t *buffer, bool mismatch, int recallOptions);
    bool writeProfileProperties(profile::WriteContext &ctx, const uint8_t *buffer);
    bool readProfileProperties(profile::ReadContext &ctx, uint8_t *buffer);

    // index of the module field with the name, -1 if not found (or the assets
    // are not received yet)
    int findModuleField(const char *name);

    // external page id of the module page with the name, EEZ_PAGE_ID_NONE if
    // the module has no such page
    int findPage(const char *name);
    Value getModuleField(int fieldIndex);
    void setModuleField(int fieldIndex, const Value &sourceValue);

    // FieldStreamsOwner: the module field, FIELD_STREAM to the module
    float getFieldStreamsFieldValue(int fieldIndex) override;
    // any thread
    bool isModuleFieldKnown(int fieldIndex);
    void requestFieldStream(uint16_t fieldIndex, uint8_t generation, float period) override;
    // the value of the field from its raw bytes (of the field type)
    Value getModuleFieldValue(ModuleFieldMetadata *moduleField, const uint8_t *raw);
    void onModuleFieldReceived(uint16_t tag, uint8_t *value, uint32_t valueLength);
    // TRACE_DATA (control thread): at the end of a capture the copy of each
    // trace field that shows a trace of it gets the number of the capture
    void onTraceDataReceived(const uint8_t *value, uint32_t valueLength);
    // coupling fields (BB3_FIELD_FLAG_COUPLING_FROM_...): not coupled, written
    // by this module (copied to the partner) or by the partner
    enum CouplingDirection { COUPLING_NONE, COUPLING_WRITE, COUPLING_READ };
    CouplingDirection getCouplingDirection(ModuleFieldMetadata *moduleField);
    void copyCouplingField(ModuleFieldMetadata *moduleField, const uint8_t *value, uint32_t valueLength);

    // debug log
    void logBoot(const char *bridgeName, bool moduleAvailable);
    void logMetadataLine(const char *format, ...);
    void logAssetsMetadata();
    void logChannels();
};

// the module in the slot, nullptr if the slot is empty
Module *getModule(int slotIndex);

// A module that is not disabled needs a firmware update (firmwareUpdateNeeded).
// Until it is done profile 0 is not saved: the settings of the module would be
// lost.
bool isFirmwareUpdateNeeded();

Value getModuleField(uint32_t moduleFieldId);
void setModuleField(uint32_t moduleFieldId, const Value &sourceValue);
// flow::executeExternalNativeActionHook: a native action of the flow of the
// assets. A module action of a module flow (from MODULE_ACTION_INDEX_FIRST)
// is queued for the module (Module::queueAction), with the index of the list
// element from the widget event (inputValue). False if it isn't a module
// action.
bool executeModuleAction(Assets *assets, int nativeActionIndex, const Value &inputValue);
// YT history of the module field, see flow::getModuleFieldYtHistoryHook
bool getModuleFieldYtHistory(uint32_t moduleFieldId, uint32_t endPosition, flow::YtHistoryValue *values, uint32_t count, uint32_t &position, float &period);
// trace of the module trace field, see flow::getModuleTraceHook
bool getModuleTrace(uint32_t moduleFieldId, int16_t *points, uint16_t maxPoints, uint16_t &numPoints, uint32_t &capture);

// The module field the flow data of a widget refers to (e.g. an Input of a
// module page): the type of its module and its name (in the module metadata,
// valid while the module keeps its assets). False if it isn't a module field.
// GUI thread.
bool getWidgetModuleField(const gui::WidgetCursor &widgetCursor, int16_t dataId, uint16_t &moduleType, const char *&fieldName);

// the slot of the module the assets (its flows) belong to, -1 if none
int findModuleSlot(Assets *assets);
// An error in a flow that the flow didn't catch (flow::onFlowErrorHook), false
// if the flow is not of a module
bool onFlowError(Assets *assets, const char *errorMessage);
// GUI thread, before the flow tick and not while rendering: the rest of
// Module::onFlowError, and the start of the flow after the resync
void updateFlowsAfterError();
// GUI thread, before the flow tick and not while rendering: Module::reload of
// the modules whose new assets are received
void reloadPendingModules();
// GUI thread, after the flow tick: frees what the reloads replaced once
// nothing uses it any more (no flow state, no SCPI table, and a while after
// the reload for the threads that read the metadata or the buffers just
// before it)
void freeRetiredModuleData();

// Sync to the modules in the slots, joined with the other requests
void requestSync(const bool *slots);
// Waits until the sync requested so far to the modules in the slots is done
// (its pulse), false on timeout. Not from the control thread.
bool waitSync(const bool *slots, uint32_t timeoutMs);
// The time the sync pulse syncSeq rose (seconds of std::chrono::steady_clock,
// the BB3+ time of the push port), false if it is not one of the last
// pulses. Control thread.
bool getSyncPulseTime(uint32_t syncSeq, double &time);

// Transport for the SCPI commands forwarded to the module in the slot,
// nullptr if the module can't receive them now (no module, slot in error).
ModuleScpiTransport *getScpiTransport(int slotIndex);

// SCPI command marked "apply on sync" is executed (bb3/scpi/dispatch.cpp):
// the sync requests of the modules wait until the end, then one sync is
// sent to the requesting and the target modules.
void beginSyncGroup();
void endSyncGroup(const bool *targetSlots);

// BB3+ inhibit input changed, sent to all the modules (BB3_RECORD_TAG_INHIBIT)
void setInhibited(bool inhibited);
// all the module outputs off (BB3_RECORD_TAG_ALL_OUTPUTS_OFF), e.g. power down;
// if onlyPowerChannels, only in the modules with power channels (a power
// channel fault)
void allOutputsOff(bool onlyPowerChannels = false);

} // namespace modules
} // namespace eez
