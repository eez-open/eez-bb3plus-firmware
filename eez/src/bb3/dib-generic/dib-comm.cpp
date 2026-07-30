/*
 * Copyright (C) 2026-present, Envox d.o.o.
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

#include <stdlib.h>
#include <stdio.h>
#include <memory.h>

#if !defined(EEZ_PLATFORM_STM32)
#include <thread>
#endif

#include <eez/conf-internal.h>

#include <bb3/assets.h>
#include <bb3/psu/event_queue.h>
#include <bb3/scpi/registry.h>

#include <bb3p-dib-module.h>

#include "dib-channel.h"
#include "dib-generic.h"
#include "dib-comm.h"
#include "dib-bridge-spi.h"

namespace eez {
namespace dib_generic {

// After MAX_CONSECUTIVE_TRANSMIT_ERRORS failed transmits (or send/receive
// with variable frame size bridge) in a row the slot is declared in error
// and there is no more communication with the module.
static const unsigned MAX_CONSECUTIVE_TRANSMIT_ERRORS = 5;

// field header: uint16_t tag followed by uint32_t length
static const int FIELD_HEADER_SIZE = sizeof(uint16_t) + sizeof(uint32_t);

static const uint32_t MAX_ASSETS_SIZE = 16 * 1024 * 1024;

// how long to wait for the assets field after it was requested
static const uint32_t ASSETS_RESPONSE_TIMEOUT_MS = 1000;

// how long to wait for each following assets frame from the variable frame
// size bridge
static const uint32_t ASSETS_FRAME_TIMEOUT_MS = 1000;

void DibComm::init(GenericModule *module_, DibBridge *bridge_, void *bridgeContext_) {
    module = module_;
    bridge = bridge_;
    bridgeContext = bridgeContext_;

    bool allocated = true;

    txFrame = (uint8_t *)calloc(bridge->FRAME_SIZE, 1);
    rxFrame = (uint8_t *)malloc(bridge->FRAME_SIZE);
    allocated = txFrame && rxFrame;

    for (int i = 0; i < TX_QUEUE_SIZE; i++) {
        txQueue[i] = (uint8_t *)calloc(bridge->FRAME_SIZE, 1);
        allocated = allocated && txQueue[i];
    }

    if (!allocated) {
        printf("Memory allocation failed in DIB module for frame buffers\n");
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

// Queues field (tag, length, channel index if not nullptr, value) for
// sending to the module.
void DibComm::queueField(uint16_t tag, const uint8_t *channelIndex, const void *value, uint32_t valueLength) {
    if (!txFrame) {
        return;
    }

    uint32_t length = (channelIndex ? sizeof(uint8_t) : 0) + valueLength;
    if (FIELD_HEADER_SIZE + length > (uint32_t)bridge->FRAME_SIZE) {
        printf("DIB module field %d too large\n", (int)tag);
        return;
    }

    if (txFramePos + FIELD_HEADER_SIZE + length > (uint32_t)bridge->FRAME_SIZE) {
        closeFrame();
    }

    uint8_t *p = txFrame + txFramePos;
    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &length, sizeof(length));
    p += sizeof(length);
    if (channelIndex) {
        *p++ = *channelIndex;
    }
    if (valueLength > 0) {
        memcpy(p, value, valueLength);
    }

    txFramePos += FIELD_HEADER_SIZE + length;
}

// Moves txFrame, if it has any fields, to txQueue, so no more fields are
// added to it. If txQueue is full, waits for the frames in it to be sent.
void DibComm::closeFrame() {
    if (!txFrame || txFramePos == 0) {
        return;
    }

    while (txQueueCount == TX_QUEUE_SIZE) {
        if (slotInError || handlingRxFrame) {
            // Frame can't be sent anyway or, while the received frame is
            // handled, rxFrame can't be used for the next one.
            if (handlingRxFrame) {
                printf("DIB module tx queue overflow, frame dropped\n");
            }
            memset(txFrame, 0, bridge->FRAME_SIZE);
            txFramePos = 0;
            return;
        }
        // only frames from txQueue are sent here, txFrame is not finished
        tick(false);
#if !defined(EEZ_PLATFORM_STM32)
        std::this_thread::yield();
#endif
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

bool DibComm::reportTransmitResult(bool ok) {
    if (!ok) {
        // transmit is called every tick, report only the first of consecutive failures
        if (!transmitFailed) {
            printf("DIB module transmit failed\n");
            transmitFailed = true;
        }
        if (++consecutiveTransmitErrors >= MAX_CONSECUTIVE_TRANSMIT_ERRORS && !slotInError) {
            printf("DIB module in slot %d declared in error after %u consecutive transmit failures\n",
                module->slotIndex + 1, consecutiveTransmitErrors);
            slotInError = true;
            psu::event_queue::pushEvent(psu::event_queue::EVENT_ERROR_SLOT1_SYNC_ERROR + module->slotIndex);
            module->setTestResult(TEST_FAILED);
            // module commands are not available while the slot is in error
            eez::scpi::unregisterModuleCommands(module->slotIndex);
            module->scpiTransport.cancel();
        }
        return false;
    }
    transmitFailed = false;
    consecutiveTransmitErrors = 0;
    return true;
}

// Exchanges one frame and waits for it to finish. Used only while reading the
// assets, before any exchange is started from tick().
bool DibComm::transmitBlocking(uint8_t *txFrame, uint8_t *rxFrame) {
    if (bridge->transmit_start(bridgeContext, txFrame, bridge->FRAME_SIZE) != 0) {
        return reportTransmitResult(false);
    }

    int result;
    while ((result = bridge->transmit_poll(bridgeContext, rxFrame, bridge->FRAME_SIZE)) == 0) {
#if !defined(EEZ_PLATFORM_STM32)
        std::this_thread::yield();
#endif
    }

    return reportTransmitResult(result > 0);
}

// Receives the next frame into rxFrame while reading the assets. With
// fixed frame size bridge an empty frame is sent to get it. Returns
// received frame length, 0 if there is no frame received within timeoutMs
// (variable frame size bridge only) or -1 on error.
int DibComm::receiveAssetsFrame(uint32_t timeoutMs) {
    if (bridge->VARIABLE_FRAME_SIZE) {
        int rxFrameLength = bridge->receive(bridgeContext, rxFrame, bridge->FRAME_SIZE, timeoutMs);
        return reportTransmitResult(rxFrameLength >= 0) ? rxFrameLength : -1;
    }
    return transmitBlocking(txFrame, rxFrame) ? (int)bridge->FRAME_SIZE : -1;
}

// Clears the error state, after communication with the module failed, so
// that frames are exchanged again. Exchange in progress, if any, is finished
// in the next tick().
void DibComm::resync() {
    if (txFrame) {
        memset(txFrame, 0, bridge->FRAME_SIZE);
    }
    txFramePos = 0;
    while (txQueueCount > 0) {
        memset(txQueue[txQueueHead], 0, bridge->FRAME_SIZE);
        txQueueHead = (txQueueHead + 1) % TX_QUEUE_SIZE;
        txQueueCount--;
    }
    transmitFailed = false;
    consecutiveTransmitErrors = 0;
    dibSyncAckReceived = true;
    slotInError = false;
}

// Queues DIB_SYNC, after all the queued fields, and from now on
// isDibSyncAckReceived() is false until the module acknowledges it.
void DibComm::sendDibSyncField(uint32_t seq) {
    if (!txFrame || slotInError) {
        return;
    }
    dibSyncSeq = seq;
    dibSyncAckReceived = false;
    module->queueFields();
    queueField(BB3P_FIELD_TAG_DIB_SYNC, nullptr, &seq, sizeof(seq));
    // DIB_SYNC must be the last field in the frame
    closeFrame();
    // start sending it now, if the bridge is not busy
    tick(false);
}

bool DibComm::isDibSyncAckReceived() {
    return dibSyncAckReceived;
}

// Called every PSU tick, never waits for the module.
//
// Fixed frame size bridge: if the exchange in progress is finished the
// received frame is handled. Then, if there is no exchange in progress, the
// next frame is started: frame from txQueue or, if sendTxFrame is true,
// txFrame. txFrame is sent even if there are no queued fields, unused rest of
// the frame is zero filled (BB3P_FIELD_TAG_NONE), so the module can send its
// fields.
//
// Variable frame size bridge: frames are sent only if there are queued
// fields and all the frames received so far are handled.
void DibComm::tick(bool sendTxFrame) {
    if (!txFrame || slotInError) {
        return;
    }

    if (bridge->VARIABLE_FRAME_SIZE) {
        sendFramesVariableSize(sendTxFrame);
        return;
    }

    if (transmitInProgress) {
        int result = bridge->transmit_poll(bridgeContext, rxFrame, bridge->FRAME_SIZE);
        if (result == 0) {
            return;
        }

        transmitInProgress = false;

        if (reportTransmitResult(result > 0)) {
            handlingRxFrame = true;
            onFrameReceived(bridge->FRAME_SIZE);
            handlingRxFrame = false;
        }

        if (slotInError) {
            return;
        }
    }

    startTransmit(sendTxFrame);
}

void DibComm::startTransmit(bool sendTxFrame) {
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

    static int max_txFrameSize = 0;
    if (txFramePos > max_txFrameSize) {
        max_txFrameSize = txFramePos;
        printf("Max tx frame pos = %d\n", (int)max_txFrameSize);
    }

    // queueFields could move txFrame to txQueue
    uint8_t *frame = txQueueCount > 0 ? txQueue[txQueueHead] : txFrame;

    // bridge copies the frame, so it can be cleared right away
    bool ok = bridge->transmit_start(bridgeContext, frame, bridge->FRAME_SIZE) == 0;

    memset(frame, 0, bridge->FRAME_SIZE);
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

void DibComm::sendFramesVariableSize(bool sendTxFrame) {
    if (sendTxFrame) {
        module->queueFields();
        closeFrame();
    }

    // send and receive count as one attempt
    bool ok = true;
    while (txQueueCount > 0) {
        uint8_t *frame = txQueue[txQueueHead];
        if (bridge->send(bridgeContext, frame, txQueueLength[txQueueHead]) != 0) {
            ok = false;
        }
        memset(frame, 0, bridge->FRAME_SIZE);
        txQueueHead = (txQueueHead + 1) % TX_QUEUE_SIZE;
        txQueueCount--;
    }

    int rxFrameLength;
    while ((rxFrameLength = bridge->receive(bridgeContext, rxFrame, bridge->FRAME_SIZE, 0)) > 0) {
        handlingRxFrame = true;
        onFrameReceived(rxFrameLength);
        handlingRxFrame = false;
    }
    if (rxFrameLength < 0) {
        ok = false;
    }
    reportTransmitResult(ok);
}

bool DibComm::isPowerChannelFieldTag(uint16_t tag) {
    return tag >= BB3P_FIELD_TAG_POWER_FLAGS_OUTPUT && tag <= BB3P_FIELD_TAG_POWER_EVENT;
}

// Received frame contains fields (tag, length, data) until
// BB3P_FIELD_TAG_NONE or the end of the frame. Each field must fit in one
// frame.
void DibComm::onFrameReceived(uint32_t frameLength) {
    rxRateBytes += frameLength;

    uint32_t pos = 0;
    while (pos + FIELD_HEADER_SIZE <= frameLength) {
        uint16_t tag;
        uint32_t length;
        memcpy(&tag, rxFrame + pos, sizeof(tag));
        memcpy(&length, rxFrame + pos + sizeof(tag), sizeof(length));

        if (tag == BB3P_FIELD_TAG_NONE) {
            break;
        }

        pos += FIELD_HEADER_SIZE;

        if (length > frameLength - pos) {
            printf("Invalid DIB module field %d length: %u\n", (int)tag, (unsigned)length);
            break;
        }

        if (isPowerChannelFieldTag(tag)) {
            // channel index (u8) is before the field value
            if (length >= sizeof(uint8_t)) {
                uint8_t channelIndex = rxFrame[pos];
                psu::DibChannel *channel = module->findChannel(channelIndex);
                if (channel && channel->channelType == DIB_CHANNEL_TYPE_POWER) {
                    if (tag == BB3P_FIELD_TAG_POWER_ADC_VALUES) {
                        onAdcValuesReceived(rxFrame + pos + sizeof(uint8_t), length - sizeof(uint8_t));
                    }
                    static_cast<GenericPowerChannel *>(channel)->onFieldReceived(
                        tag, rxFrame + pos + sizeof(uint8_t), length - sizeof(uint8_t));
                }
            }
        } else if (tag == BB3P_FIELD_TAG_DIB_SYNC_ACK) {
            uint32_t seq;
            if (length == sizeof(seq)) {
                memcpy(&seq, rxFrame + pos, sizeof(seq));
                if (seq == dibSyncSeq) {
                    dibSyncAckReceived = true;
                }
            }
        } else if (tag == BB3P_FIELD_TAG_DIAG_ADC_SPS_RATE || tag == BB3P_FIELD_TAG_DIAG_ADC_SAMPLES_SKIPPED) {
            onDiagFieldReceived(tag, rxFrame + pos, length);
        } else if (tag == BB3P_FIELD_TAG_SCPI_RESPONSE) {
            module->scpiTransport.onResponseField(rxFrame + pos, length);
        } else if (tag == BB3P_FIELD_TAG_TRIGGER_MODULE_FLAGS) {
            if (length == sizeof(uint8_t)) {
                module->triggerModuleFlags = rxFrame[pos];
            }
        } else if (tag == BB3P_FIELD_TAG_CHANNEL_VALUE) {
            // channel index (u8) is before the field value
            if (length >= sizeof(uint8_t)) {
                module->onChannelValueReceived(rxFrame[pos], rxFrame + pos + sizeof(uint8_t), length - sizeof(uint8_t));
            }
        } else if (tag == BB3P_FIELD_TAG_DIB_SYNC_REQUEST) {
            module->dibSyncRequested = true;
        } else if (tag == BB3P_FIELD_TAG_TRIGGER_FINISHED) {
            uint32_t execution;
            if (length == sizeof(execution)) {
                memcpy(&execution, rxFrame + pos, sizeof(execution));
                module->triggerFinishedExecution = execution;
            }
        } else if (tag == BB3P_FIELD_TAG_TRIGGER_ERROR) {
            int16_t error;
            if (length == sizeof(error)) {
                memcpy(&error, rxFrame + pos, sizeof(error));
                module->triggerError = error;
            }
        } else if (tag >= BB3P_CUSTOM_FIELD_TAG_START) {
            module->onCustomFieldReceived(tag, rxFrame + pos, length);
        }

        pos += length;
    }

    static uint32_t max_rxFrameSize = 0;
    if (pos > max_rxFrameSize) {
        max_rxFrameSize = pos;
        printf("Max rx frame pos = %d\n", (int)max_rxFrameSize);
    }        
}

// BB3P_FIELD_TAG_DIAG_SPI_TRANSFER_RATE is ignored,
// g_debug_dib_transfer_rate shows received data rate instead (see
// updateRxRates).
void DibComm::onDiagFieldReceived(uint16_t tag, const uint8_t *value, uint32_t valueLength) {
    uint32_t diagValue;
    if (module->slotIndex >= NUM_DIB_DEBUG_SLOTS || valueLength != sizeof(diagValue)) {
        return;
    }
    memcpy(&diagValue, value, sizeof(diagValue));
    if (tag == BB3P_FIELD_TAG_DIAG_ADC_SPS_RATE) {
        g_debug_dib_adc_sps_rate[module->slotIndex] = diagValue;
    } else {
        g_debug_dib_adc_samples_skipped[module->slotIndex] = diagValue;
    }
}

// Once per second stores the rate of data (frame bytes) received from the
// module in KB/s and the rate of received U_MON and I_MON pairs per second.
void DibComm::updateRxRates() {
    uint32_t elapsed = millis() - rxRateStartTime;
    if (elapsed < 1000) {
        return;
    }
    if (module->slotIndex < NUM_DIB_DEBUG_SLOTS) {
        g_debug_dib_transfer_rate[module->slotIndex] = (uint32_t)((uint64_t)rxRateBytes * 1000 / elapsed / 1024);
        g_debug_dib_adc_sps_rx_rate[module->slotIndex] = (uint32_t)((uint64_t)rxRateAdcValuePairs * 1000 / elapsed);
    }
    rxRateBytes = 0;
    rxRateAdcValuePairs = 0;
    rxRateStartTime += elapsed;
}

// Value is the number of pairs N (uint16_t) followed by N pairs of U_MON
// and I_MON (int32_t each).
void DibComm::onAdcValuesReceived(const uint8_t *value, uint32_t valueLength) {
    uint16_t numPairs;
    if (valueLength < sizeof(numPairs)) {
        printf("Invalid DIB module ADC values field length: %u\n", (unsigned)valueLength);
        return;
    }
    memcpy(&numPairs, value, sizeof(numPairs));
    // if (valueLength != sizeof(numPairs) + numPairs * 2 * sizeof(int32_t)) {
    //     printf("Invalid DIB module ADC values field length: %u\n", (unsigned)valueLength);
    //     return;
    // }
    rxRateAdcValuePairs += numPairs;
}

// Assets are requested by sending an empty assets field (tag with zero
// length) in the first frame. The module responds, starting in one of the
// following frames, with the assets field (tag, length, data) which can span
// multiple frames. Until the assets field is received, all the other fields
// are ignored, for up to ASSETS_RESPONSE_TIMEOUT_MS. Assets field data
// continues from the start of each following frame. Unused rest of the last
// frame is zero filled. With variable frame size bridge the request frame
// contains only the assets field and the frames with the response can be
// of any size.
Assets *DibComm::readAssets() {
    Assets *assets = nullptr;

    uint8_t *assetsData = nullptr;

    uint16_t requestTag = BB3P_FIELD_TAG_ASSETS;
    memcpy(txFrame, &requestTag, sizeof(requestTag));
    bool ok;
    if (bridge->VARIABLE_FRAME_SIZE) {
        ok = reportTransmitResult(bridge->send(bridgeContext, txFrame, FIELD_HEADER_SIZE) == 0);
    } else {
        ok = transmitBlocking(txFrame, rxFrame);
    }

    // all the following frames sent to the module are empty
    memset(txFrame, 0, bridge->FRAME_SIZE);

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

        rxFrameLength = receiveAssetsFrame(ASSETS_RESPONSE_TIMEOUT_MS - elapsed);
        ok = rxFrameLength >= 0;

        // look for the assets field, skip all the other fields
        framePos = 0;
        while (ok && framePos + FIELD_HEADER_SIZE <= (uint32_t)rxFrameLength) {
            uint16_t tag;
            memcpy(&tag, rxFrame + framePos, sizeof(tag));
            memcpy(&length, rxFrame + framePos + sizeof(tag), sizeof(length));
            framePos += FIELD_HEADER_SIZE;

            if (tag == BB3P_FIELD_TAG_ASSETS) {
                found = true;
                break;
            }

            if (tag == BB3P_FIELD_TAG_NONE || length > (uint32_t)rxFrameLength - framePos) {
                break;
            }
            framePos += length;
        }
    }

    if (!ok) {
        // already reported
    } else if (!found) {
        printf("Missing assets field in DIB module\n");
    } else if (length == 0 || length > MAX_ASSETS_SIZE) {
        printf("Invalid assets field length in DIB module: %u\n", (unsigned)length);
    } else if (!(assetsData = (uint8_t *)malloc(length))) {
        printf("Memory allocation failed in DIB module for assets\n");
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
                assets = loadExternalAssets(assetsData, length, nullptr);
                if (!assets) {
                    printf("Failed to load assets from DIB module\n");
                }
                break;
            }

            rxFrameLength = receiveAssetsFrame(ASSETS_FRAME_TIMEOUT_MS);
            if (rxFrameLength <= 0) {
                if (rxFrameLength == 0) {
                    printf("DIB module assets frame timeout\n");
                }
                break;
            }
            framePos = 0;
        }
    }

    // use global free, eez::free belongs to the eez allocator
    ::free(assetsData);

    return assets;
}

} // namespace dib_generic
} // namespace eez