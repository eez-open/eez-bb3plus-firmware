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

#include <vector>

#include <bb3/module/module.h>
#include <bb3/storage/file_type.h>
#include <bb3/hmi.h>
#include <bb3/scripting/scripting.h>

#include <bb3/firmware.h>
#include <bb3/datetime.h>
#include <bb3/event_queue.h>
#include <bb3/list/list_program.h>
#include <bb3/persist_conf.h>
#include <bb3/platform/platform.h>
#include <bb3/profile.h>
#include <bb3/scpi/scpi.h>
#include <bb3/trigger.h>
#include <bb3/tracking/tracking.h>
#include <bb3/coupling/coupling.h>
#include <bb3/storage/storage.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/edit_mode.h>

#include <bb3/function-generator/function_generator.h>
#include <bb3/module/module-client.h>

#include <bb3/storage/file.h>
#include <bb3/storage/buffered_file.h>

#define CONF_AUTO_NAME_PREFIX "Saved at "

#define CONF_PROFILE_SAVE_TIMEOUT_MS 2000

namespace eez {
namespace profile {

struct List {
    float dwellList[MAX_LIST_LENGTH];
    uint16_t dwellListLength;

    float voltageList[MAX_LIST_LENGTH];
    uint16_t voltageListLength;

    float currentList[MAX_LIST_LENGTH];
    uint16_t currentListLength;

    uint16_t count;
};


static bool g_freeze;
static Parameters g_profilesCache[NUM_PROFILE_LOCATIONS];
static List g_listsProfile0[CH_MAX];
// the lists of MEMORY_LOCATION
static List g_memoryLocationLists[CH_MAX];

////////////////////////////////////////////////////////////////////////////////

static void loadProfileName(int location);
static Parameters *getProfileParametersFromCache(int location);

static void getProfileFilePath(int location, char *filePath, size_t filePathStrLength);

static void resetProfileToDefaults(Parameters &profile);

static void saveState(Parameters &profile, List *lists);
static bool recallState(Parameters &profile, List *lists, int recallOptions, int *err);

static bool saveProfileToFile(const char *filePath, Parameters &profile, List *lists, bool showProgress, int *err);
static bool saveStateToProfile0(bool merge, int *err = nullptr);

enum {
    LOAD_PROFILE_FROM_FILE_OPTION_ONLY_NAME = 0x01
};
static bool loadProfileFromFile(const char *filePath, Parameters &profile, List *lists, int options, bool showProgress, int *err);

static bool doSaveToLastLocation(int *err);
static bool doRecallFromLastLocation(int *err);

static bool isAutoSaveAllowed();
static bool isProfile0Dirty();

////////////////////////////////////////////////////////////////////////////////

void init() {
    for (int profileIndex = 1; profileIndex < NUM_PROFILE_LOCATIONS; profileIndex++) {
        loadProfileName(profileIndex);
    }
}

void saveIfDirty() {
    if (isAutoSaveAllowed() && isProfile0Dirty()) {
        saveStateToProfile0(true);
    }
}

bool saveProfile0(int *err) {
    return saveStateToProfile0(true, err);
}

Parameters *getProfileParameters(int location) {
    return getProfileParametersFromCache(location);
}

////////////////////////////////////////////////////////////////////////////////

bool recallFromLocation(int location) {
    if (location == MEMORY_LOCATION) {
        int err;
        if (!doRecallFromLastLocation(&err)) {
            scpi::generateError(err);
            return false;
        }
        return true;
    }

    return recallFromLocation(location, 0, false, nullptr);
}

bool recallFromLocation(int location, int recallOptions, bool showProgress, int *err) {
    if (location == MEMORY_LOCATION) {
        return doRecallFromLastLocation(err);
    }

    char filePath[MAX_PATH_LENGTH];
    getProfileFilePath(location, filePath, sizeof(filePath));

    Parameters profile;
    resetProfileToDefaults(profile);
    if (!loadProfileFromFile(filePath, profile, g_listsProfile0, 0, showProgress, err)) {
        return false;
    }

    if (location != 0) {
        auto recallProfile = &profile;

        loadProfileParametersToCache(0);
        auto defaultProfile = getProfileParameters(0);

        bool forceDisableOutput = false;

        // the settings of the power channels (the module fields in the slot
        // parameters) are different, or there is no profile 0 to compare with
        for (int i = 0; i < NUM_SLOTS; ++i) {
            if (g_slots[i]->numPowerChannels == 0) {
                continue;
            }
            if (
                !(
                    defaultProfile &&
                    recallProfile->slots[i].parametersAreValid && defaultProfile->slots[i].parametersAreValid &&
                    recallProfile->slots[i].moduleType == defaultProfile->slots[i].moduleType &&
                    memcmp(recallProfile->slots[i].parameters, defaultProfile->slots[i].parameters, sizeof(recallProfile->slots[i].parameters)) == 0
                )
            ) {
                forceDisableOutput = true;
                break;
            }
        }

        if (forceDisableOutput) {
            recallOptions |= profile::RECALL_OPTION_FORCE_DISABLE_OUTPUT;
            event_queue::pushEvent(event_queue::EVENT_WARNING_AUTO_RECALL_VALUES_MISMATCH);
        }

    }

    if (!recallState(profile, g_listsProfile0, recallOptions, err)) {
        return false;
    }

    if (location == 0) {
        if (!(recallOptions & RECALL_OPTION_IGNORE_POWER)) {
            // save to cache
            memcpy(&g_profilesCache[0], &profile, sizeof(profile));
            saveState(g_profilesCache[0], g_listsProfile0);
            g_profilesCache[0].loadStatus = LOAD_STATUS_LOADED;
        }
    } else {
        event_queue::pushEvent(event_queue::EVENT_INFO_RECALL_FROM_PROFILE_0 + location);

        if (isAutoSaveAllowed()) {
            saveStateToProfile0(false);
        }
    }

    return true;
}

bool recallFromFile(const char *filePath, int recallOptions, bool showProgress, int *err) {
    Parameters profile;
    resetProfileToDefaults(profile);
    if (!loadProfileFromFile(filePath, profile, g_listsProfile0, 0, showProgress, err)) {
        return false;
    }

    if (!recallState(profile, g_listsProfile0, recallOptions, err)) {
        return false;
    }

    event_queue::pushEvent(event_queue::EVENT_INFO_RECALL_FROM_FILE);

    if (isAutoSaveAllowed()) {
        saveStateToProfile0(false);
    }

    return true;
}

////////////////////////////////////////////////////////////////////////////////

bool saveToLocation(int location) {
    if (location == MEMORY_LOCATION) {
        int err;
        if (!doSaveToLastLocation(&err)) {
            scpi::generateError(err);
            return false;
        }
        return true;
    }

    return saveToLocation(location, nullptr, false, nullptr);
}

bool saveToLocation(int location, const char *name, bool showProgress, int *err) {
    if (location == MEMORY_LOCATION) {
        return doSaveToLastLocation(err);
    }

    char filePath[MAX_PATH_LENGTH];
    getProfileFilePath(location, filePath, sizeof(filePath));

    Parameters profile;
    memset(&profile, 0, sizeof(Parameters));
    saveState(profile, nullptr);
    if (name) {
        stringCopy(profile.name, sizeof(profile.name), name);
    }

    if (!saveProfileToFile(filePath, profile, nullptr, showProgress, err)) {
        return false;
    }

    // save to cache, it is the file now (without LOAD_STATUS_LOADED the next
    // query would load the file again and see no valid profile until then)
    memcpy(&g_profilesCache[location], &profile, sizeof(profile));
    g_profilesCache[location].loadStatus = LOAD_STATUS_LOADED;

    return true;
}

bool saveToFile(const char *filePath, bool showProgress, int *err) {
    Parameters profile;
    memset(&profile, 0, sizeof(Parameters));
    saveState(profile, nullptr);
    return saveProfileToFile(filePath, profile, nullptr, showProgress, err);
}

////////////////////////////////////////////////////////////////////////////////

bool importFileToLocation(const char *filePath, int location, bool showProgress, int *err) {
    char profileFilePath[MAX_PATH_LENGTH];
    getProfileFilePath(location, profileFilePath, sizeof(profileFilePath));
    if (storage::copyFile(filePath, profileFilePath, true, err)) {
        loadProfileParametersToCache(location);
        return true;
    }
    return false;
}

bool exportLocationToFile(int location, const char *filePath, bool showProgress, int *err) {
    char profileFilePath[MAX_PATH_LENGTH];
    getProfileFilePath(location, profileFilePath, sizeof(profileFilePath));
    return storage::copyFile(profileFilePath, filePath, true, err);
}

////////////////////////////////////////////////////////////////////////////////

bool deleteLocation(int location, bool showProgress, int *err) {
    if (location > 0 && location < NUM_PROFILE_LOCATIONS) {
        if (location == persist_conf::getProfileAutoRecallLocation()) {
            persist_conf::setProfileAutoRecallLocation(0);
        }

        g_profilesCache[location].flags.isValid = false;

        char filePath[MAX_PATH_LENGTH];
        getProfileFilePath(location, filePath, sizeof(filePath));
        if (!storage::exists(filePath, err)) {
            return true;
        }

        if (!storage::deleteFile(filePath, err)) {
            return false;
        }

        return true;
    } else {
        *err = SCPI_ERROR_EXECUTION_ERROR;
        return false;
    }
}

bool deleteAllLocations(int *err) {
    for (int i = 1; i < NUM_PROFILE_LOCATIONS; ++i) {
        if (!deleteLocation(i, false, err)) {
            return false;
        }
    }

    return true;
}

////////////////////////////////////////////////////////////////////////////////

bool isLoaded(int location) {
    if (location >= 0 && location < NUM_PROFILE_LOCATIONS) {
        if (g_profilesCache[location].loadStatus == LOAD_STATUS_LOADED) {
            return true;
        }
        loadProfileParametersToCache(location);
    }
    return false;
}

bool isValid(int location) {
    // the state kept in memory (*SAV 10)
    if (location == MEMORY_LOCATION) {
        return g_profilesCache[MEMORY_LOCATION].flags.isValid;
    }
    if (location >= 0 && location < NUM_PROFILE_LOCATIONS) {
        Parameters *profile = getProfileParametersFromCache(location);
        if (profile) {
            return profile->flags.isValid;
        }
    }
    return false;
}

////////////////////////////////////////////////////////////////////////////////

void getSaveName(int location, char *name, size_t nameLength) {
    Parameters *profile = getProfileParametersFromCache(location);

    if (!profile || !profile->flags.isValid || strncmp(profile->name, CONF_AUTO_NAME_PREFIX, strlen(CONF_AUTO_NAME_PREFIX)) == 0) {
        stringCopy(name, nameLength, CONF_AUTO_NAME_PREFIX);
        datetime::getDateTimeAsString(name + strlen(CONF_AUTO_NAME_PREFIX), nameLength - strlen(CONF_AUTO_NAME_PREFIX));
    } else {
        stringCopy(name, nameLength, profile->name);
    }
}


////////////////////////////////////////////////////////////////////////////////

bool setName(int location, const char *name, bool showProgress, int *err) {
    if (location > 0 && location < NUM_PROFILE_LOCATIONS) {
        Parameters *profileFromCache = getProfileParametersFromCache(location);
        if (profileFromCache && profileFromCache->flags.isValid) {

            char filePath[MAX_PATH_LENGTH];
            getProfileFilePath(location, filePath, sizeof(filePath));

            // the lists of the file are written back unchanged (a channel
            // without lists in the file gets empty ones)
            std::vector<List> lists(CH_MAX);

            Parameters profile;
            resetProfileToDefaults(profile);
            if (!loadProfileFromFile(filePath, profile, lists.data(), 0, false, err)) {
                return false;
            }

            memcpy(&profile, profileFromCache, sizeof(profile));
            if (name) {
                stringCopy(profile.name, sizeof(profile.name), name);
            }

            if (!saveProfileToFile(filePath, profile, lists.data(), showProgress, err)) {
                return false;
            }

            memcpy(profileFromCache, &profile, sizeof(profile));

            return true;
        }
    }

    *err = SCPI_ERROR_EXECUTION_ERROR;
    return false;
}

void getName(int location, char *name, int count) {
    if (location >= 0 && location < NUM_PROFILE_LOCATIONS) {
        if (g_profilesCache[location].flags.isValid) {
            stringCopy(name, count, g_profilesCache[location].name);
            return;
        }
    }
    if (location > 0) {
        stringCopy(name, count, "--Empty--");
    } else {
        stringCopy(name, count, "--Never used--");
    }
}

////////////////////////////////////////////////////////////////////////////////

bool getFreezeState() {
    return g_freeze;
}

void setFreezeState(bool value) {
    g_freeze = value;
}

////////////////////////////////////////////////////////////////////////////////

void loadProfileParametersToCache(int location) {
    using namespace eez::scpi;

    if (g_isBooted && !isBackgroundThread()) {
        if (g_profilesCache[location].loadStatus == LOAD_STATUS_LOADING) {
            return;
        }

        g_profilesCache[location].loadStatus = LOAD_STATUS_LOADING;

        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_LOAD_PROFILE, location);
    } else {
        char filePath[MAX_PATH_LENGTH];
        getProfileFilePath(location, filePath, sizeof(filePath));
        int err;
        if (!loadProfileFromFile(filePath, g_profilesCache[location], nullptr, 0, false, &err)) {
            if (err != SCPI_ERROR_FILE_NOT_FOUND) {
                scpi::generateError(err);
            }
        }

        g_profilesCache[location].loadStatus = LOAD_STATUS_LOADED;
    }
}

////////////////////////////////////////////////////////////////////////////////

static void loadProfileName(int location) {
    char filePath[MAX_PATH_LENGTH];
    getProfileFilePath(location, filePath, sizeof(filePath));
    int err;
    if (!loadProfileFromFile(filePath, g_profilesCache[location], nullptr, LOAD_PROFILE_FROM_FILE_OPTION_ONLY_NAME, false, &err)) {
        if (err != SCPI_ERROR_FILE_NOT_FOUND) {
            scpi::generateError(err);
        }
    }
    g_profilesCache[location].loadStatus = LOAD_STATUS_ONLY_NAME;
}

static Parameters *getProfileParametersFromCache(int location) {
    if (location >= 0 && location < MEMORY_LOCATION) {
        if (g_profilesCache[location].loadStatus == LOAD_STATUS_LOADED) {
            Parameters *profile = &g_profilesCache[location];
            if (profile->flags.isValid) {
                return profile;
            }
        } else {
            loadProfileParametersToCache(location);
        }
    }
    return nullptr;
}

////////////////////////////////////////////////////////////////////////////////

static void getProfileFilePath(int location, char *filePath, size_t filePathStrLength) {
    snprintf(filePath, filePathStrLength, "%s%s%d%s",
        PROFILES_DIR, PATH_SEPARATOR, location, getExtensionFromFileType(FILE_TYPE_PROFILE));
}

static void resetProfileToDefaults(Parameters &profile) {
    memset(&profile, 0, sizeof(Parameters));

    for (int i = 0; i < NUM_SLOTS; i++) {
        g_slots[i]->resetProfileToDefaults((uint8_t *)profile.slots[i].parameters);
    }

    for (int i = 0; i < temp_sensor::MAX_NUM_TEMP_SENSORS; ++i) {
        temperature::getDefaultProtection(i, profile.tempProt[i]);
    }

    // POSitive: active high, as after *RST (io_pins::reset)
    for (int i = 0; i < NUM_IO_PINS; i++) {
        profile.ioPins[i].polarity = io_pins::POLARITY_POSITIVE;
    }

    profile.uartMode = uart::UART_MODE_BUFFER;
    profile.uartBaudRate = uart::DEFAULT_BAUD_RATE;
    profile.uartDataBits = 8;
    profile.uartStopBits = 1;
    profile.uartParity = 1;

    profile.flags.triggerInitiateAll = 1;

	function_generator::resetProfileParameters(profile);
    scripting::resetProfileParameters(profile);
}

static bool repositionSlotsInProfileToMatchCurrentSlotsConfiguration(Parameters &profile) {
    bool profileSlotAlreadyUsed[NUM_SLOTS];
    int slotsMap[NUM_SLOTS];
    for (int i = 0; i < NUM_SLOTS; i++) {
        profileSlotAlreadyUsed[i] = false;
        slotsMap[i] = -1;
    }

    for (int i = 0; i < NUM_SLOTS; i++) {
        if (
            profile.slots[i].parametersAreValid &&
            profile.slots[i].moduleType == g_slots[i]->moduleType
        ) {
            profileSlotAlreadyUsed[i] = true;
            slotsMap[i] = i;
        } else {
            break;
        }
    }

    for (int i = 0; i < NUM_SLOTS; i++) {
        if (slotsMap[i] == -1) {
            for (int j = 0; j < NUM_SLOTS; j++) {
                if (
                    !profileSlotAlreadyUsed[j] &&
                    profile.slots[j].parametersAreValid &&
                    profile.slots[j].moduleType == g_slots[i]->moduleType
                ) {
                    profileSlotAlreadyUsed[j] = true;
                    slotsMap[i] = j;
                    break;
                }
            }
        }
    }

    for (int i = 0; i < NUM_SLOTS; i++) {
        if (slotsMap[i] == -1) {
            for (int j = 0; j < NUM_SLOTS; j++) {
                if (!profileSlotAlreadyUsed[j] && !profile.slots[j].parametersAreValid) {
                    profileSlotAlreadyUsed[j] = true;
                    slotsMap[i] = j;
                    break;
                }
            }
        }
    }

    for (int i = 0; i < NUM_SLOTS; i++) {
        if (slotsMap[i] == -1) {
            for (int j = 0; j < NUM_SLOTS; j++) {
                if (!profileSlotAlreadyUsed[j]) {
                    profileSlotAlreadyUsed[j] = true;
                    slotsMap[i] = j;
                    break;
                }
            }
        }
    }

    bool mismatch = false;

    for (int i = 0; i < NUM_SLOTS - 1; i++) {
        if (slotsMap[i] != i) {
            for (int j = i + 1; j < NUM_SLOTS; j++) {
                if (slotsMap[j] == i) {
                    mismatch = true;

                    int a = slotsMap[i];
                    int b = slotsMap[j];

                    SlotParameters slotParameters;
                    memcpy(&slotParameters, &profile.slots[a], sizeof(SlotParameters));
                    memcpy(&profile.slots[a], &profile.slots[b], sizeof(SlotParameters));
                    memcpy(&profile.slots[b], &slotParameters, sizeof(SlotParameters));

                    slotsMap[j] = slotsMap[i];
                    slotsMap[i] = i;
                    break;
                }
            }
        }
    }

    return mismatch;
}

////////////////////////////////////////////////////////////////////////////////

static void saveState(Parameters &profile, List *lists) {
    profile.flags.powerIsUp = g_powerIsUp;

    for (int i = 0; i < NUM_SLOTS; ++i) {
        profile.slots[i].moduleType = g_slots[i]->moduleType;
        profile.slots[i].moduleRevision = g_slots[i]->moduleRevision;
        profile.slots[i].parametersAreValid = 1;
        labels_and_colors::getSlotProfileParameters(i, profile.slots[i].labelsAndColors);
        g_slots[i]->getProfileParameters((uint8_t *)profile.slots[i].parameters);
    }

    for (int i = 0; i < CH_NUM; ++i) {
        labels_and_colors::getPowerChannelProfileParameters(i, profile.powerChannels[i]);
    }

    profile.trackingGroup = tracking::getGroup();
    profile.couplingType = coupling::getType();

    if (lists) {
        for (int i = 0; i < CH_NUM; ++i) {
            auto &list = lists[i];
            memcpy(list.dwellList, list::getDwellList(i, &list.dwellListLength), sizeof(list.dwellList));
            memcpy(list.voltageList, list::getVoltageList(i, &list.voltageListLength), sizeof(list.voltageList));
            memcpy(list.currentList, list::getCurrentList(i, &list.currentListLength), sizeof(list.currentList));
            list.count = list::getListCount(i);
        }
    }

    for (int i = 0; i < temp_sensor::MAX_NUM_TEMP_SENSORS; ++i) {
        if (i < temp_sensor::NUM_TEMP_SENSORS) {
            memcpy(profile.tempProt + i, &temperature::sensors[i].prot_conf, sizeof(temperature::ProtectionConfiguration));
        } else {
            temperature::getDefaultProtection(i, profile.tempProt[i]);
        }
    }

    profile.flags.triggerContinuousInitializationEnabled = trigger::g_triggerContinuousInitializationEnabled;
    profile.flags.triggerInitiateAll = trigger::g_triggerInitiateAll;
    profile.triggerSource = trigger::g_triggerSource;
    profile.triggerDelay = trigger::g_triggerDelay;

    memcpy(profile.ioPins, io_pins::g_ioPins, sizeof(profile.ioPins));
    memcpy(profile.ioPinsPwmFrequency, io_pins::g_pwmFrequency, sizeof(profile.ioPinsPwmFrequency));
    memcpy(profile.ioPinsPwmDuty, io_pins::g_pwmDuty, sizeof(profile.ioPinsPwmDuty));
    profile.uartMode = io_pins::g_uartMode;
    profile.uartBaudRate = io_pins::g_uartBaudRate;
    profile.uartDataBits = io_pins::g_uartDataBits;
    profile.uartStopBits = io_pins::g_uartStopBits;
    profile.uartParity = io_pins::g_uartParity;

    eez::gui::edit_mode_step::getProfileParameters(profile);

	function_generator::getProfileParameters(profile);
    scripting::getProfileParameters(profile);

    profile.flags.isValid = true;
}

static struct {
    Parameters *profile;
    List *lists;
    int recallOptions;
    int *err;
    bool result;
    bool isDone;
} g_recallStateParams;

void recallStateFromControlThread() {
    g_recallStateParams.result = recallState(*g_recallStateParams.profile, g_recallStateParams.lists, g_recallStateParams.recallOptions, g_recallStateParams.err);
    g_recallStateParams.isDone = true;
}

// the leader's fields of the profile, sent again when the coupling of the
// profile is made (control thread)
static uint32_t g_couplingLeaderParameters[MAX_SLOT_PARAMETERS_SIZE / 4];
static int g_couplingLeaderRecallOptions;

static void onCouplingRestored() {
    g_slots[0]->setProfileParameters((uint8_t *)g_couplingLeaderParameters, false, g_couplingLeaderRecallOptions);
}

static bool recallState(Parameters &profile, List *lists, int recallOptions, int *err) {
    if (g_isBooted && !isControlThread()) {
        // the modules get ABOR now (here the module jobs run at once), before
        // the module fields of the profile: a module refuses some of them while
        // its trigger is initiated or runs (e.g. the DCP405+ current range)
        trigger::abort();

        g_recallStateParams.profile = &profile;
        g_recallStateParams.lists = lists;
        g_recallStateParams.recallOptions = recallOptions;
        g_recallStateParams.err= err;
        g_recallStateParams.isDone = false;
        sendMessageToControlThread(CONTROL_MESSAGE_RECALL_STATE);
        while (!g_recallStateParams.isDone) {
            sleepMs(1);
        }
        // the module commands the control thread posted (e.g. the outputs off)
        // and the coupling of the profile
        if (!(recallOptions & RECALL_OPTION_NO_WAIT_FOR_MODULES)) {
            modules::waitForModuleJobs();
            coupling::waitUntilSwitched();
        }
        return g_recallStateParams.result;
    }

    if (!(recallOptions & RECALL_OPTION_IGNORE_POWER)) {
        // the power is always turned on (profile.flags.powerIsUp is not used)
        if (!powerUp()) {
            if (err) {
                *err = SCPI_ERROR_EXECUTION_ERROR;
            }
            return false;
        }
    }

    bool mismatch = false;
    mismatch = repositionSlotsInProfileToMatchCurrentSlotsConfiguration(profile);

    // before the module fields, which are already the same in the channels
    // of the group (not merged again)
    tracking::restoreGroup(mismatch ? 0 : profile.trackingGroup);

    // A series or parallel coupling: the follower doesn't get its fields (the
    // leader drives it), the leader gets them again when it is the leader
    // (becoming the leader resets the module).
    coupling::Type couplingType = mismatch ? coupling::TYPE_NONE : (coupling::Type)profile.couplingType;
    if (profile.slots[0].parametersAreValid) {
        memcpy(g_couplingLeaderParameters, profile.slots[0].parameters, sizeof(g_couplingLeaderParameters));
        g_couplingLeaderRecallOptions = recallOptions;
    }
    coupling::restoreType(couplingType, profile.slots[0].parametersAreValid ? onCouplingRestored : nullptr);

    for (int i = 0; i < NUM_SLOTS; ++i) {
        if (profile.slots[i].parametersAreValid) {
            labels_and_colors::setSlotProfileParameters(i, profile.slots[i].labelsAndColors);
            if (!coupling::isFollowerSlotOfType(couplingType, i)) {
                g_slots[i]->setProfileParameters((uint8_t *)profile.slots[i].parameters, mismatch, recallOptions);
            }
        }
    }

    for (int i = 0; i < CH_NUM; ++i) {
        labels_and_colors::setPowerChannelProfileParameters(i, profile.powerChannels[i]);
        if (recallOptions & RECALL_OPTION_FORCE_DISABLE_OUTPUT) {
            // after the restored module fields: they are put in the frames
            // before the SCPI request, the module applies them first
            power_channels::outputEnable(i, false);
        }
    }


    for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; ++i) {
        memcpy(&temperature::sensors[i].prot_conf, profile.tempProt + i, sizeof(temperature::ProtectionConfiguration));
    }

    trigger::abort();

    for (int i = 0; i < CH_NUM; ++i) {
        auto &list = lists[i];
        list::setDwellList(i, list.dwellList, list.dwellListLength);
        list::setVoltageList(i, list.voltageList, list.voltageListLength);
        list::setCurrentList(i, list.currentList, list.currentListLength);
        list::setListCount(i, list.count);
    }

    trigger::g_triggerContinuousInitializationEnabled = profile.flags.triggerContinuousInitializationEnabled;
    trigger::g_triggerInitiateAll = profile.flags.triggerInitiateAll;
    trigger::g_triggerSource = profile.triggerSource <= trigger::SOURCE_PIN3 ? (trigger::Source)profile.triggerSource : trigger::SOURCE_IMMEDIATE;
    trigger::g_triggerDelay = profile.triggerDelay;

    memcpy(io_pins::g_ioPins, profile.ioPins, sizeof(profile.ioPins));
    // no function on a pin that doesn't have it or can't be used, UART on
    // both of its pins or on none
    for (int pin = 0; pin < NUM_IO_PINS; pin++) {
        unsigned function = io_pins::g_ioPins[pin].function;
        if (!io_pins::isFunctionAllowed(pin, function) || function == io_pins::FUNCTION_PWM ||
            (function != io_pins::FUNCTION_NONE && !platform::isPinAvailable(pin))) {
            io_pins::g_ioPins[pin].function = io_pins::FUNCTION_NONE;
        }
    }
    if ((io_pins::g_ioPins[DIN1].function == io_pins::FUNCTION_UART) != (io_pins::g_ioPins[DOUT1].function == io_pins::FUNCTION_UART)) {
        io_pins::g_ioPins[DIN1].function = io_pins::FUNCTION_NONE;
        io_pins::g_ioPins[DOUT1].function = io_pins::FUNCTION_NONE;
    }
    memcpy(io_pins::g_pwmFrequency, profile.ioPinsPwmFrequency, sizeof(profile.ioPinsPwmFrequency));
    memcpy(io_pins::g_pwmDuty, profile.ioPinsPwmDuty, sizeof(profile.ioPinsPwmDuty));
    io_pins::g_uartMode = (uart::UartMode)profile.uartMode;
    io_pins::g_uartBaudRate = uart::getBaudRateIndex(profile.uartBaudRate) != -1 ? profile.uartBaudRate : uart::DEFAULT_BAUD_RATE;
    io_pins::g_uartDataBits = profile.uartDataBits >= 6 && profile.uartDataBits <= 8 ? profile.uartDataBits : 8;
    io_pins::g_uartStopBits = profile.uartStopBits >= 1 && profile.uartStopBits <= 2 ? profile.uartStopBits : 1;
    io_pins::g_uartParity = profile.uartParity <= 2 ? profile.uartParity : 0;
    io_pins::refresh();

    eez::gui::edit_mode_step::setProfileParameters(profile);

	function_generator::setProfileParameters(profile);
    scripting::setProfileParameters(profile);

    return true;
}

////////////////////////////////////////////////////////////////////////////////

WriteContext::WriteContext(storage::File &file_)
    : file(file_)
{
}

bool WriteContext::group(const char *groupName) {
    char line[256 + 1];
    snprintf(line, sizeof(line), "[%s]\n", groupName);
    return file.write((uint8_t *)line, strlen(line));
}

bool WriteContext::group(const char *groupNamePrefix, unsigned int index) {
    char line[256 + 1];
    snprintf(line, sizeof(line), "[%s%d]\n", groupNamePrefix, index);
    return file.write((uint8_t *)line, strlen(line));
}

bool WriteContext::property(const char *propertyName, int value) {
    char line[256 + 1];
    snprintf(line, sizeof(line), "\t%s=%d\n", propertyName, (int)value);
    return file.write((uint8_t *)line, strlen(line));
}

bool WriteContext::property(const char *propertyName, unsigned int value) {
    char line[256 + 1];
    snprintf(line, sizeof(line), "\t%s=%u\n", propertyName, (unsigned int)value);
    return file.write((uint8_t *)line, strlen(line));
}

bool WriteContext::property(const char *propertyName, int64_t value) {
    char line[256 + 1];
    snprintf(line, sizeof(line), "\t%s=%lld\n", propertyName, (long long)value);
    return file.write((uint8_t *)line, strlen(line));
}

bool WriteContext::property(const char *propertyName, uint64_t value) {
    char line[256 + 1];
    snprintf(line, sizeof(line), "\t%s=%llu\n", propertyName, (unsigned long long)value);
    return file.write((uint8_t *)line, strlen(line));
}

bool WriteContext::property(const char *propertyName, float value) {
    char line[256 + 1];
    snprintf(line, sizeof(line), "\t%s=%g\n", propertyName, value);
    return file.write((uint8_t *)line, strlen(line));
}

bool WriteContext::property(const char *propertyName, double value) {
    char line[256 + 1];
    snprintf(line, sizeof(line), "\t%s=%.17g\n", propertyName, value);
    return file.write((uint8_t *)line, strlen(line));
}

bool WriteContext::property(const char *propertyName, const char *str) {
    char line[256 + 1];
    snprintf(line, sizeof(line), "\t%s=\"", propertyName);
    if (!file.write((uint8_t *)line, strlen(line))) {
        return false;
    }

    for (; *str; str++) {
        if (*str == '"') {
            if (!file.write((uint8_t *)"\\\"", 2)) {
                return false;
            }
        } else if (*str == '\\') {
            if (!file.write((uint8_t *)"\\\\", 2)) {
                return false;
            }
        } else {
            if (!file.write((uint8_t *)str, 1)) {
                return false;
            }
        }
    }

    if (!file.write((uint8_t *)"\"\n", 2)) {
        return false;
    }

    return true;
}

bool WriteContext::property(
    const char *propertyName,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength
) {
    char line[256 + 1];
    snprintf(line, sizeof(line), "\t%s=```\n", propertyName);
    if (!file.write((uint8_t *)line, strlen(line))) {
        return false;
    }

    if (!list::saveList(file, dwellList, dwellListLength, voltageList, voltageListLength, currentList, currentListLength, false)) {
        return false;
    }

    snprintf(line, sizeof(line), "```\n");
    if (!file.write((uint8_t *)line, strlen(line))) {
        return false;
    }

    return true;
}

bool WriteContext::flush() {
    return file.flush();
}

////////////////////////////////////////////////////////////////////////////////

static bool profileWrite(WriteContext &ctx, const Parameters &parameters, List *lists, bool showProgress) {
    size_t processedSoFar = 0;
    static const int CH_PROGRESS_WEIGHT = 20;
    static const int TEMP_SENSOR_PROGRESS_WEIGHT = 5;
    size_t totalSize = 2 + CH_MAX * CH_PROGRESS_WEIGHT + temp_sensor::NUM_TEMP_SENSORS * TEMP_SENSOR_PROGRESS_WEIGHT;
    if (showProgress) {
        gui::updateProgressPage(processedSoFar, totalSize);
    }

    ctx.group("system");
    WRITE_PROPERTY("powerIsUp", parameters.flags.powerIsUp);
    WRITE_PROPERTY("profileName", parameters.name);
    WRITE_PROPERTY("trackingGroup", parameters.trackingGroup);
    WRITE_PROPERTY("couplingType", parameters.couplingType);

    if (showProgress) {
        processedSoFar++;
        gui::updateProgressPage(1, totalSize);
    }

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        auto &slot = parameters.slots[slotIndex];
        if (slot.parametersAreValid) {
            ctx.group("slot", slotIndex + 1);

            WRITE_PROPERTY("moduleType", slot.moduleType);
            WRITE_PROPERTY("moduleRevision", slot.moduleRevision);

            if (!labels_and_colors::writeSlotProfileProperties(ctx, slot.labelsAndColors)) {
                return false;
            }

            if (!g_slots[slotIndex]->writeProfileProperties(ctx, (uint8_t *)slot.parameters)) {
                return false;
            }
        }
    }

    if (showProgress) {
        processedSoFar++;
        gui::updateProgressPage(2, totalSize);
    }

    // the power channels: the label, the color and the lists
    for (int powerChannelIndex = 0; powerChannelIndex < CH_NUM; powerChannelIndex++) {
        ctx.group("ch", powerChannelIndex + 1);

        if (!labels_and_colors::writePowerChannelProfileProperties(ctx, parameters.powerChannels[powerChannelIndex])) {
            return false;
        }

        if (lists) {
            WRITE_LIST_PROPERTY(
                "list",
                lists[powerChannelIndex].dwellList,
                lists[powerChannelIndex].dwellListLength,
                lists[powerChannelIndex].voltageList,
                lists[powerChannelIndex].voltageListLength,
                lists[powerChannelIndex].currentList,
                lists[powerChannelIndex].currentListLength
            );
            WRITE_PROPERTY("listCount", lists[powerChannelIndex].count);
        } else {
            uint16_t dwellListLength;
            float *dwellList = list::getDwellList(powerChannelIndex, &dwellListLength);

            uint16_t voltageListLength;
            float *voltageList = list::getVoltageList(powerChannelIndex, &voltageListLength);

            uint16_t currentListLength;
            float *currentList = list::getCurrentList(powerChannelIndex, &currentListLength);

            WRITE_LIST_PROPERTY(
                "list",
                dwellList,
                dwellListLength,
                voltageList,
                voltageListLength,
                currentList,
                currentListLength
            );
            WRITE_PROPERTY("listCount", list::getListCount(powerChannelIndex));
        }

        if (showProgress) {
            processedSoFar += CH_PROGRESS_WEIGHT;
            gui::updateProgressPage(processedSoFar, totalSize);
        }
    }

    for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; ++i) {
        auto &sensor = temperature::sensors[i];
        if (sensor.isInstalled()) {
            auto &tempSensorProt = parameters.tempProt[i];

            // [tempsensor_SYSMCU], [tempsensor_CM5]
            char groupName[32];
            snprintf(groupName, sizeof(groupName), "tempsensor_%s", sensor.getName());
            ctx.group(groupName);

            WRITE_PROPERTY("delay", tempSensorProt.delay);
            WRITE_PROPERTY("level", tempSensorProt.level);
            WRITE_PROPERTY("state", tempSensorProt.state);
        }

        if (showProgress) {
            processedSoFar += TEMP_SENSOR_PROGRESS_WEIGHT;
            gui::updateProgressPage(processedSoFar, totalSize);
        }
    }

    ctx.group("trigger");
    WRITE_PROPERTY("continuousInitializationEnabled", parameters.flags.triggerContinuousInitializationEnabled);
    WRITE_PROPERTY("initiateAllEnabled", parameters.flags.triggerInitiateAll);
    WRITE_PROPERTY("source", parameters.triggerSource);
    WRITE_PROPERTY("delay", parameters.triggerDelay);

    for (int i = 0; i < NUM_IO_PINS; ++i) {
        ctx.group("io_pin", i + 1);
        WRITE_PROPERTY("function", parameters.ioPins[i].function);
        WRITE_PROPERTY("polarity", parameters.ioPins[i].polarity);
        WRITE_PROPERTY("state", parameters.ioPins[i].state);
        if (i >= DOUT1) {
            WRITE_PROPERTY("pwmFrequency", parameters.ioPinsPwmFrequency[i - DOUT1]);
            WRITE_PROPERTY("pwmDuty", parameters.ioPinsPwmDuty[i - DOUT1]);
        }
    }

    ctx.group("uart");
    WRITE_PROPERTY("mode", parameters.uartMode);
    WRITE_PROPERTY("baudRate", parameters.uartBaudRate);
    WRITE_PROPERTY("dataBits", parameters.uartDataBits);
    WRITE_PROPERTY("stopBits", parameters.uartStopBits);
    WRITE_PROPERTY("parity", parameters.uartParity);

    if (!eez::gui::edit_mode_step::writeProfileProperties(ctx, parameters)) {
        return false;
    }

	if (!function_generator::writeProfileProperties(ctx, parameters)) {
		return false;
	}

	if (!scripting::writeProfileProperties(ctx, parameters)) {
		return false;
	}

    return true;
}

static bool saveProfileToFile(const char *filePath, Parameters &profile, List *lists, bool showProgress, int *err) {
    if (!storage::makeParentDir(filePath, err)) {
        if (err) {
            *err = SCPI_ERROR_MASS_STORAGE_ERROR;
        }
        return false;
    }

    uint32_t timeout = millis() + CONF_PROFILE_SAVE_TIMEOUT_MS;
    while (millis() < timeout) {
        storage::File file;

        if (file.open(filePath, storage::File::MODE_CREATE)) {
            WriteContext ctx(file);

            if (profileWrite(ctx, profile, lists, showProgress)) {
                if (ctx.flush()) {
                    file.close();
                    onStorageFileChangeHook(filePath);
                    return true;
                }
            }
        }
    }

    if (err) {
        *err = SCPI_ERROR_MASS_STORAGE_ERROR;
    }
    return false;
}

// With err the error is returned, otherwise it is a SCPI error.
static bool saveStateToProfile0(bool merge, int *err) {
    char filePath[MAX_PATH_LENGTH];
    getProfileFilePath(0, filePath, sizeof(filePath));

    if (!merge) {
        memset(&g_profilesCache[0], 0, sizeof(Parameters));
        memset(g_listsProfile0, 0, CH_MAX * sizeof(List));
    }

    saveState(g_profilesCache[0], g_listsProfile0);

    int saveErr;
    if (!saveProfileToFile(filePath, g_profilesCache[0], g_listsProfile0, false, &saveErr)) {
        if (err) {
            *err = saveErr;
        } else {
            scpi::generateError(saveErr);
        }
        return false;
    }

    return true;
}

////////////////////////////////////////////////////////////////////////////////

ReadContext::ReadContext(storage::File &file_)
    : result(true)
    , file(file_)
{
}

bool ReadContext::doRead(bool (*callback)(ReadContext &ctx, Parameters &parameters, List *lists), Parameters &parameters, List *lists, int options, bool showProgress) {
    size_t totalSize = file.size();

    while (nextProperty()) {
        if (showProgress) {
            gui::updateProgressPage(file.tell(), totalSize);
        }

        if (callback(*this, parameters, lists)) {
            if (!result) {
                return false;
            }
        } else {
            skipPropertyValue();
        }

        if (options & LOAD_PROFILE_FROM_FILE_OPTION_ONLY_NAME) {
            if (strcmp(propertyName, "profileName") == 0) {
                break;
            }
        }
    }

    parameters.flags.isValid = 1;

    return true;
}

// Reads a name until endChar, without the trailing spaces. False if the line
// ends before endChar. A longer name is cut to nameSize - 1 characters.
static bool readName(storage::BufferedFileRead &file, char endChar, char *name, size_t nameSize) {
    size_t length = 0;
    while (true) {
        int c = file.peek();
        if (c == -1 || c == '\r' || c == '\n') {
            return false;
        }

        file.read();

        if (c == endChar) {
            while (length > 0 && (name[length - 1] == ' ' || name[length - 1] == '\t')) {
                length--;
            }
            name[length] = 0;
            return true;
        }

        if (length < nameSize - 1) {
            name[length++] = (char)c;
        }
    }
}

bool ReadContext::nextProperty() {
    while (true) {
        storage::matchZeroOrMoreSpaces(file);
        if (!file.available()) {
            return false;
        }

        if (storage::match(file, '[')) {
            if (!readName(file, ']', groupName, sizeof(groupName))) {
                // the properties after a broken group line are unknown
                groupName[0] = 0;
            }
            storage::skipUntilEOL(file);
        } else if (readName(file, '=', propertyName, sizeof(propertyName))) {
            return true;
        }
        // else a line without '=' is skipped
    }
}

bool ReadContext::matchGroup(const char *groupName_) {
    return strcmp(groupName, groupName_) == 0;
}

bool ReadContext::matchGroup(const char *groupNamePrefix, int &index) {
    auto prefixLength = strlen(groupNamePrefix);
    if (strncmp(groupName, groupNamePrefix, prefixLength) != 0) {
        return false;
    }

    const char *startptr = groupName + prefixLength;
    char *endptr;
    index = strtol(startptr, &endptr, 10);
    return endptr > startptr;
}

bool ReadContext::matchProperty(const char *name) {
    return strcmp(propertyName, name) == 0;
}

bool ReadContext::isValueMissing() {
    while (file.peek() == ' ' || file.peek() == '\t') {
        file.read();
    }
    int c = file.peek();
    return c == -1 || c == '\r' || c == '\n';
}

void ReadContext::skipLine() {
    storage::skipUntilEOL(file);
}

bool ReadContext::property(const char *name, int &value) {
	if (strcmp(propertyName, name) != 0) {
		return false;
	}

	int temp;
	if (storage::match(file, temp)) {
		value = temp;
	} else {
		result = false;
	}

	return true;
}

bool ReadContext::property(const char *name, unsigned int &value) {
    if (strcmp(propertyName, name) != 0) {
        return false;
    }

    unsigned int temp;
    if (storage::match(file, temp)) {
        value = temp;
    } else {
        result = false;
    }

    return true;
}

bool ReadContext::property(const char *name, uint16_t &value) {
    if (strcmp(propertyName, name) != 0) {
        return false;
    }

    unsigned int temp;
    if (storage::match(file, temp)) {
        value = (uint16_t)temp;
    } else {
        result = false;
    }

    return true;
}

bool ReadContext::property(const char *name, uint8_t &value) {
    if (strcmp(propertyName, name) != 0) {
        return false;
    }

    unsigned int temp;
    if (storage::match(file, temp)) {
        value = (uint8_t)temp;
    } else {
        result = false;
    }

    return true;
}

bool ReadContext::property(const char *name, bool &value) {
    if (strcmp(propertyName, name) != 0) {
        return false;
    }

    unsigned int temp;
    if (storage::match(file, temp)) {
        value = temp;
    } else {
        result = false;
    }

    return true;
}

bool ReadContext::property(const char *name, double &value) {
    if (strcmp(propertyName, name) != 0) {
        return false;
    }

    double temp;
    if (storage::match(file, temp)) {
        value = temp;
    } else {
        result = false;
    }

    return true;
}

bool ReadContext::property(const char *name, int64_t &value) {
    if (strcmp(propertyName, name) != 0) {
        return false;
    }

    int64_t temp;
    if (storage::match(file, temp)) {
        value = temp;
    } else {
        result = false;
    }

    return true;
}

bool ReadContext::property(const char *name, uint64_t &value) {
    if (strcmp(propertyName, name) != 0) {
        return false;
    }

    uint64_t temp;
    if (storage::match(file, temp)) {
        value = temp;
    } else {
        result = false;
    }

    return true;
}

bool ReadContext::property(const char *name, float &value) {
    if (strcmp(propertyName, name) != 0) {
        return false;
    }

    float temp;
    if (storage::match(file, temp)) {
        value = temp;
    } else {
        result = false;
    }

    return true;
}

bool ReadContext::property(const char *name, char *str, unsigned int strLength) {
    if (strcmp(propertyName, name) != 0) {
        return false;
    }

    if (!storage::matchQuotedString(file, str, strLength)) {
        result = false;
    }

    return true;
}

bool ReadContext::listProperty(const char *name, int powerChannelIndex, List *lists) {
    if (strcmp(propertyName, name) != 0) {
        return false;
    }

    if (!storage::match(file, "```")) {
        result = false;
    }

    auto &list = lists[powerChannelIndex];
    if (!list::loadList(file, list.dwellList, list.dwellListLength, list.voltageList, list.voltageListLength, list.currentList, list.currentListLength, false)) {
        result = false;
        return true;
    }

    if (!storage::match(file, "```")) {
        result = false;
        return true;
    }


    return true;
}

void ReadContext::skipPropertyValue() {
    if (storage::match(file, "```")) {
        storage::skipUntil(file, "```");
    } else {
        storage::skipUntilEOL(file);
    }
}

////////////////////////////////////////////////////////////////////////////////

static bool profileReadCallback(ReadContext &ctx, Parameters &parameters, List *lists) {
    if (ctx.matchGroup("system")) {
        READ_FLAG("powerIsUp", parameters.flags.powerIsUp);
        READ_STRING_PROPERTY("profileName", parameters.name, PROFILE_NAME_MAX_LENGTH);
        READ_PROPERTY("trackingGroup", parameters.trackingGroup);
        READ_PROPERTY("couplingType", parameters.couplingType);
    }

    int slotIndex;
    if (ctx.matchGroup("slot", slotIndex)) {
        --slotIndex;

        auto &slot = parameters.slots[slotIndex];

        slot.parametersAreValid = 1;

        READ_PROPERTY("moduleType", slot.moduleType);
        READ_PROPERTY("moduleRevision", slot.moduleRevision);

        if (g_slots[slotIndex]->moduleType == slot.moduleType) {
            if (labels_and_colors::readSlotProfileProperties(ctx, slot.labelsAndColors)) {
                return true;
            }
            if (g_slots[slotIndex]->readProfileProperties(ctx, (uint8_t *)slot.parameters)) {
                return true;
            }
        }
    }

    // the power channels: the label, the color and the lists
    int powerChannelIndex;
    if (ctx.matchGroup("dcpsupply.ch", powerChannelIndex) || ctx.matchGroup("ch", powerChannelIndex)) {
        --powerChannelIndex;

        if (powerChannelIndex >= 0 && powerChannelIndex < CH_MAX) {
            if (labels_and_colors::readPowerChannelProfileProperties(ctx, parameters.powerChannels[powerChannelIndex])) {
                return true;
            }
        }

        if (powerChannelIndex < CH_NUM && lists) {
            READ_LIST_PROPERTY("list", powerChannelIndex, lists);
            READ_PROPERTY("listCount", lists[powerChannelIndex].count);
        }
    }

    // the group of a sensor has its name, a group of another sensor is skipped
    for (int tempSensorIndex = 0; tempSensorIndex < temp_sensor::NUM_TEMP_SENSORS; tempSensorIndex++) {
        char groupName[32];
        snprintf(groupName, sizeof(groupName), "tempsensor_%s", temperature::sensors[tempSensorIndex].getName());
        if (ctx.matchGroup(groupName)) {
            auto &tempSensorProt = parameters.tempProt[tempSensorIndex];

            READ_PROPERTY("delay", tempSensorProt.delay);
            READ_PROPERTY("level", tempSensorProt.level);
            READ_PROPERTY("state", tempSensorProt.state);
        }
    }

    if (ctx.matchGroup("trigger")) {
        READ_FLAG("continuousInitializationEnabled", parameters.flags.triggerContinuousInitializationEnabled);
        READ_FLAG("initiateAllEnabled", parameters.flags.triggerInitiateAll);
        READ_PROPERTY("source", parameters.triggerSource);
        READ_PROPERTY("delay", parameters.triggerDelay);
    }

    int ioPinIndex;
    if (ctx.matchGroup("io_pin", ioPinIndex) && ioPinIndex >= 1 && ioPinIndex <= NUM_IO_PINS) {
        --ioPinIndex;

        auto &ioPin = parameters.ioPins[ioPinIndex];

        READ_FLAG("function", ioPin.function);
        READ_FLAG("polarity", ioPin.polarity);
        READ_FLAG("state", ioPin.state);
        if (ioPinIndex >= DOUT1) {
            READ_FLAG("pwmFrequency", parameters.ioPinsPwmFrequency[ioPinIndex - DOUT1]);
            READ_FLAG("pwmDuty", parameters.ioPinsPwmDuty[ioPinIndex - DOUT1]);
        }
    }

    if (ctx.matchGroup("uart")) {
		READ_PROPERTY("mode", parameters.uartMode);
        READ_PROPERTY("baudRate", parameters.uartBaudRate);
        READ_PROPERTY("dataBits", parameters.uartDataBits);
        READ_PROPERTY("stopBits", parameters.uartStopBits);
        READ_PROPERTY("parity", parameters.uartParity);
    }

    if (eez::gui::edit_mode_step::readProfileProperties(ctx, parameters)) {
        return true;
    }

	if (function_generator::readProfileProperties(ctx, parameters)) {
		return true;
	}

	if (scripting::readProfileProperties(ctx, parameters)) {
		return true;
	}

    return false;
}

static bool profileRead(ReadContext &ctx, Parameters &parameters, List *lists, int options, bool showProgress) {
    return ctx.doRead(profileReadCallback, parameters, lists, options, showProgress);
}

static bool loadProfileFromFile(const char *filePath, Parameters &profile, List *lists, int options, bool showProgress, int *err) {
    if (!storage::exists(filePath, NULL)) {
        if (err) {
            *err = SCPI_ERROR_FILE_NOT_FOUND;
        }
        return false;
    }

    storage::File file;

    if (!file.open(filePath, storage::File::MODE_READ)) {
        if (err) {
            *err = SCPI_ERROR_MASS_STORAGE_ERROR;
        }
        return false;
    }

    // the profiles saved without the list count get the default
    // (list::resetChannelList)
    if (lists) {
        for (int i = 0; i < CH_MAX; i++) {
            lists[i].count = 1;
        }
    }

    ReadContext ctx(file);

    bool result = profileRead(ctx, profile, lists, options, showProgress);

    file.close();

    if (!result) {
        if (err) {
            *err = SCPI_ERROR_MASS_STORAGE_ERROR;
        }
        return false;
    }

    return true;
}

////////////////////////////////////////////////////////////////////////////////

static bool doSaveToLastLocation(int *err) {
    memset(&g_profilesCache[MEMORY_LOCATION], 0, sizeof(Parameters));
    saveState(g_profilesCache[MEMORY_LOCATION], g_memoryLocationLists);
    return true;
}

static bool doRecallFromLastLocation(int *err) {
    return recallState(g_profilesCache[MEMORY_LOCATION], g_memoryLocationLists, 0, err);
}

////////////////////////////////////////////////////////////////////////////////

static bool isAutoSaveAllowed() {
    // without a module that needs a firmware update its settings would be lost
    return !g_freeze && persist_conf::devConf.profileAutoRecallEnabled && !platform::isSafeMode() && !modules::isFirmwareUpdateNeeded();
}

static bool isProfile0Dirty() {
    if (!g_autoRecallFinished) {
        return false;
    }

    Parameters profile;
    memcpy(&profile, &g_profilesCache[0], sizeof(profile));
    saveState(profile, nullptr);

    if (memcmp(&profile, &g_profilesCache[0], sizeof(profile)) != 0) {
        return true;
    }

    for (int powerChannelIndex = 0; powerChannelIndex < CH_NUM; powerChannelIndex++) {
        auto &list = g_listsProfile0[powerChannelIndex];

        uint16_t dwellListLength;
        float *dwellList = list::getDwellList(powerChannelIndex, &dwellListLength);
        if (dwellListLength != list.dwellListLength || memcmp(dwellList, list.dwellList, sizeof(list.dwellList)) != 0) {
            return true;
        }

        uint16_t voltageListLength;
        float *voltageList = list::getVoltageList(powerChannelIndex, &voltageListLength);
        if (voltageListLength != list.voltageListLength || memcmp(voltageList, list.voltageList, sizeof(list.voltageList)) != 0) {
            return true;
        }

        uint16_t currentListLength;
        float *currentList = list::getCurrentList(powerChannelIndex, &currentListLength);
        if (currentListLength != list.currentListLength || memcmp(currentList, list.currentList, sizeof(list.currentList)) != 0) {
            return true;
        }

        if (list::getListCount(powerChannelIndex) != list.count) {
            return true;
        }
    }

    return false;
}

} // namespace profile
} // namespace eez
