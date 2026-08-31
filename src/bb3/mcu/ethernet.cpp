/*
 * EEZ Middleware
 * Copyright (C) 2015-present, Envox d.o.o.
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

#include <eez/conf-internal.h>
#include <eez/core/util.h>

#include <stdint.h>

#if OPTION_ETHERNET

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
#include <stdio.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif
#endif // EEZ_PLATFORM_SIMULATOR && !__EMSCRIPTEN__

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/bind.h>
#endif

#include <eez/core/os.h>

#include <bb3/firmware.h>
#include <bb3/debug_log.h>
#include <bb3/system.h>
#include <bb3/mcu/ethernet.h>
#include <bb3/psu/psu.h>
#include <bb3/psu/event_queue.h>
#include <bb3/psu/ethernet_scpi.h>
#include <bb3/psu/persist_conf.h>

#include <bb3/mqtt.h>

using namespace eez::psu::ethernet;
using namespace eez::scpi;

#include <eez/gui/thread.h>
using namespace eez::gui;

namespace eez {
namespace mcu {
namespace ethernet {

static void mainLoop(void *);

EEZ_THREAD_DECLARE(ethernet, Normal, 2048);

#define ETHERNET_MESSAGE_QUEUE_SIZE 100

EEZ_MESSAGE_QUEUE_DECLARE(ethernet, {
	uint8_t type;
	struct {
		int16_t eventId;
		char text[psu::event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
	} pushEvent;
});

void initMessageQueue() {
	EEZ_MESSAGE_QUEUE_CREATE(ethernet, ETHERNET_MESSAGE_QUEUE_SIZE);
}

void startThread() {
	EEZ_THREAD_CREATE(ethernet, mainLoop);
}

enum {
	QUEUE_MESSAGE_CONNECT,
	QUEUE_MESSAGE_CREATE_TCP_SERVER,
    QUEUE_MESSAGE_DESTROY_TCP_SERVER,
	QUEUE_MESSAGE_ACCEPT_SCPI_CLIENT,
    QUEUE_MESSAGE_ACCEPT_DEBUGGER_CLIENT,
    QUEUE_MESSAGE_PUSH_EVENT
};

#if !defined(__EMSCRIPTEN__)
#define INPUT_BUFFER_SIZE 1024

static uint16_t g_scpiPort;
static char g_scpiInputBuffer[INPUT_BUFFER_SIZE];
static uint32_t g_scpiInputBufferLength;

static char g_debuggerInputBuffer[INPUT_BUFFER_SIZE];
static uint32_t g_debuggerInputBufferLength;

////////////////////////////////////////////////////////////////////////////////

#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
static SOCKET g_scpiListenSocket = INVALID_SOCKET;
static SOCKET g_scpiClientSocket = INVALID_SOCKET;

static SOCKET g_debuggerListenSocket = INVALID_SOCKET;
static SOCKET g_debuggerClientSocket = INVALID_SOCKET;

typedef SOCKET SocketType;
#else
static int g_scpiListenSocket = -1;
static int g_scpiClientSocket = -1;

static int g_debuggerListenSocket = -1;
static int g_debuggerClientSocket = -1;

typedef int SocketType;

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

bool bind(int port, SocketType &listenSocket);
bool client_available(SocketType &listenSocket, SocketType &clientSocket);
bool connected(SocketType &listenSocket);
int available(SocketType &listenSocket);
int read(SocketType &listenSocket, char *buffer, int buffer_size);
int write(SocketType &listenSocket, const char *buffer, int buffer_size);
void stop(SocketType &listenSocket);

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
    iResult = getaddrinfo(NULL, port_str, &hints, &result);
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
        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "bind failed with error %d", WSAGetLastError());
        freeaddrinfo(result);
        closesocket(listenSocket);
        listenSocket = INVALID_SOCKET;
        return false;
    }

    freeaddrinfo(result);

    iResult = listen(listenSocket, SOMAXCONN);
    if (iResult == SOCKET_ERROR) {
        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "listen failed with error %d", WSAGetLastError());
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

    if (!enable_non_blocking(listenSocket)) {
        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "ioctl on listen socket failed with error %d", errno);
        close(listenSocket);
        listenSocket = -1;
        return false;
    }

    bzero((char *)&serv_addr, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_addr.s_addr = INADDR_ANY;
    serv_addr.sin_port = htons(port);
    if (::bind(listenSocket, (sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "bind failed with error %d", errno);
        close(listenSocket);
        listenSocket = -1;
        return false;
    }

    if (listen(listenSocket, 5) < 0) {
        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "listen failed with error %d", errno);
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

    return true;
#else
    if (connected(clientSocket))
        return true;

    if (listenSocket == -1) {
        return 0;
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

    if (!enable_non_blocking(clientSocket)) {
        DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "ioctl on client socket failed with error %d", errno);
        close(clientSocket);
        listenSocket = -1;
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

int write(SocketType &clientSocket, const char *buffer, int buffer_size) {
#ifdef EEZ_PLATFORM_SIMULATOR_WIN32
    int iSendResult;

    if (clientSocket != INVALID_SOCKET) {
        // Echo the buffer back to the sender
        iSendResult = ::send(clientSocket, buffer, buffer_size, 0);
        if (iSendResult == SOCKET_ERROR) {
            DebugLogError(debug_log::LEVEL_BASIC, "ethernet", "send failed with error %d", WSAGetLastError());
            closesocket(clientSocket);
            clientSocket = INVALID_SOCKET;
            return 0;
        }
        return iSendResult;
    }

    return 0;
#else
    if (clientSocket != -1) {
        int n = ::write(clientSocket, buffer, buffer_size);
        if (n < 0) {
            close(clientSocket);
            clientSocket = -1;
            return 0;
        }
        return n;
    }

    return 0;
#endif    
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
        sendMessageToLowPriorityThread(ETHERNET_CONNECTED, 1);
        break;

    case QUEUE_MESSAGE_CREATE_TCP_SERVER:
        bind(g_scpiPort, g_scpiListenSocket);
        bind(DEBUGGER_TCP_PORT, g_debuggerListenSocket);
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
    }
}

void onIdle() {
    static bool wasScpiConnected = false;

    if (wasScpiConnected) {
        if (connected(g_scpiClientSocket)) {
            if (!g_scpiInputBufferLength && available(g_scpiClientSocket, g_scpiInputBuffer)) {
                g_scpiInputBufferLength = read(g_scpiClientSocket, g_scpiInputBuffer, INPUT_BUFFER_SIZE);
                sendMessageToLowPriorityThread(ETHERNET_INPUT_AVAILABLE);
            }
        } else {
            sendMessageToLowPriorityThread(ETHERNET_CLIENT_DISCONNECTED);
            wasScpiConnected = false;
        }
    } else {
        if (client_available(g_scpiListenSocket, g_scpiClientSocket)) {
            wasScpiConnected = true;
            sendMessageToLowPriorityThread(ETHERNET_CLIENT_CONNECTED);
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
#endif // EEZ_PLATFORM_SIMULATOR && !__EMSCRIPTEN__

#if defined(__EMSCRIPTEN__)

static uint16_t g_scpiPort;
static char *g_scpiInputBuffer;
static uint32_t g_scpiInputBufferLength;

static char *g_debuggerInputBuffer;
static uint32_t g_debuggerInputBufferLength;

void onEvent(uint8_t eventType) {
    switch (eventType) {
    case QUEUE_MESSAGE_CONNECT:
        sendMessageToLowPriorityThread(ETHERNET_CONNECTED, 1);
        break;

    case QUEUE_MESSAGE_CREATE_TCP_SERVER:
        sendMessageToLowPriorityThread(ETHERNET_CLIENT_CONNECTED);
        break;

    case QUEUE_MESSAGE_DESTROY_TCP_SERVER:
        break;
    }
}

void onIdle() {
    if (!g_scpiInputBuffer) {
        char *scpiInputBuffer = (char *)EM_ASM_INT({
            let jsArray = readScpiInputBuffer();
            if (!jsArray) {
                return null;
            }
            let cppBuffer = _malloc(jsArray.length);
            writeArrayToMemory(jsArray, cppBuffer);
            return cppBuffer;
        }, 0);

        if (scpiInputBuffer) {
            g_scpiInputBuffer = scpiInputBuffer + 4;
            
            auto x = (uint8_t *)scpiInputBuffer;
            g_scpiInputBufferLength = (x[0] << 24) | (x[1] << 16) | (x[2] << 8) | x[3];
            
            sendMessageToLowPriorityThread(ETHERNET_INPUT_AVAILABLE);
        }
    }

    if (!g_debuggerInputBuffer) {
        char *debuggerInputBuffer = (char *)EM_ASM_INT({
            let jsArray = readDebuggerInputBuffer();
            if (!jsArray) {
                return null;
            }
            let cppBuffer = _malloc(jsArray.length);
            writeArrayToMemory(jsArray, cppBuffer);
            return cppBuffer;
        }, 0);

        if (debuggerInputBuffer) {
            g_debuggerInputBuffer = debuggerInputBuffer + 4;
            
            auto x = (uint8_t *)debuggerInputBuffer;
            g_debuggerInputBufferLength = (x[0] << 24) | (x[1] << 16) | (x[2] << 8) | x[3];
            
            sendMessageToGuiThread(GUI_QUEUE_MESSAGE_DEBUGGER_INPUT_AVAILABLE);
        }
    }    
}

void doRelaseInputBuffer(char *inputBuffer) {
    if (inputBuffer == g_scpiInputBuffer) {
        ::free(g_scpiInputBuffer - 4);
        g_scpiInputBuffer = nullptr;
        g_scpiInputBufferLength = 0;
    } else if (inputBuffer == g_debuggerInputBuffer) {
        ::free(g_debuggerInputBuffer - 4);
        g_debuggerInputBuffer = nullptr;
        g_debuggerInputBufferLength = 0;
    }
}

void doWriteScpiBuffer(const char *buffer, uint32_t length) {
    EM_ASM({
        writeScpiOutputBuffer(new Uint8Array(Module.HEAPU8.buffer, $0, $1));
    }, buffer, length);
}

void doWriteDebuggerBuffer(const char *buffer, uint32_t length) {
    EM_ASM({
        writeDebuggerOutputBuffer(new Uint8Array(Module.HEAPU8.buffer, $0, $1));
    }, buffer, length);
}

#endif // __EMSCRIPTEN__

void oneIter() {
    // the sockets are polled in onIdle, when there is no message, so don't
    // wait long for a message (it would delay every SCPI command)
    static const uint32_t QUEUE_TIMEOUT_MS = 1;

    ethernetMessageQueueObject obj;
    if (EEZ_MESSAGE_QUEUE_GET(ethernet, obj, QUEUE_TIMEOUT_MS)) {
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

void mainLoop(void *) {
#ifdef __EMSCRIPTEN__
	oneIter();
#else
    while (1) {
        oneIter();
    }
#endif
}

////////////////////////////////////////////////////////////////////////////////

void begin() {

    ethernetMessageQueueObject obj;
    obj.type = QUEUE_MESSAGE_CONNECT;
	EEZ_MESSAGE_QUEUE_PUT(ethernet, obj, osWaitForever);
}

// The network is configured by the OS, so the interface is queried directly.
// These are cheap syscalls, called by the GUI on every refresh of the page.
#if !defined(__EMSCRIPTEN__) && !defined(EEZ_PLATFORM_SIMULATOR_WIN32)
#define NETWORK_INTERFACE "eth0"

static bool queryInterface(unsigned long request, ifreq &ifr) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        return false;
    }

    memset(&ifr, 0, sizeof(ifr));
    stringCopy(ifr.ifr_name, sizeof(ifr.ifr_name), NETWORK_INTERFACE);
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

    return IPAddress();
}

void getMacAddress(uint8_t *macAddress) {
#if !defined(__EMSCRIPTEN__) && !defined(EEZ_PLATFORM_SIMULATOR_WIN32)
    ifreq ifr;
    if (queryInterface(SIOCGIFHWADDR, ifr)) {
        memcpy(macAddress, ifr.ifr_hwaddr.sa_data, 6);
        return;
    }
#endif

    memset(macAddress, 0, 6);
}

const char *getHostName() {
#if !defined(__EMSCRIPTEN__) && !defined(EEZ_PLATFORM_SIMULATOR_WIN32)
    static char hostName[ETHERNET_HOST_NAME_SIZE + 1];
    if (gethostname(hostName, sizeof(hostName)) == 0) {
        return hostName;
    }
#endif

    return psu::persist_conf::devConf.ethernetHostName;
}

void beginServer(uint16_t port) {
    g_scpiPort = port;

    ethernetMessageQueueObject obj;
    obj.type = QUEUE_MESSAGE_CREATE_TCP_SERVER;
	EEZ_MESSAGE_QUEUE_PUT(ethernet, obj, osWaitForever);
}

void endServer() {
    ethernetMessageQueueObject obj;
    obj.type = QUEUE_MESSAGE_DESTROY_TCP_SERVER;
	EEZ_MESSAGE_QUEUE_PUT(ethernet, obj, osWaitForever);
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

#if !defined(__EMSCRIPTEN__)
    inputBufferLength = 0;
#endif

#if defined(__EMSCRIPTEN__)
    doRelaseInputBuffer(inputBuffer);
#endif
}

void getScpiInputBuffer(char **buffer, uint32_t *length) {
	getInputBuffer(
		g_scpiInputBuffer, g_scpiInputBufferLength,
        buffer, length);
}

void releaseScpiInputBuffer() {
    releaseInputBuffer(
		g_scpiInputBuffer, g_scpiInputBufferLength
    );
}

int writeScpiBuffer(const char *buffer, uint32_t length) {

#if !defined(__EMSCRIPTEN__)
    int numWritten = write(g_scpiClientSocket, buffer, length);
    osDelay(1);
    return numWritten;
#endif

#if defined(__EMSCRIPTEN__)
    doWriteScpiBuffer(buffer, length);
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
    int numWritten = write(g_debuggerClientSocket, buffer, length);
    osDelay(1);
    return numWritten;
#endif

#if defined(__EMSCRIPTEN__)
    doWriteDebuggerBuffer(buffer, length);
    return length;
#endif
}

void disconnectClients() {

#if !defined(__EMSCRIPTEN__)
    stop(g_scpiClientSocket);
    stop(g_debuggerClientSocket);
#endif    
}

void pushEvent(int16_t eventId, const char *text) {
    if (!g_shutdownInProgress) {
        ethernetMessageQueueObject obj;
        obj.type = QUEUE_MESSAGE_PUSH_EVENT;
        obj.pushEvent.eventId = eventId;
        stringCopy(obj.pushEvent.text, sizeof(obj.pushEvent.text), text ? text : "");
		EEZ_MESSAGE_QUEUE_PUT(ethernet, obj, 0);
    }
}

} // namespace ethernet
} // namespace mcu
} // namespace eez

#else

namespace eez {
namespace mcu {
namespace ethernet {

void getDebuggerInputBuffer(char **buffer, uint32_t *length) {
    *buffer = nullptr;
    *length = 0;
}

void releaseDebuggerInputBuffer() {
}

int writeDebuggerBuffer(const char *buffer, uint32_t length) {
    return 0;
}

} // namespace ethernet
} // namespace mcu
} // namespace eez

#endif // OPTION_ETHERNET
