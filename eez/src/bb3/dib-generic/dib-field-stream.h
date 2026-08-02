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

#include <stdint.h>

#include <mutex>

namespace eez {
namespace dib_generic {

struct GenericModule;
struct Metadata;

// Sample stream of one sampled custom field (DIB_FIELD_FLAG_SAMPLED, see
// BB3P_FIELD_TAG_FIELD_STREAM in bb3p-dib-module.h) and the YT history built
// from it.
struct FieldStream {
    static const uint32_t YT_HISTORY_SIZE = 1024;

    uint16_t fieldIndex;
    float maxSampleRate;

    // last FIELD_STREAM sent to the module, generation 0 - not sent yet
    uint8_t generation;
    float requestedPeriod;

    // a chunk of the current generation was received, period and the
    // sequence number of the next sample are known
    bool receiving;
    float period;
    uint32_t nextSeq;

    // YT history: the samples averaged over the YT period of the module
    // (FieldStreams::ytPeriod), NAN where the samples were lost. ytPosition
    // is the number of values written since the history was cleared, the
    // newest value is at (ytPosition - 1) % YT_HISTORY_SIZE.
    float ytHistory[YT_HISTORY_SIZE];
    uint32_t ytPosition;

    // the YT value being averaged: sum of value * seconds and the seconds
    double ytSum;
    double ytTime;

    void clearYtHistory();
    void addSample(float value, float ytPeriod);
};

// Field sample streams of a module: requests the samples of all the sampled
// fields at the period the module YT history needs (data logging adds its
// period later) and keeps the YT history of each field.
struct FieldStreams {
    // seconds per YT history value: from the module YT rate field
    // (Metadata::ytRateField), clamped to these limits
    static constexpr float YT_PERIOD_MIN = 0.001f;
    static constexpr float YT_PERIOD_MAX = 300.0f;

    FieldStream *streams = nullptr;
    unsigned numStreams = 0;

    // custom field with the YT period, -1 if none (YT_PERIOD_MIN is used)
    int ytRateFieldIndex = -1;
    // period of the YT histories, 0 - not known yet
    float ytPeriod = 0;

    // protects the YT histories, written in the PSU thread and read by the
    // GUI and SCPI threads
    std::mutex mutex;

    void init(GenericModule *module, const Metadata *metadata);

    // Sends the FIELD_STREAMs again (with a new generation), after resync.
    void resetSentState();

    // PSU thread, every frame: clears the YT histories when the YT period
    // changes and queues FIELD_STREAM for each stream whose period changed.
    void queueFields(GenericModule *module);

    // FIELD_SAMPLES received from the module (PSU thread). Returns the number
    // of samples, adds the number of lost samples to lostSamples.
    uint32_t onSamplesReceived(const uint8_t *value, uint32_t valueLength, uint32_t &lostSamples);

    // stream of the custom field, nullptr if the field is not sampled
    FieldStream *findStream(int fieldIndex);

    // Copies the count YT values of the field that end before endPosition
    // (0xFFFFFFFF - up to the newest value), the oldest first, NAN where
    // there is no value. Returns the YT position and period (see
    // flow::getDibFieldYtHistoryHook), false if the field is not sampled.
    bool getYtHistory(int fieldIndex, uint32_t endPosition, float *values, uint32_t count, uint32_t &position, float &period);
};

} // namespace dib_generic
} // namespace eez
