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

#include <bb3/module/module.h>
#include <bb3/firmware.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/system.h>
#include <bb3/uart.h>

#include <bb3/module/module-scpi-client.h>

#include <stdio.h>

#include <string>

#include <bb3/scpi/scpi.h>
#include <bb3/serial_scpi.h>
#include <bb3/ethernet_scpi.h>
#include <bb3/mqtt.h>
#include <bb3/platform/ethernet.h>
#include <bb3/platform/platform.h>
#include <bb3/datetime.h>
#include <bb3/profile.h>
#include <bb3/sound.h>
#include <bb3/gui/app_context.h>
#include <bb3/io_pins.h>
#include <bb3/ontime.h>
#include <bb3/temperature.h>
#include <bb3/fan.h>

#include <bb3/platform/battery.h>
#include <bb3/function-generator/function_generator.h>

namespace eez {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_systemCapabilityQ(scpi_t *context) {
    char text[sizeof(STR_SYST_CAP)];
    stringCopy(text, sizeof(text), STR_SYST_CAP);
    SCPI_ResultText(context, text);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemErrorNextQ(scpi_t *context) {
    return SCPI_SystemErrorNextQ(context);
}

scpi_result_t scpi_cmd_systemErrorCountQ(scpi_t *context) {
    return SCPI_SystemErrorCountQ(context);
}

scpi_result_t scpi_cmd_systemVersionQ(scpi_t *context) {
    return SCPI_SystemVersionQ(context);
}

scpi_result_t scpi_cmd_systemPower(scpi_t *context) {
    bool up;
    if (!SCPI_ParamBool(context, &up, TRUE)) {
        return SCPI_RES_ERR;
    }

    if (up && temperature::isAnyTripped()) {
        SCPI_ErrorPush(context, SCPI_ERROR_CANNOT_EXECUTE_BEFORE_CLEARING_PROTECTION);
        return SCPI_RES_ERR;
    }

    changePowerState(up);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemPowerQ(scpi_t *context) {
    SCPI_ResultBool(context, g_powerIsUp);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemDateQ(scpi_t *context) {
    uint8_t year, month, day;
    if (!datetime::getDate(year, month, day)) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    char buffer[16] = { 0 };
    snprintf(buffer, sizeof(buffer), "%d, %d, %d", (int)(year + 2000), (int)month, (int)day);
    SCPI_ResultCharacters(context, buffer, strlen(buffer));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemTimeQ(scpi_t *context) {
    uint8_t hour, minute, second;
    if (!datetime::getTime(hour, minute, second)) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    char buffer[16] = { 0 };
    snprintf(buffer, sizeof(buffer), "%d, %d, %d", (int)hour, (int)minute, (int)second);
    SCPI_ResultCharacters(context, buffer, strlen(buffer));

    return SCPI_RES_OK;
}

// The time zone and the daylight saving time are those of the OS.

// 1 if the local time of the OS is the daylight saving time now
scpi_result_t scpi_cmd_systemTimeDstQ(scpi_t *context) {
    SCPI_ResultBool(context, datetime::isDst());
    return SCPI_RES_OK;
}

// the offset of the local time of the OS from UTC now, "+01:00" (the daylight
// saving time included)
scpi_result_t scpi_cmd_systemTimeZoneQ(scpi_t *context) {
    int utcOffsetMinutes = datetime::getUtcOffsetMinutes();
    int absMinutes = utcOffsetMinutes < 0 ? -utcOffsetMinutes : utcOffsetMinutes;
    char timeZoneStr[16];
    snprintf(timeZoneStr, sizeof(timeZoneStr), "%c%02d:%02d", utcOffsetMinutes < 0 ? '-' : '+', absMinutes / 60, absMinutes % 60);
    SCPI_ResultText(context, timeZoneStr);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemBeeperImmediate(scpi_t *context) {
    sound::playBeep(true);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemBeeperState(scpi_t *context) {
    bool enable;
    if (!SCPI_ParamBool(context, &enable, TRUE)) {
        return SCPI_RES_ERR;
    }

    if (enable != persist_conf::isSoundEnabled()) {
        persist_conf::enableSound(enable);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemBeeperStateQ(scpi_t *context) {
    SCPI_ResultBool(context, persist_conf::isSoundEnabled());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemBeeperKeyState(scpi_t *context) {
    bool enable;
    if (!SCPI_ParamBool(context, &enable, TRUE)) {
        return SCPI_RES_ERR;
    }

    if (enable != persist_conf::isClickSoundEnabled()) {
        persist_conf::enableClickSound(enable);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemBeeperKeyStateQ(scpi_t *context) {
    SCPI_ResultBool(context, persist_conf::isClickSoundEnabled());
    return SCPI_RES_OK;
}

static scpi_choice_def_t soundOutputChoice[] = {
    { "BUZZer", sound::OUTPUT_BUZZER },
    { "AUDio", sound::OUTPUT_AUDIO },
    SCPI_CHOICE_LIST_END
};

scpi_result_t scpi_cmd_systemBeeperOutput(scpi_t *context) {
    int32_t output;
    if (!SCPI_ParamChoice(context, soundOutputChoice, &output, true)) {
        return SCPI_RES_ERR;
    }
    sound::setOutput((sound::Output)output);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemBeeperOutputQ(scpi_t *context) {
    resultChoiceName(context, soundOutputChoice, sound::getOutput());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemBeeperOutputDevice(scpi_t *context) {
    // one more character than allowed: a longer name is an error
    char name[persist_conf::SOUND_AUDIO_DEVICE_MAX_LENGTH + 2];
    size_t nameLength;
    if (!SCPI_ParamCopyText(context, name, sizeof(name), &nameLength, true)) {
        return SCPI_RES_ERR;
    }
    if (nameLength > (size_t)persist_conf::SOUND_AUDIO_DEVICE_MAX_LENGTH) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }
    name[nameLength] = 0;
    sound::setAudioDevice(name);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemBeeperOutputDeviceQ(scpi_t *context) {
    std::string name = sound::getAudioDevice();
    SCPI_ResultText(context, name.c_str());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemBeeperOutputDeviceCatalogQ(scpi_t *context) {
    std::vector<std::string> devices = sound::getAudioDevices();
    for (const std::string &name : devices) {
        SCPI_ResultText(context, name.c_str());
    }
    if (devices.empty()) {
        SCPI_ResultText(context, "");
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemTemperatureProtectionHighClear(scpi_t *context) {
    int32_t sensor;
    if (!getTempSensorParam(context, sensor)) {
        return SCPI_RES_ERR;
    }

    temperature::sensors[sensor].clearProtection();

    return SCPI_RES_OK;
}

// DEFault depends on the sensor, which comes after the value: NAN until then
scpi_result_t scpi_cmd_systemTemperatureProtectionHighLevel(scpi_t *context) {
    float level;
    if (!getNumberParam(context, UNIT_CELSIUS, OTP_MIN_LEVEL, OTP_MAX_LEVEL, NAN, level)) {
        return SCPI_RES_ERR;
    }

    int32_t sensor;
    if (!getTempSensorParam(context, sensor)) {
        return SCPI_RES_ERR;
    }

    if (isNaN(level)) {
        temperature::ProtectionConfiguration defaultConf;
        temperature::getDefaultProtection(sensor, defaultConf);
        level = defaultConf.level;
    }

    temperature::sensors[sensor].prot_conf.level = level;

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemTemperatureProtectionHighLevelQ(scpi_t *context) {
    int32_t sensor;
    if (!getTempSensorParam(context, sensor)) {
        return SCPI_RES_ERR;
    }

    resultNumber(context, temperature::sensors[sensor].prot_conf.level);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemTemperatureProtectionHighState(scpi_t *context) {
    bool state;
    if (!SCPI_ParamBool(context, &state, TRUE)) {
        return SCPI_RES_ERR;
    }

    int32_t sensor;
    if (!getTempSensorParam(context, sensor)) {
        return SCPI_RES_ERR;
    }

    temperature::sensors[sensor].prot_conf.state = state;

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemTemperatureProtectionHighStateQ(scpi_t *context) {
    int32_t sensor;
    if (!getTempSensorParam(context, sensor)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultBool(context, temperature::sensors[sensor].prot_conf.state);

    return SCPI_RES_OK;
}

// DEFault depends on the sensor, which comes after the value: NAN until then
scpi_result_t scpi_cmd_systemTemperatureProtectionHighDelayTime(scpi_t *context) {
    float delay;
    if (!getNumberParam(context, UNIT_SECOND, OTP_MIN_DELAY, OTP_MAX_DELAY, NAN, delay)) {
        return SCPI_RES_ERR;
    }

    int32_t sensor;
    if (!getTempSensorParam(context, sensor)) {
        return SCPI_RES_ERR;
    }

    if (isNaN(delay)) {
        temperature::ProtectionConfiguration defaultConf;
        temperature::getDefaultProtection(sensor, defaultConf);
        delay = defaultConf.delay;
    }

    temperature::sensors[sensor].prot_conf.delay = delay;

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemTemperatureProtectionHighDelayTimeQ(scpi_t *context) {
    int32_t sensor;
    if (!getTempSensorParam(context, sensor)) {
        return SCPI_RES_ERR;
    }

    resultNumber(context, temperature::sensors[sensor].prot_conf.delay);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemTemperatureProtectionHighTrippedQ(scpi_t *context) {
    int32_t sensor;
    if (!getTempSensorParam(context, sensor)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultBool(context, temperature::sensors[sensor].isTripped());

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemSlotCountQ(scpi_t *context) {
    SCPI_ResultInt(context, NUM_SLOTS);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemSlotModelQ(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    if (g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE) {
        SCPI_ResultText(context, g_slots[slotIndex]->moduleName);
    } else {
        SCPI_ResultText(context, "");
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemSlotVersionQ(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    if (g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE) {
        auto moduleRevision = g_slots[slotIndex]->moduleRevision;
        char text[50];
        snprintf(text, sizeof(text), "R%dB%d", (int)(moduleRevision >> 8), (int)(moduleRevision & 0xFF));
        SCPI_ResultText(context, text);
    } else {
        SCPI_ResultText(context, "");
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemSlotFirmwareQ(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    if (g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE) {
        char text[50];
        snprintf(text, sizeof(text), "%d.%d", (int)g_slots[slotIndex]->firmwareMajorVersion, (int)g_slots[slotIndex]->firmwareMinorVersion);
        SCPI_ResultText(context, text);
    } else {
        SCPI_ResultText(context, "");
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemSlotState(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    bool enabled;
    if (!SCPI_ParamBool(context, &enabled, TRUE)) {
        return SCPI_RES_ERR;
    }

    sendMessageToControlThread(CONTROL_MESSAGE_SLOT_SET_ENABLED, (slotIndex << 8) | (enabled ? 1 : 0));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemSlotStateQ(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultBool(context, g_slots[slotIndex]->enabled);

    return SCPI_RES_OK;
}

// the serial number the module reported at boot (SYSTem:SNO?), "N/A" if none
scpi_result_t scpi_cmd_systemSlotSnoQ(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultText(context, g_slots[slotIndex]->getSerialNumber());

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemChannelCountQ(scpi_t *context) {
    SCPI_ResultInt(context, CH_NUM);

    return SCPI_RES_OK;
}

// The maximum of the power channel from the module: the query with MAX (see
// "SCPI used by BB3+", "Power channels" and "Measurements" in
// docs/module_protocol.md).
static scpi_result_t resultChannelMaximum(scpi_t *context, const char *header) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromParam(context, channelAddress, false, true)) {
        return SCPI_RES_ERR;
    }

    float value;
    int err = modules::ScpiClient(channelAddress).queryNumber(header, { BB3_SCPI_NUMBER_MAX }, value);
    if (err) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    resultNumber(context, value);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemChannelInformationCurrentQ(scpi_t *context) {
    return resultChannelMaximum(context, "CURR?");
}

scpi_result_t scpi_cmd_systemChannelInformationPowerQ(scpi_t *context) {
    return resultChannelMaximum(context, "POW:LIM?");
}

scpi_result_t scpi_cmd_systemChannelOptionQ(scpi_t *context) {
    // a module that can't talk gives -240 (checkPowerChannel)
    ChannelAddress channelAddress;
    if (!getPowerChannelFromParam(context, channelAddress, false, false)) {
        return SCPI_RES_ERR;
    }

    // The features of the channel are the command groups its module
    // implements. VOLTage:RAMP:DURation, LIST:BUFFer:DEFine and
    // VOLTage:FUNCtion:FREQuency are in "SCPI used by BB3+" ("Power
    // channels", "Lists", "Function generator") in docs/module_protocol.md.
    // VOLTage:PROGram (Rprog), CURRent:PROGram (Iprog) and VOLTage:SENSe
    // (remote sense) are not, BB3+ only reports them here.
    static const struct {
        const char *header;
        const char *option;
    } OPTIONS[] = {
        { "VOLT", "Volt" },
        { "CURR", "Current" },
        { "POW:LIM", "Power" },
        { "OUTP", "OE" },
        { "VOLT:PROG", "Rprog" },
        { "CURR:PROG", "Iprog" },
        { "VOLT:SENS", "RSense" },
        { "VOLT:RAMP:DUR", "Ramp" },
        { "LIST:BUFF:DEF", "List" },
        { "VOLT:FUNC:FREQ", "Func" }
    };

    modules::ScpiClient scpi(channelAddress);
    int numOptions = 0;
    for (size_t i = 0; i < sizeof(OPTIONS) / sizeof(OPTIONS[0]); i++) {
        if (scpi.has(OPTIONS[i].header)) {
            SCPI_ResultText(context, OPTIONS[i].option);
            numOptions++;
        }
    }

    // none: one empty string, the query always has a result
    if (numOptions == 0) {
        SCPI_ResultText(context, "");
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemChannelInformationVoltageQ(scpi_t *context) {
    return resultChannelMaximum(context, "VOLT?");
}

scpi_result_t scpi_cmd_systemChannelInformationOntimeTotalQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromParam(context, channelAddress, false, true)) {
        return SCPI_RES_ERR;
    }

    resultOnTime(context, ontime::g_moduleCounters[channelAddress.slotIndex].getTotalTime());

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemChannelInformationOntimeLastQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromParam(context, channelAddress, false, true)) {
        return SCPI_RES_ERR;
    }

    resultOnTime(context, ontime::g_moduleCounters[channelAddress.slotIndex].getLastTime());

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemChannelModelQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromParam(context, channelAddress, false, true)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultText(context, g_slots[channelAddress.slotIndex]->moduleName);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemChannelVersionQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromParam(context, channelAddress, false, true)) {
        return SCPI_RES_ERR;
    }

    auto moduleRevision = g_slots[channelAddress.slotIndex]->moduleRevision;
    char text[50];
    snprintf(text, sizeof(text), "R%dB%d", (int)(moduleRevision >> 8), (int)(moduleRevision & 0xFF));
    SCPI_ResultText(context, text);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemChannelSlotQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getPowerChannelFromParam(context, channelAddress, false, true)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultInt(context, channelAddress.slotIndex + 1);

    return SCPI_RES_OK;
}

// The function generator resources of all the channels: for each the channel
// ((@101) form, also for the power channels), the type and the label, as the
// module replies to SYSTem:CHANnel:FUNCtion?; "" if there are none.
scpi_result_t scpi_cmd_systemChannelFunctionAllQ(scpi_t *context) {
    int numValues = 0;

    int numResources = function_generator::getNumResources();
    for (int i = 0; i < numResources; i++) {
        function_generator::Resource resource;
        if (!function_generator::getResource(i, resource)) {
            break;
        }

        char channel[20];
        snprintf(channel, sizeof(channel), "(@%d%02d)", resource.slotIndex + 1, resource.channelIndex + 1);
        SCPI_ResultText(context, channel);
        SCPI_ResultText(context, function_generator::getResourceTypeName(resource.type));
        SCPI_ResultText(context, resource.label);
        numValues += 3;
    }

    if (numValues == 0) {
        SCPI_ResultText(context, "");
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCpuInformationOntimeTotalQ(scpi_t *context) {
    resultOnTime(context, ontime::g_systemCounter.getTotalTime());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCpuInformationOntimeLastQ(scpi_t *context) {
    resultOnTime(context, ontime::g_systemCounter.getLastTime());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCpuModelQ(scpi_t *context) {
#if defined(EEZ_PLATFORM_SIMULATOR)
    SCPI_ResultText(context, "Simulator");
#elif defined(EEZ_PLATFORM_CM5_RASPI)
    SCPI_ResultText(context, "Raspberry Pi CM5");
#endif
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCpuVersionQ(scpi_t *context) {
    SCPI_ResultText(context, getCpuRevision());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCpuFirmwareQ(scpi_t *context) {
    SCPI_ResultText(context, FIRMWARE_VERSION_STRING);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCpuOptionQ(scpi_t *context) {
    SCPI_ResultText(context, "Ethernet, Display");
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCpuSnoQ(scpi_t *context) {
    SCPI_ResultText(context, getSerialNumber());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemPowerProtectionTrip(scpi_t *context) {
    bool enable;
    if (!SCPI_ParamBool(context, &enable, TRUE)) {
        return SCPI_RES_ERR;
    }

    persist_conf::enableShutdownWhenProtectionTripped(enable);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemPowerProtectionTripQ(scpi_t *context) {
    SCPI_ResultBool(context, persist_conf::isShutdownWhenProtectionTrippedEnabled());

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemPonOutputDisable(scpi_t *context) {
    bool enable;
    if (!SCPI_ParamBool(context, &enable, TRUE)) {
        return SCPI_RES_ERR;
    }

    persist_conf::enableForceDisablingAllOutputsOnPowerUp(enable);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemPonOutputDisableQ(scpi_t *context) {
    SCPI_ResultBool(context, persist_conf::isForceDisablingAllOutputsOnPowerUpEnabled());

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemPasswordNew(scpi_t *context) {
    if (!checkPassword(context, persist_conf::PASSWORD_TYPE_SYSTEM)) {
        return SCPI_RES_ERR;
    }

    const char *new_password;
    size_t new_password_len;

    if (!SCPI_ParamCharacters(context, &new_password, &new_password_len, true)) {
        return SCPI_RES_ERR;
    }

    int16_t err;
    if (!persist_conf::isPasswordValid(new_password, new_password_len, err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    persist_conf::changePassword(persist_conf::PASSWORD_TYPE_SYSTEM, new_password, new_password_len);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemPasswordFpanelReset(scpi_t *context) {
    persist_conf::changePassword(persist_conf::PASSWORD_TYPE_SYSTEM, "", 0);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemPasswordCalibrationReset(scpi_t *context) {
    persist_conf::changePassword(persist_conf::PASSWORD_TYPE_CALIBRATION, CALIBRATION_PASSWORD_DEFAULT, strlen(CALIBRATION_PASSWORD_DEFAULT));
    return SCPI_RES_OK;
}

// SYSTem:KLOCk [ON|OFF]: OFF clears the saved lock (lockFrontPanel sets the
// remote/local state)
scpi_result_t scpi_cmd_systemKlock(scpi_t *context) {
    bool lock;
    if (!SCPI_ParamBool(context, &lock, FALSE)) {
        if (SCPI_ParamErrorOccurred(context)) {
            return SCPI_RES_ERR;
        }
        lock = true;
    }

    persist_conf::lockFrontPanel(lock);

    refreshScreen();

    return SCPI_RES_OK;
}

static scpi_choice_def_t rlStateChoice[] = {
    { "LOCal", RL_STATE_LOCAL },
    { "REMote", RL_STATE_REMOTE },
    { "RWLock", RL_STATE_RW_LOCK },
    SCPI_CHOICE_LIST_END /* termination of option list */
};

scpi_result_t scpi_cmd_systemCommunicateRlstate(scpi_t *context) {
    int32_t rlState;
    if (!SCPI_ParamChoice(context, rlStateChoice, &rlState, true)) {
        return SCPI_RES_ERR;
    }

    g_rlState = (RLState)rlState;

    refreshScreen();

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateRlstateQ(scpi_t *context) {
    resultChoiceName(context, rlStateChoice, g_rlState);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemLocal(scpi_t *context) {
    g_rlState = RL_STATE_LOCAL;

    refreshScreen();

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemRemote(scpi_t *context) {
    g_rlState = RL_STATE_REMOTE;

    refreshScreen();

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemRwlock(scpi_t *context) {
    g_rlState = RL_STATE_RW_LOCK;

    refreshScreen();

    return SCPI_RES_OK;
}

enum CommInterface {
    COMM_INTERFACE_USB,
    COMM_INTERFACE_ETHERNET,
    COMM_INTERFACE_MQTT
};

static scpi_choice_def_t commInterfaceChoice[] = {
    { "USB", COMM_INTERFACE_USB },
    { "ETHernet", COMM_INTERFACE_ETHERNET },
    { "MQTT", COMM_INTERFACE_MQTT },
    SCPI_CHOICE_LIST_END
};

scpi_result_t scpi_cmd_systemCommunicateEnable(scpi_t *context) {
    bool enable;
    if (!SCPI_ParamBool(context, &enable, TRUE)) {
        return SCPI_RES_ERR;
    }

    int32_t commInterface;
    if (!SCPI_ParamChoice(context, commInterfaceChoice, &commInterface, true)) {
        return SCPI_RES_ERR;
    }

    if (commInterface == COMM_INTERFACE_ETHERNET) {
        persist_conf::enableEthernet(enable);
    } else if (commInterface == COMM_INTERFACE_MQTT) {
        persist_conf::enableMqtt(enable);
    }
    // USB is always enabled

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateEnableQ(scpi_t *context) {
    int32_t commInterface;
    if (!SCPI_ParamChoice(context, commInterfaceChoice, &commInterface, true)) {
        return SCPI_RES_ERR;
    }

    if (commInterface == COMM_INTERFACE_USB) {
        SCPI_ResultBool(context, true);
    } else if (commInterface == COMM_INTERFACE_ETHERNET) {
        SCPI_ResultBool(context, persist_conf::isEthernetEnabled());
    } else {
        SCPI_ResultBool(context, persist_conf::devConf.mqttEnabled ? true : false);
    }

    return SCPI_RES_OK;
}

// an address of the network settings, "0.0.0.0" if the OS doesn't tell
static void resultIpAddress(scpi_t *context, uint32_t ipAddress) {
    char ipAddressStr[16];
    ipAddressToString(ipAddress, ipAddressStr, sizeof(ipAddressStr));
    SCPI_ResultText(context, ipAddressStr);
}

scpi_result_t scpi_cmd_systemCommunicateEthernetDhcp(scpi_t *context) {
    // the OS configures the network
    SCPI_ErrorPush(context, SCPI_ERROR_NETWORK_SETTINGS_NOT_SUPPORTED);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetDhcpQ(scpi_t *context) {
    if (!persist_conf::isEthernetEnabled()) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    // the OS configures the network: 0 if it doesn't tell
    SCPI_ResultBool(context, platform::ethernet::isDhcpEnabled() == 1);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetAddress(scpi_t *context) {
    // the OS configures the network
    SCPI_ErrorPush(context, SCPI_ERROR_NETWORK_SETTINGS_NOT_SUPPORTED);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetAddressQ(scpi_t *context) {
    if (!persist_conf::isEthernetEnabled()) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    resultIpAddress(context, ethernet::getIpAddress());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetDns(scpi_t *context) {
    // the OS configures the network
    SCPI_ErrorPush(context, SCPI_ERROR_NETWORK_SETTINGS_NOT_SUPPORTED);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetDnsQ(scpi_t *context) {
    if (!persist_conf::isEthernetEnabled()) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    resultIpAddress(context, platform::ethernet::dnsServerIP());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetGateway(scpi_t *context) {
    // the OS configures the network
    SCPI_ErrorPush(context, SCPI_ERROR_NETWORK_SETTINGS_NOT_SUPPORTED);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetGatewayQ(scpi_t *context) {
    if (!persist_conf::isEthernetEnabled()) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    resultIpAddress(context, platform::ethernet::gatewayIP());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetHostname(scpi_t *context) {
    // the OS configures the network
    SCPI_ErrorPush(context, SCPI_ERROR_NETWORK_SETTINGS_NOT_SUPPORTED);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetHostnameQ(scpi_t *context) {
    if (!persist_conf::isEthernetEnabled()) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }
    SCPI_ResultText(context, platform::ethernet::getHostName());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetSmask(scpi_t *context) {
    // the OS configures the network
    SCPI_ErrorPush(context, SCPI_ERROR_NETWORK_SETTINGS_NOT_SUPPORTED);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetSmaskQ(scpi_t *context) {
    if (!persist_conf::isEthernetEnabled()) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    resultIpAddress(context, platform::ethernet::subnetMask());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetPort(scpi_t *context) {
    if (!persist_conf::isEthernetEnabled()) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    int32_t port;
    if (!SCPI_ParamInt(context, &port, TRUE)) {
        return SCPI_RES_ERR;
    }

    if (port < 1 || port > 65535) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    if (port == platform::getDebuggerPort() || port == platform::getPushPort()) {
        SCPI_ErrorPush(context, SCPI_ERROR_SETTINGS_CONFLICT);
        return SCPI_RES_ERR;
    }

    // the server listens on the new port at once, the connected client is
    // closed (ethernet::update)
    persist_conf::setEthernetScpiPort((uint16_t)port);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetPortQ(scpi_t *context) {
    if (!persist_conf::isEthernetEnabled()) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    SCPI_ResultInt(context, persist_conf::devConf.ethernetScpiPort);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetMac(scpi_t *context) {
    // the OS configures the network
    SCPI_ErrorPush(context, SCPI_ERROR_NETWORK_SETTINGS_NOT_SUPPORTED);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_systemCommunicateEthernetMacQ(scpi_t *context) {
    uint8_t macAddress[6];
    platform::ethernet::getMacAddress(macAddress);
    char macAddressStr[18];
    macAddressToString(macAddress, macAddressStr);
    SCPI_ResultText(context, macAddressStr);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemInhibitQ(scpi_t *context) {
    SCPI_ResultBool(context, io_pins::isInhibited());
    return SCPI_RES_OK;
}

// The pins are 1 .. NUM_IO_PINS: 1 to 3 are DIN1 to DIN3, 4 to 6 are DOUT1 to
// DOUT3. pin is the 0-based index (DIN1, ...).

// the pin parameter, one of the pins firstPin .. lastPin
static bool getPinParam(scpi_t *context, uint8_t firstPin, uint8_t lastPin, int &pin) {
    int32_t pinNumber;
    if (!SCPI_ParamInt32(context, &pinNumber, TRUE)) {
        return false;
    }
    if (pinNumber < firstPin + 1 || pinNumber > lastPin + 1) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return false;
    }
    pin = pinNumber - 1;
    return true;
}

// the pin of the header suffix (SYSTem:DIGital:PIN<n>)
static bool getPinFromCommandNumber(scpi_t *context, int &pin) {
    int32_t pinNumber;
    SCPI_CommandNumbers(context, &pinNumber, 1, 1);
    if (pinNumber < 1 || pinNumber > NUM_IO_PINS) {
        SCPI_ErrorPush(context, SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE);
        return false;
    }
    pin = pinNumber - 1;
    return true;
}

scpi_result_t scpi_cmd_systemDigitalInputDataQ(scpi_t *context) {
    int pin;
    if (!getPinParam(context, DIN1, DIN3, pin)) {
        return SCPI_RES_ERR;
    }

    if (io_pins::g_ioPins[pin].function != io_pins::FUNCTION_INPUT) {
        SCPI_ErrorPush(context, SCPI_ERROR_DIGITAL_PIN_FUNCTION_MISMATCH);
        return SCPI_RES_ERR;
    }

    SCPI_ResultInt(context, io_pins::getPinState(pin) ? 1 : 0);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemDigitalOutputData(scpi_t *context) {
    int pin;
    if (!getPinParam(context, DOUT1, DOUT3, pin)) {
        return SCPI_RES_ERR;
    }

    if (io_pins::g_ioPins[pin].function != io_pins::FUNCTION_OUTPUT) {
        SCPI_ErrorPush(context, SCPI_ERROR_DIGITAL_PIN_FUNCTION_MISMATCH);
        return SCPI_RES_ERR;
    }

    bool state;
    if (!SCPI_ParamBool(context, &state, TRUE)) {
        return SCPI_RES_ERR;
    }

    io_pins::setPinState(pin, state);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemDigitalOutputDataQ(scpi_t *context) {
    int pin;
    if (!getPinParam(context, DOUT1, DOUT3, pin)) {
        return SCPI_RES_ERR;
    }

    if (io_pins::g_ioPins[pin].function != io_pins::FUNCTION_OUTPUT) {
        SCPI_ErrorPush(context, SCPI_ERROR_DIGITAL_PIN_FUNCTION_MISMATCH);
        return SCPI_RES_ERR;
    }

    SCPI_ResultBool(context, io_pins::getPinState(pin));

    return SCPI_RES_OK;
}

static scpi_choice_def_t functionChoice[] = { { "NONE", io_pins::FUNCTION_NONE },
                                              { "DINPut", io_pins::FUNCTION_INPUT },
                                              { "DOUTput", io_pins::FUNCTION_OUTPUT },
                                              { "FAULt", io_pins::FUNCTION_FAULT },
                                              { "INHibit", io_pins::FUNCTION_INHIBIT },
                                              { "ONCouple", io_pins::FUNCTION_ON_COUPLE },
                                              { "SYSTrig", io_pins::FUNCTION_SYSTRIG },
                                              { "TOUTput", io_pins::FUNCTION_TOUTPUT },
                                              { "PWM", io_pins::FUNCTION_PWM },
                                              { "DLOGtrig", io_pins::FUNCTION_DLOGTRIG },
                                              { "UART", io_pins::FUNCTION_UART },
                                              SCPI_CHOICE_LIST_END };

scpi_result_t scpi_cmd_systemDigitalPinFunction(scpi_t *context) {
    int pin;
    if (!getPinFromCommandNumber(context, pin)) {
        return SCPI_RES_ERR;
    }

    int32_t function;
    if (!SCPI_ParamChoice(context, functionChoice, &function, true)) {
        return SCPI_RES_ERR;
    }

    if (!io_pins::isFunctionAllowed(pin, function)) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    // no PWM driver yet, so the pin can't output PWM
    if (function == io_pins::FUNCTION_PWM) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    // the GPIO line of the pin (both for the UART) couldn't be requested
    if (function != io_pins::FUNCTION_NONE) {
        bool available = function == io_pins::FUNCTION_UART
            ? platform::isPinAvailable(DIN1) && platform::isPinAvailable(DOUT1)
            : platform::isPinAvailable(pin);
        if (!available) {
            SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
            return SCPI_RES_ERR;
        }
    }

    io_pins::setPinFunction(pin, function);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemDigitalPinFunctionQ(scpi_t *context) {
    int pin;
    if (!getPinFromCommandNumber(context, pin)) {
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, functionChoice, io_pins::g_ioPins[pin].function);

    return SCPI_RES_OK;
}

static scpi_choice_def_t polarityChoice[] = { { "POSitive", io_pins::POLARITY_POSITIVE },
                                              { "NEGative", io_pins::POLARITY_NEGATIVE },
                                              SCPI_CHOICE_LIST_END };

scpi_result_t scpi_cmd_systemDigitalPinPolarity(scpi_t *context) {
    int pin;
    if (!getPinFromCommandNumber(context, pin)) {
        return SCPI_RES_ERR;
    }

    int32_t polarity;
    if (!SCPI_ParamChoice(context, polarityChoice, &polarity, true)) {
        return SCPI_RES_ERR;
    }

    io_pins::setPinPolarity(pin, polarity);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemDigitalPinPolarityQ(scpi_t *context) {
    int pin;
    if (!getPinFromCommandNumber(context, pin)) {
        return SCPI_RES_ERR;
    }

    resultChoiceName(context, polarityChoice, io_pins::g_ioPins[pin].polarity);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemDigitalOutputPwmFrequency(scpi_t *context) {
    int pin;
    if (!getPinParam(context, DOUT2, DOUT2, pin)) {
        return SCPI_RES_ERR;
    }

    if (io_pins::g_ioPins[pin].function != io_pins::FUNCTION_PWM) {
        SCPI_ErrorPush(context, SCPI_ERROR_DIGITAL_PIN_FUNCTION_MISMATCH);
        return SCPI_RES_ERR;
    }

    // 0 (the default) turns the PWM off, so MIN is 0 too
    float frequency;
    if (!getNumberParam(context, UNIT_HERTZ, 0, io_pins::PWM_MAX_FREQUENCY, io_pins::PWM_DEFAULT_FREQUENCY, frequency)) {
        return SCPI_RES_ERR;
    }
    if (frequency != 0 && frequency < io_pins::PWM_MIN_FREQUENCY) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    io_pins::setPwmFrequency(pin, frequency);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemDigitalOutputPwmFrequencyQ(scpi_t *context) {
    int pin;
    if (!getPinParam(context, DOUT2, DOUT2, pin)) {
        return SCPI_RES_ERR;
    }

    if (io_pins::g_ioPins[pin].function != io_pins::FUNCTION_PWM) {
        SCPI_ErrorPush(context, SCPI_ERROR_DIGITAL_PIN_FUNCTION_MISMATCH);
        return SCPI_RES_ERR;
    }

    resultNumber(context, io_pins::getPwmFrequency(pin));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemDigitalOutputPwmDuty(scpi_t *context) {
    int pin;
    if (!getPinParam(context, DOUT2, DOUT2, pin)) {
        return SCPI_RES_ERR;
    }

    if (io_pins::g_ioPins[pin].function != io_pins::FUNCTION_PWM) {
        SCPI_ErrorPush(context, SCPI_ERROR_DIGITAL_PIN_FUNCTION_MISMATCH);
        return SCPI_RES_ERR;
    }

    float duty;
    if (!getNumberParam(context, UNIT_PERCENT, io_pins::PWM_MIN_DUTY, io_pins::PWM_MAX_DUTY, io_pins::PWM_DEFAULT_DUTY, duty)) {
        return SCPI_RES_ERR;
    }

    io_pins::setPwmDuty(pin, duty);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemDigitalOutputPwmDutyQ(scpi_t *context) {
    int pin;
    if (!getPinParam(context, DOUT2, DOUT2, pin)) {
        return SCPI_RES_ERR;
    }

    if (io_pins::g_ioPins[pin].function != io_pins::FUNCTION_PWM) {
        SCPI_ErrorPush(context, SCPI_ERROR_DIGITAL_PIN_FUNCTION_MISMATCH);
        return SCPI_RES_ERR;
    }

    resultNumber(context, io_pins::getPwmDuty(pin));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemRestart(scpi_t *context) {
    restart();
    return SCPI_RES_OK;
}

// A string parameter copied to text, size includes the terminating NUL.
static bool getStringParam(scpi_t *context, char *text, size_t size) {
    const char *param;
    size_t length;
    if (!SCPI_ParamCharacters(context, &param, &length, true)) {
        return false;
    }
    if (length > size - 1) {
        SCPI_ErrorPush(context, SCPI_ERROR_CHARACTER_DATA_TOO_LONG);
        return false;
    }
    memcpy(text, param, length);
    text[length] = 0;
    return true;
}

// SYSTem:COMMunicate:MQTT:SETTings <host>, <port>, <user name>, <password>, <period>
scpi_result_t scpi_cmd_systemCommunicateMqttSettings(scpi_t *context) {
    char host[sizeof(persist_conf::devConf.mqttHost)];
    if (!getStringParam(context, host, sizeof(host))) {
        return SCPI_RES_ERR;
    }

    int32_t port;
    if (!SCPI_ParamInt32(context, &port, TRUE)) {
        return SCPI_RES_ERR;
    }
    if (port < 0 || port > 65535) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    char user[sizeof(persist_conf::devConf.mqttUsername)];
    if (!getStringParam(context, user, sizeof(user))) {
        return SCPI_RES_ERR;
    }

    char pass[sizeof(persist_conf::devConf.mqttPassword)];
    if (!getStringParam(context, pass, sizeof(pass))) {
        return SCPI_RES_ERR;
    }

    float period;
    if (!getNumberParam(context, UNIT_SECOND, mqtt::PERIOD_MIN, mqtt::PERIOD_MAX, mqtt::PERIOD_DEFAULT, period)) {
        return SCPI_RES_ERR;
    }

    persist_conf::setMqttSettings(persist_conf::devConf.mqttEnabled, host, (uint16_t)port, user, pass, period);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateMqttStateQ(scpi_t *context) {
    SCPI_ResultInt(context, mqtt::g_connectionState);
    return SCPI_RES_OK;
}

enum DateFormat {
    DATE_FORMAT_DMY,
    DATE_FORMAT_MDY
};

static scpi_choice_def_t dateFormatChoice[] = {
    { "DMY", DATE_FORMAT_DMY },
    { "MDY", DATE_FORMAT_MDY },
    SCPI_CHOICE_LIST_END
};

scpi_result_t scpi_cmd_systemFormatDate(scpi_t *context) {
    int32_t dateFormat;
    if (!SCPI_ParamChoice(context, dateFormatChoice, &dateFormat, TRUE)) {
        return SCPI_RES_ERR;
    }

    using namespace datetime;

    if (persist_conf::devConf.dateTimeFormat == FORMAT_DMY_12 || persist_conf::devConf.dateTimeFormat == FORMAT_MDY_12) {
        persist_conf::setDateTimeFormat(dateFormat == DATE_FORMAT_DMY ? FORMAT_DMY_12 : FORMAT_MDY_12);
    } else {
        persist_conf::setDateTimeFormat(dateFormat == DATE_FORMAT_DMY ? FORMAT_DMY_24 : FORMAT_MDY_24);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemFormatDateQ(scpi_t *context) {
    using namespace datetime;
    bool isDmy = persist_conf::devConf.dateTimeFormat == FORMAT_DMY_24 || persist_conf::devConf.dateTimeFormat == FORMAT_DMY_12;
    resultChoiceName(context, dateFormatChoice, isDmy ? DATE_FORMAT_DMY : DATE_FORMAT_MDY);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemFormatTime(scpi_t *context) {
    int32_t timeFormat;
    if (!SCPI_ParamInt(context, &timeFormat, TRUE)) {
        return SCPI_RES_ERR;
    }

    if (timeFormat != 12 && timeFormat != 24) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    using namespace datetime;
    if (persist_conf::devConf.dateTimeFormat == FORMAT_DMY_24 || persist_conf::devConf.dateTimeFormat == FORMAT_DMY_12) {
        persist_conf::setDateTimeFormat(timeFormat == 24 ? FORMAT_DMY_24 : FORMAT_DMY_12);
    } else {
        persist_conf::setDateTimeFormat(timeFormat == 24 ? FORMAT_MDY_24 : FORMAT_MDY_12);
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemFormatTimeQ(scpi_t *context) {
    using namespace datetime;
    SCPI_ResultInt(context, persist_conf::devConf.dateTimeFormat == FORMAT_DMY_24 || persist_conf::devConf.dateTimeFormat == FORMAT_MDY_24 ? 24 : 12);
    return SCPI_RES_OK;
}

// FanStatus (fan.h): 0 failed, 1 OK, 2 testing, 3 not installed
scpi_result_t scpi_cmd_systemFanStatusQ(scpi_t *context) {
    SCPI_ResultInt(context, fan::getStatus());
    return SCPI_RES_OK;
}

static bool checkFanInstalled(scpi_t *context) {
    if (fan::getStatus() == FAN_STATUS_NOT_INSTALLED) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return false;
    }
    return true;
}

scpi_result_t scpi_cmd_systemFanSpeedQ(scpi_t *context) {
    if (!checkFanInstalled(context)) {
        return SCPI_RES_ERR;
    }
    SCPI_ResultInt(context, fan::getRpm());
    return SCPI_RES_OK;
}

static scpi_choice_def_t fanModeChoice[] = {
    { "AUTO", FAN_MODE_AUTO },
    { "MANual", FAN_MODE_MANUAL },
    SCPI_CHOICE_LIST_END
};

scpi_result_t scpi_cmd_systemFanMode(scpi_t *context) {
    int32_t mode;
    if (!SCPI_ParamChoice(context, fanModeChoice, &mode, true)) {
        return SCPI_RES_ERR;
    }
    fan::setMode(mode);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemFanModeQ(scpi_t *context) {
    resultChoiceName(context, fanModeChoice, fan::getMode());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemFanLevel(scpi_t *context) {
    float level;
    if (!getNumberParam(context, UNIT_PERCENT, 0, 100, FAN_DEFAULT_MANUAL_LEVEL, level)) {
        return SCPI_RES_ERR;
    }
    fan::setManualLevel((int)roundf(level));
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemFanLevelQ(scpi_t *context) {
    SCPI_ResultInt(context, fan::getManualLevel());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemFanLevelActualQ(scpi_t *context) {
    if (!checkFanInstalled(context)) {
        return SCPI_RES_ERR;
    }
    SCPI_ResultInt(context, fan::getLevel());
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemMeasureScalarTemperatureThermistorDcQ(scpi_t *context) {
    int32_t sensor;
    if (!getTempSensorParam(context, sensor)) {
        return SCPI_RES_ERR;
    }

    // getTempSensorParam checked that the sensor is installed; the reading
    // decides if the sensor is OK
    float temperature = temperature::sensors[sensor].measure();
    if (!temperature::sensors[sensor].isTestOK() || isNaN(temperature)) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_ERROR);
        return SCPI_RES_ERR;
    }

    resultNumber(context, temperature);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemDelay(scpi_t *context) {
    uint32_t delayMs;
    if (!SCPI_ParamUInt32(context, &delayMs, true)) {
        return SCPI_RES_ERR;
    }

    if (delayMs < 1 || delayMs > 10000) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    sleepMs(delayMs);

    return SCPI_RES_OK;
}

static bool getLabelFromParam(scpi_t *context, const char *&label, size_t &labelLength, size_t maxLength) {
    if (!SCPI_ParamCharacters(context, &label, &labelLength, true)) {
        return false;
    }

    if (labelLength > maxLength) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return false;
    }

    return true;
}

scpi_result_t scpi_cmd_systemSlotLabel(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    const char *label;
    size_t labelLength;
    if (!getLabelFromParam(context, label, labelLength, labels_and_colors::SLOT_LABEL_MAX_LENGTH)) {
        return SCPI_RES_ERR;
    }

    labels_and_colors::setSlotLabel(slotIndex, label, (int)labelLength);

    refreshScreen();

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemSlotLabelQ(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultText(context, labels_and_colors::getSlotLabelOrDefault(slotIndex));

    return SCPI_RES_OK;
}

static bool getColorFromParam(scpi_t *context, uint8_t &color) {
    int32_t colorIndex;
    if (!SCPI_ParamInt32(context, &colorIndex, TRUE)) {
        return false;
    }
    if (colorIndex < 0 || colorIndex > labels_and_colors::NUM_COLORS) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return false;
    }
    color = (uint8_t)colorIndex;
    return true;
}

scpi_result_t scpi_cmd_systemSlotColor(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    uint8_t color;
    if (!getColorFromParam(context, color)) {
        return SCPI_RES_ERR;
    }

    labels_and_colors::setSlotColor(slotIndex, color);

    refreshScreen();

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemSlotColorQ(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultUInt8(context, labels_and_colors::getSlotColor(slotIndex));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemChannelLabel(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    // a channel without a label
    size_t maxLength = labels_and_colors::getChannelLabelMaxLength(channelAddress);
    if (maxLength == 0) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    const char *label;
    size_t labelLength;
    if (!getLabelFromParam(context, label, labelLength, maxLength)) {
        return SCPI_RES_ERR;
    }

    auto err = labels_and_colors::setChannelLabel(channelAddress, label, (int)labelLength);
    if (err) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    refreshScreen();

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemChannelLabelQ(scpi_t *context) {
    ChannelList channelList;
    if (!getChannelListParam(context, channelList)) {
        return SCPI_RES_ERR;
    }
    if (channelList.numChannels == 0) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    for (int i = 0; i < channelList.numChannels; i++) {
        if (labels_and_colors::getChannelLabelMaxLength(channelList.channels[i]) == 0) {
            SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
            return SCPI_RES_ERR;
        }
        SCPI_ResultText(context, labels_and_colors::getChannelLabelOrDefault(channelList.channels[i]));
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemChannelColor(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    uint8_t color;
    if (!getColorFromParam(context, color)) {
        return SCPI_RES_ERR;
    }

    auto err = labels_and_colors::setChannelColor(channelAddress, color);
    if (err) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    refreshScreen();

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemChannelColorQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    uint8_t color;
    auto err = labels_and_colors::getChannelColor(channelAddress, color);
    if (err) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    SCPI_ResultUInt8(context, color);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemChannelPinLabel(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    int32_t pin;
    if (!SCPI_ParamInt32(context, &pin, TRUE)) {
        return SCPI_RES_ERR;
    }
    if (pin < 1) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    // a pin the channel doesn't have
    size_t maxLength = labels_and_colors::getChannelPinLabelMaxLength(channelAddress, pin);
    if (maxLength == 0) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return SCPI_RES_ERR;
    }

    const char *label;
    size_t labelLength;
    if (!getLabelFromParam(context, label, labelLength, maxLength)) {
        return SCPI_RES_ERR;
    }

    auto err = labels_and_colors::setChannelPinLabel(channelAddress, pin, label, (int)labelLength);
    if (err) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    refreshScreen();

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemChannelPinLabelQ(scpi_t *context) {
    ChannelAddress channelAddress;
    if (!getChannelFromParam(context, channelAddress)) {
        return SCPI_RES_ERR;
    }

    int32_t pin;
    if (!SCPI_ParamInt32(context, &pin, TRUE)) {
        return SCPI_RES_ERR;
    }
    if (pin < 1) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return SCPI_RES_ERR;
    }

    const char *label;
    auto err = labels_and_colors::getChannelPinLabel(channelAddress, pin, label);
    if (err) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    if (*label) {
        SCPI_ResultText(context, label);
    } else {
        SCPI_ResultText(context, labels_and_colors::getChannelPinDefaultLabel(channelAddress, pin));
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateUartTransmit(scpi_t *context) {
    const char *uartStr;
    size_t uartStrLen;
    if (!SCPI_ParamCharacters(context, &uartStr, &uartStrLen, true)) {
        return SCPI_RES_ERR;
    }

    // queued as one piece, the line feed after the string
    std::string line(uartStr, uartStrLen);
    line += '\n';

    int err;
    if (!uart::transmit((const uint8_t *)line.data(), line.size(), &err)) {
        SCPI_ErrorPush(context, err);
		return SCPI_RES_ERR;
    }

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateUartReceiveQ(scpi_t *context) {
    char text[256 + 1];
	uint16_t n;
    int err;
	if (!uart::receive((uint8_t *)text, sizeof(text) - 1, n, &err)) {
        SCPI_ErrorPush(context, err);
		return SCPI_RES_ERR;
	}

	text[n] = 0;

    SCPI_ResultText(context, text);
	return SCPI_RES_OK;
}

static scpi_choice_def_t g_uartModeChoice[] = {
    { "BUFFer", uart::UART_MODE_BUFFER },
    { "SCPI", uart::UART_MODE_SCPI },
    { "BOOKmark", uart::UART_MODE_BOOKMARK },
    SCPI_CHOICE_LIST_END
};

scpi_result_t scpi_cmd_systemCommunicateUartMode(scpi_t *context) {
    int32_t uartMode;
    if (!SCPI_ParamChoice(context, g_uartModeChoice, &uartMode, true)) {
        return SCPI_RES_ERR;
    }

    io_pins::g_uartMode = (uart::UartMode)uartMode;
    uart::reinit();
    
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateUartModeQ(scpi_t *context) {
    resultChoiceName(context, g_uartModeChoice, io_pins::g_uartMode);
	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateUartBaud(scpi_t *context) {
    uint32_t uartBaudRate;
    if (!SCPI_ParamUInt32(context, &uartBaudRate, true)) {
        return SCPI_RES_ERR;
    }

    if (uart::getBaudRateIndex(uartBaudRate) == -1) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    io_pins::g_uartBaudRate = uartBaudRate;
    uart::reinit();
    
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateUartBaudQ(scpi_t *context) {
    SCPI_ResultUInt32(context, io_pins::g_uartBaudRate);
	return SCPI_RES_OK;
}

static scpi_choice_def_t g_uartParityChoice[] = {
    { "NONe", 0 },
    { "EVEN", 1 },
    { "ODD", 2 },
    SCPI_CHOICE_LIST_END
};

scpi_result_t scpi_cmd_systemCommunicateUartParity(scpi_t *context) {
    int32_t uartParity;
    if (!SCPI_ParamChoice(context, g_uartParityChoice, &uartParity, true)) {
        return SCPI_RES_ERR;
    }

    io_pins::g_uartParity = uartParity;
    uart::reinit();
    
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateUartParityQ(scpi_t *context) {
    resultChoiceName(context, g_uartParityChoice, io_pins::g_uartParity);
	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateUartData(scpi_t *context) {
    uint32_t uartDataBits;
    if (!SCPI_ParamUInt32(context, &uartDataBits, true)) {
        return SCPI_RES_ERR;
    }

    if (uartDataBits < 6 || uartDataBits > 8) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    io_pins::g_uartDataBits = uartDataBits;
    uart::reinit();
    
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateUartDataQ(scpi_t *context) {
    SCPI_ResultUInt32(context, io_pins::g_uartDataBits);
	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateUartStop(scpi_t *context) {
    uint32_t uartStopBits;
    if (!SCPI_ParamUInt32(context, &uartStopBits, true)) {
        return SCPI_RES_ERR;
    }

    if (uartStopBits < 1 || uartStopBits > 2) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    io_pins::g_uartStopBits = uartStopBits;
    uart::reinit();
    
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_systemCommunicateUartStopQ(scpi_t *context) {
    SCPI_ResultUInt32(context, io_pins::g_uartStopBits);
	return SCPI_RES_OK;
}

} // namespace scpi
} // namespace eez
