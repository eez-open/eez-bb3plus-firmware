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

#include <mutex>

namespace eez {
namespace modules {

struct Metadata;

// The traces of the trace fields of a module (BB3_FIELD_FLAG_TRACE, see
// "Traces" in bb3-protocol.h). The module sends a capture, the traces of all
// its trace fields, in TRACE_DATA records; the last record of the capture has
// BB3_TRACE_FLAG_LAST. Each trace field has the trace it shows and the trace
// being received: at the end of a capture the traces of it that arrived
// whole are shown, all at once (a lost frame keeps the old trace of that
// field). The ScopeChart widget draws the shown traces
// (flow::getModuleTraceHook).
struct ModuleTraces {
    // the most trace fields of a module that BB3+ keeps traces of
    static constexpr unsigned MAX_TRACE_FIELDS = 32;

    struct Trace {
        uint16_t fieldIndex;
        // Metadata tracePoints: the most points of a trace of the field
        uint16_t maxPoints;

        // the trace being received: the capture, the number of points it has
        // and the number received so far (in order), invalid after a record
        // that didn't continue it
        uint32_t pendingCapture;
        uint16_t pendingNumPoints;
        uint16_t pendingReceived;
        bool pendingValid;

        // the shown trace, from the capture (0: none yet)
        uint32_t capture;
        uint16_t numPoints;

        // min, max pairs of the points (2 * maxPoints each)
        int16_t *pending;
        int16_t *shown;
    };

    int slotIndex = -1;
    Trace *traces = nullptr;
    unsigned numTraces = 0;

    // TRACE_DATA comes in the control thread, the traces are read in the GUI
    // and the SCPI threads
    std::mutex mutex;

    ~ModuleTraces();

    // The trace fields of the metadata, without traces (a start or a reload of
    // the module).
    void init(int slotIndex_, const Metadata *metadata);

    // TRACE_DATA received from the module (control thread). Returns true if a
    // capture ended: shownFields gets the field indexes of the traces that are
    // shown now (numShown of them, room for MAX_TRACE_FIELDS) and capture the
    // number of the capture.
    bool onDataReceived(const uint8_t *value, uint32_t valueLength, uint16_t *shownFields, unsigned &numShown, uint32_t &capture);

    // The shown trace of the field: up to maxPoints points copied to points
    // (points can be nullptr), the number of points of the trace and the
    // capture. False if the field is not a trace field.
    bool getTrace(int fieldIndex, int16_t *points, uint16_t maxPoints, uint16_t &numPoints, uint32_t &capture);

private:
    void free();
    Trace *findTraceLocked(int fieldIndex);
};

} // namespace modules
} // namespace eez
