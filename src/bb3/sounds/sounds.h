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

// The sound files of this folder (*.wav), built into the program:
// sounds.cmake writes bb3-sounds.c with their bytes.

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *fileName; // e.g. "beep.wav"
    const unsigned char *data;
    size_t size;
} BB3SoundFile;

extern const BB3SoundFile bb3_soundFiles[];
extern const int bb3_numSoundFiles;

#ifdef __cplusplus
}
#endif
