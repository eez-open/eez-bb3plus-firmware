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

#include <stddef.h>
#include <stdint.h>

#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include <scpi/scpi.h>

// SCPI execution from any thread, with per context sequencing.
//
// - Each context executes one input at a time. Callers wait for their turn in
//   the order they arrived (FIFO ticket lock). The lock is re-entrant, so the
//   owner can feed more input while it holds it (execute does).
// - Built-in command handlers run in the background thread: if the command is
//   executed in another thread, the handler is handed to the background
//   thread and the caller waits for it. Commands forwarded to the modules run
//   in the caller's thread.
// - Errors generated outside of the command execution (generateError) are
//   queued and pushed to the context at once if it is idle, otherwise when
//   it is next used.
// - The control thread must never execute SCPI: it exchanges the frames with the
//   modules, so it can't wait for their response.

namespace eez {
namespace scpi {

// an error of queueError: the code and the channel (see scpi::pushError)
struct QueuedError {
    int16_t error;
    int16_t errorChannel;
};

struct ContextLock {
    std::mutex mutex;
    std::condition_variable turn;
    uint32_t nextTicket = 0;
    uint32_t servingTicket = 0;
    std::thread::id owner;
    int depth = 0;

    // errors to push to the context, see queueError
    std::vector<QueuedError> pendingErrors;
};

void lockContext(scpi_t *context);
void unlockContext(scpi_t *context);

struct ContextGuard {
    explicit ContextGuard(scpi_t *context_) : context(context_) {
        lockContext(context);
    }
    ~ContextGuard() {
        unlockContext(context);
    }
    ContextGuard(const ContextGuard &) = delete;
    ContextGuard &operator=(const ContextGuard &) = delete;

private:
    scpi_t *context;
};

// Executes one complete program message (a command line without the
// terminator) and waits until it is finished. Can be called from any thread
// except the control thread. Returns false if it can't be executed.
bool execute(scpi_t *context, const char *text, size_t length);

// Queues the error, it is pushed to the context at its next input. Can be
// called from any thread.
void queueError(scpi_t *context, int16_t error, int16_t errorChannel = 0);

// Pushes the queued errors, called with the context locked.
void pushQueuedErrors(scpi_t *context);

// Pushes the queued errors at once (the "**ERROR" line goes to the client
// when the error happens) if the context is not in use and nobody waits for
// it, otherwise they stay queued for its next input.
void pushQueuedErrorsIfIdle(scpi_t *context);

// Calls the built-in command handler in the background thread.
scpi_result_t runBuiltin(scpi_t *context, scpi_command_callback_t callback);

// Runs the built-in handlers handed to the background thread (called from
// the background thread).
void runPendingBuiltins();

} // namespace scpi
} // namespace eez
