LZMA decoder from the LZMA SDK (public domain), 7-Zip 26.04:
https://github.com/ip7z/7zip/tree/26.04/C

Only the files needed by `LzmaDecode` are copied. `lzma_decode.c` decodes the
DIB module assets compressed by EEZ Studio (LZMA properties followed by the
LZMA stream).
