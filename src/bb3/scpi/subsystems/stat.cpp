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

#include <bb3/firmware.h>

#include <bb3/scpi/scpi.h>

#include <bb3/module/module-client.h>

namespace eez {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_statusQuestionableEventQ(scpi_t *context) {
    modules::syncStatus();

    SCPI_ResultInt32(context, SCPI_RegGet(context, SCPI_REG_QUES));

    // reading the event register clears it
    SCPI_RegSet(context, SCPI_REG_QUES, 0);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusQuestionableConditionQ(scpi_t *context) {
    modules::syncStatus();

    SCPI_ResultInt32(context, reg_get(context, SCPI_USER_REG_QUES_COND));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusQuestionableEnable(scpi_t *context) {
    int32_t value;
    if (!SCPI_ParamInt32(context, &value, TRUE)) {
        return SCPI_RES_ERR;
    }
    SCPI_RegSet(context, SCPI_REG_QUESE, (scpi_reg_val_t)value);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusQuestionableEnableQ(scpi_t *context) {
    SCPI_ResultInt32(context, SCPI_RegGet(context, SCPI_REG_QUESE));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusOperationEventQ(scpi_t *context) {
    modules::syncStatus();

    SCPI_ResultInt32(context, SCPI_RegGet(context, SCPI_REG_OPER));

    // reading the event register clears it
    SCPI_RegSet(context, SCPI_REG_OPER, 0);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusOperationConditionQ(scpi_t *context) {
    modules::syncStatus();

    SCPI_ResultInt32(context, reg_get(context, SCPI_USER_REG_OPER_COND));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusOperationEnable(scpi_t *context) {
    int32_t value;
    if (!SCPI_ParamInt32(context, &value, TRUE)) {
        return SCPI_RES_ERR;
    }
    SCPI_RegSet(context, SCPI_REG_OPERE, (scpi_reg_val_t)value);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusOperationEnableQ(scpi_t *context) {
    SCPI_ResultInt32(context, SCPI_RegGet(context, SCPI_REG_OPERE));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusQuestionableInstrumentEventQ(scpi_t *context) {
    modules::syncStatus();

    SCPI_ResultInt32(context, reg_get(context, SCPI_USER_REG_QUES_INST_EVENT));

    // reading the event register clears it
    reg_set(context, SCPI_USER_REG_QUES_INST_EVENT, 0);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusQuestionableInstrumentConditionQ(scpi_t *context) {
    modules::syncStatus();

    SCPI_ResultInt32(context, reg_get(context, SCPI_USER_REG_QUES_INST_COND));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusQuestionableInstrumentEnable(scpi_t *context) {
    int32_t value;
    if (!SCPI_ParamInt32(context, &value, TRUE)) {
        return SCPI_RES_ERR;
    }
    reg_set(context, SCPI_USER_REG_QUES_INST_ENABLE, (scpi_reg_val_t)value);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusQuestionableInstrumentEnableQ(scpi_t *context) {
    SCPI_ResultInt32(context, reg_get(context, SCPI_USER_REG_QUES_INST_ENABLE));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusOperationInstrumentEventQ(scpi_t *context) {
    modules::syncStatus();

    SCPI_ResultInt32(context, reg_get(context, SCPI_USER_REG_OPER_INST_EVENT));

    // reading the event register clears it
    reg_set(context, SCPI_USER_REG_OPER_INST_EVENT, 0);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusOperationInstrumentConditionQ(scpi_t *context) {
    modules::syncStatus();

    SCPI_ResultInt32(context, reg_get(context, SCPI_USER_REG_OPER_INST_COND));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusOperationInstrumentEnable(scpi_t *context) {
    int32_t value;
    if (!SCPI_ParamInt32(context, &value, TRUE)) {
        return SCPI_RES_ERR;
    }
    reg_set(context, SCPI_USER_REG_OPER_INST_ENABLE, (scpi_reg_val_t)value);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusOperationInstrumentEnableQ(scpi_t *context) {
    SCPI_ResultInt32(context, reg_get(context, SCPI_USER_REG_OPER_INST_ENABLE));

    return SCPI_RES_OK;
}

// The ISUMmary register of the STATus:...:INSTrument:ISUMmary commands: the
// one of the instrument of the suffix (ISUMmary1 is CH1) or, without the
// suffix, of the selected power channel. firstRegister is the register of the
// first instrument.
static bool getIsumRegister(scpi_t *context, scpi_user_reg_name_t firstRegister, scpi_user_reg_name_t &reg) {
    int instrumentIndex;

    int32_t suffix;
    SCPI_CommandNumbers(context, &suffix, 1, -1);
    if (suffix != -1) {
        instrumentIndex = suffix - 1;
        if (instrumentIndex < 0 || instrumentIndex >= MIN(CH_NUM, NUM_REG_INSTRUMENTS)) {
            SCPI_ErrorPush(context, SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE);
            return false;
        }
    } else {
        ChannelAddress channelAddress;
        if (!getSelectedPowerChannel(context, channelAddress)) {
            SCPI_ErrorPush(context, SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE);
            return false;
        }
        instrumentIndex = power_channels::getPowerChannelIndex(channelAddress);
        if (instrumentIndex >= NUM_REG_INSTRUMENTS) {
            SCPI_ErrorPush(context, SCPI_ERROR_HEADER_SUFFIX_OUTOFRANGE);
            return false;
        }
    }

    reg = (scpi_user_reg_name_t)(firstRegister + instrumentIndex);
    return true;
}

scpi_result_t scpi_cmd_statusQuestionableInstrumentIsummaryEventQ(scpi_t *context) {
    modules::syncStatus();

    scpi_user_reg_name_t reg;
    if (!getIsumRegister(context, SCPI_USER_CH_REG_QUES_INST_ISUM_EVENT1, reg)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultInt32(context, reg_get(context, reg));

    // reading the event register clears it
    reg_set(context, reg, 0);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusQuestionableInstrumentIsummaryConditionQ(scpi_t *context) {
    modules::syncStatus();

    scpi_user_reg_name_t reg;
    if (!getIsumRegister(context, SCPI_USER_CH_REG_QUES_INST_ISUM_COND1, reg)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultInt32(context, reg_get(context, reg));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusQuestionableInstrumentIsummaryEnable(scpi_t *context) {
    scpi_user_reg_name_t reg;
    if (!getIsumRegister(context, SCPI_USER_CH_REG_QUES_INST_ISUM_ENABLE1, reg)) {
        return SCPI_RES_ERR;
    }

    int32_t value;
    if (!SCPI_ParamInt32(context, &value, TRUE)) {
        return SCPI_RES_ERR;
    }

    reg_set(context, reg, (scpi_reg_val_t)value);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusQuestionableInstrumentIsummaryEnableQ(scpi_t *context) {
    scpi_user_reg_name_t reg;
    if (!getIsumRegister(context, SCPI_USER_CH_REG_QUES_INST_ISUM_ENABLE1, reg)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultInt32(context, reg_get(context, reg));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusOperationInstrumentIsummaryEventQ(scpi_t *context) {
    modules::syncStatus();

    scpi_user_reg_name_t reg;
    if (!getIsumRegister(context, SCPI_USER_CH_REG_OPER_INST_ISUM_EVENT1, reg)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultInt32(context, reg_get(context, reg));

    // reading the event register clears it
    reg_set(context, reg, 0);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusOperationInstrumentIsummaryConditionQ(scpi_t *context) {
    modules::syncStatus();

    scpi_user_reg_name_t reg;
    if (!getIsumRegister(context, SCPI_USER_CH_REG_OPER_INST_ISUM_COND1, reg)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultInt32(context, reg_get(context, reg));

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusOperationInstrumentIsummaryEnable(scpi_t *context) {
    scpi_user_reg_name_t reg;
    if (!getIsumRegister(context, SCPI_USER_CH_REG_OPER_INST_ISUM_ENABLE1, reg)) {
        return SCPI_RES_ERR;
    }

    int32_t value;
    if (!SCPI_ParamInt32(context, &value, TRUE)) {
        return SCPI_RES_ERR;
    }

    reg_set(context, reg, (scpi_reg_val_t)value);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_statusOperationInstrumentIsummaryEnableQ(scpi_t *context) {
    scpi_user_reg_name_t reg;
    if (!getIsumRegister(context, SCPI_USER_CH_REG_OPER_INST_ISUM_ENABLE1, reg)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultInt32(context, reg_get(context, reg));

    return SCPI_RES_OK;
}

// the SCPI enable registers, not *ESE and *SRE (IEEE 488.2)
scpi_result_t scpi_cmd_statusPreset(scpi_t *context) {
    SCPI_RegSet(context, SCPI_REG_QUESE, 0);
    SCPI_RegSet(context, SCPI_REG_OPERE, 0);

    reg_set(context, SCPI_USER_REG_QUES_INST_ENABLE, 0);
    reg_set(context, SCPI_USER_REG_OPER_INST_ENABLE, 0);

    for (int i = 0; i < NUM_REG_INSTRUMENTS; i++) {
        reg_set(context, (scpi_user_reg_name_t)(SCPI_USER_CH_REG_QUES_INST_ISUM_ENABLE1 + i), 0);
        reg_set(context, (scpi_user_reg_name_t)(SCPI_USER_CH_REG_OPER_INST_ISUM_ENABLE1 + i), 0);
    }

    return SCPI_RES_OK;
}

} // namespace scpi
} // namespace eez
