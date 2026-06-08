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
#include <bb3/psu/calibration.h>
#include <bb3/psu/profile.h>
#include <bb3/psu/dlog_record.h>
#include <bb3/psu/sd_card.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/event_queue.h>
#include <bb3/psu/io_pins.h>
#include <bb3/psu/list_program.h>
#include <bb3/psu/ramp.h>
#include <bb3/function_generator.h>
#include <bb3/sysmcu.h>
#include <bb3/psu/trigger.h>
#include <bb3/psu/ontime.h>

#if OPTION_DISPLAY
#include <bb3/psu/gui/psu.h>
#endif

#if OPTION_FAN
#include <bb3/aux_ps/fan.h>
#endif

#include <bb3/mcu/battery.h>
#include <eez/core/eeprom.h>

#include <bb3/dib-dcp405/dib-dcp405.h>

#include <bb3/bp3c/io_exp.h>
#include <bb3/bp3c/eeprom.h>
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

static MaxCurrentLimitCause g_maxCurrentLimitCause;

RLState g_rlState = RL_STATE_LOCAL;

bool g_rprogAlarm = false;

void (*g_diagCallback)();

////////////////////////////////////////////////////////////////////////////////

void PsuModule::setEnabled(bool value) {
    if (enabled != value) {
        int powerChannelIndex = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex})->powerChannelIndex;

        if (enabled) {
            for (int i = powerChannelIndex; i < powerChannelIndex + numPowerChannels; i++) {
                PowerChannel &channel = PowerChannel::get(i);

                if (channel.isOk()) {
                    if (channel.powerChannelIndex < 2 && (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
                        channel_dispatcher::setCouplingType(channel_dispatcher::COUPLING_TYPE_NONE, nullptr);
                    }

                    channel.setVoltage(channel.params.U_MIN);
                    channel.setCurrent(channel.params.I_MIN);
                    channel_dispatcher::outputEnable(channel.slotAndSubchannelIndex, false, nullptr);
                    channel.onPowerDown();
                }
            }
        }

        Module::setEnabled(value);

        if (enabled) {
            initChannels();

            for (int i = powerChannelIndex; i < powerChannelIndex + numPowerChannels; i++) {
                PowerChannel &channel = PowerChannel::get(i);
                channel.test();

                if (channel.isOk()) {
                    channel.setVoltage(channel.params.U_MIN);
                    channel.setCurrent(channel.params.I_MIN);
                    channel_dispatcher::outputEnable(channel.slotAndSubchannelIndex, false, nullptr);
                }
            }
        }
    }
}

int PsuModule::getSlotSettingsPageId() {
    return eez::gui::PAGE_ID_CH_SETTINGS;
}

void PsuModule::resetPowerChannelProfileToDefaults(int powerChannelIndex, uint8_t *buffer) {
    auto &channel = PowerChannel::get(powerChannelIndex);
    auto parameters = (PowerChannelProfileParameters *)buffer;

    parameters->flags.output_enabled = 0;
    parameters->flags.sense_enabled = 0;

    parameters->flags.rprog_enabled = 0;

    parameters->flags.u_state = channel.params.OVP_DEFAULT_STATE;
    if (channel.params.features & CH_FEATURE_HW_OVP) {
        parameters->flags.u_type = 1; // HW
    } else {
        parameters->flags.u_type = 0; // SW
    }    
    parameters->flags.i_state = channel.params.OCP_DEFAULT_STATE;
    parameters->flags.p_state = channel.params.OPP_DEFAULT_STATE;

    parameters->u_set = channel.params.U_MIN;
    parameters->u_step = channel.params.U_DEF_STEP;
    parameters->u_limit = channel.u.max;

    parameters->i_set = channel.params.I_MIN;
    parameters->i_step = channel.params.I_DEF_STEP;
    parameters->i_limit = channel.i.max;

    parameters->p_limit = channel.roundChannelValue(UNIT_WATT, channel.params.PTOT);

    parameters->u_delay = channel.params.OVP_DEFAULT_DELAY;
    parameters->u_level = channel.u.max;
    parameters->i_delay = channel.params.OCP_DEFAULT_DELAY;
    parameters->p_delay = channel.params.OPP_DEFAULT_DELAY;
    parameters->p_level = channel.params.OPP_DEFAULT_LEVEL;

    parameters->displayValues[0].type = DISPLAY_VALUE_VOLTAGE;
	parameters->displayValues[0].scale = DISPLAY_VALUE_SCALE_LIMIT;

	parameters->displayValues[1].type = DISPLAY_VALUE_CURRENT;
	parameters->displayValues[1].scale = DISPLAY_VALUE_SCALE_LIMIT;
	
	parameters->ytViewRate = GUI_YT_VIEW_RATE_DEFAULT;

#ifdef EEZ_PLATFORM_SIMULATOR
    parameters->load_enabled = 0;
    parameters->load = 0;
    parameters->voltProgExt = 0;
#endif

    parameters->flags.u_triggerMode = TRIGGER_MODE_FIXED;
    parameters->flags.i_triggerMode = TRIGGER_MODE_FIXED;
    parameters->flags.triggerOutputState = 1;
    parameters->flags.triggerOnListStop = TRIGGER_ON_LIST_STOP_OUTPUT_OFF;
    parameters->u_triggerValue = channel.params.U_MIN;
    parameters->i_triggerValue = channel.params.I_MIN;
    parameters->listCount = 0;

    parameters->flags.currentRangeSelectionMode = CURRENT_RANGE_SELECTION_USE_BOTH;
    parameters->flags.autoSelectCurrentRange = 0;

    parameters->flags.trackingEnabled = 0;

    parameters->u_rampDuration = RAMP_DURATION_DEF_VALUE_U;
    parameters->i_rampDuration = RAMP_DURATION_DEF_VALUE_I;

    parameters->outputDelayDuration = 0;
    
    *parameters->label = 0;
    parameters->color = 0;
}

void PsuModule::getPowerChannelProfileParameters(int powerChannelIndex, uint8_t *buffer) {
    assert(sizeof(PowerChannelProfileParameters) < MAX_CHANNEL_PARAMETERS_SIZE);

    auto &channel = PowerChannel::get(powerChannelIndex);
    auto parameters = (PowerChannelProfileParameters *)buffer;

    parameters->flags.output_enabled = channel.flags.outputEnabled;
    parameters->flags.sense_enabled = channel.flags.senseEnabled;

    if (channel.params.features & CH_FEATURE_RPROG) {
        parameters->flags.rprog_enabled = channel.flags.rprogEnabled;
    } else {
        parameters->flags.rprog_enabled = 0;
    }

    parameters->flags.u_state = channel.prot_conf.flags.u_state;
    parameters->flags.u_type = channel.prot_conf.flags.u_type;
    parameters->flags.i_state = channel.prot_conf.flags.i_state;
    parameters->flags.p_state = channel.prot_conf.flags.p_state;

    parameters->u_set = channel.getUSet();
    parameters->u_step = channel.u.step;
    parameters->u_limit = channel.u.limit;

    parameters->i_set = channel.getISet();
    parameters->i_step = channel.i.step;
    parameters->i_limit = channel.i.limit;

    parameters->p_limit = channel.p_limit;

    parameters->u_delay = channel.prot_conf.u_delay;
    parameters->u_level = channel.prot_conf.u_level;
    parameters->i_delay = channel.prot_conf.i_delay;
    parameters->p_delay = channel.prot_conf.p_delay;
    parameters->p_level = channel.prot_conf.p_level;

    parameters->displayValues[0] = channel.displayValues[0];
    parameters->displayValues[1] = channel.displayValues[1];
    parameters->ytViewRate = channel.ytViewRate;

#ifdef EEZ_PLATFORM_SIMULATOR
    parameters->load_enabled = channel.simulator.load_enabled;
    parameters->load = channel.simulator.load;
    parameters->voltProgExt = channel.simulator.voltProgExt;
#endif

    parameters->flags.u_triggerMode = channel.flags.voltageTriggerMode;
    parameters->flags.i_triggerMode = channel.flags.currentTriggerMode;
    parameters->flags.triggerOutputState = channel.flags.triggerOutputState;
    parameters->flags.triggerOnListStop = channel.flags.triggerOnListStop;
    parameters->u_triggerValue = channel.u.triggerLevel;
    parameters->i_triggerValue = channel.i.triggerLevel;
    parameters->listCount = list::getListCount(channel);

    parameters->flags.currentRangeSelectionMode = channel.flags.currentRangeSelectionMode;
    parameters->flags.autoSelectCurrentRange = channel.flags.autoSelectCurrentRange;

    parameters->flags.trackingEnabled = channel.flags.trackingEnabled;

    parameters->u_rampDuration = channel.u.rampDuration;
    parameters->i_rampDuration = channel.i.rampDuration;

    parameters->outputDelayDuration = channel.outputDelayDuration;

    stringCopy(parameters->label, sizeof(parameters->label), channel.label);
    parameters->color = channel.color;
}

void PsuModule::setPowerChannelProfileParameters(int powerChannelIndex, uint8_t *buffer, bool mismatch, int recallOptions, int &numTrackingChannels) {
    auto &channel = PowerChannel::get(powerChannelIndex);
    auto parameters = (PowerChannelProfileParameters *)buffer;

    channel.flags.currentRangeSelectionMode = parameters->flags.currentRangeSelectionMode;
    channel.flags.autoSelectCurrentRange = parameters->flags.autoSelectCurrentRange;

    channel.u.set = channel.roundChannelValue(UNIT_VOLT, MIN(parameters->u_set, channel.u.max));
    channel.u.step = channel.roundChannelValue(UNIT_VOLT, parameters->u_step);
    channel.u.limit = channel.roundChannelValue(UNIT_VOLT, MIN(parameters->u_limit, channel.u.max));

    channel.i.set = channel.roundChannelValue(UNIT_AMPER, MIN(parameters->i_set, channel.i.max));
    channel.i.step = channel.roundChannelValue(UNIT_AMPER, parameters->i_step);

    channel.p_limit = channel.roundChannelValue(UNIT_WATT, MIN(parameters->p_limit, channel.u.max * channel.i.max));

    channel.prot_conf.u_delay = parameters->u_delay;
    channel.prot_conf.u_level = parameters->u_level;
    channel.prot_conf.i_delay = parameters->i_delay;
    channel.prot_conf.p_delay = parameters->p_delay;
    channel.prot_conf.p_level = parameters->p_level;

    channel.prot_conf.flags.u_state = parameters->flags.u_state;
    channel.prot_conf.flags.u_type = parameters->flags.u_type;
    channel.prot_conf.flags.i_state = parameters->flags.i_state;
    channel.prot_conf.flags.p_state = parameters->flags.p_state;

    channel.setCurrentLimit(parameters->i_limit);

#ifdef EEZ_PLATFORM_SIMULATOR
    channel.simulator.load_enabled = parameters->load_enabled;
    channel.simulator.load = parameters->load;
    channel.simulator.voltProgExt = parameters->voltProgExt;
#endif

    channel.flags.outputEnabled = 
        channel.isTripped() ||
        (!persist_conf::devConf.outputProtectionMeasureDisabled && channel.isErrorInputVoltageDetectedWhenChannellIsOff()) ||
        mismatch ||
        (recallOptions & profile::RECALL_OPTION_FORCE_DISABLE_OUTPUT) ? 
            0 : 
            parameters->flags.output_enabled;
    channel.flags.senseEnabled = parameters->flags.sense_enabled;

    if (channel.params.features & CH_FEATURE_RPROG) {
        channel.flags.rprogEnabled = parameters->flags.rprog_enabled;
    } else {
        channel.flags.rprogEnabled = 0;
    }

    channel.displayValues[0] = parameters->displayValues[0];
    channel.displayValues[1] = parameters->displayValues[1];
    channel.ytViewRate = parameters->ytViewRate;
    if (channel.displayValues[0].type == 0 && channel.displayValues[1].type == 0) {
		channel.displayValues[0].type = DISPLAY_VALUE_VOLTAGE;
		channel.displayValues[0].scale = DISPLAY_VALUE_SCALE_LIMIT;

		channel.displayValues[1].type = DISPLAY_VALUE_CURRENT;
		channel.displayValues[1].scale = DISPLAY_VALUE_SCALE_LIMIT;
	}
    if (channel.ytViewRate == 0) {
        channel.ytViewRate = GUI_YT_VIEW_RATE_DEFAULT;
    }

    channel.flags.voltageTriggerMode = (TriggerMode)parameters->flags.u_triggerMode;
    channel.flags.currentTriggerMode = (TriggerMode)parameters->flags.i_triggerMode;
    channel.flags.triggerOutputState = parameters->flags.triggerOutputState;
    channel.flags.triggerOnListStop = parameters->flags.triggerOnListStop;
    channel.u.triggerLevel = channel.roundChannelValue(UNIT_VOLT, parameters->u_triggerValue);
    channel.i.triggerLevel = channel.roundChannelValue(UNIT_AMPER, parameters->i_triggerValue);
    list::setListCount(channel, parameters->listCount);

    channel.flags.trackingEnabled = parameters->flags.trackingEnabled;
    if (channel.flags.trackingEnabled) {
        ++numTrackingChannels;
    }

    channel.u.rampDuration = parameters->u_rampDuration;
    if (channel.u.rampDuration > 0 && channel.u.rampDuration < channel.params.U_RAMP_DURATION_MIN_VALUE) {
        channel.u.rampDuration = channel.params.U_RAMP_DURATION_MIN_VALUE;
    }
    channel.i.rampDuration = parameters->i_rampDuration;

    channel.outputDelayDuration = parameters->outputDelayDuration;

    stringCopy(channel.label, sizeof(channel.label), parameters->label);
    channel.color = parameters->color;
}

bool PsuModule::writePowerChannelProfileProperties(profile::WriteContext &ctx, const uint8_t *buffer) {
    auto parameters = (const PowerChannelProfileParameters *)buffer;

    WRITE_PROPERTY("output_enabled", parameters->flags.output_enabled);
    WRITE_PROPERTY("sense_enabled", parameters->flags.sense_enabled);
    WRITE_PROPERTY("u_state", parameters->flags.u_state);
    WRITE_PROPERTY("i_state", parameters->flags.i_state);
    WRITE_PROPERTY("p_state", parameters->flags.p_state);
    WRITE_PROPERTY("rprog_enabled", parameters->flags.rprog_enabled);
	WRITE_PROPERTY("u_triggerMode", parameters->flags.u_triggerMode);
    WRITE_PROPERTY("i_triggerMode", parameters->flags.i_triggerMode);
    WRITE_PROPERTY("currentRangeSelectionMode", parameters->flags.currentRangeSelectionMode);
    WRITE_PROPERTY("autoSelectCurrentRange", parameters->flags.autoSelectCurrentRange);
    WRITE_PROPERTY("triggerOutputState", parameters->flags.triggerOutputState);
    WRITE_PROPERTY("triggerOnListStop", parameters->flags.triggerOnListStop);
    WRITE_PROPERTY("u_type", parameters->flags.u_type);
    WRITE_PROPERTY("trackingEnabled", parameters->flags.trackingEnabled);

    WRITE_PROPERTY("u_set", parameters->u_set);
    WRITE_PROPERTY("u_step", parameters->u_step);
    WRITE_PROPERTY("u_limit", parameters->u_limit);
    WRITE_PROPERTY("u_delay", parameters->u_delay);
    WRITE_PROPERTY("u_level", parameters->u_level);
    WRITE_PROPERTY("i_set", parameters->i_set);
    WRITE_PROPERTY("i_step", parameters->i_step);
    WRITE_PROPERTY("i_limit", parameters->i_limit);
    WRITE_PROPERTY("i_delay", parameters->i_delay);
    WRITE_PROPERTY("p_limit", parameters->p_limit);
    WRITE_PROPERTY("p_delay", parameters->p_delay);
    WRITE_PROPERTY("p_level", parameters->p_level);
	
	WRITE_PROPERTY("displayValue1.type", parameters->displayValues[0].type);
	WRITE_PROPERTY("displayValue1.scale", parameters->displayValues[0].scale);
	WRITE_PROPERTY("displayValue1.range", parameters->displayValues[0].range);
	
	WRITE_PROPERTY("displayValue2.type", parameters->displayValues[1].type);
	WRITE_PROPERTY("displayValue2.scale", parameters->displayValues[1].scale);
	WRITE_PROPERTY("displayValue2.range", parameters->displayValues[1].range);

	WRITE_PROPERTY("ytViewRate", parameters->ytViewRate);

	WRITE_PROPERTY("u_triggerValue", parameters->u_triggerValue);
    WRITE_PROPERTY("i_triggerValue", parameters->i_triggerValue);
    WRITE_PROPERTY("listCount", parameters->listCount);

    WRITE_PROPERTY("u_rampDuration", parameters->u_rampDuration);
    WRITE_PROPERTY("i_rampDuration", parameters->i_rampDuration);

    WRITE_PROPERTY("outputDelayDuration", parameters->outputDelayDuration);

    WRITE_PROPERTY("label", parameters->label);
    WRITE_PROPERTY("color", parameters->color);

#ifdef EEZ_PLATFORM_SIMULATOR
    WRITE_PROPERTY("load_enabled", parameters->load_enabled);
    WRITE_PROPERTY("load", parameters->load);
    WRITE_PROPERTY("voltProgExt", parameters->voltProgExt);
#endif

    return true;
}

bool PsuModule::readPowerChannelProfileProperties(profile::ReadContext &ctx, uint8_t *buffer) {
    auto parameters = (PowerChannelProfileParameters *)buffer;

    READ_FLAG("output_enabled", parameters->flags.output_enabled);
    READ_FLAG("sense_enabled", parameters->flags.sense_enabled);
    READ_FLAG("u_state", parameters->flags.u_state);
    READ_FLAG("i_state", parameters->flags.i_state);
    READ_FLAG("p_state", parameters->flags.p_state);
    READ_FLAG("rprog_enabled", parameters->flags.rprog_enabled);
    READ_FLAG("u_triggerMode", parameters->flags.u_triggerMode);
    READ_FLAG("i_triggerMode", parameters->flags.i_triggerMode);
    READ_FLAG("currentRangeSelectionMode", parameters->flags.currentRangeSelectionMode);
    READ_FLAG("autoSelectCurrentRange", parameters->flags.autoSelectCurrentRange);
    READ_FLAG("triggerOutputState", parameters->flags.triggerOutputState);
    READ_FLAG("triggerOnListStop", parameters->flags.triggerOnListStop);
    READ_FLAG("u_type", parameters->flags.u_type);
    READ_FLAG("trackingEnabled", parameters->flags.trackingEnabled);

    READ_PROPERTY("u_set", parameters->u_set);
    READ_PROPERTY("u_step", parameters->u_step);
    READ_PROPERTY("u_limit", parameters->u_limit);
    READ_PROPERTY("u_delay", parameters->u_delay);
    READ_PROPERTY("u_level", parameters->u_level);
    READ_PROPERTY("i_set", parameters->i_set);
    READ_PROPERTY("i_step", parameters->i_step);
    READ_PROPERTY("i_limit", parameters->i_limit);
    READ_PROPERTY("i_delay", parameters->i_delay);
    READ_PROPERTY("p_limit", parameters->p_limit);
    READ_PROPERTY("p_delay", parameters->p_delay);
    READ_PROPERTY("p_level", parameters->p_level);

	READ_PROPERTY("displayValue1.type", parameters->displayValues[0].type);
	READ_PROPERTY("displayValue1.scale", parameters->displayValues[0].scale);
	READ_PROPERTY("displayValue1.range", parameters->displayValues[0].range);
	
	READ_PROPERTY("displayValue2.type", parameters->displayValues[1].type);
	READ_PROPERTY("displayValue2.scale", parameters->displayValues[1].scale);
	READ_PROPERTY("displayValue2.range", parameters->displayValues[1].range);

	READ_PROPERTY("ytViewRate", parameters->ytViewRate);
	
	READ_PROPERTY("u_triggerValue", parameters->u_triggerValue);
    READ_PROPERTY("i_triggerValue", parameters->i_triggerValue);
    READ_PROPERTY("listCount", parameters->listCount);

    READ_PROPERTY("u_rampDuration", parameters->u_rampDuration);
    READ_PROPERTY("i_rampDuration", parameters->i_rampDuration);

    READ_PROPERTY("outputDelayDuration", parameters->outputDelayDuration);

    READ_STRING_PROPERTY("label", parameters->label, PowerChannel::CHANNEL_LABEL_MAX_LENGTH);
    READ_PROPERTY("color", parameters->color);

#ifdef EEZ_PLATFORM_SIMULATOR
    READ_PROPERTY("load_enabled", parameters->load_enabled);
    READ_PROPERTY("load", parameters->load);
    READ_PROPERTY("voltProgExt", parameters->voltProgExt);
#endif

    return false;
}

bool PsuModule::getProfileOutputEnable(uint8_t *buffer) {
    auto parameters = (PowerChannelProfileParameters *)buffer;
    return parameters->flags.output_enabled;
}

float PsuModule::getProfileUSet(uint8_t *buffer) {
    auto parameters = (PowerChannelProfileParameters *)buffer;
    return parameters->u_set;
}

float PsuModule::getProfileISet(uint8_t *buffer) {
    auto parameters = (PowerChannelProfileParameters *)buffer;
    return parameters->i_set;
}

bool PsuModule::testAutoRecallValuesMatch(uint8_t *bufferRecall, uint8_t *bufferDefault) {
    auto recallParameters = (PowerChannelProfileParameters *)bufferRecall;
    auto defaultParameters = (PowerChannelProfileParameters *)bufferDefault;

    return 
        recallParameters->u_set == defaultParameters->u_set &&
        recallParameters->i_set == defaultParameters->i_set;
}

eez_err_t PsuModule::getLabel(const char *&label) {
    return SCPI_ERROR_HARDWARE_MISSING;
}

eez_err_t PsuModule::setLabel(const char *label, int length) {
    return SCPI_ERROR_HARDWARE_MISSING;
}

eez_err_t PsuModule::getColor(uint8_t &color) {
    return SCPI_ERROR_HARDWARE_MISSING;
}

eez_err_t PsuModule::setColor(uint8_t color) {
    return SCPI_ERROR_HARDWARE_MISSING;
}

size_t PsuModule::getChannelLabelMaxLength(int subchannelIndex) {
    return PowerChannel::CHANNEL_LABEL_MAX_LENGTH;
}

const char *PsuModule::getChannelLabel(int subchannelIndex) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    return channel->getLabel();
}

const char *PsuModule::getDefaultChannelLabel(int subchannelIndex) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    return channel->getDefaultLabel();
}

eez_err_t PsuModule::getChannelLabel(int subchannelIndex, const char *&label) {
    label = getChannelLabel(subchannelIndex);
    return SCPI_RES_OK;
}

eez_err_t PsuModule::setChannelLabel(int subchannelIndex, const char *label, int length) {
    if (length == -1) {
        length = strlen(label);
    }
    if (length > (int)PowerChannel::CHANNEL_LABEL_MAX_LENGTH) {
        length = PowerChannel::CHANNEL_LABEL_MAX_LENGTH;
    }

    PowerChannel *channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    memcpy(channel->label, label, length);
    channel->label[length] = 0;
    return SCPI_RES_OK;
}

uint8_t PsuModule::getChannelColor(int subchannelIndex) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    return channel->color;
}

eez_err_t PsuModule::getChannelColor(int subchannelIndex, uint8_t &color) {
    color = getChannelColor(subchannelIndex);
    return SCPI_RES_OK;
}

eez_err_t PsuModule::setChannelColor(int subchannelIndex, uint8_t color) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    channel->color = color;
    return SCPI_RES_OK;
}

bool PsuModule::getCalibrationConfiguration(int subchannelIndex, CalibrationConfiguration &calConf, int *err) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    memcpy(&calConf, &channel->cal_conf, sizeof(CalibrationConfiguration));
    return true;
}

bool PsuModule::setCalibrationConfiguration(int subchannelIndex, const CalibrationConfiguration &calConf, int *err) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    memcpy(&channel->cal_conf, &calConf, sizeof(CalibrationConfiguration));
    return true;
}

bool PsuModule::getCalibrationRemark(int subchannelIndex, const char *&calibrationRemark, int *err) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    calibrationRemark = channel->cal_conf.calibrationRemark;
    return true;
}

bool PsuModule::getCalibrationDate(int subchannelIndex, uint32_t &calibrationDate, int *err) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    calibrationDate = channel->cal_conf.calibrationDate;
    return true;
}

int PsuModule::getNumDlogResources(int subchannelIndex) {
    if (
        slotIndex == 1 && (
            channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL || 
            channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES
        )
    ) {
        return 0;
    }

    return 3;
}

DlogResourceType PsuModule::getDlogResourceType(int subchannelIndex, int resourceIndex) {
    static const DlogResourceType g_resourceTypes[] = { DLOG_RESOURCE_TYPE_U, DLOG_RESOURCE_TYPE_I, DLOG_RESOURCE_TYPE_P };
    return g_resourceTypes[resourceIndex];
}

static char g_resourceLabel[20];

const char *PsuModule::getDlogResourceLabel(int subchannelIndex, int resourceIndex) {
    static const char *g_resourceTypeLabels[] = { "U", "I", "P" };
    auto channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    snprintf(g_resourceLabel, sizeof(g_resourceLabel), "%s %s", channel->getLabelOrDefault(), g_resourceTypeLabels[resourceIndex]);
    return g_resourceLabel;
}

int PsuModule::getNumFunctionGeneratorResources(int subchannelIndex) {
	auto channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});

	if (channel->powerChannelIndex == 1 && (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL || channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES)) {
		return 0;
	}

	if (channel->flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; i++) {
            if (PowerChannel::get(i).flags.trackingEnabled) {
				if (channel->powerChannelIndex > PowerChannel::get(i).powerChannelIndex) {
					return 0;
				}
				break;
            }
        }
    }
	
	return 2;
}

FunctionGeneratorResourceType PsuModule::getFunctionGeneratorResourceType(int subchannelIndex, int resourceIndex) {
	return resourceIndex == 0 ? FUNCTION_GENERATOR_RESOURCE_TYPE_U : FUNCTION_GENERATOR_RESOURCE_TYPE_I;
}

bool PsuModule::getFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode &triggerMode, int *err) {
    if (resourceIndex == 0) {
        triggerMode = getVoltageTriggerMode(subchannelIndex);
        return true;
    }

    if (resourceIndex == 1) {
        triggerMode = getCurrentTriggerMode(subchannelIndex);
        return true;
    }

    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }

    return false;
}

bool PsuModule::setFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode triggerMode, int *err) {
    if (resourceIndex == 0) {
        setVoltageTriggerMode(subchannelIndex, triggerMode);
        return true;
    }

    if (resourceIndex == 1) {
        setCurrentTriggerMode(subchannelIndex, triggerMode);
        return true;
    }

    if (err) {
        *err = SCPI_ERROR_HARDWARE_MISSING;
    }

    return false;
}

const char *PsuModule::getFunctionGeneratorResourceLabel(int subchannelIndex, int resourceIndex) {
    static const char *g_resourceTypeLabels[] = { "U", "I" };
    auto channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    snprintf(g_resourceLabel, sizeof(g_resourceLabel), "%s %s", channel->getLabelOrDefault(), g_resourceTypeLabels[resourceIndex]);
    return g_resourceLabel;
}

void PsuModule::getFunctionGeneratorAmplitudeInfo(int subchannelIndex, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues) {
    auto channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (resourceIndex == 0) {
        min = getUMin(subchannelIndex);
        max = getUMax(subchannelIndex);
        if (stepValues) {
            channel->getVoltageStepValues(stepValues, false);
        }
    } else {
		min = getIMin(subchannelIndex);
		max = getIMax(subchannelIndex);
		if (stepValues) {
            channel->getCurrentStepValues(stepValues, false, true);
        }
    }
}

bool PsuModule::isMicroAmperAllowed(int subchannelIndex) {
	return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isMicroAmperAllowed();
}

bool PsuModule::isAmperAllowed(int subchannelIndex) {
	return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isAmperAllowed();
}

////////////////////////////////////////////////////////////////////////////////
// Power channel operations dispatched from psu::channel_dispatcher.
// See comment on struct Module in index.h.
////////////////////////////////////////////////////////////////////////////////

using channel_dispatcher::getCouplingType;

bool PsuModule::outputEnable(int subchannelIndex, bool enable, int *err) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (enable) {
        bool callTriggerAbort;
        if (!channel_dispatcher::testOutputEnable(channel, enable, callTriggerAbort, err)) {
            return false;
        }
    }

    outputEnableOnNextSync(subchannelIndex, enable);
    channel_dispatcher::syncOutputEnable();
    return true;
}

bool PsuModule::isTrackingAllowed(int subchannelIndex, int couplingType, int *err) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});

    if (!channel.isOk()) {
        if (err) {
            *err = SCPI_ERROR_HARDWARE_ERROR;
        }
        return false;
    }

    if (CH_NUM < 2) {
        if (err) {
            *err = SCPI_ERROR_HARDWARE_MISSING;
        }
        return false;
    }

    if (channel.powerChannelIndex < 2 && (couplingType == channel_dispatcher::COUPLING_TYPE_SERIES || couplingType == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (err) {
            *err = SCPI_ERROR_EXECUTE_ERROR_CHANNELS_ARE_COUPLED;
        }
        return false;
    }

    return true;
}

float PsuModule::getValuePrecision(int subchannelIndex, Unit unit, float value) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.flags.trackingEnabled) {
        return channel_dispatcher::getTrackingValuePrecision(unit, value);
    }
    return channel.getValuePrecision(unit, value);
}

float PsuModule::roundChannelValue(int subchannelIndex, Unit unit, float value) {
    return roundPrec(value, getValuePrecision(subchannelIndex, unit, value));
}

float PsuModule::getUSet(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).getUSet() + PowerChannel::get(1).getUSet();
    }
    return channel.getUSet();
}

float PsuModule::getUMon(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.mon + PowerChannel::get(1).u.mon;
    }
    return channel.u.mon;
}

float PsuModule::getUMonLast(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.mon_last + PowerChannel::get(1).u.mon_last;
    }
    return channel.u.mon_last;
}

float PsuModule::getUMonDac(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.mon_dac + PowerChannel::get(1).u.mon_dac;
    }
    return channel.u.mon_dac;
}

float PsuModule::getUMonDacLast(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.mon_dac_last + PowerChannel::get(1).u.mon_dac_last;
    }
    return channel.u.mon_dac_last;
}

float PsuModule::getULimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return 2 * MIN(PowerChannel::get(0).getVoltageLimit(), PowerChannel::get(1).getVoltageLimit());
    }
    return channel.getVoltageLimit();
}

float PsuModule::getUMaxLimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return 2 * MIN(PowerChannel::get(0).getVoltageMaxLimit(), PowerChannel::get(1).getVoltageMaxLimit());
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return MIN(PowerChannel::get(0).getVoltageMaxLimit(), PowerChannel::get(1).getVoltageMaxLimit());
    } else if (channel.flags.trackingEnabled) {
        float value = channel.getVoltageMaxLimit();
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MIN(value, trackingChannel.getVoltageMaxLimit());
                }
            }
        }
        return value;
    }
    return channel.getVoltageMaxLimit();
}

float PsuModule::getUMin(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return 2 * MAX(PowerChannel::get(0).u.min, PowerChannel::get(1).u.min);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return MAX(PowerChannel::get(0).u.min, PowerChannel::get(1).u.min);
    } else if (channel.flags.trackingEnabled) {
        float value = channel.u.min;
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MAX(value, trackingChannel.u.min);
                }
            }
        }
        return value;
    }
    return channel.u.min;
}

float PsuModule::getUDef(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).u.def + PowerChannel::get(1).u.def;
    }
    return channel.u.def;
}

float PsuModule::getUMax(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return 2 * MIN(PowerChannel::get(0).u.max, PowerChannel::get(1).u.max);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return MIN(PowerChannel::get(0).u.max, PowerChannel::get(1).u.max);
    } else if (channel.flags.trackingEnabled) {
        float value = channel.u.max;
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MIN(value, trackingChannel.u.max);
                }
            }
        }
        return value;
    }
    return channel.u.max;
}

float PsuModule::getUMaxOvpLimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.flags.rprogEnabled) {
        return getUMax(subchannelIndex) + 0.05f;
    }
    return getUMax(subchannelIndex);
}

float PsuModule::getUMaxOvpLevel(int subchannelIndex) {
    return getUMax(subchannelIndex) + 0.05f;
}

float PsuModule::getUProtectionLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return PowerChannel::get(0).prot_conf.u_level + PowerChannel::get(1).prot_conf.u_level + 0.01f;
    }
    return channel.prot_conf.u_level;
}

void PsuModule::setVoltageEx(int subchannelIndex, float voltage) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        PowerChannel::get(0).setVoltage(voltage / 2);
        PowerChannel::get(1).setVoltage(voltage / 2);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        PowerChannel::get(0).setVoltage(voltage);
        PowerChannel::get(1).setVoltage(voltage);
    } else if (channel.flags.trackingEnabled) {
        voltage = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, voltage);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setVoltage(voltage);
            }
        }
    } else {
        channel.setVoltage(voltage);
    }
}

void PsuModule::setVoltageStep(int subchannelIndex, float voltageStep) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).u.step = voltageStep;
        PowerChannel::get(1).u.step = voltageStep;
    } else if (channel.flags.trackingEnabled) {
        voltageStep = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, voltageStep);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.u.step = voltageStep;
            }
        }
    } else {
        channel.u.step = voltageStep;
    }
}

void PsuModule::setVoltageLimit(int subchannelIndex, float limit) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        PowerChannel::get(0).setVoltageLimit(limit / 2);
        PowerChannel::get(1).setVoltageLimit(limit / 2);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        PowerChannel::get(0).setVoltageLimit(limit);
        PowerChannel::get(1).setVoltageLimit(limit);
    } else if (channel.flags.trackingEnabled) {
        limit = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, limit);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setVoltageLimit(limit);
            }
        }
    } else {
        channel.setVoltageLimit(limit);
    }
}

void PsuModule::setOvpParameters(int subchannelIndex, int state, int type, float level, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});

    if (!state && isOvpTripped(subchannelIndex)) {
        clearOvpProtection(subchannelIndex);
    }

    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        float coupledLevel = getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES ? level / 2 : level;

        coupledLevel = roundPrec(coupledLevel, PowerChannel::get(0).getVoltageResolution());

        PowerChannel::get(0).prot_conf.flags.u_state = state;
        if (PowerChannel::get(0).params.features & CH_FEATURE_HW_OVP) {
            PowerChannel::get(0).prot_conf.flags.u_type = type;
        }
        PowerChannel::get(0).prot_conf.u_level = coupledLevel;
        PowerChannel::get(0).prot_conf.u_delay = delay;

        PowerChannel::get(1).prot_conf.flags.u_state = state;
        if (PowerChannel::get(1).params.features & CH_FEATURE_HW_OVP) {
            PowerChannel::get(1).prot_conf.flags.u_type = type;
        }
        PowerChannel::get(1).prot_conf.u_level = coupledLevel;
        PowerChannel::get(1).prot_conf.u_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        level = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, level);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.u_state = state;
                if (trackingChannel.params.features & CH_FEATURE_HW_OVP) {
                    trackingChannel.prot_conf.flags.u_type = type;
                }
                trackingChannel.prot_conf.u_level = level;
                trackingChannel.prot_conf.u_delay = delay;
            }
        }
    } else {
        channel.prot_conf.flags.u_state = state;
        if (channel.params.features & CH_FEATURE_HW_OVP) {
            channel.prot_conf.flags.u_type = type;
        }
        channel.prot_conf.u_level = roundPrec(level, channel.getVoltageResolution());
        channel.prot_conf.u_delay = delay;
    }
}

void PsuModule::setOvpState(int subchannelIndex, int state) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.flags.u_state = state;
        PowerChannel::get(1).prot_conf.flags.u_state = state;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.u_state = state;
            }
        }
    } else {
        channel.prot_conf.flags.u_state = state;
    }
}

void PsuModule::setOvpType(int subchannelIndex, int type) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (PowerChannel::get(0).params.features & CH_FEATURE_HW_OVP) {
            PowerChannel::get(0).prot_conf.flags.u_type = type;
        }
        if (PowerChannel::get(1).params.features & CH_FEATURE_HW_OVP) {
            PowerChannel::get(1).prot_conf.flags.u_type = type;
        }
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.params.features & CH_FEATURE_HW_OVP) {
                if (trackingChannel.flags.trackingEnabled) {
                    trackingChannel.prot_conf.flags.u_type = type;
                }
            }
        }
    } else {
        if (channel.params.features & CH_FEATURE_HW_OVP) {
            channel.prot_conf.flags.u_type = type;
        }
    }
}

void PsuModule::setOvpLevel(int subchannelIndex, float level) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        float coupledLevel = getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES ? level / 2 : level;
        coupledLevel = roundPrec(coupledLevel, PowerChannel::get(0).getVoltageResolution());
        PowerChannel::get(0).prot_conf.u_level = coupledLevel;
        PowerChannel::get(1).prot_conf.u_level = coupledLevel;
    } else if (channel.flags.trackingEnabled) {
        level = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, level);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.u_level = level;
            }
        }
    } else {
        channel.prot_conf.u_level = roundPrec(level, channel.getVoltageResolution());
    }
}

void PsuModule::setOvpDelay(int subchannelIndex, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.u_delay = delay;
        PowerChannel::get(1).prot_conf.u_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.u_delay = delay;
            }
        }
    } else {
        channel.prot_conf.u_delay = delay;
    }
}

////////////////////////////////////////////////////////////////////////////////

float PsuModule::getISet(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).getISet() + PowerChannel::get(1).getISet();
    }
    return channel.getISet();
}

float PsuModule::getIMon(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).i.mon + PowerChannel::get(1).i.mon;
    }
    return channel.i.mon;
}

float PsuModule::getIMonLast(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).i.mon_last + PowerChannel::get(1).i.mon_last;
    }
    return channel.i.mon_last;
}

float PsuModule::getIMonDac(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).i.mon_dac + PowerChannel::get(1).i.mon_dac;
    }
    return channel.i.mon_dac;
}

float PsuModule::getILimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return 2 * MIN(PowerChannel::get(0).getCurrentLimit(), PowerChannel::get(1).getCurrentLimit());
    }
    return channel.getCurrentLimit();
}

float PsuModule::getIMaxLimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return 2 * MIN(PowerChannel::get(0).getMaxCurrentLimit(), PowerChannel::get(1).getMaxCurrentLimit());
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return MIN(PowerChannel::get(0).getMaxCurrentLimit(), PowerChannel::get(1).getMaxCurrentLimit());
    } else if (channel.flags.trackingEnabled) {
        float value = channel.getMaxCurrentLimit();
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MIN(value, trackingChannel.getMaxCurrentLimit());
                }
            }
        }
        return value;
    }
    return channel.getMaxCurrentLimit();
}

float PsuModule::getIMin(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return 2 * MAX(PowerChannel::get(0).i.min, PowerChannel::get(1).i.min);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return MAX(PowerChannel::get(0).i.min, PowerChannel::get(1).i.min);
    } else if (channel.flags.trackingEnabled) {
        float value = channel.i.min;
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MAX(value, trackingChannel.i.min);
                }
            }
        }
        return value;
    }
    return channel.i.min;
}

float PsuModule::getIDef(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return PowerChannel::get(0).i.def + PowerChannel::get(1).i.def;
    }
    return channel.i.def;
}

float PsuModule::getIMax(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        return 2 * MIN(PowerChannel::get(0).i.max, PowerChannel::get(1).i.max);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        return MIN(PowerChannel::get(0).i.max, PowerChannel::get(1).i.max);
    } else if (channel.flags.trackingEnabled) {
        float value = channel.i.max;
        for (int i = 0; i < CH_NUM; ++i) {
            if (i != channel.powerChannelIndex) {
                const PowerChannel &trackingChannel = PowerChannel::get(i);
                if (trackingChannel.flags.trackingEnabled) {
                    value = MIN(value, trackingChannel.i.max);
                }
            }
        }
        return value;
    }
    return channel.i.max;
}

void PsuModule::setCurrentEx(int subchannelIndex, float current) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        PowerChannel::get(0).setCurrent(current / 2);
        PowerChannel::get(1).setCurrent(current / 2);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        PowerChannel::get(0).setCurrent(current);
        PowerChannel::get(1).setCurrent(current);
    } else if (channel.flags.trackingEnabled) {
        current = channel_dispatcher::roundTrackingValuePrecision(UNIT_AMPER, current);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setCurrent(current);
            }
        }
    } else {
        channel.setCurrent(current);
    }
}

void PsuModule::setCurrentStep(int subchannelIndex, float currentStep) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).i.step = currentStep;
        PowerChannel::get(1).i.step = currentStep;
    } else if (channel.flags.trackingEnabled) {
        currentStep = channel_dispatcher::roundTrackingValuePrecision(UNIT_AMPER, currentStep);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.i.step = currentStep;
            }
        }
    } else {
        channel.i.step = currentStep;
    }
}

void PsuModule::setCurrentLimit(int subchannelIndex, float limit) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
        PowerChannel::get(0).setCurrentLimit(limit / 2);
        PowerChannel::get(1).setCurrentLimit(limit / 2);
    } else if (channel.powerChannelIndex < 2 && getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
        PowerChannel::get(0).setCurrentLimit(limit);
        PowerChannel::get(1).setCurrentLimit(limit);
    } else if (channel.flags.trackingEnabled) {
        limit = channel_dispatcher::roundTrackingValuePrecision(UNIT_AMPER, limit);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setCurrentLimit(limit);
            }
        }
    } else {
        channel.setCurrentLimit(limit);
    }
}

void PsuModule::setOcpParameters(int subchannelIndex, int state, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});

    if (!state && isOcpTripped(subchannelIndex)) {
        clearOcpProtection(subchannelIndex);
    }

    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.flags.i_state = state;
        PowerChannel::get(0).prot_conf.i_delay = delay;

        PowerChannel::get(1).prot_conf.flags.i_state = state;
        PowerChannel::get(1).prot_conf.i_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.i_state = state;
                trackingChannel.prot_conf.i_delay = delay;
            }
        }
    } else {
        channel.prot_conf.flags.i_state = state;
        channel.prot_conf.i_delay = delay;
    }
}

void PsuModule::setOcpState(int subchannelIndex, int state) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.flags.i_state = state;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.i_state = state;
            }
        }
    } else {
        channel.prot_conf.flags.i_state = state;
    }
}

void PsuModule::setOcpDelay(int subchannelIndex, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.i_delay = delay;
        PowerChannel::get(1).prot_conf.i_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.i_delay = delay;
            }
        }
    } else {
        channel.prot_conf.i_delay = delay;
    }
}

////////////////////////////////////////////////////////////////////////////////

float PsuModule::getPowerLimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return 2 * MIN(PowerChannel::get(0).getPowerLimit(), PowerChannel::get(1).getPowerLimit());
    }
    return channel.getPowerLimit();
}

float PsuModule::getPowerMaxLimit(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return 2 * MIN(PowerChannel::get(0).params.PTOT, PowerChannel::get(1).params.PTOT);
    }
    return channel.params.PTOT;
}

float PsuModule::getPowerDefaultLimit(int subchannelIndex) {
    return getPowerMaxLimit(subchannelIndex);
}

float PsuModule::getPowerProtectionLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).prot_conf.p_level + PowerChannel::get(1).prot_conf.p_level;
    }
    return channel.prot_conf.p_level;
}

void PsuModule::setPowerLimit(int subchannelIndex, float limit) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setPowerLimit(limit / 2);
        PowerChannel::get(1).setPowerLimit(limit / 2);
    } else if (channel.flags.trackingEnabled) {
        limit = channel_dispatcher::roundTrackingValuePrecision(UNIT_WATT, limit);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setPowerLimit(limit);
            }
        }
    } else {
        channel.setPowerLimit(limit);
    }

    if (getOppLevel(subchannelIndex) > getPowerLimit(subchannelIndex)) {
        setOppLevel(subchannelIndex, getPowerLimit(subchannelIndex));
    }
}

float PsuModule::getOppLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).prot_conf.p_level + PowerChannel::get(1).prot_conf.p_level;
    }
    return channel.prot_conf.p_level;
}

float PsuModule::getOppMinLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return 2 * MAX(PowerChannel::get(0).params.OPP_MIN_LEVEL, PowerChannel::get(1).params.OPP_MIN_LEVEL);
    }
    return channel.params.OPP_MIN_LEVEL;
}

float PsuModule::getOppMaxLevel(int subchannelIndex) {
    return getPowerLimit(subchannelIndex);
}

float PsuModule::getOppDefaultLevel(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).params.OPP_DEFAULT_LEVEL + PowerChannel::get(1).params.OPP_DEFAULT_LEVEL;
    }
    return channel.params.OPP_DEFAULT_LEVEL;
}

void PsuModule::setOppParameters(int subchannelIndex, int state, float level, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});

    if (!state && isOppTripped(subchannelIndex)) {
        clearOppProtection(subchannelIndex);
    }

    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        float coupledLevel = level / 2;

        coupledLevel = roundPrec(coupledLevel, PowerChannel::get(0).getPowerResolution());

        PowerChannel::get(0).prot_conf.flags.p_state = state;
        PowerChannel::get(0).prot_conf.p_level = coupledLevel;
        PowerChannel::get(0).prot_conf.p_delay = delay;

        PowerChannel::get(1).prot_conf.flags.p_state = state;
        PowerChannel::get(1).prot_conf.p_level = coupledLevel;
        PowerChannel::get(1).prot_conf.p_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        level = channel_dispatcher::roundTrackingValuePrecision(UNIT_WATT, level);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.p_state = state;
                trackingChannel.prot_conf.p_level = level;
                trackingChannel.prot_conf.p_delay = delay;
            }
        }
    } else {
        channel.prot_conf.flags.p_state = state;
        channel.prot_conf.p_level = roundPrec(level, channel.getPowerResolution());
        channel.prot_conf.p_delay = delay;
    }
}

void PsuModule::setOppState(int subchannelIndex, int state) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.flags.p_state = state;
        PowerChannel::get(1).prot_conf.flags.p_state = state;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.flags.p_state = state;
            }
        }
    } else {
        channel.prot_conf.flags.p_state = state;
    }
}

void PsuModule::setOppLevel(int subchannelIndex, float level) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        float coupledLevel = level / 2;

        coupledLevel = roundPrec(coupledLevel, PowerChannel::get(0).getPowerResolution());

        PowerChannel::get(0).prot_conf.p_level = coupledLevel;
        PowerChannel::get(1).prot_conf.p_level = coupledLevel;
    } else if (channel.flags.trackingEnabled) {
        level = channel_dispatcher::roundTrackingValuePrecision(UNIT_WATT, level);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.p_level = level;
            }
        }
    } else {
        channel.prot_conf.p_level = roundPrec(level, channel.getPowerResolution());
    }
}

void PsuModule::setOppDelay(int subchannelIndex, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    delay = roundPrec(delay, 0.001f);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).prot_conf.p_delay = delay;
        PowerChannel::get(1).prot_conf.p_delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.prot_conf.p_delay = delay;
            }
        }
    } else {
        channel.prot_conf.p_delay = delay;
    }
}

void PsuModule::setVoltageRampDuration(int subchannelIndex, float duration) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    duration = roundPrec(duration, RAMP_DURATION_PREC);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).u.rampDuration = duration;
        PowerChannel::get(1).u.rampDuration = duration;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.u.rampDuration = duration;
            }
        }
    } else {
        channel.u.rampDuration = duration;
    }
}

void PsuModule::setCurrentRampDuration(int subchannelIndex, float duration) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    duration = roundPrec(duration, RAMP_DURATION_PREC);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).i.rampDuration = duration;
        PowerChannel::get(1).i.rampDuration = duration;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.i.rampDuration = duration;
            }
        }
    } else {
        channel.i.rampDuration = duration;
    }
}

void PsuModule::setOutputDelayDuration(int subchannelIndex, float duration) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    duration = roundPrec(duration, RAMP_DURATION_PREC);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).outputDelayDuration = duration;
        PowerChannel::get(1).outputDelayDuration = duration;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.outputDelayDuration = duration;
            }
        }
    } else {
        channel.outputDelayDuration = duration;
    }
}

void PsuModule::outputEnableOnNextSync(int subchannelIndex, bool enable) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).flags.doOutputEnableOnNextSync = 1;
        PowerChannel::get(0).flags.outputEnabledValueOnNextSync = enable;

        PowerChannel::get(1).flags.doOutputEnableOnNextSync = 1;
        PowerChannel::get(1).flags.outputEnabledValueOnNextSync = enable;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.flags.doOutputEnableOnNextSync = 1;
                trackingChannel.flags.outputEnabledValueOnNextSync = enable;
            }
        }
    } else {
        channel.flags.doOutputEnableOnNextSync = 1;
        channel.flags.outputEnabledValueOnNextSync = enable;
    }
}

void PsuModule::calibrationEnable(int subchannelIndex, bool enable) {
    PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->calibrationEnable(enable);
}

void PsuModule::remoteSensingEnable(int subchannelIndex, bool enable) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).remoteSensingEnable(enable);
        PowerChannel::get(1).remoteSensingEnable(enable);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.remoteSensingEnable(enable);
            }
        }
    } else {
        channel.remoteSensingEnable(enable);
    }
}

////////////////////////////////////////////////////////////////////////////////

bool PsuModule::isTripped(int subchannelIndex, int &powerChannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (PowerChannel::get(0).isTripped()) {
            powerChannelIndex = 0;
            return true;
        }
        powerChannelIndex = 1;
        return PowerChannel::get(1).isTripped();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.isTripped()) {
                powerChannelIndex = i;
                return true;
            }
        }
        return false;
    } else {
        if (channel.isTripped()) {
            powerChannelIndex = channel.powerChannelIndex;
            return true;
        }

        bool triggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(channel.slotAndSubchannelIndex) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(channel.slotAndSubchannelIndex) != TRIGGER_MODE_FIXED;
        if (triggerModeEnabled) {
            for (int i = 0; i < CH_NUM; ++i) {
                if (i != channel.powerChannelIndex) {
                    PowerChannel &otherChannel = PowerChannel::get(i);
                    bool otherTriggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(otherChannel.slotAndSubchannelIndex) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(otherChannel.slotAndSubchannelIndex) != TRIGGER_MODE_FIXED;
                    if (otherTriggerModeEnabled && otherChannel.isTripped()) {
                        powerChannelIndex = i;
                        return true;
                    }
                }
            }
        }
        return false;
    }
}

bool PsuModule::isSignificantInputVoltageDetectedWhenChannellIsOff(int subchannelIndex, int &powerChannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (PowerChannel::get(0).isSignificantInputVoltageDetectedWhenChannellIsOff()) {
            powerChannelIndex = 0;
            return true;
        }
        powerChannelIndex = 1;
        return PowerChannel::get(1).isSignificantInputVoltageDetectedWhenChannellIsOff();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.isSignificantInputVoltageDetectedWhenChannellIsOff()) {
                powerChannelIndex = i;
                return true;
            }
        }
        return false;
    } else {
        if (channel.isSignificantInputVoltageDetectedWhenChannellIsOff()) {
            powerChannelIndex = channel.powerChannelIndex;
            return true;
        }

        bool triggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(channel.slotAndSubchannelIndex) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(channel.slotAndSubchannelIndex) != TRIGGER_MODE_FIXED;
        if (triggerModeEnabled) {
            for (int i = 0; i < CH_NUM; ++i) {
                if (i != channel.powerChannelIndex) {
                    PowerChannel &otherChannel = PowerChannel::get(i);
                    bool otherTriggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(otherChannel.slotAndSubchannelIndex) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(otherChannel.slotAndSubchannelIndex) != TRIGGER_MODE_FIXED;
                    if (otherTriggerModeEnabled && otherChannel.isSignificantInputVoltageDetectedWhenChannellIsOff()) {
                        powerChannelIndex = i;
                        return true;
                    }
                }
            }
        }
        return false;
    }    
}

bool PsuModule::isErrorInputVoltageDetectedWhenChannellIsOff(int subchannelIndex, int &powerChannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        if (PowerChannel::get(0).isErrorInputVoltageDetectedWhenChannellIsOff()) {
            powerChannelIndex = 0;
            return true;
        }
        powerChannelIndex = 1;
        return PowerChannel::get(1).isErrorInputVoltageDetectedWhenChannellIsOff();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.isErrorInputVoltageDetectedWhenChannellIsOff()) {
                powerChannelIndex = i;
                return true;
            }
        }
        return false;
    } else {
        if (channel.isErrorInputVoltageDetectedWhenChannellIsOff()) {
            powerChannelIndex = channel.powerChannelIndex;
            return true;
        }

        bool triggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(channel.slotAndSubchannelIndex) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(channel.slotAndSubchannelIndex) != TRIGGER_MODE_FIXED;
        if (triggerModeEnabled) {
            for (int i = 0; i < CH_NUM; ++i) {
                if (i != channel.powerChannelIndex) {
                    PowerChannel &otherChannel = PowerChannel::get(i);
                    bool otherTriggerModeEnabled = channel_dispatcher::getVoltageTriggerMode(otherChannel.slotAndSubchannelIndex) != TRIGGER_MODE_FIXED || channel_dispatcher::getCurrentTriggerMode(otherChannel.slotAndSubchannelIndex) != TRIGGER_MODE_FIXED;
                    if (otherTriggerModeEnabled && otherChannel.isErrorInputVoltageDetectedWhenChannellIsOff()) {
                        powerChannelIndex = i;
                        return true;
                    }
                }
            }
        }
        return false;
    }
}

void PsuModule::clearProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearProtection();
        PowerChannel::get(1).clearProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearProtection();
            }
        }
    } else {
        channel.clearProtection();
    }
}

void PsuModule::clearOvpProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearOvpProtection();
        PowerChannel::get(1).clearOvpProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearOvpProtection();
            }
        }
    } else {
        channel.clearOvpProtection();
    }
}

void PsuModule::clearOcpProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearOcpProtection();
        PowerChannel::get(1).clearOcpProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearOcpProtection();
            }
        }
    } else {
        channel.clearOcpProtection();
    }
}

void PsuModule::clearOppProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearOppProtection();
        PowerChannel::get(1).clearOppProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearOppProtection();
            }
        }
    } else {
        channel.clearOppProtection();
    }
}

void PsuModule::clearOtpProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).clearOtpProtection();
        PowerChannel::get(1).clearOtpProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.clearOtpProtection();
            }
        }
    } else {
        channel.clearOtpProtection();
    }
}

void PsuModule::disableProtection(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).disableProtection();
        PowerChannel::get(1).disableProtection();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.disableProtection();
            }
        }
    } else {
        channel.disableProtection();
    }
}

bool PsuModule::isOvpTripped(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).ovp.flags.tripped || PowerChannel::get(1).ovp.flags.tripped;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.ovp.flags.tripped) {
                return true;
            }
        }
        return false;
    } else {
        return channel.ovp.flags.tripped;
    }
}

bool PsuModule::isOcpTripped(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).ocp.flags.tripped || PowerChannel::get(1).ocp.flags.tripped;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.ocp.flags.tripped) {
                return true;
            }
        }
        return false;
    } else {
        return channel.ocp.flags.tripped;
    }
}

bool PsuModule::isOppTripped(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).opp.flags.tripped || PowerChannel::get(1).opp.flags.tripped;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && trackingChannel.opp.flags.tripped) {
                return true;
            }
        }
        return false;
    } else {
        return channel.opp.flags.tripped;
    }
}

bool PsuModule::isOtpTripped(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return temperature::sensors[temp_sensor::CH1].isTripped() || temperature::sensors[temp_sensor::CH2].isTripped();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled && temperature::sensors[temp_sensor::CH1 + i].isTripped()) {
                return true;
            }
        }
        return false;
    } else {
        return temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].isTripped();
    }
}

void PsuModule::setOtpParameters(int subchannelIndex, int state, float level, float delay) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});

    if (!state && isOtpTripped(subchannelIndex)) {
        clearOtpProtection(subchannelIndex);
    }

    delay = roundPrec(delay, 0.001f);
    level = roundPrec(level, 1);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        temperature::sensors[temp_sensor::CH1].prot_conf.state = state ? true : false;
        temperature::sensors[temp_sensor::CH1].prot_conf.level = level;
        temperature::sensors[temp_sensor::CH1].prot_conf.delay = delay;

        temperature::sensors[temp_sensor::CH2].prot_conf.state = state ? true : false;
        temperature::sensors[temp_sensor::CH2].prot_conf.level = level;
        temperature::sensors[temp_sensor::CH2].prot_conf.delay = delay;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                temperature::sensors[temp_sensor::CH1 + i].prot_conf.state = state ? true : false;
                temperature::sensors[temp_sensor::CH1 + i].prot_conf.level = level;
                temperature::sensors[temp_sensor::CH1 + i].prot_conf.delay = delay;
            }
        }
    } else {
        temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].prot_conf.state = state ? true : false;
        temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].prot_conf.level = level;
        temperature::sensors[temp_sensor::CH1 + channel.powerChannelIndex].prot_conf.delay = delay;
    }
}

////////////////////////////////////////////////////////////////////////////////

void PsuModule::setDisplayViewSettings(int subchannelIndex, void *displayValuesArg, float ytViewRate) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    DisplayValue *displayValues = (DisplayValue *)displayValuesArg;

    bool resetHistory = false;

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).displayValues[0] = displayValues[0];
        PowerChannel::get(0).displayValues[1] = displayValues[1];
        if (PowerChannel::get(0).ytViewRate != ytViewRate) {
            PowerChannel::get(0).ytViewRate = ytViewRate;
            resetHistory = true;
        }

        PowerChannel::get(1).displayValues[0] = displayValues[0];
        PowerChannel::get(1).displayValues[1] = displayValues[1];
        if (PowerChannel::get(1).ytViewRate != ytViewRate) {
            PowerChannel::get(1).ytViewRate = ytViewRate;
            resetHistory = true;
        }
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.displayValues[1] = displayValues[0];
                trackingChannel.displayValues[1] = displayValues[1];
                if (trackingChannel.ytViewRate != ytViewRate) {
                    trackingChannel.ytViewRate = ytViewRate;
                    resetHistory = true;
                }
            }
        }
    } else {
        channel.displayValues[0] = displayValues[0];
        channel.displayValues[1] = displayValues[1];
        if (channel.ytViewRate != ytViewRate) {
            channel.ytViewRate = ytViewRate;
            resetHistory = true;
        }
    }

    if (resetHistory) {
        if (!isPsuThread()) {
            sendMessageToPsu(PSU_MESSAGE_RESET_CHANNELS_HISTORY);
        } else {
            PowerChannel::resetHistoryForAllChannels();
        }
    }
}

TriggerMode PsuModule::getVoltageTriggerMode(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).getVoltageTriggerMode();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.getVoltageTriggerMode();
            }
        }
    }

    return channel.getVoltageTriggerMode();
}

void PsuModule::setVoltageTriggerMode(int subchannelIndex, TriggerMode mode) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setVoltageTriggerMode(mode);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setVoltageTriggerMode(mode);
            }
        }
    } else {
        channel.setVoltageTriggerMode(mode);
    }
}

TriggerMode PsuModule::getCurrentTriggerMode(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).getCurrentTriggerMode();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.getCurrentTriggerMode();
            }
        }
    }
    return channel.getCurrentTriggerMode();
}

void PsuModule::setCurrentTriggerMode(int subchannelIndex, TriggerMode mode) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setCurrentTriggerMode(mode);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setCurrentTriggerMode(mode);
            }
        }
    } else {
        channel.setCurrentTriggerMode(mode);
    }
}

bool PsuModule::getTriggerOutputState(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).getTriggerOutputState();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.getTriggerOutputState();
            }
        }
    }
    return channel.getTriggerOutputState();
}

void PsuModule::setTriggerOutputState(int subchannelIndex, bool enable) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setTriggerOutputState(enable);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setTriggerOutputState(enable);
            }
        }
    } else {
        channel.setTriggerOutputState(enable);
    }
}

int PsuModule::getTriggerOnListStop(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).getTriggerOnListStop();
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.getTriggerOnListStop();
            }
        }
    }
    return channel.getTriggerOnListStop();
}

void PsuModule::setTriggerOnListStop(int subchannelIndex, int valueArg) {
    TriggerOnListStop value = (TriggerOnListStop)valueArg;
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setTriggerOnListStop(value);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.setTriggerOnListStop(value);
            }
        }
    } else {
        channel.setTriggerOnListStop(value);
    }
}

float PsuModule::getTriggerVoltage(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).u.triggerLevel;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.u.triggerLevel;
            }
        }
    }
    return channel.u.triggerLevel;
}

void PsuModule::setTriggerVoltage(int subchannelIndex, float value) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    value = roundChannelValue(subchannelIndex, UNIT_VOLT, value);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).u.triggerLevel = value;
    } else if (channel.flags.trackingEnabled) {
        value = channel_dispatcher::roundTrackingValuePrecision(UNIT_VOLT, value);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.u.triggerLevel = value;
            }
        }
    } else {
        channel.u.triggerLevel = value;
    }
}

float PsuModule::getTriggerCurrent(int subchannelIndex) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        return PowerChannel::get(0).i.triggerLevel;
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                return trackingChannel.i.triggerLevel;
            }
        }
    }
    return channel.i.triggerLevel;
}

void PsuModule::setTriggerCurrent(int subchannelIndex, float value) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    value = roundChannelValue(subchannelIndex, UNIT_AMPER, value);

    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).i.triggerLevel = value;
    } else if (channel.flags.trackingEnabled) {
        value = channel_dispatcher::roundTrackingValuePrecision(UNIT_AMPER, value);
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                trackingChannel.i.triggerLevel = value;
            }
        }
    } else {
        channel.i.triggerLevel = value;
    }
}

void PsuModule::setDwellList(int subchannelIndex, float *list, uint16_t listLength) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        list::setDwellList(PowerChannel::get(0), list, listLength);
        list::setDwellList(PowerChannel::get(1), list, listLength);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                list::setDwellList(trackingChannel, list, listLength);
            }
        }
    } else {
        list::setDwellList(channel, list, listLength);
    }
}

void PsuModule::setVoltageList(int subchannelIndex, float *list, uint16_t listLength) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        list::setVoltageList(PowerChannel::get(0), list, listLength);
        list::setVoltageList(PowerChannel::get(1), list, listLength);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                list::setVoltageList(trackingChannel, list, listLength);
            }
        }
    } else {
        list::setVoltageList(channel, list, listLength);
    }
}

void PsuModule::setCurrentList(int subchannelIndex, float *list, uint16_t listLength) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        list::setCurrentList(PowerChannel::get(0), list, listLength);
        list::setCurrentList(PowerChannel::get(1), list, listLength);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                list::setCurrentList(trackingChannel, list, listLength);
            }
        }
    } else {
        list::setCurrentList(channel, list, listLength);
    }
}

void PsuModule::setListCount(int subchannelIndex, uint16_t value) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        list::setListCount(PowerChannel::get(0), value);
        list::setListCount(PowerChannel::get(1), value);
    } else if (channel.flags.trackingEnabled) {
        for (int i = 0; i < CH_NUM; ++i) {
            PowerChannel &trackingChannel = PowerChannel::get(i);
            if (trackingChannel.flags.trackingEnabled) {
                list::setListCount(trackingChannel, value);
            }
        }
    } else {
        list::setListCount(channel, value);
    }
}

void PsuModule::setCurrentRangeSelectionMode(int subchannelIndex, int modeArg) {
    CurrentRangeSelectionMode mode = (CurrentRangeSelectionMode)modeArg;
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).setCurrentRangeSelectionMode(mode);
        PowerChannel::get(1).setCurrentRangeSelectionMode(mode);
    } else {
        channel.setCurrentRangeSelectionMode(mode);
    }
}

void PsuModule::enableAutoSelectCurrentRange(int subchannelIndex, bool enable) {
    PowerChannel &channel = *PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    if (channel.powerChannelIndex < 2 && (getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES || getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL)) {
        PowerChannel::get(0).enableAutoSelectCurrentRange(enable);
        PowerChannel::get(1).enableAutoSelectCurrentRange(enable);
    } else {
        channel.enableAutoSelectCurrentRange(enable);
    }
}

int PsuModule::getPowerChannelIndex(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->powerChannelIndex;
}

const void *PsuModule::getChannelParams(int subchannelIndex) {
    return &PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->params;
}

float PsuModule::getUMonAdc(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->u.mon_adc;
}

float PsuModule::getIMonAdc(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->i.mon_adc;
}

bool PsuModule::isOutputEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isOutputEnabled();
}

void PsuModule::remoteProgrammingEnable(int subchannelIndex, bool enable) {
    PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->remoteProgrammingEnable(enable);
}

bool PsuModule::isRemoteProgrammingEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isRemoteProgrammingEnabled();
}

bool PsuModule::isRemoteSensingEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isRemoteSensingEnabled();
}

bool PsuModule::isCalibrationEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isCalibrationEnabled();
}

bool PsuModule::isCalibrationExists(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isCalibrationExists();
}

bool PsuModule::isVoltageCalibrationExists(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isVoltageCalibrationExists();
}

bool PsuModule::isCurrentCalibrationExists(int subchannelIndex, uint8_t currentRange) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isCurrentCalibrationExists(currentRange);
}

bool PsuModule::isTrackingEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->flags.trackingEnabled;
}

bool PsuModule::isTestFailed(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isTestFailed();
}

bool PsuModule::isChannelOk(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isOk();
}

bool PsuModule::isChannelTripped(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isTripped();
}

bool PsuModule::isPowerOk(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->flags.powerOk;
}

bool PsuModule::hasSupportForCurrentDualRange(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->hasSupportForCurrentDualRange();
}

bool PsuModule::isAutoSelectCurrentRangeEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isAutoSelectCurrentRangeEnabled();
}

int PsuModule::getCurrentRangeSelectionMode(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->getCurrentRangeSelectionMode();
}

uint8_t PsuModule::getCurrentCurrentRange(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->flags.currentCurrentRange;
}

float PsuModule::getDualRangeMax(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->getDualRangeMax();
}

void PsuModule::setCurrentRange(int subchannelIndex, uint8_t currentRange) {
    PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->setCurrentRange(currentRange);
}

bool PsuModule::isVoltageWithinRange(int subchannelIndex, float u) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isVoltageWithinRange(u);
}

bool PsuModule::isVoltageLimitExceeded(int subchannelIndex, float u) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isVoltageLimitExceeded(u);
}

bool PsuModule::isCurrentWithinRange(int subchannelIndex, float i) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isCurrentWithinRange(i);
}

bool PsuModule::isCurrentLimitExceeded(int subchannelIndex, float i) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isCurrentLimitExceeded(i);
}

bool PsuModule::isPowerLimitExceeded(int subchannelIndex, float u, float i, int *err) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isPowerLimitExceeded(u, i, err);
}

bool PsuModule::isMaxCurrentLimited(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->isMaxCurrentLimited();
}

int PsuModule::getMaxCurrentLimitCause(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->getMaxCurrentLimitCause();
}

const void *PsuModule::getUValue(int subchannelIndex) {
    return &PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->u;
}

const void *PsuModule::getIValue(int subchannelIndex) {
    return &PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->i;
}

float PsuModule::getCurrentLimit(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->getCurrentLimit();
}

float PsuModule::getVoltageStep(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->u.step;
}

float PsuModule::getCurrentStep(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->i.step;
}

void PsuModule::setVoltageStepRaw(int subchannelIndex, float step) {
    PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->u.step = step;
}

void PsuModule::setCurrentStepRaw(int subchannelIndex, float step) {
    PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->i.step = step;
}

float PsuModule::getVoltageRampDuration(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->u.rampDuration;
}

float PsuModule::getCurrentRampDuration(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->i.rampDuration;
}

float PsuModule::getOutputDelayDuration(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->outputDelayDuration;
}

int PsuModule::getMode(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->getMode();
}

const char *PsuModule::getModeStr(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->getModeStr();
}

int PsuModule::getAdvancedOptionsPageId(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->getAdvancedOptionsPageId();
}

int PsuModule::getOvpState(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->prot_conf.flags.u_state;
}

int PsuModule::getOvpType(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->prot_conf.flags.u_type;
}

float PsuModule::getOvpDelay(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->prot_conf.u_delay;
}

int PsuModule::getOcpState(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->prot_conf.flags.i_state;
}

float PsuModule::getOcpDelay(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->prot_conf.i_delay;
}

int PsuModule::getOppState(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->prot_conf.flags.p_state;
}

float PsuModule::getOppDelay(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->prot_conf.p_delay;
}

void PsuModule::getDisplayValues(int subchannelIndex, void *outDisplayValues) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    DisplayValue *out = (DisplayValue *)outDisplayValues;
    out[0] = channel->displayValues[0];
    out[1] = channel->displayValues[1];
}

float PsuModule::getDisplayValueRange(int subchannelIndex, int displayValueIndex) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    return channel->displayValues[displayValueIndex].getRange(channel);
}

float PsuModule::getDisplayValueMaxRange(int subchannelIndex, int displayValueIndex) {
    PowerChannel *channel = PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex});
    return channel->displayValues[displayValueIndex].getMaxRange(channel);
}

float PsuModule::getYtViewRate(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->ytViewRate;
}

void PsuModule::getPowerStepValues(int subchannelIndex, StepValues *stepValues) {
    PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->getPowerStepValues(stepValues);
}

void PsuModule::setPowerEncoderMode(int subchannelIndex, EncoderMode encoderMode) {
    PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->setPowerEncoderMode(encoderMode);
}

void PsuModule::resetChannelHistory(int subchannelIndex) {
    PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->resetHistory();
}

uint32_t PsuModule::getCurrentHistoryValuePosition(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->getCurrentHistoryValuePosition();
}

void PsuModule::setChannelOperBits(int subchannelIndex, int bitMask, bool on) {
    PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->setOperBits(bitMask, on);
}

void PsuModule::setChannelQuesBits(int subchannelIndex, int bitMask, bool on) {
    PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->setQuesBits(bitMask, on);
}

#ifdef EEZ_PLATFORM_SIMULATOR
void PsuModule::setLoadEnabled(int subchannelIndex, bool state) {
    PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->simulator.setLoadEnabled(state);
}

void PsuModule::setLoad(int subchannelIndex, float load) {
    load = roundPrec(load, 0.001f);
    PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->simulator.setLoad(load);
}

bool PsuModule::getLoadEnabled(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->simulator.getLoadEnabled();
}

float PsuModule::getLoad(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->simulator.getLoad();
}

float PsuModule::getVoltProgExt(int subchannelIndex) {
    return PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->simulator.getVoltProgExt();
}

void PsuModule::setVoltProgExt(int subchannelIndex, float value) {
    PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->simulator.setVoltProgExt(value);
}
#endif

void PsuModule::dumpDebugVariables(int subchannelIndex, void *context) {
    PowerChannel::getBySlotIndex(SlotAndSubchannelIndex{slotIndex, subchannelIndex})->dumpDebugVariables((scpi_t *)context);
}

////////////////////////////////////////////////////////////////////////////////

static void tick0();
static void tick1();
static void tick2();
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
    } 
#if defined(EEZ_PLATFORM_STM32)
    else if (type == PSU_MESSAGE_SPI_IRQ) {
        channel_dispatcher::onSpiIrq(param);
    } else if (type == PSU_MESSAGE_SPI_DMA_TRANSFER_COMPLETED) {
        int slotIndex = param & 0xff;
        int status = param >> 8;
        channel_dispatcher::onSpiDmaTransferCompleted(slotIndex, status);
    }
#endif
    else if (type == PSU_MESSAGE_TRIGGER_START_IMMEDIATELY) {
        trigger::startImmediatelyInPsuThread();
    } else if (type == PSU_MESSAGE_TRIGGER_ABORT) {
        trigger::abort();
    } else if (type == PSU_MESSAGE_TRIGGER_CHANNEL_SAVE_AND_DISABLE_OE) {
        PowerChannel::saveAndDisableOE();
    } else if (type == PSU_MESSAGE_TRIGGER_CHANNEL_RESTORE_OE) {
        PowerChannel::restoreOE();
    } else if (type == PSU_MESSAGE_SET_COUPLING_TYPE) {
        channel_dispatcher::setCouplingTypeInPsuThread((channel_dispatcher::CouplingType)param);
    } else if (type == PSU_MESSAGE_SET_TRACKING_CHANNELS) {
        channel_dispatcher::setTrackingChannels((uint16_t)param);
    } else if (type == PSU_MESSAGE_SYNC_OUTPUT_ENABLE) {
        channel_dispatcher::syncOutputEnable();
    } else if (type == PSU_MESSAGE_HARD_RESET) {
        restart();
    } else if (type == PSU_MESSAGE_SHUTDOWN) {
        shutdown();
    } else if (type == PSU_MESSAGE_SET_VOLTAGE) {
        channel_dispatcher::setVoltageInPsuThread((int)param);
    } else if (type == PSU_MESSAGE_SET_CURRENT) {
        channel_dispatcher::setCurrentInPsuThread((int)param);
    } else if (type == PSU_MESSAGE_SET_VOLTAGE_LIMIT) {
        channel_dispatcher::setVoltageLimitInPsuThread((int)param);
    } else if (type == PSU_MESSAGE_SET_CURRENT_LIMIT) {
        channel_dispatcher::setCurrentLimitInPsuThread((int)param);
    } else if (type == PSU_MESSAGE_FLASH_SLAVE_START) {
        bp3c::flash_slave::doStart();
    } else if (type == PSU_MESSAGE_FLASH_SLAVE_LEAVE_BOOTLOADER_MODE) {
        bp3c::flash_slave::leaveBootloaderMode();
    } else if (type == PSU_MESSAGE_RECALL_STATE) {
        profile::recallStateFromPsuThread();
    } else if (type == PSU_MESSAGE_SLOT_SET_ENABLED) {
        channel_dispatcher::setEnabled((param >> 8) & 0xFF, param & 0xFF ? true : false);
    } else if (type == PSU_MESSAGE_SET_CURRENT_RANGE_SELECTION_MODE) {
    	PowerChannel &channel = PowerChannel::get((param >> 8) & 0xFF);
        channel_dispatcher::setCurrentRangeSelectionMode(channel.slotAndSubchannelIndex, (CurrentRangeSelectionMode)(param & 0xFF));
    } else if (type == PSU_MESSAGE_CALIBRATION_ENABLE) {
    	PowerChannel &channel = PowerChannel::get((param >> 8) & 0xFF);
        channel_dispatcher::calibrationEnable(channel.slotAndSubchannelIndex, param & 0xFF);
    } else if (type == PSU_MESSAGE_REMOTE_SENSING_EANBLE) {
    	PowerChannel &channel = PowerChannel::get((param >> 8) & 0xFF);
        channel_dispatcher::remoteSensingEnable(channel.slotAndSubchannelIndex, param & 0xFF);
    } else if (type == PSU_MESSAGE_READ_CHANNEL_TEMPERATURE) {
        PowerChannel &channel = PowerChannel::get(param);
        channel.readTemperature();
    } else if (type == PSU_MESSAGE_REMOTE_PROGRAMMING_ENABLE) {
        PowerChannel &channel = PowerChannel::get((param >> 8) & 0xFF);
        channel.remoteProgrammingEnable(param & 0xFF);
    } else if (type == PSU_MESSAGE_SAVE_SERIAL_NO) {
        persist_conf::saveSerialNo(param);
    } else if (type == PSU_MESSAGE_MODULE_RESYNC) {
        channel_dispatcher::resync(param);
    } else if (type == PSU_MESSAGE_COPY_CHANNEL_TO_CHANNEL) {
        channel_dispatcher::copyChannelToChannel(param >> 8, param & 0xFF);
    } else if (type == PSU_MESSAGE_SYSMCU_BOOTLOADER_TEST) {
#ifdef EEZ_PLATFORM_STM32
        test_sysmcu_bootloader();
#endif
    } else if (type == PSU_MESSAGE_SYSMCU_PROG_TEST) {
#ifdef EEZ_PLATFORM_STM32
        test_sysmcu_prog();
#endif
    } else if (type == PSU_MESSAGE_RESET_CHANNELS_HISTORY) {
        PowerChannel::resetHistoryForAllChannels();
    } else if (calibration::onHighPriorityThreadMessage(type, param)) {
        // handled
    } else if (type >= PSU_MESSAGE_MODULE_SPECIFIC) {
        int slotIndex = param & 0xff;
        channel_dispatcher::onHighPriorityThreadMessage(slotIndex, type, param);
    }
}

////////////////////////////////////////////////////////////////////////////////

void initChannels() {
    for (int i = 0; i < NUM_SLOTS; ++i) {
        WATCHDOG_RESET(WATCHDOG_LONG_OPERATION);
    	channel_dispatcher::initChannels(i);
    }    
}
 
bool testChannels() {
    if (!g_powerIsUp) {
        // test is skipped
        return true;
    }

    bool result = true;

    channel_dispatcher::disableOutputForAllChannels();

    for (int i = 0; i < CH_NUM; ++i) {
#ifdef EEZ_BB3_PLUS_PORTING
        WATCHDOG_RESET(WATCHDOG_LONG_OPERATION);
#endif
        result &= PowerChannel::get(i).test();
    }

    return result;
}

////////////////////////////////////////////////////////////////////////////////

bool psuReset() {
    channel_dispatcher::disableOutputForAllChannels();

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
        if (i == temp_sensor::AUX) {
            temp_prot.delay = OTP_AUX_DEFAULT_DELAY;
            temp_prot.level = OTP_AUX_DEFAULT_LEVEL;
            temp_prot.state = OTP_AUX_DEFAULT_STATE;
        } else {
            temp_prot.delay = OTP_CH_DEFAULT_DELAY;
            temp_prot.level = OTP_CH_DEFAULT_LEVEL;
            temp_prot.state = OTP_CH_DEFAULT_STATE;
        }
    }

    // CAL[:MODE] OFF
    calibration::g_editor.stop();

    // reset channels
    int err;
    if (!channel_dispatcher::setCouplingType(channel_dispatcher::COUPLING_TYPE_NONE, &err)) {
        event_queue::pushEvent(err);
    }
    for (int i = 0; i < CH_NUM; ++i) {
        PowerChannel::get(i).reset();
    }

    //
    channel_dispatcher::setTrackingChannels(0);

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
    if (powerUp()) {
        PowerChannel::updateAllChannels();

    	return true;
    }

    return false;
}

////////////////////////////////////////////////////////////////////////////////

bool autoRecall(int recallOptions) {
	if (sd_card::isMounted(nullptr, nullptr)) {
		if (persist_conf::isProfileAutoRecallEnabled()) {
			int location = persist_conf::getProfileAutoRecallLocation();
			int err;
			auto forceDisableOutput = persist_conf::isForceDisablingAllOutputsOnPowerUpEnabled() || !g_bootTestSuccess;
			if (profile::recallFromLocation(location, recallOptions | (forceDisableOutput ? profile::RECALL_OPTION_FORCE_DISABLE_OUTPUT : 0), false, &err)) {
                InfoTrace("Autorecall from profile %d finished\n", location);
				return true;
			}
			if (err != SCPI_ERROR_FILE_NOT_FOUND) {
                ErrorTrace("Autorecall from profile %d error %d\n", location, err);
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

    // test channels
    testSuccess &= testChannels();

    // turn on Power On (PON) bit of ESE register
    reg_set_esr_bits(ESR_PON);

    InfoTrace("Power up (v%s)\n", MCU_FIRMWARE);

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

    channel_dispatcher::setCouplingType(channel_dispatcher::COUPLING_TYPE_NONE, nullptr);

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

    int err;
    if (!channel_dispatcher::setCouplingType(channel_dispatcher::COUPLING_TYPE_NONE, &err)) {
        event_queue::pushEvent(err);
    }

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
    channel_dispatcher::disableOutputForAllChannels();

    for (int i = 0; i < CH_NUM; ++i) {
        PowerChannel::get(i).onPowerDown();
    }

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
        channel_dispatcher::disableOutputForAllChannels();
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
                channel_dispatcher::disableOutputForAllChannels();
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

	ramp::tick();
	function_generator::tick();
}

void tick1() {
    trigger::tick();
    list::tick();
}

void tick2() {
    for (int i = 0; i < CH_NUM; ++i) {
        PowerChannel::get(i).tick();
    }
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
    firmware_tick();

    tick0();
    tick1();
    tick2();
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

bool isMaxCurrentLimited() {
    return g_maxCurrentLimitCause != MAX_CURRENT_LIMIT_CAUSE_NONE;
}

void limitMaxCurrent(MaxCurrentLimitCause cause) {
    if (g_maxCurrentLimitCause != cause) {
        g_maxCurrentLimitCause = cause;

        if (isMaxCurrentLimited()) {
            for (int i = 0; i < CH_NUM; ++i) {
                if (PowerChannel::get(i).getCurrentLimit() > ERR_MAX_CURRENT) {
                    channel_dispatcher::setCurrentLimit(PowerChannel::get(i).slotAndSubchannelIndex, ERR_MAX_CURRENT);
                }
            }
        }
    }
}

void unlimitMaxCurrent() {
    limitMaxCurrent(MAX_CURRENT_LIMIT_CAUSE_NONE);
}

MaxCurrentLimitCause getMaxCurrentLimitCause() {
    return g_maxCurrentLimitCause;
}

#if defined(EEZ_PLATFORM_SIMULATOR)

namespace simulator {

static float g_temperature[temp_sensor::NUM_TEMP_SENSORS];
static bool m_PWRGOOD[CH_MAX];
static bool m_RPOL[CH_MAX];
static bool g_cv[CH_MAX];
static bool g_cc[CH_MAX];

void init() {
    for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; ++i) {
        g_temperature[i] = 25.0f;
    }

    for (int i = 0; i < CH_MAX; ++i) {
        m_PWRGOOD[i] = true;
        m_RPOL[i] = false;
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

bool getPwrgood(int pin) {
    return m_PWRGOOD[pin];
}

void setPwrgood(int pin, bool on) {
    m_PWRGOOD[pin] = on;
}

bool getRPol(int pin) {
    return m_RPOL[pin];
}

void setRPol(int pin, bool on) {
    m_RPOL[pin] = on;
}

bool getCV(int pin) {
    return g_cv[pin];
}

void setCV(int pin, bool on) {
    g_cv[pin] = on;
}

bool getCC(int pin) {
    return g_cc[pin];
}

void setCC(int pin, bool on) {
    g_cc[pin] = on;
}

////////////////////////////////////////////////////////////////////////////////

void exit() {
}

} // namespace simulator

#endif

} // namespace psu
} // namespace eez
