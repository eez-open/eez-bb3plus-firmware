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

#include <string.h>

#include <chrono>

#include <eez/conf-internal.h>

#include <bb3-protocol.h>

#include <bb3/assets.h>
#include <bb3/tasks.h>

#include "module-comm.h"
#include "module-scpi-transport.h"

namespace eez {
namespace modules {

// The response head (the number of errors, the errors and the number of items,
// see "Response" in docs/module_protocol.md) is not counted in the max.
// message size of the module, a response can be this much larger.
static const uint32_t MAX_RESPONSE_HEAD_SIZE = 64;

ModuleScpiTransport::Result ModuleScpiTransport::transact(const std::vector<uint8_t> &request_, uint32_t timeoutMs, std::vector<uint8_t> &response_) {
    if (request_.size() > maxMessageSize) {
        return RESULT_TOO_LARGE;
    }

    std::lock_guard<std::mutex> transactLock(transactMutex);

    std::unique_lock<std::mutex> lock(stateMutex);

    requestId++;
    request = request_;
    requestSent = 0;
    response.clear();
    responseLength = 0;
    responseReceivedLength = 0;
    responseStarted = false;
    done = false;
    cancelled = false;
    active = true;

    lock.unlock();
    wakeUpControlThread();
    lock.lock();

    bool received = responseReceived.wait_for(lock, std::chrono::milliseconds(timeoutMs), [this] { return done; });

    active = false;
    request.clear();

    if (!received) {
        timeoutCount++;
        return RESULT_TIMEOUT;
    }
    if (cancelled) {
        return RESULT_NOT_AVAILABLE;
    }

    response_.swap(response);
    return RESULT_OK;
}

void ModuleScpiTransport::queueChunk(ModuleComm &comm) {
    std::vector<uint8_t> chunk;

    {
        std::lock_guard<std::mutex> lock(stateMutex);

        if (!active || done || requestSent >= request.size()) {
            return;
        }

        bb3_scpi_chunk_header_t header = {};
        header.request_id = requestId;
        header.total_length = (uint32_t)request.size();
        header.offset = requestSent;

        uint32_t maxData = comm.bridge->frameSize - BB3_RECORD_HEADER_SIZE - sizeof(header);
        uint32_t dataLength = header.total_length - requestSent;
        if (dataLength > maxData) {
            dataLength = maxData;
        }

        if (requestSent == 0) {
            header.flags |= BB3_SCPI_CHUNK_FIRST;
        }
        if (requestSent + dataLength == header.total_length) {
            header.flags |= BB3_SCPI_CHUNK_LAST;
        }

        chunk.resize(sizeof(header) + dataLength);
        memcpy(chunk.data(), &header, sizeof(header));
        memcpy(chunk.data() + sizeof(header), request.data() + requestSent, dataLength);

        requestSent += dataLength;
    }

    // outside of the lock, queueRecord can call ModuleComm::tick
    comm.queueRecord(BB3_RECORD_TAG_SCPI_REQUEST, chunk.data(), (uint32_t)chunk.size());
}

void ModuleScpiTransport::onResponseRecord(const uint8_t *value, uint32_t length) {
    bb3_scpi_chunk_header_t header;
    if (length < sizeof(header)) {
        return;
    }
    memcpy(&header, value, sizeof(header));

    const uint8_t *data = value + sizeof(header);
    uint32_t dataLength = length - (uint32_t)sizeof(header);

    std::lock_guard<std::mutex> lock(stateMutex);

    if (!active || done || header.request_id != requestId) {
        // response of the request that timed out
        return;
    }

    if (header.flags & BB3_SCPI_CHUNK_FIRST) {
        if (header.total_length > maxMessageSize + MAX_RESPONSE_HEAD_SIZE) {
            return;
        }
        responseLength = header.total_length;
        responseReceivedLength = 0;
        response.resize(header.total_length);
        responseStarted = true;
    } else if (!responseStarted) {
        return;
    }

    if (header.offset != responseReceivedLength || header.offset + dataLength > responseLength) {
        responseStarted = false;
        return;
    }

    memcpy(response.data() + header.offset, data, dataLength);
    responseReceivedLength += dataLength;

    if ((header.flags & BB3_SCPI_CHUNK_LAST) && responseReceivedLength == responseLength) {
        done = true;
        responseReceived.notify_all();
    }
}

void ModuleScpiTransport::cancel() {
    std::lock_guard<std::mutex> lock(stateMutex);
    if (active && !done) {
        cancelled = true;
        done = true;
        responseReceived.notify_all();
    }
}

} // namespace modules
} // namespace eez
