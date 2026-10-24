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

// The frames of the bit-banged UART of the IO port (io_port.cpp), without any
// GPIO access, so the unit tests can run it (tests/unit/uart_bitbang_test.cpp).
//
// Transmit: encodeFrame gives the levels of the bits of one frame; the caller
// sets the TX line to each level for one bit time.
//
// Receive: the RX line is an input with edge events. The kernel stamps every
// edge with the time of its interrupt, so the decoder rebuilds the line level
// at any time from the edges and samples each bit in its middle. The level
// after an edge is the opposite of the level before it. The level that the
// kernel reports with the edge is read later, in the interrupt thread, and is
// wrong when the next edge came before that; it is used only to resync:
//   - after an idle gap, longer than any run of equal bits in a frame,
//   - for an edge followed by a gap of at least TRUST_GAP_NS: the kernel read
//     the level well before the next edge.
// Above about 38400 baud the kernel loses an edge now and then (two edges
// within the interrupt latency), the resync limits the damage to a few bytes.

#include <stddef.h>
#include <stdint.h>
#include <vector>

namespace eez {
namespace uart_bitbang {

struct Format {
    uint32_t baudRate;
    uint8_t dataBits; // 5 .. 8
    uint8_t parity;   // 0 - none, 1 - even, 2 - odd
    uint8_t stopBits; // 1 or 2
};

static const int MAX_FRAME_BITS = 12; // start, 8 data, parity, 2 stop

// The bits of the frame of a byte, in the order they are sent: the start bit
// (0), the data bits from the LSB, the parity bit and the stop bits (1).
// Returns the number of bits.
int encodeFrame(const Format &format, uint8_t byte, uint8_t *bits);

// The time of one bit in ns.
uint64_t getBitTimeNs(const Format &format);

class Decoder {
public:
    // A level reported by the kernel is trusted if the next edge came at least
    // this much later.
    static const uint64_t TRUST_GAP_NS = 50000;

    // A frame is decoded when an edge after it arrived, or this long after
    // its last sample time without a later edge (the events can arrive late).
    static const uint64_t COMPLETE_DELAY_NS = 10000000;

    void reset(const Format &format);

    // An edge of the RX line: the time of the edge and the level the kernel
    // read after it (1 is high). The edges must come in time order.
    void onEdge(uint64_t timeNs, int kernelLevel);

    // Decodes the frames that no later edge can change at nowNs. Writes the
    // received bytes to out (up to outSize) and returns how many. Bytes with a
    // framing or parity error are dropped and counted.
    size_t poll(uint64_t nowNs, uint8_t *out, size_t outSize);

    // When poll must be called again to complete a started frame, 0 if no
    // frame is started.
    uint64_t getDeadline() const;

    uint32_t framingErrors = 0;
    uint32_t parityErrors = 0;

private:
    struct Edge {
        uint64_t timeNs;
        uint8_t level;
        uint8_t kernelLevel;
    };

    Format m_format = { 9600, 8, 0, 1 };
    uint64_t m_bitNs = 0;
    uint64_t m_idleGapNs = 0;

    // the edges of the frame being decoded and later, not yet decoded
    std::vector<Edge> m_edges;

    // the last edge, also when it is already decoded
    bool m_hasLastEdge = false;
    uint64_t m_lastTimeNs = 0;
    uint8_t m_lastLevel = 1;
    uint8_t m_lastKernelLevel = 1;

    int getParityBits() const;
    uint64_t getStopSampleTime(uint64_t startNs) const;
    void setLastLevel(uint8_t level);
};

} // namespace uart_bitbang
} // namespace eez
