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

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <bb3/module/module.h>
#include <bb3/firmware.h>

#include <bb3/scpi/scpi.h>
#include <bb3/temp_sensor.h>
#include <bb3/ontime.h>

namespace eez {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

scpi_choice_def_t unitChoice[] = {
    { "UNKNown", UNIT_UNKNOWN },
    { "VOLT", UNIT_VOLT },
    { "AMPEr", UNIT_AMPER },
    { "WATT", UNIT_WATT },
    { "JOULe", UNIT_JOULE },
    { "SECOnd", UNIT_SECOND },
    { "OHM", UNIT_OHM },
    { "FARAd", UNIT_FARAD },
    { "HERTz", UNIT_HERTZ },
    SCPI_CHOICE_LIST_END
};

// ALL is 0, CHn is the channel number n
static scpi_choice_def_t channelChoiceWithAll[] = {
    { "ALL", 0 },
    { "CH1", 1 },
    { "CH2", 2 },
    { "CH3", 3 },
    { "CH4", 4 },
    { "CH5", 5 },
    { "CH6", 6 },
    SCPI_CHOICE_LIST_END
};

#define TEMP_SENSOR(NAME, QUES_REG_BIT, SCPI_ERROR) { #NAME, temp_sensor::NAME },
static scpi_choice_def_t tempSensorChoice[] = {
    TEMP_SENSORS
    SCPI_CHOICE_LIST_END
};
#undef TEMP_SENSOR

////////////////////////////////////////////////////////////////////////////////
// Channels

bool channelNumberToChannelAddress(int channelNumber, ChannelAddress &channelAddress) {
    if (channelNumber >= 101) {
        int slotIndex = channelNumber / 100 - 1;
        int channelIndex = channelNumber % 100 - 1;
        if (slotIndex >= NUM_SLOTS || channelIndex < 0 || !g_slots[slotIndex]->getChannel(channelIndex)) {
            return false;
        }
        channelAddress = ChannelAddress(slotIndex, channelIndex);
        return true;
    }

    if (channelNumber >= 1 && channelNumber <= CH_NUM) {
        int slotIndex, channelIndex;
        if (!power_channels::getChannelAddress(channelNumber - 1, slotIndex, channelIndex)) {
            return false;
        }
        channelAddress = ChannelAddress(slotIndex, channelIndex);
        return true;
    }

    return false;
}

static bool addChannel(scpi_t *context, ChannelList &channelList, const ChannelAddress &channelAddress) {
    if (channelList.numChannels == MAX_NUM_CH_IN_CH_LIST) {
        SCPI_ErrorPush(context, SCPI_ERROR_TOO_MUCH_DATA);
        return false;
    }
    channelList.channels[channelList.numChannels++] = channelAddress;
    return true;
}

static bool parseChannelList(scpi_t *context, scpi_parameter_t &parameter, ChannelList &channelList) {
    if (parameter.type == SCPI_TOKEN_PROGRAM_EXPRESSION) {
        for (int i = 0; ; i++) {
            bool isRange;
            int32_t valueFrom;
            int32_t valueTo;
            scpi_expr_result_t result = SCPI_ExprNumericListEntryInt(context, &parameter, i, &isRange, &valueFrom, &valueTo);
            if (result == SCPI_EXPR_NO_MORE) {
                return true;
            }
            if (result != SCPI_EXPR_OK) {
                // libscpi pushed the error
                return false;
            }

            if (!isRange) {
                valueTo = valueFrom;
            }

            // both ends of a range are channels, the numbers in between that
            // are not channels are skipped (e.g. (@101:204))
            ChannelAddress channelAddress;
            if (valueFrom > valueTo || !channelNumberToChannelAddress(valueFrom, channelAddress) || !channelNumberToChannelAddress(valueTo, channelAddress)) {
                SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
                return false;
            }

            for (int32_t value = valueFrom; value <= valueTo; value++) {
                if (channelNumberToChannelAddress(value, channelAddress) && !addChannel(context, channelList, channelAddress)) {
                    return false;
                }
            }
        }
    }

    int32_t channelNumber;
    if (!SCPI_ParamToChoice(context, &parameter, channelChoiceWithAll, &channelNumber)) {
        return false;
    }

    if (channelNumber == 0) {
        // ALL
        for (int powerChannelIndex = 0; powerChannelIndex < CH_NUM; powerChannelIndex++) {
            if (!addChannel(context, channelList, power_channels::getChannelAddress(powerChannelIndex))) {
                return false;
            }
        }
        return true;
    }

    ChannelAddress channelAddress;
    if (!channelNumberToChannelAddress(channelNumber, channelAddress)) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return false;
    }
    return addChannel(context, channelList, channelAddress);
}

bool getChannelListFromParam(scpi_t *context, scpi_parameter_t &parameter, ChannelList &channelList, bool skipPowerChannelCheck) {
    channelList.numChannels = 0;

    if (!parseChannelList(context, parameter, channelList)) {
        channelList.numChannels = 0;
        return false;
    }

    if (!skipPowerChannelCheck) {
        for (int i = 0; i < channelList.numChannels; i++) {
            if (power_channels::isPowerChannel(channelList.channels[i]) && !checkPowerChannel(context, power_channels::getPowerChannelIndex(channelList.channels[i]))) {
                channelList.numChannels = 0;
                return false;
            }
        }
    }

    return true;
}

bool getChannelListParam(scpi_t *context, ChannelList &channelList, bool mandatory, bool skipPowerChannelCheck) {
    scpi_parameter_t parameter;
    if (SCPI_Parameter(context, &parameter, mandatory)) {
        return getChannelListFromParam(context, parameter, channelList, skipPowerChannelCheck);
    }

    channelList.numChannels = 0;

    if (SCPI_ParamErrorOccurred(context)) {
        return false;
    }

    ChannelAddress *selectedChannel = getSelectedChannel(context);
    if (!selectedChannel) {
        return true;
    }

    if (!skipPowerChannelCheck && power_channels::isPowerChannel(*selectedChannel) && !checkPowerChannel(context, power_channels::getPowerChannelIndex(*selectedChannel))) {
        return false;
    }

    channelList.channels[0] = *selectedChannel;
    channelList.numChannels = 1;
    return true;
}

bool getChannelFromParam(scpi_t *context, ChannelAddress &channelAddress, bool mandatory) {
    ChannelList channelList;
    if (!getChannelListParam(context, channelList, mandatory)) {
        return false;
    }
    if (channelList.numChannels != 1) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return false;
    }
    channelAddress = channelList.channels[0];
    return true;
}

bool getPowerChannelFromParam(scpi_t *context, ChannelAddress &channelAddress, bool mandatory, bool skipPowerChannelCheck) {
    ChannelList channelList;
    if (!getChannelListParam(context, channelList, mandatory, skipPowerChannelCheck)) {
        return false;
    }
    if (channelList.numChannels != 1 || !power_channels::isPowerChannel(channelList.channels[0])) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return false;
    }
    channelAddress = channelList.channels[0];
    return true;
}

bool getPowerChannelFromCommandNumber(scpi_t *context, ChannelAddress &channelAddress) {
    int32_t channelNumber;
    SCPI_CommandNumbers(context, &channelNumber, 1, 0);
    if (channelNumber != 0) {
        if (!channelNumberToChannelAddress(channelNumber, channelAddress) || !power_channels::isPowerChannel(channelAddress)) {
            SCPI_ErrorPush(context, SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE);
            return false;
        }
    } else if (!getSelectedPowerChannel(context, channelAddress)) {
        SCPI_ErrorPush(context, SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE);
        return false;
    }

    return checkPowerChannel(context, power_channels::getPowerChannelIndex(channelAddress));
}

ChannelAddress *getSelectedChannel(scpi_t *context) {
    scpi_user_context_t *userContext = (scpi_user_context_t *)context->user_context;
    if (userContext->selectedChannels.numChannels == 1) {
        return &userContext->selectedChannels.channels[0];
    }
    return nullptr;
}

bool getSelectedPowerChannel(scpi_t *context, ChannelAddress &channelAddress) {
    ChannelAddress *selectedChannel = getSelectedChannel(context);
    if (selectedChannel && power_channels::isPowerChannel(*selectedChannel)) {
        channelAddress = *selectedChannel;
        return true;
    }
    return false;
}

bool checkPowerChannel(scpi_t *context, int powerChannelIndex) {
    if (powerChannelIndex < 0 || powerChannelIndex > CH_NUM - 1) {
        SCPI_ErrorPush(context, SCPI_ERROR_CHANNEL_NOT_FOUND);
        return false;
    }

    if (!g_powerIsUp) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return false;
    }

    if (!power_channels::isOk(powerChannelIndex)) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_ERROR);
        return false;
    }

    return true;
}

////////////////////////////////////////////////////////////////////////////////
// Other parameters

static bool checkNumberUnit(scpi_t *context, const scpi_number_t &param, Unit unit) {
    if (param.unit != SCPI_UNIT_NONE && param.unit != getScpiUnit(unit)) {
        SCPI_ErrorPush(context, SCPI_ERROR_INVALID_SUFFIX);
        return false;
    }
    return true;
}

bool getNumberParam(scpi_t *context, Unit unit, float min, float max, float def, float &value) {
    scpi_number_t param;
    if (!SCPI_ParamNumber(context, scpi_special_numbers_def, &param, true)) {
        return false;
    }

    if (param.special) {
        if (param.content.tag == SCPI_NUM_MIN) {
            value = min;
        } else if (param.content.tag == SCPI_NUM_MAX) {
            value = max;
        } else if (param.content.tag == SCPI_NUM_DEF) {
            value = def;
        } else {
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return false;
        }
        return true;
    }

    if (!checkNumberUnit(context, param, unit)) {
        return false;
    }

    value = (float)param.content.value;
    if (value < min || value > max) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return false;
    }

    return true;
}

bool getNumberParam(scpi_t *context, Unit unit, float &value) {
    scpi_number_t param;
    if (!SCPI_ParamNumber(context, scpi_special_numbers_def, &param, true)) {
        return false;
    }

    if (param.special) {
        SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
        return false;
    }

    if (!checkNumberUnit(context, param, unit)) {
        return false;
    }

    value = (float)param.content.value;
    return true;
}

bool getSlotParam(scpi_t *context, int &slotIndex) {
    int32_t slot;
    if (!SCPI_ParamInt32(context, &slot, true)) {
        return false;
    }
    if (slot < 1 || slot > NUM_SLOTS) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return false;
    }
    slotIndex = slot - 1;
    return true;
}

bool isChannelListMnemonic(const scpi_parameter_t &parameter) {
    if (parameter.type != SCPI_TOKEN_PROGRAM_MNEMONIC) {
        return false;
    }
    for (const scpi_choice_def_t *choice = channelChoiceWithAll; choice->name; choice++) {
        if (SCPI_Match(choice->name, parameter.ptr, parameter.len)) {
            return true;
        }
    }
    return false;
}

bool getTempSensorParam(scpi_t *context, int32_t &sensor) {
    scpi_parameter_t parameter;
    if (!SCPI_Parameter(context, &parameter, false)) {
        if (SCPI_ParamErrorOccurred(context)) {
            return false;
        }
        sensor = temp_sensor::SYSMCU;
    } else {
        // A channel: the module commands of the same pattern take the
        // channels, so the module of this channel has no such temperature
        // sensor.
        if (parameter.type == SCPI_TOKEN_PROGRAM_EXPRESSION || isChannelListMnemonic(parameter)) {
            SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
            return false;
        }
        if (!SCPI_ParamToChoice(context, &parameter, tempSensorChoice, &sensor)) {
            return false;
        }
    }

    if (!temp_sensor::sensors[sensor].isInstalled()) {
        SCPI_ErrorPush(context, SCPI_ERROR_HARDWARE_MISSING);
        return false;
    }

    return true;
}

bool getProfileLocationParam(scpi_t *context, int &location, bool allLocations) {
    int32_t param;
    if (!SCPI_ParamInt32(context, &param, true)) {
        return false;
    }

    if (param < (allLocations ? 0 : 1) || param > NUM_PROFILE_LOCATIONS - 1) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return false;
    }

    location = (int)param;

    return true;
}

bool checkPassword(scpi_t *context, persist_conf::PasswordType passwordType) {
    const char *password;
    size_t len;

    if (!SCPI_ParamCharacters(context, &password, &len, true)) {
        return false;
    }

    if (!persist_conf::checkPassword(passwordType, password, len)) {
        SCPI_ErrorPush(context, SCPI_ERROR_INVALID_PASSWORD);
        return false;
    }

    return true;
}

static void cleanupPath(char *filePath) {
    char *q = filePath;

    for (char *p = filePath; *p; ++p) {
        if (*p == '\\') {
            *p = '/';
        }

        if (*p == '/' && (p > filePath && *(p - 1) == '/')) {
            // '//' -> '/'
            continue;
        } else if (*p == '.') {
            if (!*(p + 1)) {
                // '<...>/.' -> '<...>'
                break;
            } else if (*(p + 1) == '/') {
                // '<...>/./<...>' -> '<...>/<...>'
                ++p;
                continue;
            } else if (*(p + 1) == '.') {
                // '<...>/something/..<...>' -> '<...>/<...>'
                q -= 2;
                while (true) {
                    if (q < filePath) {
                        q = filePath;
                        break;
                    }
                    if (*q == '/') {
                        break;
                    }
                    --q;
                }
                ++p;
                continue;
            }
        }

        *q++ = *p;
    }

    // remove trailing '/'
    if (q > filePath && *(q - 1) == '/') {
        --q;
    }

    // if empty then make it '/'
    if (q == filePath) {
        *q++ = '/';
    }

    *q = 0;
}

bool getFilePath(scpi_t *context, char *filePath, bool mandatory, bool *isParameterSpecified) {
    scpi_user_context_t *userContext = (scpi_user_context_t *)context->user_context;

    const char *filePathParam;
    size_t filePathParamLen;
    if (SCPI_ParamCharacters(context, &filePathParam, &filePathParamLen, mandatory)) {
        if (filePathParamLen > MAX_PATH_LENGTH) {
            SCPI_ErrorPush(context, SCPI_ERROR_FILE_NAME_ERROR);
            return false;
        }

        // is it absolute file path?
        if (filePathParam[0] == '/' || filePathParam[0] == '\\') {
            // yes
            memcpy(filePath, filePathParam, filePathParamLen);
            filePath[filePathParamLen] = 0;
        } else {
            // no, combine with current directory to get absolute path
            size_t currentDirectoryLen = strlen(userContext->currentDirectory);
            size_t filePathLen = currentDirectoryLen + 1 + filePathParamLen;
            if (filePathLen > MAX_PATH_LENGTH) {
                SCPI_ErrorPush(context, SCPI_ERROR_FILE_NAME_ERROR);
                return false;
            }
            memcpy(filePath, userContext->currentDirectory, currentDirectoryLen);
            filePath[currentDirectoryLen] = '/';
            memcpy(filePath + currentDirectoryLen + 1, filePathParam, filePathParamLen);
            filePath[filePathLen] = 0;
        }
        if (isParameterSpecified) {
            *isParameterSpecified = true;
        }
    } else {
        if (SCPI_ParamErrorOccurred(context)) {
            return false;
        }
        stringCopy(filePath, MAX_PATH_LENGTH + 1, userContext->currentDirectory);
        if (isParameterSpecified) {
            *isParameterSpecified = false;
        }
    }

    cleanupPath(filePath);

    return true;
}

bool getStringParam(scpi_t *context, std::string &text, size_t maxLength, bool mandatory) {
    // longer than any text, a longer parameter is cut
    char buffer[1024];
    size_t length;
    if (!SCPI_ParamCopyText(context, buffer, sizeof(buffer), &length, mandatory)) {
        return false;
    }
    if (length > maxLength) {
        SCPI_ErrorPush(context, SCPI_ERROR_CHARACTER_DATA_TOO_LONG);
        return false;
    }
    text.assign(buffer, length);
    return true;
}

bool getTimeRangeParams(scpi_t *context, double &from, double &to, bool reversed) {
    if (!SCPI_ParamDouble(context, &from, true) || !SCPI_ParamDouble(context, &to, true)) {
        return false;
    }
    if (!(from >= 0 && from <= MAX_TIME && to >= 0 && to <= MAX_TIME && (to >= from || reversed))) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return false;
    }
    return true;
}

bool getRangeParam(scpi_t *context, double &value, double min, double max) {
    if (!SCPI_ParamDouble(context, &value, true)) {
        return false;
    }
    if (!(value >= min && value <= max)) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return false;
    }
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// Results

static void formatNumber(char *text, size_t textSize, double value) {
    if (isnan(value)) {
        stringCopy(text, textSize, "nan");
        return;
    }

    if (isinf(value)) {
        stringCopy(text, textSize, value > 0 ? "inf" : "-inf");
        return;
    }

    if (value == floor(value) && fabs(value) < 1e15) {
        snprintf(text, textSize, "%.0f", value);
        return;
    }

    bool isFloat = (double)(float)value == value;
    for (int precision = 1; precision <= 17; precision++) {
        snprintf(text, textSize, "%.*g", precision, value);
        if (isFloat ? strtof(text, nullptr) == (float)value : strtod(text, nullptr) == value) {
            return;
        }
    }
}

void resultNumber(scpi_t *context, double value) {
    char text[32];
    formatNumber(text, sizeof(text), value);
    SCPI_ResultCharacters(context, text, strlen(text));
}

void resultNumbers(scpi_t *context, const float *values, int count) {
    for (int i = 0; i < count; i++) {
        resultNumber(context, values[i]);
    }
}

void resultOnTime(scpi_t *context, uint32_t time) {
    char str[128];
    ontime::counterToString(str, sizeof(str), time);
    SCPI_ResultText(context, str);
}

} // namespace scpi
} // namespace eez
