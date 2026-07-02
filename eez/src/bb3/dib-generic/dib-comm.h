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


#pragma once

#include "dib-bridge.h"

namespace eez {
namespace dib_generic {

struct GenericModule;

struct DibComm {
    GenericModule *module = nullptr;
    DibBridge *bridge = nullptr;
    void *bridgeContext = nullptr;
    bool transmitFailed = false;

    // After MAX_CONSECUTIVE_TRANSMIT_ERRORS failed transmits (or send/receive
    // with variable frame size bridge) in a row the slot is declared in error
    // and there is no more communication with the module.
    static const unsigned MAX_CONSECUTIVE_TRANSMIT_ERRORS = 3;
    unsigned consecutiveTransmitErrors = 0;
    bool slotInError = false;

    // sequence number of the last DIB_SYNC sent to the module and if
    // DIB_SYNC_ACK is received for it
    uint32_t dibSyncSeq = 0;
    bool dibSyncAckReceived = true;

    // Received data rate and received U_MON and I_MON pairs rate, shown on the
    // debug page as g_debug_dib1_transfer_rate and g_debug_dib1_adc_sps_rx_rate
    uint32_t rxRateBytes = 0;
    uint32_t rxRateAdcValuePairs = 0;
    uint32_t rxRateStartTime = 0;

    // Fields sent to the module are collected in txFrame and sent in tick().
    uint8_t *txFrame = nullptr;
    uint8_t *rxFrame = nullptr;
    int txFramePos = 0;

    void init(GenericModule *module_, DibBridge *bridge_, void *bridgeContext_);
    void queueField(uint16_t tag, const uint8_t *channelIndex, const void *value, uint32_t valueLength);
    bool reportTransmitResult(bool ok);
    bool transmit(uint8_t *txFrame, uint8_t *rxFrame);
    int receiveAssetsFrame(uint32_t timeoutMs);
    void flushFrame();
    void sendDibSyncField(uint32_t seq);
    bool isDibSyncAckReceived();
    void receiveFrames(uint32_t timeoutMs);
    void exchangeFrame();
    static bool isPowerChannelFieldTag(uint16_t tag);
    void onFrameReceived(uint32_t frameLength);
    void onDiagFieldReceived(uint16_t tag, const uint8_t *value, uint32_t valueLength);
    void updateRxRates();
    void onAdcValuesReceived(const uint8_t *value, uint32_t valueLength);
    Assets *readAssets();
};

} // namespace dib_generic
} // namespace eez