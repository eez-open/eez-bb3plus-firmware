/*
 * Flash layout shared by the bootloader (Bootloader/) and the application.
 *
 *   0x08000000  2 KB   Bootloader (never updated in the field)
 *   0x08000800  30 KB  Application
 *   0x08008000  30 KB  Staging area: new image received over SPI
 *   0x0800F800  2 KB   Staging header page (FW_Header), written last
 *
 * The application receives a new image into the staging area and, after the
 * CRC32 is verified, writes FW_Header. On the next reset the bootloader sees a
 * valid header, copies staging to the application area, verifies it and erases
 * the header page. If power fails during the copy, staging is still intact and
 * the copy is simply repeated on the next boot.
 */

#ifndef FW_LAYOUT_H
#define FW_LAYOUT_H

#include <stdint.h>

#define FW_FLASH_PAGE_SIZE      0x800UL

#define FW_BOOTLOADER_ADDR      0x08000000UL
#define FW_BOOTLOADER_SIZE      0x800UL

#define FW_APP_ADDR             0x08000800UL
#define FW_APP_MAX_SIZE         (30UL * 1024UL)

#define FW_STAGING_ADDR         0x08008000UL
#define FW_STAGING_HDR_ADDR     0x0800F800UL

#define FW_PAGE_INDEX(addr)     (((addr) - FW_BOOTLOADER_ADDR) / FW_FLASH_PAGE_SIZE)

#define FW_RAM_START            0x20000000UL
#define FW_RAM_END              0x20009000UL

#define FW_HEADER_MAGIC         0x5AFEB007UL

typedef struct {
	uint32_t magic;     // FW_HEADER_MAGIC
	uint32_t size;      // image size in bytes
	uint32_t crc32;     // CRC32 (zlib) of the image
	uint32_t magic_inv; // ~FW_HEADER_MAGIC
} FW_Header;

static inline int fw_header_valid(const FW_Header *hdr) {
	return hdr->magic == FW_HEADER_MAGIC &&
		hdr->magic_inv == ~FW_HEADER_MAGIC &&
		hdr->size > 0 && hdr->size <= FW_APP_MAX_SIZE;
}

// Standard CRC32 (zlib, Python binascii.crc32): reflected, poly 0xEDB88320,
// init 0xFFFFFFFF, final XOR 0xFFFFFFFF.
static inline uint32_t fw_crc32(const uint8_t *data, uint32_t size) {
	static const uint32_t table[16] = {
		0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
		0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C
	};

	uint32_t crc = 0xFFFFFFFFUL;
	for (uint32_t i = 0; i < size; i++) {
		crc ^= data[i];
		crc = (crc >> 4) ^ table[crc & 0x0F];
		crc = (crc >> 4) ^ table[crc & 0x0F];
	}
	return ~crc;
}

#endif /* FW_LAYOUT_H */
