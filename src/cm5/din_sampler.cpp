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

// The DIN sampler (platform.h: getDinSamplerInputs ..): none yet, BB3+ has no
// field din on the CM5.

#include <bb3/platform/platform.h>

namespace eez {
namespace platform {

int getDinSamplerInputs(uint8_t pins[NUM_DIN_SAMPLER_INPUTS]) {
    (void)pins;
    return 0;
}

float getDinSamplerMaxRate() {
    return 0;
}

float startDinSampler(float period) {
    (void)period;
    return 0;
}

uint32_t readDinSampler(uint8_t *readings, uint32_t maxCount, uint32_t &seq) {
    (void)readings;
    (void)maxCount;
    (void)seq;
    return 0;
}

} // namespace platform
} // namespace eez
