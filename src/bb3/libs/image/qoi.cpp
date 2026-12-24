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

// The encoder of the QOI specification 1.0. Every pixel has the alpha 255
// (3 channels), so QOI_OP_RGBA is never needed.

#include <string.h>

#include <bb3/libs/image/qoi.h>

static const uint8_t QOI_OP_INDEX = 0x00;
static const uint8_t QOI_OP_DIFF = 0x40;
static const uint8_t QOI_OP_LUMA = 0x80;
static const uint8_t QOI_OP_RUN = 0xC0;
static const uint8_t QOI_OP_RGB = 0xFE;

// the longest run of a QOI_OP_RUN
static const int QOI_MAX_RUN = 62;

static const uint8_t QOI_END_MARKER[8] = { 0, 0, 0, 0, 0, 0, 0, 1 };

static void putU32BigEndian(std::string &out, uint32_t value) {
    out += (char)(value >> 24);
    out += (char)(value >> 16);
    out += (char)(value >> 8);
    out += (char)value;
}

// the position of a pixel (alpha 255) in the array of the seen pixels
static inline int indexPosition(uint8_t r, uint8_t g, uint8_t b) {
    return (r * 3 + g * 5 + b * 7 + 255 * 11) % 64;
}

void qoiEncodeRgb(const uint32_t *pixels, int stride, int width, int height, std::string &out) {
    out += "qoif";
    putU32BigEndian(out, (uint32_t)width);
    putU32BigEndian(out, (uint32_t)height);
    out += (char)3; // channels
    out += (char)0; // colorspace: sRGB with linear alpha

    // the seen pixels as R, G, B, valid (the initial pixels of QOI have the
    // alpha 0, so no pixel of the image matches them)
    uint8_t index[64][4];
    memset(index, 0, sizeof(index));

    uint8_t prevR = 0;
    uint8_t prevG = 0;
    uint8_t prevB = 0;
    int run = 0;

    for (int y = 0; y < height; y++) {
        const uint8_t *pixel = (const uint8_t *)(pixels + (size_t)y * stride);
        for (int x = 0; x < width; x++, pixel += 4) {
            uint8_t r = pixel[0];
            uint8_t g = pixel[1];
            uint8_t b = pixel[2];
            bool last = y == height - 1 && x == width - 1;

            if (r == prevR && g == prevG && b == prevB) {
                run++;
                if (run == QOI_MAX_RUN || last) {
                    out += (char)(QOI_OP_RUN | (run - 1));
                    run = 0;
                }
                continue;
            }

            if (run > 0) {
                out += (char)(QOI_OP_RUN | (run - 1));
                run = 0;
            }

            int position = indexPosition(r, g, b);
            uint8_t *seen = index[position];
            if (seen[3] && seen[0] == r && seen[1] == g && seen[2] == b) {
                out += (char)(QOI_OP_INDEX | position);
            } else {
                seen[0] = r;
                seen[1] = g;
                seen[2] = b;
                seen[3] = 1;

                // the differences wrap around (0 - 1 is 255)
                int8_t dr = (int8_t)(uint8_t)(r - prevR);
                int8_t dg = (int8_t)(uint8_t)(g - prevG);
                int8_t db = (int8_t)(uint8_t)(b - prevB);
                int drDg = dr - dg;
                int dbDg = db - dg;

                if (dr >= -2 && dr <= 1 && dg >= -2 && dg <= 1 && db >= -2 && db <= 1) {
                    out += (char)(QOI_OP_DIFF | (dr + 2) << 4 | (dg + 2) << 2 | (db + 2));
                } else if (dg >= -32 && dg <= 31 && drDg >= -8 && drDg <= 7 && dbDg >= -8 && dbDg <= 7) {
                    out += (char)(QOI_OP_LUMA | (dg + 32));
                    out += (char)((drDg + 8) << 4 | (dbDg + 8));
                } else {
                    out += (char)QOI_OP_RGB;
                    out += (char)r;
                    out += (char)g;
                    out += (char)b;
                }
            }

            prevR = r;
            prevG = g;
            prevB = b;
        }
    }

    out.append((const char *)QOI_END_MARKER, sizeof(QOI_END_MARKER));
}

bool qoiDecode(const uint8_t *data, size_t size, std::vector<uint32_t> &pixels, int &width, int &height) {
    static const size_t HEADER_SIZE = 14;
    static const uint32_t MAX_SIZE = 8192;
    if (size < HEADER_SIZE || memcmp(data, "qoif", 4) != 0) {
        return false;
    }
    auto readU32 = [data](size_t i) {
        return ((uint32_t)data[i] << 24) | ((uint32_t)data[i + 1] << 16) | ((uint32_t)data[i + 2] << 8) | data[i + 3];
    };
    uint32_t w = readU32(4);
    uint32_t h = readU32(8);
    if (w == 0 || h == 0 || w > MAX_SIZE || h > MAX_SIZE) {
        return false;
    }
    width = (int)w;
    height = (int)h;
    pixels.resize((size_t)w * h);

    uint8_t index[64][4] = {};
    uint8_t pixel[4] = { 0, 0, 0, 255 };
    int run = 0;
    size_t p = HEADER_SIZE;
    for (uint32_t &out : pixels) {
        if (run > 0) {
            run--;
        } else {
            // the longest chunk is 5 bytes, the 8 bytes of the end marker follow
            if (p + 5 > size) {
                return false;
            }
            uint8_t b = data[p++];
            if (b == 0xFE || b == 0xFF) {
                int numChannels = b == 0xFE ? 3 : 4;
                memcpy(pixel, data + p, numChannels);
                p += numChannels;
            } else if ((b & 0xC0) == 0x00) {
                memcpy(pixel, index[b], 4);
            } else if ((b & 0xC0) == 0x40) {
                pixel[0] += ((b >> 4) & 3) - 2;
                pixel[1] += ((b >> 2) & 3) - 2;
                pixel[2] += (b & 3) - 2;
            } else if ((b & 0xC0) == 0x80) {
                uint8_t b2 = data[p++];
                int dg = (b & 0x3F) - 32;
                pixel[0] += dg - 8 + (b2 >> 4);
                pixel[1] += dg;
                pixel[2] += dg - 8 + (b2 & 0x0F);
            } else {
                run = b & 0x3F;
            }
            memcpy(index[(pixel[0] * 3 + pixel[1] * 5 + pixel[2] * 7 + pixel[3] * 11) % 64], pixel, 4);
        }
        memcpy(&out, pixel, 4);
    }
    return true;
}
