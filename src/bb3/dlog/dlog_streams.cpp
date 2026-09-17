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

// The rows of a recording from the field sample streams of the modules.
//
// All the columns are read from the field sample streams (see "Field sample
// streams" in module_protocol.md): U and I of a power channel (P is U * I),
// the analog inputs and the digital input pins (a bit field). A module sends
// every reading of a field, at a rate it picks from the period BB3+ asks for
// (the dlog period, or shorter if the YT history of the slot needs it), and
// BB3+ makes the rows: a row is the average of the readings in it, or the
// reading at its middle if the readings are slower than the rows.
//
// All the streams start at the same sync pulse, and a row is written when all
// of them have the readings for it. The modules read on their own clocks, so
// with more than one module a sync pulse every second tells where each stream
// is, and the readings of the other streams are mapped to the rows of the
// reference stream (the fastest one, see chooseReferenceStream).
//
// Threads: everything here runs in the background thread, except the
// FieldStreamSink callbacks of DlogStream (the control thread, while it
// handles a frame from the module) and startInControlThread and
// stopInControlThread. The callbacks write the readings to the ring of the
// stream and then publish the count with a release fence; prepareStreams
// reads the count with an acquire fence and uses only the readings before it.

#include <eez/conf-internal.h>

#include <math.h>

#include <atomic>

#include <eez/core/alloc.h>

#include <bb3/dlog/dlog_streams.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/debug_log.h>
#include <bb3/event_queue.h>
#include <bb3/module/module.h>
#include <bb3/power_channels.h>
#include <bb3/tasks.h>

namespace eez {
namespace dlog_streams {

using dlog_record::DlogItem;
using dlog_record::Parameters;

// readings kept per stream, 4 s at 128 kSPS: the background thread can be busy
// for that long (e.g. a file operation) before readings are lost
static const uint32_t STREAM_RING_SIZE = 1 << 19;

// a stream late with its readings is waited for until the reference is this
// many readings ahead, then its values of the rows are lost
static const uint32_t STREAM_MAX_LAG = STREAM_RING_SIZE / 2;

static const uint32_t STREAM_SYNC_INTERVAL_MS = 1000;
static const uint32_t STREAM_START_TIMEOUT_MS = 3000;
// no new readings of a stream for this long, the recording is finished (a row
// can be longer, up to dlog_record::PERIOD_MAX)
static const uint32_t STREAM_STALL_TIMEOUT_MS = 3000;

// rows written in one tick at most
static const uint32_t STREAM_MAX_ROWS_PER_TICK = 32768;

// the readings per row from the stream start are measured from this many
// seconds on, before it the nominal ratio is used
static const double STREAM_MIN_RATIO_TIME = 0.5;

// a row is the average of the readings in it if there are at least this many
// readings per row, else the reading at its middle
static const double AVERAGING_MIN_RATIO = 1.5;

// the stream period the module was asked for is shorter than the dlog period
// (the YT history needs it) if it is shorter by more than this part
static const float PERIOD_TOLERANCE = 1e-4f;

static const int MAX_STREAMS = MAX_NUM_OF_Y_AXES;
static const int NUM_SYNC_POINTS = 8;

struct DlogStream : public modules::FieldStreamSink {
    uint8_t slotIndex;
    int fieldIndex;
    // bit field: a row gets the reading at its middle, never an average
    bool bits;

    // readings received so far (the sequence number of the next one, 64 bits:
    // the u32 sequence numbers of the module wrap around, e.g. after 9 hours
    // at 128 kSPS), the last STREAM_RING_SIZE of them in the ring at
    // seq % STREAM_RING_SIZE, NAN for the lost ones
    float *values = nullptr;
    uint64_t count;
    uint32_t lostSamples;
    // stream period as produced by the module, 0 until the first readings
    float period;

    // count when the tick started (prepareStreams), the rows use only these
    // readings: the period changes before them are applied, and when it last
    // changed
    uint64_t readyCount;
    uint32_t readyCountTime;

    // the period of the readings from periodChangeSeq on changed (the module
    // changed its reading rate), set by onFieldSamples (control thread) and
    // applied by prepareStreams (background thread) when periodChangeApplied
    // differs
    uint32_t periodChangeCount;
    uint32_t periodChangeApplied;
    uint64_t periodChangeSeq;
    float periodChangePeriod;

    // the stream started at the sync pulse startSyncSeq
    bool started;
    uint32_t startSyncSeq;
    // no more readings (restarted by BB3+)
    bool lost;

    // positions (readings since the start) at the sync pulses, the newest
    // last
    struct SyncPoint {
        uint32_t syncSeq;
        double position;
    };
    SyncPoint syncPoints[NUM_SYNC_POINTS];
    uint32_t numSyncPoints;

    // the rows to the readings: position(row) = anchorPosition +
    // (row - anchorRow) * ratio, ratio is readings per row (from startRow and
    // startPosition, the row and the position at the pulse the stream started
    // at), anchorSyncSeq is the pulse of the anchor
    double startRow;
    double startPosition;
    double anchorRow;
    double anchorPosition;
    double ratio;
    uint32_t anchorSyncSeq;

    // the average of the row being made (row + 1, 0 if none): the readings
    // are added as they come, so a row can be longer than the ring (e.g. 120 s
    // of 1 ms readings), the next reading to add, the sums of the values and
    // of the weights
    uint32_t pendingRow;
    int64_t pendingNext;
    double pendingSum;
    double pendingWeight;

    // the value of the last row that has one (row + 1, 0 if none), the row is
    // written when all the streams have their values
    uint32_t doneRow;
    float doneValue;

    void reset(uint8_t slotIndex_, int fieldIndex_) {
        slotIndex = slotIndex_;
        fieldIndex = fieldIndex_;
        bits = false;
        count = 0;
        lostSamples = 0;
        period = 0;
        readyCount = 0;
        readyCountTime = 0;
        periodChangeCount = 0;
        periodChangeApplied = 0;
        periodChangeSeq = 0;
        periodChangePeriod = 0;
        started = false;
        startSyncSeq = 0;
        lost = false;
        numSyncPoints = 0;
        startRow = 0;
        startPosition = 0;
        anchorRow = 0;
        anchorPosition = 0;
        ratio = 1.0;
        anchorSyncSeq = 0;
        pendingRow = 0;
        doneRow = 0;
    }

    double position(double row) {
        return anchorPosition + (row - anchorRow) * ratio;
    }

    double rowAt(double pos) {
        return anchorRow + (pos - anchorPosition) / ratio;
    }

    // The readings from seq on have the period newPeriod: the rows map to
    // them by the new ratio from the row at seq, and the measured ratio
    // (updateAlignment) starts again from there.
    void changePeriod(uint64_t seq, float newPeriod, double rowPeriod) {
        double row = rowAt(seq);
        ratio = rowPeriod / newPeriod;
        anchorRow = startRow = row;
        anchorPosition = startPosition = (double)seq;
    }

    // The reading number of the u32 sequence number of the module, near the
    // readings received so far.
    uint64_t extend(uint32_t seq) {
        return count + (int64_t)(int32_t)(seq - (uint32_t)count);
    }

    bool findSyncPoint(uint32_t syncSeq, double &syncPosition) {
        uint32_t n = numSyncPoints < (uint32_t)NUM_SYNC_POINTS ? numSyncPoints : NUM_SYNC_POINTS;
        for (uint32_t i = 0; i < n; i++) {
            const SyncPoint &point = syncPoints[(numSyncPoints - 1 - i) % NUM_SYNC_POINTS];
            if (point.syncSeq == syncSeq) {
                syncPosition = point.position;
                return true;
            }
        }
        return false;
    }

    void onFieldSamples(uint32_t seq32, const float *samples, uint32_t n, float period_) override {
        uint64_t seq = extend(seq32);
        if (period != 0 && period_ != period) {
            periodChangeSeq = seq;
            periodChangePeriod = period_;
            std::atomic_thread_fence(std::memory_order_release);
            periodChangeCount++;
        }
        period = period_;

        if (seq != count) {
            if (seq > count) {
                uint64_t gap = seq - count;
                lostSamples += (uint32_t)gap;
                if (gap > STREAM_RING_SIZE) {
                    count = seq - STREAM_RING_SIZE;
                    gap = STREAM_RING_SIZE;
                }
                for (uint64_t i = 0; i < gap; i++) {
                    values[(count + i) % STREAM_RING_SIZE] = NAN;
                }
                count = seq;
            } else {
                // already received
                uint64_t skip = count - seq;
                if (skip >= n) {
                    return;
                }
                samples += skip;
                n -= (uint32_t)skip;
            }
        }

        for (uint32_t i = 0; i < n; i++) {
            values[(count + i) % STREAM_RING_SIZE] = samples[i];
        }
        // the readings (and a period change) before the count
        std::atomic_thread_fence(std::memory_order_release);
        count += n;
    }

    void onFieldSync(uint32_t syncSeq, uint32_t seq32, float fraction, bool started_) override {
        uint64_t seq = extend(seq32);
        if (started_) {
            started = true;
            startSyncSeq = syncSeq;
            anchorSyncSeq = syncSeq;
        }
        SyncPoint &point = syncPoints[numSyncPoints % NUM_SYNC_POINTS];
        point.syncSeq = syncSeq;
        point.position = (double)seq + fraction;
        numSyncPoints++;
    }

    void onFieldStreamLost() override {
        lost = true;
    }

    // Adds the readings from pendingNext up to the reading end (not included)
    // to the row p0 .. p1, each weighted by the part of it in the row. The
    // lost readings (NAN, or no longer in the ring) are left out.
    void addPendingSamples(int64_t end, double p0, double p1) {
        for (int64_t i = pendingNext; i < end; i++) {
            double w = MIN(p1, (double)(i + 1)) - MAX(p0, (double)i);
            if (w > 0 && (int64_t)count - i <= (int64_t)STREAM_RING_SIZE) {
                float sample = values[i % STREAM_RING_SIZE];
                if (!isNaN(sample)) {
                    pendingSum += sample * w;
                    pendingWeight += w;
                }
            }
        }
        if (end > pendingNext) {
            pendingNext = end;
        }
    }

    // The value of the stream for the row: the average of the valid readings
    // in the row if there are more of them, else the reading at the middle of
    // the row (dropped or repeated as the clocks drift), NAN if lost. Returns
    // false if the readings for it are not received yet, unless force (then
    // NAN).
    bool getRowValue(uint32_t row, bool force, float &value) {
        if (doneRow == row + 1) {
            value = doneValue;
            return true;
        }
        if (!computeRowValue(row, force, value)) {
            return false;
        }
        doneRow = row + 1;
        doneValue = value;
        return true;
    }

    bool computeRowValue(uint32_t row, bool force, float &value) {
        value = NAN;
        if (lost) {
            return true;
        }

        double p0 = position(row);
        double p1 = position(row + 1.0);

        // the first row can start before the first reading of the stream
        if (p0 < 0 && p1 > 0) {
            p0 = 0;
        }

        if (ratio > AVERAGING_MIN_RATIO && !bits) {
            if (pendingRow != row + 1) {
                pendingRow = row + 1;
                pendingNext = (int64_t)floor(p0);
                pendingSum = 0;
                pendingWeight = 0;
                if (pendingNext < 0) {
                    // before the stream start
                    pendingRow = 0;
                    return true;
                }
            }

            // the readings received so far, but the last two only with the
            // final p1 (it can still move a little with the alignment)
            int64_t i1 = (int64_t)ceil(p1);
            int64_t received = (int64_t)readyCount < i1 - 2 ? (int64_t)readyCount : i1 - 2;
            addPendingSamples(received, p0, p1);

            if (i1 > (int64_t)readyCount) {
                if (!force) {
                    return false;
                }
                pendingRow = 0;
                return true;
            }

            addPendingSamples(i1, p0, p1);
            value = pendingWeight > 0 ? (float)(pendingSum / pendingWeight) : NAN;
            pendingRow = 0;
            return true;
        }

        int64_t i = (int64_t)floor((p0 + p1) / 2);
        if (i >= (int64_t)readyCount) {
            return force;
        }
        if (i >= 0 && (int64_t)count - i <= (int64_t)STREAM_RING_SIZE) {
            value = values[i % STREAM_RING_SIZE];
        }
        return true;
    }
};

enum StreamState {
    STREAM_IDLE,
    // startInControlThread starts the streams (at the next tick if the sync
    // is busy)
    STREAM_STARTING,
    // waits for the streams to start (FIELD_SYNC) and the first readings
    STREAM_WAITING,
    STREAM_RUNNING
};

static StreamState g_streamState = STREAM_IDLE;

static DlogStream g_streams[MAX_STREAMS];
static int g_numStreams;
static bool g_streamSlots[NUM_SLOTS];
static int g_numStreamModules;

// the columns: the stream (index in g_streams) of each column, the second one
// for P (U * I, -1 if not), and the bit of a digital input pin column (-1 if
// not)
static int g_numColumns;
static int8_t g_columnStream[MAX_NUM_OF_Y_AXES];
static int8_t g_columnStream2[MAX_NUM_OF_Y_AXES];
static int8_t g_columnBit[MAX_NUM_OF_Y_AXES];

// the period and the duration asked for
static float g_period;
static float g_duration;

// period asked for the reference stream (g_streams[0])
static float g_referenceStreamPeriod;
// the period of the rows, 0 until known (STREAM_RUNNING)
static double g_rowPeriod;
static uint32_t g_maxRows;
static uint32_t g_numRows;

static uint32_t g_streamStateTime;
static uint32_t g_lastSyncTime;
static bool g_samplesLostReported;

static modules::FieldStreams &getFieldStreams(const DlogStream &stream) {
    return modules::getModule(stream.slotIndex)->fieldStreams;
}

// Index in g_streams of the sampled field of the module in the slot, added
// if needed, -1 if there are no more streams or no memory for the readings.
static int findOrAddStream(int slotIndex, int fieldIndex) {
    for (int i = 0; i < g_numStreams; i++) {
        if (g_streams[i].slotIndex == slotIndex && g_streams[i].fieldIndex == fieldIndex) {
            return i;
        }
    }

    if (g_numStreams == MAX_STREAMS) {
        return -1;
    }

    DlogStream &stream = g_streams[g_numStreams];
    if (!stream.values) {
        // kept for the next recordings
        stream.values = (float *)alloc(STREAM_RING_SIZE * sizeof(float), 0x5d1e6a0b);
        if (!stream.values) {
            return -1;
        }
    }
    stream.reset(slotIndex, fieldIndex);

    if (!g_streamSlots[slotIndex]) {
        g_streamSlots[slotIndex] = true;
        g_numStreamModules++;
    }

    return g_numStreams++;
}

// the stream of the measurement of the channel
static int findOrAddStream(const DlogItem &dlogItem, bb3_measurement_t measurement) {
    auto fieldStream = dlog_record::findMeasurementStream(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex}, measurement);
    return fieldStream ? findOrAddStream(dlogItem.slotIndex, fieldStream->fieldIndex) : -1;
}

// The rows are the readings of the reference stream (g_streams[0]) or their
// averages, so it is the stream with the shortest period. Not a bit field if
// possible: it is always at its max sample rate (the YT history shows each
// change), the dlog period can be shorter or longer.
static void chooseReferenceStream(float period) {
    int reference = 0;
    float referencePeriod = 0;
    for (int i = 0; i < g_numStreams; i++) {
        float streamPeriod = getFieldStreams(g_streams[i]).getDlogPeriod(g_streams[i].fieldIndex, period);
        if (i == 0 ||
            (g_streams[reference].bits && !g_streams[i].bits) ||
            (g_streams[reference].bits == g_streams[i].bits && streamPeriod < referencePeriod)
        ) {
            reference = i;
            referencePeriod = streamPeriod;
        }
    }

    if (reference == 0) {
        return;
    }

    DlogStream stream = g_streams[0];
    g_streams[0] = g_streams[reference];
    g_streams[reference] = stream;

    for (int i = 0; i < g_numColumns; i++) {
        if (g_columnStream[i] == 0) {
            g_columnStream[i] = reference;
        } else if (g_columnStream[i] == reference) {
            g_columnStream[i] = 0;
        }
        if (g_columnStream2[i] == 0) {
            g_columnStream2[i] = reference;
        } else if (g_columnStream2[i] == reference) {
            g_columnStream2[i] = 0;
        }
    }
}

bool init(const Parameters &parameters) {
    g_numStreams = 0;
    g_numStreamModules = 0;
    for (int i = 0; i < NUM_SLOTS; i++) {
        g_streamSlots[i] = false;
    }

    g_numColumns = parameters.numDlogItems;
    for (int i = 0; i < parameters.numDlogItems; i++) {
        auto &dlogItem = parameters.dlogItems[i];
        g_columnStream[i] = -1;
        g_columnStream2[i] = -1;
        g_columnBit[i] = -1;

        if (!power_channels::isPowerChannel(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex})) {
            // the value of an analog input or the pins of a digital input
            if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_U || dlogItem.resourceType == DLOG_RESOURCE_TYPE_I) {
                g_columnStream[i] = findOrAddStream(dlogItem, BB3_MEASUREMENT_ANALOG);
            } else if (dlogItem.resourceType >= DLOG_RESOURCE_TYPE_DIN0 && dlogItem.resourceType <= DLOG_RESOURCE_TYPE_DIN7) {
                g_columnStream[i] = findOrAddStream(dlogItem, BB3_MEASUREMENT_DIGITAL);
                if (g_columnStream[i] != -1) {
                    g_columnBit[i] = dlogItem.resourceType - DLOG_RESOURCE_TYPE_DIN0;
                    g_streams[g_columnStream[i]].bits = true;
                }
            }
        } else if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_U) {
            g_columnStream[i] = findOrAddStream(dlogItem, BB3_MEASUREMENT_VOLTAGE);
        } else if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_I) {
            g_columnStream[i] = findOrAddStream(dlogItem, BB3_MEASUREMENT_CURRENT);
        } else if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_P) {
            // P = U * I
            g_columnStream[i] = findOrAddStream(dlogItem, BB3_MEASUREMENT_VOLTAGE);
            g_columnStream2[i] = findOrAddStream(dlogItem, BB3_MEASUREMENT_CURRENT);
            if (g_columnStream2[i] == -1) {
                return false;
            }
        }

        if (g_columnStream[i] == -1) {
            return false;
        }
    }

    chooseReferenceStream(parameters.period);

    return true;
}

static void samplesLost() {
    if (!g_samplesLostReported) {
        g_samplesLostReported = true;
        event_queue::pushEvent(event_queue::EVENT_WARNING_DLOG_SAMPLES_LOST);
    }
}

void start(float period, float duration) {
    g_period = period;
    g_duration = duration;
    g_rowPeriod = 0;
    g_maxRows = 0;
    g_numRows = 0;
    g_samplesLostReported = false;
    g_streamState = STREAM_STARTING;
}

// FIELD_STREAMs to the modules and the sync that starts the streams.
void startInControlThread() {
    if (g_streamState != STREAM_STARTING || !modules::isSyncIdle()) {
        return;
    }

    for (int i = 0; i < g_numStreams; i++) {
        DlogStream &stream = g_streams[i];
        float period = getFieldStreams(stream).startDlog(stream.fieldIndex, &stream, g_period);
        if (i == 0) {
            g_referenceStreamPeriod = period;
        }
    }

    bool slots[NUM_SLOTS];
    memcpy(slots, g_streamSlots, sizeof(slots));
    modules::sendSync(slots);

    g_streamState = STREAM_WAITING;
    g_streamStateTime = millis();
}

// After it no FieldStreamSink callback comes: the control thread calls them.
void stopInControlThread() {
    for (int i = 0; i < g_numStreams; i++) {
        getFieldStreams(g_streams[i]).stopDlog(g_streams[i].fieldIndex);
    }
    g_streamState = STREAM_IDLE;
}

void stop() {
    if (g_streamState == STREAM_WAITING || g_streamState == STREAM_RUNNING) {
        sendMessageToControlThread(CONTROL_MESSAGE_DLOG_STOP_STREAMS);
    }
    g_streamState = STREAM_IDLE;
}

// All the streams started and their periods are known: the rows can be
// written.
static bool initRows() {
    DlogStream &reference = g_streams[0];

    for (int i = 0; i < g_numStreams; i++) {
        if (!g_streams[i].lost && (!g_streams[i].started || g_streams[i].period == 0)) {
            return false;
        }
    }

    // A row is a reading of the reference stream (the dlog period rounded to
    // the readings of the module), unless the reference stream is faster than
    // the dlog period: it was asked for a shorter period (the YT history needs
    // it), or the module reads faster than asked. Then a row is the average
    // of the readings of a dlog period.
    float dlogPeriod = g_period;
    bool averaged = g_referenceStreamPeriod < dlogPeriod * (1 - PERIOD_TOLERANCE) || reference.period * AVERAGING_MIN_RATIO < dlogPeriod;
    g_rowPeriod = averaged ? dlogPeriod : reference.period;
    if (!(g_rowPeriod > 0)) {
        return false;
    }

    for (int i = 0; i < g_numStreams; i++) {
        DlogStream &stream = g_streams[i];
        if (stream.lost) {
            continue;
        }

        stream.ratio = stream.period == reference.period && g_rowPeriod == reference.period ? 1.0 : g_rowPeriod / stream.period;
        // the period changes before are in the period already
        stream.periodChangeApplied = stream.periodChangeCount;

        // the row of the pulse the stream started at (the position of the
        // reference at it) and the position of the stream at it (the part of
        // its first reading before the pulse)
        double referencePosition;
        if (!reference.findSyncPoint(stream.startSyncSeq, referencePosition)) {
            if (stream.startSyncSeq != reference.startSyncSeq) {
                stream.lost = true;
                samplesLost();
                continue;
            }
            referencePosition = 0;
        }
        stream.startRow = reference.rowAt(referencePosition);
        if (!stream.findSyncPoint(stream.startSyncSeq, stream.startPosition)) {
            stream.startPosition = 0;
        }
        stream.anchorRow = stream.startRow;
        stream.anchorPosition = stream.startPosition;
    }

    // rows at 0, period, ... up to the duration, the period is a float
    // (rounded), so a duration of a whole number of periods counts as such
    double periods = g_duration / g_rowPeriod;
    double nearest = floor(periods + 0.5);
    if (fabs(periods - nearest) <= periods * 1e-6) {
        periods = nearest;
    }
    g_maxRows = (uint32_t)floor(periods) + 1;

    return true;
}

// The readings the rows of this tick use, after the period changes before
// them. Returns false if a stream has no new readings for
// STREAM_STALL_TIMEOUT_MS.
static bool prepareStreams() {
    uint32_t now = millis();
    bool ok = true;
    for (int i = 0; i < g_numStreams; i++) {
        DlogStream &stream = g_streams[i];
        uint64_t count = stream.count;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (stream.periodChangeApplied != stream.periodChangeCount) {
            stream.periodChangeApplied = stream.periodChangeCount;
            if (!stream.lost) {
                stream.changePeriod(stream.periodChangeSeq, stream.periodChangePeriod, g_rowPeriod);
            }
        }
        if (count != stream.readyCount) {
            stream.readyCount = count;
            stream.readyCountTime = now;
        } else if (!stream.lost && now - stream.readyCountTime >= STREAM_STALL_TIMEOUT_MS) {
            ok = false;
        }
    }
    return ok;
}

// The positions of the streams at the newest sync pulse correct their
// mapping to the rows.
static void updateAlignment() {
    DlogStream &reference = g_streams[0];
    for (int i = 1; i < g_numStreams; i++) {
        DlogStream &stream = g_streams[i];
        if (stream.lost || stream.numSyncPoints == 0) {
            continue;
        }

        const DlogStream::SyncPoint &point = stream.syncPoints[(stream.numSyncPoints - 1) % NUM_SYNC_POINTS];
        if (point.syncSeq == stream.anchorSyncSeq) {
            continue;
        }

        double referencePosition;
        if (!reference.findSyncPoint(point.syncSeq, referencePosition)) {
            // not received yet
            continue;
        }

        double row = reference.rowAt(referencePosition);
        if ((row - stream.startRow) * g_rowPeriod >= STREAM_MIN_RATIO_TIME) {
            stream.ratio = (point.position - stream.startPosition) / (row - stream.startRow);
        }
        stream.anchorRow = row;
        stream.anchorPosition = point.position;
        stream.anchorSyncSeq = point.syncSeq;
    }
}

// The rows all the streams have the readings for, false if writeRow refused
// one.
static bool writeRows() {
    DlogStream &reference = g_streams[0];

    uint32_t numRows = 0;
    while (g_numRows < g_maxRows && numRows < STREAM_MAX_ROWS_PER_TICK) {
        uint32_t row = g_numRows;

        float values[MAX_STREAMS];
        bool ready = reference.getRowValue(row, false, values[0]);

        // the reference is too far ahead, the late streams lose the row
        bool force = ready && (reference.lost || (double)reference.readyCount - reference.position(row) > STREAM_MAX_LAG * reference.ratio);

        // all the streams, also while the reference waits: a stream adds the
        // readings of a long row as they come
        for (int i = 1; i < g_numStreams; i++) {
            if (!g_streams[i].getRowValue(row, force, values[i])) {
                ready = false;
            }
        }
        if (!ready) {
            break;
        }

        float columnValues[MAX_NUM_OF_Y_AXES];
        for (int i = 0; i < g_numColumns; i++) {
            float value = values[g_columnStream[i]];
            if (g_columnStream2[i] != -1) {
                value *= values[g_columnStream2[i]];
            }
            if (isNaN(value)) {
                samplesLost();
            } else if (g_columnBit[i] != -1) {
                value = ((int)value >> g_columnBit[i]) & 1;
            }
            columnValues[i] = value;
        }

        if (!dlog_record::writeRow(columnValues)) {
            return false;
        }

        ++g_numRows;
        ++numRows;
    }

    return true;
}

Result tick() {
    uint32_t now = millis();

    if (g_streamState == STREAM_STARTING) {
        sendMessageToControlThread(CONTROL_MESSAGE_DLOG_START_STREAMS);
        return RESULT_RECORDING;
    }

    if (g_streamState == STREAM_WAITING) {
        if (!initRows()) {
            if (now - g_streamStateTime >= STREAM_START_TIMEOUT_MS) {
                debug_log::report("warning", "dlog", -1, "DLOG: the field streams didn't start");
                samplesLost();
                return RESULT_NO_SAMPLES;
            }
            return RESULT_RECORDING;
        }

        g_streamState = STREAM_RUNNING;
        g_lastSyncTime = now;
        for (int i = 0; i < g_numStreams; i++) {
            g_streams[i].readyCountTime = now;
        }

        dlog_record::setRowPeriod(g_rowPeriod);
    }

    if (g_streamState != STREAM_RUNNING) {
        return RESULT_RECORDING;
    }

    // with more modules each on its own clock
    if (g_numStreamModules > 1 && now - g_lastSyncTime >= STREAM_SYNC_INTERVAL_MS) {
        modules::requestSync(g_streamSlots);
        g_lastSyncTime = now;
    }

    for (int i = 0; i < g_numStreams; i++) {
        if (g_streams[i].lostSamples > 0 || g_streams[i].lost) {
            samplesLost();
        }
    }

    bool receiving = prepareStreams();
    updateAlignment();
    if (!writeRows()) {
        return RESULT_WRITE_ERROR;
    }

    if (g_numRows >= g_maxRows) {
        return RESULT_FINISHED;
    }

    if (!receiving) {
        debug_log::report("warning", "dlog", -1, "DLOG: no samples from the field streams");
        samplesLost();
        return RESULT_NO_SAMPLES;
    }

    return RESULT_RECORDING;
}

} // namespace dlog_streams
} // namespace eez
