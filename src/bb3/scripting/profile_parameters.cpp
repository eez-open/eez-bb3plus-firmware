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

#include <bb3/gui/app_context.h>

#include <bb3/scripting/scripting.h>
#include <bb3/scripting/flow.h>
#include <bb3/scripting/internal.h>
#include <bb3/scripting/scpi_context.h>
#include <bb3/scripting/thread.h>

#include <eez/flow/flow.h>

namespace eez {
namespace scripting {

eez::profile::ScriptingParameters g_scriptingParameters = { "", 1 };
uint32_t g_scriptParametersVersion;

void resetSettings() {
	g_scriptingParameters.autoStartScript[0] = 0;
    g_scriptingParameters.options.autoStartConfirmation = 1;
	g_scriptParametersVersion++;
}

void resetProfileParameters(profile::Parameters &profileParams) {
    profileParams.scriptingParameters.autoStartScript[0] = 0;
    profileParams.scriptingParameters.options.autoStartConfirmation = 1;
}

void getProfileParameters(profile::Parameters &profileParams) {
    memcpy(&profileParams.scriptingParameters, &g_scriptingParameters, sizeof(profileParams.scriptingParameters));
}

void setProfileParameters(const profile::Parameters &profileParams) {
    memcpy(&g_scriptingParameters, &profileParams.scriptingParameters, sizeof(g_scriptingParameters));
}

bool writeProfileProperties(profile::WriteContext &ctx, const profile::Parameters &profileParams) {
	ctx.group("scripting");
	WRITE_PROPERTY("autoStartConfirmation", profileParams.scriptingParameters.options.autoStartConfirmation);
	WRITE_PROPERTY("autoStartScript", profileParams.scriptingParameters.autoStartScript);
	return true;
}

bool readProfileProperties(profile::ReadContext &ctx, profile::Parameters &profileParams) {
	if (ctx.matchGroup("scripting")) {
		READ_FLAG("autoStartConfirmation", profileParams.scriptingParameters.options.autoStartConfirmation);
		READ_STRING_PROPERTY("autoStartScript", profileParams.scriptingParameters.autoStartScript, sizeof(profileParams.scriptingParameters.autoStartScript));
	}
	return false;
}


} // scripting
} // eez
