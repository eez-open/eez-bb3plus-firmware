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

#include <eez/core/debug.h>

#include <eez/gui/gui.h>

#include <eez/fs/fs.h>

#include <scpi/scpi.h>

#include <bb3/assets.h>
#include <bb3/psu/gui/psu.h>

namespace eez {

Assets *g_scriptExternalAssets;

static const int EXTERNAL_ASSETS_ARRAY_SIZE = 32;
static Assets *g_externalAssetsArray[EXTERNAL_ASSETS_ARRAY_SIZE];

void convertV2toV3(Assets *assetsV2, Assets *assetsV3);

Assets *loadExternalAssets(uint8_t *assetsData, uint32_t assetsDataSize, int *err) {
	auto header = (Header *)assetsData;

	uint32_t decompressedSize;
	if (header->tag == HEADER_TAG_COMPRESSED) {
		decompressedSize = header->decompressedSize;
	} else {
		// PROJECT_VERSION_V2
		decompressedSize = header->tag;
	}

// disable warning: offsetof within non-standard-layout type ... is conditionally-supported [-Winvalid-offsetof]
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif

	auto decompressedDataOffset = offsetof(Assets, pages);

 #ifdef __GNUC__
 #pragma GCC diagnostic pop
 #endif

	size_t assetsSize = decompressedDataOffset + decompressedSize;
	Assets *assets = (Assets *)alloc(assetsSize, 301);
	if (!assets) {
		free(assets);

		if (err) {
			*err = SCPI_ERROR_OUT_OF_DEVICE_MEMORY;
		}

		return nullptr;
	}

	assets->external = true;

	auto result = decompressAssetsData(assetsData, assetsDataSize, assets, assetsSize, err);

	if (!result) {
		free(assets);
		return nullptr;
	}

	if (assets->projectMajorVersion == PROJECT_VERSION_V2) {
		static const size_t MAX_SIZE_DIFF_BETWEEN_V2_AND_V3_ASSETS = 32 * 1000;

		auto assetsV3 = (Assets *)alloc(assetsSize + MAX_SIZE_DIFF_BETWEEN_V2_AND_V3_ASSETS, 302);
		if (!assetsV3) {
			free(assets);

			if (err) {
				*err = SCPI_ERROR_OUT_OF_DEVICE_MEMORY;
			}

			return nullptr;
		}

        memset((uint8_t *)assetsV3, 0, assetsSize + MAX_SIZE_DIFF_BETWEEN_V2_AND_V3_ASSETS);

		DebugTrace("V2 size: %d\n", assetsSize);
		convertV2toV3(assets, assetsV3);

		free(assets);
		assets = assetsV3;
	}

	return assets;
}

bool loadScriptExternalAssets(const char *filePath, int *err) {
#if EEZ_OPTION_FS
	if (g_scriptExternalAssets) {
		free(g_scriptExternalAssets);
		g_scriptExternalAssets = nullptr;
	}

    eez::File file;
    if (!file.open(filePath, FILE_OPEN_EXISTING | FILE_READ)) {
        if (err) {
            *err = SCPI_ERROR_FILE_NAME_NOT_FOUND;
        }
        return false;
    }

    uint32_t fileSize = file.size();

    if (fileSize == 0) {
        if (err) {
            *err = SCPI_ERROR_MASS_STORAGE_ERROR;
        }
        return false;
    }

	uint8_t *fileData = (uint8_t *)alloc(((fileSize + 3) / 4) * 4, 202);
    if (!fileData) {
        if (err) {
            *err = SCPI_ERROR_OUT_OF_DEVICE_MEMORY;
        }
        return false;
    }

    uint32_t bytesRead = file.read(fileData, fileSize);
    file.close();

    if (bytesRead != fileSize) {
		free(fileData);
        if (err) {
            *err = SCPI_ERROR_MASS_STORAGE_ERROR;
        }
        return false;
    }

	g_scriptExternalAssets = loadExternalAssets(fileData, fileSize, err);	

	free(fileData);

	return g_scriptExternalAssets != nullptr;
#else
	return false;
#endif
}

void unloadScriptExternalAssets() {
	if (g_scriptExternalAssets) {
		for (int i = 0; i < EXTERNAL_ASSETS_ARRAY_SIZE; i++) {
			if (g_externalAssetsArray[i] == g_scriptExternalAssets) {
				g_externalAssetsArray[i] = nullptr;
				break;
			}
		}

		eez::psu::gui::g_psuAppContext.removeExternalPagesFromTheStack();

		eez::psu::gui::g_focusCursor = eez::gui::WidgetCursor();
	}
}

int getExternalAssetsPageId(Assets *assets, int pageId) {
	int i;

	for (i = 0; i < EXTERNAL_ASSETS_ARRAY_SIZE; i++) {
		if (g_externalAssetsArray[i] == assets) {
			break;
		}
	}

	if (i == EXTERNAL_ASSETS_ARRAY_SIZE) {
		for (i = 0; i < EXTERNAL_ASSETS_ARRAY_SIZE; i++) {
			if (g_externalAssetsArray[i] == nullptr) {
				g_externalAssetsArray[i] = assets;
				break;
			}
		}
	}

	if (i == EXTERNAL_ASSETS_ARRAY_SIZE) {
		// too many external assets in memory
		return EEZ_PAGE_ID_NONE;
	}

	int pageIndex = pageId - 1;
	if (!(pageIndex < (int)assets->pages.count && assets->pages[pageIndex])) {
		// page not defined for the pageId in external assets
		return EEZ_PAGE_ID_NONE;
	}

	// combine assets index with the pageId
	return -(((i + 1) << 16) | pageId);
}

int resolveExternalPageHook(int pageId, Assets **assets) {
	assert(pageId < 0);

	int temp = -pageId;
	unsigned externalAssetsArrayIndex = temp >> 16;
	unsigned externalPageId = temp & 0xFFFF;

	if (externalAssetsArrayIndex > 0) {
		externalAssetsArrayIndex--;
		if (externalAssetsArrayIndex < EXTERNAL_ASSETS_ARRAY_SIZE && g_externalAssetsArray[externalAssetsArrayIndex] != nullptr) {
			*assets = g_externalAssetsArray[externalAssetsArrayIndex];

			int pageIndex = externalPageId - 1;
			if (pageIndex < (int)(*assets)->pages.count) {
				PageAsset *page = (*assets)->pages[pageIndex];
				if (page) {
					return externalPageId;
				}
				// page not defined for the pageId in external assets
			}
		}
	} else if (*assets != nullptr && *assets != g_mainAssets) {
		return externalPageId;
	}

	// unresolved
	*assets = nullptr;
	return EEZ_PAGE_ID_NONE;
}

} // namespace eez
