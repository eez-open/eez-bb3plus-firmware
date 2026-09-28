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

#include <stdlib.h>
#include <stdint.h>
#include <memory.h>
#include <assert.h>

#include "toojpeg.h"

#include <bb3/system.h>
#include <bb3/debug_log.h>
#include <eez/core/util.h>
#include <bb3/storage/file.h>

#include <bb3/libs/image/jpeg.h>

// the JPEG of a screenshot (jpegEncode)
static const uint32_t SCREENSHOT_JPEG_BUFFER_SIZE = 256 * 1024;
static uint8_t g_screenshotJpegBuffer[SCREENSHOT_JPEG_BUFFER_SIZE];

static size_t g_imageDataSize;
static bool g_imageDataOverflow;

void WRITE_ONE_BYTE(unsigned char byte) {
	if (g_imageDataSize < SCREENSHOT_JPEG_BUFFER_SIZE) {
		g_screenshotJpegBuffer[g_imageDataSize++] = byte;
	} else {
		g_imageDataOverflow = true;
	}
}

// returns 0 on success, 1 if the image doesn't fit in g_screenshotJpegBuffer
int jpegEncode(const uint8_t *screenshotPixels, int width, int height, unsigned char **imageData, size_t *imageDataSize) {
	g_imageDataSize = 0;
	g_imageDataOverflow = false;
	TooJpeg::writeJpeg(WRITE_ONE_BYTE, screenshotPixels, width, height);
	if (g_imageDataOverflow) {
		return 1;
	}
    *imageData = g_screenshotJpegBuffer;
    *imageDataSize = g_imageDataSize;
    return 0;
}

uint8_t *g_fileData;

#if defined(EEZ_PLATFORM_CM5_RASPI)
#define _NJ_INCLUDE_HEADER_ONLY
extern "C" {
#include "nanojpeg.c"
}
#elif !defined(EEZ_PLATFORM_SIMULATOR)
#define NJ_USE_LIBC 0
#define NJ_USE_WIN32 0
extern "C" {
#include "nanojpeg.c"
}
#endif

uint8_t *g_decodeDynamicMemory;

extern "C" void* njAllocMem(int size) {
    if (g_decodeDynamicMemory + size > g_fileData) {
        return nullptr;
    }
    auto temp = g_decodeDynamicMemory;
    g_decodeDynamicMemory += size;

    // DebugLog(eez::debug_log::LEVEL_BASIC, "jpeg", "alloc %d %p", size, temp);

    return temp;
}

extern "C" void njFreeMem(void* block) {
    // DebugLog(eez::debug_log::LEVEL_BASIC, "jpeg", "free %p", block);
}

extern "C" void njFillMem(void* block, unsigned char byte, int size) {
    memset(block, byte, size);
}

extern "C" void njCopyMem(void* dest, const void* src, int size) {
    memcpy(dest, src, size);
}

ImageDecodeResult jpegDecode(const char *filePath, eez::Image *image) {
#if defined(EEZ_PLATFORM_CM5_RASPI)
    eez::storage::File file;
    if (!file.open(filePath, eez::storage::File::MODE_READ)) {
        return IMAGE_DECODE_ERR_FILE_NOT_FOUND;
    }

    uint32_t fileSize = file.size();

    if (fileSize == 0) {
        file.close();
        return IMAGE_DECODE_ERR_FILE_READ;
    }

    if (fileSize > IMAGE_DECODE_BUFFER_SIZE) {
        file.close();
        return IMAGE_DECODE_ERR_NOT_ENOUGH_MEMORY;
    }    

    g_fileData = IMAGE_DECODE_BUFFER + IMAGE_DECODE_BUFFER_SIZE - ((fileSize + 3) / 4) * 4;
    uint32_t bytesRead = file.read(g_fileData, fileSize);
    file.close();

    if (bytesRead != fileSize) {
        return IMAGE_DECODE_ERR_FILE_READ;
    }

    g_decodeDynamicMemory = IMAGE_DECODE_BUFFER;

    njInit();

    if (njDecode(g_fileData, fileSize) != NJ_OK) {
        return IMAGE_DECODE_ERR_DECODE;
    }

    if (njGetWidth() > DISPLAY_WIDTH || njGetHeight() > DISPLAY_HEIGHT || !njIsColor() ||
        njGetImageSize() > DISPLAY_WIDTH * DISPLAY_HEIGHT * 3) {
        return IMAGE_DECODE_ERR_IMAGE_SIZE_UNSUPPORTED;
    }

    image->width = njGetWidth();
    image->height = njGetHeight();
    image->bpp = 24;
    image->lineOffset = 0;
    image->pixels = njGetImage();

    return IMAGE_DECODE_OK;

#else
    return IMAGE_DECODE_ERR_DECODE;
#endif
}
