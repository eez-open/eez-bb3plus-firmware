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
