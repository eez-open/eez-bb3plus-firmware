/*
 * eez-framework
 *
 * MIT License
 * Copyright 2024 Envox d.o.o.
 * Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
 * The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
 * THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */

#pragma once

#include <stdint.h>

#include <eez/gui/image.h>

// The largest image: the BB3+ display (DISPLAY_WIDTH and DISPLAY_HEIGHT of the
// simulator are the size of its window).
static const uint32_t IMAGE_MAX_WIDTH = 800;
static const uint32_t IMAGE_MAX_HEIGHT = 480;

// The pixels of the decoded image (bitmapDecode, jpegDecode), 24 bits per
// pixel: one image at a time, the pixels of the image decoded before are
// overwritten. jpegDecode also reads the file into it.
static const uint32_t IMAGE_DECODE_BUFFER_SIZE = 3 * 512 * 1024;
extern uint8_t IMAGE_DECODE_BUFFER[IMAGE_DECODE_BUFFER_SIZE];

enum ImageDecodeResult {
    IMAGE_DECODE_OK,
    IMAGE_DECODE_ERR_FILE_NOT_FOUND,
    IMAGE_DECODE_ERR_FILE_READ,
    IMAGE_DECODE_ERR_NOT_ENOUGH_MEMORY,
    IMAGE_DECODE_ERR_DECODE,
    IMAGE_DECODE_ERR_IMAGE_SIZE_UNSUPPORTED
};

ImageDecodeResult imageDecode(const char* filePath, eez::Image* image);
