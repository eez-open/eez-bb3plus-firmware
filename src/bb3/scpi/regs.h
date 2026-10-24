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

#include <scpi/scpi.h>

namespace eez {
namespace scpi {

//
// QUEStionable status register bits
//
#define QUES_TEMP (1 << 4)   /* TEMPerature */
#define QUES_MMEM (1 << 5)   /* MMEMory - the storage folder could not be made */
#define QUES_FAN  (1 << 12)  /* FAN - the fan doesn't turn */
#define QUES_ISUM (1 << 13)  /* INSTrument Summary */

//
// OPERation Status Register bits
//
#define OPER_GROUP_COMMON_GND (1 << 6) /* coupled in common ground (coupling.h) */
#define OPER_GROUP_SPLIT_RAILS (1 << 7) /* coupled in split rails */
#define OPER_GROUP_PARALLEL (1 << 8)   /* coupled in parallel */
#define OPER_GROUP_SERIAL (1 << 9)     /* coupled in series */
#define OPER_DLOG (1 << 10)          /* DLog is active */
#define OPER_ISUM (1 << 13)          /* INSTrument Summary */

//
// QUEStionable INSTrument register bits
//
#define QUES_ISUM_N(N) (1 << (N)) /* INSTrument N QUEStionable Event Summary */

//
// OPERation INSTrument register bits
//
#define OPER_ISUM_N(N) (1 << (N)) /* INSTrument N OPERation Event Summary */

//
// User registers
//
#define NUM_REG_INSTRUMENTS 16

enum scpi_user_reg_name_t {
    SCPI_USER_REG_QUES_COND,
    SCPI_USER_REG_OPER_COND,

    SCPI_USER_REG_QUES_INST_COND,
    SCPI_USER_REG_QUES_INST_EVENT,
    SCPI_USER_REG_QUES_INST_ENABLE,

    SCPI_USER_REG_OPER_INST_COND,
    SCPI_USER_REG_OPER_INST_EVENT,
    SCPI_USER_REG_OPER_INST_ENABLE,

    SCPI_USER_CH_REG_QUES_INST_ISUM_COND1,
    SCPI_USER_CH_REG_QUES_INST_ISUM_EVENT1 = SCPI_USER_CH_REG_QUES_INST_ISUM_COND1 + NUM_REG_INSTRUMENTS,
    SCPI_USER_CH_REG_QUES_INST_ISUM_ENABLE1 = SCPI_USER_CH_REG_QUES_INST_ISUM_EVENT1 + NUM_REG_INSTRUMENTS,

    SCPI_USER_CH_REG_OPER_INST_ISUM_COND1 = SCPI_USER_CH_REG_QUES_INST_ISUM_ENABLE1 + NUM_REG_INSTRUMENTS,
    SCPI_USER_CH_REG_OPER_INST_ISUM_EVENT1 = SCPI_USER_CH_REG_OPER_INST_ISUM_COND1 + NUM_REG_INSTRUMENTS,
    SCPI_USER_CH_REG_OPER_INST_ISUM_ENABLE1 = SCPI_USER_CH_REG_OPER_INST_ISUM_EVENT1 + NUM_REG_INSTRUMENTS,

    SCPI_USER_REG_COUNT,
};

void scpi_reg_set(scpi_reg_name_t name, scpi_reg_val_t val);

scpi_reg_val_t reg_get(scpi_t *context, scpi_user_reg_name_t name);
void reg_set(scpi_t *context, scpi_user_reg_name_t name, scpi_reg_val_t val);

void reg_set(scpi_user_reg_name_t name, scpi_reg_val_t val);

void reg_set_ques_bit(int bit_mask, bool on);
void reg_set_ques_isum_bit(int iChannel /* zero based */, int bit_mask, bool on);

void reg_set_oper_bit(int bit_mask, bool on);

void reg_set_oper_isum_bit(int iChannel /* zero based */, int bit_mask, bool on);

} // namespace scpi
} // namespace eez
