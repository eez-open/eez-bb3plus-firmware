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

/*
 * Unit tests of the frames of the bit-banged UART of the IO port
 * (src/cm5/uart_bitbang.cpp).
 *
 * A simulated line: the frames of the bytes are turned into edges, as the
 * kernel reports them (the time of each edge with jitter, and the level read
 * a few us later), and fed to the decoder.
 */

#include <stdint.h>
#include <string.h>

#include <vector>

#include "../../src/cm5/uart_bitbang.h"
#include "test.h"

using namespace eez::uart_bitbang;

namespace {

struct LineEdge {
    uint64_t timeNs;
    int level;
};

// a small deterministic random generator (the same in every run)
struct Random {
    uint32_t state = 12345;
    uint32_t next() {
        state = state * 1103515245u + 12345u;
        return state >> 8;
    }
};

// The edges of the line for these bytes, from startNs. gapBits idle bits
// after every gapEvery bytes.
std::vector<LineEdge> makeEdges(const Format &format, const std::vector<uint8_t> &bytes, uint64_t startNs,
                                int gapEvery = 16, int gapBits = 3) {
    std::vector<LineEdge> edges;
    uint64_t bitNs = getBitTimeNs(format);
    uint64_t t = startNs;
    int level = 1;
    for (size_t i = 0; i < bytes.size(); i++) {
        uint8_t bits[MAX_FRAME_BITS];
        int n = encodeFrame(format, bytes[i], bits);
        for (int b = 0; b < n; b++) {
            if (bits[b] != level) {
                level = bits[b];
                edges.push_back({ t, level });
            }
            t += bitNs;
        }
        if (gapEvery > 0 && (int)(i % gapEvery) == gapEvery - 1) {
            t += bitNs * gapBits;
        }
    }
    return edges;
}

struct RunResult {
    std::vector<uint8_t> received;
    uint32_t framingErrors;
    uint32_t parityErrors;
};

// Feeds the edges to the decoder, polls after every edge and at the end.
// jitterNs: the timestamp of each edge is off by up to +-jitterNs.
// kernelLevels: the level the kernel reports with each edge (default: the
// right level).
RunResult run(const Format &format, const std::vector<LineEdge> &edges, uint32_t jitterNs = 0,
              const std::vector<int> *kernelLevels = nullptr) {
    Decoder decoder;
    decoder.reset(format);
    Random random;
    RunResult result;
    uint8_t buffer[64];
    uint64_t lastNs = 0;
    for (size_t i = 0; i < edges.size(); i++) {
        uint64_t t = edges[i].timeNs;
        if (jitterNs > 0) {
            t = t - jitterNs + random.next() % (2 * jitterNs + 1);
        }
        int kernelLevel = kernelLevels ? (*kernelLevels)[i] : edges[i].level;
        decoder.onEdge(t, kernelLevel);
        lastNs = t;
        size_t n = decoder.poll(t, buffer, sizeof(buffer));
        result.received.insert(result.received.end(), buffer, buffer + n);
    }
    // the line stays idle
    for (;;) {
        uint64_t deadline = decoder.getDeadline();
        if (deadline == 0) {
            break;
        }
        size_t n = decoder.poll(deadline > lastNs ? deadline : lastNs, buffer, sizeof(buffer));
        result.received.insert(result.received.end(), buffer, buffer + n);
        lastNs = deadline;
    }
    result.framingErrors = decoder.framingErrors;
    result.parityErrors = decoder.parityErrors;
    return result;
}

std::vector<uint8_t> randomBytes(size_t n, int dataBits) {
    Random random;
    std::vector<uint8_t> bytes(n);
    for (auto &b : bytes) {
        b = (uint8_t)(random.next() & ((1 << dataBits) - 1));
    }
    return bytes;
}

// the number of bytes in the longest common subsequence: bytes received right
size_t matching(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b) {
    std::vector<size_t> prev(b.size() + 1, 0), cur(b.size() + 1, 0);
    for (size_t i = 1; i <= a.size(); i++) {
        cur[0] = 0;
        for (size_t j = 1; j <= b.size(); j++) {
            cur[j] = a[i - 1] == b[j - 1] ? prev[j - 1] + 1 : (prev[j] > cur[j - 1] ? prev[j] : cur[j - 1]);
        }
        prev.swap(cur);
    }
    return prev[b.size()];
}

} // namespace

TEST(uart_frame_8n1) {
    Format format = { 9600, 8, 0, 1 };
    uint8_t bits[MAX_FRAME_BITS];
    CHECK_EQ(encodeFrame(format, 0x35, bits), 10);
    const uint8_t expected[] = { 0, 1, 0, 1, 0, 1, 1, 0, 0, 1 };
    CHECK(memcmp(bits, expected, sizeof(expected)) == 0);
}

TEST(uart_frame_parity_and_stop_bits) {
    uint8_t bits[MAX_FRAME_BITS];

    // 0x35 has four ones: even parity bit 0, odd parity bit 1
    Format even = { 9600, 8, 1, 1 };
    CHECK_EQ(encodeFrame(even, 0x35, bits), 11);
    CHECK_EQ(bits[9], 0);
    CHECK_EQ(bits[10], 1);

    Format odd = { 9600, 8, 2, 2 };
    CHECK_EQ(encodeFrame(odd, 0x35, bits), 12);
    CHECK_EQ(bits[9], 1);
    CHECK_EQ(bits[10], 1);
    CHECK_EQ(bits[11], 1);

    // 7 data bits: bit 7 of the byte is not sent; 0x07 has three ones
    Format seven = { 9600, 7, 1, 1 };
    CHECK_EQ(encodeFrame(seven, 0x87, bits), 10);
    CHECK_EQ(bits[8], 1);
}

TEST(uart_decode_formats) {
    const Format formats[] = {
        { 9600, 8, 0, 1 }, { 19200, 8, 1, 1 }, { 38400, 8, 2, 2 }, { 14400, 7, 1, 1 }, { 9600, 6, 0, 2 },
    };
    for (const auto &format : formats) {
        auto bytes = randomBytes(500, format.dataBits);
        auto result = run(format, makeEdges(format, bytes, 1000000));
        CHECK(result.received == bytes);
        CHECK_EQ(result.framingErrors, 0);
        CHECK_EQ(result.parityErrors, 0);
    }
}

TEST(uart_decode_back_to_back_and_extreme_bytes) {
    Format format = { 38400, 8, 0, 1 };
    std::vector<uint8_t> bytes = { 0x00, 0xFF, 0x00, 0x00, 0xFF, 0xFF, 0x55, 0xAA, 0x80, 0x01, 0x00 };
    auto result = run(format, makeEdges(format, bytes, 1000000, 0));
    CHECK(result.received == bytes);
}

TEST(uart_decode_with_jitter) {
    // +-20 % of a bit time at 38400 baud
    Format format = { 38400, 8, 0, 1 };
    auto bytes = randomBytes(1000, 8);
    auto result = run(format, makeEdges(format, bytes, 1000000), 5000);
    CHECK(result.received == bytes);
}

TEST(uart_decode_wrong_kernel_level_is_ignored_between_close_edges) {
    // the kernel read the level after the next edge: wrong, but the next edge
    // came within TRUST_GAP_NS, so the alternation wins
    Format format = { 38400, 8, 0, 1 };
    auto bytes = randomBytes(300, 8);
    auto edges = makeEdges(format, bytes, 1000000);
    std::vector<int> kernelLevels;
    for (size_t i = 0; i < edges.size(); i++) {
        bool closeNext = i + 1 < edges.size() && edges[i + 1].timeNs - edges[i].timeNs < Decoder::TRUST_GAP_NS;
        kernelLevels.push_back(closeNext && i % 3 == 0 ? !edges[i].level : edges[i].level);
    }
    auto result = run(format, edges, 0, &kernelLevels);
    CHECK(result.received == bytes);
}

TEST(uart_decode_resyncs_after_a_lost_edge) {
    // a lost edge flips the alternation; the kernel levels resync it within a
    // few bytes, the rest is received
    Format format = { 38400, 8, 0, 1 };
    auto bytes = randomBytes(1000, 8);
    auto edges = makeEdges(format, bytes, 1000000, 0);
    for (size_t i = 500; i < edges.size(); i += 1000) {
        edges.erase(edges.begin() + i);
    }
    auto result = run(format, edges);
    size_t good = matching(bytes, result.received);
    if (good + 20 < bytes.size()) {
        FAIL("%d of %d bytes received right", (int)good, (int)bytes.size());
    }
}

TEST(uart_decode_ignores_a_rising_edge_at_start) {
    // the line goes from low to idle high when the UART starts
    Format format = { 9600, 8, 0, 1 };
    std::vector<uint8_t> bytes = { 'B', 'B', '3' };
    auto edges = makeEdges(format, bytes, 10000000);
    edges.insert(edges.begin(), { 1000000, 1 });
    auto result = run(format, edges);
    CHECK(result.received == bytes);
}

TEST(uart_decode_drops_framing_and_parity_errors) {
    Format format = { 9600, 8, 1, 1 };
    uint64_t bitNs = getBitTimeNs(format);

    // a break: low for two frames
    std::vector<LineEdge> edges = { { 1000000, 0 }, { 1000000 + 24 * bitNs, 1 } };
    auto result = run(format, edges);
    CHECK(result.received.empty());
    CHECK(result.framingErrors >= 1);

    // a wrong parity bit: 0x01 with the even parity bit 0 instead of 1
    uint8_t bits[MAX_FRAME_BITS];
    int n = encodeFrame(format, 0x01, bits);
    bits[9] = 0;
    edges.clear();
    uint64_t t = 1000000;
    int level = 1;
    for (int b = 0; b < n; b++, t += bitNs) {
        if (bits[b] != level) {
            level = bits[b];
            edges.push_back({ t, level });
        }
    }
    result = run(format, edges);
    CHECK(result.received.empty());
    CHECK_EQ(result.parityErrors, 1);
}

TEST(uart_decode_waits_for_late_events) {
    // a frame ending with high bits is complete only COMPLETE_DELAY_NS after
    // its stop bit sample, so a late event of the same frame is still used
    Format format = { 9600, 8, 0, 1 };
    auto edges = makeEdges(format, { 0x0F }, 1000000);
    Decoder decoder;
    decoder.reset(format);
    uint8_t buffer[4];
    decoder.onEdge(edges[0].timeNs, edges[0].level);
    uint64_t stopSample = edges[0].timeNs + getBitTimeNs(format) * 19 / 2;
    CHECK_EQ(decoder.poll(stopSample + 1000000, buffer, sizeof(buffer)), 0);
    for (size_t i = 1; i < edges.size(); i++) {
        decoder.onEdge(edges[i].timeNs, edges[i].level);
    }
    CHECK_EQ(decoder.poll(decoder.getDeadline(), buffer, sizeof(buffer)), 1);
    CHECK_EQ(buffer[0], 0x0F);
}
