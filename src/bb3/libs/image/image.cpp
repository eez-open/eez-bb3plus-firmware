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

#include <eez/core/util.h>

#include <bb3/libs/image/image.h>
#include <bb3/libs/image/bitmap.h>
#include <bb3/libs/image/jpeg.h>

alignas(8) uint8_t IMAGE_DECODE_BUFFER[IMAGE_DECODE_BUFFER_SIZE];

ImageDecodeResult imageDecode(const char *filePath, eez::Image *image) {
    if (eez::endsWithNoCase(filePath, ".bmp")) {
        return bitmapDecode(filePath, image);
    }
    return jpegDecode(filePath, image);
}