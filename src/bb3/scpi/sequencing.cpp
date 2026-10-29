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

#include <chrono>
#include <deque>

#include <eez/conf-internal.h>

#include <bb3/firmware.h>
#include <bb3/tasks.h>
#include <bb3/scpi/scpi.h>
#include <bb3/scpi/sequencing.h>

namespace eez {
namespace scpi {

namespace {

ContextLock &getContextLock(scpi_t *context) {
    return ((scpi::scpi_user_context_t *)context->user_context)->contextLock;
}

// There are no threads until boot is finished.
bool isMultiThreaded() {
    return g_isBooted && isBackgroundThreadAlive();
}

////////////////////////////////////////////////////////////////////////////////

struct BuiltinJob {
    scpi_t *context;
    scpi_command_callback_t callback;
    scpi_result_t result;
    bool done;
};

std::mutex g_jobsMutex;
std::condition_variable g_jobDone;
std::deque<BuiltinJob *> g_jobs;

} // namespace

////////////////////////////////////////////////////////////////////////////////

void lockContext(scpi_t *context) {
    ContextLock &lock = getContextLock(context);
    std::unique_lock<std::mutex> guard(lock.mutex);

    auto self = std::this_thread::get_id();
    if (lock.depth > 0 && lock.owner == self) {
        lock.depth++;
        return;
    }

    uint32_t ticket = lock.nextTicket++;

    if (isMultiThreaded() && isBackgroundThread()) {
        // The owner can be waiting for the background thread to run a
        // built-in handler, so run them while waiting.
        while (lock.servingTicket != ticket) {
            guard.unlock();
            runPendingBuiltins();
            guard.lock();
            lock.turn.wait_for(guard, std::chrono::milliseconds(1), [&] { return lock.servingTicket == ticket; });
        }
    } else {
        lock.turn.wait(guard, [&] { return lock.servingTicket == ticket; });
    }

    lock.owner = self;
    lock.depth = 1;
}

void unlockContext(scpi_t *context) {
    ContextLock &lock = getContextLock(context);
    std::lock_guard<std::mutex> guard(lock.mutex);

    if (lock.depth == 0 || lock.owner != std::this_thread::get_id()) {
        return;
    }

    if (--lock.depth == 0) {
        lock.owner = std::thread::id();
        lock.servingTicket++;
        lock.turn.notify_all();
    }
}

bool execute(scpi_t *context, const char *text, size_t length) {
    if (isMultiThreaded() && isControlThread()) {
        return false;
    }

    ContextGuard guard(context);
    scpi::input(*context, text, length);
    scpi::input(*context, "\r\n", 2);
    return true;
}

void queueError(scpi_t *context, int16_t error, int16_t errorChannel) {
    ContextLock &lock = getContextLock(context);
    std::lock_guard<std::mutex> guard(lock.mutex);
    // same limit as the error queue of the context
    if (lock.pendingErrors.size() < SCPI_PARSER_ERROR_QUEUE_SIZE) {
        lock.pendingErrors.push_back(QueuedError{ error, errorChannel });
    }
}

void pushQueuedErrors(scpi_t *context) {
    std::vector<QueuedError> errors;
    {
        ContextLock &lock = getContextLock(context);
        std::lock_guard<std::mutex> guard(lock.mutex);
        errors.swap(lock.pendingErrors);
    }
    for (auto &error : errors) {
        pushError(context, error.error, error.errorChannel);
    }
}

void pushQueuedErrorsIfIdle(scpi_t *context) {
    if (!isMultiThreaded()) {
        return;
    }

    ContextLock &lock = getContextLock(context);
    {
        std::lock_guard<std::mutex> guard(lock.mutex);
        // in use or someone waits for it
        if (lock.depth > 0 || lock.nextTicket != lock.servingTicket) {
            return;
        }
        // the free turn, as lockContext would take it
        lock.nextTicket++;
        lock.owner = std::this_thread::get_id();
        lock.depth = 1;
    }

    pushQueuedErrors(context);

    unlockContext(context);
}

////////////////////////////////////////////////////////////////////////////////

scpi_result_t runBuiltin(scpi_t *context, scpi_command_callback_t callback) {
    if (!isMultiThreaded() || isBackgroundThread()) {
        return callback(context);
    }

    BuiltinJob job{ context, callback, SCPI_RES_ERR, false };
    {
        std::lock_guard<std::mutex> guard(g_jobsMutex);
        g_jobs.push_back(&job);
    }

    sendMessageToBackgroundThread(BACKGROUND_MESSAGE_SCPI_RUN_BUILTIN);

    std::unique_lock<std::mutex> guard(g_jobsMutex);
    g_jobDone.wait(guard, [&] { return job.done; });
    return job.result;
}

void runPendingBuiltins() {
    for (;;) {
        BuiltinJob *job;
        {
            std::lock_guard<std::mutex> guard(g_jobsMutex);
            if (g_jobs.empty()) {
                return;
            }
            job = g_jobs.front();
            g_jobs.pop_front();
        }

        scpi_result_t result = job->callback(job->context);

        {
            std::lock_guard<std::mutex> guard(g_jobsMutex);
            job->result = result;
            job->done = true;
        }
        g_jobDone.notify_all();
    }
}

} // namespace scpi
} // namespace eez
