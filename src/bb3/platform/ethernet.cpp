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

#include <eez/conf-internal.h>
#include <eez/core/util.h>

#include <stdint.h>

#include <assert.h>
#include <stdlib.h>
#include <memory.h>

#if !defined(__EMSCRIPTEN__)
#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
#undef INPUT
#undef OUTPUT
#define WIN32_LEAN_AND_MEAN
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <winsock2.h>
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#include <ws2tcpip.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <memory.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <ifaddrs.h>
#include <net/if_dl.h>
#endif
#endif
#endif // !__EMSCRIPTEN__

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>

#include <eez/core/os.h>

#include <bb3/firmware.h>
#include <bb3/debug_log.h>
#include <bb3/system.h>
#include <bb3/platform/ethernet.h>
#include <bb3/platform/platform.h>
#include <bb3/event_queue.h>
#include <bb3/ethernet_scpi.h>
#include <bb3/persist_conf.h>

#include <bb3/mqtt.h>

using namespace eez::ethernet;
using namespace eez::scpi;

#include <eez/gui/thread.h>
using namespace eez::gui;

namespace eez {
namespace platform {
namespace ethernet {

static void threadMain();

static Thread g_thread;

struct Message {
	uint8_t type;
	struct {
		int16_t eventId;
		char text[event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
	} pushEvent;
};

static MessageQueue<Message> g_messageQueue;

void startThread() {
	g_thread.start("ethernet", threadMain);
}

enum {
	QUEUE_MESSAGE_CONNECT,
	QUEUE_MESSAGE_CREATE_TCP_SERVER,
    QUEUE_MESSAGE_DESTROY_TCP_SERVER,
    QUEUE_MESSAGE_RESTART_SCPI_SERVER,
	QUEUE_MESSAGE_ACCEPT_SCPI_CLIENT,
    QUEUE_MESSAGE_ACCEPT_DEBUGGER_CLIENT,
    QUEUE_MESSAGE_PUSH_EVENT
};

#if !defined(__EMSCRIPTEN__)
#define INPUT_BUFFER_SIZE 1024

static uint16_t g_scpiPort;

static char g_debuggerInputBuffer[INPUT_BUFFER_SIZE];
static uint32_t g_debuggerInputBufferLength;

////////////////////////////////////////////////////////////////////////////////

#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
typedef SOCKET SocketType;
static const SocketType NO_SOCKET = INVALID_SOCKET;
#else
typedef int SocketType;
static const SocketType NO_SOCKET = -1;
#endif

static SocketType g_scpiListenSocket = NO_SOCKET;

static SocketType g_debuggerListenSocket = NO_SOCKET;
static SocketType g_debuggerClientSocket = NO_SOCKET;

// A connection of the SCPI port. The ethernet thread reads the input when the SCPI
// thread has executed the one before (inputLength 0), the SCPI thread writes the
// output.
struct ScpiClient {
    SocketType socket = NO_SOCKET;
    // taken, until the SCPI thread is told that it has disconnected
    bool wasConnected = false;
    char input[INPUT_BUFFER_SIZE];
    std::atomic<uint32_t> inputLength{0};
};

static ScpiClient g_scpiClients[MAX_SCPI_CLIENTS];

#ifndef EEZ_PLATFORM_SIMULATOR_WIN32

bool enable_non_blocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        return false;
    }
    flags = flags | O_NONBLOCK;
    if (fcntl(fd, F_SETFL, flags) < 0) {
        return false;
    }
    return true;
}
#endif

// A program started by BB3+ must not have the socket too: it would keep the port
// in use after BB3+ ended.
static void disableInheritance(SocketType s) {
#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
    SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0);
#else
    fcntl(s, F_SETFD, FD_CLOEXEC);
#endif
}

// A client that is gone: the first keepalive probe after KEEPALIVE_IDLE_S
// without data, then one every KEEPALIVE_INTERVAL_S; the connection is closed
// GONE_CLIENT_TIMEOUT_S after the last data from the client, or once sent data
// stays unacknowledged that long (a connection that sends all the time, the
// push port, never gets to the keepalive). A client alive but not reading for
// that long is disconnected too, the SCPI port does it sooner
// (WRITE_STALL_TIMEOUT_MS).
static const int KEEPALIVE_IDLE_S = 15;
static const int KEEPALIVE_INTERVAL_S = 5;
static const int GONE_CLIENT_TIMEOUT_S = 30;
static const int KEEPALIVE_COUNT = (GONE_CLIENT_TIMEOUT_S - KEEPALIVE_IDLE_S) / KEEPALIVE_INTERVAL_S;

#ifndef TCP_KEEPIDLE
// the name on macOS
#define TCP_KEEPIDLE TCP_KEEPALIVE
#endif

void setConnectionOptions(intptr_t socket) {
    SocketType s = (SocketType)socket;

    int on = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&on, sizeof(on));

    setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, (const char *)&on, sizeof(on));
    int idle = KEEPALIVE_IDLE_S;
    setsockopt(s, IPPROTO_TCP, TCP_KEEPIDLE, (const char *)&idle, sizeof(idle));
    int interval = KEEPALIVE_INTERVAL_S;
    setsockopt(s, IPPROTO_TCP, TCP_KEEPINTVL, (const char *)&interval, sizeof(interval));
    int count = KEEPALIVE_COUNT;
    setsockopt(s, IPPROTO_TCP, TCP_KEEPCNT, (const char *)&count, sizeof(count));

#if defined(EEZ_PLATFORM_SIMULATOR_WIN32)
    int maxRetransmissionTime = GONE_CLIENT_TIMEOUT_S;
    setsockopt(s, IPPROTO_TCP, TCP_MAXRT, (const char *)&maxRetransmissionTime, sizeof(maxRetransmissionTime));
#elif defined(__APPLE__)
    int dropTime = GONE_CLIENT_TIMEOUT_S;
    setsockopt(s, IPPROTO_TCP, TCP_RXT_CONNDROPTIME, &dropTime, sizeof(dropTime));
#else
    // ms; on Linux it also ends the keepalive probes at that time
    unsigned int userTimeout = GONE_CLIENT_TIMEOUT_S * 1000;
    setsockopt(s, IPPROTO_TCP, TCP_USER_TIMEOUT, &userTimeout, sizeof(userTimeout));
#endif
}

bool bind(int port, SocketType &listenSocket);
bool client_available(SocketType &listenSocket, SocketType &clientSocket);
bool connected(SocketType &clientSocket);
int available(SocketType &clientSocket, char *inputBuffer);
int read(SocketType &clientSocket, char *buffer, int buffer_size);
int write(SocketType &clientSocket, const char *buffer, int buffer_size);
void stop(SocketType &clientSocket);

bool bind(int port, SocketType &listenSocket) {
#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
    WSADATA wsaData;
    int iResult;

    struct addrinfo *result = NULL;
    struct addrinfo hints;

    // Initialize Winsock
    iResult = WSAStartup(MAKEWORD(2, 2), &wsaData);
    if (iResult != 0) {
        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "WSAStartup failed with error %d", iResult);
        return false;
    }

    ZeroMemory(&hints, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags = AI_PASSIVE;

    // Resolve the server address and port
    char port_str[16];
#ifdef _MSC_VER
    _itoa(port, port_str, 10);
#else
    itoa(port, port_str, 10);
#endif
    iResult = getaddrinfo(platform::isLocalhostOnly() ? "127.0.0.1" : NULL, port_str, &hints, &result);
    if (iResult != 0) {
        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "getaddrinfo failed with error %d", iResult);
        return false;
    }

    // Create a SOCKET for connecting to server
    listenSocket = socket(result->ai_family, result->ai_socktype, result->ai_protocol);
    if (listenSocket == INVALID_SOCKET) {
        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "socket failed with error %d", WSAGetLastError());
        freeaddrinfo(result);
        return false;
    }

    disableInheritance(listenSocket);

    u_long iMode = 1;
    iResult = ioctlsocket(listenSocket, FIONBIO, &iMode);
    if (iResult != NO_ERROR) {
        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "ioctlsocket failed with error %d", iResult);
        freeaddrinfo(result);
        closesocket(listenSocket);
        listenSocket = INVALID_SOCKET;
        return false;
    }

    // Setup the TCP listening socket
    iResult = ::bind(listenSocket, result->ai_addr, (int)result->ai_addrlen);
    if (iResult == SOCKET_ERROR) {
        debug_log::report("error", "ethernet", -1, "TCP port %d: bind failed with error %d", port, WSAGetLastError());
        freeaddrinfo(result);
        closesocket(listenSocket);
        listenSocket = INVALID_SOCKET;
        return false;
    }

    freeaddrinfo(result);

    iResult = listen(listenSocket, SOMAXCONN);
    if (iResult == SOCKET_ERROR) {
        debug_log::report("error", "ethernet", -1, "TCP port %d: listen failed with error %d", port, WSAGetLastError());
        closesocket(listenSocket);
        listenSocket = INVALID_SOCKET;
        return false;
    }

    return true;
#else
    sockaddr_in serv_addr;
    listenSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (listenSocket < 0) {
        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "socket failed with error %d", errno);
        return false;
    }

    disableInheritance(listenSocket);

    if (!enable_non_blocking(listenSocket)) {
        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "ioctl on listen socket failed with error %d", errno);
        close(listenSocket);
        listenSocket = -1;
        return false;
    }

    // Without it the port can't be used for a minute after BB3+ ended (e.g.
    // SYSTem:REStart) while a client was connected. (On Windows the port is free,
    // and the option means something else.)
    int reuse = 1;
    setsockopt(listenSocket, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    bzero((char *)&serv_addr, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_addr.s_addr = htonl(platform::isLocalhostOnly() ? INADDR_LOOPBACK : INADDR_ANY);
    serv_addr.sin_port = htons(port);
    if (::bind(listenSocket, (sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        debug_log::report("error", "ethernet", -1, "TCP port %d: bind failed with error %d", port, errno);
        close(listenSocket);
        listenSocket = -1;
        return false;
    }

    if (listen(listenSocket, 5) < 0) {
        debug_log::report("error", "ethernet", -1, "TCP port %d: listen failed with error %d", port, errno);
        close(listenSocket);
        listenSocket = -1;
        return false;
    }

    return true;
#endif    
}

bool client_available(SocketType &listenSocket, SocketType &clientSocket) {
#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
    if (connected(clientSocket))
        return true;

    if (listenSocket == INVALID_SOCKET) {
        return false;
    }

    // Accept a client socket
    clientSocket = accept(listenSocket, NULL, NULL);
    if (clientSocket == INVALID_SOCKET) {
        if (WSAGetLastError() == WSAEWOULDBLOCK) {
            return false;
        }

        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "accept failed with error %d", WSAGetLastError());
        closesocket(listenSocket);
        listenSocket = INVALID_SOCKET;
        return false;
    }

    disableInheritance(clientSocket);
    setConnectionOptions(clientSocket);

    return true;
#else
    if (connected(clientSocket))
        return true;

    if (listenSocket == -1) {
        return false;
    }

    sockaddr_in cli_addr;
    socklen_t clilen = sizeof(cli_addr);
    clientSocket = accept(listenSocket, (sockaddr *)&cli_addr, &clilen);
    if (clientSocket < 0) {
        if (errno == EWOULDBLOCK) {
            return false;
        }

        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "accept failed with error %d", errno);
        close(listenSocket);
        listenSocket = -1;
        return false;
    }

    disableInheritance(clientSocket);
    setConnectionOptions(clientSocket);

    if (!enable_non_blocking(clientSocket)) {
        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "ioctl on client socket failed with error %d", errno);
        close(clientSocket);
        clientSocket = -1;
        return false;
    }

    return true;
#endif    
}

bool connected(SocketType &clientSocket) {
#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
    return clientSocket != INVALID_SOCKET;
#else
    return clientSocket != -1;
#endif    
}

int available(SocketType &clientSocket, char *inputBuffer) {
#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
    if (clientSocket == INVALID_SOCKET)
        return 0;

    int iResult = ::recv(clientSocket, inputBuffer, INPUT_BUFFER_SIZE, MSG_PEEK);
    if (iResult > 0) {
        return iResult;
    }

    if (iResult < 0 && WSAGetLastError() == WSAEWOULDBLOCK) {
        return 0;
    }

    stop(clientSocket);

    return 0;
#else
    if (clientSocket == -1)
        return 0;

    char buffer[1000];
    int iResult = ::recv(clientSocket, buffer, 1000, MSG_PEEK);
    if (iResult > 0) {
        return iResult;
    }

    if (iResult < 0 && errno == EWOULDBLOCK) {
        return 0;
    }

    stop(clientSocket);

    return 0;
#endif        
}

int read(SocketType &clientSocket, char *buffer, int buffer_size) {
#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
    int iResult = ::recv(clientSocket, buffer, buffer_size, 0);
    if (iResult > 0) {
        return iResult;
    }

    if (iResult < 0 && WSAGetLastError() == WSAEWOULDBLOCK) {
        return 0;
    }

    stop(clientSocket);

    return 0;
#else
    int n = ::read(clientSocket, buffer, buffer_size);
    if (n > 0) {
        return n;
    }

    if (n < 0 && errno == EWOULDBLOCK) {
        return 0;
    }

    stop(clientSocket);

    return 0;
#endif    
}

// How long a write waits while the client takes nothing: it doesn't read, so its
// receive window and the send buffer here are full. A client busy for a while
// (Studio during a file upload) keeps the connection, one that is gone is
// disconnected.
static const uint32_t WRITE_STALL_TIMEOUT_MS = 10000;

// one wait for the socket to take more, the socket is checked between the waits
static const int WRITE_WAIT_MS = 100;

static void waitUntilWritable(SocketType s) {
#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
    fd_set writeSet;
    FD_ZERO(&writeSet);
    FD_SET(s, &writeSet);
    timeval timeout = { 0, WRITE_WAIT_MS * 1000 };
    select(0, nullptr, &writeSet, nullptr, &timeout);
#else
    pollfd pfd = { s, POLLOUT, 0 };
    poll(&pfd, 1, WRITE_WAIT_MS);
#endif
}

// The socket is shut down, not closed: the ethernet thread owns it, it sees the
// end of the input and closes it (stop).
static void shutdownSocket(SocketType s) {
#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
    ::shutdown(s, SD_BOTH);
#else
    ::shutdown(s, SHUT_RDWR);
#endif
}

// Writes the whole buffer, from the thread that writes the output (SCPI,
// background, GUI). Returns the number of bytes written, less than buffer_size
// if the client is gone. The sockets are non-blocking: while the client doesn't
// read, this waits until the socket takes more. A send error, or nothing taken
// for WRITE_STALL_TIMEOUT_MS, disconnects the client.
int write(SocketType &clientSocket, const char *buffer, int buffer_size) {
    SocketType s = clientSocket;
    if (s == NO_SOCKET) {
        return 0;
    }

    int written = 0;
    uint32_t lastProgressTime = millis();

    while (written < buffer_size) {
        // closed by the ethernet thread meanwhile
        if (clientSocket != s) {
            break;
        }

#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
        int n = ::send(s, buffer + written, buffer_size - written, 0);
        int error = n == SOCKET_ERROR ? WSAGetLastError() : 0;
        bool wouldBlock = error == WSAEWOULDBLOCK;
        bool interrupted = error == WSAEINTR;
#else
        int n = (int)::send(s, buffer + written, buffer_size - written, MSG_NOSIGNAL);
        int error = n < 0 ? errno : 0;
        bool wouldBlock = error == EAGAIN || error == EWOULDBLOCK;
        bool interrupted = error == EINTR;
#endif

        if (n > 0) {
            written += n;
            lastProgressTime = millis();
        } else if (interrupted) {
            continue;
        } else if (!wouldBlock) {
            DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "send failed with error %d, the client is disconnected", error);
            shutdownSocket(s);
            break;
        } else if (millis() - lastProgressTime >= WRITE_STALL_TIMEOUT_MS) {
            DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "the client took no data for %d ms, it is disconnected", (int)WRITE_STALL_TIMEOUT_MS);
            shutdownSocket(s);
            break;
        } else {
            waitUntilWritable(s);
        }
    }

    return written;
}

void stop(SocketType &clientSocket) {
#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
    if (clientSocket != INVALID_SOCKET) {
        int iResult = ::shutdown(clientSocket, SD_SEND);
        if (iResult == SOCKET_ERROR) {
            DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "shutdown failed with error %d", WSAGetLastError());
        }
        closesocket(clientSocket);
        clientSocket = INVALID_SOCKET;
    }
#else
    int result = ::shutdown(clientSocket, SHUT_WR);
    if (result < 0) {
        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "shutdown failed with error %d", errno);
    }
    close(clientSocket);
    clientSocket = -1;
#endif    
}

void onEvent(uint8_t eventType) {
    switch (eventType) {
    case QUEUE_MESSAGE_CONNECT:
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_ETHERNET_CONNECTED, 1);
        break;

    case QUEUE_MESSAGE_CREATE_TCP_SERVER:
        bind(g_scpiPort, g_scpiListenSocket);
        bind(platform::getDebuggerPort(), g_debuggerListenSocket);
        break;

    case QUEUE_MESSAGE_DESTROY_TCP_SERVER:
#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
        if (g_scpiListenSocket != INVALID_SOCKET) {
            closesocket(g_scpiListenSocket);
			g_scpiListenSocket = INVALID_SOCKET;
        }

        if (g_debuggerListenSocket != INVALID_SOCKET) {
            closesocket(g_debuggerListenSocket);
			g_debuggerListenSocket = INVALID_SOCKET;
        }
#else
        close(g_scpiListenSocket);
        g_scpiListenSocket = -1;

        close(g_debuggerListenSocket);
        g_debuggerListenSocket = -1;
#endif    
        break;

    case QUEUE_MESSAGE_RESTART_SCPI_SERVER:
        for (auto &client : g_scpiClients) {
            if (connected(client.socket)) {
                stop(client.socket);
            }
        }
#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
        if (g_scpiListenSocket != INVALID_SOCKET) {
            closesocket(g_scpiListenSocket);
            g_scpiListenSocket = INVALID_SOCKET;
        }
#else
        if (g_scpiListenSocket != -1) {
            close(g_scpiListenSocket);
            g_scpiListenSocket = -1;
        }
#endif
        bind(g_scpiPort, g_scpiListenSocket);
        break;
    }
}

void onIdle() {
    ScpiClient *freeClient = nullptr;
    for (int i = 0; i < MAX_SCPI_CLIENTS; i++) {
        ScpiClient &client = g_scpiClients[i];
        if (client.wasConnected) {
            if (connected(client.socket)) {
                if (!client.inputLength && available(client.socket, client.input)) {
                    client.inputLength = read(client.socket, client.input, INPUT_BUFFER_SIZE);
                    sendMessageToScpiThread(SCPI_MESSAGE_ETHERNET_INPUT_AVAILABLE, i);
                }
            } else {
                sendMessageToScpiThread(SCPI_MESSAGE_ETHERNET_CLIENT_DISCONNECTED, i);
                client.wasConnected = false;
            }
        } else if (!freeClient) {
            freeClient = &client;
        }
    }

    // one connection at a time, the next one in the next call
    if (freeClient) {
        if (client_available(g_scpiListenSocket, freeClient->socket)) {
            freeClient->wasConnected = true;
            freeClient->inputLength = 0;
            sendMessageToScpiThread(SCPI_MESSAGE_ETHERNET_CLIENT_CONNECTED, (uint32_t)(freeClient - g_scpiClients));
        }
    } else {
        // all are taken: closed at once, the client doesn't wait
        SocketType socket = NO_SOCKET;
        if (client_available(g_scpiListenSocket, socket)) {
            DebugLogInfo(debug_log::LEVEL_BASIC, "ethernet", "SCPI port: more than %d connections, closed", MAX_SCPI_CLIENTS);
            stop(socket);
        }
    }

    static bool wasDebuggerConnected = false;

    if (wasDebuggerConnected) {
        if (connected(g_debuggerClientSocket)) {
            if (!g_debuggerInputBufferLength && available(g_debuggerClientSocket, g_debuggerInputBuffer)) {
                g_debuggerInputBufferLength = read(g_debuggerClientSocket, g_debuggerInputBuffer, INPUT_BUFFER_SIZE);
                sendMessageToGuiThread(GUI_QUEUE_MESSAGE_DEBUGGER_INPUT_AVAILABLE);
            }
        } else {
            sendMessageToGuiThread(GUI_QUEUE_MESSAGE_DEBUGGER_CLIENT_DISCONNECTED);
            wasDebuggerConnected = false;
        }
    } else {
        if (client_available(g_debuggerListenSocket, g_debuggerClientSocket)) {
            wasDebuggerConnected = true;
            sendMessageToGuiThread(GUI_QUEUE_MESSAGE_DEBUGGER_CLIENT_CONNECTED);
        }
    }
}
#endif // !__EMSCRIPTEN__

#if defined(__EMSCRIPTEN__)

// The web simulator has no network, so the SCPI and the debugger servers
// never have a client. SCPI commands are sent from the console of the web
// page (the serial SCPI interface).

static uint16_t g_scpiPort;

struct ScpiClient {
    char *input;
    uint32_t inputLength;
};

static ScpiClient g_scpiClients[MAX_SCPI_CLIENTS];

static char *g_debuggerInputBuffer;
static uint32_t g_debuggerInputBufferLength;

void onEvent(uint8_t eventType) {
    if (eventType == QUEUE_MESSAGE_CONNECT) {
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_ETHERNET_CONNECTED, 1);
    }
}

void onIdle() {
}

#endif // __EMSCRIPTEN__

void oneIter() {
    // the sockets are polled in onIdle, when there is no message, so don't
    // wait long for a message (it would delay every SCPI command)
    static const uint32_t QUEUE_TIMEOUT_MS = 1;

    Message obj;
    if (g_messageQueue.get(obj, QUEUE_TIMEOUT_MS)) {
        if (obj.type == QUEUE_MESSAGE_PUSH_EVENT) {
            mqtt::pushEvent(obj.pushEvent.eventId, obj.pushEvent.text);
        } else {
            onEvent(obj.type);
        }
    } else {
        onIdle();
        mqtt::tick();
    }
}

static void threadMain() {
    while (1) {
        oneIter();
    }
}

////////////////////////////////////////////////////////////////////////////////

void begin() {

    Message obj;
    obj.type = QUEUE_MESSAGE_CONNECT;
	g_messageQueue.put(obj);
}

// The network is configured by the OS, so the interface is queried directly.
// These are cheap syscalls, called by the GUI on every refresh of the page.
#if !defined(__EMSCRIPTEN__) && !defined(EEZ_PLATFORM_SIMULATOR_WIN32)

static std::string getLink(const std::string &path) {
    std::error_code error;
    return std::filesystem::canonical(path, error).string();
}

static bool isHardware(const std::string &name) {
    return !getLink("/sys/class/net/" + name + "/device").empty();
}

// The network interface with the default route (the cable or Wi-Fi, not a VPN),
// otherwise the wired one, that of the mainboard before an USB adapter.
static std::string findNetworkInterface() {
    std::string result;

    FILE *file = fopen("/proc/net/route", "r");
    if (file) {
        unsigned bestMetric = 0;
        char line[256];
        // the first line is the header:
        // Iface Destination Gateway Flags RefCnt Use Metric Mask ...
        while (fgets(line, sizeof(line), file)) {
            char name[32];
            unsigned destination, gateway, flags, metric, mask;
            int refCnt, use;
            if (
                sscanf(line, "%31s %x %x %x %d %d %u %x", name, &destination, &gateway, &flags, &refCnt, &use, &metric, &mask) == 8 &&
                destination == 0 && mask == 0 && isHardware(name) && (result.empty() || metric < bestMetric)
            ) {
                result = name;
                bestMetric = metric;
            }
        }
        fclose(file);
    }

    if (result.empty()) {
        bool isUsb = true;
        std::error_code error;
        for (auto &entry : std::filesystem::directory_iterator("/sys/class/net", error)) {
            std::string name = entry.path().filename().string();
            std::string device = getLink(entry.path().string() + "/device");
            if (device.empty() || std::filesystem::exists(entry.path() / "wireless", error)) {
                continue;
            }
            bool isUsbDevice = device.find("/usb") != std::string::npos;
            if (result.empty() || isUsb > isUsbDevice || (isUsb == isUsbDevice && name < result)) {
                result = name;
                isUsb = isUsbDevice;
            }
        }
    }

    return result.empty() ? "eth0" : result;
}

static std::string getNetworkInterface() {
    static std::mutex mutex;
    static std::string name;
    static uint32_t time;

    std::lock_guard<std::mutex> lock(mutex);
    uint32_t now = millis();
    if (name.empty() || now - time >= 2000) {
        name = findNetworkInterface();
        time = now;
    }
    return name;
}

static bool queryInterface(unsigned long request, ifreq &ifr) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        return false;
    }

    memset(&ifr, 0, sizeof(ifr));
    stringCopy(ifr.ifr_name, sizeof(ifr.ifr_name), getNetworkInterface().c_str());
    bool result = ioctl(fd, request, &ifr) == 0;

    close(fd);

    return result;
}
#endif

IPAddress localIP() {
#if !defined(__EMSCRIPTEN__) && !defined(EEZ_PLATFORM_SIMULATOR_WIN32)
    ifreq ifr;
    if (queryInterface(SIOCGIFADDR, ifr)) {
        return IPAddress(((sockaddr_in *)&ifr.ifr_addr)->sin_addr.s_addr);
    }
#endif

    return IPAddress();
}

IPAddress subnetMask() {
#if !defined(__EMSCRIPTEN__) && !defined(EEZ_PLATFORM_SIMULATOR_WIN32)
    ifreq ifr;
    if (queryInterface(SIOCGIFNETMASK, ifr)) {
        // ifr_netmask (Linux) and ifr_addr share the same union member
        return IPAddress(((sockaddr_in *)&ifr.ifr_addr)->sin_addr.s_addr);
    }
#endif

    return IPAddress();
}

// the default route of the interface in the routing table of the kernel
IPAddress gatewayIP() {
#if !defined(__EMSCRIPTEN__) && !defined(EEZ_PLATFORM_SIMULATOR_WIN32)
    FILE *file = fopen("/proc/net/route", "r");
    if (file) {
        std::string name = getNetworkInterface();
        char line[256];
        // see findNetworkInterface
        while (fgets(line, sizeof(line), file)) {
            char iface[32];
            unsigned destination;
            unsigned gateway;
            if (sscanf(line, "%31s %x %x", iface, &destination, &gateway) == 3 &&
                name == iface && destination == 0 && gateway != 0
            ) {
                fclose(file);
                // the address in the network byte order, as in /proc
                return IPAddress((uint32_t)gateway);
            }
        }
        fclose(file);
    }
#endif

    return IPAddress();
}

// the first "nameserver" of /etc/resolv.conf
IPAddress dnsServerIP() {
#if !defined(__EMSCRIPTEN__) && !defined(EEZ_PLATFORM_SIMULATOR_WIN32)
    FILE *file = fopen("/etc/resolv.conf", "r");
    if (file) {
        char line[256];
        while (fgets(line, sizeof(line), file)) {
            char address[64];
            in_addr addr;
            if (sscanf(line, " nameserver %63s", address) == 1 && inet_pton(AF_INET, address, &addr) == 1) {
                fclose(file);
                return IPAddress(addr.s_addr);
            }
        }
        fclose(file);
    }
#endif

    return IPAddress();
}

// An address from DHCP has a lease, the kernel shows it as "dynamic" (an
// address without the IFA_F_PERMANENT flag).
int isDhcpEnabled() {
#if !defined(__EMSCRIPTEN__) && !defined(EEZ_PLATFORM_SIMULATOR_WIN32)
    std::string command = "ip -4 -o addr show dev " + getNetworkInterface() + " 2>/dev/null";
    FILE *pipe = popen(command.c_str(), "r");
    if (pipe) {
        int result = -1;
        char line[512];
        while (fgets(line, sizeof(line), pipe)) {
            if (strstr(line, " inet ")) {
                result = strstr(line, " dynamic") ? 1 : 0;
            }
        }
        pclose(pipe);
        return result;
    }
#endif

    return -1;
}

bool isLinkUp() {
#if defined(EEZ_PLATFORM_CM5_RASPI)
    ifreq ifr;
    if (queryInterface(SIOCGIFFLAGS, ifr)) {
        return (ifr.ifr_flags & IFF_UP) && (ifr.ifr_flags & IFF_RUNNING);
    }
    return false;
#else
    return true;
#endif
}

void getMacAddress(uint8_t *macAddress) {
#if defined(__APPLE__)
    ifaddrs *list;
    if (getifaddrs(&list) == 0) {
        std::string name = getNetworkInterface();
        for (ifaddrs *ifa = list; ifa; ifa = ifa->ifa_next) {
            if (ifa->ifa_addr && ifa->ifa_addr->sa_family == AF_LINK && name == ifa->ifa_name) {
                sockaddr_dl *sdl = (sockaddr_dl *)ifa->ifa_addr;
                if (sdl->sdl_alen == 6) {
                    memcpy(macAddress, LLADDR(sdl), 6);
                    freeifaddrs(list);
                    return;
                }
            }
        }
        freeifaddrs(list);
    }
#elif !defined(__EMSCRIPTEN__) && !defined(EEZ_PLATFORM_SIMULATOR_WIN32)
    ifreq ifr;
    if (queryInterface(SIOCGIFHWADDR, ifr)) {
        memcpy(macAddress, ifr.ifr_hwaddr.sa_data, 6);
        return;
    }
#endif

    memset(macAddress, 0, 6);
}

// the host name of the OS (DEFAULT_ETHERNET_HOST_NAME if not known)
const char *getHostName() {
#if !defined(__EMSCRIPTEN__)
    static char hostName[ETHERNET_HOST_NAME_SIZE + 1];
    if (gethostname(hostName, sizeof(hostName)) == 0 && hostName[0]) {
        return hostName;
    }
#endif

    return DEFAULT_ETHERNET_HOST_NAME;
}

void beginServer(uint16_t port) {
    g_scpiPort = port;

    Message obj;
    obj.type = QUEUE_MESSAGE_CREATE_TCP_SERVER;
	g_messageQueue.put(obj);
}

void endServer() {
    Message obj;
    obj.type = QUEUE_MESSAGE_DESTROY_TCP_SERVER;
	g_messageQueue.put(obj);
}

void restartScpiServer(uint16_t port) {
    g_scpiPort = port;

    Message obj;
    obj.type = QUEUE_MESSAGE_RESTART_SCPI_SERVER;
	g_messageQueue.put(obj);
}

void getInputBuffer(
	char *inputBuffer, uint32_t &inputBufferLength, 
    char **buffer, uint32_t *length
) {

    *buffer = inputBuffer;
    *length = inputBufferLength;
}

void releaseInputBuffer(
	char *inputBuffer, uint32_t &inputBufferLength
) {

    inputBufferLength = 0;
}

void getScpiInputBuffer(int client, char **buffer, uint32_t *length) {
    *buffer = g_scpiClients[client].input;
    *length = g_scpiClients[client].inputLength;
}

void releaseScpiInputBuffer(int client) {
    g_scpiClients[client].inputLength = 0;
}

int writeScpiBuffer(int client, const char *buffer, uint32_t length) {

#if !defined(__EMSCRIPTEN__)
    return write(g_scpiClients[client].socket, buffer, length);
#endif

#if defined(__EMSCRIPTEN__)
    return length;
#endif
}

void getDebuggerInputBuffer(char **buffer, uint32_t *length) {
	getInputBuffer(
		g_debuggerInputBuffer, g_debuggerInputBufferLength,
        buffer, length);
}

void releaseDebuggerInputBuffer() {
    releaseInputBuffer(
		g_debuggerInputBuffer, g_debuggerInputBufferLength
    );
}

int writeDebuggerBuffer(const char *buffer, uint32_t length) {

#if !defined(__EMSCRIPTEN__)
    return write(g_debuggerClientSocket, buffer, length);
#endif

#if defined(__EMSCRIPTEN__)
    return length;
#endif
}

void disconnectClients() {

#if !defined(__EMSCRIPTEN__)
    for (auto &client : g_scpiClients) {
        if (connected(client.socket)) {
            stop(client.socket);
        }
    }
    if (connected(g_debuggerClientSocket)) {
        stop(g_debuggerClientSocket);
    }
#endif
}

void pushEvent(int16_t eventId, const char *text) {
    if (!g_shutdownInProgress) {
        Message obj;
        obj.type = QUEUE_MESSAGE_PUSH_EVENT;
        obj.pushEvent.eventId = eventId;
        stringCopy(obj.pushEvent.text, sizeof(obj.pushEvent.text), text ? text : "");
		g_messageQueue.put(obj);
    }
}

} // namespace ethernet
} // namespace platform
} // namespace eez
