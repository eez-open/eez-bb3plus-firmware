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

#define DEBUGGER_TCP_PORT 3333

// connections of the SCPI port at the same time, one more is closed at once
#define MAX_SCPI_CLIENTS 4

namespace eez {
namespace platform {
namespace ethernet {

void startThread();

struct IPAddress {
    IPAddress() {
      _address.dword = 0;
    }

    IPAddress(uint32_t dwordAddress) {
      _address.dword = dwordAddress;
    }

    union {
        uint8_t bytes[4]; // IPv4 address
        uint32_t dword;
    } _address;

    operator uint32_t() const {
        return _address.dword;
    };
};

void begin();

// The settings of the network interface, from the OS (it configures the
// network). An address is 0 if it is not known (e.g. the Windows simulator).
IPAddress localIP();
IPAddress subnetMask();
IPAddress gatewayIP();
// the first DNS server of the OS
IPAddress dnsServerIP();
// 1 if the address of the interface comes from DHCP, 0 if not, -1 if not
// known
int isDhcpEnabled();
// true if the network interface has a link (the cable is connected); always
// true in the simulator
bool isLinkUp();
void getMacAddress(uint8_t *macAddress);
const char *getHostName();

void beginServer(uint16_t port);
void endServer();
// Closes the SCPI client connection and listens on the new port (the
// debugger server stays).
void restartScpiServer(uint16_t port);

// client: 0 .. MAX_SCPI_CLIENTS - 1, the parameter of the SCPI thread messages
void getScpiInputBuffer(int client, char **buffer, uint32_t *length);
void releaseScpiInputBuffer(int client);

// The write functions write all of the buffer, they wait while the client
// doesn't read. They return the number of bytes written, less than length if the
// client is gone (then it is disconnected).
int writeScpiBuffer(int client, const char *buffer, uint32_t length);

void getDebuggerInputBuffer(char **buffer, uint32_t *length);
void releaseDebuggerInputBuffer();

int writeDebuggerBuffer(const char *buffer, uint32_t length);

void disconnectClients();

// For a connection BB3+ accepted (SCPI port, debugger, push port). socket: the
// socket of the OS.
// - Data is sent at once (TCP_NODELAY). Otherwise an answer waits until the client
//   acknowledges the one before, and a client delays that by about 40 ms.
// - The connection is closed in about 30 s once its client is gone without closing
//   it (no FIN, no RST: e.g. the DHCP server took the address of the client away),
//   so its place is free again. TCP keepalive while nothing is sent, and a limit on
//   how long sent data may stay unacknowledged.
void setConnectionOptions(intptr_t socket);

void pushEvent(int16_t eventId, const char *text);

}
}
} // namespace eez::platform::ethernet
