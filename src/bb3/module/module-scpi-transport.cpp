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

void encodeScpiChunkHeader(const ScpiChunkHeader &header, uint8_t *chunk) {
    memcpy(chunk, &header.requestId, sizeof(header.requestId));
    chunk[2] = header.flags;
    chunk[3] = 0;
    memcpy(chunk + 4, &header.totalLength, sizeof(header.totalLength));
    memcpy(chunk + 8, &header.offset, sizeof(header.offset));
}

bool decodeScpiChunkHeader(const uint8_t *chunk, uint32_t length, ScpiChunkHeader &header) {
    if (length < BB3_SCPI_CHUNK_HEADER_SIZE) {
        return false;
    }
    memcpy(&header.requestId, chunk, sizeof(header.requestId));
    header.flags = chunk[2];
    memcpy(&header.totalLength, chunk + 4, sizeof(header.totalLength));
    memcpy(&header.offset, chunk + 8, sizeof(header.offset));
    return true;
}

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

        ScpiChunkHeader header;
        header.requestId = requestId;
        header.totalLength = (uint32_t)request.size();
        header.offset = requestSent;

        uint32_t maxData = comm.bridge->frameSize - BB3_RECORD_HEADER_SIZE - BB3_SCPI_CHUNK_HEADER_SIZE;
        uint32_t dataLength = header.totalLength - requestSent;
        if (dataLength > maxData) {
            dataLength = maxData;
        }

        header.flags = 0;
        if (requestSent == 0) {
            header.flags |= BB3_SCPI_CHUNK_FIRST;
        }
        if (requestSent + dataLength == header.totalLength) {
            header.flags |= BB3_SCPI_CHUNK_LAST;
        }

        chunk.resize(BB3_SCPI_CHUNK_HEADER_SIZE + dataLength);
        encodeScpiChunkHeader(header, chunk.data());
        memcpy(chunk.data() + BB3_SCPI_CHUNK_HEADER_SIZE, request.data() + requestSent, dataLength);

        requestSent += dataLength;
    }

    // outside of the lock, queueRecord can call ModuleComm::tick
    comm.queueRecord(BB3_RECORD_TAG_SCPI_REQUEST, chunk.data(), (uint32_t)chunk.size());
}

void ModuleScpiTransport::onResponseRecord(const uint8_t *value, uint32_t length) {
    ScpiChunkHeader header;
    if (!decodeScpiChunkHeader(value, length, header)) {
        return;
    }

    const uint8_t *data = value + BB3_SCPI_CHUNK_HEADER_SIZE;
    uint32_t dataLength = length - BB3_SCPI_CHUNK_HEADER_SIZE;

    std::lock_guard<std::mutex> lock(stateMutex);

    if (!active || done || header.requestId != requestId) {
        // response of the request that timed out
        return;
    }

    if (header.flags & BB3_SCPI_CHUNK_FIRST) {
        if (header.totalLength > maxMessageSize + MAX_RESPONSE_HEAD_SIZE) {
            return;
        }
        responseLength = header.totalLength;
        responseReceivedLength = 0;
        response.resize(header.totalLength);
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
