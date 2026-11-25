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

#include <eez/gui/gui.h>

#include <bb3/firmware.h>
#include <bb3/scpi/scpi.h>

#include <bb3/scripting/scripting.h>
#include <bb3/scripting/profile_parameters.h>
#include <bb3/storage/storage.h>

using namespace eez::scripting;

namespace eez {
namespace scpi {

scpi_result_t scpi_cmd_scriptRun(scpi_t *context) {
	char scriptFilePath[MAX_PATH_LENGTH + 1];
	if (!getFilePath(context, scriptFilePath, false)) {
		return SCPI_RES_ERR;
	}

	int err;
	if (!startScript(scriptFilePath, &err)) {
		SCPI_ErrorPush(context, err);
		return SCPI_RES_ERR;
	}
	
	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_scriptRunQ(scpi_t *context) {
	// an empty string when no script runs
	char scriptPath[MAX_PATH_LENGTH + 1];
	getScriptPath(scriptPath, sizeof(scriptPath));
	SCPI_ResultText(context, scriptPath);
	return SCPI_RES_OK;
}


scpi_result_t scpi_cmd_scriptStop(scpi_t *context) {
	int err;

	if (!stopScript(&err)) {
		SCPI_ErrorPush(context, err);
		return SCPI_RES_ERR;
	}

    return SCPI_RES_OK;
}

// The running script lets the user hide its GUI or not: OFF keeps the GUI
// shown, the front panel buttons only tell the user why. ON when a script
// starts.
scpi_result_t scpi_cmd_scriptBackground(scpi_t *context) {
	bool allowed;
	if (!SCPI_ParamBool(context, &allowed, TRUE)) {
		return SCPI_RES_ERR;
	}

	if (isIdle()) {
		SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
		return SCPI_RES_ERR;
	}

	g_backgroundAllowed = allowed;

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_scriptBackgroundQ(scpi_t *context) {
	SCPI_ResultBool(context, g_backgroundAllowed);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_scriptRecall(scpi_t *context) {
	char scriptFilePath[MAX_PATH_LENGTH + 1];
	if (!getFilePath(context, scriptFilePath, false)) {
		return SCPI_RES_ERR;
	}

    int err;
    if (!storage::exists(scriptFilePath, &err)) {
        SCPI_ErrorPush(context, err);
        return SCPI_RES_ERR;
    }

	stringCopy(g_scriptingParameters.autoStartScript, sizeof(g_scriptingParameters.autoStartScript), scriptFilePath);
	
	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_scriptRecallQ(scpi_t *context) {
	SCPI_ResultText(context, g_scriptingParameters.autoStartScript);
    
	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_scriptRecallClear(scpi_t *context) {
	g_scriptingParameters.autoStartScript[0] = 0;
	
	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_scriptRecallConfirmation(scpi_t *context) {
	bool enable;
	if (!SCPI_ParamBool(context, &enable, TRUE)) {
		return SCPI_RES_ERR;
	}

	g_scriptingParameters.options.autoStartConfirmation = enable;

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_scriptRecallConfirmationQ(scpi_t *context) {
	SCPI_ResultBool(context, g_scriptingParameters.options.autoStartConfirmation);

	return SCPI_RES_OK;
}

} // scpi
} // eez
