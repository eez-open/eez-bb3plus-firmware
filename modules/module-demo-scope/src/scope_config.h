/*
 * EEZ BB3+ Demo Scope module
 *
 * MIT License
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef SCOPE_CONFIG_H
#define SCOPE_CONFIG_H

// The hardware of the scope, chosen when the firmware is built (the CMake
// cache variables of simulator/CMakeLists.txt set them). The defaults are
// the scope of the README: 2 channels, 50 MSa/s, a 12-bit ADC and 16 MB of
// sample memory.

// The number of input channels: 2 or 4
#ifndef SCOPE_NUM_CHANNELS
#define SCOPE_NUM_CHANNELS 2
#endif

// The sample rate of the ADC in MSa/s: 20, 50, 80 or 100. Every channel has
// its own ADC, so the rate is the same with all the channels on.
#ifndef SCOPE_SAMPLE_RATE_MHZ
#define SCOPE_SAMPLE_RATE_MHZ 50
#endif

// The resolution of the ADC: 8, 10, 12 or 16 bits
#ifndef SCOPE_ADC_BITS
#define SCOPE_ADC_BITS 12
#endif

// The sample memory in MB: 8, 16, 32 or 64. The channels that are on share it.
#ifndef SCOPE_MEMORY_MB
#define SCOPE_MEMORY_MB 16
#endif

#if SCOPE_NUM_CHANNELS != 2 && SCOPE_NUM_CHANNELS != 4
#error "SCOPE_NUM_CHANNELS must be 2 or 4"
#endif

#if SCOPE_SAMPLE_RATE_MHZ != 20 && SCOPE_SAMPLE_RATE_MHZ != 50 && SCOPE_SAMPLE_RATE_MHZ != 80 && SCOPE_SAMPLE_RATE_MHZ != 100
#error "SCOPE_SAMPLE_RATE_MHZ must be 20, 50, 80 or 100"
#endif

#if SCOPE_ADC_BITS != 8 && SCOPE_ADC_BITS != 10 && SCOPE_ADC_BITS != 12 && SCOPE_ADC_BITS != 16
#error "SCOPE_ADC_BITS must be 8, 10, 12 or 16"
#endif

#if SCOPE_MEMORY_MB != 8 && SCOPE_MEMORY_MB != 16 && SCOPE_MEMORY_MB != 32 && SCOPE_MEMORY_MB != 64
#error "SCOPE_MEMORY_MB must be 8, 16, 32 or 64"
#endif

// Samples per second of the ADC
#define SCOPE_MAX_SAMPLE_RATE (SCOPE_SAMPLE_RATE_MHZ * 1000000.0)

// A sample takes one byte with an 8-bit ADC, two bytes with the others
#define SCOPE_BYTES_PER_SAMPLE (SCOPE_ADC_BITS > 8 ? 2 : 1)

// The samples the memory holds, of all the channels together
#define SCOPE_MEMORY_SAMPLES ((uint32_t)SCOPE_MEMORY_MB * 1024u * 1024u / SCOPE_BYTES_PER_SAMPLE)

// The analog bandwidth (-3 dB) of the front end: a fifth of the sample rate,
// so a sine at the bandwidth still has five samples per period
#define SCOPE_BANDWIDTH (SCOPE_MAX_SAMPLE_RATE / 5.0)

// The bandwidth with the bandwidth limit of a channel on
#define SCOPE_BW_LIMIT (SCOPE_BANDWIDTH / 5.0)

#endif // SCOPE_CONFIG_H
