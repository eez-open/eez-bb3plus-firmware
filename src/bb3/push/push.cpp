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

// The push thread serves the port: it accepts the connections, reads the
// SCPI input and sends the queued frames. The input is executed in the SCPI
// thread (onInputAvailable), line by line. The frames are queued from any
// thread: the SCPI output from the SCPI thread and the background thread
// (built-in commands), the debug log records from the thread that logs them.
//
// g_mutex protects the state, the input and the queue of the clients. Nothing
// is logged while it is held: logging calls onLogRecord, which takes it.

#include <eez/conf-internal.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if !defined(__EMSCRIPTEN__)
#ifdef _WIN32
#undef INPUT
#undef OUTPUT
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#endif

#include <bb3/firmware.h>
#include <bb3/bb3_fields.h>
#include <bb3/debug_log.h>
#include <bb3/history/history.h>
#include <bb3/history/range_measurement.h>
#include <bb3/history/segments.h>
#include <bb3/job_thread.h>
#include <bb3/system.h>
#include <bb3/tasks.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/module/module.h>
#include <bb3/scpi/scpi.h>
#include <bb3/push/push.h>
#include <bb3/push/display_stream.h>
#include <bb3/gui/remote_input.h>
#include <bb3/platform/ethernet.h>
#include <bb3/platform/platform.h>

namespace eez {
namespace push {

#if !defined(__EMSCRIPTEN__)

using modules::Metadata;
using modules::ModuleFieldMetadata;

#ifdef _WIN32
typedef SOCKET SocketHandle;
static const SocketHandle INVALID_SOCKET_HANDLE = INVALID_SOCKET;
#else
typedef int SocketHandle;
static const SocketHandle INVALID_SOCKET_HANDLE = -1;
#endif

// the debug log records are dropped while this many bytes wait to be sent
// (the "too much data" of push_protocol.h)
static const size_t MAX_QUEUE_SIZE = 8 * 1024 * 1024;
// input without a line terminator, the connection is closed above this
static const size_t MAX_INPUT_SIZE = 1024 * 1024;
// output buffer of the SCPI context (scpi::OutputBufferWriter)
static const size_t OUTPUT_BUFFER_SIZE = 1024;
// the push thread waits for the sockets at most this long, it is also the
// longest time a queued frame waits before it is sent
static const int SELECT_TIMEOUT_MS = 5;

static const char *const DEBUG_LOG_SOURCES[MAX_CLIENTS] = { "push1", "push2", "push3", "push4" };

enum ClientState {
    CLIENT_FREE,
    // connected, the push thread owns the socket
    CLIENT_OPEN,
    // disconnected, until the SCPI thread is done with the client
    // (onClientDisconnected)
    CLIENT_CLOSING
};

static size_t writeScpiOutput(void *writeContext, const char *data, size_t len);

// what a client with the fields subscription got of a slot (push thread)
struct SlotFields {
    bool catalogSent = false;
    // state in the catalog sent ("empty", "ok", ...)
    const char *state = nullptr;
    // Module::startCount when the catalog was sent: a reload of the module
    // (Module::reload) can change the fields
    uint32_t startCount = 0;
    // labels_and_colors::getChangeCount when the catalog was sent: the
    // catalog has the labels and colors of the slot
    uint32_t labelsChangeCount = 0;
    // the module fields buffer as last sent, empty: all the values are to
    // be sent
    std::vector<uint8_t> values;
};

// SUBScribe:SAMPles of a client. The readings of the stream are averaged in
// blocks of factor readings: block n has the readings n * factor to
// (n + 1) * factor - 1 and is sent as the sample n (see FRAME_SAMPLES).
struct SampleSubscription {
    int slotIndex;
    int fieldIndex;
    float period;
    // the FRAME_SAMPLES_RANGE sent last, none yet if !rangeSent
    bool rangeSent = false;
    float rangeMin = 0;
    float rangeMax = 0;

    // The averaging, started with the first chunk and again when the stream
    // starts again (its generation or period changes) or the factor changes
    // (the period of the subscription changed).
    bool started = false;
    uint8_t streamGeneration = 0;
    float streamPeriod = 0;
    uint32_t factor = 1;
    // of the FRAME_SAMPLES sent, from Client::nextGeneration at the start
    uint8_t generation = 0;
    // a FRAME_SAMPLES_TIME of the generation was sent
    bool timeSent = false;
    // the number of the next reading, the u32 seq extended to 64 bits
    uint64_t nextReading = 0;
    // the block in progress: the sum and the number of its readings, of a
    // bit field the reading nearest to the middle of the block and its
    // distance from it (half readings)
    bool blockOpen = false;
    uint64_t block = 0;
    double sum = 0;
    uint32_t numReadings = 0;
    float middleValue = 0;
    uint32_t middleDistance = 0;
};

struct Client {
    explicit Client(int index_)
        : index(index_)
        , channel(context, DEBUG_LOG_SOURCES[index_], outputBuffer, sizeof(outputBuffer), writeScpiOutput, this) {
    }

    int index;

    // SCPI context, used in the SCPI thread and, for the built-in commands,
    // in the background thread
    scpi_t context;
    char outputBuffer[OUTPUT_BUFFER_SIZE];
    scpi::ScpiChannel channel;
    // while a line is executed (SCPI thread): its errors and the interface of
    // the context, wrapped to get the errors
    std::vector<int16_t> lineErrors;
    scpi_interface_t *lineInterface = nullptr;

    // under g_mutex
    int state = CLIENT_FREE;
    // counts the connections: an answer can come after its connection was closed
    uint32_t connection = 0;
    std::string input;
    bool inputMessageSent = false;
    std::string queue;
    int logLevel = debug_log::LEVEL_OFF;
    uint32_t droppedLogRecords = 0;
    std::vector<SampleSubscription> samples;
    uint32_t droppedSamples = 0;
    // the generation of the next start of an averaging: a client never gets
    // the same generation for a field twice in a row
    uint8_t nextGeneration = 0;
    // SUBScribe:FIELds interval (ms, 0: none) and the request to send the
    // catalogs and all the values again (a new subscription)
    int fieldsInterval = 0;
    bool fieldsRestart = false;
    // SUBScribe:DISPlay frames per second (0: none) and the request to send
    // all of the display (a new subscription)
    int displayFps = 0;
    bool displayRestart = false;
    // SENSe:HISTory:REQuest:STATistics: by their ids the ones that are not finished. The number is another one for
    // each: an id can be used again.
    std::map<uint32_t, uint32_t> statisticsRequests;

    // push thread
    SocketHandle socket = INVALID_SOCKET_HANDLE;
    std::string sending;
    size_t sendingOffset = 0;
    // by the slot of the push port: 0 is BB3+ itself, 1 .. NUM_SLOTS the
    // modules
    SlotFields slotFields[NUM_SLOTS + 1];
    std::chrono::steady_clock::time_point fieldsSentTime;
    DisplayStream display;
    std::chrono::steady_clock::time_point displaySentTime;
};

static Client *g_clients[MAX_CLIENTS];
static std::mutex g_mutex;
static std::atomic<bool> g_enabled(false);

static void onLogRecord(int level, const char *line, size_t length);

////////////////////////////////////////////////////////////////////////////////
// Frames

static void putU16(std::string &data, uint16_t value) {
    data += (char)(value & 0xFF);
    data += (char)(value >> 8);
}

static void putU32(std::string &data, uint32_t value) {
    for (int i = 0; i < 4; i++) {
        data += (char)((value >> (8 * i)) & 0xFF);
    }
}

static void appendFrame(std::string &queue, uint8_t type, const char *payload, size_t length) {
    putU32(queue, (uint32_t)(1 + length));
    queue += (char)type;
    queue.append(payload, length);
}

// SCPI frames, always queued while the client is connected
static void queueFrame(Client &client, uint8_t type, const char *payload, size_t length) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (client.state == CLIENT_OPEN) {
        appendFrame(client.queue, type, payload, length);
    }
}

static size_t writeScpiOutput(void *writeContext, const char *data, size_t len) {
    queueFrame(*(Client *)writeContext, FRAME_SCPI_OUTPUT, data, len);
    return len;
}

// FRAME_DROPPED before the next record or samples, called with g_mutex
// locked
static void appendDropped(Client &client) {
    if (client.droppedLogRecords > 0 || client.droppedSamples > 0) {
        std::string payload;
        putU32(payload, client.droppedLogRecords);
        putU32(payload, client.droppedSamples);
        appendFrame(client.queue, FRAME_DROPPED, payload.data(), payload.size());
        client.droppedLogRecords = 0;
        client.droppedSamples = 0;
    }
}

// debug_log subscriber, called in the thread that logs the record
static void onLogRecord(int level, const char *line, size_t length) {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        Client &client = *g_clients[i];
        if (client.state != CLIENT_OPEN || client.logLevel < level) {
            continue;
        }
        if (client.queue.size() >= MAX_QUEUE_SIZE) {
            client.droppedLogRecords++;
            continue;
        }
        appendDropped(client);
        appendFrame(client.queue, FRAME_LOG, line, length);
    }
}

static SampleSubscription *findSampleSubscription(Client &client, int slotIndex, int fieldIndex) {
    for (size_t i = 0; i < client.samples.size(); i++) {
        if (client.samples[i].slotIndex == slotIndex && client.samples[i].fieldIndex == fieldIndex) {
            return &client.samples[i];
        }
    }
    return nullptr;
}

// The samples of a subscription (FRAME_SAMPLES, the FRAME_SAMPLES_RANGE before
// it if the range is not the one sent last), called with g_mutex locked.
static void appendSamples(Client &client, SampleSubscription &subscription, uint32_t seq, float period,
                          const float *values, uint32_t count, float rangeMin, float rangeMax) {
    if (client.queue.size() >= MAX_QUEUE_SIZE) {
        client.droppedSamples += count;
        return;
    }
    appendDropped(client);

    std::string &queue = client.queue;

    if (!subscription.rangeSent || subscription.rangeMin != rangeMin || subscription.rangeMax != rangeMax) {
        subscription.rangeSent = true;
        subscription.rangeMin = rangeMin;
        subscription.rangeMax = rangeMax;
        putU32(queue, (uint32_t)(1 + SAMPLES_RANGE_SIZE));
        queue += (char)FRAME_SAMPLES_RANGE;
        queue += (char)(subscription.slotIndex + 1);
        putU16(queue, (uint16_t)subscription.fieldIndex);
        uint32_t bits;
        memcpy(&bits, &rangeMin, sizeof(bits));
        putU32(queue, bits);
        memcpy(&bits, &rangeMax, sizeof(bits));
        putU32(queue, bits);
    }

    // the frame without a temporary copy of the values
    putU32(queue, (uint32_t)(1 + SAMPLES_HEADER_SIZE + count * sizeof(float)));
    queue += (char)FRAME_SAMPLES;
    queue += (char)(subscription.slotIndex + 1);
    putU16(queue, (uint16_t)subscription.fieldIndex);
    queue += (char)subscription.generation;
    putU32(queue, seq);
    uint32_t periodBits;
    memcpy(&periodBits, &period, sizeof(periodBits));
    putU32(queue, periodBits);
    putU32(queue, count);
    // little endian floats, as BB3+ itself (CM5, x86 simulator)
    queue.append((const char *)values, count * sizeof(float));
}

// The stream period can be the measured one (a little off the nominal rate of
// the module), so a block can be this much (relative) longer than the period
// of the subscription.
static const double AVERAGING_PERIOD_TOLERANCE = 0.01;

// the number of readings in a block: the whole number of readings nearest to
// the period of the subscription, one fewer if that is longer than the period
// and its tolerance, at least 1
static uint32_t getAveragingFactor(float period, float streamPeriod) {
    double ratio = (double)period / streamPeriod;
    double readings = floor(ratio + 0.5);
    if (readings > ratio * (1 + AVERAGING_PERIOD_TOLERANCE)) {
        readings -= 1;
    }
    if (!(readings >= 1)) {
        return 1;
    }
    return readings < UINT32_MAX ? (uint32_t)readings : UINT32_MAX;
}

// The samples of the blocks completed in a chunk, consecutive from g_runSeq;
// in the control thread with g_mutex locked.
static std::vector<float> g_run;
static uint32_t g_runSeq;

static void closeBlock(Client &client, SampleSubscription &subscription, bool bits, float period, float rangeMin,
                       float rangeMax) {
    float value = bits ? subscription.middleValue : (float)(subscription.sum / subscription.numReadings);
    uint32_t seq = (uint32_t)subscription.block;
    if (!g_run.empty() && seq != g_runSeq + (uint32_t)g_run.size()) {
        // a gap
        appendSamples(client, subscription, g_runSeq, period, g_run.data(), (uint32_t)g_run.size(), rangeMin, rangeMax);
        g_run.clear();
    }
    if (g_run.empty()) {
        g_runSeq = seq;
    }
    g_run.push_back(value);
    subscription.blockOpen = false;
}

// A chunk of a stream for a subscription: the average of the readings of each
// block, of a bit field its reading nearest to the middle of the block (the
// bits are not averaged, the middle is where the average of a block is in
// time). A block is sent when its last reading comes or, after lost
// readings, a reading of a later block.
static void averageSamples(Client &client, SampleSubscription &subscription, uint8_t generation, uint32_t seq,
                           float period, const float *values, uint32_t count, bool bits, float rangeMin,
                           float rangeMax) {
    uint32_t factor = getAveragingFactor(subscription.period, period);
    if (!subscription.started || subscription.streamGeneration != generation || subscription.streamPeriod != period ||
        subscription.factor != factor) {
        subscription.started = true;
        subscription.streamGeneration = generation;
        subscription.streamPeriod = period;
        subscription.factor = factor;
        subscription.generation = client.nextGeneration++;
        subscription.timeSent = false;
        subscription.nextReading = seq;
        subscription.blockOpen = false;
    }

    uint64_t reading = subscription.nextReading + (int64_t)(int32_t)(seq - (uint32_t)subscription.nextReading);
    subscription.nextReading = reading + count;

    if (factor == 1) {
        // every reading
        appendSamples(client, subscription, (uint32_t)reading, period, values, count, rangeMin, rangeMax);
        return;
    }

    float blockPeriod = (float)(factor * (double)period);
    for (uint32_t i = 0; i < count; i++, reading++) {
        uint64_t block = reading / factor;
        uint32_t position = (uint32_t)(reading - block * factor);

        if (subscription.blockOpen && block != subscription.block) {
            // the last readings of the block were lost
            closeBlock(client, subscription, bits, blockPeriod, rangeMin, rangeMax);
        }
        if (!subscription.blockOpen) {
            subscription.blockOpen = true;
            subscription.block = block;
            subscription.sum = 0;
            subscription.numReadings = 0;
            subscription.middleDistance = UINT32_MAX;
        }

        if (bits) {
            uint32_t distance =
                2 * position >= factor - 1 ? 2 * position - (factor - 1) : (factor - 1) - 2 * position;
            if (distance < subscription.middleDistance) {
                subscription.middleDistance = distance;
                subscription.middleValue = values[i];
            }
        } else {
            subscription.sum += values[i];
        }
        subscription.numReadings++;

        if (position == factor - 1) {
            closeBlock(client, subscription, bits, blockPeriod, rangeMin, rangeMax);
        }
    }

    if (!g_run.empty()) {
        appendSamples(client, subscription, g_runSeq, blockPeriod, g_run.data(), (uint32_t)g_run.size(), rangeMin,
                      rangeMax);
        g_run.clear();
    }
}

// modules::PushSamplesHandler: the samples of a stream with a subscription,
// called in the control thread with the FieldStreams mutex locked, so the
// lock order is the FieldStreams mutex, then g_mutex: nothing in this file
// calls the field streams while g_mutex is locked.
static void onFieldSamples(int slotIndex, uint16_t fieldIndex, uint8_t generation, uint32_t seq, float period,
                           const float *values, uint32_t count, bool bits, float rangeMin, float rangeMax) {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        Client &client = *g_clients[i];
        if (client.state != CLIENT_OPEN) {
            continue;
        }
        SampleSubscription *subscription = findSampleSubscription(client, slotIndex, fieldIndex);
        if (subscription) {
            averageSamples(client, *subscription, generation, seq, period, values, count, bits, rangeMin, rangeMax);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Times of the samples (FRAME_SAMPLES_TIME, control thread)

// While there are sample subscriptions of the modules, a sync pulse this
// often; sooner (but not more often than SAMPLES_TIME_FIRST_MS, at most
// SAMPLES_TIME_MAX_FIRST times in a row) while a subscription has no time of
// its generation yet.
static const uint32_t SAMPLES_TIME_INTERVAL_MS = 1000;
static const uint32_t SAMPLES_TIME_FIRST_MS = 100;
static const int SAMPLES_TIME_MAX_FIRST = 5;

static std::chrono::steady_clock::time_point g_samplesTimeRequestTime;
static int g_samplesTimeFirstRequests;

// modules::PushSyncHandler: the position of a stream with a subscription at
// a sync pulse, in the control thread with the FieldStreams mutex locked (the
// lock order of onFieldSamples).
static void onFieldSync(int slotIndex, uint16_t fieldIndex, uint8_t generation, uint32_t syncSeq, uint32_t seq,
                        float fraction) {
    double time;
    if (!modules::getSyncPulseTime(syncSeq, time)) {
        return;
    }

    std::lock_guard<std::mutex> lock(g_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        Client &client = *g_clients[i];
        if (client.state != CLIENT_OPEN) {
            continue;
        }
        SampleSubscription *subscription = findSampleSubscription(client, slotIndex, fieldIndex);
        if (!subscription || !subscription->started || subscription->streamGeneration != generation ||
            client.queue.size() >= MAX_QUEUE_SIZE) {
            continue;
        }

        // the reading in the numbers of the averaging, then in its samples
        // (sample k is the block of the readings k * factor to (k + 1) *
        // factor - 1)
        uint64_t reading = subscription->nextReading + (int64_t)(int32_t)(seq - (uint32_t)subscription->nextReading);
        double sample = ((double)reading + fraction) / subscription->factor;

        std::string &queue = client.queue;
        putU32(queue, (uint32_t)(1 + SAMPLES_TIME_SIZE));
        queue += (char)FRAME_SAMPLES_TIME;
        queue += (char)(slotIndex + 1);
        putU16(queue, fieldIndex);
        queue += (char)subscription->generation;
        // little endian doubles, as BB3+ itself
        queue.append((const char *)&time, sizeof(time));
        queue.append((const char *)&sample, sizeof(sample));
        subscription->timeSent = true;
    }
}

void tick() {
    bool anyModule = false;
    bool first = false;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (int i = 0; i < MAX_CLIENTS; i++) {
            Client &client = *g_clients[i];
            if (client.state != CLIENT_OPEN) {
                continue;
            }
            for (size_t j = 0; j < client.samples.size(); j++) {
                const SampleSubscription &subscription = client.samples[j];
                if (subscription.slotIndex >= 0) {
                    anyModule = true;
                }
                if (subscription.started && !subscription.timeSent) {
                    first = true;
                }
            }
        }
    }

    // only BB3+ itself: one source, nothing to line up with
    if (!anyModule) {
        g_samplesTimeFirstRequests = 0;
        return;
    }
    if (!first) {
        g_samplesTimeFirstRequests = 0;
    }

    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_samplesTimeRequestTime).count();
    if (elapsed >= SAMPLES_TIME_INTERVAL_MS ||
        (first && g_samplesTimeFirstRequests < SAMPLES_TIME_MAX_FIRST && elapsed >= SAMPLES_TIME_FIRST_MS)) {
        if (first) {
            g_samplesTimeFirstRequests++;
        }
        // all the started modules, not only the ones with subscriptions: then
        // every stream has its position at every pulse (the data logging
        // maps its streams by the pulses its reference stream has)
        bool slots[NUM_SLOTS];
        for (int i = 0; i < NUM_SLOTS; i++) {
            Module *module = modules::getModule(i);
            slots[i] = module && module->isStarted();
        }
        modules::requestSync(slots);
        g_samplesTimeRequestTime = now;
    }
}

// the highest log level of the connections to the debug log
static void updateLogSubscription() {
    int level = debug_log::LEVEL_OFF;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (g_clients[i]->state == CLIENT_OPEN) {
                level = std::max(level, g_clients[i]->logLevel);
            }
        }
    }
    debug_log::setSubscription(level, onLogRecord);
}

static Client *findClient(scpi_t *context) {
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (g_clients[i] && &g_clients[i]->context == context) {
            return g_clients[i];
        }
    }
    return nullptr;
}

////////////////////////////////////////////////////////////////////////////////
// Executing the input (SCPI thread)
//
// While a line is executed the interface of the context is g_lineInterface:
// it collects the errors of the line for FRAME_SCPI_DONE and passes
// everything to the interface of the context.

static int lineError(scpi_t *context, int_fast16_t err) {
    Client *client = findClient(context);
    if (err != 0) {
        client->lineErrors.push_back((int16_t)err);
    }
    return client->lineInterface->error ? client->lineInterface->error(context, err) : 0;
}

static size_t lineWrite(scpi_t *context, const char *data, size_t len) {
    return findClient(context)->lineInterface->write(context, data, len);
}

static scpi_result_t lineControl(scpi_t *context, scpi_ctrl_name_t ctrl, scpi_reg_val_t val) {
    Client *client = findClient(context);
    return client->lineInterface->control ? client->lineInterface->control(context, ctrl, val) : SCPI_RES_OK;
}

static scpi_result_t lineFlush(scpi_t *context) {
    Client *client = findClient(context);
    return client->lineInterface->flush ? client->lineInterface->flush(context) : SCPI_RES_OK;
}

static scpi_result_t lineReset(scpi_t *context) {
    Client *client = findClient(context);
    return client->lineInterface->reset ? client->lineInterface->reset(context) : SCPI_RES_OK;
}

static scpi_interface_t g_lineInterface = {
    lineError, lineWrite, lineControl, lineFlush, lineReset,
};

static void executeLine(Client &client, const char *line, size_t length) {
    client.lineErrors.clear();
    client.lineInterface = client.context.interface;
    client.context.interface = &g_lineInterface;

    uint64_t startTimeUs = debug_log::getTimeUs();
    scpi::input(client.context, line, length);
    uint64_t durationUs = debug_log::getTimeUs() - startTimeUs;

    client.context.interface = client.lineInterface;
    client.channel.flush();

    std::string payload;
    putU32(payload, (uint32_t)std::min<uint64_t>(durationUs, UINT32_MAX));
    size_t numErrors = std::min<size_t>(client.lineErrors.size(), UINT16_MAX);
    putU16(payload, (uint16_t)numErrors);
    for (size_t i = 0; i < numErrors; i++) {
        putU16(payload, (uint16_t)client.lineErrors[i]);
    }
    queueFrame(client, FRAME_SCPI_DONE, payload.data(), payload.size());
}

void onClientConnected(int clientIndex) {
    g_clients[clientIndex]->channel.init();
}

void onClientDisconnected(int clientIndex) {
    // the input of the client sent before this message is done
    gui::remote_input::onConnectionClosed(&g_clients[clientIndex]->context);

    std::lock_guard<std::mutex> lock(g_mutex);
    g_clients[clientIndex]->state = CLIENT_FREE;
}

void onInputAvailable(int clientIndex) {
    Client &client = *g_clients[clientIndex];

    while (true) {
        std::string lines;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            size_t end = client.state == CLIENT_OPEN ? client.input.rfind('\n') : std::string::npos;
            if (end == std::string::npos) {
                // a new message is sent when the next line comes
                client.inputMessageSent = false;
                return;
            }
            lines = client.input.substr(0, end + 1);
            client.input.erase(0, end + 1);
        }

        size_t start = 0;
        while (start < lines.size()) {
            size_t end = lines.find('\n', start);
            executeLine(client, lines.data() + start, end + 1 - start);
            start = end + 1;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Subscriptions (SUBScribe commands, background thread)

bool subscribeLog(scpi_t *context, int level) {
    Client *client = findClient(context);
    if (!client) {
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        client->logLevel = level;
    }
    updateLogSubscription();

    if (level > debug_log::LEVEL_OFF) {
        debug_log::Record record(debug_log::LEVEL_BASIC, "log");
        record.str("msg", "Debug log subscribed");
        record.str("firmware", FIRMWARE_VERSION_STRING);
        record.num("debugLevel", level);
        std::string line = record.finish();
        // without the line terminator
        queueFrame(*client, FRAME_LOG, line.data(), line.size() - 1);
    }

    return true;
}

bool getLogSubscription(scpi_t *context, int &level) {
    Client *client = findClient(context);
    if (!client) {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    level = client->logLevel;
    return true;
}

bool subscribeFields(scpi_t *context, int interval) {
    Client *client = findClient(context);
    if (!client) {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    client->fieldsInterval = interval;
    client->fieldsRestart = interval > 0;
    return true;
}

bool getFieldsSubscription(scpi_t *context, int &interval) {
    Client *client = findClient(context);
    if (!client) {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    interval = client->fieldsInterval;
    return true;
}

// The field streams of the started module in the slot, of BB3+ itself for -1
// (if it has fields), nullptr if none.
static modules::FieldStreams *getFieldStreams(int slotIndex) {
    if (slotIndex == -1) {
        return bb3_fields::getNumFields() > 0 ? &bb3_fields::getFieldStreams() : nullptr;
    }
    Module *module = g_slots[slotIndex];
    return module && module->isStarted() ? &module->fieldStreams : nullptr;
}

// The period of the field stream: the shortest of the subscriptions of all
// the clients, 0 if none. Not with g_mutex locked (see onFieldSamples).
static void updatePushPeriod(int slotIndex, int fieldIndex) {
    float period = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (int i = 0; i < MAX_CLIENTS; i++) {
            Client &client = *g_clients[i];
            if (client.state != CLIENT_OPEN) {
                continue;
            }
            for (size_t j = 0; j < client.samples.size(); j++) {
                const SampleSubscription &subscription = client.samples[j];
                if (subscription.slotIndex == slotIndex && subscription.fieldIndex == fieldIndex &&
                    (period == 0 || subscription.period < period)) {
                    period = subscription.period;
                }
            }
        }
    }

    modules::FieldStreams *fieldStreams = getFieldStreams(slotIndex);
    if (fieldStreams) {
        fieldStreams->setPushPeriod(fieldIndex, period);
    }
}

// the index of the sampled field of the module in the slot (of BB3+ itself
// for -1), 0 or the SCPI error
static int findSampledField(int slotIndex, const char *fieldName, int &fieldIndex) {
    modules::FieldStreams *fieldStreams = getFieldStreams(slotIndex);
    if (!fieldStreams) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }
    fieldIndex = slotIndex == -1 ? bb3_fields::findField(fieldName) : g_slots[slotIndex]->findModuleField(fieldName);
    if (fieldIndex < 0 || !fieldStreams->findStream(fieldIndex)) {
        return SCPI_ERROR_ILLEGAL_PARAMETER_VALUE;
    }
    return 0;
}

int subscribeSamples(scpi_t *context, int slotIndex, const char *fieldName, float period) {
    Client *client = findClient(context);
    if (!client) {
        return SCPI_ERROR_PUSH_PORT_ONLY;
    }
    int fieldIndex;
    int err = findSampledField(slotIndex, fieldName, fieldIndex);
    if (err) {
        return err;
    }

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        std::vector<SampleSubscription> &samples = client->samples;
        size_t i = 0;
        while (i < samples.size() && !(samples[i].slotIndex == slotIndex && samples[i].fieldIndex == fieldIndex)) {
            i++;
        }
        if (period > 0) {
            if (i < samples.size()) {
                samples[i].period = period;
            } else if (samples.size() < (size_t)MAX_SAMPLE_SUBSCRIPTIONS) {
                SampleSubscription subscription;
                subscription.slotIndex = slotIndex;
                subscription.fieldIndex = fieldIndex;
                subscription.period = period;
                samples.push_back(subscription);
            } else {
                return SCPI_ERROR_TOO_MUCH_DATA;
            }
        } else if (i < samples.size()) {
            samples.erase(samples.begin() + i);
        }
    }

    updatePushPeriod(slotIndex, fieldIndex);
    return 0;
}

int getSamplesSubscription(scpi_t *context, int slotIndex, const char *fieldName, float &period) {
    Client *client = findClient(context);
    if (!client) {
        return SCPI_ERROR_PUSH_PORT_ONLY;
    }
    int fieldIndex;
    int err = findSampledField(slotIndex, fieldName, fieldIndex);
    if (err) {
        return err;
    }

    std::lock_guard<std::mutex> lock(g_mutex);
    period = 0;
    for (size_t i = 0; i < client->samples.size(); i++) {
        if (client->samples[i].slotIndex == slotIndex && client->samples[i].fieldIndex == fieldIndex) {
            period = client->samples[i].period;
        }
    }
    return 0;
}

// the sample subscriptions of the client end: they are taken out under
// g_mutex, the periods are updated after it
static void clearSampleSubscriptions(Client &client) {
    std::vector<SampleSubscription> samples;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        samples.swap(client.samples);
        client.droppedSamples = 0;
    }
    for (size_t i = 0; i < samples.size(); i++) {
        updatePushPeriod(samples[i].slotIndex, samples[i].fieldIndex);
    }
}

void onModuleReloaded(int slotIndex) {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        auto &samples = g_clients[i]->samples;
        for (size_t j = 0; j < samples.size();) {
            if (samples[j].slotIndex == slotIndex) {
                samples.erase(samples.begin() + j);
            } else {
                j++;
            }
        }
    }
}

// The number of the connections with the display subscription goes to
// display_stream, under g_mutex so that the last count is the one set.
static void updateDisplaySubscription(bool newSubscriber) {
    std::lock_guard<std::mutex> lock(g_mutex);
    int numSubscribers = 0;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (g_clients[i]->state == CLIENT_OPEN && g_clients[i]->displayFps > 0) {
            numSubscribers++;
        }
    }
    setDisplaySubscribers(numSubscribers, newSubscriber);
}

bool subscribeDisplay(scpi_t *context, int fps) {
    Client *client = findClient(context);
    if (!client) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        client->displayFps = fps;
        client->displayRestart = fps > 0;
    }
    updateDisplaySubscription(fps > 0);
    return true;
}

bool getDisplaySubscription(scpi_t *context, int &fps) {
    Client *client = findClient(context);
    if (!client) {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    fps = client->displayFps;
    return true;
}

bool clearSubscriptions(scpi_t *context) {
    Client *client = findClient(context);
    if (!client) {
        return false;
    }
    clearSampleSubscriptions(*client);
    return subscribeLog(context, debug_log::LEVEL_OFF) && subscribeFields(context, 0) && subscribeDisplay(context, 0);
}

////////////////////////////////////////////////////////////////////////////////
// The field history

static void putFloat(std::string &data, float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    putU32(data, bits);
}

static void putDouble(std::string &data, double value) {
    uint64_t bits;
    memcpy(&bits, &value, sizeof(bits));
    putU32(data, (uint32_t)bits);
    putU32(data, (uint32_t)(bits >> 32));
}

static std::string getHistoryDataPayload(uint32_t id, int error, const std::vector<history::DataPoint> &data) {
    std::vector<history::Segment> segments = history::getSegments(data);
    std::string payload;
    payload.reserve(HISTORY_DATA_HEADER_SIZE + segments.size() * HISTORY_SEGMENT_HEADER_SIZE + data.size() * sizeof(history::Record));
    putU32(payload, id);
    putU16(payload, (uint16_t)(int16_t)error);
    putU32(payload, (uint32_t)segments.size());
    for (const auto &segment : segments) {
        putDouble(payload, segment.time);
        putDouble(payload, segment.period);
        putU32(payload, segment.count);
        payload += (char)(segment.samples ? HISTORY_SAMPLES : HISTORY_RECORDS);
        for (uint32_t i = segment.first; i < segment.first + segment.count; i++) {
            const history::Record &record = data[i].record;
            putFloat(payload, record.min);
            if (!segment.samples) {
                putFloat(payload, record.max);
                putFloat(payload, record.avg);
                putFloat(payload, record.validTime);
            }
        }
    }
    return payload;
}

static int getHistoryError(history::Result result) {
    return result == history::RESULT_OK ? 0 : result == history::RESULT_NOT_FOUND ? SCPI_ERROR_ILLEGAL_PARAMETER_VALUE : SCPI_ERROR_MASS_STORAGE_ERROR;
}

int requestHistory(scpi_t *context, uint32_t id, int64_t recordingId, const std::string &source, const std::string &field,
                   double from, double to, uint32_t maxPoints) {
    Client *client = findClient(context);
    if (!client) {
        return SCPI_ERROR_PUSH_PORT_ONLY;
    }
    uint32_t connection;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        connection = client->connection;
    }

    auto onData = [client, connection, id](history::Result result, const std::vector<history::DataPoint> &data) {
        std::string payload = getHistoryDataPayload(id, getHistoryError(result), data);
        std::lock_guard<std::mutex> lock(g_mutex);
        if (client->state == CLIENT_OPEN && client->connection == connection) {
            appendFrame(client->queue, FRAME_HISTORY_DATA, payload.data(), payload.size());
        }
    };
    bool ok = recordingId ? history::requestRecordingData(recordingId, source, field, from, to, maxPoints, onData) :
        history::requestData(source, field, from, to, maxPoints, onData);
    return ok ? 0 : SCPI_ERROR_MASS_STORAGE_ERROR;
}

// With more samples the measurements that don't need them are sent first.
static const uint64_t MANY_SAMPLES = 4'000'000;

struct StatisticsRequest {
    Client *client;
    uint32_t id;
    uint32_t number;

    // called with g_mutex locked
    bool isUnfinished() const {
        auto request = client->statisticsRequests.find(id);
        return request != client->statisticsRequests.end() && request->second == number;
    }
    bool isAborted() const {
        std::lock_guard<std::mutex> lock(g_mutex);
        return !isUnfinished();
    }
};

static void sendStatistics(const StatisticsRequest &request, history::Result result, const history::RangeMeasurement &measurement, bool isPartial) {
    std::string payload;
    putU32(payload, request.id);
    putU16(payload, (uint16_t)(int16_t)getHistoryError(result));
    payload += (char)isPartial;
    for (double value : measurement.getValues()) {
        putDouble(payload, value);
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (request.isUnfinished()) {
        appendFrame(request.client->queue, FRAME_HISTORY_STATISTICS, payload.data(), payload.size());
        if (!isPartial) {
            request.client->statisticsRequests.erase(request.id);
        }
    }
}

int requestStatistics(scpi_t *context, uint32_t id, const history::RangeMeasurement::Range &range) {
    Client *client = findClient(context);
    if (!client) {
        return SCPI_ERROR_PUSH_PORT_ONLY;
    }
    static uint32_t g_lastNumber;
    StatisticsRequest request = { client, id, 0 };
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        request.number = client->statisticsRequests[id] = ++g_lastNumber;
    }

    static JobThread &thread = *new JobThread;
    thread.add("", [request, range] {
        if (request.isAborted()) {
            return;
        }
        auto measurement = std::make_shared<history::RangeMeasurement>();
        history::Result result = measurement->start(range);
        auto finish = [request, measurement, result] {
            measurement->measureSamples([&] { return request.isAborted(); });
            sendStatistics(request, result, *measurement, false);
        };
        if (measurement->getNumSamples() > MANY_SAMPLES) {
            sendStatistics(request, result, *measurement, true);
            // after the first answers to the other requests
            thread.add("", finish);
        } else {
            finish();
        }
    });
    return 0;
}

int abortStatistics(scpi_t *context, uint32_t id) {
    Client *client = findClient(context);
    if (!client) {
        return SCPI_ERROR_PUSH_PORT_ONLY;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    client->statisticsRequests.erase(id);
    return 0;
}

////////////////////////////////////////////////////////////////////////////////
// Module fields (push thread)
//
// The module of a slot is never freed. A reload (Module::reload) replaces its
// metadata (the assets), but what it replaces stays valid for a while
// (freeRetiredModuleData), so the push thread reads the metadata directly;
// the module fields buffer is copied under moduleFieldsMutex, its size too.

static const char *getSlotState(Module *module) {
    if (!module || module->moduleType == MODULE_TYPE_NONE) {
        return "empty";
    }
    if (!module->isStarted()) {
        return "not started";
    }
    return module->comm.slotInError ? "error" : "ok";
}

static void appendJsonString(std::string &json, const char *text) {
    static const char HEX_DIGITS[] = "0123456789abcdef";
    json += '"';
    for (const char *p = text ? text : ""; *p; p++) {
        unsigned char ch = (unsigned char)*p;
        if (ch == '"' || ch == '\\') {
            json += '\\';
            json += (char)ch;
        } else if (ch < 0x20) {
            json += "\\u00";
            json += HEX_DIGITS[ch >> 4];
            json += HEX_DIGITS[ch & 0x0F];
        } else {
            json += (char)ch;
        }
    }
    json += '"';
}

// the start of a field in the catalog, what all the fields have
static void appendFieldCatalog(std::string &json, uint32_t index, const char *name, unsigned type, unsigned flags,
                               unsigned size, unsigned unit, float maxSampleRate, unsigned channel) {
    char text[64];
    snprintf(text, sizeof(text), "{\"index\":%u,\"name\":", (unsigned)index);
    json += text;
    appendJsonString(json, name);
    snprintf(text, sizeof(text), ",\"type\":%u,\"flags\":%u,\"size\":%u", type, flags, size);
    json += text;
    snprintf(text, sizeof(text), ",\"unit\":%u,\"maxSampleRate\":%g", unit, (double)maxSampleRate);
    json += text;
    snprintf(text, sizeof(text), ",\"channel\":%u", channel);
    json += text;
}

// the names and colors of a sampled field in the catalog: its own and the
// ones of its channel, the label of each pin of a bit field (bit 0 first)
static void appendSampledFieldCatalog(std::string &json, const char *label, unsigned bits, const std::string &color,
                                      const char *channelLabel, const std::string &channelColor,
                                      const std::vector<std::string> &pinLabels) {
    char text[32];
    json += ",\"label\":";
    appendJsonString(json, label);
    snprintf(text, sizeof(text), ",\"bits\":%u", bits);
    json += text;
    json += ",\"color\":";
    appendJsonString(json, color.c_str());
    json += ",\"channelLabel\":";
    appendJsonString(json, channelLabel);
    json += ",\"channelColor\":";
    appendJsonString(json, channelColor.c_str());

    if (bits > 0) {
        json += ",\"pinLabels\":[";
        for (size_t i = 0; i < pinLabels.size(); i++) {
            if (i > 0) {
                json += ',';
            }
            appendJsonString(json, pinLabels[i].c_str());
        }
        json += ']';
    }
}

// a sampled module field: its own names and color (from the module) and the
// user's labels and color of its channel
static void appendModuleSampledFieldCatalog(std::string &json, int slotIndex, Assets *assets, const ModuleFieldMetadata *field) {
    ChannelAddress channelAddress{slotIndex, field->channel};

    // the user's label of each pin (the bit 0 is the pin 1), or its default,
    // empty if the channel has no such pin
    std::vector<std::string> pinLabels;
    for (int pin = 1; pin <= field->bits; pin++) {
        const char *label = "";
        if (labels_and_colors::getChannelPinLabel(channelAddress, pin, label) != 0 || !*label) {
            label = labels_and_colors::getChannelPinDefaultLabel(channelAddress, pin);
        }
        pinLabels.push_back(label ? label : "");
    }

    appendSampledFieldCatalog(json, (const char *)field->label, field->bits,
                              labels_and_colors::getColorPerTheme(assets, field->color),
                              labels_and_colors::getChannelLabelOrDefault(channelAddress),
                              labels_and_colors::getChannelColorPerTheme(channelAddress), pinLabels);
}

// what the slot has: the module, or BB3+ itself in the slot 0
static void appendCatalogSource(std::string &json, const char *moduleName, const char *moduleBrand, const char *firmwareVersion,
                                const char *serialNumber, const char *slotLabel, const std::string &slotColor) {
    json += ",\"moduleName\":";
    appendJsonString(json, moduleName);
    json += ",\"moduleBrand\":";
    appendJsonString(json, moduleBrand);
    json += ",\"firmwareVersion\":";
    appendJsonString(json, firmwareVersion);
    json += ",\"serialNumber\":";
    appendJsonString(json, serialNumber);
    json += ",\"slotLabel\":";
    appendJsonString(json, slotLabel);
    json += ",\"slotColor\":";
    appendJsonString(json, slotColor.c_str());
}

static void appendCatalogFrame(std::string &frames, int slotIndex, Module *module, const char *state) {
    char text[64];
    std::string json = "{\"slot\":";
    snprintf(text, sizeof(text), "%d", slotIndex + 1);
    json += text;
    json += ",\"state\":";
    appendJsonString(json, state);

    // the metadata of these assets (a reload replaces them)
    Assets *assets = module && module->isStarted() ? module->assets : nullptr;
    Metadata *metadata = assets ? modules::getMetadata(assets) : nullptr;
    if (metadata) {
        snprintf(text, sizeof(text), ",\"moduleType\":%u", (unsigned)module->moduleType);
        json += text;
        char firmwareVersion[32];
        snprintf(firmwareVersion, sizeof(firmwareVersion), "%d.%d", module->firmwareMajorVersion, module->firmwareMinorVersion);
        appendCatalogSource(json, module->moduleName, module->moduleBrand, firmwareVersion, module->serialNumber,
                            labels_and_colors::getSlotLabelOrDefault(slotIndex),
                            labels_and_colors::getSlotColorPerTheme(slotIndex));

        json += ",\"fields\":[";
        for (uint32_t i = 0; i < metadata->moduleFields.count; i++) {
            ModuleFieldMetadata *field = metadata->moduleFields[i];
            if (i > 0) {
                json += ',';
            }
            appendFieldCatalog(json, i, (const char *)field->name, field->valueType, field->flags, field->size,
                               field->unit, field->maxSampleRate, field->channel);
            if (field->flags & BB3_FIELD_FLAG_SAMPLED) {
                appendModuleSampledFieldCatalog(json, slotIndex, assets, field);
            }
            json += '}';
        }
        json += ']';
    }

    json += '}';
    appendFrame(frames, FRAME_FIELD_CATALOG, json.data(), json.size());
}

// the catalog of the slot 0, BB3+ itself (bb3_fields.h)
static void appendBb3CatalogFrame(std::string &frames) {
    std::string json = "{\"slot\":0,\"state\":\"ok\"";
    std::string color = bb3_fields::getColorPerTheme();
    appendCatalogSource(json, bb3_fields::getName(), bb3_fields::getBrand(), FIRMWARE_VERSION_STRING, getSerialNumber(),
                        bb3_fields::getLabel(), color);

    json += ",\"fields\":[";
    for (uint32_t i = 0; i < bb3_fields::getNumFields(); i++) {
        const bb3_fields::Field &field = bb3_fields::getField(i);
        if (i > 0) {
            json += ',';
        }
        appendFieldCatalog(json, i, field.name, field.type, field.flags, field.size, field.unit,
                           field.maxSampleRate, field.channel);
        if (field.flags & BB3_FIELD_FLAG_SAMPLED) {
            std::vector<std::string> pinLabels;
            for (int pin = 1; pin <= field.bits; pin++) {
                pinLabels.push_back(bb3_fields::getPinLabel(i, pin));
            }
            appendSampledFieldCatalog(json, field.label, field.bits, color, bb3_fields::getChannelLabel(field.channel),
                                      color, pinLabels);
        }
        json += '}';
    }
    json += "]}";
    appendFrame(frames, FRAME_FIELD_CATALOG, json.data(), json.size());
}

// where a field is in the values buffer
struct FieldLayout {
    uint32_t offset;
    uint32_t size;
};

// the values of the fields of the slot (push port slot number) that differ
// from sent (all if sent is empty), sent becomes current
static void appendChangedValues(std::string &frames, int slot, const std::vector<FieldLayout> &layout,
                                std::vector<uint8_t> &current, std::vector<uint8_t> &sent) {
    std::string payload;
    payload += (char)slot;
    putU16(payload, 0); // count, set below
    uint16_t count = 0;
    for (size_t i = 0; i < layout.size() && count < UINT16_MAX; i++) {
        const FieldLayout &field = layout[i];
        if (field.size > 255 || field.offset + field.size > current.size()) {
            continue;
        }
        const uint8_t *value = current.data() + field.offset;
        if (sent.size() == current.size() && memcmp(sent.data() + field.offset, value, field.size) == 0) {
            continue;
        }
        putU16(payload, (uint16_t)i);
        payload += (char)field.size;
        payload.append((const char *)value, field.size);
        count++;
    }

    sent.swap(current);

    if (count > 0) {
        payload[1] = (char)(count & 0xFF);
        payload[2] = (char)(count >> 8);
        appendFrame(frames, FRAME_FIELD_VALUES, payload.data(), payload.size());
    }
}

static void appendModuleChangedValues(std::string &frames, int slotIndex, Module *module, std::vector<uint8_t> &sent) {
    Metadata *metadata = module->getMetadata();
    if (!metadata || !module->moduleFields) {
        return;
    }

    std::vector<uint8_t> current;
    {
        std::lock_guard<std::mutex> lock(module->moduleFieldsMutex);
        current.assign(module->moduleFields, module->moduleFields + module->moduleFieldsSize);
    }

    std::vector<FieldLayout> layout(metadata->moduleFields.count);
    for (uint32_t i = 0; i < metadata->moduleFields.count; i++) {
        layout[i].offset = metadata->moduleFields[i]->offset;
        layout[i].size = metadata->moduleFields[i]->size;
    }

    appendChangedValues(frames, slotIndex + 1, layout, current, sent);
}

static void appendBb3ChangedValues(std::string &frames, std::vector<uint8_t> &sent) {
    std::vector<uint8_t> current;
    bb3_fields::getValues(current);

    std::vector<FieldLayout> layout(bb3_fields::getNumFields());
    for (uint32_t i = 0; i < layout.size(); i++) {
        layout[i].offset = bb3_fields::getField(i).offset;
        layout[i].size = bb3_fields::getField(i).size;
    }

    appendChangedValues(frames, 0, layout, current, sent);
}

// the catalogs and the values a client with the fields subscription gets now
static void sendFields(Client &client) {
    int interval;
    bool restart;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        interval = client.fieldsInterval;
        restart = client.fieldsRestart;
        client.fieldsRestart = false;
    }
    if (interval == 0) {
        return;
    }

    auto now = std::chrono::steady_clock::now();
    if (restart) {
        for (int i = 0; i <= NUM_SLOTS; i++) {
            client.slotFields[i] = SlotFields();
        }
    } else if (now - client.fieldsSentTime < std::chrono::milliseconds(interval)) {
        return;
    }
    client.fieldsSentTime = now;

    std::string frames;

    // the slot 0, BB3+ itself, only if it has fields; they never change
    if (bb3_fields::getNumFields() > 0) {
        SlotFields &slotFields = client.slotFields[0];
        if (!slotFields.catalogSent) {
            appendBb3CatalogFrame(frames);
            slotFields.catalogSent = true;
            slotFields.state = "ok";
        }
        appendBb3ChangedValues(frames, slotFields.values);
    }

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = g_slots[slotIndex];
        const char *state = getSlotState(module);
        uint32_t startCount = module ? (uint32_t)module->startCount : 0;
        uint32_t labelsChangeCount = labels_and_colors::getChangeCount(slotIndex);
        SlotFields &slotFields = client.slotFields[slotIndex + 1];
        if (!slotFields.catalogSent || strcmp(slotFields.state, state) != 0 || slotFields.startCount != startCount ||
            slotFields.labelsChangeCount != labelsChangeCount) {
            appendCatalogFrame(frames, slotIndex, module, state);
            slotFields.catalogSent = true;
            slotFields.state = state;
            slotFields.startCount = startCount;
            slotFields.labelsChangeCount = labelsChangeCount;
            slotFields.values.clear();
        }
        if (module && module->isStarted()) {
            appendModuleChangedValues(frames, slotIndex, module, slotFields.values);
        }
    }

    if (!frames.empty()) {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (client.state == CLIENT_OPEN) {
            client.queue += frames;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Display (push thread)

// The newest frame of the display for a client with the display
// subscription, called when its sending buffer was empty: the frame before was
// taken by the socket, so a slow client gets fewer frames, never a backlog.
static void sendDisplay(Client &client) {
    int fps;
    bool restart;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        fps = client.displayFps;
        restart = client.displayRestart;
        client.displayRestart = false;
    }
    if (fps == 0) {
        return;
    }

    auto now = std::chrono::steady_clock::now();
    if (restart) {
        client.display.reset();
    } else if (now - client.displaySentTime < std::chrono::microseconds(1000000 / fps)) {
        return;
    }

    std::string payload;
    if (client.display.makeFrame(payload)) {
        appendFrame(client.sending, FRAME_DISPLAY, payload.data(), payload.size());
        client.displaySentTime = now;
    }
}

////////////////////////////////////////////////////////////////////////////////
// Sockets (push thread)

#ifdef _WIN32
static int getSocketError() {
    return WSAGetLastError();
}

static bool isWouldBlock(int error) {
    return error == WSAEWOULDBLOCK;
}

static void closeSocket(SocketHandle s) {
    closesocket(s);
}

static void setNonBlocking(SocketHandle s) {
    u_long mode = 1;
    ioctlsocket(s, FIONBIO, &mode);
}

// not for the programs started by BB3+, they would keep the port in use
static void disableInheritance(SocketHandle s) {
    SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0);
}
#else
static int getSocketError() {
    return errno;
}

static bool isWouldBlock(int error) {
    return error == EWOULDBLOCK || error == EAGAIN;
}

static void closeSocket(SocketHandle s) {
    close(s);
}

static void setNonBlocking(SocketHandle s) {
    int flags = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, flags | O_NONBLOCK);
}

static void disableInheritance(SocketHandle s) {
    fcntl(s, F_SETFD, FD_CLOEXEC);
}
#endif

static SocketHandle openListenSocket() {
#ifdef _WIN32
    WSADATA wsaData;
    WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif

    SocketHandle s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET_HANDLE) {
        return INVALID_SOCKET_HANDLE;
    }

    disableInheritance(s);

    int reuse = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof(reuse));

    sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(platform::isLocalhostOnly() ? INADDR_LOOPBACK : INADDR_ANY);
    address.sin_port = htons(platform::getPushPort());
    if (bind(s, (sockaddr *)&address, sizeof(address)) != 0 || listen(s, MAX_CLIENTS) != 0) {
        closeSocket(s);
        return INVALID_SOCKET_HANDLE;
    }

    setNonBlocking(s);
    return s;
}

static void closeClient(Client &client, const char *reason) {
    closeSocket(client.socket);
    client.socket = INVALID_SOCKET_HANDLE;
    client.sending.clear();
    client.sendingOffset = 0;
    for (int i = 0; i <= NUM_SLOTS; i++) {
        client.slotFields[i] = SlotFields();
    }
    client.display.reset();

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        client.state = CLIENT_CLOSING;
        client.connection++;
        client.input.clear();
        client.inputMessageSent = false;
        client.queue.clear();
        client.logLevel = debug_log::LEVEL_OFF;
        client.droppedLogRecords = 0;
        client.fieldsInterval = 0;
        client.fieldsRestart = false;
        client.displayFps = 0;
        client.displayRestart = false;
        client.statisticsRequests.clear();
    }

    updateLogSubscription();
    updateDisplaySubscription(false);
    clearSampleSubscriptions(client);
    sendMessageToScpiThread(SCPI_MESSAGE_PUSH_CLIENT_DISCONNECTED, client.index);

    DebugLogInfo(debug_log::LEVEL_BASIC, "push", "Connection %d closed: %s", client.index + 1, reason);
}

static void acceptClient(SocketHandle listenSocket) {
    sockaddr_in address;
    socklen_t addressLength = sizeof(address);
    SocketHandle s = accept(listenSocket, (sockaddr *)&address, &addressLength);
    if (s == INVALID_SOCKET_HANDLE) {
        return;
    }

    Client *client = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (g_clients[i]->state == CLIENT_FREE) {
                client = g_clients[i];
                client->state = CLIENT_OPEN;
                break;
            }
        }
    }

    char addressText[64] = "";
    inet_ntop(AF_INET, &address.sin_addr, addressText, sizeof(addressText));

    if (!client) {
        closeSocket(s);
        DebugLogWarning(debug_log::LEVEL_BASIC, "push", "Connection from %s refused, %d connections are open", addressText, MAX_CLIENTS);
        return;
    }

    setNonBlocking(s);
    disableInheritance(s);
    int noDelay = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&noDelay, sizeof(noDelay));
    platform::ethernet::enableKeepAlive((intptr_t)s);
    client->socket = s;

    // the SCPI context is initialized before the input of the connection
    sendMessageToScpiThread(SCPI_MESSAGE_PUSH_CLIENT_CONNECTED, client->index);

    DebugLogInfo(debug_log::LEVEL_BASIC, "push", "Connection %d from %s", client->index + 1, addressText);
}

static void readClient(Client &client) {
    char buffer[4096];
    int n = (int)recv(client.socket, buffer, sizeof(buffer), 0);
    if (n <= 0) {
        if (n < 0 && isWouldBlock(getSocketError())) {
            return;
        }
        closeClient(client, n == 0 ? "closed by the client" : "receive error");
        return;
    }

    bool sendMessage = false;
    bool tooLong = false;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        client.input.append(buffer, n);
        if (client.input.size() > MAX_INPUT_SIZE) {
            tooLong = true;
        } else if (!client.inputMessageSent && memchr(buffer, '\n', n)) {
            client.inputMessageSent = true;
            sendMessage = true;
        }
    }

    if (tooLong) {
        closeClient(client, "input line too long");
    } else if (sendMessage) {
        sendMessageToScpiThread(SCPI_MESSAGE_PUSH_INPUT_AVAILABLE, client.index);
    }
}

static void writeClient(Client &client) {
    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags = MSG_NOSIGNAL;
#endif
    const char *data = client.sending.data() + client.sendingOffset;
    size_t remaining = client.sending.size() - client.sendingOffset;
    int n = (int)send(client.socket, data, (int)std::min<size_t>(remaining, 1024 * 1024), flags);
    if (n < 0) {
        if (!isWouldBlock(getSocketError())) {
            closeClient(client, "send error");
        }
        return;
    }
    client.sendingOffset += n;
    if (client.sendingOffset == client.sending.size()) {
        client.sending.clear();
        client.sendingOffset = 0;
    }
}

static void threadMain() {
    SocketHandle listenSocket = INVALID_SOCKET_HANDLE;
    bool listenErrorReported = false;

    while (!g_shutdownInProgress) {
        if (g_enabled && listenSocket == INVALID_SOCKET_HANDLE) {
            listenSocket = openListenSocket();
            if (listenSocket == INVALID_SOCKET_HANDLE) {
                if (!listenErrorReported) {
                    listenErrorReported = true;
                    debug_log::report("error", "push", -1, "Push port %d can't be opened", (int)platform::getPushPort());
                }
                std::this_thread::sleep_for(std::chrono::seconds(1));
                continue;
            }
            listenErrorReported = false;
        } else if (!g_enabled && listenSocket != INVALID_SOCKET_HANDLE) {
            for (int i = 0; i < MAX_CLIENTS; i++) {
                if (g_clients[i]->socket != INVALID_SOCKET_HANDLE) {
                    closeClient(*g_clients[i], "push port closed");
                }
            }
            closeSocket(listenSocket);
            listenSocket = INVALID_SOCKET_HANDLE;
        }

        if (listenSocket == INVALID_SOCKET_HANDLE) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }

        // the module fields, then the queued frames and the display go to the
        // sending buffers
        for (int i = 0; i < MAX_CLIENTS; i++) {
            Client &client = *g_clients[i];
            if (client.socket != INVALID_SOCKET_HANDLE) {
                sendFields(client);
            }
            if (client.socket != INVALID_SOCKET_HANDLE && client.sending.empty()) {
                {
                    std::lock_guard<std::mutex> lock(g_mutex);
                    client.sending.swap(client.queue);
                }
                sendDisplay(client);
            }
        }

        fd_set readSet;
        fd_set writeSet;
        FD_ZERO(&readSet);
        FD_ZERO(&writeSet);
        FD_SET(listenSocket, &readSet);
        SocketHandle maxSocket = listenSocket;
        for (int i = 0; i < MAX_CLIENTS; i++) {
            Client &client = *g_clients[i];
            if (client.socket != INVALID_SOCKET_HANDLE) {
                FD_SET(client.socket, &readSet);
                if (!client.sending.empty()) {
                    FD_SET(client.socket, &writeSet);
                }
                maxSocket = std::max(maxSocket, client.socket);
            }
        }

        timeval timeout;
        timeout.tv_sec = 0;
        timeout.tv_usec = SELECT_TIMEOUT_MS * 1000;
        int numReady = select((int)maxSocket + 1, &readSet, &writeSet, nullptr, &timeout);
        if (numReady <= 0) {
            continue;
        }

        if (FD_ISSET(listenSocket, &readSet)) {
            acceptClient(listenSocket);
        }

        for (int i = 0; i < MAX_CLIENTS; i++) {
            Client &client = *g_clients[i];
            if (client.socket != INVALID_SOCKET_HANDLE && FD_ISSET(client.socket, &readSet)) {
                readClient(client);
            }
            if (client.socket != INVALID_SOCKET_HANDLE && FD_ISSET(client.socket, &writeSet)) {
                writeClient(client);
            }
        }
    }

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (g_clients[i]->socket != INVALID_SOCKET_HANDLE) {
            closeSocket(g_clients[i]->socket);
            g_clients[i]->socket = INVALID_SOCKET_HANDLE;
        }
    }
    if (listenSocket != INVALID_SOCKET_HANDLE) {
        closeSocket(listenSocket);
    }
}

////////////////////////////////////////////////////////////////////////////////

void init() {
    for (int i = 0; i < MAX_CLIENTS; i++) {
        g_clients[i] = new Client(i);
    }
    modules::setPushSamplesHandler(onFieldSamples);
    modules::setPushSyncHandler(onFieldSync);
    // runs until the shutdown, like the debug log thread it is not joined
    std::thread(threadMain).detach();
}

void setEnabled(bool enabled) {
    g_enabled = enabled;
}

#else // __EMSCRIPTEN__: no sockets

void init() {
}

void setEnabled(bool enabled) {
}

void tick() {
}

void onClientConnected(int clientIndex) {
}

void onClientDisconnected(int clientIndex) {
}

void onInputAvailable(int clientIndex) {
}

bool subscribeLog(scpi_t *context, int level) {
    return false;
}

bool getLogSubscription(scpi_t *context, int &level) {
    return false;
}

bool subscribeFields(scpi_t *context, int interval) {
    return false;
}

bool getFieldsSubscription(scpi_t *context, int &interval) {
    return false;
}

int subscribeSamples(scpi_t *context, int slotIndex, const char *fieldName, float period) {
    return SCPI_ERROR_PUSH_PORT_ONLY;
}

int getSamplesSubscription(scpi_t *context, int slotIndex, const char *fieldName, float &period) {
    return SCPI_ERROR_PUSH_PORT_ONLY;
}

bool subscribeDisplay(scpi_t *context, int fps) {
    return false;
}

bool getDisplaySubscription(scpi_t *context, int &fps) {
    return false;
}

int requestHistory(scpi_t *context, uint32_t id, int64_t recordingId, const std::string &source, const std::string &field,
                   double from, double to, uint32_t maxPoints) {
    return SCPI_ERROR_PUSH_PORT_ONLY;
}

int requestStatistics(scpi_t *context, uint32_t id, const history::RangeMeasurement::Range &range) {
    return SCPI_ERROR_PUSH_PORT_ONLY;
}

int abortStatistics(scpi_t *context, uint32_t id) {
    return SCPI_ERROR_PUSH_PORT_ONLY;
}

bool clearSubscriptions(scpi_t *context) {
    return false;
}

void onModuleReloaded(int slotIndex) {
}

#endif

} // namespace push
} // namespace eez
