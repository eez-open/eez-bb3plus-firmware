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
#include <mutex>
#include <vector>

#include <eez/core/assets.h>

#include <bb3/system_update/firmware_image.h>

#include "module-bridge.h"

namespace eez {
namespace modules {

struct Module;

// Number of full frames that can wait to be sent while the exchange is in
// progress. If there are more, queueRecord waits for the exchange to finish.
static const int TX_QUEUE_SIZE = 4;

// What one read of the assets got (ModuleComm::readAssets).
struct AssetsRead {
    // the assets came, also the ones readAssets doesn't return (a layout BB3+
    // doesn't know, the safe mode, assets that can't be loaded)
    bool received = false;
    // the description of the firmware came (BB3_RECORD_TAG_FIRMWARE_INFO)
    bool hasFirmwareInfo = false;
    system_update::FirmwareInfo firmwareInfo;
    // of the received assets data
    uint32_t crc32 = 0;

    // the layout of the assets is the one BB3+ knows (MODULE_METADATA_VERSION)
    bool isLayoutKnown() const;
    // the firmware is for another BB3+: the description has another layout,
    // also if the assets didn't arrive, or the assets came without it
    bool isUpdateNeeded() const;
};

// Communication with the module is non blocking (except while reading the
// assets and the SCPI queries at boot, see Module::start): tick() checks the
// exchange in progress and, when it is finished, handles the received frame
// and starts the next one.
struct ModuleComm {
    Module *module = nullptr;
    ModuleBridge *bridge = nullptr;
    void *bridgeContext = nullptr;
    bool transmitFailed = false;

    // The failed exchanges in a row and the time of the first of them, see
    // reportTransmitResult
    unsigned consecutiveTransmitErrors = 0;
    uint32_t firstTransmitErrorTime = 0;

    // The requests the module didn't answer in time since its last answer
    // (SCPI requests and SYNC), the time of the first of them and the SCPI
    // timeouts counted so far (ModuleScpiTransport::timeoutCount), see
    // checkUnansweredRequests. Control thread.
    unsigned unansweredRequests = 0;
    uint32_t firstUnansweredTime = 0;
    uint32_t scpiTimeoutsCounted = 0;

    // set in the control thread, read also by the push thread (bb3/push)
    std::atomic<bool> slotInError{false};

    // set from the GUI thread, handled in Module::tick()
    std::atomic<bool> resyncRequested{false};

    // the frames received and handled, read by other threads to wait until
    // the module fields received after a moment are stored (waitForFields)
    std::atomic<uint32_t> framesReceived{0};

    // sequence number of the last SYNC sent to the module and if
    // SYNC_ACK is received for it
    uint32_t syncSeq = 0;
    bool syncAckReceived = true;

    // the coupling role the module confirmed last, 0xFF none yet
    uint8_t confirmedCouplingRole = 0xFF;

    // Received bytes and field samples (all the sampled fields) since
    // rxRateStartTime, for the rates below (updateRxRates)
    uint32_t rxRateBytes = 0;
    uint32_t rxRateSamples = 0;
    uint32_t rxRateStartTime = 0;

    // For the DIB debug page (gui/debug_info.cpp), written in the control
    // thread: the reading rate the module reports
    // (BB3_RECORD_TAG_DIAG_READING_RATE), the received data rate in KB/s, the
    // received field samples per second and the samples lost so far
    uint32_t debugReadingRate = 0;
    uint32_t debugRxKBytesPerSecond = 0;
    uint32_t debugRxSamplesPerSecond = 0;
    uint32_t debugLostSamples = 0;

    // Records sent to the module are collected in txFrame. When txFrame is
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

    // debug_log::LEVEL_MODULE: last received value of each record (key is the
    // tag), a received record is logged only when its value changes
    std::map<uint16_t, std::vector<uint8_t>> debugLogRxRecords;

    void init(Module *module_, ModuleBridge *bridge_);
    // the frame buffers, the module is not used any more
    void free();
    void queueRecord(uint16_t tag, const void *value, uint32_t valueLength);
    void closeFrame();
    bool reportTransmitResult(bool ok);
    void onRequestAnswered();
    void onRequestUnanswered(unsigned count = 1);
    void checkUnansweredRequests();
    bool transmitBlocking(uint8_t *txFrame, uint8_t *rxFrame);
    int receiveFrameBlocking(uint32_t timeoutMs);
    void setSlotInError();
    void declareInError();
    void resync();
    void sendSyncRecord(uint32_t seq);
    bool isSyncAckReceived();
    void tick(bool sendTxFrame = true);
    void startTransmit(bool sendTxFrame);
    void sendFramesVariableSize(bool sendTxFrame);
    void onFrameReceived(uint32_t frameLength);
    void onDiagRecordReceived(uint16_t tag, const uint8_t *value, uint32_t valueLength);
    void updateRxRates();
    void onFieldSamplesReceived(const uint8_t *value, uint32_t valueLength);
    // Finishes the exchange in progress, without handling the received
    // frame. True when there is no exchange in progress.
    bool finishExchange();

    // The assets from the module, blocking: at boot and for a reload
    // (Module::reloadIfAssetsChanged), while the control thread doesn't
    // exchange the frames with the module (not started, link stopped). read
    // gets what came. It returns nullptr also for assets with a layout BB3+
    // doesn't know and in the safe mode: then nothing in them is used. A read
    // that got the assets or the description stores the description
    // (getFirmwareInfo); one that got neither (a broken link) says nothing
    // about the firmware and keeps the description the module sent before.
    Assets *readAssets(AssetsRead &read);
    // the assets data, malloc'ed, nullptr on an error (reported)
    uint8_t *readAssetsData(uint32_t &length, AssetsRead &read);
    // the CRC32 of the assets in use (Module::start, Module::reload)
    uint32_t assetsCrc32 = 0;
    // The latest description of its firmware the module sent
    // (BB3_RECORD_TAG_FIRMWARE_INFO), see readAssets. Other threads (GUI,
    // SCPI) read it with getFirmwareInfo, false if there is none.
    bool getFirmwareInfo(system_update::FirmwareInfo &info);
    bool hasFirmwareInfo = false;
    system_update::FirmwareInfo firmwareInfo;
    std::mutex firmwareInfoMutex;
    // Sends the SCPI request (one chunk, it has to fit in the frame) and
    // waits for the response, blocking like readAssets: for the queries at
    // boot, before the control thread exchanges the frames with the
    // module (see modules::queryAtBoot). The other records received
    // meanwhile are ignored. False on a communication error or timeout.
    bool transactScpiBlocking(const std::vector<uint8_t> &request, std::vector<uint8_t> &response, uint32_t timeoutMs);

    // debug log
    void reportError(const char *severity, const char *format, ...);
    void logComm(int level, const char *severity, const char *format, ...);
    void logRecord(bool tx, uint16_t tag, const uint8_t *value, uint32_t valueLength);
    void logRxRecord(uint16_t tag, const uint8_t *value, uint32_t valueLength);
    void logFrame(bool tx, const uint8_t *frame, uint32_t length);
};

} // namespace modules
} // namespace eez