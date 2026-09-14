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

#pragma once

#include <stddef.h>
#include <stdint.h>

// The persistent configuration (persist_conf::DeviceConfiguration) is stored
// in /config.txt: a header line and PERSIST_CONF_SIZE bytes in hex (4 bytes
// magic, the structure, zeros). The size is the size of the file format, the
// fields appended to the structure read 0 from an older file.
static const size_t PERSIST_CONF_SIZE = 512 - 16;

// at boot
bool loadPersistConfFile();
// in the control thread tick: saves the configuration when it changes
void tickPersistConfFile(uint64_t nowMs);
// at shutdown
void savePersistConfFileNow();
