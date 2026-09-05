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

#include <atomic>
#include <map>
#include <vector>

#include <eez/core/assets.h>

#include "dib-bridge.h"

namespace eez {
namespace dib_generic {

struct GenericModule;

// Number of full frames that can wait to be sent while the exchange is in
// progress. If there are more, queueField waits for the exchange to finish.
static const int TX_QUEUE_SIZE = 4;

// Communication with the module is non blocking (except while reading the
// assets at boot): tick() checks the exchange in progress and, when it is
// finished, handles the received frame and starts the next one.
struct DibComm {
    GenericModule *module = nullptr;
    DibBridge *bridge = nullptr;
    void *bridgeContext = nullptr;
    bool transmitFailed = false;

    unsigned consecutiveTransmitErrors = 0;
    bool slotInError = false;

    // set from the GUI thread, handled in GenericModule::tick()
    std::atomic<bool> resyncRequested{false};

    // sequence number of the last DIB_SYNC sent to the module and if
    // DIB_SYNC_ACK is received for it
    uint32_t dibSyncSeq = 0;
    bool dibSyncAckReceived = true;

    // Received data rate and received field samples rate (all the sampled
    // fields), shown on the debug page as g_debug_dib_transfer_rate and
    // g_debug_dib_adc_sps_rx_rate
    uint32_t rxRateBytes = 0;
    uint32_t rxRateSamples = 0;
    uint32_t rxRateStartTime = 0;

    // Fields sent to the module are collected in txFrame. When txFrame is
    // full it is moved to txQueue. Frames from txQueue are sent first, then
    // txFrame.
    uint8_t *txFrame = nullptr;
    uint8_t *rxFrame = nullptr;
    int txFramePos = 0;

    uint8_t *txQueue[TX_QUEUE_SIZE] = {};
    int txQueueLength[TX_QUEUE_SIZE] = {};
    int txQueueHead = 0;
    int txQueueCount = 0;

    // fixed frame size bridge: exchange started with transmit_start
    bool transmitInProgress = false;

    // set while the received frame in rxFrame is handled
    bool handlingRxFrame = false;

    // debug_log::LEVEL_DIB: last received value of each field (key is the
    // tag and the channel index), a received field is logged only when its
    // value changes
    std::map<uint32_t, std::vector<uint8_t>> debugLogRxFields;

    void init(GenericModule *module_, DibBridge *bridge_, void *bridgeContext_);
    void queueField(uint16_t tag, const uint8_t *channelIndex, const void *value, uint32_t valueLength);
    void closeFrame();
    bool reportTransmitResult(bool ok);
    bool transmitBlocking(uint8_t *txFrame, uint8_t *rxFrame);
    int receiveAssetsFrame(uint32_t timeoutMs);
    void resync();
    void sendDibSyncField(uint32_t seq);
    bool isDibSyncAckReceived();
    void tick(bool sendTxFrame = true);
    void startTransmit(bool sendTxFrame);
    void sendFramesVariableSize(bool sendTxFrame);
    void onFrameReceived(uint32_t frameLength);
    void onDiagFieldReceived(uint16_t tag, const uint8_t *value, uint32_t valueLength);
    void updateRxRates();
    void onFieldSamplesReceived(const uint8_t *value, uint32_t valueLength);
    Assets *readAssets();
    // Sends the SCPI request (one chunk, it has to fit in the frame) and
    // waits for the response, blocking like readAssets: for the queries at
    // boot, before the high priority thread exchanges the frames with the
    // module (see dib_generic::queryAtBoot). The other fields received
    // meanwhile are ignored. False on a communication error or timeout.
    bool transactScpiBlocking(const std::vector<uint8_t> &request, std::vector<uint8_t> &response, uint32_t timeoutMs);

    // debug log
    void reportError(const char *severity, const char *format, ...);
    void logComm(int level, const char *severity, const char *format, ...);
    void logField(bool tx, uint16_t tag, int channelIndex, const uint8_t *value, uint32_t valueLength);
    void logRxField(uint16_t tag, const uint8_t *value, uint32_t valueLength);
    void logFrame(bool tx, const uint8_t *frame, uint32_t length);
};

} // namespace dib_generic
} // namespace eez