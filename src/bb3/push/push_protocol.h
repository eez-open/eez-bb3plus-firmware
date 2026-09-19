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

// Push port protocol, used by BB3+ (push.h) and by its clients (BenchKick).
// No dependencies, so a client can include it.
//
// Push port: TCP port PUSH_PORT, for the clients that want the data BB3+
// sends by itself: now the debug log, later the module fields and the sample
// streams. Up to MAX_CLIENTS connections at the same time, each with its own
// SCPI context and its own subscriptions, which end with the connection. The
// port is open while the Ethernet is enabled.
//
// Client to BB3+: SCPI command lines, as on the SCPI port.
//
// BB3+ to client: frames, little endian:
//
//     u32 length   of the type and the payload
//     u8  type     FRAME_...
//         payload
//
//     FRAME_SCPI_OUTPUT  output of the SCPI context, as on the SCPI port:
//                        the query results, the "**ERROR ..." and
//                        "**SRQ ..." lines
//     FRAME_SCPI_DONE    a command line is executed, one for every line the
//                        client sent, in their order, after the output of the
//                        line: u32 duration (microseconds), u16 number of
//                        errors, i16 errors[] (SCPI error codes)
//     FRAME_LOG          debug log record (bb3/debug_log.h), the JSON line
//                        without the line terminator
//     FRAME_DROPPED      the records that were not sent because the client
//                        didn't read them fast enough: u32 number of debug
//                        log records dropped since the last FRAME_DROPPED;
//                        it comes before the next record that is sent
//
// The subscription commands (SUBScribe) are accepted only on a push port
// connection (SCPI_ERROR_PUSH_PORT_ONLY on the other contexts):
//
//     SUBScribe:LOG <level>  the debug log records up to the level (0 - 4,
//                            0: none, see debug_log::Level) are sent as
//                            FRAME_LOG, independent of the level of the
//                            debug log file; the first record is "Debug log
//                            subscribed" with the firmware version and the
//                            level
//     SUBScribe:LOG?         the level of this connection
//     SUBScribe:CLEar        all the subscriptions of this connection end
//
// The SCPI frames are always queued. A debug log record is dropped (and
// counted) while too much data waits to be sent to the client.

#pragma once

#include <stdint.h>

namespace eez {
namespace push {

static const uint16_t PUSH_PORT = 5026;
static const int MAX_CLIENTS = 4;

// u32 length and u8 type
static const int FRAME_HEADER_SIZE = 5;

enum FrameType {
    FRAME_SCPI_OUTPUT = 1,
    FRAME_SCPI_DONE = 2,
    FRAME_LOG = 3,
    FRAME_DROPPED = 4
};

} // namespace push
} // namespace eez
