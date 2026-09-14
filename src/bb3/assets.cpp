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

#include <eez/flow/private.h>
#include <eez/conf-internal.h>

#include <assert.h>


#include <eez/gui/gui.h>

#include <eez/fs/fs.h>

#include <scpi/scpi.h>

#include <bb3/assets.h>
#include <bb3/gui/app_context.h>
#include <bb3/libs/lzma/lzma_decode.h>

namespace eez {

// Compression of the assets data in the compressed assets header (Header::reserved),
// EEZ Studio compresses the module assets with LZMA, everything else with LZ4.
static const uint8_t ASSETS_COMPRESSION_LZMA = 1;

Assets *g_scriptExternalAssets;

static const int EXTERNAL_ASSETS_ARRAY_SIZE = 32;
static Assets *g_externalAssetsArray[EXTERNAL_ASSETS_ARRAY_SIZE];

Assets *loadExternalAssets(uint8_t *assetsData, uint32_t assetsDataSize, int *err) {
	auto header = (Header *)assetsData;

	uint32_t decompressedSize = header->decompressedSize;

// disable warning: offsetof within non-standard-layout type ... is conditionally-supported [-Winvalid-offsetof]
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif

	auto decompressedDataOffset = offsetof(Assets, pages);
	auto settingsOffset = offsetof(Assets, settings);

 #ifdef __GNUC__
 #pragma GCC diagnostic pop
 #endif

	size_t assetsSize = decompressedDataOffset + decompressedSize;
	// the second argument of alloc is the id of the allocation in the
	// allocation dump (eez/core/alloc.h)
	Assets *assets = (Assets *)alloc(assetsSize, 301);
	if (!assets) {
		if (err) {
			*err = SCPI_ERROR_OUT_OF_DEVICE_MEMORY;
		}

		return nullptr;
	}

	assets->external = true;

	bool result;
	if (header->reserved == ASSETS_COMPRESSION_LZMA) {
		assets->projectMajorVersion = header->projectMajorVersion;
		assets->projectMinorVersion = header->projectMinorVersion;
		assets->assetsType = header->assetsType;

		// decompressed data starts at the settings, like in decompressAssetsData
		result = assetsDataSize > sizeof(Header) && lzmaDecode(
			(uint8_t *)assets + settingsOffset, decompressedSize,
			assetsData + sizeof(Header), assetsDataSize - sizeof(Header)
		);

		if (!result && err) {
			*err = SCPI_ERROR_INVALID_BLOCK_DATA;
		}
	} else {
		result = decompressAssetsData(assetsData, assetsDataSize, assets, (uint32_t)assetsSize, err);
	}

	if (!result) {
		free(assets);
		return nullptr;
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

    uint32_t fileSize = (uint32_t)file.size();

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

    uint32_t bytesRead = (uint32_t)file.read(fileData, fileSize);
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

		eez::gui::g_deviceAppContext.removeExternalPagesFromTheStack();

		eez::gui::g_focusCursor = eez::gui::WidgetCursor();

		// flow::stop deletes the flow states of the assets in the next flow
		// tick: while one is left, the assets are freed by the next
		// loadScriptExternalAssets
		bool isUsed = false;
		for (auto flowState = flow::g_firstFlowState; flowState; flowState = flowState->nextSibling) {
			if (flowState->assets == g_scriptExternalAssets) {
				isUsed = true;
				break;
			}
		}
		if (!isUsed) {
			free(g_scriptExternalAssets);
			g_scriptExternalAssets = nullptr;
		}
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
