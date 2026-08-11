/*
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef BB3_PLUS_DIB_MODULE_METADATA_H
#define BB3_PLUS_DIB_MODULE_METADATA_H

#include <inttypes.h>

#define DIB_MODULE_METADATA_TAG 0x4449424DU

typedef struct {
    uint32_t tag;
} DibModuleMetadata;

#endif /* BB3_PLUS_DIB_MODULE_METADATA_H */
