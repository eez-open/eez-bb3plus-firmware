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

// The DIN sampler (platform.h: getDinSamplerInputs ..) on the RP1 PIO, with
// DMA (piolib, src/cm5/piolib).
//
// One state machine samples 8 pins from GPIO27: bit 0 is GPIO27 (DIB_SYNC),
// bits 1 - 4 are GPIO28 - GPIO31 (they read 0, `in pins` wraps at 32), bits
// 5 - 7 are GPIO0 - GPIO2. The PIO function exists only on GPIO0 - GPIO27, so
// an input on another GPIO (DIN3 on GPIO35 of r1B2, DIN2 on GPIO34 of r1B3) is
// not sampled. The pins stay GPIO: the PIO reads the pad of a pin whatever its
// function, io_port.cpp keeps its line requests and BB3+ keeps driving
// DIB_SYNC. pio_gpio_init is never called, it would take the pin away.
//
// The program makes counted words, 8 PIO cycles each:
//
//   0: in pins, 8          sample A (cycle 0)
//   1: in x, 16            the word counter
//   2: jmp x--, 3 [1]      x counts the words down
//   3: in pins, 8          sample B (cycle 4)
//   4: push noblock [2]    a full RX FIFO drops the word, never stalls
//
// Shifted right: sample A is in bits 0 - 7 of a word, the counter in bits
// 8 - 23, sample B in bits 24 - 31. The state machine never waits, so the
// samples are exactly 4 PIO cycles apart, and a jump of the counter tells how
// many words were lost. (With autopush and a word per sample the state
// machine stalled for a few samples at the DMA buffer boundaries, and only
// the RXSTALL flag told.)
//
// The kernel (6.18) has only per-buffer DMA for the PIO: a thread reads one
// buffer after the other with 4 queued ahead. A buffer holds about 20 ms of
// samples, so a slow rate doesn't wait long for a full one. The decoded
// samples go to a ring buffer, readDinSampler takes them in the control
// thread.
//
// The sync pulses: DIB_SYNC is in every sample, a rising edge is where the
// readings were at a pulse (readDinSamplerSync). It is matched to the pulse
// (onDinSamplerSyncPulse) by its time: the time of a reading is known from
// the reads that waited for their buffer (the last sample of the buffer was
// taken as the read ended).

#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

#include <bb3/debug_log.h>
#include <bb3/io_pins.h>
#include <bb3/platform/platform.h>

#include "io_port.h"

// the parameter checks of piolib are statement expressions (a GNU extension)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#include <piolib.h>
#pragma GCC diagnostic pop

// piolib calls it when an ioctl fails with EREMOTEIO or ETIMEDOUT; its own
// pio_panic exits the process (CMakeLists.txt renames it in piolib.c). The
// kernel 6.18.50 also ends a DMA wait with ETIMEDOUT when a signal or a stop
// (SIGSTOP, gdb) interrupts it: here the read fails and the next one goes on.
extern "C" void pio_panic(const char *msg) {
    eez::debug_log::report("error", "platform", -1, "DIN sampler: piolib: %s", msg);
}

namespace eez {
namespace platform {

// the pins of the samples: from DIB_SYNC (GPIO27), 8 of them
static const unsigned IN_BASE = 27;
static const unsigned IN_COUNT = 8;

// the PIO function exists on GPIO0 - GPIO27
static const unsigned NUM_PIO_GPIOS = 28;

// a sample takes 4 PIO cycles of the clock divider (8 per word of 2 samples)
static const unsigned CYCLES_PER_SAMPLE = 4;
static const unsigned COUNTER_BITS = 16;
static const uint32_t COUNTER_MASK = (1u << COUNTER_BITS) - 1;
static const uint64_t READINGS_PER_COUNTER_WRAP = 2ull << COUNTER_BITS;

// Loses no samples on an idle unit, a few words a minute while bb3-plus
// records a DCP405+ at 128 kSPS (2 MSPS loses a few words a second).
static const float MAX_RATE = 1e6f;

// A sync pulse (at least 1 ms, module.cpp) is in 4 readings at least, so a
// longer period is sampled at this one (the readers take the readings they
// need: the data logging the reading in the middle of a row, the push port
// the one in the middle of its period). The clock divider is then at most
// 12500 (the integer divider: a fraction makes the sample periods unequal).
static const double MAX_PERIOD = 250e-6;

// bit 0 of a sample is DIB_SYNC (GPIO27, IN_BASE)
static const uint8_t SYNC_SAMPLE_BIT = 1;
// a rising edge belongs to the pulse whose time is within this of the time
// of its reading
static const double SYNC_TIME_TOLERANCE = 0.05;
// the pulses waiting for their edge, the positions not read yet
static const uint32_t MAX_SYNCS = 16;

// DMA: the buffers queued ahead (the most the kernel takes), the time of the
// samples of a buffer, the size of a buffer (a multiple of the largest DMA
// burst, 8 words)
static const unsigned NUM_BUFFERS = 4;
static const double BUFFER_TIME = 0.02;
static const uint32_t BUFFER_BYTES_STEP = 32;
static const uint32_t MAX_BUFFER_BYTES = 65536;

// the failed reads in a row before the thread gives up
static const unsigned MAX_READ_ERRORS = 5;

// how long a stop waits for the read of the sampler thread to end (it ends
// with the buffer that fills, about BUFFER_TIME), then again after the wake
// signal
static const double STOP_TIMEOUT = 0.2;

// no samples this long after a start: the sampler starts again, at most
// MAX_RESTARTS times
static const double NO_SAMPLES_TIMEOUT = 1.0;
static const unsigned MAX_RESTARTS = 3;

// The ring buffer of the decoded samples: 0.5 s at 1 MSPS. When the control
// thread doesn't read them in time, the oldest are lost.
static const uint32_t RING_SIZE = 1u << 19;
// the runs of consecutive readings in it (a gap starts a new one)
static const uint32_t MAX_RUNS = 1024;

// the losses are logged at most this often
static const double LOSS_LOG_PERIOD = 1.0;

////////////////////////////////////////////////////////////////////////////////
// inputs

// the sampled inputs (io_pins.h DIN1 ..) and their bits in a sample
static bool g_inputsChecked;
static int g_numInputs;
static uint8_t g_inputPins[NUM_DIN_SAMPLER_INPUTS];
static uint8_t g_inputSampleBits[NUM_DIN_SAMPLER_INPUTS];

// a sample (8 pins from IN_BASE) -> a reading (bit i = sampled input i)
static uint8_t g_readingOfSample[256];

////////////////////////////////////////////////////////////////////////////////
// the ring buffer, from the sampler thread to the control thread

// readings from the seq of the run on, consecutive in the ring buffer
struct Run {
    uint64_t seq;
    uint64_t count;
};

// (no destructors: the sampler thread can still run while the process exits)
static std::mutex g_ringMutex;
static uint8_t g_ring[RING_SIZE];
// positions in g_ring, counting up forever (modulo RING_SIZE in the array)
static uint64_t g_ringRead;
static uint64_t g_ringWrite;
// the runs of the readings between g_ringRead and g_ringWrite, oldest first,
// from g_runs[g_firstRun] (modulo MAX_RUNS)
static Run g_runs[MAX_RUNS];
static uint32_t g_firstRun;
static uint32_t g_numRuns;

// The time of the readings: the reading g_anchorSeq would be taken at
// g_anchorTime (the reading after the last one of a read that waited for its
// buffer, and the time the read ended).
static bool g_haveAnchor;
static uint64_t g_anchorSeq;
static double g_anchorTime;

static void clearRing() {
    std::lock_guard<std::mutex> lock(g_ringMutex);
    g_ringRead = 0;
    g_ringWrite = 0;
    g_firstRun = 0;
    g_numRuns = 0;
    g_haveAnchor = false;
}

static void setTimeAnchor(uint64_t seq, double time) {
    std::lock_guard<std::mutex> lock(g_ringMutex);
    g_haveAnchor = true;
    g_anchorSeq = seq;
    g_anchorTime = time;
}

// with g_ringMutex locked
static void dropOldestSamples(uint64_t count) {
    while (count > 0 && g_numRuns > 0) {
        Run &run = g_runs[g_firstRun];
        uint64_t n = count < run.count ? count : run.count;
        run.seq += n;
        run.count -= n;
        g_ringRead += n;
        count -= n;
        if (run.count == 0) {
            g_firstRun = (g_firstRun + 1) % MAX_RUNS;
            g_numRuns--;
        }
    }
}

// samples from reading seq on
static void appendSamples(uint64_t seq, const uint8_t *samples, uint32_t count) {
    if (count == 0) {
        return;
    }
    if (count > RING_SIZE) {
        samples += count - RING_SIZE;
        seq += count - RING_SIZE;
        count = RING_SIZE;
    }

    std::lock_guard<std::mutex> lock(g_ringMutex);

    uint64_t space = RING_SIZE - (g_ringWrite - g_ringRead);
    if (count > space) {
        dropOldestSamples(count - space);
    }

    uint32_t position = (uint32_t)(g_ringWrite % RING_SIZE);
    uint32_t first = RING_SIZE - position < count ? RING_SIZE - position : count;
    memcpy(g_ring + position, samples, first);
    memcpy(g_ring, samples + first, count - first);
    g_ringWrite += count;

    Run *last = g_numRuns > 0 ? &g_runs[(g_firstRun + g_numRuns - 1) % MAX_RUNS] : nullptr;
    if (last && last->seq + last->count == seq) {
        last->count += count;
    } else {
        if (g_numRuns == MAX_RUNS) {
            dropOldestSamples(g_runs[g_firstRun].count);
        }
        g_runs[(g_firstRun + g_numRuns) % MAX_RUNS] = Run{ seq, count };
        g_numRuns++;
    }
}

////////////////////////////////////////////////////////////////////////////////
// the PIO

static PIO g_pio;
static int g_sm = -1;
static unsigned g_programOffset;
static uint32_t g_divider;
static uint32_t g_bufferBytes;
static double g_period;

// never destroyed while it runs (std::terminate at the exit of the process)
static std::thread *g_thread;
static std::atomic<bool> g_stop;
static std::atomic<bool> g_threadEnded;
static std::atomic<bool> g_gotSamples;
static double g_startTime;
static unsigned g_restarts;

// The only signal the sampler thread takes, from stopSampler when its read
// doesn't end. The kernel 6.18.50 ends the read with ETIMEDOUT then (piolib
// calls pio_panic), a newer one with EINTR.
static int g_wakeSignal;

// a read of the sampler thread didn't end even after the wake signal: it
// still has the PIO, the sampler can't start again
static bool g_stuck;

static double nowSeconds() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

// Decodes the words of the sampler thread: the samples go to the ring
// buffer, numbered by the word counter.
struct Decoder {
    std::vector<uint8_t> samples;

    // the gaps of a buffer: the index of the word after it, the readings lost
    struct Gap {
        uint32_t word;
        uint64_t readings;
    };
    std::vector<Gap> bufferGaps;

    // the number of the next reading, the counter of the last word
    uint64_t seq = 0;
    bool started = false;
    uint32_t lastCounter = 0;

    // the reading after the last buffer of a read that waited for its
    // samples, and the time it ended
    bool haveAnchor = false;
    uint64_t anchorSeq = 0;
    double anchorTime = 0;

    // losses since the last log
    uint64_t lostReadings = 0;
    uint32_t gaps = 0;
    double lossLogTime = 0;

    uint32_t skippedWords = 0;

    // A buffer of words. waited: the read waited for its samples, so the last
    // one was taken at time (the end of the read).
    void decode(const uint32_t *words, uint32_t numWords, bool waited, double time) {
        uint32_t first = 0;
        if (!started) {
            // the first words after a start: from the first one followed by
            // its next counter (a stale DMA burst of the previous user isn't)
            while (first + 1 < numWords &&
                   ((words[first] >> 8) & COUNTER_MASK) != ((((words[first + 1] >> 8) & COUNTER_MASK) + 1) & COUNTER_MASK)) {
                first++;
            }
            if (first + 1 >= numWords) {
                skippedWords += numWords;
                return;
            }
            skippedWords += first;
            started = true;
            lastCounter = ((words[first] >> 8) + 1) & COUNTER_MASK;
        }

        // the counter jumps in this buffer
        bufferGaps.clear();
        uint64_t lostInBuffer = 0;
        for (uint32_t i = first; i < numWords; i++) {
            uint32_t counter = (words[i] >> 8) & COUNTER_MASK;
            uint32_t lostWords = (lastCounter - 1 - counter) & COUNTER_MASK;
            lastCounter = counter;
            if (lostWords) {
                bufferGaps.push_back(Gap{ i, 2ull * lostWords });
                lostInBuffer += 2ull * lostWords;
                gaps++;
            }
        }

        // A loss longer than the counter (65536 words, 131 ms at 1 MSPS) when
        // the thread was held up: the counter shows it modulo its length, the
        // time of a read that waited shows the rest. The words lost go to the
        // first gap of the buffer (a stall ends with a read that doesn't wait,
        // the gap is at the start of the next buffer queued).
        uint32_t numReadings = 2 * (numWords - first);
        if (waited && haveAnchor && !bufferGaps.empty()) {
            double expected = anchorSeq + (time - anchorTime) / g_period;
            double decoded = (double)(seq + lostInBuffer + numReadings);
            double wraps = floor((expected - decoded) / READINGS_PER_COUNTER_WRAP + 0.5);
            if (wraps >= 1) {
                uint64_t extra = (uint64_t)wraps * READINGS_PER_COUNTER_WRAP;
                bufferGaps[0].readings += extra;
                lostInBuffer += extra;
            }
        }
        lostReadings += lostInBuffer;

        // the samples, a run up to each gap
        samples.resize(numReadings);
        uint32_t runStart = 0;
        uint32_t n = 0;
        size_t gapIndex = 0;
        for (uint32_t i = first; i < numWords; i++) {
            if (gapIndex < bufferGaps.size() && i == bufferGaps[gapIndex].word) {
                appendSamples(seq, samples.data() + runStart, n - runStart);
                seq += n - runStart + bufferGaps[gapIndex].readings;
                runStart = n;
                gapIndex++;
            }
            samples[n++] = (uint8_t)(words[i] & 0xFF);
            samples[n++] = (uint8_t)(words[i] >> 24);
        }
        appendSamples(seq, samples.data() + runStart, n - runStart);
        seq += n - runStart;

        if (waited) {
            haveAnchor = true;
            anchorSeq = seq;
            anchorTime = time;
            setTimeAnchor(seq, time);
        }

        if (lostReadings > 0 && time - lossLogTime >= LOSS_LOG_PERIOD) {
            lossLogTime = time;
            DebugLog(debug_log::LEVEL_MODULE, "din", "sampler: %llu readings lost in %u gaps", (unsigned long long)lostReadings, gaps);
            lostReadings = 0;
            gaps = 0;
        }
    }
};

static void onWakeSignal(int) {
}

static void samplerThread(PIO pio, int sm, uint32_t bufferBytes) {
    pthread_setname_np(pthread_self(), "din-sampler");

    // all the other signals stay blocked (inherited)
    sigset_t wake;
    sigemptyset(&wake);
    sigaddset(&wake, g_wakeSignal);
    pthread_sigmask(SIG_UNBLOCK, &wake, nullptr);

    std::vector<uint32_t> words(bufferBytes / sizeof(uint32_t));
    Decoder decoder;
    double bufferTime = words.size() * 2 * g_period;
    unsigned errors = 0;

    while (!g_stop.load()) {
        double start = nowSeconds();
        int ret = pio_sm_xfer_data(pio, sm, PIO_DIR_FROM_SM, bufferBytes, words.data());
        double end = nowSeconds();
        if (ret < 0) {
            if (g_stop.load()) {
                break;
            }
            debug_log::report("error", "platform", -1, "DIN sampler: DMA read failed: %s", strerror(-ret));
            if (++errors >= MAX_READ_ERRORS) {
                debug_log::report("error", "platform", -1, "DIN sampler: stopped after %u failed reads", errors);
                break;
            }
            continue;
        }
        errors = 0;

        // the next buffer
        pio_sm_xfer_data(pio, sm, PIO_DIR_FROM_SM, bufferBytes, nullptr);

        bool waited = end - start >= bufferTime / 2;
        bool started = decoder.started;
        decoder.decode(words.data(), (uint32_t)words.size(), waited, end);
        if (!started && decoder.started) {
            g_gotSamples.store(true);
            if (decoder.skippedWords > 0) {
                DebugLog(debug_log::LEVEL_MODULE, "din", "sampler: %u words skipped at the start", decoder.skippedWords);
            }
        }
    }

    g_threadEnded.store(true);
}

static bool waitForThreadEnd() {
    double start = nowSeconds();
    while (!g_threadEnded.load() && nowSeconds() - start < STOP_TIMEOUT) {
        usleep(1000);
    }
    return g_threadEnded.load();
}

static void stopSampler() {
    if (g_thread) {
        // The read of the thread ends with the buffer that fills, the state
        // machine keeps running until then. The wake signal interrupts a read
        // that doesn't end (the DMA got no data), but the kernel 6.18.50 logs
        // an error for it.
        g_stop.store(true);
        if (!waitForThreadEnd()) {
            debug_log::report("error", "platform", -1, "DIN sampler: the DMA read doesn't end, interrupting it");
            pthread_kill(g_thread->native_handle(), g_wakeSignal);
            waitForThreadEnd();
        }
        if (!g_threadEnded.load()) {
            debug_log::report("error", "platform", -1, "DIN sampler: the DMA read doesn't end, the sampler is off until BB3+ starts again");
            // the thread keeps the PIO open (delete would std::terminate)
            g_thread->detach();
            g_thread = nullptr;
            g_pio = nullptr;
            g_sm = -1;
            g_stuck = true;
            return;
        }
        g_thread->join();
        delete g_thread;
        g_thread = nullptr;
    }
    if (g_pio) {
        if (g_sm >= 0) {
            pio_sm_set_enabled(g_pio, g_sm, false);
        }
        // the kernel frees the state machine, the program and the DMA
        pio_close(g_pio);
        g_pio = nullptr;
        g_sm = -1;
    }
}

static bool startPio() {
    PIO pio = pio_open(0);
    if (PIO_IS_ERR(pio)) {
        debug_log::report("error", "platform", -1, "DIN sampler: cannot open the RP1 PIO: %s", strerror(-PIO_ERR_VAL(pio)));
        return false;
    }
    g_pio = pio;
    // the sm_config_ and pio_encode_ functions use the PIO of this thread
    pio_select(pio);

    g_sm = pio_claim_unused_sm(pio, false);
    if (g_sm < 0) {
        debug_log::report("error", "platform", -1, "DIN sampler: no free PIO state machine");
        return false;
    }

    // The jmp target is from the start of the program: the RP1 firmware
    // relocates it to where it puts the program, as pio_add_program of the
    // pico-sdk does.
    static const unsigned PROGRAM_LENGTH = 5;
    static uint16_t instructions[PROGRAM_LENGTH];
    instructions[0] = (uint16_t)pio_encode_in(pio_pins, IN_COUNT);
    instructions[1] = (uint16_t)pio_encode_in(pio_x, COUNTER_BITS);
    instructions[2] = (uint16_t)(pio_encode_jmp_x_dec(3) | pio_encode_delay(1));
    instructions[3] = (uint16_t)pio_encode_in(pio_pins, IN_COUNT);
    instructions[4] = (uint16_t)(pio_encode_push(false, false) | pio_encode_delay(2));
    pio_program_t program = { instructions, PROGRAM_LENGTH, -1, 0 };
    uint offset = pio_add_program(pio, &program);
    if (offset == PIO_ORIGIN_INVALID) {
        debug_log::report("error", "platform", -1, "DIN sampler: no room for the PIO program");
        return false;
    }
    g_programOffset = offset;

    int ret = pio_sm_config_xfer(pio, g_sm, PIO_DIR_FROM_SM, g_bufferBytes, NUM_BUFFERS);
    if (ret < 0) {
        debug_log::report("error", "platform", -1, "DIN sampler: cannot configure the DMA: %s", strerror(-ret));
        return false;
    }

    pio_sm_config config = pio_get_default_sm_config();
    sm_config_set_wrap(&config, offset, offset + PROGRAM_LENGTH - 1);
    sm_config_set_in_pins(&config, IN_BASE);
    sm_config_set_in_shift(&config, true, false, 32);
    sm_config_set_fifo_join(&config, PIO_FIFO_JOIN_RX);
    sm_config_set_clkdiv_int_frac(&config, (uint16_t)g_divider, 0);
    pio_sm_init(pio, g_sm, offset, &config);

    // the buffers are queued before the state machine runs, so that the
    // first transfer takes the first words
    for (unsigned i = 0; i < NUM_BUFFERS; i++) {
        ret = pio_sm_xfer_data(pio, g_sm, PIO_DIR_FROM_SM, g_bufferBytes, nullptr);
        if (ret < 0) {
            debug_log::report("error", "platform", -1, "DIN sampler: cannot queue a DMA buffer: %s", strerror(-ret));
            return false;
        }
    }

    if (pio_get_error(pio)) {
        debug_log::report("error", "platform", -1, "DIN sampler: PIO configuration failed");
        return false;
    }

    pio_sm_set_enabled(pio, g_sm, true);
    return true;
}

// the PIO and the sampler thread, at g_divider with g_bufferBytes
static bool runSampler() {
    if (!startPio()) {
        stopSampler();
        return false;
    }

    // The thread takes only the wake signal: on the kernel 6.18.50 a signal
    // during its read (SIGTERM to bb3-plus) ends the read with ETIMEDOUT. It
    // starts with all of them blocked (inherited) and unblocks the wake
    // signal.
    sigset_t allSignals, mask;
    sigfillset(&allSignals);
    pthread_sigmask(SIG_BLOCK, &allSignals, &mask);
    g_stop.store(false);
    g_threadEnded.store(false);
    g_gotSamples.store(false);
    g_startTime = nowSeconds();
    g_thread = new std::thread(samplerThread, g_pio, g_sm, g_bufferBytes);
    pthread_sigmask(SIG_SETMASK, &mask, nullptr);

    DebugLog(debug_log::LEVEL_MODULE, "din", "sampler: state machine %d, program at %u, divider %u, %g S/s, DMA %u x %u bytes",
        g_sm, g_programOffset, (unsigned)g_divider, 1 / g_period, NUM_BUFFERS, (unsigned)g_bufferBytes);
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// the sync pulses (control thread)

template <typename T>
struct SyncQueue {
    T items[MAX_SYNCS];
    uint32_t first = 0;
    uint32_t count = 0;

    void clear() {
        count = 0;
    }
    T &front() {
        return items[first];
    }
    void pop() {
        first = (first + 1) % MAX_SYNCS;
        count--;
    }
    // the oldest is dropped when it is full
    void push(const T &item) {
        if (count == MAX_SYNCS) {
            pop();
        }
        items[(first + count) % MAX_SYNCS] = item;
        count++;
    }
};

struct SyncPulse {
    uint32_t syncSeq;
    double time;
};

struct SyncPosition {
    uint32_t syncSeq;
    uint32_t seq;
    float fraction;
};

static SyncQueue<SyncPulse> g_syncPulses;
static SyncQueue<SyncPosition> g_syncPositions;

// DIB_SYNC in the last reading read, if there was one since the start
static bool g_syncLevelKnown;
static bool g_syncLevel;
static uint64_t g_syncLevelSeq;

static void clearSync() {
    g_syncPulses.clear();
    g_syncPositions.clear();
    g_syncLevelKnown = false;
}

// the time of the reading position (with g_ringMutex locked)
static double getReadingTime(double position) {
    if (g_haveAnchor) {
        return g_anchorTime - ((double)g_anchorSeq - position) * g_period;
    }
    return g_startTime + position * g_period;
}

// A rising edge of DIB_SYNC between the readings low and high: the position
// of the pulse is between them (the middle of the gap if readings were lost).
// The pulses before it without an edge are dropped (their readings were
// lost).
static void onSyncEdge(uint64_t low, uint64_t high) {
    double middle = ((double)low + (double)high) / 2;
    double time = getReadingTime(middle);
    while (g_syncPulses.count > 0 && g_syncPulses.front().time < time - SYNC_TIME_TOLERANCE) {
        g_syncPulses.pop();
    }
    if (g_syncPulses.count == 0 || g_syncPulses.front().time > time + SYNC_TIME_TOLERANCE) {
        return;
    }
    // a reading is taken in the middle of its period (the reading n spans the
    // positions n to n + 1, platform.h)
    double position = middle + 0.5;
    double reading = floor(position);
    g_syncPositions.push(SyncPosition{ g_syncPulses.front().syncSeq, (uint32_t)(uint64_t)reading, (float)(position - reading) });
    g_syncPulses.pop();
}

// The readings read from seq on (the raw samples): the rising edges of
// DIB_SYNC, then the pulses that should have had an edge by the last one
// are dropped.
static void findSyncEdges(uint64_t seq, uint32_t position, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        bool level = (g_ring[position] & SYNC_SAMPLE_BIT) != 0;
        if (level && g_syncLevelKnown && !g_syncLevel) {
            onSyncEdge(g_syncLevelSeq, seq + i);
        }
        g_syncLevelKnown = true;
        g_syncLevel = level;
        g_syncLevelSeq = seq + i;
        if (++position == RING_SIZE) {
            position = 0;
        }
    }

    if (count > 0) {
        double time = getReadingTime((double)g_syncLevelSeq);
        while (g_syncPulses.count > 0 && g_syncPulses.front().time < time - SYNC_TIME_TOLERANCE) {
            g_syncPulses.pop();
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

// No samples (no words, or none with consecutive counters) since the start:
// the sampler starts again. A start whose DMA got no words was seen once on
// the kernel 6.18.50 (its read didn't end), the next start worked.
static void checkSamples() {
    if (!g_thread || g_gotSamples.load() || nowSeconds() - g_startTime < NO_SAMPLES_TIMEOUT) {
        return;
    }
    stopSampler();
    clearRing();
    clearSync();
    if (g_stuck) {
        return;
    }
    if (g_restarts >= MAX_RESTARTS) {
        debug_log::report("error", "platform", -1, "DIN sampler: no samples from the PIO after %u starts, the sampler is off", g_restarts + 1);
        return;
    }
    g_restarts++;
    debug_log::report("error", "platform", -1, "DIN sampler: no samples from the PIO, starting it again");
    runSampler();
}

////////////////////////////////////////////////////////////////////////////////

int getDinSamplerInputs(uint8_t pins[NUM_DIN_SAMPLER_INPUTS]) {
    if (!g_inputsChecked) {
        g_inputsChecked = true;

        for (uint8_t pin = DIN1; pin < DIN1 + NUM_DIN_SAMPLER_INPUTS; pin++) {
            unsigned gpio = io_port_getGpio(pin);
            unsigned bit = (gpio + 32 - IN_BASE) % 32;
            if (gpio < NUM_PIO_GPIOS && bit < IN_COUNT) {
                g_inputPins[g_numInputs] = pin;
                g_inputSampleBits[g_numInputs] = (uint8_t)bit;
                g_numInputs++;
            }
        }

        if (g_numInputs > 0) {
            // the device is there and bb3-plus may use it (the gpio group)
            PIO pio = pio_open(0);
            if (PIO_IS_ERR(pio)) {
                debug_log::report("warning", "platform", -1, "DIN sampler: cannot open the RP1 PIO (/dev/pio0): %s, BB3+ has no field din",
                    strerror(-PIO_ERR_VAL(pio)));
                g_numInputs = 0;
            } else {
                pio_close(pio);
            }
        }

        for (unsigned sample = 0; sample < 256; sample++) {
            uint8_t reading = 0;
            for (int i = 0; i < g_numInputs; i++) {
                if (sample & (1u << g_inputSampleBits[i])) {
                    reading |= 1 << i;
                }
            }
            g_readingOfSample[sample] = reading;
        }

        if (g_numInputs > 0) {
            g_wakeSignal = SIGRTMIN;
            struct sigaction action;
            memset(&action, 0, sizeof(action));
            action.sa_handler = onWakeSignal;
            sigemptyset(&action.sa_mask);
            // no SA_RESTART: the read returns
            action.sa_flags = 0;
            sigaction(g_wakeSignal, &action, nullptr);
        }
    }

    for (int i = 0; i < g_numInputs; i++) {
        pins[i] = g_inputPins[i];
    }
    return g_numInputs;
}

float getDinSamplerMaxRate() {
    return g_numInputs > 0 ? MAX_RATE : 0;
}

float startDinSampler(float period) {
    stopSampler();
    clearRing();
    clearSync();

    if (g_numInputs == 0 || g_stuck || !(period > 0)) {
        return 0;
    }

    // clk_sys of the RP1 (clock_get_hz of piolib)
    double clock = 200e6;
    double samplePeriod = period < MAX_PERIOD ? period : MAX_PERIOD;
    double divider = floor(samplePeriod * clock / CYCLES_PER_SAMPLE + 0.5);
    double minDivider = ceil(clock / (CYCLES_PER_SAMPLE * MAX_RATE));
    if (!(divider >= minDivider)) {
        divider = minDivider;
    }
    g_divider = (uint32_t)divider;
    g_period = g_divider * CYCLES_PER_SAMPLE / clock;

    double bufferBytes = 1 / g_period / 2 * BUFFER_TIME * sizeof(uint32_t);
    g_bufferBytes = (uint32_t)ceil(bufferBytes / BUFFER_BYTES_STEP) * BUFFER_BYTES_STEP;
    if (g_bufferBytes > MAX_BUFFER_BYTES) {
        g_bufferBytes = MAX_BUFFER_BYTES;
    }

    g_restarts = 0;
    if (!runSampler()) {
        return 0;
    }
    return (float)g_period;
}

uint32_t readDinSampler(uint8_t *readings, uint32_t maxCount, uint32_t &seq) {
    checkSamples();

    std::lock_guard<std::mutex> lock(g_ringMutex);
    if (g_numRuns == 0 || maxCount == 0) {
        return 0;
    }

    Run &run = g_runs[g_firstRun];
    uint32_t count = run.count < maxCount ? (uint32_t)run.count : maxCount;
    seq = (uint32_t)run.seq;

    uint32_t position = (uint32_t)(g_ringRead % RING_SIZE);
    findSyncEdges(run.seq, position, count);
    for (uint32_t i = 0; i < count; i++) {
        readings[i] = g_readingOfSample[g_ring[position]];
        if (++position == RING_SIZE) {
            position = 0;
        }
    }

    run.seq += count;
    run.count -= count;
    g_ringRead += count;
    if (run.count == 0) {
        g_firstRun = (g_firstRun + 1) % MAX_RUNS;
        g_numRuns--;
    }
    return count;
}

void onDinSamplerSyncPulse(uint32_t syncSeq) {
    if (g_thread) {
        g_syncPulses.push(SyncPulse{ syncSeq, nowSeconds() });
    }
}

bool readDinSamplerSync(uint32_t &syncSeq, uint32_t &seq, float &fraction) {
    if (g_syncPositions.count == 0) {
        return false;
    }
    const SyncPosition &position = g_syncPositions.front();
    syncSeq = position.syncSeq;
    seq = position.seq;
    fraction = position.fraction;
    g_syncPositions.pop();
    return true;
}

} // namespace platform
} // namespace eez
