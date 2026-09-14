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

#include <eez/conf-internal.h>

#include <math.h>
#include <assert.h>

#include <atomic>

#include <eez/core/alloc.h>

#include <bb3/labels-and-colors/labels-and-colors.h>
#include <eez/core/sound.h>
#include <bb3/system.h>

#include <bb3/firmware.h>
#include <bb3/datetime.h>
#include <bb3/sd_card.h>
#include <bb3/io_pins.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/event_queue.h>
#include <bb3/gui/app_context.h>

#include <bb3/scpi/scpi.h>

#include <eez/gui/widgets/yt_graph.h>

#include <eez/fs/fs.h>

#include <bb3/memory.h>

#include <bb3/module/module.h>
#include <bb3/debug_log.h>
#include <bb3/module/module-scpi-client.h>

//uint32_t g_debugVar1;
//uint32_t g_debugVar2;
//uint32_t g_debugVar3;

namespace eez {

using namespace scpi;

namespace dlog_record {

////////////////////////////////////////////////////////////////////////////////

static modules::FieldStream *findMeasurement(ChannelAddress channelAddress, uint8_t measurement) {
    auto module = modules::getModule(channelAddress.slotIndex);
    return module ? module->fieldStreams.findMeasurement(channelAddress.subchannelIndex, measurement) : nullptr;
}

int getNumResources(ChannelAddress channelAddress) {
    if (power_channels::isPowerChannel(channelAddress)) {
        // U, I and P = U * I
        bool sampled = findMeasurement(channelAddress, BB3_MEASUREMENT_VOLTAGE) && findMeasurement(channelAddress, BB3_MEASUREMENT_CURRENT);
        return sampled ? 3 : 0;
    }
    if (findMeasurement(channelAddress, BB3_MEASUREMENT_DIGITAL)) {
        return modules::NUM_DIGITAL_PINS;
    }
    return findMeasurement(channelAddress, BB3_MEASUREMENT_ANALOG) ? 1 : 0;
}

DlogResourceType getResourceType(ChannelAddress channelAddress, int resourceIndex) {
    if (power_channels::isPowerChannel(channelAddress)) {
        static const DlogResourceType RESOURCE_TYPES[] = { DLOG_RESOURCE_TYPE_U, DLOG_RESOURCE_TYPE_I, DLOG_RESOURCE_TYPE_P };
        return RESOURCE_TYPES[resourceIndex];
    }
    if (findMeasurement(channelAddress, BB3_MEASUREMENT_DIGITAL)) {
        return (DlogResourceType)(DLOG_RESOURCE_TYPE_DIN0 + resourceIndex);
    }
    auto analogInput = findMeasurement(channelAddress, BB3_MEASUREMENT_ANALOG);
    if (analogInput) {
        return analogInput->unit == UNIT_AMPER ? DLOG_RESOURCE_TYPE_I : DLOG_RESOURCE_TYPE_U;
    }
    return DLOG_RESOURCE_TYPE_NONE;
}

const char *getResourceLabel(ChannelAddress channelAddress, int resourceIndex) {
    static char g_label[20];

    int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
    if (powerChannelIndex != -1) {
        static const char *RESOURCE_LABELS[] = { "U", "I", "P" };
        snprintf(g_label, sizeof(g_label), "%s %s", labels_and_colors::getChannelLabelOrDefault(channelAddress), RESOURCE_LABELS[resourceIndex]);
    } else if (findMeasurement(channelAddress, BB3_MEASUREMENT_DIGITAL)) {
        snprintf(g_label, sizeof(g_label), "%s %d", labels_and_colors::getChannelLabelOrDefault(channelAddress), resourceIndex + 1);
    } else {
        snprintf(g_label, sizeof(g_label), "%s", labels_and_colors::getChannelLabelOrDefault(channelAddress));
    }
    return g_label;
}

// The Y axis range of a column: the limits of the power channel, the range the
// analog input uses now (not from the control thread).
static void getYAxisRange(const dlog_view::DlogItem &dlogItem, dlog_file::Range &range) {
    using modules::ScpiArg;

    ChannelAddress channelAddress(dlogItem.slotIndex, dlogItem.subchannelIndex);
    modules::ScpiClient scpi(channelAddress);

    range.min = 0;
    range.max = 0;

    if (!power_channels::isPowerChannel(channelAddress)) {
        scpi.queryNumber(dlogItem.resourceType == DLOG_RESOURCE_TYPE_I ? "SENS:CURR:RANG:UPP?" : "SENS:VOLT:RANG:UPP?", range.max);
        range.min = -range.max;
    } else if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_U) {
        scpi.queryNumber("VOLT?", { ScpiArg::MINIMUM }, range.min);
        scpi.queryNumber("VOLT?", { ScpiArg::MAXIMUM }, range.max);
    } else if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_I) {
        scpi.queryNumber("CURR?", { ScpiArg::MINIMUM }, range.min);
        scpi.queryNumber("CURR?", { ScpiArg::MAXIMUM }, range.max);
    } else {
        scpi.queryNumber("POW:LIM?", { ScpiArg::MAXIMUM }, range.max);
    }
}

////////////////////////////////////////////////////////////////////////////////

#define CHUNK_SIZE (64 * 1024)

#define CONF_DLOG_SYNC_FILE_TIME_MS 10000

#define CONF_WRITE_TIMEOUT_MS 1000
#define CONF_WRITE_FLUSH_TIMEOUT_MS 10000

enum Event {
    EVENT_INITIATE,
    EVENT_INITIATE_TRACE,
    EVENT_START,
    EVENT_TRIGGER,
    EVENT_TOGGLE_START,
    EVENT_TOGGLE_STOP,
    EVENT_FINISH,
    EVENT_ABORT,
    EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR_MASTER,
    EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR_SLAVE,
    EVENT_ABORT_AFTER_MASS_STORAGE_ERROR,
    EVENT_RESET
};

dlog_view::Parameters g_recordingParameters;

dlog_view::Recording g_activeRecording; 

State g_state = STATE_IDLE;
bool g_inStateTransition;
static int g_stateTransitionError;

// This variable is true if data logging is initiated
// with the SCPI command `INITiate:DLOG:TRACe`.
bool g_traceInitiated;

static uint32_t g_countingStarted;
static double g_currentTime;

static unsigned int g_lastSavedBufferIndex;
static uint32_t g_lastSavedBufferTickCount;

dlog_file::Writer g_writer;

static uint8_t *g_saveBuffer;

////////////////////////////////////////////////////////////////////////////////

static float getValue(uint32_t rowIndex, uint8_t columnIndex, float *max) {
	auto rowData = DLOG_RECORD_BUFFER + (g_activeRecording.dataOffset + 
            rowIndex * g_activeRecording.numBytesPerRow
		) % DLOG_RECORD_BUFFER_SIZE;

	float value = dlog_view::isValidSample(g_activeRecording, rowData) ?
		dlog_view::getSample(g_activeRecording, rowData, columnIndex) : NAN;

    if (g_activeRecording.parameters.yAxisScaleType == dlog_file::SCALE_LOGARITHMIC) {
        float logOffset = 1 - g_activeRecording.parameters.yAxes[columnIndex].range.min;
        value = log10f(logOffset + value);
    }

    *max = value;
    return value;
}

////////////////////////////////////////////////////////////////////////////////

static File g_file;
static bool g_bookmarksFileOpened;
static File g_bookmarksIndexFile;
static File g_bookmarksTextFile;

static int fileOpen() {
    if (!g_file.open(g_recordingParameters.filePath, FILE_CREATE_ALWAYS | FILE_WRITE)) {
        event_queue::pushEvent(event_queue::EVENT_ERROR_DLOG_FILE_OPEN_ERROR);
        // TODO replace with more specific error
        return SCPI_ERROR_MASS_STORAGE_ERROR;
    }

    g_bookmarksFileOpened = false;

    return SCPI_RES_OK;
}

bool getNextWriteBuffer(const uint8_t *&buffer, uint32_t &bufferSize, bool flush) {
    buffer = nullptr;
    bufferSize = 0;

	int32_t timeDiff = millis() - g_lastSavedBufferTickCount;
	uint32_t indexDiff = (g_writer.getBufferIndex() - g_lastSavedBufferIndex);

	if (indexDiff > 0 && (flush || timeDiff >= CONF_DLOG_SYNC_FILE_TIME_MS || indexDiff >= CHUNK_SIZE)) {
		bufferSize = MIN(indexDiff, CHUNK_SIZE);
		buffer = g_saveBuffer;

		int32_t i = g_writer.getBufferIndex() - (g_lastSavedBufferIndex + DLOG_RECORD_BUFFER_SIZE);

		if (i <= 0) {
			i = 0;
		} else {
			abortAfterBufferOverflowError(0);
			return false;
		}

		if ((uint32_t)i < bufferSize) {
			uint32_t tail = (g_lastSavedBufferIndex + i) % DLOG_RECORD_BUFFER_SIZE;
			uint32_t head = (g_lastSavedBufferIndex + bufferSize) % DLOG_RECORD_BUFFER_SIZE;
			if (tail < head) {
				memcpy(g_saveBuffer + i, DLOG_RECORD_BUFFER + tail, head - tail);
			} else {
				uint32_t n = DLOG_RECORD_BUFFER_SIZE - tail;
				memcpy(g_saveBuffer, DLOG_RECORD_BUFFER + tail, n);
				if (head > 0) {
					memcpy(g_saveBuffer + n, DLOG_RECORD_BUFFER, head);
				}
			}
		}
	}

    return true;
}

// returns true if there is more data to write
void fileWrite(bool flush) {
    if (!flush && g_state != STATE_EXECUTING) {
        return;
    }

    uint32_t timeout = millis() + CONF_WRITE_TIMEOUT_MS;
    while (millis() < timeout) {
        const uint8_t *buffer = nullptr;
        uint32_t bufferSize = 0;

        if (!getNextWriteBuffer(buffer, bufferSize, flush)) {
        	return;
        }

        if (!buffer) {
            return;
        }

        int err = 0;

        //g_debugVar3 = g_lastSavedBufferIndex;
        size_t written = g_file.write(buffer, bufferSize);
        //g_debugVar3 = 0;

        if (written != bufferSize) {
            err = event_queue::EVENT_ERROR_DLOG_WRITE_ERROR;
        }

        if (!err) {
            g_file.sync();
            g_lastSavedBufferIndex += bufferSize;
            g_lastSavedBufferTickCount = millis();
        }

        if (err) {
            //DebugLog(debug_log::LEVEL_BASIC, "dlog", "write error");
            return;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

static void flushData() {
    //DebugLog(debug_log::LEVEL_BASIC, "dlog", "flush before: %d", g_bufferIndex - g_lastSavedBufferIndex);

	g_writer.flushBits();

	uint32_t timeout = millis() + CONF_WRITE_FLUSH_TIMEOUT_MS;
    while (g_lastSavedBufferIndex < g_writer.getBufferIndex() && millis() < timeout) {
		fileWrite(true);
    }

    //DebugLog(debug_log::LEVEL_BASIC, "dlog", "flush after: %d", g_bufferIndex - g_lastSavedBufferIndex);
}

////////////////////////////////////////////////////////////////////////////////

static void setState(State newState) {
    if (g_state != newState) {
        if (newState == STATE_EXECUTING) {
            setOperBits(OPER_DLOG, true);
            event_queue::pushEvent(event_queue::EVENT_INFO_DLOG_START);
        } else if (g_state == STATE_EXECUTING) {
            setOperBits(OPER_DLOG, false);
            event_queue::pushEvent(event_queue::EVENT_INFO_DLOG_FINISH);
        }

        g_state = newState;
    }
}

// The time of a recording logged with the SCPI command
// `SENSe:DLOG:TRACe[:DATA]`, the other recordings get it from their rows.
static void updateTraceTime() {
	static uint32_t g_seconds;
	static double g_subsecond;
	static uint32_t g_lastTickCountMs;

	uint32_t tickCountMs = millis();

    if (!g_countingStarted) {
        g_seconds = 0;
        g_subsecond = 0;
        g_countingStarted = true;
        g_lastTickCountMs = tickCountMs;
    }

	uint32_t diff = tickCountMs - g_lastTickCountMs;
	g_subsecond += diff / 1000.0;

	g_lastTickCountMs = tickCountMs;

    if (g_subsecond >= 1.0) {
        ++g_seconds;
        g_subsecond -= 1.0;
    }

    g_currentTime = g_seconds + g_subsecond;
}

////////////////////////////////////////////////////////////////////////////////
// Data logging from the field sample streams of the modules
//
// All the columns are read from the field sample streams: U and I of a power
// channel (P is U * I), the analog inputs and the digital input pins (a bit
// field). The module samples them at the dlog period (or faster, if the YT
// history of the slot needs it), all the streams start at the same sync
// pulse and a row is written when all of them have the samples for it. The
// modules sample on their own clocks, so with more than one module a sync
// pulse every second tells where each stream is and the samples of the other
// streams are mapped to the rows of the reference stream (the fastest one, see
// chooseReferenceStream): a sample is dropped or repeated as the clocks drift
// apart.

// samples kept per stream, 1 s at 128 kSPS
static const uint32_t STREAM_RING_SIZE = 1 << 17;

// a stream late with its samples is waited for until the reference is this
// many rows ahead, then its samples of the rows are lost
static const uint32_t STREAM_MAX_LAG = STREAM_RING_SIZE / 2;

static const uint32_t STREAM_SYNC_INTERVAL_MS = 1000;
static const uint32_t STREAM_START_TIMEOUT_MS = 3000;
// no new samples of a stream for this long, the recording is finished (a row
// can be longer, up to dlog_view::PERIOD_MAX)
static const uint32_t STREAM_STALL_TIMEOUT_MS = 3000;

// rows written in one tick at most
static const uint32_t STREAM_MAX_ROWS_PER_TICK = 32768;

// the samples per row from the stream start are measured from this many
// seconds on, before it the nominal ratio is used
static const double STREAM_MIN_RATIO_TIME = 0.5;

static const int MAX_STREAMS = MAX_NUM_OF_Y_AXES;
static const int NUM_SYNC_POINTS = 8;

struct DlogStream : public modules::FieldStreamSink {
    uint8_t slotIndex;
    int fieldIndex;
    // bit field: a row gets the sample at its middle, never an average
    bool bits;

    // samples received so far (the sequence number of the next one, 64 bits:
    // the u32 sequence numbers of the module wrap around, e.g. after 9 hours
    // at 128 kSPS), the last STREAM_RING_SIZE of them in the ring at
    // seq % STREAM_RING_SIZE, NAN for the lost ones
    float *values = nullptr;
    uint64_t count;
    uint32_t lostSamples;
    // stream period as produced by the module, 0 until the first samples
    float period;

    // count when the tick started (prepareStreams), the rows use only these
    // samples: the period changes before them are applied, and when it last
    // changed
    uint64_t readyCount;
    uint32_t readyCountTime;

    // the period of the samples from periodChangeSeq on changed (the module
    // changed its reading rate), set by onFieldSamples (module thread) and
    // applied by the dlog thread when periodChangeApplied differs
    uint32_t periodChangeCount;
    uint32_t periodChangeApplied;
    uint64_t periodChangeSeq;
    float periodChangePeriod;

    // the stream started at the sync pulse startSyncSeq
    bool started;
    uint32_t startSyncSeq;
    // no more samples (restarted by BB3+)
    bool lost;

    // positions (samples since the start) at the sync pulses, the newest
    // last
    struct SyncPoint {
        uint32_t syncSeq;
        double position;
    };
    SyncPoint syncPoints[NUM_SYNC_POINTS];
    uint32_t numSyncPoints;

    // the rows to the samples: position(row) = anchorPosition +
    // (row - anchorRow) * ratio, ratio is samples per row (from startRow and
    // startPosition, the row and the position at the pulse the stream started
    // at), anchorSyncSeq is the pulse of the anchor
    double startRow;
    double startPosition;
    double anchorRow;
    double anchorPosition;
    double ratio;
    uint32_t anchorSyncSeq;

    // the average of the row being made (row + 1, 0 if none): the samples are
    // added as they come, so a row can be longer than the ring (e.g. 120 s of
    // 1 ms samples), the next sample to add, the sums of the values and of
    // the weights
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

    // The samples from seq on have the period newPeriod: the rows map to
    // them by the new ratio from the row at seq, and the measured ratio
    // (updateAlignment) starts again from there.
    void changePeriod(uint64_t seq, float newPeriod, double rowPeriod) {
        double row = rowAt(seq);
        ratio = rowPeriod / newPeriod;
        anchorRow = startRow = row;
        anchorPosition = startPosition = (double)seq;
    }

    // The sample number of the u32 sequence number of the module, near the
    // samples received so far.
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
        // the samples (and a period change) before the count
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

    // Adds the samples from pendingNext up to the sample end (not included)
    // to the row p0 .. p1, each weighted by the part of it in the row. The
    // lost samples (NAN, or no longer in the ring) are left out.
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

    // The value of the stream for the row: the average of the valid samples in
    // the row if there are more of them, else the sample at the middle of the
    // row (dropped or repeated as the clocks drift), NAN if lost. Returns false
    // if the samples for it are not received yet, unless force (then NAN).
    bool getValue(uint32_t row, bool force, float &value) {
        if (doneRow == row + 1) {
            value = doneValue;
            return true;
        }
        if (!getNewValue(row, force, value)) {
            return false;
        }
        doneRow = row + 1;
        doneValue = value;
        return true;
    }

    bool getNewValue(uint32_t row, bool force, float &value) {
        value = NAN;
        if (lost) {
            return true;
        }

        double p0 = position(row);
        double p1 = position(row + 1.0);

        // the first row can start before the first sample of the stream
        if (p0 < 0 && p1 > 0) {
            p0 = 0;
        }

        if (ratio > 1.5 && !bits) {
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

            // the samples received so far, but the last two only with the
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
    // the control thread starts the streams
    STREAM_STARTING,
    // waits for the streams to start (FIELD_SYNC) and the first samples
    STREAM_WAITING,
    STREAM_RUNNING
};

// set by doStartImmediately (background thread) when it is STREAM_IDLE,
// the control thread does the rest
static std::atomic<int> g_streamState{STREAM_IDLE};

static DlogStream g_streams[MAX_STREAMS];
static int g_numStreams;
static bool g_streamSlots[NUM_SLOTS];
static int g_numStreamModules;

// stream (index in g_streams) of each column, the second one for P (U * I,
// -1 if not), and the bit of a digital input pin column (-1 if not)
static int8_t g_columnStream[MAX_NUM_OF_Y_AXES];
static int8_t g_columnStream2[MAX_NUM_OF_Y_AXES];
static int8_t g_columnBit[MAX_NUM_OF_Y_AXES];

// period asked for the reference stream (g_streams[0])
static float g_referenceStreamPeriod;
// the period of the rows, 0 until known (STREAM_RUNNING)
static double g_rowPeriod;
static uint32_t g_maxRows;

static uint32_t g_streamStateTime;
static uint32_t g_lastSyncTime;
static bool g_samplesLostReported;

static modules::FieldStreams &getFieldStreams(const DlogStream &stream) {
    return modules::getModule(stream.slotIndex)->fieldStreams;
}

// Index in g_streams of the sampled field of the module in the slot, added
// if needed, -1 if there are no more streams or no memory for the samples.
static int findStream(int slotIndex, int fieldIndex) {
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

// the stream of the measurement (BB3_MEASUREMENT_...) of the channel
static int findStream(const dlog_view::DlogItem &dlogItem, uint8_t measurement) {
    auto fieldStream = findMeasurement(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex}, measurement);
    return fieldStream ? findStream(dlogItem.slotIndex, fieldStream->fieldIndex) : -1;
}

// The rows are the samples of the reference stream (g_streams[0]) or their
// averages, so it is the stream with the shortest period. Not a bit field if
// possible: it is always at its max sample rate (the YT history shows each
// change), the dlog period can be shorter or longer.
static void chooseReferenceStream(const dlog_view::Parameters &parameters) {
    int reference = 0;
    float referencePeriod = 0;
    for (int i = 0; i < g_numStreams; i++) {
        float streamPeriod = getFieldStreams(g_streams[i]).getDlogPeriod(g_streams[i].fieldIndex, parameters.period);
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

    for (int i = 0; i < parameters.numDlogItems; i++) {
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

// Finds the streams of the columns (background thread, STREAM_IDLE), false
// if a column has no stream: the channel doesn't sample its measurement (e.g.
// the module is gone) or there is no memory for the samples.
static bool initStreams(dlog_view::Parameters &parameters) {
    g_numStreams = 0;
    g_numStreamModules = 0;
    for (int i = 0; i < NUM_SLOTS; i++) {
        g_streamSlots[i] = false;
    }

    for (int i = 0; i < parameters.numDlogItems; i++) {
        auto &dlogItem = parameters.dlogItems[i];
        g_columnStream[i] = -1;
        g_columnStream2[i] = -1;
        g_columnBit[i] = -1;

        if (!power_channels::isPowerChannel(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex})) {
            // the value of an analog input or the pins of a digital input
            if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_U || dlogItem.resourceType == DLOG_RESOURCE_TYPE_I) {
                g_columnStream[i] = findStream(dlogItem, BB3_MEASUREMENT_ANALOG);
            } else if (dlogItem.resourceType >= DLOG_RESOURCE_TYPE_DIN0 && dlogItem.resourceType <= DLOG_RESOURCE_TYPE_DIN7) {
                g_columnStream[i] = findStream(dlogItem, BB3_MEASUREMENT_DIGITAL);
                if (g_columnStream[i] != -1) {
                    g_columnBit[i] = dlogItem.resourceType - DLOG_RESOURCE_TYPE_DIN0;
                    g_streams[g_columnStream[i]].bits = true;
                }
            }
        } else if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_U) {
            g_columnStream[i] = findStream(dlogItem, BB3_MEASUREMENT_VOLTAGE);
        } else if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_I) {
            g_columnStream[i] = findStream(dlogItem, BB3_MEASUREMENT_CURRENT);
        } else if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_P) {
            // P = U * I
            g_columnStream[i] = findStream(dlogItem, BB3_MEASUREMENT_VOLTAGE);
            g_columnStream2[i] = findStream(dlogItem, BB3_MEASUREMENT_CURRENT);
            if (g_columnStream2[i] == -1) {
                return false;
            }
        }

        if (g_columnStream[i] == -1) {
            return false;
        }
    }

    chooseReferenceStream(parameters);

    return true;
}

static void samplesLost() {
    if (!g_samplesLostReported) {
        g_samplesLostReported = true;
        event_queue::pushEvent(event_queue::EVENT_WARNING_DLOG_SAMPLES_LOST);
    }
}

// FIELD_STREAMs to the modules and the sync that starts the streams.
static void startStreams() {
    for (int i = 0; i < g_numStreams; i++) {
        DlogStream &stream = g_streams[i];
        float period = getFieldStreams(stream).startDlog(stream.fieldIndex, &stream, g_activeRecording.parameters.period);
        if (i == 0) {
            g_referenceStreamPeriod = period;
        }
    }

    bool slots[NUM_SLOTS];
    memcpy(slots, g_streamSlots, sizeof(slots));
    modules::sendSync(slots);
}

static void stopStreams() {
    for (int i = 0; i < g_numStreams; i++) {
        getFieldStreams(g_streams[i]).stopDlog(g_streams[i].fieldIndex);
    }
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

    // the dlog period as produced by the module (rounded to its readings),
    // unless the rows average the samples: the stream is faster for the YT
    // history, or the module split the period into shorter samples
    float dlogPeriod = g_activeRecording.parameters.period;
    bool averaged = g_referenceStreamPeriod < dlogPeriod * (1 - 1e-4f) || reference.period * 1.5 < dlogPeriod;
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
        // its first sample before the pulse)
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
    double periods = g_activeRecording.parameters.duration / g_rowPeriod;
    double nearest = floor(periods + 0.5);
    if (fabs(periods - nearest) <= periods * 1e-6) {
        periods = nearest;
    }
    g_maxRows = (uint32_t)floor(periods) + 1;

    // the live view and the file have the period of the rows
    g_activeRecording.parameters.period = (float)g_rowPeriod;
    g_activeRecording.parameters.xAxis.step = (float)g_rowPeriod;
    g_activeRecording.xAxisDiv = g_rowPeriod * dlog_view::WIDTH_PER_DIVISION;

    return true;
}

// The samples the rows of this tick use, after the period changes before
// them. Returns false if a stream has no new samples for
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

static void writeRows() {
    DlogStream &reference = g_streams[0];

    uint32_t numRows = 0;
    while (g_activeRecording.size < g_maxRows && numRows < STREAM_MAX_ROWS_PER_TICK) {
        uint32_t row = g_activeRecording.size;

        float values[MAX_STREAMS];
        bool ready = reference.getValue(row, false, values[0]);

        // the reference is too far ahead, the late streams lose the row
        bool force = ready && (reference.lost || (double)reference.readyCount - reference.position(row) > STREAM_MAX_LAG * reference.ratio);

        // all the streams, also while the reference waits: a stream adds the
        // samples of a long row as they come
        for (int i = 1; i < g_numStreams; i++) {
            if (!g_streams[i].getValue(row, force, values[i])) {
                ready = false;
            }
        }
        if (!ready) {
            break;
        }

        if (g_activeRecording.parameters.dataContainsSampleValidityBit) {
            g_writer.writeBit(1); // mark as valid sample
        }

        for (int i = 0; i < g_activeRecording.parameters.numDlogItems; i++) {
            float value = values[g_columnStream[i]];
            if (g_columnStream2[i] != -1) {
                value *= values[g_columnStream2[i]];
            }
            if (isNaN(value)) {
                samplesLost();
            }
            if (g_columnBit[i] != -1) {
                g_writer.writeBit(!isNaN(value) && (((int)value >> g_columnBit[i]) & 1));
            } else {
                g_writer.flushBits();
                g_writer.writeFloat(value);
            }
        }

        g_writer.flushBits();

        ++g_activeRecording.size;
        ++numRows;
    }

    if (numRows > 0) {
        g_currentTime = g_activeRecording.size * g_rowPeriod;
    }
}

static void streamTick() {
    // also during the state transition, doStartImmediately waits for it
    if (g_state != STATE_EXECUTING) {
        stopStreams();
        g_streamState = STREAM_IDLE;
        return;
    }

    if (g_inStateTransition) {
        return;
    }

    uint32_t now = millis();

    if (g_streamState == STREAM_STARTING) {
        if (modules::isSyncIdle()) {
            startStreams();
            g_streamState = STREAM_WAITING;
            g_streamStateTime = now;
        }
        return;
    }

    if (g_streamState == STREAM_WAITING) {
        if (initRows()) {
            g_streamState = STREAM_RUNNING;
            g_lastSyncTime = now;
            for (int i = 0; i < g_numStreams; i++) {
                g_streams[i].readyCountTime = now;
            }
        } else {
            if (now - g_streamStateTime >= STREAM_START_TIMEOUT_MS) {
                debug_log::report("warning", "dlog", -1, "DLOG: the field streams didn't start");
                samplesLost();
                stateTransition(EVENT_FINISH);
            }
            return;
        }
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
    writeRows();

    if (g_activeRecording.size >= g_maxRows) {
        stateTransition(EVENT_FINISH);
    } else if (!receiving) {
        debug_log::report("warning", "dlog", -1, "DLOG: no samples from the field streams");
        samplesLost();
        stateTransition(EVENT_FINISH);
    }
}

float getMinPeriod() {
    float minPeriod = dlog_view::PERIOD_MIN;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        auto module = modules::getModule(slotIndex);
        float rate = module ? module->fieldStreams.getMaxSampleRate() : 0;
        if (rate > 0 && 1.0f / rate < minPeriod) {
            minPeriod = 1.0f / rate;
        }
    }
    return minPeriod;
}

////////////////////////////////////////////////////////////////////////////////

static int doStartImmediately() {
    int err;

    err = checkDlogParameters(g_recordingParameters, false, g_traceInitiated);
    if (err != SCPI_RES_OK) {
        return err;
    }

    for (int8_t dlogItemIndex = 0; dlogItemIndex < g_recordingParameters.numDlogItems; ++dlogItemIndex) {
        auto &dlogItem = g_recordingParameters.dlogItems[dlogItemIndex];
        dlogItem.resourceType = getResourceType(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex}, dlogItem.resourceIndex);
    }

    // the control thread stops the streams of the previous recording
    while (g_streamState != STREAM_IDLE) {
        sleepMs(1);
    }

    if (!g_traceInitiated && !initStreams(g_recordingParameters)) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }

    err = fileOpen();
    if (err != SCPI_RES_OK) {
        return err;
    }

    g_countingStarted = false;
    g_currentTime = 0;
    g_lastSavedBufferIndex = 0;

    memcpy(&g_activeRecording.parameters, &g_recordingParameters, sizeof(dlog_view::Parameters));

    g_activeRecording.size = 0;

    g_activeRecording.xAxisOffset = 0.0;
    g_activeRecording.xAxisDiv = 1.0 * g_activeRecording.parameters.period * dlog_view::WIDTH_PER_DIVISION;

    if (!g_traceInitiated) {
        g_activeRecording.parameters.xAxis.unit = UNIT_SECOND;
        g_activeRecording.parameters.xAxis.step = g_activeRecording.parameters.period;
        g_activeRecording.parameters.xAxis.range.min = 0;
        g_activeRecording.parameters.xAxis.range.max = g_activeRecording.parameters.duration;

        for (int8_t dlogItemIndex = 0; dlogItemIndex < g_activeRecording.parameters.numDlogItems; ++dlogItemIndex) {
            auto &dlogItem = g_activeRecording.parameters.dlogItems[dlogItemIndex];
            auto &yAxis = g_activeRecording.parameters.yAxes[dlogItemIndex];

            yAxis.dataType = dlog_file::DATA_TYPE_FLOAT;
            yAxis.transformOffset = 0.0;
            yAxis.transformScale = 1.0;

            ChannelAddress channelAddress(dlogItem.slotIndex, dlogItem.subchannelIndex);

            if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_U || dlogItem.resourceType == DLOG_RESOURCE_TYPE_I || dlogItem.resourceType == DLOG_RESOURCE_TYPE_P) {
                yAxis.unit = dlogItem.resourceType == DLOG_RESOURCE_TYPE_U ? UNIT_VOLT : dlogItem.resourceType == DLOG_RESOURCE_TYPE_I ? UNIT_AMPER : UNIT_WATT;
                getYAxisRange(dlogItem, yAxis.range);
                yAxis.dlogChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
            } else if (dlogItem.resourceType >= DLOG_RESOURCE_TYPE_DIN0 && dlogItem.resourceType <= DLOG_RESOURCE_TYPE_DIN7) {
                yAxis.dataType = dlog_file::DATA_TYPE_BIT;
                yAxis.unit = UNIT_NONE;
                yAxis.range.min = 0;
                yAxis.range.max = 1;
                yAxis.dlogChannelIndex = dlogItem.resourceType - DLOG_RESOURCE_TYPE_DIN0;
            }

            stringCopy(yAxis.label, sizeof(yAxis.label), getResourceLabel(channelAddress, dlogItem.resourceIndex));
        }

        g_activeRecording.parameters.numYAxes = g_activeRecording.parameters.numDlogItems;
    }

    dlog_view::initDlogValues(g_activeRecording);

    // do we need dataContainsSampleValidityBit?
    g_activeRecording.parameters.dataContainsSampleValidityBit = false;
    for (int yAxisIndex = 0; yAxisIndex < g_activeRecording.parameters.numYAxes; yAxisIndex++) {
        auto &yAxis = g_activeRecording.parameters.yAxes[yAxisIndex];
        if (yAxis.dataType != dlog_file::DATA_TYPE_FLOAT) {
            // yes!
            g_activeRecording.parameters.dataContainsSampleValidityBit = true;
            break;
        }
    }

    dlog_view::calcColumnIndexes(g_activeRecording);

    g_activeRecording.getValue = getValue;

    g_writer.reset();

	for (uint8_t powerChannelIndex = 0; powerChannelIndex < dlog_file::MAX_NUM_OF_CHANNELS; powerChannelIndex++) {
        if (powerChannelIndex < CH_NUM) {
		    auto channelAddress = power_channels::getChannelAddress(powerChannelIndex);
			g_recordingParameters.channels[powerChannelIndex].moduleType = g_slots[channelAddress.slotIndex]->moduleType;
			g_recordingParameters.channels[powerChannelIndex].moduleRevision = g_slots[channelAddress.slotIndex]->moduleRevision;
        } else {
			g_recordingParameters.channels[powerChannelIndex].moduleType = 0;
			g_recordingParameters.channels[powerChannelIndex].moduleRevision = 0;
        }
	}

    g_activeRecording.parameters.startTime = datetime::nowUtc();
    g_activeRecording.parameters.finalDuration = 0;

    g_writer.writeFileHeaderAndMetaFields(g_activeRecording.parameters);
    fileWrite(true);

    g_activeRecording.dataOffset = g_writer.getDataOffset();

    g_lastSavedBufferTickCount = millis();

    g_activeRecording.parameters.bookmarksSize = 0;

    g_rowPeriod = 0;
    g_maxRows = 0;
    g_samplesLostReported = false;

    setState(STATE_EXECUTING);

    if (!g_traceInitiated) {
        g_streamState = STREAM_STARTING;
    }

    return SCPI_RES_OK;
}

static int doInitiate(bool traceInitiated) {
    int err;

    g_traceInitiated = traceInitiated;

    if (g_recordingParameters.triggerSource == trigger::SOURCE_IMMEDIATE) {
        err = doStartImmediately();
    } else {
        err = checkDlogParameters(g_recordingParameters, false, g_traceInitiated);
        if (err == SCPI_RES_OK) {
            setState(STATE_INITIATED);
        }
    }

    if (err != SCPI_RES_OK) {
		g_recordingParameters.filePath[0] = 0;
        g_traceInitiated = false;
    }

    return err;
}

static void resetAllParameters() {

	memset(&g_recordingParameters, 0, sizeof(g_recordingParameters));

    g_recordingParameters.yAxis.unit = UNIT_UNKNOWN;
    g_recordingParameters.yAxis.dataType = dlog_file::DATA_TYPE_FLOAT;
	g_recordingParameters.yAxis.transformOffset = 0;
	g_recordingParameters.yAxis.transformScale = 1.0;
	g_recordingParameters.period = dlog_view::PERIOD_DEFAULT;
	g_recordingParameters.duration = dlog_view::DURATION_DEFAULT;
    setTriggerSource(trigger::SOURCE_IMMEDIATE);
}

static void resetFilePath() {
    *g_recordingParameters.filePath = 0;
}

static void finalizeBookmarks();

static void doFinish(bool afterError) {
    setState(STATE_IDLE);

    if (!afterError) {
        flushData();
        onSdCardFileChangeHook(g_recordingParameters.filePath);
    }

    // write final duration
	g_activeRecording.parameters.finalDuration = g_currentTime;
	g_file.seek(g_writer.getFinishTimeFieldOffset());
	g_file.write(&g_activeRecording.parameters.finalDuration, 8);

    if (!g_traceInitiated && g_rowPeriod > 0) {
        // write X axis step
	    g_file.seek(g_writer.getXAxisStepFieldOffset());
        float xAxisStep = (float)g_rowPeriod;
	    g_file.write(&xAxisStep, 4);
    }

    // write data size
	g_file.seek(g_writer.getDataSizeFieldOffset());
	g_file.write(&g_activeRecording.size, 4);

    if (g_bookmarksFileOpened) {
        finalizeBookmarks();
    }

    g_file.close();

    resetFilePath();
}

////////////////////////////////////////////////////////////////////////////////

double getCurrentTime() {
    return g_currentTime;
}

uint32_t getFileLength() {
	return g_writer.getFileLength();
}

////////////////////////////////////////////////////////////////////////////////

void setTriggerSource(trigger::Source source) {
	g_recordingParameters.triggerSource = source;

    if (source == trigger::SOURCE_PIN1) {
        if (io_pins::g_ioPins[0].function != io_pins::FUNCTION_DLOGTRIG) {
            io_pins::setPinFunction(0, io_pins::FUNCTION_DLOGTRIG);
        }
    } else if (source == trigger::SOURCE_PIN2) {
        if (io_pins::g_ioPins[1].function != io_pins::FUNCTION_DLOGTRIG) {
            io_pins::setPinFunction(1, io_pins::FUNCTION_DLOGTRIG);
        }
    } else {
        if (io_pins::g_ioPins[0].function == io_pins::FUNCTION_DLOGTRIG) {
            io_pins::setPinFunction(0, io_pins::FUNCTION_NONE);
        } else if (io_pins::g_ioPins[1].function == io_pins::FUNCTION_DLOGTRIG) {
            io_pins::setPinFunction(1, io_pins::FUNCTION_NONE);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

int checkDlogParameters(dlog_view::Parameters &parameters, bool doNotCheckFilePath, bool forTraceUsage) {
    if (forTraceUsage) {
        if (parameters.xAxis.step <= 0) {
            // TODO replace with more specific error
            return SCPI_ERROR_EXECUTION_ERROR;
        }

        if (parameters.xAxis.range.min >= parameters.xAxis.range.max) {
            return SCPI_ERROR_DATA_OUT_OF_RANGE;
        }

        if (parameters.numYAxes == 0) {
            // TODO replace with more specific error
            return SCPI_ERROR_EXECUTION_ERROR;
        }

        for (int i = 0; i < parameters.numYAxes; i++) {
            if (parameters.yAxes[i].range.min >= parameters.yAxes[i].range.max) {
                return SCPI_ERROR_DATA_OUT_OF_RANGE;
            }
        }
    } else {
        bool somethingToLog = parameters.numDlogItems > 0;
        if (!somethingToLog) {
            // TODO replace with more specific error
            return SCPI_ERROR_EXECUTION_ERROR;
        }
    }

    if (!doNotCheckFilePath) {
        if (!parameters.filePath[0]) {
            // TODO replace with more specific error
            return SCPI_ERROR_EXECUTION_ERROR;
        }
    }

    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////

void stateTransition(int event, int* perr) {
    g_inStateTransition = true;

    if (!isBackgroundThread()) {
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_DLOG_STATE_TRANSITION, event);
        if (perr) {
            *perr = SCPI_RES_OK;
        }
        return;
    }

    int err = SCPI_ERROR_CANNOT_CHANGE_TRANSIENT_TRIGGER;

    if (g_state == STATE_IDLE) {
        if (event == EVENT_INITIATE || event == EVENT_INITIATE_TRACE) {
            err = doInitiate(event == EVENT_INITIATE_TRACE);
        } else if (event == EVENT_START) {
            err = doStartImmediately();
        } else if (event == EVENT_TOGGLE_START) {
            err = doInitiate(false);
        } else if (event == EVENT_TOGGLE_STOP) {
            err = SCPI_RES_OK;
        } else if (event == EVENT_ABORT || event == EVENT_RESET) {
            resetFilePath();
            err = SCPI_RES_OK;
        } else if (event == EVENT_ABORT_AFTER_MASS_STORAGE_ERROR || event == EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR_MASTER || event == EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR_SLAVE) {
            err = SCPI_RES_OK;
        }

    } else if (g_state == STATE_INITIATED) {
        if (event == EVENT_START || event == EVENT_TRIGGER || event == EVENT_TOGGLE_START) {
            err = doStartImmediately();
        } else if (event == EVENT_TOGGLE_START) {
            err = doInitiate(false);
        } else if (event == EVENT_ABORT || event == EVENT_RESET) {
            resetFilePath();
            setState(STATE_IDLE);
            err = SCPI_RES_OK;
        } else if (event == EVENT_ABORT_AFTER_MASS_STORAGE_ERROR) {
            resetFilePath();
            setState(STATE_IDLE);
            err = SCPI_ERROR_MASS_STORAGE_ERROR;
        } else if (event == EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR_MASTER || event == EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR_SLAVE) {
            resetFilePath();
            setState(STATE_IDLE);
            err = event == EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR_MASTER ? SCPI_ERROR_BUFFER_OVERFLOW : SCPI_ERROR_BUFFER_OVERFLOW_SLAVE;
        }
    } else if (g_state == STATE_EXECUTING) {
        if (event == EVENT_TOGGLE_STOP || event == EVENT_FINISH || event == EVENT_ABORT || event == EVENT_RESET) {
            doFinish(false);
			err = SCPI_RES_OK;
        } else if (event == EVENT_TOGGLE_START) {
            err = SCPI_RES_OK;
        } else if (event == EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR_MASTER || event == EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR_SLAVE) {
            doFinish(true);
            err = event == EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR_MASTER ? SCPI_ERROR_BUFFER_OVERFLOW : SCPI_ERROR_BUFFER_OVERFLOW_SLAVE;
        } else if (event == EVENT_ABORT_AFTER_MASS_STORAGE_ERROR) {
            doFinish(true);
            err = SCPI_ERROR_MASS_STORAGE_ERROR;
        }
    }

    if (event == EVENT_RESET) {
        resetAllParameters();
    }

    g_stateTransitionError = err;

    if (perr) {
        *perr = err;
    } else {
        if (err != SCPI_RES_OK) {
            scpi::generateError(err);
        }
    }

    g_inStateTransition = false;
}

////////////////////////////////////////////////////////////////////////////////

int initiate() {
    int err;
    stateTransition(EVENT_INITIATE, &err);
    return err;
}

int initiateTrace() {
    stateTransition(EVENT_INITIATE_TRACE, nullptr);
    while (g_inStateTransition) {
        sleepMs(1);
    }
    return g_stateTransitionError;
}

int startImmediately() {
    int err;
    stateTransition(EVENT_START, &err);
    return err;
}

void triggerGenerated() {
    stateTransition(EVENT_TRIGGER);
}

void toggleStart() {
	if (trigger::g_triggerInitiateAll) {
		if (trigger::isIdle() && trigger::g_triggerSource == trigger::SOURCE_IMMEDIATE) {
			int err = trigger::startImmediately();
			if (err != SCPI_RES_OK && err != SCPI_ERROR_CANNOT_INITIATE_WHILE_IN_FIXED_MODE) {
				dlog_record::g_recordingParameters.filePath[0] = 0;
				eez::gui::showErrorMessage(g_errorPowerChannelIndex, MakeScpiErrorValue(err));
				return;
			}
		}
	}
    stateTransition(EVENT_TOGGLE_START);
}

void toggleStop() {
    stateTransition(EVENT_TOGGLE_STOP);
}

void abort() {
    stateTransition(EVENT_ABORT);
}

void abortAfterBufferOverflowError(int detectionSource) {
    stateTransition(detectionSource ? EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR_SLAVE : EVENT_ABORT_AFTER_BUFFER_OVERFLOW_ERROR_MASTER);
}

void reset() {
	abort();
    stateTransition(EVENT_RESET);
}

////////////////////////////////////////////////////////////////////////////////

void init() {
    g_writer.setBuffer(DLOG_RECORD_BUFFER, DLOG_RECORD_BUFFER_SIZE);    
    g_saveBuffer = DLOG_RECORD_SAVE_BUFFER;
}

void tick() {
	//g_debugVar1 = g_writer.getBufferIndex();
	//g_debugVar2 = g_lastSavedBufferIndex;
    if (g_streamState != STREAM_IDLE) {
        streamTick();
        return;
    }
    if (g_state == STATE_EXECUTING && g_traceInitiated && !g_inStateTransition) {
        updateTraceTime();
    }
}

void log(float *values) {
	if (g_state == STATE_EXECUTING && !g_inStateTransition) {
        for (int yAxisIndex = 0; yAxisIndex < g_activeRecording.parameters.numYAxes; yAxisIndex++) {
            g_writer.writeFloat(*values++);
        }
        ++g_activeRecording.size;
    }
}

void logBookmark(const char *text, size_t textLen) {
    if (g_state == STATE_EXECUTING && !g_inStateTransition) {
        if (!g_bookmarksFileOpened) {
            char filePath[MAX_PATH_LENGTH];

			stringCopy(filePath, MAX_PATH_LENGTH, g_recordingParameters.filePath);
			stringAppendString(filePath, MAX_PATH_LENGTH, ".dlog-bi");
			if (!g_bookmarksIndexFile.open(filePath, FILE_CREATE_ALWAYS | FILE_WRITE)) {
				// TODO report error
				return;
			}
			
			stringCopy(filePath, MAX_PATH_LENGTH, g_recordingParameters.filePath);
			stringAppendString(filePath, MAX_PATH_LENGTH, ".dlog-bt");
			if (!g_bookmarksTextFile.open(filePath, FILE_CREATE_ALWAYS | FILE_WRITE)) {
				// TODO report error
				return;
			}

            g_bookmarksFileOpened = true;
        }

        uint8_t buffer[8];

        uint32_t positon = g_activeRecording.size;

		((uint32_t *)buffer)[0] = positon;
		((uint32_t *)buffer)[1] = (uint32_t)g_bookmarksTextFile.size();

        if (g_bookmarksIndexFile.write(buffer, sizeof(buffer)) != sizeof(buffer)) {
            // TODO report error
        }

		g_bookmarksIndexFile.sync();

		if (textLen > dlog_file::MAX_BOOKMARK_TEXT_LEN) {
			textLen = dlog_file::MAX_BOOKMARK_TEXT_LEN;
		}
		
		if (g_bookmarksTextFile.write(text, textLen) != textLen) {
            // TODO report error
        }

		g_bookmarksTextFile.sync();

		dlog_view::appendLiveBookmark(positon, text, textLen);
    }
}

static void finalizeBookmarks() {
	char filePath[MAX_PATH_LENGTH];
	uint32_t fileSize;
	
	//
	// append bookmarks index file to the end of dlog file
    //
	g_bookmarksIndexFile.close();

	stringCopy(filePath, MAX_PATH_LENGTH, g_recordingParameters.filePath);
	stringAppendString(filePath, MAX_PATH_LENGTH, ".dlog-bi");

	if (!g_bookmarksIndexFile.open(filePath, FILE_OPEN_EXISTING | FILE_READ)) {
		// TODO report error
		return;
	}

    fileSize = (uint32_t)g_bookmarksIndexFile.size();

    if (!g_file.seek(g_writer.getBookmarksSizeFieldOffset())) {
		// TODO report error
		return;
    }
    uint32_t bookmarksSize = fileSize / dlog_file::NUM_BYTES_PER_BOOKMARK_IN_INDEX;
    if (g_file.write(&bookmarksSize, sizeof(bookmarksSize)) != sizeof(bookmarksSize)) {
        // TODO report error
		return;
    }

    if (!g_file.seek(g_writer.getDataOffset() + g_activeRecording.size * g_activeRecording.numBytesPerRow)) {
        // TODO report error
		return;
    }

    for (uint32_t i = 0; i < fileSize; i += CHUNK_SIZE) {
        uint32_t n = MIN(CHUNK_SIZE, fileSize - i);
		if (g_bookmarksIndexFile.read(DLOG_RECORD_BUFFER, n) != n) {
            // TODO report error
            return;
        }
        if (g_file.write(DLOG_RECORD_BUFFER, n) != n) {
            // TODO report error
            return;
        }
    }

	uint8_t buffer[8];

	((uint32_t *)buffer)[0] = 0;
	((uint32_t *)buffer)[1] = (uint32_t)g_bookmarksTextFile.size();

	if (g_file.write(buffer, sizeof(buffer)) != sizeof(buffer)) {
		// TODO report error
	}

    g_bookmarksIndexFile.close();
    sd_card::deleteFile(filePath, nullptr);

    //
    // append bookmarks text file to the end of dlog file
    //
	g_bookmarksTextFile.close();

	stringCopy(filePath, MAX_PATH_LENGTH, g_recordingParameters.filePath);
	stringAppendString(filePath, MAX_PATH_LENGTH, ".dlog-bt");

	if (!g_bookmarksTextFile.open(filePath, FILE_OPEN_EXISTING | FILE_READ)) {
		// TODO report error
		return;
	}

    fileSize = (uint32_t)g_bookmarksTextFile.size();

    for (uint32_t i = 0; i < fileSize; i += CHUNK_SIZE) {
        uint32_t n = MIN(CHUNK_SIZE, fileSize - i);
		if (g_bookmarksTextFile.read(DLOG_RECORD_BUFFER, n) != n) {
            // TODO report error
            return;
        }
        if (g_file.write(DLOG_RECORD_BUFFER, n) != n) {
            // TODO report error
            return;
        }
    }

    g_bookmarksTextFile.close();
    sd_card::deleteFile(filePath, nullptr);
}

////////////////////////////////////////////////////////////////////////////////

const char *getLatestFilePath() {
    return g_activeRecording.parameters.filePath[0] != 0 ? g_activeRecording.parameters.filePath : nullptr;
}

} // namespace dlog_record

////////////////////////////////////////////////////////////////////////////////
// The columns of a recording

namespace dlog_view {

// the resource of the channel with the type, -1 if none
static int findResourceIndex(ChannelAddress channelAddress, DlogResourceType resourceType) {
	int numResources = dlog_record::getNumResources(channelAddress);
	for (int resourceIndex = 0; resourceIndex < numResources; resourceIndex++) {
		if (dlog_record::getResourceType(channelAddress, resourceIndex) == resourceType) {
			return resourceIndex;
		}
	}
	return -1;
}

bool Parameters::isDlogItemAvailable(ChannelAddress channelAddress, int resourceIndex) {
	return isDlogItemEnabled(channelAddress, resourceIndex) || numDlogItems < MAX_NUM_OF_Y_AXES;
}

eez_err_t Parameters::enableDlogItem(ChannelAddress channelAddress, int resourceIndex, bool enable) {
	int dlogItemIndex;
	bool enabled = findDlogItemIndex(channelAddress, resourceIndex, dlogItemIndex);
	if (enable) {
		if (!enabled) {
			if (numDlogItems == MAX_NUM_OF_Y_AXES) {
				return SCPI_ERROR_TOO_MUCH_DATA;
			}

			if (resourceIndex >= dlog_record::getNumResources(channelAddress)) {
				return SCPI_ERROR_HARDWARE_MISSING;
			}

			if (dlogItemIndex < numDlogItems) {
				for (int i = numDlogItems - 1; i >= dlogItemIndex; i--) {
					memcpy(dlogItems + i + 1, dlogItems + i, sizeof(DlogItem));
				}
			}

			dlogItems[dlogItemIndex].slotIndex = channelAddress.slotIndex;
			dlogItems[dlogItemIndex].subchannelIndex = channelAddress.subchannelIndex;
			dlogItems[dlogItemIndex].resourceIndex = resourceIndex;
			dlogItems[dlogItemIndex].resourceType = dlog_record::getResourceType(channelAddress, resourceIndex);

			numDlogItems++;

			eez::gui::refreshScreen();
		}
	} else {
		if (enabled) {
			for (int i = dlogItemIndex + 1; i < numDlogItems; i++) {
				memcpy(dlogItems + i - 1, dlogItems + i, sizeof(DlogItem));
			}

			numDlogItems--;

			dlogItems[numDlogItems].slotIndex = 0;
			dlogItems[numDlogItems].subchannelIndex = 0;
			dlogItems[numDlogItems].resourceIndex = 0;
			dlogItems[numDlogItems].resourceType = 0;

			eez::gui::refreshScreen();
		}
	}

	return SCPI_RES_OK;
}

eez_err_t Parameters::enableDlogItem(ChannelAddress channelAddress, DlogResourceType resourceType, bool enable) {
	int resourceIndex = findResourceIndex(channelAddress, resourceType);
	return resourceIndex != -1 ? enableDlogItem(channelAddress, resourceIndex, enable) : SCPI_ERROR_HARDWARE_MISSING;
}

bool Parameters::isDlogItemEnabled(ChannelAddress channelAddress, int resourceIndex) {
	int dlogItemIndex;
	return findDlogItemIndex(channelAddress, resourceIndex, dlogItemIndex);
}

bool Parameters::isDlogItemEnabled(ChannelAddress channelAddress, DlogResourceType resourceType) {
	int resourceIndex = findResourceIndex(channelAddress, resourceType);
	return resourceIndex != -1 && isDlogItemEnabled(channelAddress, resourceIndex);
}

bool Parameters::findDlogItemIndex(ChannelAddress channelAddress, int resourceIndex, int &dlogItemIndex) {
    int slotIndex = channelAddress.slotIndex;
    int subchannelIndex = channelAddress.subchannelIndex;
	for (dlogItemIndex = 0; dlogItemIndex < numDlogItems; dlogItemIndex++) {
		if (slotIndex < dlogItems[dlogItemIndex].slotIndex) {
			return false;
		}

		if (slotIndex == dlogItems[dlogItemIndex].slotIndex) {
			if (subchannelIndex < dlogItems[dlogItemIndex].subchannelIndex) {
				return false;
			}

			if (subchannelIndex == dlogItems[dlogItemIndex].subchannelIndex) {
				if (resourceIndex < dlogItems[dlogItemIndex].resourceIndex) {
					return false;
				}

				if (resourceIndex == dlogItems[dlogItemIndex].resourceIndex) {
					return true;
				}
			}
		}
	}
	return false;
}

} // namespace dlog_view
} // namespace eez
