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

#include <eez/core/assets.h>

namespace eez {

extern Assets *g_scriptExternalAssets;

Assets *loadExternalAssets(uint8_t *assetsData, uint32_t assetsDataSize, int *err);

// Loads the script assets (any thread). The assets loaded before are retired.
bool loadScriptExternalAssets(const char *filePath, int *err);
// GUI thread: removes the pages of the script assets and retires them.
void unloadScriptExternalAssets();
// GUI thread: frees the retired script assets that no flow state uses (after
// the flow tick).
void freeRetiredScriptAssets();
// Any thread: external assets that are no longer used (the GUI of a script
// closed), freed by freeRetiredScriptAssets after their pages are off the
// page stack.
void retireExternalAssets(Assets *assets);

// GUI thread: a flow state of the assets exists (also deleted at the next
// flow tick)
bool isAssetsUsedByFlowState(Assets *assets);
// GUI thread: the external assets are no longer used for the pages (their
// page ids resolve to none), e.g. the old assets of a reloaded module. The
// pages of the assets have to be off the page stack first.
void forgetExternalAssets(Assets *assets);

int getExternalAssetsPageId(Assets *assets, int pageId);
int resolveExternalPageHook(int pageId, Assets **assets);

} // namespace eez
