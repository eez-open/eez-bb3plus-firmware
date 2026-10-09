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

// nanojpeg.c is compiled on its own (with malloc and free), here only its
// declarations
#define _NJ_INCLUDE_HEADER_ONLY
extern "C" {
#include "nanojpeg.c"
}

ImageDecodeResult jpegDecode(const char *filePath, eez::Image *image) {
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

    uint32_t bytesRead = file.read(IMAGE_DECODE_BUFFER, fileSize);
    file.close();

    if (bytesRead != fileSize) {
        return IMAGE_DECODE_ERR_FILE_READ;
    }

    ImageDecodeResult result = IMAGE_DECODE_OK;

    if (njDecode(IMAGE_DECODE_BUFFER, fileSize) != NJ_OK) {
        result = IMAGE_DECODE_ERR_DECODE;
    } else if ((uint32_t)njGetWidth() > IMAGE_MAX_WIDTH || (uint32_t)njGetHeight() > IMAGE_MAX_HEIGHT) {
        result = IMAGE_DECODE_ERR_IMAGE_SIZE_UNSUPPORTED;
    } else {
        // the file isn't needed any more, the pixels (RGB) take its place
        const uint8_t *src = njGetImage();
        if (njIsColor()) {
            memcpy(IMAGE_DECODE_BUFFER, src, njGetImageSize());
        } else {
            uint8_t *dst = IMAGE_DECODE_BUFFER;
            for (int i = 0, n = njGetImageSize(); i < n; i++) {
                *dst++ = src[i];
                *dst++ = src[i];
                *dst++ = src[i];
            }
        }

        image->width = njGetWidth();
        image->height = njGetHeight();
        image->bpp = 24;
        image->lineOffset = 0;
        image->pixels = IMAGE_DECODE_BUFFER;
    }

    // frees the decoder memory
    njDone();

    return result;
}
