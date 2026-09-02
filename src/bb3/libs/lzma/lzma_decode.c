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

#include <stdlib.h>

#include "LzmaDec.h"
#include "lzma_decode.h"

static void *lzmaAlloc(ISzAllocPtr p, size_t size) {
    (void)p;
    return malloc(size);
}

static void lzmaFree(ISzAllocPtr p, void *address) {
    (void)p;
    free(address);
}

static const ISzAlloc g_lzmaAlloc = { lzmaAlloc, lzmaFree };

int lzmaDecode(uint8_t *dst, size_t dstSize, const uint8_t *src, size_t srcSize) {
    if (srcSize < LZMA_PROPS_SIZE) {
        return 0;
    }

    SizeT destLen = dstSize;
    SizeT srcLen = srcSize - LZMA_PROPS_SIZE;
    ELzmaStatus status;

    SRes res = LzmaDecode(dst, &destLen, src + LZMA_PROPS_SIZE, &srcLen,
        src, LZMA_PROPS_SIZE, LZMA_FINISH_END, &status, &g_lzmaAlloc);

    return res == SZ_OK && destLen == dstSize;
}
