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

#ifndef FIRMWARE_INFO_H
#define FIRMWARE_INFO_H

#include <stdint.h>

// The description of the firmware in its image, the same as bb3_firmware_info_t
// of the module interface (modules/interface/bb3-protocol.h): BB3+ finds it by the magic and
// knows what a firmware file is before it is uploaded.
typedef struct {
	uint8_t magic[16];
	uint16_t size;
	uint8_t target; // 2: SYSMCU
	uint8_t reserved;
	uint16_t module_type;
	uint16_t module_revision;
	uint16_t firmware_version;
	uint16_t metadata_version;
	char name[24];
	char brand[24];
	char build[32];
} FirmwareInfo;

// Called once, so that the linker keeps the description.
void firmware_info_init(void);

#endif /* FIRMWARE_INFO_H */
