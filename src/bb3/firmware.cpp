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

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include <eez/core/alloc.h>
#include <eez/core/sound.h>
#include <eez/core/util.h>

#include <eez/gui/gui.h>
#include <eez/gui/touch.h>

#include <eez/core/memory.h>
#include <bb3/firmware.h>
#include <bb3/debug_log.h>
#include <bb3/module/module.h>
#include <bb3/module/module-slot-change.h>
#include <bb3/system.h>
#include <bb3/tasks.h>
#include <bb3/scripting/scripting.h>
#include <bb3/uart.h>
#include <bb3/fan.h>
#include <bb3/fault_alarm.h>
#include <bb3/analysis/remote_analysis.h>
#include <bb3/storage/storage.h>
#include <bb3/serial_scpi.h>
#include <bb3/sound.h>
#include <bb3/ontime.h>
#include <bb3/persist_conf.h>
#include <bb3/datetime.h>
#include <bb3/event_queue.h>
#include <bb3/bb3_fields.h>
#include <bb3/io_pins.h>
#include <bb3/profile.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/tracking/tracking.h>
#include <bb3/coupling/coupling.h>
#include <bb3/list/list_program.h>
#include <bb3/trigger.h>
#include <bb3/temperature.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/function-generator/function_generator.h>
#include <bb3/history/history.h>
#include <bb3/scpi/scpi.h>
#include <bb3/ethernet_scpi.h>
#include <bb3/push/push.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/document.h>
#include <bb3/platform/battery.h>
#include <bb3/platform/ethernet.h>
#include <bb3/platform/encoder.h>
#include <bb3/slot_types.h>
#ifdef EEZ_PLATFORM_SIMULATOR
#include <bb3/platform/simulator/loads_file.h>
#endif

#include <bb3/flow/flow.h>

#include <bb3/sysmcu.h>
#include <bb3/platform/platform.h>
#include <bb3/system_update/firmware_list.h>

#include <atomic>
#include <cstdlib>

#include <string.h>

////////////////////////////////////////////////////////////////////////////////

namespace eez {

bool g_isBooted;
bool g_bootTestSuccess;
std::atomic<bool> g_shutdownInProgress;
std::atomic_bool g_shutdown;

void boot() {
    // first: the configuration and every other file are in the storage
    storage::init();

    eez::initMemory();

    // before the threads are started: also the ones that aren't the GUI thread read the colors
    // of the assets (the history, the push port)
    loadMainAssets(gui::eezAssets, gui::eezAssetsSize);

    uart::init();
    function_generator::init();

    persist_conf::init();

    eez::flow::init();

    serial::initScpi();

    ethernet::initScpi();

    event_queue::init();

    platform::init();

    bb3_fields::init();

    // after bb3_fields::init: it records the fields of BB3+ too
    history::init();

    // after persist_conf::init: the total time is stored in the configuration
    ontime::g_systemCounter.init();

    debug_log::init();

    gui::initHooks();
    
    gui::startThread();

    display::turnOn();

#ifdef EEZ_PLATFORM_SIMULATOR
    modules::checkStoredSlotModules();
#endif

    int numInstalledModules = 0;
    for (uint8_t slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        uint16_t moduleType;
#ifdef EEZ_PLATFORM_SIMULATOR
        // module type selected for the slot is stored in slot_types.txt
        if (!readSlotModuleType(slotIndex, moduleType)) {
            moduleType = MODULE_TYPE_NONE;
        }
#elif EEZ_PLATFORM_CM5_RASPI
        moduleType = (g_emptyDibSlots & (1 << slotIndex)) ? MODULE_TYPE_NONE : MODULE_TYPE_UNKNOWN;
#endif

        g_slots[slotIndex] = modules::createModule(moduleType);
        g_slots[slotIndex]->slotIndex = slotIndex;
        g_slots[slotIndex]->enabled = true;
        labels_and_colors::onModuleNameChanged(slotIndex);

        if (g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE) {
            g_slots[slotIndex]->enabled = persist_conf::isSlotEnabled(slotIndex);
            ontime::g_moduleCounters[slotIndex].init();
            numInstalledModules++;
        }

        g_slots[slotIndex]->boot();
    }

    system_update::scanFirmwareFolders();

    gui::showWelcomePage();

    sound::init();

    serial::init();

    profile::init();

    list::init();

    ethernet::init();
    push::init();

    fan::init();

    temperature::init();

    platform::battery::init();

    trigger::init();

    // TEST

    // the errors of the test are kept for the remote interfaces until
    // powerUp (resetState) ends the power on
    scpi::beginPowerOn();

    g_bootTestSuccess = true;

    g_bootTestSuccess &= testMaster();

    resetState();
    io_pins::refresh();

    // play beep if there is an error during boot procedure
    if (!g_bootTestSuccess) {
        sound::playBeep();
    }

    g_isBooted = true;

    platform::ethernet::startThread();

    startControlThread();
    startBackgroundThread();
    startScpiThread();

    if (g_numMasterErrors > 0) {
		DebugLogError(debug_log::LEVEL_BASIC, "system", "Self-test errors: %s", g_masterErrorMessage);
    }
}

bool testMaster() {
	g_numMasterErrors = 0;
    g_masterErrorMessage[0] = 0;

    if (!fan::test()) {
        g_numMasterErrors++;
        stringAppendString(g_masterErrorMessage, MASTER_ERROR_MESSAGE_SIZE, g_masterErrorMessage[0] ? ", FAN" : "FAN");
    }

    if (!storage::test()) {
        g_numMasterErrors++;
        stringAppendString(g_masterErrorMessage, MASTER_ERROR_MESSAGE_SIZE, g_masterErrorMessage[0] ? ", Storage" : "Storage");
    }

    if (!ethernet::test()) {
        g_numMasterErrors++;
        stringAppendString(g_masterErrorMessage, MASTER_ERROR_MESSAGE_SIZE, g_masterErrorMessage[0] ? ", ETH" : "ETH");
    }

    if (!temperature::test()) {
        g_numMasterErrors++;
        stringAppendString(g_masterErrorMessage, MASTER_ERROR_MESSAGE_SIZE, g_masterErrorMessage[0] ? ", TEMP" : "TEMP");
    }

    if (!platform::battery::test()) {
        g_numMasterErrors++;
        stringAppendString(g_masterErrorMessage, MASTER_ERROR_MESSAGE_SIZE, g_masterErrorMessage[0] ? ", BATT" : "BATT");
    }

	if (g_numMasterErrors > 0) {
		g_masterTestResult = TEST_FAILED;
		return false;
	}

	g_masterTestResult = TEST_OK;
    return true;
}

// *TST?: a module that doesn't run (no firmware, or the slot is in error)
// fails the test
static bool testModules() {
    bool result = true;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        auto module = g_slots[slotIndex];
        if (module->moduleType == MODULE_TYPE_NONE || !module->enabled) {
            continue;
        }
        if (!module->isStarted() || module->getTestResult() == TEST_FAILED) {
            scpi::generateError(SCPI_ERROR_MODULE_FAULT_DETECTED, slotIndex, 0);
            result = false;
        }
    }
    return result;
}

bool doTest() {
    bool testResult = true;

    profile::saveToLocation(profile::MEMORY_LOCATION);
    resetState();
    io_pins::refresh();

    testResult &= testMaster();
    testResult &= testModules();

    initChannels();

    profile::recallFromLocation(profile::MEMORY_LOCATION);

    if (!testResult) {
        sound::playBeep();
    }

    return testResult;
}

bool test() {

    static bool g_testResult;
    static bool g_testFinished;

    if (!isControlThread()) {
        g_testFinished = false;
        
        sendMessageToControlThread(CONTROL_MESSAGE_TEST);
        
        while (!g_testFinished) {
            sleepMs(10);
        }

        return g_testResult;
    } else {
        g_testResult = doTest();
        g_testFinished = true;
        return g_testResult;
    }
}

bool reset() {

    if (!isControlThread()) {
        sendMessageToControlThread(CONTROL_MESSAGE_RESET);
        // the modules got *RST too (the control thread posted it)
        modules::waitForModuleJobs();
        coupling::waitUntilSwitched();
        return true;
    }

    bool result = resetState();
    
    io_pins::refresh();

    return result;
}

void standBy() {
    sendMessageToBackgroundThread(BACKGROUND_MESSAGE_PROFILE_SAVE);

    changePowerState(false);
}

static std::atomic<bool> g_restart;

// The exit code of restart(). The systemd service starts BB3+ again on it
// (RestartForceExitStatus in src/cm5/README.md); shutdown() exits with 0.
static const int RESTART_EXIT_CODE = 10;

int getExitCode() {
    return g_restart ? RESTART_EXIT_CODE : EXIT_SUCCESS;
}

void restart() {
    g_restart = true;
    shutdown();
}

bool isRestarting() {
    return g_restart;
}

static std::atomic<bool> g_powerOff;

// the soft start that may be in progress (ac_power.h) and the off sequence
static const uint32_t AC_POWER_OFF_TIMEOUT_MS = 2000;

static const uint32_t RESET_MODULES_TIMEOUT_MS = 500;

static const uint32_t BACKLIGHT_TIMEOUT_MS = 500;

// the longest sound and the latency of the audio output
static const uint32_t SOUND_FINISH_TIMEOUT_MS = 2000;

void powerOff() {
    g_powerOff = true;
    shutdown();
}

static std::atomic<bool> g_reboot;

void reboot() {
    g_reboot = true;
    shutdown();
}

void shutdown() {

    if (!isControlThread()) {
        gui::showSavingPage();
        sendMessageToControlThread(CONTROL_MESSAGE_SHUTDOWN);
        return;
    }

    event_queue::pushEvent(
        g_restart ? event_queue::EVENT_INFO_SYSTEM_RESTART :
        g_reboot ? event_queue::EVENT_INFO_SYSTEM_REBOOT :
        event_queue::EVENT_INFO_SYSTEM_SHUTDOWN
    );

    sleepMs(50);

    g_shutdownInProgress = true;

    ethernet::update();

    uart::disable();

    // a running script is stopped while its SCPI commands can still run (the
    // built-in ones need the background thread)
    scripting::shutdown();

    // stop the background thread (it saves files, plays sounds, ...); the
    // built-in SCPI commands (SIMUlator:EXIT, SYSTem:RESTart) run in it, and
    // there it can't wait for itself
    sendMessageToBackgroundThread(BACKGROUND_MESSAGE_SHUTDOWN);
    if (!isBackgroundThread()) {
        do {
            sleepMs(10);
        } while (isBackgroundThreadAlive());
    }

    profile::saveIfDirty();

    modules::allOutputsOff();
    tick();

    if (g_powerIsUp) {
    	changePowerState(false);
    }

    // the AC power of the modules off before BB3+ ends (power_channels::tick
    // keeps it off while the shutdown is in progress)
    platform::switchAcPowerOff(AC_POWER_OFF_TIMEOUT_MS);

    sleepMs(50);

    // The next BB3+ finds modules that have just started, also in place of one that hangs.
    // Not when BB3+ only quits: it can be started again at once, before the modules are
    // ready (systemd waits 2 s before a restart).
    if (g_restart || g_reboot) {
        platform::resetModules(RESET_MODULES_TIMEOUT_MS);
    }

    event_queue::shutdownSave();

    history::shutdown();

    // save on-time counters
    persist_conf::writeTotalOnTime(ontime::g_systemCounter.getType(), ontime::g_systemCounter.getTotalTime());
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE) {
            persist_conf::writeTotalOnTime(ontime::g_moduleCounters[slotIndex].getType(), ontime::g_moduleCounters[slotIndex].getTotalTime());
        }
    }

    persist_conf::save();

#ifdef EEZ_PLATFORM_SIMULATOR
    // the background thread, which writes it, has ended
    simulator::writeLoadsFileIfChanged();
#endif

    debug_log::flush();

    // the power down sound of changePowerState above, before Linux and BB3+ end
    sound::finish(SOUND_FINISH_TIMEOUT_MS);

    if (g_powerOff || g_reboot) {
        // The display shows the boot screen of Linux from now on, also when it was off.
        // Before Linux is told to stop: it ends BB3+ too.
        platform::setBacklight(true, persist_conf::devConf.displayBrightness);
    }

    bool linuxStops = false;

    if (g_restart) {
        sleepMs(800);
        gui::showShutdownPage();
    } else if (g_reboot) {
        // the saving page stays until Linux stops
        linuxStops = platform::reboot();
    } else {
        gui::showShutdownPage();
        sleepMs(100);
    }

    if (g_powerOff) {
        linuxStops = platform::powerOff();
    }

    // BB3+ quits
    if (!linuxStops) {
        platform::setBacklight(false, 0);
    }
    platform::flushBacklight(BACKLIGHT_TIMEOUT_MS);

    g_shutdown = true;

#if defined(EEZ_PLATFORM_CM5_RASPI)
    std::_Exit(getExitCode());
#endif
}

////////////////////////////////////////////////////////////////////////////////

bool g_autoRecallExecuted = false;
bool g_autoRecallFinished = false;

using namespace scpi;

TestResult g_masterTestResult;
uint8_t g_numMasterErrors;
char g_masterErrorMessage[MASTER_ERROR_MESSAGE_SIZE];

////////////////////////////////////////////////////////////////////////////////

bool g_powerIsUp;
static bool g_testPowerUpDelay;
static uint32_t g_powerDownTime;

RLState g_rlState = RL_STATE_LOCAL;

void onRemoteClientDisconnected() {
    RLState rlState = persist_conf::devConf.isFrontPanelLocked ? RL_STATE_REMOTE : RL_STATE_LOCAL;
    if (g_rlState != rlState) {
        g_rlState = rlState;
        gui::refreshScreen();
    }
}

////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////////

void onControlThreadMessage(ControlThreadMessage type, uint32_t param) {
    switch (type) {
    case CONTROL_MESSAGE_CHANGE_POWER_STATE:
        changePowerState(param ? true : false);
        break;
    case CONTROL_MESSAGE_RESET:
        reset();
        break;
    case CONTROL_MESSAGE_TEST:
        test();
        break;
    case CONTROL_MESSAGE_TRIGGER_START_IMMEDIATELY:
        trigger::startImmediatelyInControlThread();
        break;
    case CONTROL_MESSAGE_TRIGGER_ABORT:
        trigger::abortInControlThread();
        break;
    case CONTROL_MESSAGE_SHUTDOWN:
        shutdown();
        break;
    case CONTROL_MESSAGE_RECALL_STATE:
        profile::recallStateFromControlThread();
        break;
    case CONTROL_MESSAGE_SLOT_SET_ENABLED:
        g_slots[(param >> 8) & 0xFF]->setEnabled(param & 0xFF ? true : false);
        break;
    }
}

////////////////////////////////////////////////////////////////////////////////

void initChannels() {
    for (int i = 0; i < NUM_SLOTS; ++i) {
    	g_slots[i]->initChannels();
    }    
}
 
////////////////////////////////////////////////////////////////////////////////

// The status registers and the error queues of the remote interfaces, at the
// power on. *RST doesn't change them (IEEE 488.2); *CLS clears the event
// registers and the error queue.
static void resetStatus() {
    // *ESE 0
    scpi_reg_set(SCPI_REG_ESE, 0);

    // *SRE 0
    scpi_reg_set(SCPI_REG_SRE, 0);

    // *STB 0
    scpi_reg_set(SCPI_REG_STB, 0);

    // *ESR 0
    scpi_reg_set(SCPI_REG_ESR, 0);

    // STAT:OPER[:EVEN] 0
    scpi_reg_set(SCPI_REG_OPER, 0);

    // STAT:OPER:COND 0
    reg_set(SCPI_USER_REG_OPER_COND, 0);

    // STAT:OPER:ENAB 0
    scpi_reg_set(SCPI_REG_OPERE, 0);

    // STAT:OPER:INST[:EVEN] 0
    reg_set(SCPI_USER_REG_OPER_INST_EVENT, 0);

    // STAT:OPER:INST:COND 0
    reg_set(SCPI_USER_REG_OPER_INST_COND, 0);

    // STAT:OPER:INST:ENAB 0
    reg_set(SCPI_USER_REG_OPER_INST_ENABLE, 0);

    // STAT:QUES[:EVEN] 0
    scpi_reg_set(SCPI_REG_QUES, 0);

    // STAT:QUES:COND 0
    reg_set(SCPI_USER_REG_QUES_COND, 0);

    // STAT:QUES:ENAB 0
    scpi_reg_set(SCPI_REG_QUESE, 0);

    // STAT:QUES:INST[:EVEN] 0
    reg_set(SCPI_USER_REG_QUES_INST_EVENT, 0);

    // STAT:QUES:INST:COND 0
    reg_set(SCPI_USER_REG_QUES_INST_COND, 0);

    // STAT:QUES:INST:ENAB 0
    reg_set(SCPI_USER_REG_QUES_INST_ENABLE, 0);

    for (int i = 0; i < NUM_REG_INSTRUMENTS; i++) {
        // STAT:QUES:INST:ISUM[:EVEN] 0
        reg_set((scpi_user_reg_name_t)(SCPI_USER_CH_REG_QUES_INST_ISUM_EVENT1 + i), 0);

        // STAT:QUES:INST:ISUM:COND 0
        reg_set((scpi_user_reg_name_t)(SCPI_USER_CH_REG_QUES_INST_ISUM_COND1 + i), 0);

        // STAT:OPER:INST:ISUM:ENAB 0
        reg_set((scpi_user_reg_name_t)(SCPI_USER_CH_REG_QUES_INST_ISUM_ENABLE1 + i), 0);

        // STAT:OPER:INST:ISUM:COND 0
        reg_set((scpi_user_reg_name_t)(SCPI_USER_CH_REG_OPER_INST_ISUM_COND1 + i), 0);

        // STAT:OPER:INST:ISUM[:EVEN] 0
        reg_set((scpi_user_reg_name_t)(SCPI_USER_CH_REG_OPER_INST_ISUM_EVENT1 + i), 0);

        // STAT:OPER:INST:ISUM:ENAB 0
        reg_set((scpi_user_reg_name_t)(SCPI_USER_CH_REG_OPER_INST_ISUM_ENABLE1 + i), 0);
    }

    eez::scpi::clearErrorQueues();
}

bool resetState() {
    modules::allOutputsOff();

    eez::scpi::resetContext();

    labels_and_colors::resetConfiguration();
    tracking::reset();
    coupling::reset();
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        g_slots[slotIndex]->resetConfiguration();
    }

    // SYST:TEMP:PROT, SYST:TEMP:PROT:DEL, SYST:TEMP:PROT:STAT of SYSMCU and CM5
    for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; ++i) {
        temperature::getDefaultProtection(i, temperature::sensors[i].prot_conf);
    }

    //
    trigger::reset();

    //
    list::reset();

    //
    dlog_record::reset();

    //
    io_pins::reset();

    analysis::remote::reset();

	//
	function_generator::reset();

	//
	scripting::resetSettings();

    // SYST:POW ON
    return powerUp();
}

////////////////////////////////////////////////////////////////////////////////

bool autoRecall(int recallOptions) {
    if (persist_conf::isProfileAutoRecallEnabled() && !platform::isSafeMode()) {
        int location = persist_conf::getProfileAutoRecallLocation();
        int err;
        auto forceDisableOutput = persist_conf::isForceDisablingAllOutputsOnPowerUpEnabled() || !g_bootTestSuccess;
        recallOptions |= profile::RECALL_OPTION_NO_WAIT_FOR_MODULES;
        if (forceDisableOutput) {
            recallOptions |= profile::RECALL_OPTION_FORCE_DISABLE_OUTPUT;
        }
        if (profile::recallFromLocation(location, recallOptions, false, &err)) {
            DebugLogInfo(debug_log::LEVEL_BASIC, "profile", "Autorecall from profile %d finished", location);
            return true;
        }
        if (err != SCPI_ERROR_FILE_NOT_FOUND) {
            DebugLogError(debug_log::LEVEL_BASIC, "profile", "Autorecall from profile %d error %d", location, err);
            scpi::generateError(SCPI_ERROR_RECALL_FROM_PROFILE);
        }
    }

    return false;
}

////////////////////////////////////////////////////////////////////////////////

bool powerUp() {
    if (g_powerIsUp) {
        return true;
    }

    sound::playPowerUp(sound::PLAY_POWER_UP_CONDITION_NONE);

    g_rlState = persist_conf::devConf.isFrontPanelLocked ? RL_STATE_REMOTE : RL_STATE_LOCAL;

    gui::showWelcomePage();

    g_powerIsUp = true;

    resetStatus();
    resetState();

    ontime::g_systemCounter.start();
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE) {
            ontime::g_moduleCounters[slotIndex].start();
        }
    }

    // init channels
    initChannels();

    bool testSuccess = true;

    if (g_isBooted) {
        // (at boot the test is done before, see boot)
        scpi::beginPowerOn();
    	testSuccess &= testMaster();
    }

    // the Power On (PON) bit of the ESR register and the errors of the test
    // for the remote interfaces
    scpi::endPowerOn();

    DebugLogInfo(debug_log::LEVEL_BASIC, "system", "Power up (v%s)", FIRMWARE_VERSION_STRING);

    // play power up tune on success
    if (testSuccess) {
        sound::playPowerUp(sound::PLAY_POWER_UP_CONDITION_TEST_SUCCESSFUL);
    }

    g_bootTestSuccess &= testSuccess;

    return true;
}

void powerDownOnlyPowerChannels() {
    trigger::abort();
    dlog_record::abort();

    powerDownChannels(true);

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE && g_slots[slotIndex]->numPowerChannels > 0) {
            ontime::g_moduleCounters[slotIndex].stop();
        }
    }
}

void powerDown() {
    if (!g_shutdownInProgress) {
        if (g_isBooted) {
            gui::showEnteringStandbyPage();
        } else {
            gui::showStandbyPage();
        }
    }

    if (!g_powerIsUp)
        return;

    trigger::abort();
    dlog_record::abort();

    powerDownChannels();
    coupling::reset();

    g_powerIsUp = false;

    ontime::g_systemCounter.stop();
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE) {
            ontime::g_moduleCounters[slotIndex].stop();
        }
    }

    event_queue::pushEvent(event_queue::EVENT_INFO_POWER_DOWN);

    io_pins::tick();
    io_pins::refresh();

    sound::playPowerDown();
}

void powerDownChannels(bool onlyPowerChannels) {
    modules::allOutputsOff(onlyPowerChannels);
}

void changePowerState(bool up) {
    if (up == g_powerIsUp)
        return;

    // at least MIN_POWER_UP_DELAY seconds shall pass after last power down
    if (g_testPowerUpDelay) {
        if (millis() - g_powerDownTime < MIN_POWER_UP_DELAY * 1000)
            return;
        g_testPowerUpDelay = false;
    }

    if (!isControlThread()) {
        sendMessageToControlThread(CONTROL_MESSAGE_CHANGE_POWER_STATE, up ? 1 : 0);
        return;
    }

    if (up) {
        g_bootTestSuccess = true;

        if (!powerUp()) {
            return;
        }

        if (!autoRecall(profile::RECALL_OPTION_IGNORE_POWER)) {
            io_pins::refresh();
        }
        g_autoRecallExecuted = true;
    } else {
        powerDown();

        g_testPowerUpDelay = true;
        g_powerDownTime = millis();
    }
}

void powerDownBySensor() {
    if (g_powerIsUp) {
        modules::allOutputsOff();
        powerDown();
    }
}

////////////////////////////////////////////////////////////////////////////////

void onProtectionTripped() {
    if (g_powerIsUp) {
        if (persist_conf::isShutdownWhenProtectionTrippedEnabled()) {
            powerDownBySensor();
        } else {
            if (persist_conf::isOutputProtectionCoupleEnabled()) {
                modules::allOutputsOff();
            }
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

// the control thread tick, every 0.5 ms
void tick() {
    platform::tick();
    persist_conf::tick(monotonicMilliseconds());

    // modules
    for (int i = 0; i < NUM_SLOTS; i++) {
        g_slots[i]->tick();
    }
    modules::tick();
    fault_alarm::tick();
    bb3_fields::tick();
    push::tick();
    power_channels::tick();
    function_generator::tick();

    trigger::tick();
    coupling::tick();

    io_pins::tick();
    temperature::tick();
    fan::tick();
}

////////////////////////////////////////////////////////////////////////////////

void setQuesBits(int bit_mask, bool on) {
    reg_set_ques_bit(bit_mask, on);
}

void setOperBits(int bit_mask, bool on) {
    reg_set_oper_bit(bit_mask, on);
}

////////////////////////////////////////////////////////////////////////////////

} // namespace eez
