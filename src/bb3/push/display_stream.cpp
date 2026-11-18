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

// The GUI thread copies the frame into g_frame when it changed, under
// g_frameMutex, only while a connection has the display subscription. The push
// thread copies it out (the GUI thread waits only for that copy), compares it
// with the image of a client in tiles and sends the rectangles of the tiles
// that changed, as QOI images or raw pixels, the shorter.

#include <eez/conf-internal.h>

#include <string.h>

#include <atomic>
#include <mutex>

#include <eez/core/util.h>
#include <eez/gui/gui.h>

#include <bb3/gui/app_context.h>
#include <bb3/libs/image/qoi.h>
#include <bb3/push/display_stream.h>
#include <bb3/push/push_protocol.h>

namespace eez {
namespace push {

static_assert(DISPLAY_BPP == 32, "the frames are RGBA, 4 bytes per pixel");

// the frames are compared in tiles of TILE_SIZE x TILE_SIZE pixels
static const int TILE_SIZE = 16;

// the connections with the display subscription
static std::atomic<int> g_numSubscribers;
// a new subscription: the next frame is copied also if it didn't change
static std::atomic<bool> g_frameRequested;

// the newest frame of the display, empty: none
static std::mutex g_frameMutex;
static std::vector<uint32_t> g_frame;
static int g_frameWidth;
static int g_frameHeight;
static uint32_t g_frameNumber;
static uint8_t g_frameFlags;

// GUI thread: the flags of the frame copied last
static uint8_t g_copiedFlags;

// push thread: the newest frame, copied out of g_frameMutex
static std::vector<uint32_t> g_newest;

////////////////////////////////////////////////////////////////////////////////
// GUI thread

void onDisplayFrame(VideoBuffer frame, bool changed) {
    if (g_numSubscribers == 0) {
        return;
    }

    bool requested = g_frameRequested.exchange(false);
    uint8_t flags = gui::display::isOn() ? DISPLAY_FLAG_ON : 0;
    if (!changed && !requested && flags == g_copiedFlags) {
        return;
    }
    g_copiedFlags = flags;

    // the display is the rectangle of the device app context, in the
    // simulator a part of the window
    const gui::Rect &rect = gui::g_deviceAppContext.rect;
    int x1 = MAX(rect.x, 0);
    int y1 = MAX(rect.y, 0);
    int width = MAX(MIN(rect.x + rect.w, (int)DISPLAY_WIDTH) - x1, 0);
    int height = MAX(MIN(rect.y + rect.h, (int)DISPLAY_HEIGHT) - y1, 0);

    std::lock_guard<std::mutex> lock(g_frameMutex);
    // the last subscription ended after the check above
    if (g_numSubscribers == 0) {
        return;
    }
    g_frame.resize((size_t)width * height);
    for (int y = 0; y < height; y++) {
        memcpy(g_frame.data() + (size_t)y * width, frame + (size_t)(y1 + y) * DISPLAY_WIDTH + x1, width * sizeof(uint32_t));
    }
    g_frameWidth = width;
    g_frameHeight = height;
    g_frameNumber++;
    g_frameFlags = flags;
}

////////////////////////////////////////////////////////////////////////////////

void setDisplaySubscribers(int numSubscribers, bool newSubscriber) {
    g_numSubscribers = numSubscribers;
    if (numSubscribers == 0) {
        // a new subscription never gets an old frame
        std::lock_guard<std::mutex> lock(g_frameMutex);
        std::vector<uint32_t>().swap(g_frame);
    } else if (newSubscriber) {
        g_frameRequested = true;
    }
}

int getDisplaySubscribers() {
    return g_numSubscribers;
}

////////////////////////////////////////////////////////////////////////////////
// Push thread

static void putU16(std::string &data, uint16_t value) {
    data += (char)(value & 0xFF);
    data += (char)(value >> 8);
}

static void putU32(std::string &data, uint32_t value) {
    for (int i = 0; i < 4; i++) {
        data += (char)((value >> (8 * i)) & 0xFF);
    }
}

static void setU32(std::string &data, size_t offset, uint32_t value) {
    for (int i = 0; i < 4; i++) {
        data[offset + i] = (char)((value >> (8 * i)) & 0xFF);
    }
}

// DISPLAY_ENCODING_RAW of w x h pixels, a row is stride pixels
static void appendRaw(const uint32_t *pixels, int stride, int w, int h, std::string &out) {
    size_t offset = out.size();
    out.resize(offset + (size_t)w * h * 3);
    uint8_t *dst = (uint8_t *)&out[offset];
    for (int row = 0; row < h; row++) {
        // the bytes of a pixel are R, G, B, A
        const uint8_t *pixel = (const uint8_t *)(pixels + (size_t)row * stride);
        for (int i = 0; i < w; i++, pixel += 4) {
            *dst++ = pixel[0];
            *dst++ = pixel[1];
            *dst++ = pixel[2];
        }
    }
}

// tiles x1 to x2 - 1 and y1 to y2 - 1
struct TileRect {
    int x1;
    int y1;
    int x2;
    int y2;
};

// whether the tile differs in the two images of width x height pixels
static bool isTileChanged(const uint32_t *a, const uint32_t *b, int width, int height, int tx, int ty) {
    int x = tx * TILE_SIZE;
    int w = MIN(TILE_SIZE, width - x);
    int y2 = MIN((ty + 1) * TILE_SIZE, height);
    for (int y = ty * TILE_SIZE; y < y2; y++) {
        size_t offset = (size_t)y * width + x;
        if (memcmp(a + offset, b + offset, w * sizeof(uint32_t)) != 0) {
            return true;
        }
    }
    return false;
}

// The tiles that differ (all: every tile) as rectangles: the runs of changed
// tiles in a tile row; a run with the same columns as a rectangle that ends in
// the tile row above extends that rectangle.
static void findChangedTiles(const uint32_t *newest, const uint32_t *image, int width, int height, bool all,
                             std::vector<TileRect> &rects) {
    int tilesX = (width + TILE_SIZE - 1) / TILE_SIZE;
    int tilesY = (height + TILE_SIZE - 1) / TILE_SIZE;

    // the rectangles that end in the tile row above and in this one
    std::vector<size_t> above;
    std::vector<size_t> current;

    for (int ty = 0; ty < tilesY; ty++) {
        current.clear();
        int tx = 0;
        while (tx < tilesX) {
            if (!all && !isTileChanged(newest, image, width, height, tx, ty)) {
                tx++;
                continue;
            }
            int start = tx++;
            while (tx < tilesX && (all || isTileChanged(newest, image, width, height, tx, ty))) {
                tx++;
            }

            size_t index = rects.size();
            for (size_t i : above) {
                if (rects[i].x1 == start && rects[i].x2 == tx) {
                    index = i;
                    break;
                }
            }
            if (index < rects.size()) {
                rects[index].y2 = ty + 1;
            } else {
                rects.push_back({ start, ty, tx, ty + 1 });
            }
            current.push_back(index);
        }
        above.swap(current);
    }
}

void DisplayStream::reset() {
    std::vector<uint32_t>().swap(m_image);
    m_width = 0;
    m_height = 0;
    m_frameNumber = 0;
    m_flags = 0;
}

bool DisplayStream::makeFrame(std::string &payload) {
    int width;
    int height;
    uint32_t frameNumber;
    uint8_t flags;
    {
        std::lock_guard<std::mutex> lock(g_frameMutex);
        if (g_frame.empty() || g_frameNumber == m_frameNumber) {
            return false;
        }
        g_newest = g_frame;
        width = g_frameWidth;
        height = g_frameHeight;
        frameNumber = g_frameNumber;
        flags = g_frameFlags;
    }
    m_frameNumber = frameNumber;

    // all of the display in the first frame and when its size changed
    bool all = m_image.empty() || width != m_width || height != m_height;
    if (all) {
        m_image.resize(g_newest.size());
        m_width = width;
        m_height = height;
    }

    std::vector<TileRect> rects;
    findChangedTiles(g_newest.data(), m_image.data(), width, height, all, rects);
    if (rects.empty() && flags == m_flags) {
        return false;
    }
    m_flags = flags;

    payload.clear();
    putU16(payload, (uint16_t)width);
    putU16(payload, (uint16_t)height);
    putU32(payload, frameNumber);
    payload += (char)flags;
    putU16(payload, (uint16_t)rects.size());

    for (const TileRect &rect : rects) {
        int x = rect.x1 * TILE_SIZE;
        int y = rect.y1 * TILE_SIZE;
        int w = MIN(rect.x2 * TILE_SIZE, width) - x;
        int h = MIN(rect.y2 * TILE_SIZE, height) - y;
        const uint32_t *pixels = g_newest.data() + (size_t)y * width + x;

        putU16(payload, (uint16_t)x);
        putU16(payload, (uint16_t)y);
        putU16(payload, (uint16_t)w);
        putU16(payload, (uint16_t)h);
        size_t encodingOffset = payload.size();
        payload += (char)DISPLAY_ENCODING_QOI;
        putU32(payload, 0);

        // QOI, or raw if that is not longer
        size_t dataOffset = payload.size();
        qoiEncodeRgb(pixels, width, w, h, payload);
        size_t size = payload.size() - dataOffset;
        size_t rawSize = (size_t)w * h * 3;
        if (size >= rawSize) {
            payload.resize(dataOffset);
            appendRaw(pixels, width, w, h, payload);
            payload[encodingOffset] = (char)DISPLAY_ENCODING_RAW;
            size = rawSize;
        }
        setU32(payload, encodingOffset + 1, (uint32_t)size);

        for (int row = 0; row < h; row++) {
            memcpy(m_image.data() + (size_t)(y + row) * width + x, pixels + (size_t)row * width, w * sizeof(uint32_t));
        }
    }

    return true;
}

} // namespace push
} // namespace eez
