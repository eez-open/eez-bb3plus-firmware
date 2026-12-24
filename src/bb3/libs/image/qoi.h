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

// QOI, the Quite OK Image format (https://qoiformat.org): lossless, fast and
// simple, good for the flat colors of the GUI.

#pragma once

#include <stdint.h>

#include <string>
#include <vector>

// Appends the QOI image (the header, the chunks and the end marker) of width x
// height pixels with 3 channels (RGB, colorspace sRGB) to out. A pixel of
// pixels is 4 bytes, R, G, B and one that is not used; a row is stride
// pixels.
void qoiEncodeRgb(const uint32_t *pixels, int stride, int width, int height, std::string &out);

// Decodes a QOI image to pixels of 4 bytes, R, G, B and A (255 in an image with 3
// channels), without space between the rows. False if it is not valid.
bool qoiDecode(const uint8_t *data, size_t size, std::vector<uint32_t> &pixels, int &width, int &height);
