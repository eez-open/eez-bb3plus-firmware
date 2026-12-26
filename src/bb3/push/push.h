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

// Push port server, the protocol is in push_protocol.h.

#pragma once

#include <string>

#include <scpi/scpi.h>

#include <bb3/history/range_measurement.h>
#include <bb3/push/push_protocol.h>

namespace eez {
namespace push {

// Starts the push thread, at boot.
void init();

// Opens or closes the port, with the Ethernet.
void setEnabled(bool enabled);

// Control thread tick: the sync pulses for the times of the samples
// (FRAME_SAMPLES_TIME) while there are sample subscriptions of the modules.
void tick();

// SCPI thread messages, clientIndex is the parameter of the message
void onClientConnected(int clientIndex);
void onClientDisconnected(int clientIndex);
void onInputAvailable(int clientIndex);

// SUBScribe commands, false if the context is not of a push port connection
bool subscribeLog(scpi_t *context, int level);
bool getLogSubscription(scpi_t *context, int &level);
bool subscribeFields(scpi_t *context, int interval);
bool getFieldsSubscription(scpi_t *context, int &interval);
bool clearSubscriptions(scpi_t *context);
// The module in the slot was reloaded (Module::reload): its field indexes can
// be others, the sample subscriptions of the slot end (the field streams
// start without them). The fields subscription gets the new catalog.
void onModuleReloaded(int slotIndex);

// SUBScribe:SAMPles, 0 or the SCPI error (SCPI_ERROR_PUSH_PORT_ONLY if the
// context is not of a push port connection); slotIndex -1 is BB3+ itself
// (the push port slot 0, bb3_fields.h)
int subscribeSamples(scpi_t *context, int slotIndex, const char *fieldName, float period);
int getSamplesSubscription(scpi_t *context, int slotIndex, const char *fieldName, float &period);

// SUBScribe:DISPlay, false if the context is not of a push port connection
bool subscribeDisplay(scpi_t *context, int fps);
bool getDisplaySubscription(scpi_t *context, int &fps);

// SENSe:HISTory:REQuest and, with a recordingId that is not 0, SENSe:HISTory:RECording:REQuest: the
// answer is a FRAME_HISTORY_DATA. 0 or the SCPI error
// (SCPI_ERROR_PUSH_PORT_ONLY if the context is not of a push port connection).
int requestHistory(scpi_t *context, uint32_t id, int64_t recordingId, const std::string &source, const std::string &field,
                   double from, double to, uint32_t maxPoints);
// SENSe:HISTory:REQuest:STATistics and SENSe:HISTory:RECording:REQuest:STATistics, the answers are FRAME_HISTORY_STATISTICS. 0 or
// the SCPI error, as requestHistory.
int requestStatistics(scpi_t *context, uint32_t id, const history::RangeMeasurement::Range &range);
// SENSe:HISTory:REQuest:STATistics:ABORt. 0 or the SCPI error.
int abortStatistics(scpi_t *context, uint32_t id);

} // namespace push
} // namespace eez
