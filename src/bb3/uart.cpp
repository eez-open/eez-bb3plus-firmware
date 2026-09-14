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
#include <bb3/memory.h>
#include <bb3/tasks.h>
#include <bb3/uart.h>

#include <bb3/io_pins.h>
#include <bb3/dlog/dlog_record.h>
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

	// the methods lock: put runs in the SCPI thread (SIMU:UART), the rest in
	// the background thread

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

CircularBuffer g_inputBuffer;

////////////////////////////////////////////////////////////////////////////////

static const size_t OUTPUT_BUFFER_MAX_SIZE = 1024;
static char g_outputBuffer[OUTPUT_BUFFER_MAX_SIZE];

static size_t uartOutputBufferWriteFunc(const char *data, size_t len) {
	g_messageAvailable = true;
    return len;
}

static OutputBufferWriter g_outputBufferWriter(
    &g_outputBuffer[0], OUTPUT_BUFFER_MAX_SIZE, uartOutputBufferWriteFunc
);

////////////////////////////////////////////////////////////////////////////////

size_t SCPI_Write(scpi_t *context, const char *data, size_t len) {
    g_outputBufferWriter.write(data, len);
    return len;
}

scpi_result_t SCPI_Flush(scpi_t *context) {
    g_outputBufferWriter.flush();
    return SCPI_RES_OK;
}

int SCPI_Error(scpi_t *context, int_fast16_t err) {
    return printError(context, err, g_outputBufferWriter);
}

scpi_result_t SCPI_Control(scpi_t *context, scpi_ctrl_name_t ctrl, scpi_reg_val_t val) {
    if (g_initialized) {
        char errorOutputBuffer[256];
        if (SCPI_CTRL_SRQ == ctrl) {
            snprintf(errorOutputBuffer, sizeof(errorOutputBuffer), "**SRQ: 0x%X (%d)\r\n", val, val);
        } else {
            snprintf(errorOutputBuffer, sizeof(errorOutputBuffer), "**CTRL %02x: 0x%X (%d)\r\n", ctrl, val, val);
        }
        g_outputBufferWriter.write(errorOutputBuffer, strlen(errorOutputBuffer));
    }

    return SCPI_RES_OK;
}

scpi_result_t SCPI_Reset(scpi_t *context) {
	// if (g_initialized) {
    //     char errorOutputBuffer[256];
    //     stringCopy(errorOutputBuffer, sizeof(errorOutputBuffer), "**Reset\r\n");
    //     g_outputBufferWriter.write(errorOutputBuffer, strlen(errorOutputBuffer));
    // }

    return reset() ? SCPI_RES_OK : SCPI_RES_ERR;
}

////////////////////////////////////////////////////////////////////////////////

static scpi_reg_val_t g_scpiUserRegs[SCPI_USER_REG_COUNT];
static scpi_user_context_t g_scpiUserContext = { g_scpiUserRegs };

static scpi_interface_t g_scpiInterface = {
    SCPI_Error, SCPI_Write, SCPI_Control, SCPI_Flush, SCPI_Reset,
};

static char g_scpiInputBuffer[SCPI_PARSER_INPUT_BUFFER_LENGTH];
static scpi_error_t g_errorQueueData[SCPI_PARSER_ERROR_QUEUE_SIZE + 1];

scpi_t g_scpiContext;

// SCPI input is executed in the SCPI thread (onScpiInputAvailable)
static std::mutex g_scpiInputMutex;
static std::string g_scpiInput;
static std::atomic<bool> g_scpiInputPending(false);

////////////////////////////////////////////////////////////////////////////////

void init() {
    g_inputBuffer.setBuffer(UART_BUFFER_MEMORY, UART_BUFFER_MEMORY_SIZE);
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

void refresh() {
    if (g_initialized) {
        if (io_pins::g_ioPins[DIN1].function != io_pins::FUNCTION_UART) {
            g_initialized = false;
        }
    } else {
        if (io_pins::g_ioPins[DIN1].function == io_pins::FUNCTION_UART) {
            g_inputBuffer.reset();
            g_initialized = true;
        }
    }

    if (g_initialized) {
    	initScpi();
    }
}

void reinit() {
	if (g_initialized) {
		g_inputBuffer.reset();
	}
}

void disable() {
    if (g_initialized) {
		g_initialized = false;
    }
}

// BB3+ has no UART driver yet
bool transmit(uint8_t *data, uint16_t size, uint32_t timeout, int *err) {
	if (err) {
		*err = !g_initialized || io_pins::g_uartMode != UART_MODE_BUFFER ? SCPI_ERROR_EXECUTION_ERROR : SCPI_ERROR_HARDWARE_MISSING;
	}
	return false;
}

bool receive(uint8_t *data, uint16_t size, uint16_t &n, int *err) {
#if !defined(EEZ_PLATFORM_SIMULATOR)
	// no UART driver on CM5 yet, only the simulator fills the input (SIMU:UART)
	if (err) {
		*err = SCPI_ERROR_HARDWARE_MISSING;
	}
	return false;
#endif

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
        init(g_scpiContext, g_scpiUserContext, &g_scpiInterface, g_scpiInputBuffer, SCPI_PARSER_INPUT_BUFFER_LENGTH, g_errorQueueData, SCPI_PARSER_ERROR_QUEUE_SIZE + 1, "uart");
        g_scpiInitialized = true;
    }
}

#ifdef EEZ_PLATFORM_SIMULATOR
void simulatorPut(const char *text, size_t textLen) {
	for (size_t i = 0; i < textLen; i++) {
		g_inputBuffer.put(text[i]);
	}
}
#endif

} // uart
} // eez
