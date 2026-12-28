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

#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <memory.h>

#include <thread>

#include <eez/conf-internal.h>
#include <eez/core/util.h>

#include <bb3/assets.h>
#include <bb3/debug_log.h>
#include <bb3/event_queue.h>
#include <bb3/platform/platform.h>
#include <bb3/scpi/registry.h>

#include <bb3-protocol.h>

#include "module.h"
#include "module-comm.h"

namespace eez {
namespace modules {

// After MAX_CONSECUTIVE_TRANSMIT_ERRORS failed transmits (or send/receive
// with variable frame size bridge) in a row, the first of them at least
// TRANSMIT_ERRORS_TIME_MS ago, the slot is declared in error and there is no
// more communication with the module. The time keeps a burst of fast failures
// (CRC errors while the module restarts its SPI) from putting the slot in
// error.
static const unsigned MAX_CONSECUTIVE_TRANSMIT_ERRORS = 10;
static const uint32_t TRANSMIT_ERRORS_TIME_MS = 1000;

// A module that stops answering is declared in error too: when it hasn't
// answered MAX_UNANSWERED_REQUESTS requests in a row (SCPI requests, SYNC) and
// the first of them was UNANSWERED_REQUESTS_TIME_MS ago. On USB the writes
// succeed while the module sends nothing, so the transmit errors don't
// count it. The time keeps a short stall (a few SYNC_ACK timeouts of 100 ms
// in a row) from putting the slot in error.
static const unsigned MAX_UNANSWERED_REQUESTS = 5;
static const uint32_t UNANSWERED_REQUESTS_TIME_MS = 5000;

// The record header (BB3_RECORD_HEADER_SIZE bytes): uint16_t tag followed by
// uint32_t length, see "Records" in docs/module_protocol.md
static void writeRecordHeader(uint8_t *p, uint16_t tag, uint32_t length) {
    memcpy(p, &tag, sizeof(tag));
    memcpy(p + sizeof(tag), &length, sizeof(length));
}

static void readRecordHeader(const uint8_t *p, uint16_t &tag, uint32_t &length) {
    memcpy(&tag, p, sizeof(tag));
    memcpy(&length, p + sizeof(tag), sizeof(length));
}

static const uint32_t MAX_ASSETS_SIZE = 16 * 1024 * 1024;

// how long to wait for the assets record after it was requested
static const uint32_t ASSETS_RESPONSE_TIMEOUT_MS = 1000;

// how long to wait for each following assets frame from the variable frame
// size bridge
static const uint32_t ASSETS_FRAME_TIMEOUT_MS = 1000;

// longer record values are truncated in the debug log
static const uint32_t DEBUG_LOG_MAX_RECORD_DATA_LENGTH = 256;

static uint32_t getRecordsLength(const uint8_t *frame, uint32_t frameLength);

void ModuleComm::init(Module *module_, ModuleBridge *bridge_) {
    module = module_;
    bridge = bridge_;

    bool allocated = true;

    txFrame = (uint8_t *)calloc(bridge->frameSize, 1);
    rxFrame = (uint8_t *)malloc(bridge->frameSize);
    allocated = txFrame && rxFrame;

    for (int i = 0; i < TX_QUEUE_SIZE; i++) {
        txQueue[i] = (uint8_t *)calloc(bridge->frameSize, 1);
        allocated = allocated && txQueue[i];
    }

    if (!allocated) {
        modules::reportModuleError(module->slotIndex, "memory allocation failed for the frame buffers");
        free();
    }
}

void ModuleComm::free() {
    ::free(txFrame);
    ::free(rxFrame);
    txFrame = nullptr;
    rxFrame = nullptr;
    for (int i = 0; i < TX_QUEUE_SIZE; i++) {
        ::free(txQueue[i]);
        txQueue[i] = nullptr;
    }
}

// Queues a record (tag, length, value) for sending to the module.
void ModuleComm::queueRecord(uint16_t tag, const void *value, uint32_t valueLength) {
    if (!txFrame) {
        return;
    }

    if (BB3_RECORD_HEADER_SIZE + valueLength > (uint32_t)bridge->frameSize) {
        reportError("error", "Record %d too large", (int)tag);
        return;
    }

    if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
        logRecord(true, tag, (const uint8_t *)value, valueLength);
    }

    if (txFramePos + BB3_RECORD_HEADER_SIZE + valueLength > (uint32_t)bridge->frameSize) {
        closeFrame();
    }

    uint8_t *p = txFrame + txFramePos;
    writeRecordHeader(p, tag, valueLength);
    if (valueLength > 0) {
        memcpy(p + BB3_RECORD_HEADER_SIZE, value, valueLength);
    }

    txFramePos += (int)(BB3_RECORD_HEADER_SIZE + valueLength);
}

// Moves txFrame, if it has any records, to txQueue, so no more records are
// added to it. If txQueue is full, waits for the frames in it to be sent.
void ModuleComm::closeFrame() {
    if (!txFrame || txFramePos == 0) {
        return;
    }

    while (txQueueCount == TX_QUEUE_SIZE) {
        if (slotInError || handlingRxFrame) {
            // Frame can't be sent anyway or, while the received frame is
            // handled, rxFrame can't be used for the next one.
            if (handlingRxFrame) {
                reportError("error", "Tx queue overflow, frame dropped");
            }
            memset(txFrame, 0, bridge->frameSize);
            txFramePos = 0;
            return;
        }
        // only frames from txQueue are sent here, txFrame is not finished
        tick(false);
        std::this_thread::yield();
    }

    int i = (txQueueHead + txQueueCount) % TX_QUEUE_SIZE;
    uint8_t *frame = txQueue[i];
    txQueue[i] = txFrame;
    txQueueLength[i] = txFramePos;
    txQueueCount++;

    // frames in txQueue are zero filled after they are sent
    txFrame = frame;
    txFramePos = 0;
}

bool ModuleComm::reportTransmitResult(bool ok) {
    if (!ok) {
        // transmit is called every tick, report only the first of consecutive failures
        if (!transmitFailed) {
            reportError("warning", "Transmit failed");
            transmitFailed = true;
        }
        if (consecutiveTransmitErrors++ == 0) {
            firstTransmitErrorTime = millis();
        }
        uint32_t elapsed = millis() - firstTransmitErrorTime;
        if (consecutiveTransmitErrors >= MAX_CONSECUTIVE_TRANSMIT_ERRORS && elapsed >= TRANSMIT_ERRORS_TIME_MS && !slotInError) {
            reportError("error", "Declared in error after %u consecutive transmit failures in %u ms",
                consecutiveTransmitErrors, (unsigned)elapsed);
            declareInError();
        }
        return false;
    }
    if (transmitFailed && DebugLogEnabled(debug_log::LEVEL_BASIC)) {
        logComm(debug_log::LEVEL_BASIC, "info", "Transmit OK after %u failures", consecutiveTransmitErrors);
    }
    transmitFailed = false;
    consecutiveTransmitErrors = 0;
    return true;
}

// The module answered a request (SYNC_ACK, SCPI_RESPONSE), also one that came
// too late: it is alive.
void ModuleComm::onRequestAnswered() {
    unansweredRequests = 0;
}

void ModuleComm::onRequestUnanswered(unsigned count) {
    if (unansweredRequests == 0) {
        firstUnansweredTime = millis();
    }
    unansweredRequests += count;
}

// Control thread, every tick: the SCPI timeouts of the other threads are
// counted, then the slot is declared in error if the module stopped answering
// (MAX_UNANSWERED_REQUESTS).
void ModuleComm::checkUnansweredRequests() {
    uint32_t scpiTimeouts = module->scpiTransport.timeoutCount.load();
    if (scpiTimeouts != scpiTimeoutsCounted) {
        onRequestUnanswered(scpiTimeouts - scpiTimeoutsCounted);
        scpiTimeoutsCounted = scpiTimeouts;
    }

    if (slotInError || unansweredRequests < MAX_UNANSWERED_REQUESTS) {
        return;
    }
    uint32_t elapsed = millis() - firstUnansweredTime;
    if (elapsed < UNANSWERED_REQUESTS_TIME_MS) {
        return;
    }
    reportError("error", "Declared in error, the module didn't answer %u requests in %u ms",
        unansweredRequests, (unsigned)elapsed);
    declareInError();
}

// The SCPI queries at boot (transactScpiBlocking): the request id is 0,
// ModuleScpiTransport starts from 1.
static const uint16_t BOOT_SCPI_REQUEST_ID = 0;
// the responses of the queries at boot are small
static const uint32_t MAX_BOOT_SCPI_RESPONSE_SIZE = 64 * 1024;

// One request chunk and the response chunks, see "SCPI transport" in
// docs/module_protocol.md.
bool ModuleComm::transactScpiBlocking(const std::vector<uint8_t> &request, std::vector<uint8_t> &response, uint32_t timeoutMs) {
    if (!txFrame) {
        return false;
    }

    uint32_t maxData = bridge->frameSize - BB3_RECORD_HEADER_SIZE - sizeof(bb3_scpi_chunk_header_t);
    if (request.size() > maxData) {
        reportError("error", "SCPI request at boot too large: %u", (unsigned)request.size());
        return false;
    }

    // the request, one chunk
    bb3_scpi_chunk_header_t requestHeader = {};
    requestHeader.request_id = BOOT_SCPI_REQUEST_ID;
    requestHeader.flags = BB3_SCPI_CHUNK_FIRST | BB3_SCPI_CHUNK_LAST;
    requestHeader.total_length = (uint32_t)request.size();
    uint32_t recordLength = (uint32_t)sizeof(requestHeader) + requestHeader.total_length;
    memset(txFrame, 0, bridge->frameSize);
    writeRecordHeader(txFrame, BB3_RECORD_TAG_SCPI_REQUEST, recordLength);
    uint8_t *chunk = txFrame + BB3_RECORD_HEADER_SIZE;
    memcpy(chunk, &requestHeader, sizeof(requestHeader));
    memcpy(chunk + sizeof(requestHeader), request.data(), request.size());

    uint32_t txFrameLength = BB3_RECORD_HEADER_SIZE + recordLength;
    if (DebugLogEnabled(debug_log::LEVEL_MODULE_FRAMES)) {
        logFrame(true, txFrame, txFrameLength);
    }
    bool ok;
    if (bridge->variableFrameSize) {
        ok = reportTransmitResult(bridge->send(bridgeContext, txFrame, txFrameLength) == 0);
    } else {
        ok = transmitBlocking(txFrame, rxFrame);
    }

    // all the following frames sent to the module are empty
    memset(txFrame, 0, bridge->frameSize);

    // the response chunks
    bool responseStarted = false;
    uint32_t responseLength = 0;
    uint32_t responseReceivedLength = 0;
    uint32_t requestTime = millis();
    while (ok) {
        uint32_t elapsed = millis() - requestTime;
        if (elapsed >= timeoutMs) {
            reportError("error", "SCPI response at boot timeout");
            return false;
        }

        int rxFrameLength = receiveFrameBlocking(timeoutMs - elapsed);
        if (rxFrameLength < 0) {
            return false;
        }
        if (rxFrameLength == 0) {
            continue;
        }

        if (DebugLogEnabled(debug_log::LEVEL_MODULE_FRAMES)) {
            logFrame(false, rxFrame, getRecordsLength(rxFrame, rxFrameLength));
        }

        uint32_t pos = 0;
        while (pos + BB3_RECORD_HEADER_SIZE <= (uint32_t)rxFrameLength) {
            uint16_t recordTag;
            uint32_t length;
            readRecordHeader(rxFrame + pos, recordTag, length);
            if (recordTag == BB3_RECORD_TAG_NONE) {
                break;
            }
            pos += BB3_RECORD_HEADER_SIZE;
            if (length > (uint32_t)rxFrameLength - pos) {
                break;
            }
            const uint8_t *value = rxFrame + pos;
            pos += length;

            bb3_scpi_chunk_header_t header;
            if (recordTag != BB3_RECORD_TAG_SCPI_RESPONSE || length < sizeof(header)) {
                continue;
            }
            memcpy(&header, value, sizeof(header));
            if (header.request_id != BOOT_SCPI_REQUEST_ID) {
                continue;
            }
            const uint8_t *data = value + sizeof(header);
            uint32_t dataLength = length - (uint32_t)sizeof(header);

            if (header.flags & BB3_SCPI_CHUNK_FIRST) {
                if (header.total_length > MAX_BOOT_SCPI_RESPONSE_SIZE) {
                    reportError("error", "SCPI response at boot too large: %u", (unsigned)header.total_length);
                    return false;
                }
                responseLength = header.total_length;
                responseReceivedLength = 0;
                response.assign(header.total_length, 0);
                responseStarted = true;
            }
            if (responseStarted && header.offset == responseReceivedLength && header.offset + dataLength <= responseLength) {
                memcpy(response.data() + header.offset, data, dataLength);
                responseReceivedLength += dataLength;
                if ((header.flags & BB3_SCPI_CHUNK_LAST) && responseReceivedLength == responseLength) {
                    return true;
                }
            } else {
                responseStarted = false;
            }
        }
    }

    return false;
}

// Exchanges one frame (fixed frame size bridge) and waits for it to finish.
// Only while no exchange is started from tick(): reading the assets and the
// SCPI queries at boot.
bool ModuleComm::transmitBlocking(uint8_t *txFrame, uint8_t *rxFrame) {
    if (bridge->transmit_start(bridgeContext, txFrame, bridge->frameSize) != 0) {
        return reportTransmitResult(false);
    }

    int result;
    while ((result = bridge->transmit_poll(bridgeContext, rxFrame, bridge->frameSize)) == 0) {
        std::this_thread::yield();
    }

    return reportTransmitResult(result > 0);
}

// Receives the next frame into rxFrame while reading the assets or a SCPI
// response at boot. With fixed frame size bridge an empty frame is sent to
// get it. Returns received frame length, 0 if there is no frame received
// within timeoutMs (variable frame size bridge only) or -1 on error.
int ModuleComm::receiveFrameBlocking(uint32_t timeoutMs) {
    if (bridge->variableFrameSize) {
        int rxFrameLength = bridge->receive(bridgeContext, rxFrame, bridge->frameSize, timeoutMs);
        return reportTransmitResult(rxFrameLength >= 0) ? rxFrameLength : -1;
    }
    return transmitBlocking(txFrame, rxFrame) ? (int)bridge->frameSize : -1;
}

// No more frames are exchanged until resync. Called from the control
// thread.
void ModuleComm::setSlotInError() {
    slotInError = true;
    module->setTestResult(TEST_FAILED);
    // module commands are not available while the slot is in error
    eez::scpi::unregisterModuleCommands(module->slotIndex);
    module->scpiTransport.cancel();
}

// The communication failed (reportError says how): the slot is put in error
// and the user is told.
void ModuleComm::declareInError() {
    setSlotInError();
    event_queue::pushEvent(event_queue::EVENT_ERROR_SLOT1_COMM_ERROR + module->slotIndex);
}

// Clears the error state, after communication with the module failed, so
// that frames are exchanged again. Exchange in progress, if any, is finished
// in the next tick().
void ModuleComm::resync() {
    if (DebugLogEnabled(debug_log::LEVEL_BASIC)) {
        logComm(debug_log::LEVEL_BASIC, nullptr, "Resync");
    }
    // received records are logged again
    debugLogRxRecords.clear();

    if (txFrame) {
        memset(txFrame, 0, bridge->frameSize);
    }
    txFramePos = 0;
    while (txQueueCount > 0) {
        memset(txQueue[txQueueHead], 0, bridge->frameSize);
        txQueueHead = (txQueueHead + 1) % TX_QUEUE_SIZE;
        txQueueCount--;
    }
    transmitFailed = false;
    consecutiveTransmitErrors = 0;
    unansweredRequests = 0;
    scpiTimeoutsCounted = module->scpiTransport.timeoutCount.load();
    syncAckReceived = true;
    slotInError = false;
}

// Queues SYNC, after all the queued records, and from now on
// isSyncAckReceived() is false until the module acknowledges it.
void ModuleComm::sendSyncRecord(uint32_t seq) {
    if (!txFrame || slotInError) {
        return;
    }
    syncSeq = seq;
    syncAckReceived = false;
    module->queueFields();
    queueRecord(BB3_RECORD_TAG_SYNC, &seq, sizeof(seq));
    // SYNC must be the last record in the frame
    closeFrame();
    // start sending it now, if the bridge is not busy
    tick(false);
}

bool ModuleComm::isSyncAckReceived() {
    return syncAckReceived;
}

// Called every tick of the control thread, never waits for the module.
//
// Fixed frame size bridge: if the exchange in progress is finished the
// received frame is handled. Then, if there is no exchange in progress, the
// next frame is started: frame from txQueue or, if sendTxFrame is true,
// txFrame. txFrame is sent even if there are no queued records, unused rest of
// the frame is zero filled (BB3_RECORD_TAG_NONE), so the module can send its
// records.
//
// Variable frame size bridge: frames are sent only if there are queued
// records and all the frames received so far are handled.
void ModuleComm::tick(bool sendTxFrame) {
    if (!txFrame || slotInError) {
        return;
    }

    if (bridge->variableFrameSize) {
        sendFramesVariableSize(sendTxFrame);
        return;
    }

    if (transmitInProgress) {
        int result = bridge->transmit_poll(bridgeContext, rxFrame, bridge->frameSize);
        if (result == 0) {
            return;
        }

        transmitInProgress = false;

        if (reportTransmitResult(result > 0)) {
            handlingRxFrame = true;
            onFrameReceived(bridge->frameSize);
            handlingRxFrame = false;
        }

        if (slotInError) {
            return;
        }
    }

    startTransmit(sendTxFrame);
}

void ModuleComm::startTransmit(bool sendTxFrame) {
    if (txQueueCount == 0) {
        if (!sendTxFrame) {
            return;
        }
        module->queueFields();
        // queueFields could fill txQueue and start the exchange in closeFrame
        if (transmitInProgress) {
            return;
        }
    }


    // queueFields could move txFrame to txQueue
    uint8_t *frame = txQueueCount > 0 ? txQueue[txQueueHead] : txFrame;

    if (DebugLogEnabled(debug_log::LEVEL_MODULE_FRAMES)) {
        logFrame(true, frame, frame == txFrame ? txFramePos : txQueueLength[txQueueHead]);
    }

    // bridge copies the frame, so it can be cleared right away
    bool ok = bridge->transmit_start(bridgeContext, frame, bridge->frameSize) == 0;

    memset(frame, 0, bridge->frameSize);
    if (frame == txFrame) {
        txFramePos = 0;
    } else {
        txQueueHead = (txQueueHead + 1) % TX_QUEUE_SIZE;
        txQueueCount--;
    }

    if (ok) {
        transmitInProgress = true;
    } else {
        reportTransmitResult(false);
    }
}

void ModuleComm::sendFramesVariableSize(bool sendTxFrame) {
    if (sendTxFrame) {
        module->queueFields();
        closeFrame();
    }

    // send and receive count as one attempt
    bool ok = true;
    while (txQueueCount > 0) {
        uint8_t *frame = txQueue[txQueueHead];
        if (DebugLogEnabled(debug_log::LEVEL_MODULE_FRAMES)) {
            logFrame(true, frame, txQueueLength[txQueueHead]);
        }
        if (bridge->send(bridgeContext, frame, txQueueLength[txQueueHead]) != 0) {
            ok = false;
        }
        memset(frame, 0, bridge->frameSize);
        txQueueHead = (txQueueHead + 1) % TX_QUEUE_SIZE;
        txQueueCount--;
    }

    int rxFrameLength;
    while ((rxFrameLength = bridge->receive(bridgeContext, rxFrame, bridge->frameSize, 0)) > 0) {
        handlingRxFrame = true;
        onFrameReceived(rxFrameLength);
        handlingRxFrame = false;
    }
    if (rxFrameLength < 0) {
        ok = false;
    }
    reportTransmitResult(ok);
}

// Received frame contains records (tag, length, data) until
// BB3_RECORD_TAG_NONE or the end of the frame. Each record must fit in one
// frame. The chunks of the assets are skipped: the module goes on sending
// them after a read of the assets that ended before them (readAssetsData).
void ModuleComm::onFrameReceived(uint32_t frameLength) {
    rxRateBytes += frameLength;

    if (DebugLogEnabled(debug_log::LEVEL_MODULE_FRAMES)) {
        logFrame(false, rxFrame, getRecordsLength(rxFrame, frameLength));
    }

    uint32_t pos = 0;
    while (pos + BB3_RECORD_HEADER_SIZE <= frameLength) {
        uint16_t tag;
        uint32_t length;
        readRecordHeader(rxFrame + pos, tag, length);

        if (tag == BB3_RECORD_TAG_NONE) {
            break;
        }

        pos += BB3_RECORD_HEADER_SIZE;

        if (length > frameLength - pos) {
            reportError("error", "Invalid record %d length: %u", (int)tag, (unsigned)length);
            break;
        }

        if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
            logRxRecord(tag, rxFrame + pos, length);
        }

        if (tag == BB3_RECORD_TAG_FIELD_SAMPLES) {
            onFieldSamplesReceived(rxFrame + pos, length);
        } else if (tag == BB3_RECORD_TAG_FIELD_SYNC) {
            module->fieldStreams.onSyncReceived(rxFrame + pos, length);
        } else if (tag == BB3_RECORD_TAG_SYNC_ACK) {
            onRequestAnswered();
            uint32_t seq;
            if (length == sizeof(seq)) {
                memcpy(&seq, rxFrame + pos, sizeof(seq));
                if (seq == syncSeq) {
                    syncAckReceived = true;
                }
            }
        } else if (tag == BB3_RECORD_TAG_DIAG_READING_RATE) {
            onDiagRecordReceived(tag, rxFrame + pos, length);
        } else if (tag == BB3_RECORD_TAG_TRACE_DATA) {
            module->onTraceDataReceived(rxFrame + pos, length);
        } else if (tag == BB3_RECORD_TAG_SCPI_RESPONSE) {
            onRequestAnswered();
            module->scpiTransport.onResponseRecord(rxFrame + pos, length);
        } else if (tag == BB3_RECORD_TAG_SYNC_REQUEST) {
            module->syncRequestSeq++;
        } else if (tag == BB3_RECORD_TAG_COUPLING_ACK) {
            if (length == sizeof(uint8_t)) {
                // the module puts its sync request before the acknowledgement
                module->couplingRoleAckSyncSeq = module->syncRequestSeq.load();
                module->couplingRoleAck = rxFrame[pos];
                if (rxFrame[pos] != confirmedCouplingRole) {
                    // the ratings of the module are other ones in the new role
                    // (e.g. the limits of the function generator)
                    if (confirmedCouplingRole != 0xFF) {
                        module->client.requestRefresh();
                    }
                    confirmedCouplingRole = rxFrame[pos];
                }
            }
        } else if (tag >= BB3_RECORD_TAG_MODULE_FIELD_START) {
            module->onModuleFieldReceived(tag, rxFrame + pos, length);
        }

        pos += length;
    }

    framesReceived++;
}

// BB3_RECORD_TAG_DIAG_READING_RATE
void ModuleComm::onDiagRecordReceived(uint16_t tag, const uint8_t *value, uint32_t valueLength) {
    uint32_t diagValue;
    if (valueLength != sizeof(diagValue)) {
        return;
    }
    memcpy(&diagValue, value, sizeof(diagValue));
    debugReadingRate = diagValue;
}

// Once per second stores the rate of data (frame bytes) received from the
// module in KB/s and the rate of received field samples per second.
void ModuleComm::updateRxRates() {
    uint32_t elapsed = millis() - rxRateStartTime;
    if (elapsed < 1000) {
        return;
    }
    debugRxKBytesPerSecond = (uint32_t)((uint64_t)rxRateBytes * 1000 / elapsed / 1024);
    debugRxSamplesPerSecond = (uint32_t)((uint64_t)rxRateSamples * 1000 / elapsed);
    rxRateBytes = 0;
    rxRateSamples = 0;
    rxRateStartTime += elapsed;
}

// Field samples (BB3_RECORD_TAG_FIELD_SAMPLES) go to the field streams of the
// module, the lost samples are counted for the debug page.
void ModuleComm::onFieldSamplesReceived(const uint8_t *value, uint32_t valueLength) {
    uint32_t lostSamples = 0;
    rxRateSamples += module->fieldStreams.onSamplesReceived(value, valueLength, lostSamples);
    debugLostSamples += lostSamples;
}

// Assets are requested by sending an empty assets record (tag with zero
// length) in the first frame. The module answers, from one of the following
// frames on, with the firmware info and the assets in chunks: an assets record
// in each frame, bb3_assets_chunk_header_t and a part of the assets, in order.
// Until the first chunk (the offset 0) comes, for up to
// ASSETS_RESPONSE_TIMEOUT_MS, the other records are skipped: the frames the
// module built before it got the request can have any records, also chunks of
// the assets it sent before. A chunk with the offset 0 starts the assets
// again. A chunk that doesn't continue the assets (a frame was lost) ends the
// read. With variable frame size bridge the request frame contains only the
// assets record and the frames with the response can be of any size.
uint8_t *ModuleComm::readAssetsData(uint32_t &assetsLength, AssetsRead &read) {
    if (!txFrame) {
        return nullptr;
    }

    writeRecordHeader(txFrame, BB3_RECORD_TAG_ASSETS, 0);
    if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
        logComm(debug_log::LEVEL_MODULE, nullptr, "Assets requested");
        if (DebugLogEnabled(debug_log::LEVEL_MODULE_FRAMES)) {
            logFrame(true, txFrame, BB3_RECORD_HEADER_SIZE);
        }
    }
    bool ok;
    if (bridge->variableFrameSize) {
        ok = reportTransmitResult(bridge->send(bridgeContext, txFrame, BB3_RECORD_HEADER_SIZE) == 0);
    } else {
        ok = transmitBlocking(txFrame, rxFrame);
    }

    // all the following frames sent to the module are empty
    memset(txFrame, 0, bridge->frameSize);

    uint8_t *assetsData = nullptr;
    uint32_t length = 0;    // of the assets, from the chunks
    uint32_t assetsPos = 0; // bytes of the assets so far
    bool started = false;   // the chunk with the offset 0 came
    bool done = !ok;        // a request not sent is already reported
    uint32_t requestTime = millis();
    // the request, then the last chunk
    uint32_t waitStartTime = requestTime;
    while (!done) {
        uint32_t timeout = started ? ASSETS_FRAME_TIMEOUT_MS : ASSETS_RESPONSE_TIMEOUT_MS;
        uint32_t elapsed = millis() - waitStartTime;
        if (elapsed >= timeout) {
            reportError("error", started ? "Assets frame timeout" : "Missing assets record");
            break;
        }

        int rxFrameLength = receiveFrameBlocking(timeout - elapsed);
        if (rxFrameLength < 0) {
            // already reported
            break;
        }

        if (DebugLogEnabled(debug_log::LEVEL_MODULE_FRAMES)) {
            logFrame(false, rxFrame, getRecordsLength(rxFrame, rxFrameLength));
        }

        uint32_t pos = 0;
        while (!done && pos + BB3_RECORD_HEADER_SIZE <= (uint32_t)rxFrameLength) {
            uint16_t tag;
            uint32_t recordLength;
            readRecordHeader(rxFrame + pos, tag, recordLength);
            pos += BB3_RECORD_HEADER_SIZE;
            if (tag == BB3_RECORD_TAG_NONE || recordLength > (uint32_t)rxFrameLength - pos) {
                break;
            }
            const uint8_t *value = rxFrame + pos;
            pos += recordLength;

            if (tag == BB3_RECORD_TAG_FIRMWARE_INFO) {
                read.hasFirmwareInfo = system_update::decodeFirmwareInfo(value, recordLength, read.firmwareInfo) &&
                    read.firmwareInfo.target == BB3_FIRMWARE_TARGET_MODULE;
                continue;
            }

            bb3_assets_chunk_header_t chunk;
            if (tag != BB3_RECORD_TAG_ASSETS || recordLength < sizeof(chunk)) {
                continue;
            }
            memcpy(&chunk, value, sizeof(chunk));
            uint32_t n = recordLength - (uint32_t)sizeof(chunk);

            if (chunk.offset == 0) {
                if (chunk.total_length == 0 || chunk.total_length > MAX_ASSETS_SIZE) {
                    reportError("error", "Invalid assets length: %u", (unsigned)chunk.total_length);
                    done = true;
                    break;
                }
                if (chunk.total_length != length) {
                    // use global free, eez::free belongs to the eez allocator
                    ::free(assetsData);
                    assetsData = (uint8_t *)malloc(chunk.total_length);
                    if (!assetsData) {
                        reportError("error", "Memory allocation failed for assets");
                        done = true;
                        break;
                    }
                    length = chunk.total_length;
                }
                assetsPos = 0;
                started = true;
            } else if (!started) {
                // the assets the module sent before the request
                continue;
            }

            if (chunk.total_length != length || chunk.offset != assetsPos || n > length - assetsPos) {
                reportError("error", "Assets frame lost: the chunk at %u, expected %u", (unsigned)chunk.offset, (unsigned)assetsPos);
                done = true;
                break;
            }

            memcpy(assetsData + assetsPos, value + sizeof(chunk), n);
            assetsPos += n;
            waitStartTime = millis();

            if (assetsPos == length) {
                if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
                    logComm(debug_log::LEVEL_MODULE, nullptr, "Assets received, %u bytes in %u ms",
                        (unsigned)length, (unsigned)(millis() - requestTime));
                }
                read.received = true;
                done = true;
            }
        }
    }

    if (!read.received) {
        ::free(assetsData);
        return nullptr;
    }

    assetsLength = length;
    return assetsData;
}

Assets *ModuleComm::readAssets(AssetsRead &read) {
    read = AssetsRead();
    uint32_t length = 0;
    uint8_t *assetsData = readAssetsData(length, read);

    if (read.received || read.hasFirmwareInfo) {
        std::lock_guard<std::mutex> lock(firmwareInfoMutex);
        hasFirmwareInfo = read.hasFirmwareInfo;
        firmwareInfo = read.firmwareInfo;
    }

    // also when the assets didn't arrive: the module can send them in a way
    // this BB3+ can't read
    if (read.isUpdateNeeded()) {
        reportError("error", "The layout of the assets is %d, BB3+ knows %d", (int)read.firmwareInfo.metadataVersion, (int)MODULE_METADATA_VERSION);
        ::free(assetsData);
        return nullptr;
    }

    if (!assetsData) {
        return nullptr;
    }

    read.crc32 = crc32(assetsData, length);

    if (platform::isSafeMode()) {
        ::free(assetsData);
        return nullptr;
    }

    Assets *assets = loadExternalAssets(assetsData, length, nullptr);
    if (!assets) {
        reportError("error", "Failed to load assets");
    }

    ::free(assetsData);

    return assets;
}

bool ModuleComm::getFirmwareInfo(system_update::FirmwareInfo &info) {
    std::lock_guard<std::mutex> lock(firmwareInfoMutex);
    info = firmwareInfo;
    return hasFirmwareInfo;
}

bool AssetsRead::isLayoutKnown() const {
    return hasFirmwareInfo && firmwareInfo.metadataVersion == MODULE_METADATA_VERSION;
}

bool AssetsRead::isUpdateNeeded() const {
    return (received || hasFirmwareInfo) && !isLayoutKnown();
}

bool ModuleComm::finishExchange() {
    if (!transmitInProgress) {
        return true;
    }
    if (bridge->transmit_poll(bridgeContext, rxFrame, bridge->frameSize) == 0) {
        return false;
    }
    transmitInProgress = false;
    return true;
}

////////////////////////////////////////////////////////////////////////////////
// Debug log

static const char *getRecordTagName(uint16_t tag) {
    switch (tag) {
    case BB3_RECORD_TAG_ASSETS: return "ASSETS";
    case BB3_RECORD_TAG_SYNC: return "SYNC";
    case BB3_RECORD_TAG_SYNC_ACK: return "SYNC_ACK";
    case BB3_RECORD_TAG_SCPI_REQUEST: return "SCPI_REQUEST";
    case BB3_RECORD_TAG_SCPI_RESPONSE: return "SCPI_RESPONSE";
    case BB3_RECORD_TAG_SYNC_REQUEST: return "SYNC_REQUEST";
    case BB3_RECORD_TAG_INHIBIT: return "INHIBIT";
    case BB3_RECORD_TAG_ALL_OUTPUTS_OFF: return "ALL_OUTPUTS_OFF";
    case BB3_RECORD_TAG_FIELD_STREAM: return "FIELD_STREAM";
    case BB3_RECORD_TAG_FIELD_SAMPLES: return "FIELD_SAMPLES";
    case BB3_RECORD_TAG_FIELD_SYNC: return "FIELD_SYNC";
    case BB3_RECORD_TAG_FIRMWARE_INFO: return "FIRMWARE_INFO";
    case BB3_RECORD_TAG_ACTION: return "ACTION";
    case BB3_RECORD_TAG_TRACE_DATA: return "TRACE_DATA";
    case BB3_RECORD_TAG_DIAG_READING_RATE: return "DIAG_READING_RATE";
    }
    return tag >= BB3_RECORD_TAG_MODULE_FIELD_START ? "MODULE_FIELD" : "UNKNOWN";
}

// Length of the records in the frame (up to BB3_RECORD_TAG_NONE), the whole
// frame if a record is longer than the rest of the frame (a broken frame).
static uint32_t getRecordsLength(const uint8_t *frame, uint32_t frameLength) {
    uint32_t pos = 0;
    while (pos + BB3_RECORD_HEADER_SIZE <= frameLength) {
        uint16_t tag;
        uint32_t length;
        readRecordHeader(frame + pos, tag, length);
        if (tag == BB3_RECORD_TAG_NONE) {
            break;
        }
        pos += BB3_RECORD_HEADER_SIZE;
        if (length > frameLength - pos) {
            return frameLength;
        }
        pos += length;
    }
    return pos;
}

// Error (or warning) of the communication with the module, on stderr and in
// the debug log (LEVEL_BASIC), like modules::reportModuleError.
void ModuleComm::reportError(const char *severity, const char *format, ...) {
    char message[256];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    fprintf(stderr, "module in slot %d: %s\n", module->slotIndex + 1, message);

    if (DebugLogEnabled(debug_log::LEVEL_BASIC)) {
        logComm(debug_log::LEVEL_BASIC, severity, "%s", message);
    }
}

void ModuleComm::logComm(int level, const char *severity, const char *format, ...) {
    debug_log::Record record(level, "module");
    record.severity(severity);
    record.slot(module->slotIndex);
    record.str("type", "comm");
    va_list args;
    va_start(args, format);
    record.vmsg(format, args);
    va_end(args);
    record.write();
}

// LEVEL_MODULE: record sent or received.
void ModuleComm::logRecord(bool tx, uint16_t tag, const uint8_t *value, uint32_t valueLength) {
    const char *name = getRecordTagName(tag);
    ModuleFieldMetadata *moduleField = nullptr;
    if (tag >= BB3_RECORD_TAG_MODULE_FIELD_START && module->assets) {
        Metadata *metadata = module->getMetadata();
        uint32_t fieldIndex = tag - BB3_RECORD_TAG_MODULE_FIELD_START;
        if (fieldIndex < metadata->moduleFields.count) {
            moduleField = metadata->moduleFields[fieldIndex];
            name = (const char *)moduleField->name;
        }
    }

    debug_log::Record record(debug_log::LEVEL_MODULE, "module");
    record.slot(module->slotIndex);
    record.str("type", "record");
    record.str("dir", tx ? "tx" : "rx");
    record.num("tag", tag);
    record.str("name", name);
    record.num("len", valueLength);

    if (moduleField && valueLength == moduleField->size && valueLength <= sizeof(uint64_t)) {
        uint8_t raw[sizeof(uint64_t)];
        memcpy(raw, value, valueLength);
        Value fieldValue = module->getModuleFieldValue(moduleField, raw);
        if (fieldValue.isFloat() || fieldValue.isDouble()) {
            record.real("value", fieldValue.toDouble());
        } else {
            record.num("value", fieldValue.toInt64());
        }
    } else if (!moduleField && valueLength == sizeof(uint8_t)) {
        record.num("value", value[0]);
    } else if (!moduleField && valueLength == sizeof(uint16_t)) {
        uint16_t uint16Value;
        memcpy(&uint16Value, value, sizeof(uint16_t));
        record.num("value", uint16Value);
    } else if (!moduleField && valueLength == sizeof(uint32_t)) {
        uint32_t uint32Value;
        memcpy(&uint32Value, value, sizeof(uint32_t));
        record.num("value", uint32Value);
    } else if (valueLength > 0) {
        record.hex("data", value, valueLength < DEBUG_LOG_MAX_RECORD_DATA_LENGTH ? valueLength : DEBUG_LOG_MAX_RECORD_DATA_LENGTH);
    }

    record.write();
}

// LEVEL_MODULE: received record, only if its value changed (the module sends
// some records in every frame, e.g. round robin module fields).
void ModuleComm::logRxRecord(uint16_t tag, const uint8_t *value, uint32_t valueLength) {
    // streamed data (in every frame), they are only in the frames
    // (LEVEL_MODULE_FRAMES)
    if (tag == BB3_RECORD_TAG_FIELD_SAMPLES) {
        return;
    }

    // records without value are events, always logged
    if (valueLength > 0) {
        auto &lastValue = debugLogRxRecords[tag];
        if (lastValue.size() == valueLength && memcmp(lastValue.data(), value, valueLength) == 0) {
            return;
        }
        lastValue.assign(value, value + valueLength);
    }

    logRecord(false, tag, value, valueLength);
}

// LEVEL_MODULE_FRAMES: frame (its used part) sent or received, empty frames
// are not logged.
void ModuleComm::logFrame(bool tx, const uint8_t *frame, uint32_t length) {
    if (length == 0) {
        return;
    }

    debug_log::Record record(debug_log::LEVEL_MODULE_FRAMES, "module");
    record.slot(module->slotIndex);
    record.str("type", "frame");
    record.str("dir", tx ? "tx" : "rx");
    record.num("len", length);
    record.hex("data", frame, length);
    record.write();
}

} // namespace modules
} // namespace eez