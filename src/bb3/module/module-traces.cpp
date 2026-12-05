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

#include <new>

#include <bb3-protocol.h>

#include "module.h"
#include "module-traces.h"

namespace eez {
namespace modules {

ModuleTraces::~ModuleTraces() {
    free();
}

void ModuleTraces::free() {
    for (unsigned i = 0; i < numTraces; i++) {
        delete[] traces[i].pending;
        delete[] traces[i].shown;
    }
    delete[] traces;
    traces = nullptr;
    numTraces = 0;
}

void ModuleTraces::init(int slotIndex_, const Metadata *metadata) {
    std::lock_guard<std::mutex> lock(mutex);

    free();

    slotIndex = slotIndex_;

    unsigned count = 0;
    for (uint32_t i = 0; i < metadata->moduleFields.count; i++) {
        auto field = metadata->moduleFields[i];
        if ((field->flags & BB3_FIELD_FLAG_TRACE) && field->tracePoints > 0) {
            count++;
        }
    }
    if (count == 0) {
        return;
    }
    if (count > MAX_TRACE_FIELDS) {
        reportModuleError(slotIndex, "The module has %u trace fields, the traces of the first %u are shown", count, MAX_TRACE_FIELDS);
        count = MAX_TRACE_FIELDS;
    }

    traces = new (std::nothrow) Trace[count];
    if (!traces) {
        return;
    }

    for (uint32_t i = 0; i < metadata->moduleFields.count && numTraces < count; i++) {
        auto field = metadata->moduleFields[i];
        if (!(field->flags & BB3_FIELD_FLAG_TRACE) || field->tracePoints == 0) {
            continue;
        }

        uint16_t maxPoints = field->tracePoints > BB3_TRACE_MAX_POINTS ? BB3_TRACE_MAX_POINTS : field->tracePoints;

        Trace &trace = traces[numTraces];
        trace.fieldIndex = (uint16_t)i;
        trace.maxPoints = maxPoints;
        trace.pendingCapture = 0;
        trace.pendingNumPoints = 0;
        trace.pendingReceived = 0;
        trace.pendingValid = false;
        trace.capture = 0;
        trace.numPoints = 0;
        trace.pending = new (std::nothrow) int16_t[2 * maxPoints];
        trace.shown = new (std::nothrow) int16_t[2 * maxPoints];
        if (!trace.pending || !trace.shown) {
            delete[] trace.pending;
            delete[] trace.shown;
            break;
        }

        numTraces++;
    }
}

ModuleTraces::Trace *ModuleTraces::findTraceLocked(int fieldIndex) {
    for (unsigned i = 0; i < numTraces; i++) {
        if (traces[i].fieldIndex == fieldIndex) {
            return &traces[i];
        }
    }
    return nullptr;
}

bool ModuleTraces::onDataReceived(const uint8_t *value, uint32_t valueLength, uint16_t *shownFields, unsigned &numShown, uint32_t &capture) {
    numShown = 0;

    bb3_trace_data_header_t header;
    if (valueLength < sizeof(header)) {
        reportModuleError(slotIndex, "TRACE_DATA: invalid length %u", (unsigned)valueLength);
        return false;
    }
    memcpy(&header, value, sizeof(header));

    const uint32_t pointSize = 2 * sizeof(int16_t);
    if (header.format != BB3_TRACE_FORMAT_MIN_MAX_I16 || valueLength - sizeof(header) != header.count * pointSize) {
        reportModuleError(slotIndex, "TRACE_DATA: field %u, invalid format %u or length %u",
            (unsigned)header.field_index, (unsigned)header.format, (unsigned)valueLength);
        return false;
    }

    std::lock_guard<std::mutex> lock(mutex);

    Trace *trace = findTraceLocked(header.field_index);
    if (!trace) {
        reportModuleError(slotIndex, "TRACE_DATA: field %u is not a trace field", (unsigned)header.field_index);
    } else if (header.num_points > trace->maxPoints) {
        reportModuleError(slotIndex, "TRACE_DATA: field %u, %u points (at most %u)",
            (unsigned)header.field_index, (unsigned)header.num_points, (unsigned)trace->maxPoints);
        trace->pendingValid = false;
    } else {
        if (header.first_point == 0) {
            trace->pendingCapture = header.capture;
            trace->pendingNumPoints = header.num_points;
            trace->pendingReceived = 0;
            trace->pendingValid = true;
        } else if (
            !trace->pendingValid ||
            trace->pendingCapture != header.capture ||
            trace->pendingNumPoints != header.num_points ||
            trace->pendingReceived != header.first_point
        ) {
            // a record of the trace was lost
            trace->pendingValid = false;
        }

        if (trace->pendingValid) {
            if ((uint32_t)trace->pendingReceived + header.count > trace->pendingNumPoints) {
                trace->pendingValid = false;
            } else {
                memcpy(trace->pending + 2 * trace->pendingReceived, value + sizeof(header), header.count * pointSize);
                trace->pendingReceived += header.count;
            }
        }
    }

    if (!(header.flags & BB3_TRACE_FLAG_LAST)) {
        return false;
    }

    // the end of the capture: its traces that arrived whole are shown
    for (unsigned i = 0; i < numTraces; i++) {
        Trace &t = traces[i];
        if (t.pendingValid && t.pendingCapture == header.capture && t.pendingReceived == t.pendingNumPoints) {
            int16_t *points = t.shown;
            t.shown = t.pending;
            t.pending = points;
            t.numPoints = t.pendingNumPoints;
            t.capture = header.capture;
            shownFields[numShown++] = t.fieldIndex;
        }
        t.pendingValid = false;
    }

    capture = header.capture;
    return numShown > 0;
}

bool ModuleTraces::getTrace(int fieldIndex, int16_t *points, uint16_t maxPoints, uint16_t &numPoints, uint32_t &capture) {
    std::lock_guard<std::mutex> lock(mutex);

    Trace *trace = findTraceLocked(fieldIndex);
    if (!trace) {
        return false;
    }

    numPoints = trace->numPoints;
    capture = trace->capture;

    if (points) {
        uint16_t count = numPoints < maxPoints ? numPoints : maxPoints;
        memcpy(points, trace->shown, count * 2 * sizeof(int16_t));
    }

    return true;
}

} // namespace modules
} // namespace eez
