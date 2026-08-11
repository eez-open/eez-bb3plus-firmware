#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Decodes the data compressed by EEZ Studio: LZMA properties (5 bytes)
// followed by the LZMA stream, the end marker is optional.
// Returns 1 if exactly dstSize bytes are decoded, otherwise 0.
int lzmaDecode(uint8_t *dst, size_t dstSize, const uint8_t *src, size_t srcSize);

#ifdef __cplusplus
}
#endif
