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

#include <functional>

#include <bb3/scpi/scpi.h>

namespace eez {
namespace ethernet {

extern TestResult g_testResult;

void init();
void initScpi();

bool test();

// background thread message
void onConnected(bool connected);
// SCPI thread messages, client: 0 .. MAX_SCPI_CLIENTS - 1, the parameter of the message
void onClientConnected(int client);
void onClientDisconnected(int client);
void onInputAvailable(int client);

// the contexts of the clients (connectedOnly: of those that are connected)
void forEachContext(const std::function<void(scpi_t *context)> &fn, bool connectedOnly);
// The client a file is sent to (MMEMory:UPLoad from the display): the one that connected
// last, nullptr if none.
scpi_t *getUploadContext();

uint32_t getIpAddress();

// one client or more
bool isConnected();

// this function is called when ethernet settings are changed,
// and it should reconnect to the ethernet with these settings
void update();

} // namespace ethernet
} // namespace eez
