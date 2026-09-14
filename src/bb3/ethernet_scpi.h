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

#include <bb3/scpi/scpi.h>

namespace eez {
namespace ethernet {

extern TestResult g_testResult;
extern scpi_t g_scpiContext;

void init();
void initScpi();

bool test();

// background thread message
void onConnected(bool connected);
// SCPI thread messages
void onClientConnected();
void onClientDisconnected();
void onInputAvailable();

uint32_t getIpAddress();

bool isConnected();

// this function is called when ethernet settings are changed,
// and it should reconnect to the ethernet with these settings
void update();

} // namespace ethernet
} // namespace eez
