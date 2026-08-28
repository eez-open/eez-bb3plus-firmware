/*
* EEZ PSU Firmware
* Copyright (C) 2018-present, Envox d.o.o.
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

#include <eez/conf-internal.h>

#include <math.h>
#include <assert.h>

#include <atomic>

#include <eez/core/alloc.h>

#include <bb3/index.h>
#include <eez/core/sound.h>
#include <bb3/system.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/channel_dispatcher.h>
#include <bb3/psu/datetime.h>
#include <bb3/psu/sd_card.h>
#include <bb3/psu/io_pins.h>
#include <bb3/psu/dlog_record.h>
#include <bb3/psu/event_queue.h>
#include <bb3/psu/gui/psu.h>

#include <bb3/psu/scpi/psu.h>

#include <eez/gui/widgets/yt_graph.h>

#include <eez/fs/fs.h>

#include <bb3/memory.h>

#include <bb3/dib-generic/dib-generic.h>

//uint32_t g_debugVar1;
//uint32_t g_debugVar2;
//uint32_t g_debugVar3;

#if defined(EEZ_PLATFORM_STM32) && defined(EEZ_BB3_PLUS_PORTING)
extern RTC_HandleTypeDef hrtc;
#endif

namespace eez {

using namespace scpi;

namespace psu {
namespace dlog_record {

// The values of the columns that are not from the field sample streams: of
// the power channels as BB3+ last read them from the module, of the other
// channels from the module (GenericModule::getMeasuredVoltage, ...).

static float getUValue(ChannelAddress channelAddress) {
    int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
    if (powerChannelIndex != -1) {
        return power_channels::getUMon(powerChannelIndex);
    }
    float value = 0;
    channel_dispatcher::getMeasuredVoltage(channelAddress, value, nullptr);
    return value;
}

static float getIValue(ChannelAddress channelAddress) {
    int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
    if (powerChannelIndex != -1) {
        return power_channels::getIMon(powerChannelIndex);
    }
    float value = 0;
    channel_dispatcher::getMeasuredCurrent(channelAddress, value, nullptr);
    return value;
}

static float getUMin(ChannelAddress channelAddress) {
    int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
    return powerChannelIndex != -1 ? power_channels::getUMin(powerChannelIndex) : channel_dispatcher::getVoltageMinValue(channelAddress);
}

static float getUMax(ChannelAddress channelAddress) {
    int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
    return powerChannelIndex != -1 ? power_channels::getUMax(powerChannelIndex) : channel_dispatcher::getVoltageMaxValue(channelAddress);
}

static float getIMin(ChannelAddress channelAddress) {
    int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
    return powerChannelIndex != -1 ? power_channels::getIMin(powerChannelIndex) : channel_dispatcher::getCurrentMinValue(channelAddress);
}

static float getIMax(ChannelAddress channelAddress) {
    int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
    return powerChannelIndex != -1 ? power_channels::getIMax(powerChannelIndex) : channel_dispatcher::getCurrentMaxValue(channelAddress);
}

static float getPMin(ChannelAddress channelAddress) {
    return 0;
}

static float getPMax(ChannelAddress channelAddress) {
    int powerChannelIndex = power_channels::getPowerChannelIndex(channelAddress);
    return powerChannelIndex != -1 ? power_channels::getPMax(powerChannelIndex) : 0;
}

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

EXTRAM_DATA dlog_view::Parameters g_recordingParameters;

EXTRAM_DATA dlog_view::Recording g_activeRecording; 

State g_state = STATE_IDLE;
bool g_inStateTransition;
static int g_stateTransitionError;

// This variable is true if data logging is initiated
// with the SCPI command `INITiate:DLOG:TRACe`.
bool g_traceInitiated;

static uint32_t g_countingStarted;
static double g_currentTime;
static double g_nextTime;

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

#if defined(EEZ_PLATFORM_STM32)
    taskENTER_CRITICAL();
#endif
	int32_t timeDiff = millis() - g_lastSavedBufferTickCount;
	uint32_t indexDiff = (g_writer.getBufferIndex() - g_lastSavedBufferIndex);

	if (indexDiff > 0 && (flush || timeDiff >= CONF_DLOG_SYNC_FILE_TIME_MS || indexDiff >= CHUNK_SIZE)) {
		bufferSize = MIN(indexDiff, CHUNK_SIZE);
		buffer = g_saveBuffer;

		int32_t i = g_writer.getBufferIndex() - (g_lastSavedBufferIndex + DLOG_RECORD_BUFFER_SIZE);

		if (i <= 0) {
			i = 0;
		} else {
#if defined(EEZ_PLATFORM_STM32)
            taskEXIT_CRITICAL();
#endif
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
#if defined(EEZ_PLATFORM_STM32)
    taskEXIT_CRITICAL();
#endif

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
            sd_card::reinitialize();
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

// Writes the value of the item, the time is now.
static void writeItemValue(const dlog_view::DlogItem &dlogItem) {
    if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_U) {
        g_writer.flushBits();
        g_writer.writeFloat(getUValue(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex}));
    } else if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_I) {
        g_writer.flushBits();
        g_writer.writeFloat(getIValue(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex}));
    } else if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_P)  {
        g_writer.flushBits();
        g_writer.writeFloat(
            getUValue(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex}) *
            getIValue(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex})
        );
    } else if (dlogItem.resourceType >= DLOG_RESOURCE_TYPE_DIN0 && dlogItem.resourceType <= DLOG_RESOURCE_TYPE_DIN7) {
        uint8_t data;
        channel_dispatcher::getDigitalInputData(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex}, data, nullptr);
        if (data & (1 << (dlogItem.resourceType - DLOG_RESOURCE_TYPE_DIN0))) {
            g_writer.writeBit(1);
        } else {
            g_writer.writeBit(0);
        }
    }
}

static void log() {
	static uint32_t g_seconds;
	static double g_subsecond;
	static uint32_t g_iSample;
	static uint32_t g_lastTickCountMs;

#if defined(EEZ_PLATFORM_STM32)
#ifdef EEZ_BB3_PLUS_PORTING
    uint32_t tickCountMs = 1024 - 4 * hrtc.Instance->SSR;
#else
	uint32_t tickCountMs = millis();
#endif
#endif

#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)
	uint32_t tickCountMs = millis();
#endif

    if (!g_countingStarted) {
        g_seconds = 0;
        g_subsecond = 0;
        g_iSample = 0;
        g_countingStarted = true;
        g_lastTickCountMs = tickCountMs;
    }

#if defined(EEZ_PLATFORM_STM32)
	int32_t diff = tickCountMs - g_lastTickCountMs;
	if (diff < 0) {
    	diff += 1024;
    }
	g_subsecond += diff / 1024.0;
#endif
	
#if defined(EEZ_PLATFORM_SIMULATOR) || defined(EEZ_PLATFORM_CM5_RASPI)
	uint32_t diff = tickCountMs - g_lastTickCountMs;
	g_subsecond += diff / 1000.0;
#endif

	g_lastTickCountMs = tickCountMs;

    if (g_subsecond >= 1.0) {
        ++g_seconds;
        g_subsecond -= 1.0;
    }

    g_currentTime = g_seconds + g_subsecond;

    if (g_traceInitiated) {
        // data is logged with the SCPI command `SENSe:DLOG:TRACe[:DATA]`
        return;
    }

    while (g_currentTime >= g_nextTime) {
        if (g_activeRecording.parameters.dataContainsSampleValidityBit) {
            g_writer.writeBit(1); // mark as valid sample
        }

        // write sample
        for (int i = 0; i < g_activeRecording.parameters.numDlogItems; i++) {
            writeItemValue(g_activeRecording.parameters.dlogItems[i]);
        }

        g_writer.flushBits();

        ++g_activeRecording.size;

        g_nextTime = ++g_iSample * g_activeRecording.parameters.period;

        if (g_nextTime > g_activeRecording.parameters.duration) {
            stateTransition(EVENT_FINISH);
            break;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Data logging from the field sample streams of the DIB modules
//
// U and I of a power channel whose module samples ch_u_mon and ch_i_mon (P is
// U * I), the analog inputs (ain<n>) and the digital input pins (din, a bit
// field) are read from the field sample streams: the module samples them at
// the dlog period (or faster, if the YT history of the slot needs it), all the
// streams start at the same DIB SYNC pulse and a row is written when all of
// them have the samples for it. The modules sample on their own clocks, so
// with more than one module a DIB SYNC pulse every second tells where each
// stream is and the samples of the other streams are mapped to the rows of
// the reference stream (the fastest one, see chooseReferenceStream): a sample
// is dropped or repeated as the clocks drift apart. The other columns get
// their value when the row is written.

// samples kept per stream, 1 s at 128 kSPS
static const uint32_t STREAM_RING_SIZE = 1 << 17;

// a stream late with its samples is waited for until the reference is this
// many rows ahead, then its samples of the rows are lost
static const uint32_t STREAM_MAX_LAG = STREAM_RING_SIZE / 2;

static const uint32_t STREAM_DIB_SYNC_INTERVAL_MS = 1000;
static const uint32_t STREAM_START_TIMEOUT_MS = 3000;
// no row written for this long, the recording is finished
static const uint32_t STREAM_STALL_TIMEOUT_MS = 3000;

// rows written in one tick at most
static const uint32_t STREAM_MAX_ROWS_PER_TICK = 32768;

// the samples per row from the stream start are measured from this many
// seconds on, before it the nominal ratio is used
static const double STREAM_MIN_RATIO_TIME = 0.5;

static const int MAX_STREAMS = MAX_NUM_OF_Y_AXES;
static const int NUM_SYNC_POINTS = 8;

struct DlogStream : public dib_generic::FieldStreamSink {
    uint8_t slotIndex;
    int fieldIndex;
    // bit field: a row gets the sample at its middle, never an average
    bool bits;

    // samples received so far (the sequence number of the next one), the
    // last STREAM_RING_SIZE of them in the ring at seq % STREAM_RING_SIZE,
    // NAN for the lost ones
    float *values = nullptr;
    uint32_t count;
    uint32_t lostSamples;
    // stream period as produced by the module, 0 until the first samples
    float period;

    // the stream started at the DIB SYNC pulse startDibSyncSeq
    bool started;
    uint32_t startDibSyncSeq;
    // no more samples (restarted by BB3+)
    bool lost;

    // positions (samples since the start) at the DIB SYNC pulses, the newest
    // last
    struct SyncPoint {
        uint32_t dibSyncSeq;
        double position;
    };
    SyncPoint syncPoints[NUM_SYNC_POINTS];
    uint32_t numSyncPoints;

    // the rows to the samples: position(row) = anchorPosition +
    // (row - anchorRow) * ratio, ratio is samples per row (from startRow and
    // startPosition, the row and the position at the pulse the stream started
    // at), anchorDibSyncSeq is the pulse of the anchor
    double startRow;
    double startPosition;
    double anchorRow;
    double anchorPosition;
    double ratio;
    uint32_t anchorDibSyncSeq;

    void reset(uint8_t slotIndex_, int fieldIndex_) {
        slotIndex = slotIndex_;
        fieldIndex = fieldIndex_;
        bits = false;
        count = 0;
        lostSamples = 0;
        period = 0;
        started = false;
        startDibSyncSeq = 0;
        lost = false;
        numSyncPoints = 0;
        startRow = 0;
        startPosition = 0;
        anchorRow = 0;
        anchorPosition = 0;
        ratio = 1.0;
        anchorDibSyncSeq = 0;
    }

    double position(double row) {
        return anchorPosition + (row - anchorRow) * ratio;
    }

    bool findSyncPoint(uint32_t dibSyncSeq, double &syncPosition) {
        uint32_t n = numSyncPoints < (uint32_t)NUM_SYNC_POINTS ? numSyncPoints : NUM_SYNC_POINTS;
        for (uint32_t i = 0; i < n; i++) {
            const SyncPoint &point = syncPoints[(numSyncPoints - 1 - i) % NUM_SYNC_POINTS];
            if (point.dibSyncSeq == dibSyncSeq) {
                syncPosition = point.position;
                return true;
            }
        }
        return false;
    }

    void onFieldSamples(uint32_t seq, const float *samples, uint32_t n, float period_) override {
        period = period_;

        if (seq != count) {
            if ((int32_t)(seq - count) > 0) {
                uint32_t gap = seq - count;
                lostSamples += gap;
                if (gap > STREAM_RING_SIZE) {
                    count = seq - STREAM_RING_SIZE;
                    gap = STREAM_RING_SIZE;
                }
                for (uint32_t i = 0; i < gap; i++) {
                    values[(count + i) % STREAM_RING_SIZE] = NAN;
                }
                count = seq;
            } else {
                // already received
                uint32_t skip = count - seq;
                if (skip >= n) {
                    return;
                }
                samples += skip;
                n -= skip;
            }
        }

        for (uint32_t i = 0; i < n; i++) {
            values[(count + i) % STREAM_RING_SIZE] = samples[i];
        }
        count += n;
    }

    void onFieldSync(uint32_t dibSyncSeq, uint32_t seq, float fraction, bool started_) override {
        if (started_) {
            started = true;
            startDibSyncSeq = dibSyncSeq;
            anchorDibSyncSeq = dibSyncSeq;
        }
        SyncPoint &point = syncPoints[numSyncPoints % NUM_SYNC_POINTS];
        point.dibSyncSeq = dibSyncSeq;
        point.position = seq + (double)fraction;
        numSyncPoints++;
    }

    void onFieldStreamLost() override {
        lost = true;
    }

    // The value of the stream for the row: the average of the samples in the
    // row if there are more of them, else the sample at the middle of the row
    // (dropped or repeated as the clocks drift), NAN if lost. Returns false
    // if the samples for it are not received yet, unless force (then NAN).
    bool getValue(uint32_t row, bool force, float &value) {
        value = NAN;
        if (lost) {
            return true;
        }

        double p0 = position(row);
        double p1 = position(row + 1.0);

        if (ratio > 1.5 && !bits) {
            int64_t i0 = (int64_t)floor(p0);
            int64_t i1 = (int64_t)ceil(p1);
            if (i1 > (int64_t)count) {
                return force;
            }
            if (i0 < 0 || (int64_t)count - i0 > (int64_t)STREAM_RING_SIZE) {
                return true;
            }
            double sum = 0;
            double weight = 0;
            for (int64_t i = i0; i < i1; i++) {
                double w = MIN(p1, (double)(i + 1)) - MAX(p0, (double)i);
                if (w > 0) {
                    sum += values[i % STREAM_RING_SIZE] * w;
                    weight += w;
                }
            }
            value = weight > 0 ? (float)(sum / weight) : NAN;
            return true;
        }

        int64_t i = (int64_t)floor((p0 + p1) / 2);
        if (i >= (int64_t)count) {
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
    // the PSU thread starts the streams
    STREAM_STARTING,
    // waits for the streams to start (FIELD_SYNC) and the first samples
    STREAM_WAITING,
    STREAM_RUNNING
};

// set by doStartImmediately (low priority thread) when it is STREAM_IDLE,
// the PSU thread does the rest
static std::atomic<int> g_streamState{STREAM_IDLE};

// the active (or the last) recording is from the streams
static bool g_streamMode;

static DlogStream g_streams[MAX_STREAMS];
static int g_numStreams;
static bool g_streamSlots[NUM_SLOTS];
static int g_numStreamModules;

// stream (index in g_streams) of each column, -1 if not from the streams,
// the second one for P (U * I), and the bit of a digital input pin column
// (-1 if not)
static int8_t g_columnStream[MAX_NUM_OF_Y_AXES];
static int8_t g_columnStream2[MAX_NUM_OF_Y_AXES];
static int8_t g_columnBit[MAX_NUM_OF_Y_AXES];

// period asked for the reference stream (g_streams[0])
static float g_referenceStreamPeriod;
// the period of the rows, 0 until known (STREAM_RUNNING)
static double g_rowPeriod;
static uint32_t g_maxRows;

static uint32_t g_streamStateTime;
static uint32_t g_lastDibSyncTime;
static uint32_t g_lastRowTime;
static bool g_samplesLostReported;

// Index in g_streams of the sampled field of the module in the slot, added
// if needed, -1 if the field is not sampled.
static int findStream(int slotIndex, int fieldIndex) {
    if (fieldIndex == -1) {
        return -1;
    }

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

// the stream of the measurement (BB3P_MEASUREMENT_...) of the channel
static int findStream(const dlog_view::DlogItem &dlogItem, uint8_t measurement) {
    return findStream(dlogItem.slotIndex, dib_generic::findMeasurementField(dlogItem.slotIndex, dlogItem.subchannelIndex, measurement));
}

// The rows are the samples of the reference stream (g_streams[0]) or their
// averages, so it is the stream with the shortest period. Not a bit field if
// possible: it is always at its max sample rate (the YT history shows each
// change), the dlog period can be shorter or longer.
static void chooseReferenceStream(const dlog_view::Parameters &parameters) {
    int reference = 0;
    float referencePeriod = 0;
    for (int i = 0; i < g_numStreams; i++) {
        float streamPeriod = dib_generic::getDlogFieldStreamPeriod(g_streams[i].slotIndex, g_streams[i].fieldIndex, parameters.period);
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

// Finds the streams of the columns (low priority thread, STREAM_IDLE),
// returns true if any column is from them.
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
                g_columnStream[i] = findStream(dlogItem, BB3P_MEASUREMENT_ANALOG);
            } else if (dlogItem.resourceType >= DLOG_RESOURCE_TYPE_DIN0 && dlogItem.resourceType <= DLOG_RESOURCE_TYPE_DIN7) {
                g_columnStream[i] = findStream(dlogItem, BB3P_MEASUREMENT_DIGITAL);
                if (g_columnStream[i] != -1) {
                    g_columnBit[i] = dlogItem.resourceType - DLOG_RESOURCE_TYPE_DIN0;
                    g_streams[g_columnStream[i]].bits = true;
                }
            }
            continue;
        }

        if (dlogItem.resourceType != DLOG_RESOURCE_TYPE_U && dlogItem.resourceType != DLOG_RESOURCE_TYPE_I && dlogItem.resourceType != DLOG_RESOURCE_TYPE_P) {
            continue;
        }

        // both or none of the channel
        if (
            dib_generic::findMeasurementField(dlogItem.slotIndex, dlogItem.subchannelIndex, BB3P_MEASUREMENT_VOLTAGE) == -1 ||
            dib_generic::findMeasurementField(dlogItem.slotIndex, dlogItem.subchannelIndex, BB3P_MEASUREMENT_CURRENT) == -1
        ) {
            continue;
        }

        if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_U) {
            g_columnStream[i] = findStream(dlogItem, BB3P_MEASUREMENT_VOLTAGE);
        } else if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_I) {
            g_columnStream[i] = findStream(dlogItem, BB3P_MEASUREMENT_CURRENT);
        } else {
            // P = U * I
            g_columnStream[i] = findStream(dlogItem, BB3P_MEASUREMENT_VOLTAGE);
            g_columnStream2[i] = findStream(dlogItem, BB3P_MEASUREMENT_CURRENT);
            if (g_columnStream2[i] == -1) {
                g_columnStream[i] = -1;
            }
        }
    }

    chooseReferenceStream(parameters);

    return g_numStreams > 0;
}

static void samplesLost() {
    if (!g_samplesLostReported) {
        g_samplesLostReported = true;
        event_queue::pushEvent(event_queue::EVENT_WARNING_DLOG_SAMPLES_LOST);
    }
}

// FIELD_STREAMs to the modules and the DIB SYNC that starts the streams.
static void startStreams() {
    for (int i = 0; i < g_numStreams; i++) {
        DlogStream &stream = g_streams[i];
        float period = dib_generic::startDlogFieldStream(stream.slotIndex, stream.fieldIndex, &stream, g_activeRecording.parameters.period);
        if (i == 0) {
            g_referenceStreamPeriod = period;
        }
    }

    bool slots[NUM_SLOTS];
    memcpy(slots, g_streamSlots, sizeof(slots));
    dib_generic::sendDibSync(slots);
}

static void stopStreams() {
    for (int i = 0; i < g_numStreams; i++) {
        dib_generic::stopDlogFieldStream(g_streams[i].slotIndex, g_streams[i].fieldIndex);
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

    // the dlog period as produced by the module, unless the stream is faster
    // for the YT history
    float dlogPeriod = g_activeRecording.parameters.period;
    g_rowPeriod = g_referenceStreamPeriod < dlogPeriod * (1 - 1e-4f) ? dlogPeriod : reference.period;
    if (!(g_rowPeriod > 0)) {
        return false;
    }

    for (int i = 0; i < g_numStreams; i++) {
        DlogStream &stream = g_streams[i];
        if (stream.lost) {
            continue;
        }

        stream.ratio = stream.period == reference.period && g_rowPeriod == reference.period ? 1.0 : g_rowPeriod / stream.period;

        // the row of the pulse the stream started at (the position of the
        // reference at it) and the position of the stream at it (the part of
        // its first sample before the pulse)
        double referencePosition;
        if (!reference.findSyncPoint(stream.startDibSyncSeq, referencePosition)) {
            if (stream.startDibSyncSeq != reference.startDibSyncSeq) {
                stream.lost = true;
                samplesLost();
                continue;
            }
            referencePosition = 0;
        }
        stream.startRow = referencePosition / reference.ratio;
        if (!stream.findSyncPoint(stream.startDibSyncSeq, stream.startPosition)) {
            stream.startPosition = 0;
        }
        stream.anchorRow = stream.startRow;
        stream.anchorPosition = stream.startPosition;
    }

    // rows at 0, period, ... up to the duration, as in log(), the period is
    // a float (rounded), so a duration of a whole number of periods counts
    // as such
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

// The positions of the streams at the newest DIB SYNC pulse correct their
// mapping to the rows.
static void updateAlignment() {
    DlogStream &reference = g_streams[0];
    for (int i = 1; i < g_numStreams; i++) {
        DlogStream &stream = g_streams[i];
        if (stream.lost || stream.numSyncPoints == 0) {
            continue;
        }

        const DlogStream::SyncPoint &point = stream.syncPoints[(stream.numSyncPoints - 1) % NUM_SYNC_POINTS];
        if (point.dibSyncSeq == stream.anchorDibSyncSeq) {
            continue;
        }

        double referencePosition;
        if (!reference.findSyncPoint(point.dibSyncSeq, referencePosition)) {
            // not received yet
            continue;
        }

        double row = referencePosition / reference.ratio;
        if ((row - stream.startRow) * g_rowPeriod >= STREAM_MIN_RATIO_TIME) {
            stream.ratio = (point.position - stream.startPosition) / (row - stream.startRow);
        }
        stream.anchorRow = row;
        stream.anchorPosition = point.position;
        stream.anchorDibSyncSeq = point.dibSyncSeq;
    }
}

static void writeRows() {
    DlogStream &reference = g_streams[0];

    uint32_t numRows = 0;
    while (g_activeRecording.size < g_maxRows && numRows < STREAM_MAX_ROWS_PER_TICK) {
        uint32_t row = g_activeRecording.size;

        float values[MAX_STREAMS];
        if (!reference.getValue(row, false, values[0])) {
            break;
        }

        // the reference is too far ahead, the late streams lose the row
        bool force = reference.lost || (double)reference.count - reference.position(row) > STREAM_MAX_LAG * reference.ratio;

        bool ready = true;
        for (int i = 1; i < g_numStreams; i++) {
            if (!g_streams[i].getValue(row, force, values[i])) {
                ready = false;
                break;
            }
        }
        if (!ready) {
            break;
        }

        if (g_activeRecording.parameters.dataContainsSampleValidityBit) {
            g_writer.writeBit(1); // mark as valid sample
        }

        for (int i = 0; i < g_activeRecording.parameters.numDlogItems; i++) {
            if (g_columnBit[i] != -1) {
                float value = values[g_columnStream[i]];
                if (isNaN(value)) {
                    samplesLost();
                }
                g_writer.writeBit(!isNaN(value) && (((int)value >> g_columnBit[i]) & 1));
            } else if (g_columnStream[i] != -1) {
                float value = values[g_columnStream[i]];
                if (g_columnStream2[i] != -1) {
                    value *= values[g_columnStream2[i]];
                }
                if (isNaN(value)) {
                    samplesLost();
                }
                g_writer.flushBits();
                g_writer.writeFloat(value);
            } else {
                writeItemValue(g_activeRecording.parameters.dlogItems[i]);
            }
        }

        g_writer.flushBits();

        ++g_activeRecording.size;
        ++numRows;
    }

    if (numRows > 0) {
        g_lastRowTime = millis();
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
        if (dib_generic::isDibSyncIdle()) {
            startStreams();
            g_streamState = STREAM_WAITING;
            g_streamStateTime = now;
        }
        return;
    }

    if (g_streamState == STREAM_WAITING) {
        if (initRows()) {
            g_streamState = STREAM_RUNNING;
            g_lastDibSyncTime = now;
            g_lastRowTime = now;
        } else {
            if (now - g_streamStateTime >= STREAM_START_TIMEOUT_MS) {
                printf("DLOG: the field streams didn't start\n");
                samplesLost();
                stateTransition(EVENT_FINISH);
            }
            return;
        }
    }

    // with more modules each on its own clock
    if (g_numStreamModules > 1 && now - g_lastDibSyncTime >= STREAM_DIB_SYNC_INTERVAL_MS) {
        dib_generic::requestDibSync(g_streamSlots);
        g_lastDibSyncTime = now;
    }

    for (int i = 0; i < g_numStreams; i++) {
        if (g_streams[i].lostSamples > 0 || g_streams[i].lost) {
            samplesLost();
        }
    }

    updateAlignment();
    writeRows();

    if (g_activeRecording.size >= g_maxRows) {
        stateTransition(EVENT_FINISH);
    } else if (millis() - g_lastRowTime >= STREAM_STALL_TIMEOUT_MS) {
        printf("DLOG: no samples from the field streams\n");
        samplesLost();
        stateTransition(EVENT_FINISH);
    }
}

float getMinPeriod() {
    float minPeriod = dlog_view::PERIOD_MIN;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        float rate = dib_generic::getMaxSampleRate(slotIndex);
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

    err = fileOpen();
    if (err != SCPI_RES_OK) {
        return err;
    }

    g_countingStarted = false;
    g_currentTime = 0;
    g_nextTime = 0;
    g_lastSavedBufferIndex = 0;

    memcpy(&g_activeRecording.parameters, &g_recordingParameters, sizeof(dlog_view::Parameters));

    g_activeRecording.size = 0;

    g_activeRecording.xAxisOffset = 0.0;
    g_activeRecording.xAxisDiv = 1.0 * g_activeRecording.parameters.period * dlog_view::WIDTH_PER_DIVISION;

    for (int8_t dlogItemIndex = 0; dlogItemIndex < g_activeRecording.parameters.numDlogItems; ++dlogItemIndex) {
        auto &dlogItem = g_activeRecording.parameters.dlogItems[dlogItemIndex];
        dlogItem.resourceType = channel_dispatcher::getDlogResourceType(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex}, dlogItem.resourceIndex);
    }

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

            if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_U) {
                yAxis.unit = UNIT_VOLT;
                yAxis.range.min = getUMin(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex});
                yAxis.range.max = getUMax(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex});
                yAxis.dlogChannelIndex = power_channels::isPowerChannel(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex}) ? power_channels::getPowerChannelIndex(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex}) : -1;
            } else if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_I) {
                yAxis.unit = UNIT_AMPER;
                yAxis.range.min = getIMin(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex});
                yAxis.range.max = getIMax(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex});
                yAxis.dlogChannelIndex = power_channels::isPowerChannel(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex}) ? power_channels::getPowerChannelIndex(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex}) : -1;
            } else if (dlogItem.resourceType == DLOG_RESOURCE_TYPE_P) {
                yAxis.unit = UNIT_WATT;
                yAxis.range.min = getPMin(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex});
                yAxis.range.max = getPMax(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex});
                yAxis.dlogChannelIndex = power_channels::getPowerChannelIndex(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex});
            } else if (dlogItem.resourceType >= DLOG_RESOURCE_TYPE_DIN0 && dlogItem.resourceType <= DLOG_RESOURCE_TYPE_DIN7) {
                yAxis.dataType = dlog_file::DATA_TYPE_BIT;
                yAxis.unit = UNIT_NONE;
                yAxis.range.min = 0;
                yAxis.range.max = 1;
                yAxis.dlogChannelIndex = dlogItem.resourceType - DLOG_RESOURCE_TYPE_DIN0;
            }

            stringCopy(yAxis.label, sizeof(yAxis.label), channel_dispatcher::getDlogResourceLabel(ChannelAddress{dlogItem.slotIndex, dlogItem.subchannelIndex}, dlogItem.resourceIndex));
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
			g_recordingParameters.channels[powerChannelIndex].moduleType = channel_dispatcher::getModuleType(channelAddress.slotIndex);
			g_recordingParameters.channels[powerChannelIndex].moduleRevision = channel_dispatcher::getModuleRevision(channelAddress.slotIndex);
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

    // the PSU thread stops the streams of the previous recording
    while (g_streamState != STREAM_IDLE) {
        osDelay(1);
    }
    g_streamMode = !g_traceInitiated && initStreams(g_activeRecording.parameters);
    g_rowPeriod = 0;
    g_maxRows = 0;
    g_samplesLostReported = false;

    setState(STATE_EXECUTING);

    if (g_streamMode) {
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
	#if defined(EEZ_PLATFORM_STM32)
	#pragma GCC diagnostic push
	#pragma GCC diagnostic ignored "-Wclass-memaccess"
	#endif

	memset(&g_recordingParameters, 0, sizeof(g_recordingParameters));

	#if defined(EEZ_PLATFORM_STM32)
	#pragma GCC diagnostic pop
	#endif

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

    if (!g_traceInitiated) {
        // write X axis step
	    g_file.seek(g_writer.getXAxisStepFieldOffset());
        float xAxisStep = g_streamMode && g_rowPeriod > 0 ? (float)g_rowPeriod : g_activeRecording.parameters.finalDuration / (g_activeRecording.size - 1);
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

bool isModuleAtSlotRecording(int slotIndex) {
	for (int i = 0; i < g_recordingParameters.numDlogItems; i++) {
		if (g_recordingParameters.dlogItems[i].slotIndex == slotIndex) {
			return true;
		}
	}
	return false;
}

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

    if (!isLowPriorityThread()) {
        sendMessageToLowPriorityThread(THREAD_MESSAGE_DLOG_STATE_TRANSITION, event);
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
            generateError(err);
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
        osDelay(1);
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
				eez::psu::gui::psuErrorMessage(g_errorPowerChannelIndex, MakeScpiErrorValue(err));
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

void abortAfterMassStorageError() {
    stateTransition(EVENT_ABORT_AFTER_MASS_STORAGE_ERROR);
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
    if (g_state == STATE_EXECUTING && !g_streamMode && g_nextTime <= g_activeRecording.parameters.duration && !g_inStateTransition) {
        log();
    }
}

void log(float *values) {
	if (g_state == STATE_EXECUTING && g_nextTime < g_activeRecording.parameters.duration && !g_inStateTransition) {
        for (int yAxisIndex = 0; yAxisIndex < g_activeRecording.parameters.numYAxes; yAxisIndex++) {
            g_writer.writeFloat(*values++);
        }
        ++g_activeRecording.size;
    }
}

void log(uint32_t bits) {
	if (g_state == STATE_EXECUTING && g_nextTime < g_activeRecording.parameters.duration && !g_inStateTransition) {
        g_writer.writeBit(1); // mark as valid sample

        for (int yAxisIndex = 0; yAxisIndex < g_activeRecording.parameters.numYAxes; yAxisIndex++) {
            assert (g_activeRecording.parameters.yAxes[yAxisIndex].dataType == dlog_file::DATA_TYPE_BIT);
            if (bits & (1 << g_activeRecording.parameters.yAxes[yAxisIndex].dlogChannelIndex)) {
                g_writer.writeBit(1);
            } else {
                g_writer.writeBit(0);
            }
        }

        g_writer.flushBits();

        ++g_activeRecording.size;
    }
}

void logInt16(uint8_t *values, uint32_t bits) {
	if (g_state == STATE_EXECUTING && g_nextTime < g_activeRecording.parameters.duration && !g_inStateTransition) {
        g_writer.writeBit(1); // mark as valid sample

        for (int yAxisIndex = 0; yAxisIndex < g_activeRecording.parameters.numYAxes; yAxisIndex++) {
            if (g_activeRecording.parameters.yAxes[yAxisIndex].dataType == dlog_file::DATA_TYPE_BIT) {
                if (bits & (1 << g_activeRecording.parameters.yAxes[yAxisIndex].dlogChannelIndex)) {
                    g_writer.writeBit(1);
                } else {
                    g_writer.writeBit(0);
                }
            } else {
                g_writer.flushBits();
			    g_writer.writeInt16(values);
                values += 2;
            }
        }

        g_writer.flushBits();

        ++g_activeRecording.size;
    }
}

void logInt24(uint8_t *values, uint32_t bits) {
	if (g_state == STATE_EXECUTING && g_nextTime < g_activeRecording.parameters.duration && !g_inStateTransition) {
        g_writer.writeBit(1); // mark as valid sample

        for (int yAxisIndex = 0; yAxisIndex < g_activeRecording.parameters.numYAxes; yAxisIndex++) {
            if (g_activeRecording.parameters.yAxes[yAxisIndex].dataType == dlog_file::DATA_TYPE_BIT) {
                if (bits & (1 << g_activeRecording.parameters.yAxes[yAxisIndex].dlogChannelIndex)) {
                    g_writer.writeBit(1);
                } else {
                    g_writer.writeBit(0);
                }
            } else {
                g_writer.flushBits();
			    g_writer.writeInt24(values);
                values += 3;
            }
        }

        g_writer.flushBits();

        ++g_activeRecording.size;
    }
}

void logInvalid() {
	if (g_state == STATE_EXECUTING && g_nextTime < g_activeRecording.parameters.duration && !g_inStateTransition) {
        if (g_activeRecording.parameters.dataContainsSampleValidityBit) {
            g_writer.writeBit(0); // mark as invalid sample
        }

        for (int yAxisIndex = 0; yAxisIndex < g_activeRecording.parameters.numYAxes; yAxisIndex++) {
            auto dataType = g_activeRecording.parameters.yAxes[yAxisIndex].dataType;
            
            if (dataType == dlog_file::DATA_TYPE_BIT) {
                g_writer.writeBit(0);
            } else {
                g_writer.flushBits();

                if (dataType == dlog_file::DATA_TYPE_INT16_BE) {
                    g_writer.writeUint16(0);
                } else if (dataType == dlog_file::DATA_TYPE_INT24_BE) {
                    g_writer.writeInt24(0);
                } else if (dataType == dlog_file::DATA_TYPE_FLOAT) {
                    g_writer.writeFloat(NAN);
                } else {
                    assert(false);
                }
            }
        }

        g_writer.flushBits();
        ++g_activeRecording.size;
    }
}

void logBookmark(const char *text, size_t textLen) {
    if (g_state == STATE_EXECUTING && g_nextTime < g_activeRecording.parameters.duration && !g_inStateTransition) {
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
} // namespace psu
} // namespace eez
