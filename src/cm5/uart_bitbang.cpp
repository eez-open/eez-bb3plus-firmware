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

#include "uart_bitbang.h"

namespace eez {
namespace uart_bitbang {

static int getParityBit(const Format &format, uint8_t byte) {
    int ones = 0;
    for (int i = 0; i < format.dataBits; i++) {
        ones += (byte >> i) & 1;
    }
    // even: the data and the parity bit have an even number of ones
    return format.parity == 1 ? (ones & 1) : !(ones & 1);
}

int encodeFrame(const Format &format, uint8_t byte, uint8_t *bits) {
    int n = 0;
    bits[n++] = 0;
    for (int i = 0; i < format.dataBits; i++) {
        bits[n++] = (byte >> i) & 1;
    }
    if (format.parity != 0) {
        bits[n++] = (uint8_t)getParityBit(format, byte);
    }
    for (int i = 0; i < format.stopBits; i++) {
        bits[n++] = 1;
    }
    return n;
}

uint64_t getBitTimeNs(const Format &format) {
    return 1000000000ull / format.baudRate;
}

void Decoder::reset(const Format &format) {
    m_format = format;
    m_bitNs = getBitTimeNs(format);
    // the longest run of equal bits in a frame is the start bit and the data
    // and parity bits all 0, a longer run is the idle line (high)
    m_idleGapNs = m_bitNs * (2 + format.dataBits + getParityBits());
    m_edges.clear();
    m_hasLastEdge = false;
    m_lastLevel = 1;
    m_lastKernelLevel = 1;
    framingErrors = 0;
    parityErrors = 0;
}

int Decoder::getParityBits() const {
    return m_format.parity != 0 ? 1 : 0;
}

// the middle of the first stop bit
uint64_t Decoder::getStopSampleTime(uint64_t startNs) const {
    return startNs + m_bitNs * (1 + m_format.dataBits + getParityBits()) + m_bitNs / 2;
}

void Decoder::setLastLevel(uint8_t level) {
    m_lastLevel = level;
    if (!m_edges.empty() && m_edges.back().timeNs == m_lastTimeNs) {
        m_edges.back().level = level;
    }
}

void Decoder::onEdge(uint64_t timeNs, int kernelLevel) {
    uint8_t level;
    if (!m_hasLastEdge || timeNs - m_lastTimeNs > m_idleGapNs) {
        // after an idle gap the line was stable when the kernel read it
        level = kernelLevel ? 1 : 0;
    } else {
        if (timeNs - m_lastTimeNs >= TRUST_GAP_NS && m_lastKernelLevel != m_lastLevel) {
            setLastLevel(m_lastKernelLevel);
        }
        level = !m_lastLevel;
    }

    m_hasLastEdge = true;
    m_lastTimeNs = timeNs;
    m_lastLevel = level;
    m_lastKernelLevel = kernelLevel ? 1 : 0;

    m_edges.push_back({ timeNs, level, m_lastKernelLevel });
}

size_t Decoder::poll(uint64_t nowNs, uint8_t *out, size_t outSize) {
    // the last edge had no edge after it for long enough: the kernel read its level in time
    if (m_hasLastEdge && nowNs >= m_lastTimeNs + TRUST_GAP_NS && m_lastKernelLevel != m_lastLevel) {
        setLastLevel(m_lastKernelLevel);
    }

    size_t n = 0;
    size_t first = 0; // the first edge not decoded

    while (n < outSize) {
        // the start bit: a falling edge
        while (first < m_edges.size() && m_edges[first].level != 0) {
            first++;
        }
        if (first == m_edges.size()) {
            break;
        }

        uint64_t startNs = m_edges[first].timeNs;
        uint64_t stopSampleNs = getStopSampleTime(startNs);
        bool complete = m_edges.back().timeNs > stopSampleNs || nowNs >= stopSampleNs + COMPLETE_DELAY_NS;
        if (!complete) {
            break;
        }

        // the level at a time: the level after the last edge before it
        size_t k = first;
        auto levelAt = [&](uint64_t t) {
            while (k + 1 < m_edges.size() && m_edges[k + 1].timeNs <= t) {
                k++;
            }
            return m_edges[k].level;
        };

        uint64_t t = startNs + m_bitNs + m_bitNs / 2;
        uint8_t byte = 0;
        int ones = 0;
        for (int i = 0; i < m_format.dataBits; i++, t += m_bitNs) {
            if (levelAt(t)) {
                byte |= 1 << i;
                ones++;
            }
        }

        bool ok = true;
        if (m_format.parity != 0) {
            ones += levelAt(t);
            t += m_bitNs;
            // even parity: an even number of ones in the data and the parity bit
            if ((ones & 1) != (m_format.parity == 1 ? 0 : 1)) {
                parityErrors++;
                ok = false;
            }
        }

        if (!levelAt(stopSampleNs)) {
            framingErrors++;
            ok = false;
        }

        if (ok) {
            out[n++] = byte;
        }

        // the next start bit comes after the stop bit sample
        while (first < m_edges.size() && m_edges[first].timeNs <= stopSampleNs) {
            first++;
        }
    }

    m_edges.erase(m_edges.begin(), m_edges.begin() + first);
    return n;
}

uint64_t Decoder::getDeadline() const {
    for (const auto &edge : m_edges) {
        if (edge.level == 0) {
            return getStopSampleTime(edge.timeNs) + COMPLETE_DELAY_NS;
        }
    }
    return 0;
}

} // namespace uart_bitbang
} // namespace eez
