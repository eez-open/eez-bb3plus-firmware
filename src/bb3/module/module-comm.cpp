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

#include <bb3-module.h>

#include "module.h"
#include "module-comm.h"

namespace eez {
namespace modules {

// After MAX_CONSECUTIVE_TRANSMIT_ERRORS failed transmits (or send/receive
// with variable frame size bridge) in a row the slot is declared in error
// and there is no more communication with the module.
static const unsigned MAX_CONSECUTIVE_TRANSMIT_ERRORS = 5;

// The field header (BB3_FIELD_HEADER_SIZE bytes): uint16_t tag followed by
// uint32_t length, see "Fields" in docs/module_protocol.md
static void writeFieldHeader(uint8_t *p, uint16_t tag, uint32_t length) {
    memcpy(p, &tag, sizeof(tag));
    memcpy(p + sizeof(tag), &length, sizeof(length));
}

static void readFieldHeader(const uint8_t *p, uint16_t &tag, uint32_t &length) {
    memcpy(&tag, p, sizeof(tag));
    memcpy(&length, p + sizeof(tag), sizeof(length));
}

static const uint32_t MAX_ASSETS_SIZE = 16 * 1024 * 1024;

// how long to wait for the assets field after it was requested
static const uint32_t ASSETS_RESPONSE_TIMEOUT_MS = 1000;

// how long to wait for each following assets frame from the variable frame
// size bridge
static const uint32_t ASSETS_FRAME_TIMEOUT_MS = 1000;

// longer field values are truncated in the debug log
static const uint32_t DEBUG_LOG_MAX_FIELD_DATA_LENGTH = 256;

static uint32_t getFieldsLength(const uint8_t *frame, uint32_t frameLength);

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
        ::free(txFrame);
        ::free(rxFrame);
        txFrame = nullptr;
        rxFrame = nullptr;
        for (int i = 0; i < TX_QUEUE_SIZE; i++) {
            ::free(txQueue[i]);
            txQueue[i] = nullptr;
        }
    }
}

// Queues field (tag, length, value) for sending to the module.
void ModuleComm::queueField(uint16_t tag, const void *value, uint32_t valueLength) {
    if (!txFrame) {
        return;
    }

    if (BB3_FIELD_HEADER_SIZE + valueLength > (uint32_t)bridge->frameSize) {
        reportError("error", "Field %d too large", (int)tag);
        return;
    }

    if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
        logField(true, tag, (const uint8_t *)value, valueLength);
    }

    if (txFramePos + BB3_FIELD_HEADER_SIZE + valueLength > (uint32_t)bridge->frameSize) {
        closeFrame();
    }

    uint8_t *p = txFrame + txFramePos;
    writeFieldHeader(p, tag, valueLength);
    if (valueLength > 0) {
        memcpy(p + BB3_FIELD_HEADER_SIZE, value, valueLength);
    }

    txFramePos += (int)(BB3_FIELD_HEADER_SIZE + valueLength);
}

// Moves txFrame, if it has any fields, to txQueue, so no more fields are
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
        if (++consecutiveTransmitErrors >= MAX_CONSECUTIVE_TRANSMIT_ERRORS && !slotInError) {
            reportError("error", "Declared in error after %u consecutive transmit failures", consecutiveTransmitErrors);
            setSlotInError();
            event_queue::pushEvent(event_queue::EVENT_ERROR_SLOT1_COMM_ERROR + module->slotIndex);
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

    uint32_t maxData = bridge->frameSize - BB3_FIELD_HEADER_SIZE - BB3_SCPI_CHUNK_HEADER_SIZE;
    if (request.size() > maxData) {
        reportError("error", "SCPI request at boot too large: %u", (unsigned)request.size());
        return false;
    }

    // the request, one chunk
    ScpiChunkHeader requestHeader;
    requestHeader.requestId = BOOT_SCPI_REQUEST_ID;
    requestHeader.flags = BB3_SCPI_CHUNK_FIRST | BB3_SCPI_CHUNK_LAST;
    requestHeader.totalLength = (uint32_t)request.size();
    requestHeader.offset = 0;
    uint32_t fieldLength = BB3_SCPI_CHUNK_HEADER_SIZE + requestHeader.totalLength;
    memset(txFrame, 0, bridge->frameSize);
    writeFieldHeader(txFrame, BB3_FIELD_TAG_SCPI_REQUEST, fieldLength);
    uint8_t *chunk = txFrame + BB3_FIELD_HEADER_SIZE;
    encodeScpiChunkHeader(requestHeader, chunk);
    memcpy(chunk + BB3_SCPI_CHUNK_HEADER_SIZE, request.data(), request.size());

    uint32_t txFrameLength = BB3_FIELD_HEADER_SIZE + fieldLength;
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
            logFrame(false, rxFrame, getFieldsLength(rxFrame, rxFrameLength));
        }

        uint32_t pos = 0;
        while (pos + BB3_FIELD_HEADER_SIZE <= (uint32_t)rxFrameLength) {
            uint16_t fieldTag;
            uint32_t length;
            readFieldHeader(rxFrame + pos, fieldTag, length);
            if (fieldTag == BB3_FIELD_TAG_NONE) {
                break;
            }
            pos += BB3_FIELD_HEADER_SIZE;
            if (length > (uint32_t)rxFrameLength - pos) {
                break;
            }

            ScpiChunkHeader header;
            if (fieldTag == BB3_FIELD_TAG_SCPI_RESPONSE && decodeScpiChunkHeader(rxFrame + pos, length, header) &&
                header.requestId == BOOT_SCPI_REQUEST_ID) {
                const uint8_t *data = rxFrame + pos + BB3_SCPI_CHUNK_HEADER_SIZE;
                uint32_t dataLength = length - BB3_SCPI_CHUNK_HEADER_SIZE;

                if (header.flags & BB3_SCPI_CHUNK_FIRST) {
                    if (header.totalLength > MAX_BOOT_SCPI_RESPONSE_SIZE) {
                        reportError("error", "SCPI response at boot too large: %u", (unsigned)header.totalLength);
                        return false;
                    }
                    responseLength = header.totalLength;
                    responseReceivedLength = 0;
                    response.assign(header.totalLength, 0);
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

            pos += length;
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

// Clears the error state, after communication with the module failed, so
// that frames are exchanged again. Exchange in progress, if any, is finished
// in the next tick().
void ModuleComm::resync() {
    if (DebugLogEnabled(debug_log::LEVEL_BASIC)) {
        logComm(debug_log::LEVEL_BASIC, nullptr, "Resync");
    }
    // received fields are logged again
    debugLogRxFields.clear();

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
    syncAckReceived = true;
    slotInError = false;
}

// Queues SYNC, after all the queued fields, and from now on
// isSyncAckReceived() is false until the module acknowledges it.
void ModuleComm::sendSyncField(uint32_t seq) {
    if (!txFrame || slotInError) {
        return;
    }
    syncSeq = seq;
    syncAckReceived = false;
    module->queueFields();
    queueField(BB3_FIELD_TAG_SYNC, &seq, sizeof(seq));
    // SYNC must be the last field in the frame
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
// txFrame. txFrame is sent even if there are no queued fields, unused rest of
// the frame is zero filled (BB3_FIELD_TAG_NONE), so the module can send its
// fields.
//
// Variable frame size bridge: frames are sent only if there are queued
// fields and all the frames received so far are handled.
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

// Received frame contains fields (tag, length, data) until
// BB3_FIELD_TAG_NONE or the end of the frame. Each field must fit in one
// frame.
void ModuleComm::onFrameReceived(uint32_t frameLength) {
    rxRateBytes += frameLength;

    if (DebugLogEnabled(debug_log::LEVEL_MODULE_FRAMES)) {
        logFrame(false, rxFrame, getFieldsLength(rxFrame, frameLength));
    }

    uint32_t pos = 0;
    while (pos + BB3_FIELD_HEADER_SIZE <= frameLength) {
        uint16_t tag;
        uint32_t length;
        readFieldHeader(rxFrame + pos, tag, length);

        if (tag == BB3_FIELD_TAG_NONE) {
            break;
        }

        pos += BB3_FIELD_HEADER_SIZE;

        if (length > frameLength - pos) {
            reportError("error", "Invalid field %d length: %u", (int)tag, (unsigned)length);
            break;
        }

        if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
            logRxField(tag, rxFrame + pos, length);
        }

        if (tag == BB3_FIELD_TAG_FIELD_SAMPLES) {
            onFieldSamplesReceived(rxFrame + pos, length);
        } else if (tag == BB3_FIELD_TAG_FIELD_SYNC) {
            module->fieldStreams.onSyncReceived(rxFrame + pos, length);
        } else if (tag == BB3_FIELD_TAG_SYNC_ACK) {
            uint32_t seq;
            if (length == sizeof(seq)) {
                memcpy(&seq, rxFrame + pos, sizeof(seq));
                if (seq == syncSeq) {
                    syncAckReceived = true;
                }
            }
        } else if (tag == BB3_FIELD_TAG_DIAG_READING_RATE) {
            onDiagFieldReceived(tag, rxFrame + pos, length);
        } else if (tag == BB3_FIELD_TAG_SCPI_RESPONSE) {
            module->scpiTransport.onResponseField(rxFrame + pos, length);
        } else if (tag == BB3_FIELD_TAG_SYNC_REQUEST) {
            module->syncRequestSeq++;
        } else if (tag == BB3_FIELD_TAG_COUPLING_ACK) {
            if (length == sizeof(uint8_t)) {
                // the module puts its sync request before the acknowledgement
                module->couplingRoleAckSyncSeq = module->syncRequestSeq.load();
                module->couplingRoleAck = rxFrame[pos];
            }
        } else if (tag >= BB3_MODULE_FIELD_TAG_START) {
            module->onModuleFieldReceived(tag, rxFrame + pos, length);
        }

        pos += length;
    }

    framesReceived++;
}

// BB3_FIELD_TAG_DIAG_READING_RATE
void ModuleComm::onDiagFieldReceived(uint16_t tag, const uint8_t *value, uint32_t valueLength) {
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

// Field samples (BB3_FIELD_TAG_FIELD_SAMPLES) go to the field streams of the
// module, the lost samples are counted for the debug page.
void ModuleComm::onFieldSamplesReceived(const uint8_t *value, uint32_t valueLength) {
    uint32_t lostSamples = 0;
    rxRateSamples += module->fieldStreams.onSamplesReceived(value, valueLength, lostSamples);
    debugLostSamples += lostSamples;
}

// Assets are requested by sending an empty assets field (tag with zero
// length) in the first frame. The module responds, starting in one of the
// following frames, with the assets field (tag, length, data) which can span
// multiple frames. Until the assets field is received, all the other fields but
// the firmware info are ignored, for up to ASSETS_RESPONSE_TIMEOUT_MS. Assets
// field data continues from the start of each following frame. Unused rest of the last
// frame is zero filled. With variable frame size bridge the request frame
// contains only the assets field and the frames with the response can be
// of any size.
uint8_t *ModuleComm::readAssetsData(uint32_t &assetsLength) {
    if (!txFrame) {
        return nullptr;
    }

    uint8_t *assetsData = nullptr;
    bool received = false;
    bool infoReceived = false;
    system_update::FirmwareInfo info;

    writeFieldHeader(txFrame, BB3_FIELD_TAG_ASSETS, 0);
    if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
        logComm(debug_log::LEVEL_MODULE, nullptr, "Assets requested");
        if (DebugLogEnabled(debug_log::LEVEL_MODULE_FRAMES)) {
            logFrame(true, txFrame, BB3_FIELD_HEADER_SIZE);
        }
    }
    bool ok;
    if (bridge->variableFrameSize) {
        ok = reportTransmitResult(bridge->send(bridgeContext, txFrame, BB3_FIELD_HEADER_SIZE) == 0);
    } else {
        ok = transmitBlocking(txFrame, rxFrame);
    }

    // all the following frames sent to the module are empty
    memset(txFrame, 0, bridge->frameSize);

    bool found = false;
    uint32_t length = 0;
    uint32_t framePos = 0;
    int rxFrameLength = 0;
    uint32_t requestTime = millis();
    while (ok && !found) {
        uint32_t elapsed = millis() - requestTime;
        if (elapsed >= ASSETS_RESPONSE_TIMEOUT_MS) {
            break;
        }

        rxFrameLength = receiveFrameBlocking(ASSETS_RESPONSE_TIMEOUT_MS - elapsed);
        ok = rxFrameLength >= 0;

        if (ok && DebugLogEnabled(debug_log::LEVEL_MODULE_FRAMES)) {
            logFrame(false, rxFrame, getFieldsLength(rxFrame, rxFrameLength));
        }

        // look for the firmware info and the assets field, skip all the other
        // fields
        framePos = 0;
        while (ok && framePos + BB3_FIELD_HEADER_SIZE <= (uint32_t)rxFrameLength) {
            uint16_t tag;
            readFieldHeader(rxFrame + framePos, tag, length);
            framePos += BB3_FIELD_HEADER_SIZE;

            if (tag == BB3_FIELD_TAG_ASSETS) {
                found = true;
                break;
            }

            if (tag == BB3_FIELD_TAG_NONE || length > (uint32_t)rxFrameLength - framePos) {
                break;
            }
            if (tag == BB3_FIELD_TAG_FIRMWARE_INFO) {
                infoReceived = system_update::decodeFirmwareInfo(rxFrame + framePos, length, info) && info.target == BB3_FIRMWARE_TARGET_MODULE;
            }
            framePos += length;
        }
    }

    if (!ok) {
        // already reported
    } else if (!found) {
        reportError("error", "Missing assets field");
    } else if (length == 0 || length > MAX_ASSETS_SIZE) {
        reportError("error", "Invalid assets field length: %u", (unsigned)length);
    } else if (!(assetsData = (uint8_t *)malloc(length))) {
        reportError("error", "Memory allocation failed for assets");
    } else {
        uint32_t assetsPos = 0;
        while (true) {
            uint32_t n = length - assetsPos;
            if (n > (uint32_t)rxFrameLength - framePos) {
                n = (uint32_t)rxFrameLength - framePos;
            }
            memcpy(assetsData + assetsPos, rxFrame + framePos, n);
            assetsPos += n;

            if (assetsPos == length) {
                if (DebugLogEnabled(debug_log::LEVEL_MODULE)) {
                    logComm(debug_log::LEVEL_MODULE, nullptr, "Assets received, %u bytes in %u ms",
                        (unsigned)length, (unsigned)(millis() - requestTime));
                }
                received = true;
                break;
            }

            rxFrameLength = receiveFrameBlocking(ASSETS_FRAME_TIMEOUT_MS);
            if (rxFrameLength <= 0) {
                if (rxFrameLength == 0) {
                    reportError("error", "Assets frame timeout");
                }
                break;
            }
            framePos = 0;

            // assets data from the start of the frame
            if (DebugLogEnabled(debug_log::LEVEL_MODULE_FRAMES)) {
                logFrame(false, rxFrame, rxFrameLength);
            }
        }
    }

    {
        std::lock_guard<std::mutex> lock(firmwareInfoMutex);
        assetsReceived = received;
        hasFirmwareInfo = infoReceived;
        firmwareInfo = info;
    }

    if (!received) {
        // use global free, eez::free belongs to the eez allocator
        ::free(assetsData);
        return nullptr;
    }

    assetsLength = length;
    return assetsData;
}

Assets *ModuleComm::readAssets() {
    uint32_t length;
    uint8_t *assetsData = readAssetsData(length);
    if (!assetsData) {
        return nullptr;
    }

    assetsCrc32 = crc32(assetsData, length);

    if (!isLayoutKnown()) {
        reportError("error", "The layout of the assets is %d, BB3+ knows %d", (int)firmwareInfo.metadataVersion, (int)MODULE_METADATA_VERSION);
        ::free(assetsData);
        return nullptr;
    }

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

bool ModuleComm::isLayoutKnown() {
    system_update::FirmwareInfo info;
    return getFirmwareInfo(info) && info.metadataVersion == MODULE_METADATA_VERSION;
}

bool ModuleComm::readAssetsCrc32(uint32_t &crc) {
    uint32_t length;
    uint8_t *assetsData = readAssetsData(length);
    if (!assetsData) {
        return false;
    }

    crc = crc32(assetsData, length);

    ::free(assetsData);

    return true;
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

static const char *getFieldTagName(uint16_t tag) {
    switch (tag) {
    case BB3_FIELD_TAG_ASSETS: return "ASSETS";
    case BB3_FIELD_TAG_SYNC: return "SYNC";
    case BB3_FIELD_TAG_SYNC_ACK: return "SYNC_ACK";
    case BB3_FIELD_TAG_SCPI_REQUEST: return "SCPI_REQUEST";
    case BB3_FIELD_TAG_SCPI_RESPONSE: return "SCPI_RESPONSE";
    case BB3_FIELD_TAG_SYNC_REQUEST: return "SYNC_REQUEST";
    case BB3_FIELD_TAG_INHIBIT: return "INHIBIT";
    case BB3_FIELD_TAG_ALL_OUTPUTS_OFF: return "ALL_OUTPUTS_OFF";
    case BB3_FIELD_TAG_FIELD_STREAM: return "FIELD_STREAM";
    case BB3_FIELD_TAG_FIELD_SAMPLES: return "FIELD_SAMPLES";
    case BB3_FIELD_TAG_FIELD_SYNC: return "FIELD_SYNC";
    case BB3_FIELD_TAG_FIRMWARE_INFO: return "FIRMWARE_INFO";
    case BB3_FIELD_TAG_DIAG_READING_RATE: return "DIAG_READING_RATE";
    }
    return tag >= BB3_MODULE_FIELD_TAG_START ? "MODULE_FIELD" : "UNKNOWN";
}

// Length of the fields in the frame (up to BB3_FIELD_TAG_NONE), the whole
// frame if a field is longer than the rest of the frame (e.g. assets).
static uint32_t getFieldsLength(const uint8_t *frame, uint32_t frameLength) {
    uint32_t pos = 0;
    while (pos + BB3_FIELD_HEADER_SIZE <= frameLength) {
        uint16_t tag;
        uint32_t length;
        readFieldHeader(frame + pos, tag, length);
        if (tag == BB3_FIELD_TAG_NONE) {
            break;
        }
        pos += BB3_FIELD_HEADER_SIZE;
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

// LEVEL_MODULE: field sent or received.
void ModuleComm::logField(bool tx, uint16_t tag, const uint8_t *value, uint32_t valueLength) {
    const char *name = getFieldTagName(tag);
    ModuleFieldMetadata *moduleField = nullptr;
    if (tag >= BB3_MODULE_FIELD_TAG_START && module->assets) {
        Metadata *metadata = module->getMetadata();
        uint32_t fieldIndex = tag - BB3_MODULE_FIELD_TAG_START;
        if (fieldIndex < metadata->moduleFields.count) {
            moduleField = metadata->moduleFields[fieldIndex];
            name = (const char *)moduleField->name;
        }
    }

    debug_log::Record record(debug_log::LEVEL_MODULE, "module");
    record.slot(module->slotIndex);
    record.str("type", "field");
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
        record.hex("data", value, valueLength < DEBUG_LOG_MAX_FIELD_DATA_LENGTH ? valueLength : DEBUG_LOG_MAX_FIELD_DATA_LENGTH);
    }

    record.write();
}

// LEVEL_MODULE: received field, only if its value changed (the module sends
// some fields in every frame, e.g. round robin module fields).
void ModuleComm::logRxField(uint16_t tag, const uint8_t *value, uint32_t valueLength) {
    // streamed data (in every frame), they are only in the frames
    // (LEVEL_MODULE_FRAMES)
    if (tag == BB3_FIELD_TAG_FIELD_SAMPLES) {
        return;
    }

    // fields without value are events, always logged
    if (valueLength > 0) {
        auto &lastValue = debugLogRxFields[tag];
        if (lastValue.size() == valueLength && memcmp(lastValue.data(), value, valueLength) == 0) {
            return;
        }
        lastValue.assign(value, value + valueLength);
    }

    logField(false, tag, value, valueLength);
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