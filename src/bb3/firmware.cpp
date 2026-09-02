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
#include <eez/core/eeprom.h>
#include <eez/core/sound.h>
#include <eez/core/util.h>

#include <eez/gui/gui.h>
#include <eez/gui/touch.h>

#include <bb3/memory.h>
#include <bb3/firmware.h>
#include <bb3/debug_log.h>
#include <bb3/dib-generic/dib-generic.h>
#include <bb3/system.h>
#include <bb3/tasks.h>
#include <bb3/scripting/scripting.h>
#include <bb3/mouse.h>
#include <bb3/uart.h>
#include <bb3/usb.h>
#include <bb3/fan.h>
#include <bb3/channel_dispatcher.h>
#include <bb3/sd_card.h>
#include <bb3/serial_scpi.h>
#include <bb3/ontime.h>
#include <bb3/persist_conf.h>
#include <bb3/rtc.h>
#include <bb3/datetime.h>
#include <bb3/event_queue.h>
#include <bb3/io_pins.h>
#include <bb3/profile.h>
#include <bb3/list_program.h>
#include <bb3/trigger.h>
#include <bb3/temperature.h>
#include <bb3/dlog_record.h>
#include <bb3/function_generator.h>
#include <bb3/scpi/scpi.h>
#if OPTION_ETHERNET
#include <bb3/ethernet_scpi.h>
#include <bb3/ntp.h>
#endif
#include <bb3/gui/app_context.h>
#include <bb3/gui/document.h>
#if OPTION_FAN
#endif
#include <bb3/mcu/battery.h>
#include <bb3/mcu/ethernet.h>
#if OPTION_ENCODER
#include <bb3/mcu/encoder.h>
#endif
#include <bb3/slot_types.h>

#include <bb3/flow/flow.h>

#include <bb3/sysmcu.h>
#include <bb3/persist_conf_file.h>

#include <atomic>
#include <cstdlib>

// for home directory (see getConfFilePath)
#ifdef _WIN32
#undef INPUT
#undef OUTPUT
#include <Shlobj.h>
#include <Windows.h>
#include <direct.h>
#else
#include <string.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

////////////////////////////////////////////////////////////////////////////////

namespace eez {

bool g_isBooted;
bool g_bootTestSuccess;
bool g_shutdownInProgress;
std::atomic_bool g_shutdown;

void boot() {
    eez::bb3::initMemory();

#if !defined(EEZ_PLATFORM_SIMULATOR)
    firmware_init();

    while (true) {
        firmware_tick();
        if (g_persistConfReady) {
            break;
        }
    }
#else
    loadPersistConfFile();
    g_persistConfReady = true;
#endif

    eez::flow::init();

    serial::initScpi();

    #if OPTION_ETHERNET
    ethernet::initScpi();
#endif

    event_queue::init();

    initAllocHeap(ALLOC_BUFFER, ALLOC_BUFFER_SIZE);

#ifdef EEZ_PLATFORM_SIMULATOR
    eez::simulator::init();
#endif

#if OPTION_ETHERNET
    mcu::ethernet::initMessageQueue();
#endif
    initHighPriorityMessageQueue();
    initLowPriorityMessageQueue();
    initScpiMessageQueue();

    // INIT
    init();

    rtc::init();
    datetime::init();

    eeprom::init();
    eeprom::test();


    ontime::g_mcuCounter.init();

    persist_conf::init();

    debug_log::init();

    gui::initHooks();
    
    gui::startThread();

    sd_card::init();

    display::turnOn();

    int numInstalledModules = 0;
    for (uint8_t slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
#ifdef EEZ_PLATFORM_SIMULATOR
        // module type selected for the slot is stored in slot_types.txt
        uint16_t moduleType;
        uint16_t moduleRevision;
        bool firmwareInstalled;
        if (readSlotModuleType(slotIndex, moduleType)) {
            moduleRevision = 0;
            firmwareInstalled = true;
        } else {
            channel_dispatcher::setTestResult(slotIndex, TEST_SKIPPED);
            moduleType = MODULE_TYPE_NONE;
            moduleRevision = 0;
            firmwareInstalled = false;
        }
#elif EEZ_PLATFORM_CM5_RASPI
        uint16_t moduleType = 0;
        uint16_t moduleRevision = 0;
        bool firmwareInstalled = false;

        //if (slotIndex != 0) {
            moduleType = MODULE_TYPE_GENERIC;
            moduleRevision = 0;
            firmwareInstalled = true;
        //}
#endif
        
        g_slots[slotIndex] = createModule(moduleType);
        channel_dispatcher::setSlotIndexField(slotIndex);
        channel_dispatcher::setModuleEnabledField(slotIndex, true);
        channel_dispatcher::setModuleRevision(slotIndex, moduleRevision);
        channel_dispatcher::setFirmwareInstalled(slotIndex, firmwareInstalled);

        if (channel_dispatcher::getModuleType(slotIndex) != MODULE_TYPE_NONE) {
            channel_dispatcher::setModuleEnabledField(slotIndex, persist_conf::isSlotEnabled(slotIndex));
            ontime::g_moduleCounters[slotIndex].init();
            numInstalledModules++;
        }

        channel_dispatcher::boot(slotIndex);
    }


    gui::showWelcomePage();

    sound::init();

    usb::init();

    serial::init();

    profile::init();

    list::init();

#if OPTION_ETHERNET
    ethernet::init();
#endif

#if OPTION_FAN
    aux_ps::fan::init();
#endif

    temperature::init();

    mcu::battery::init();

    trigger::init();

    // TEST

    g_bootTestSuccess = true;

    g_bootTestSuccess &= testMaster();

    resetState();
    io_pins::refresh();

    // play beep if there is an error during boot procedure
    if (!g_bootTestSuccess) {
        sound::playBeep();
    }

    g_isBooted = true;

#if OPTION_ETHERNET
    mcu::ethernet::startThread();
#endif

    startHighPriorityThread();
    startLowPriorityThread();
    startScpiThread();

    scripting::initMessageQueue();
    scripting::startThread();

    if (g_numMasterErrors > 0) {
		DebugLogError(debug_log::LEVEL_BASIC, "system", "MCU errors: %s", g_masterErrorMessage);
    }
}

bool testMaster() {
	g_numMasterErrors = 0;
    g_masterErrorMessage[0] = 0;

#if OPTION_FAN
    if (!aux_ps::fan::test()) {
        g_numMasterErrors++;
        stringAppendString(g_masterErrorMessage, MASTER_ERROR_MESSAGE_SIZE, g_masterErrorMessage[0] ? ", FAN" : "FAN");
    }
#endif

    if (!rtc::test()) {
        g_numMasterErrors++;
        stringAppendString(g_masterErrorMessage, MASTER_ERROR_MESSAGE_SIZE, g_masterErrorMessage[0] ? ", RTC" : "RTC");
    }

    if (!datetime::test()) {
        g_numMasterErrors++;
        stringAppendString(g_masterErrorMessage, MASTER_ERROR_MESSAGE_SIZE, g_masterErrorMessage[0] ? ", DateTime" : "DateTime");
    }

    if (!eeprom::test()) {
        g_numMasterErrors++;
        stringAppendString(g_masterErrorMessage, MASTER_ERROR_MESSAGE_SIZE, g_masterErrorMessage[0] ? ", EEPROM" : "EEPROM");
    }

    if (!sd_card::test()) {
        g_numMasterErrors++;
        stringAppendString(g_masterErrorMessage, MASTER_ERROR_MESSAGE_SIZE, g_masterErrorMessage[0] ? ", SD card" : "SD card");
    }

#if OPTION_ETHERNET
    if (!ethernet::test()) {
        g_numMasterErrors++;
        stringAppendString(g_masterErrorMessage, MASTER_ERROR_MESSAGE_SIZE, g_masterErrorMessage[0] ? ", ETH" : "ETH");
    }
#endif

    if (!temperature::test()) {
        g_numMasterErrors++;
        stringAppendString(g_masterErrorMessage, MASTER_ERROR_MESSAGE_SIZE, g_masterErrorMessage[0] ? ", TEMP" : "TEMP");
    }

    if (!mcu::battery::test()) {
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

bool doTest() {
    bool testResult = true;

    profile::saveToLocation(10);
    resetState();
    io_pins::refresh();

    testResult &= testMaster();

    initChannels();

    profile::recallFromLocation(10);

    if (!testResult) {
        sound::playBeep();
    }

    return testResult;
}

bool test() {

    static bool g_testResult;
    static bool g_testFinished;

    if (!isHighPriorityThread()) {
        g_testFinished = false;
        
        sendMessageToHighPriorityThread(HIGH_PRIORITY_MESSAGE_TEST);
        
        while (!g_testFinished) {
            osDelay(10);
        }

        return g_testResult;
    } else {
        g_testResult = doTest();
        g_testFinished = true;
        return g_testResult;
    }
}

bool reset() {

    if (!isHighPriorityThread()) {
        sendMessageToHighPriorityThread(HIGH_PRIORITY_MESSAGE_RESET);
        // the modules got *RST too (the high priority thread posted it)
        dib_generic::waitForModuleJobs();
        return true;
    }

    bool result = resetState();
    
    io_pins::refresh();

    return result;
}

void standBy() {
    sendMessageToLowPriorityThread(THREAD_MESSAGE_PROFILE_SAVE);

    changePowerState(false);
}

static bool g_restart;

void restart() {
    g_restart = true;
    shutdown();
}

void shutdown() {

    if (!isHighPriorityThread()) {
        gui::showSavingPage();
        sendMessageToHighPriorityThread(HIGH_PRIORITY_MESSAGE_SHUTDOWN);
        return;
    }

    event_queue::pushEvent(g_restart ? event_queue::EVENT_INFO_SYSTEM_RESTART : event_queue::EVENT_INFO_SYSTEM_SHUTDOWN);

    osDelay(50);

    g_shutdownInProgress = true;

#if OPTION_ETHERNET
    ethernet::update();
#endif

    uart::disable();

#if !defined(__EMSCRIPTEN__)
    // shutdown SCPI thread
    using namespace eez::scpi;
    sendMessageToLowPriorityThread(THREAD_MESSAGE_SHUTDOWN);
    do {
        osDelay(10);
    } while (isLowPriorityThreadAlive());
#endif

    profile::saveIfDirty();

    dib_generic::allOutputsOff();
    tick();

    if (g_powerIsUp) {
    	changePowerState(false);
    }

    osDelay(50);

    event_queue::shutdownSave();

    // save on-time counters
    persist_conf::writeTotalOnTime(ontime::g_mcuCounter.getType(), ontime::g_mcuCounter.getTotalTime());
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (channel_dispatcher::getModuleType(slotIndex) != MODULE_TYPE_NONE) {
            persist_conf::writeTotalOnTime(ontime::g_moduleCounters[slotIndex].getType(), ontime::g_moduleCounters[slotIndex].getTotalTime());
        }
        WATCHDOG_RESET(WATCHDOG_LONG_OPERATION);
    }

    //
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        channel_dispatcher::writeUnsavedData(slotIndex);
        WATCHDOG_RESET(WATCHDOG_LONG_OPERATION);
    }

    debug_log::flush();

    if (g_restart) {
        delay(800);

        gui::showShutdownPage();

        g_shutdown = true;

#if defined(EEZ_PLATFORM_CM5_RASPI)
    std::_Exit(EXIT_SUCCESS);
#endif
    } else {
        gui::showShutdownPage();

        osDelay(100);

        g_shutdown = true;

#if defined(EEZ_PLATFORM_CM5_RASPI)
    std::_Exit(EXIT_SUCCESS);
#endif

    }
}

////////////////////////////////////////////////////////////////////////////////

bool g_autoRecallExecuted = false;
bool g_autoRecallFinished = false;

using namespace scpi;

TestResult g_masterTestResult;
uint8_t g_numMasterErrors;
char g_masterErrorMessage[MASTER_ERROR_MESSAGE_SIZE];

char *getConfFilePath(const char *file_name) {
    static char file_path[1024];

    *file_path = 0;

#ifdef _WIN32
    if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_PROFILE, NULL, 0, file_path))) {
        stringAppendString(file_path, sizeof(file_path), sizeof(void*) == 4 ? "\\.bb3_plus_sim" : "\\.bb3_plus_sim_64bit");
        _mkdir(file_path);
        stringAppendString(file_path, sizeof(file_path), "\\");
    }
#elif defined(__EMSCRIPTEN__)
    stringAppendString(file_path, sizeof(file_path), "/eez_modular_firmware/");
#else
    const char *home_dir = 0;
    if ((home_dir = getenv("HOME")) == NULL) {
        home_dir = getpwuid(getuid())->pw_dir;
    }
    if (home_dir) {
        stringAppendString(file_path, sizeof(file_path), home_dir);
#if defined(EEZ_PLATFORM_CM5_RASPI)        
        stringAppendString(file_path, sizeof(file_path), "/.bb3_plus");
#else
        stringAppendString(file_path, sizeof(file_path), sizeof(void*) == 4 ? "/.bb3_plus_sim" : "/.bb3_plus_sim_64bit");
#endif
        mkdir(file_path, S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH);
        stringAppendString(file_path, sizeof(file_path), "/");
    }
#endif

    char *q = file_path + strlen(file_path);
    const char *p = file_name;
    while (*p) {
        char ch = *p++;
#ifdef _WIN32
        if (ch == '/')
            *q++ = '\\';
#else
        if (ch == '\\')
            *q++ = '/';
#endif
        else
            *q++ = ch;
    }
    *q = 0;

    return file_path;
}

void generateChannelError(int16_t error, int powerChannelIndex) {
    if (powerChannelIndex < 6) {
        eez::scpi::generateError(error > 0 ? error + powerChannelIndex : error - powerChannelIndex);
    } else {
        // TODO !!??
        eez::scpi::generateError(error);
    }
}

////////////////////////////////////////////////////////////////////////////////

bool g_powerIsUp;
static bool g_testPowerUpDelay;
static uint32_t g_powerDownTime;

RLState g_rlState = RL_STATE_LOCAL;

void (*g_diagCallback)();

////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////////

static void tick0();
static void tick1();
static void tick3();
static void tick4();

////////////////////////////////////////////////////////////////////////////////

void init() {
}

void onThreadMessage(uint8_t type, uint32_t param) {
    if (type == HIGH_PRIORITY_MESSAGE_CHANGE_POWER_STATE) {
        changePowerState(param ? true : false);
    } else if (type == HIGH_PRIORITY_MESSAGE_RESET) {
        reset();
    } else if (type == HIGH_PRIORITY_MESSAGE_TEST) {
        test();
    }  else if (type == HIGH_PRIORITY_MESSAGE_TRIGGER_START_IMMEDIATELY) {
        trigger::startImmediatelyInHighPriorityThread();
    } else if (type == HIGH_PRIORITY_MESSAGE_TRIGGER_ABORT) {
        trigger::abortInHighPriorityThread();
    } else if (type == HIGH_PRIORITY_MESSAGE_HARD_RESET) {
        restart();
    } else if (type == HIGH_PRIORITY_MESSAGE_SHUTDOWN) {
        shutdown();
    } else if (type == HIGH_PRIORITY_MESSAGE_RECALL_STATE) {
        profile::recallStateFromHighPriorityThread();
    } else if (type == HIGH_PRIORITY_MESSAGE_SLOT_SET_ENABLED) {
        channel_dispatcher::setEnabled((param >> 8) & 0xFF, param & 0xFF ? true : false);
    }
}

////////////////////////////////////////////////////////////////////////////////

void initChannels() {
    for (int i = 0; i < NUM_SLOTS; ++i) {
        WATCHDOG_RESET(WATCHDOG_LONG_OPERATION);
    	channel_dispatcher::initChannels(i);
    }    
}
 
////////////////////////////////////////////////////////////////////////////////

bool resetState() {
    dib_generic::allOutputsOff();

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

    eez::scpi::resetContext();

#if OPTION_ETHERNET
    ntp::reset();
#endif

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        channel_dispatcher::resetConfiguration(slotIndex);
    }

    // TEMP:PROT[AUX]
    // TEMP:PROT:DEL
    // TEMP:PROT:STAT[AUX]
    for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; ++i) {
        temperature::ProtectionConfiguration &temp_prot = temperature::sensors[i].prot_conf;
        temp_prot.delay = OTP_AUX_DEFAULT_DELAY;
        temp_prot.level = OTP_AUX_DEFAULT_LEVEL;
        temp_prot.state = OTP_AUX_DEFAULT_STATE;
    }

    //
    trigger::reset();

    //
    list::reset();

    //
    dlog_record::reset();

    //
    io_pins::reset();

	//
	function_generator::reset();

	//
	scripting::resetSettings();

    // SYST:POW ON
    return powerUp();
}

////////////////////////////////////////////////////////////////////////////////

bool autoRecall(int recallOptions) {
	if (sd_card::isMounted(nullptr, nullptr)) {
		if (persist_conf::isProfileAutoRecallEnabled()) {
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

#if OPTION_DISPLAY
    gui::showWelcomePage();
#endif

    WATCHDOG_RESET(WATCHDOG_LONG_OPERATION);

    g_powerIsUp = true;

    WATCHDOG_RESET(WATCHDOG_LONG_OPERATION);

    resetState();

    ontime::g_mcuCounter.start();
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (channel_dispatcher::getModuleType(slotIndex) != MODULE_TYPE_NONE) {
            WATCHDOG_RESET(WATCHDOG_LONG_OPERATION);
            ontime::g_moduleCounters[slotIndex].start();
        }
    }

    // init channels
    initChannels();

    bool testSuccess = true;

    if (g_isBooted) {
    	testSuccess &= testMaster();
    }

    // turn on Power On (PON) bit of ESE register
    reg_set_esr_bits(ESR_PON);

    DebugLogInfo(debug_log::LEVEL_BASIC, "system", "Power up (v%s)", MCU_FIRMWARE);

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
        if (channel_dispatcher::getModuleType(slotIndex) != MODULE_TYPE_NONE && channel_dispatcher::getNumPowerChannels(slotIndex) > 0) {
            ontime::g_moduleCounters[slotIndex].stop();
        }
    }
}

void powerDown() {
#if OPTION_DISPLAY
    if (!g_shutdownInProgress) {
        if (g_isBooted) {
            gui::showEnteringStandbyPage();
        } else {
            gui::showStandbyPage();
        }
    }
#endif

    if (!g_powerIsUp)
        return;

    trigger::abort();
    dlog_record::abort();

    powerDownChannels();

    g_powerIsUp = false;

    ontime::g_mcuCounter.stop();
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (channel_dispatcher::getModuleType(slotIndex) != MODULE_TYPE_NONE) {
            ontime::g_moduleCounters[slotIndex].stop();
        }
    }

    event_queue::pushEvent(event_queue::EVENT_INFO_POWER_DOWN);

    io_pins::tick();
    io_pins::refresh();

    sound::playPowerDown();
}

void powerDownChannels(bool onlyPowerChannels) {
    dib_generic::allOutputsOff();

    for (int i = 0; i < NUM_SLOTS; ++i) {
        if (!onlyPowerChannels || channel_dispatcher::getNumPowerChannels(i) > 0) {
            channel_dispatcher::onPowerDown(i);
        }
    }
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

    if (!isHighPriorityThread()) {
        sendMessageToHighPriorityThread(HIGH_PRIORITY_MESSAGE_CHANGE_POWER_STATE, up ? 1 : 0);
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
        dib_generic::allOutputsOff();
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
                dib_generic::allOutputsOff();
            }
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

void tick0() {
    WATCHDOG_RESET(WATCHDOG_HIGH_PRIORITY_THREAD);

    for (int i = 0; i < NUM_SLOTS; i++) {
        channel_dispatcher::tick(i);
    }

    dib_generic::tick();

	function_generator::tick();
}

void tick1() {
    trigger::tick();
}

void tick3() {
    dlog_record::tick();
    io_pins::tick();
    temperature::tick();
    aux_ps::fan::tick();
}

void tick4() {
    datetime::tick();

    if (g_diagCallback) {
        g_diagCallback();
        g_diagCallback = NULL;
    }
}

void tick() {
#if !defined(EEZ_PLATFORM_SIMULATOR)
    firmware_tick();
#else
    tickPersistConfFile(millis());
#endif

    tick0();
    tick1();
    tick3();
    tick4();
}

////////////////////////////////////////////////////////////////////////////////

void setQuesBits(int bit_mask, bool on) {
    reg_set_ques_bit(bit_mask, on);
}

void setOperBits(int bit_mask, bool on) {
    reg_set_oper_bit(bit_mask, on);
}

////////////////////////////////////////////////////////////////////////////////

#if defined(EEZ_PLATFORM_SIMULATOR)

namespace simulator {

static float g_temperature[temp_sensor::NUM_TEMP_SENSORS];

void init() {
    for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; ++i) {
        g_temperature[i] = 25.0f;
    }

    loadDynamicDibModuleLibraries();
}

void tick() {
    eez::tick();
}

void setTemperature(int sensor, float value) {
    g_temperature[sensor] = value;
}

float getTemperature(int sensor) {
    return g_temperature[sensor];
}

////////////////////////////////////////////////////////////////////////////////

void exit() {
}

} // namespace simulator

#endif

} // namespace eez
