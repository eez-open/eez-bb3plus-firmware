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

#include <stdio.h>

#include <atomic>
#include <mutex>
#include <string>

#include <bb3/firmware.h>
#include <bb3/tasks.h>
#include <bb3/uart.h>

#include <bb3/debug_log.h>
#include <bb3/io_pins.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/platform/platform.h>
#include <bb3/scpi/scpi.h>

using namespace eez::scpi;

namespace eez {
namespace uart {

static void initScpi();

////////////////////////////////////////////////////////////////////////////////

static bool g_initialized = false;
static bool g_scpiInitialized;

////////////////////////////////////////////////////////////////////////////////

class CircularBuffer {
public:
	explicit CircularBuffer()
		: m_buffer(0), m_bufferSize(0)
	{
	}

	void setBuffer(uint8_t *buffer, size_t bufferSize)
	{
		m_buffer = buffer;
		m_bufferSize = bufferSize;
	}

	// the methods lock: put runs in the UART receive thread of the platform
	// (or the SCPI thread for SIMU:UART), the rest in the background thread

	void reset() {
		std::lock_guard<std::mutex> lock(m_mutex);
		m_head = m_tail;
		m_full = false;
	}

	bool isEmpty() const {
		std::lock_guard<std::mutex> lock(m_mutex);
		return !m_full && m_head == m_tail;
	}

	bool isFull() const {
		std::lock_guard<std::mutex> lock(m_mutex);
		return m_full;
	}

	size_t getSize() const {
		std::lock_guard<std::mutex> lock(m_mutex);
		if (m_full) {
			return m_bufferSize;
		}
		if(m_head >= m_tail) {
			return m_head - m_tail;
		}
		return m_bufferSize + m_head - m_tail;
	}

	void put(uint8_t item) {
		std::lock_guard<std::mutex> lock(m_mutex);
		m_buffer[m_head] = item;

		if (m_full) {
			m_tail = (m_tail + 1) % m_bufferSize;
		}

		m_head = (m_head + 1) % m_bufferSize;

		m_full = m_head == m_tail;
	}

	uint8_t get() {
		std::lock_guard<std::mutex> lock(m_mutex);
		if (!m_full && m_head == m_tail) {
			return 0;
		}

		uint8_t val = m_buffer[m_tail];
		m_full = false;
		m_tail = (m_tail + 1) % m_bufferSize;

		return val;
	}

private:
	mutable std::mutex m_mutex;
	uint8_t *m_buffer;
	size_t m_bufferSize;
	size_t m_head = 0;
	size_t m_tail = 0;
	bool m_full = false;
};

static const uint32_t INPUT_BUFFER_MEMORY_SIZE = 256 * 1024;
static uint8_t g_inputBufferMemory[INPUT_BUFFER_MEMORY_SIZE];
CircularBuffer g_inputBuffer;

////////////////////////////////////////////////////////////////////////////////

static const size_t OUTPUT_BUFFER_MAX_SIZE = 1024;
static char g_outputBuffer[OUTPUT_BUFFER_MAX_SIZE];

// the output of the SCPI mode; dropped if the transmit queue is full
static size_t uartWrite(void *writeContext, const char *data, size_t len) {
    if (g_initialized) {
        platform::uartTransmit((const uint8_t *)data, len);
    }
    return len;
}

static scpi_t g_scpiContext;
static ScpiChannel g_scpiChannel(g_scpiContext, "uart", g_outputBuffer, OUTPUT_BUFFER_MAX_SIZE, uartWrite);

// SCPI input is executed in the SCPI thread (onScpiInputAvailable)
static std::mutex g_scpiInputMutex;
static std::string g_scpiInput;
static std::atomic<bool> g_scpiInputPending(false);

////////////////////////////////////////////////////////////////////////////////

void init() {
    g_inputBuffer.setBuffer(g_inputBufferMemory, INPUT_BUFFER_MEMORY_SIZE);
}

void onScpiInputAvailable() {
	g_scpiInputPending = false;

	std::string scpiInput;
	{
		std::lock_guard<std::mutex> lock(g_scpiInputMutex);
		scpiInput.swap(g_scpiInput);
	}

	if (!scpiInput.empty()) {
		input(g_scpiContext, scpiInput.data(), scpiInput.size());
	}
}

void tick() {
	if (g_initialized) {
		if (io_pins::g_uartMode == UART_MODE_SCPI) {
			if (!g_inputBuffer.isEmpty()) {
				{
					std::lock_guard<std::mutex> lock(g_scpiInputMutex);
					while (!g_inputBuffer.isEmpty()) {
						g_scpiInput += (char)g_inputBuffer.get();
					}
				}
				if (!g_scpiInputPending.exchange(true)) {
					sendMessageToScpiThread(SCPI_MESSAGE_UART_INPUT_AVAILABLE);
				}
			}
		} else if (io_pins::g_uartMode == UART_MODE_BOOKMARK) {
			static char bookmarkText[dlog_file::MAX_BOOKMARK_TEXT_LEN];
			static unsigned bookmarkTextLen;

			while (!g_inputBuffer.isEmpty()) {
				auto ch = (char)g_inputBuffer.get();
				if (ch == '\r' || ch == '\n') {
					if (bookmarkTextLen > 0) {
						dlog_record::logBookmark(bookmarkText, bookmarkTextLen);
						bookmarkTextLen = 0;
					}
				} else {
					if (bookmarkTextLen < dlog_file::MAX_BOOKMARK_TEXT_LEN) {
						bookmarkText[bookmarkTextLen++] = ch;
					}
				}
			}
		}
	}
}

static bool open() {
    platform::UartFormat format;
    format.baudRate = io_pins::g_uartBaudRate;
    format.dataBits = (uint8_t)io_pins::g_uartDataBits;
    format.parity = (uint8_t)io_pins::g_uartParity;
    format.stopBits = (uint8_t)io_pins::g_uartStopBits;
    if (!platform::uartOpen(format)) {
        debug_log::report("error", "uart", -1, "UART: the pins DIN1 and DOUT1 can't be used");
        return false;
    }
    g_inputBuffer.reset();
    return true;
}

void refresh() {
    bool enabled = io_pins::g_ioPins[DIN1].function == io_pins::FUNCTION_UART;
    if (g_initialized && !enabled) {
        g_initialized = false;
        platform::uartClose();
    } else if (!g_initialized && enabled) {
        g_initialized = open();
    }

    if (g_initialized) {
    	initScpi();
    }
}

void reinit() {
	if (g_initialized) {
		g_initialized = open();
	}
}

void disable() {
    if (g_initialized) {
		g_initialized = false;
        platform::uartClose();
    }
}

void onReceived(const uint8_t *data, size_t size) {
	for (size_t i = 0; i < size; i++) {
		g_inputBuffer.put(data[i]);
	}
}

bool transmit(const uint8_t *data, size_t size, int *err) {
	if (!g_initialized || io_pins::g_uartMode != UART_MODE_BUFFER) {
		if (err) {
			*err = SCPI_ERROR_EXECUTION_ERROR;
		}
		return false;
	}

	// the transmit queue is full
	if (!platform::uartTransmit(data, size)) {
		if (err) {
			*err = SCPI_ERROR_OUT_OF_MEMORY_FOR_REQ_OP;
		}
		return false;
	}

	return true;
}

bool receive(uint8_t *data, uint16_t size, uint16_t &n, int *err) {
	if (!g_initialized || io_pins::g_uartMode != UART_MODE_BUFFER) {
		if (err) {
			*err = SCPI_ERROR_EXECUTION_ERROR;
		}
		return false;
	}

	for (n = 0; !g_inputBuffer.isEmpty() && n < size; n++) {
		data[n] = g_inputBuffer.get();
	}

	return true;
}

static void initScpi() {
    if (!g_scpiInitialized) {
        g_scpiChannel.init();
        g_scpiInitialized = true;
    }
}

} // uart
} // eez
