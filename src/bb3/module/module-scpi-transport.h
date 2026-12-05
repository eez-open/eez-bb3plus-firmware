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

#include <stdint.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <vector>

namespace eez {
namespace modules {

struct ModuleComm;

// Sends SCPI requests to the module and receives the responses, see "SCPI
// transport" in docs/module_protocol.md. One request is in flight
// at a time: transact is called from the thread executing the SCPI command
// and waits for the response, the chunks are sent and received on the control
// thread (queueChunk and onResponseRecord).
struct ModuleScpiTransport {
    // max. request and response body size, from the module metadata
    uint32_t maxMessageSize = 0;

    // The requests that got no response in time, since the start (it wraps).
    // The control thread reads it, see ModuleComm::checkUnansweredRequests.
    std::atomic<uint32_t> timeoutCount{0};

    enum Result {
        RESULT_OK,
        RESULT_TIMEOUT,
        RESULT_TOO_LARGE,
        // cancelled, the slot was put in error
        RESULT_NOT_AVAILABLE
    };

    // Must not be called from the control thread.
    Result transact(const std::vector<uint8_t> &request, uint32_t timeoutMs, std::vector<uint8_t> &response);

    // Control thread
    void queueChunk(ModuleComm &comm);
    void onResponseRecord(const uint8_t *value, uint32_t length);
    // the slot is put in error: the waiting transact returns
    // RESULT_NOT_AVAILABLE
    void cancel();

private:
    // serializes the transactions
    std::mutex transactMutex;

    std::mutex stateMutex;
    std::condition_variable responseReceived;

    bool active = false;
    uint16_t requestId = 0;

    std::vector<uint8_t> request;
    uint32_t requestSent = 0;

    std::vector<uint8_t> response;
    uint32_t responseLength = 0;
    uint32_t responseReceivedLength = 0;
    bool responseStarted = false;
    bool done = false;
    bool cancelled = false;
};

} // namespace modules
} // namespace eez
