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
#include <bb3/profile.h>
#include <bb3/scpi/scpi.h>

#include <bb3/module/module-client.h>

namespace eez {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_coreCls(scpi_t *context) {
    cancelOperationComplete(context);
    return SCPI_CoreCls(context);
}

scpi_result_t scpi_cmd_coreEse(scpi_t *context) {
    return SCPI_CoreEse(context);
}

scpi_result_t scpi_cmd_coreEseQ(scpi_t *context) {
    return SCPI_CoreEseQ(context);
}

scpi_result_t scpi_cmd_coreEsrQ(scpi_t *context) {
    return SCPI_CoreEsrQ(context);
}

scpi_result_t scpi_cmd_coreIdnQ(scpi_t *context) {
    return SCPI_CoreIdnQ(context);
}

// The pending operations: the module syncs of the commands that the modules
// apply on sync (see PendingOperations)

scpi_result_t scpi_cmd_coreOpc(scpi_t *context) {
    setOperationCompleteWhenDone(context);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_coreOpcQ(scpi_t *context) {
    waitForPendingOperations(context);
    SCPI_ResultInt32(context, 1);
    return SCPI_RES_OK;
}

/**
 * Implement IEEE488.2 *RCL
 *
 * Recalls the state stored in the specified storage location.
 *
 * Return SCPI_RES_OK
 */
scpi_result_t scpi_cmd_coreRcl(scpi_t *context) {
    int location;
    if (!getProfileLocationParam(context, location)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!profile::recallFromLocation(location, 0, false, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_coreRst(scpi_t *context) {
    return SCPI_CoreRst(context);
}

/**
 * Implement IEEE488.2 *SAV
 *
 * Stores the current state in the specified storage location
 *
 * Return SCPI_RES_OK
 */
scpi_result_t scpi_cmd_coreSav(scpi_t *context) {
    int location;
    if (!getProfileLocationParam(context, location)) {
        return SCPI_RES_ERR;
    }

    int err;
    if (!profile::saveToLocation(location, nullptr, false, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_coreSre(scpi_t *context) {
    return SCPI_CoreSre(context);
}

scpi_result_t scpi_cmd_coreSreQ(scpi_t *context) {
    return SCPI_CoreSreQ(context);
}

scpi_result_t scpi_cmd_coreStbQ(scpi_t *context) {
    modules::syncStatus();

    // MAV (Message AVailable): the response of this program message is not
    // sent yet, e.g. *IDN?;*STB?. It is not kept in the register, setting it
    // there could send an SRQ in the middle of the response.
    scpi_reg_val_t stb = SCPI_RegGet(context, SCPI_REG_STB) & ~STB_MAV;
    ScpiChannel *channel = ((scpi_user_context_t *)context->user_context)->channel;
    if (channel && channel->isResponsePending()) {
        stb |= STB_MAV;
        // MSS/RQS (bit 6) is the summary of the enabled bits
        if (stb & SCPI_RegGet(context, SCPI_REG_SRE) & ~STB_SRQ) {
            stb |= STB_SRQ;
        }
    }

    SCPI_ResultInt32(context, stb);
    return SCPI_RES_OK;
}

// IEEE488.2 *TST?: 0 if the test passed, 1 if it failed. A failed test
// pushes -330 "Self-test failed" and the errors of the failed tests.
scpi_result_t scpi_cmd_coreTstQ(scpi_t *context) {
    beginTestErrors();
    bool passed = test();
    std::vector<QueuedError> errors = endTestErrors();

    if (!passed) {
        SCPI_ErrorPush(context, SCPI_ERROR_SELF_TEST_FAILED);
    }
    for (auto &error : errors) {
        pushError(context, error.error, error.errorChannel);
    }

    SCPI_ResultInt(context, passed ? 0 : 1);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_coreWai(scpi_t *context) {
    waitForPendingOperations(context);
    return SCPI_RES_OK;
}

} // namespace scpi
} // namespace eez