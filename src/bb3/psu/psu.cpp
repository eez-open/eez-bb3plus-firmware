/*
 * EEZ Modular Firmware
 * Copyright (C) 2015-present, Envox d.o.o.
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

#include <assert.h>
#include <stdio.h>

#if defined(EEZ_PLATFORM_STM32) && defined(EEZ_BB3_PLUS_PORTING)
#include <tim.h>
#endif

#include <bb3/firmware.h>
#include <bb3/system.h>
#include <bb3/debug_log.h>
#include <eez/core/sound.h>
#include <bb3/index.h>
#include <eez/core/util.h>
#include <bb3/scripting/scripting.h>

#include <bb3/scpi/scpi.h>

#include <eez/gui/touch.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/serial_psu.h>
#if OPTION_ETHERNET
#include <bb3/psu/ethernet_scpi.h>
#include <bb3/psu/ntp.h>
#endif
#include <bb3/psu/board.h>
#include <bb3/psu/datetime.h>
#include <bb3/psu/persist_conf.h>
#include <bb3/psu/rtc.h>
#include <bb3/psu/temperature.h>
#include <bb3/psu/profile.h>
#include <bb3/psu/dlog_record.h>
#include <bb3/psu/sd_card.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/event_queue.h>
#include <bb3/psu/io_pins.h>
#include <bb3/psu/list_program.h>
#include <bb3/function_generator.h>
#include <bb3/sysmcu.h>
#include <bb3/persist_conf_file.h>
#include <bb3/psu/trigger.h>
#include <bb3/psu/ontime.h>

#if OPTION_DISPLAY
#include <bb3/psu/gui/psu.h>
#endif

#if OPTION_FAN
#include <bb3/fan.h>
#endif

#include <bb3/mcu/battery.h>
#include <eez/core/eeprom.h>

#include <bb3/bp3c/io_exp.h>
#include <bb3/bp3c/flash_slave.h>

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)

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

// for load_dib_modules
#include <bb3/dib-generic/dib-generic.h>

#endif

#include <bb3/dib-generic/dib-generic.h>

#include <bb3/gui/document.h>

#include <bb3/platform/stm32/CM5-H7.h>

namespace eez {

bool g_autoRecallExecuted = false;
bool g_autoRecallFinished = false;

using namespace scpi;

TestResult g_masterTestResult;
uint8_t g_numMasterErrors;
char g_masterErrorMessage[MASTER_ERROR_MESSAGE_SIZE];

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)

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

#endif

void generateError(int16_t error) {
    eez::scpi::generateError(error);
}

void generateChannelError(int16_t error, int powerChannelIndex) {
    if (powerChannelIndex < 6) {
        eez::scpi::generateError(error > 0 ? error + powerChannelIndex : error - powerChannelIndex);
    } else {
        // TODO !!??
        eez::scpi::generateError(error);
    }
}

namespace psu {

using namespace scpi;

}
} // namespacee eez::psu

namespace eez {
namespace psu {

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
    if (type == PSU_MESSAGE_CHANGE_POWER_STATE) {
        changePowerState(param ? true : false);
    } else if (type == PSU_MESSAGE_RESET) {
        reset();
    } else if (type == PSU_MESSAGE_TEST) {
        test();
    }  else if (type == PSU_MESSAGE_TRIGGER_START_IMMEDIATELY) {
        trigger::startImmediatelyInPsuThread();
    } else if (type == PSU_MESSAGE_TRIGGER_ABORT) {
        trigger::abortInPsuThread();
    } else if (type == PSU_MESSAGE_HARD_RESET) {
        restart();
    } else if (type == PSU_MESSAGE_SHUTDOWN) {
        shutdown();
    } else if (type == PSU_MESSAGE_FLASH_SLAVE_START) {
        bp3c::flash_slave::doStart();
    } else if (type == PSU_MESSAGE_FLASH_SLAVE_LEAVE_BOOTLOADER_MODE) {
        bp3c::flash_slave::leaveBootloaderMode();
    } else if (type == PSU_MESSAGE_RECALL_STATE) {
        profile::recallStateFromPsuThread();
    } else if (type == PSU_MESSAGE_SLOT_SET_ENABLED) {
        channel_dispatcher::setEnabled((param >> 8) & 0xFF, param & 0xFF ? true : false);
    } else if (type == PSU_MESSAGE_SAVE_SERIAL_NO) {
        persist_conf::saveSerialNo(param);
    } else if (type == PSU_MESSAGE_SYSMCU_BOOTLOADER_TEST) {
#ifdef EEZ_PLATFORM_STM32
        test_sysmcu_bootloader();
#endif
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

bool psuReset() {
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
    reg_set(SCPI_PSU_REG_OPER_COND, 0);

    // STAT:OPER:ENAB 0
    scpi_reg_set(SCPI_REG_OPERE, 0);

    // STAT:OPER:INST[:EVEN] 0
    reg_set(SCPI_PSU_REG_OPER_INST_EVENT, 0);

    // STAT:OPER:INST:COND 0
    reg_set(SCPI_PSU_REG_OPER_INST_COND, 0);

    // STAT:OPER:INST:ENAB 0
    reg_set(SCPI_PSU_REG_OPER_INST_ENABLE, 0);

    // STAT:QUES[:EVEN] 0
    scpi_reg_set(SCPI_REG_QUES, 0);

    // STAT:QUES:COND 0
    reg_set(SCPI_PSU_REG_QUES_COND, 0);

    // STAT:QUES:ENAB 0
    scpi_reg_set(SCPI_REG_QUESE, 0);

    // STAT:QUES:INST[:EVEN] 0
    reg_set(SCPI_PSU_REG_QUES_INST_EVENT, 0);

    // STAT:QUES:INST:COND 0
    reg_set(SCPI_PSU_REG_QUES_INST_COND, 0);

    // STAT:QUES:INST:ENAB 0
    reg_set(SCPI_PSU_REG_QUES_INST_ENABLE, 0);

    for (int i = 0; i < NUM_REG_INSTRUMENTS; i++) {
        // STAT:QUES:INST:ISUM[:EVEN] 0
        reg_set((scpi_psu_reg_name_t)(SCPI_PSU_CH_REG_QUES_INST_ISUM_EVENT1 + i), 0);

        // STAT:QUES:INST:ISUM:COND 0
        reg_set((scpi_psu_reg_name_t)(SCPI_PSU_CH_REG_QUES_INST_ISUM_COND1 + i), 0);

        // STAT:OPER:INST:ISUM:ENAB 0
        reg_set((scpi_psu_reg_name_t)(SCPI_PSU_CH_REG_QUES_INST_ISUM_ENABLE1 + i), 0);

        // STAT:OPER:INST:ISUM:COND 0
        reg_set((scpi_psu_reg_name_t)(SCPI_PSU_CH_REG_OPER_INST_ISUM_COND1 + i), 0);

        // STAT:OPER:INST:ISUM[:EVEN] 0
        reg_set((scpi_psu_reg_name_t)(SCPI_PSU_CH_REG_OPER_INST_ISUM_EVENT1 + i), 0);

        // STAT:OPER:INST:ISUM:ENAB 0
        reg_set((scpi_psu_reg_name_t)(SCPI_PSU_CH_REG_OPER_INST_ISUM_ENABLE1 + i), 0);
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
                generateError(SCPI_ERROR_RECALL_FROM_PROFILE);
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

    // turn power on
    board::powerUp();
    g_powerIsUp = true;

    WATCHDOG_RESET(WATCHDOG_LONG_OPERATION);

    bp3c::io_exp::hardResetModules();

    WATCHDOG_RESET(WATCHDOG_LONG_OPERATION);

    psuReset();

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

    board::powerDown();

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

#if defined(EEZ_PLATFORM_STM32) && defined(EEZ_BB3_PLUS_PORTING)
    HAL_NVIC_DisableIRQ(EXTI9_5_IRQn);
    HAL_NVIC_DisableIRQ(EXTI15_10_IRQn);
#endif

    board::powerDown();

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

    if (!isPsuThread()) {
        sendMessageToPsu(PSU_MESSAGE_CHANGE_POWER_STATE, up ? 1 : 0);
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

#if defined(EEZ_PLATFORM_STM32)
#if 1
    // call every 10 ms
    static int counter = 0;
    if (++counter == 10) {
        touch::tick();
        counter = 0;
    }
#else
    static uint32_t last_tick;
    uint32_t tick = millis();
    if (tick - last_tick >= 16) {
        touch::tick();
        last_tick = tick;
    }
#endif
#endif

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
    psu::tick();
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

} // namespace psu
} // namespace eez
