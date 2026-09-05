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

#include <bb3-module.h>

#include <bb3/assets.h>
#include <bb3/tasks.h>

#include "module-comm.h"
#include "module-scpi-transport.h"

namespace eez {
namespace modules {

// field header: uint16_t tag followed by uint32_t length
static const uint32_t FIELD_HEADER_SIZE = sizeof(uint16_t) + sizeof(uint32_t);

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
    active = true;

    lock.unlock();
    wakeUpHighPriorityThread();
    lock.lock();

    bool received = responseReceived.wait_for(lock, std::chrono::milliseconds(timeoutMs), [this] { return done; });

    active = false;
    request.clear();

    if (!received) {
        return RESULT_TIMEOUT;
    }

    response_.swap(response);
    return RESULT_OK;
}

void ModuleScpiTransport::queueChunk(ModuleComm &comm) {
    std::vector<uint8_t> chunk;

    {
        std::lock_guard<std::mutex> lock(stateMutex);

        if (!active || requestSent >= request.size()) {
            return;
        }

        uint32_t total = (uint32_t)request.size();

        uint32_t maxData = comm.bridge->FRAME_SIZE - FIELD_HEADER_SIZE - BB3_SCPI_CHUNK_HEADER_SIZE;
        uint32_t dataLength = total - requestSent;
        if (dataLength > maxData) {
            dataLength = maxData;
        }

        chunk.resize(BB3_SCPI_CHUNK_HEADER_SIZE + dataLength);

        uint8_t flags = 0;
        if (requestSent == 0) {
            flags |= BB3_SCPI_CHUNK_FIRST;
        }
        if (requestSent + dataLength == total) {
            flags |= BB3_SCPI_CHUNK_LAST;
        }

        memcpy(chunk.data(), &requestId, sizeof(uint16_t));
        chunk[2] = flags;
        chunk[3] = 0;
        memcpy(chunk.data() + 4, &total, sizeof(uint32_t));
        memcpy(chunk.data() + 8, &requestSent, sizeof(uint32_t));
        memcpy(chunk.data() + BB3_SCPI_CHUNK_HEADER_SIZE, request.data() + requestSent, dataLength);

        requestSent += dataLength;
    }

    // outside of the lock, queueField can call ModuleComm::tick
    comm.queueField(BB3_FIELD_TAG_SCPI_REQUEST, nullptr, chunk.data(), (uint32_t)chunk.size());
}

void ModuleScpiTransport::onResponseField(const uint8_t *value, uint32_t length) {
    if (length < BB3_SCPI_CHUNK_HEADER_SIZE) {
        return;
    }

    uint16_t id;
    uint8_t flags;
    uint32_t total;
    uint32_t offset;
    memcpy(&id, value, sizeof(id));
    flags = value[2];
    memcpy(&total, value + 4, sizeof(total));
    memcpy(&offset, value + 8, sizeof(offset));

    const uint8_t *data = value + BB3_SCPI_CHUNK_HEADER_SIZE;
    uint32_t dataLength = length - BB3_SCPI_CHUNK_HEADER_SIZE;

    std::lock_guard<std::mutex> lock(stateMutex);

    if (!active || done || id != requestId) {
        // response of the request that timed out
        return;
    }

    if (flags & BB3_SCPI_CHUNK_FIRST) {
        // response head (num_errors, errors, num_items) can be up to 19
        // bytes larger than the max. message size
        if (total > maxMessageSize + 64) {
            return;
        }
        responseLength = total;
        responseReceivedLength = 0;
        response.resize(total);
        responseStarted = true;
    } else if (!responseStarted) {
        return;
    }

    if (offset != responseReceivedLength || offset + dataLength > responseLength) {
        responseStarted = false;
        return;
    }

    memcpy(response.data() + offset, data, dataLength);
    responseReceivedLength += dataLength;

    if ((flags & BB3_SCPI_CHUNK_LAST) && responseReceivedLength == responseLength) {
        done = true;
        responseReceived.notify_all();
    }
}

void ModuleScpiTransport::cancel() {
    std::lock_guard<std::mutex> lock(stateMutex);
    // the waiting transact will time out
    requestSent = (uint32_t)request.size();
    responseStarted = false;
}

} // namespace modules
} // namespace eez
