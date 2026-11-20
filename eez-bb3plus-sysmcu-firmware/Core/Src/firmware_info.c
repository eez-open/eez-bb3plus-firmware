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

#include <assert.h>

#include "firmware_info.h"
#include "version.h"

static_assert(sizeof(FirmwareInfo) == 108, "FirmwareInfo is not the same as bb3_firmware_info_t");

// defined by the CMake build (the commit)
#ifndef BB3_FIRMWARE_BUILD
#define BB3_FIRMWARE_BUILD __DATE__ " " __TIME__
#endif

static const FirmwareInfo firmware_info = {
	{ 0x42, 0x42, 0x33, 0x2B, 0x46, 0x57, 0x49, 0x4E, 0x46, 0x4F, 0xE7, 0x2C, 0x91, 0x5A, 0x0D, 0x01 },
	sizeof(FirmwareInfo),
	2,
	0,
	0xFFFF,
	0xFFFF,
	SYSMCU_VERSION,
	0,
	"SYSMCU",
	"Envox",
	BB3_FIRMWARE_BUILD,
};

void firmware_info_init(void) {
	(void)*(const volatile uint8_t *)&firmware_info;
}
