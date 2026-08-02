/* / mcu / sound.h
 * EEZ Modular Firmware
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

#include <stdio.h>

#if defined(EEZ_PLATFORM_SIMULATOR_UNIX) && !defined(__EMSCRIPTEN__) || defined(EEZ_PLATFORM_CM5_RASPI)
#include <bsd/string.h>
#endif

#include <eez/core/sound.h>
#include <bb3/system.h>

#include <bb3/scpi/commands.h>
#include <bb3/scpi/registry.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/datetime.h>
#include <bb3/psu/scpi/psu.h>
#include <bb3/psu/serial_psu.h>

namespace eez {
namespace psu {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

// Debug commands defined here, not in the project (commands.h is generated
// from the project).
#define EXTRA_SCPI_COMMANDS \
    SCPI_COMMAND("DEBUg:DIB:FIELd", scpi_cmd_debugDibField) \
    SCPI_COMMAND("DEBUg:DIB:FIELd?", scpi_cmd_debugDibFieldQ) \
    SCPI_COMMAND("DEBUg:DIB:SAMPles?", scpi_cmd_debugDibSamplesQ)

#define SCPI_COMMAND(P, C) scpi_result_t C(scpi_t *context);
SCPI_COMMANDS
EXTRA_SCPI_COMMANDS
#undef SCPI_COMMAND

#define SCPI_COMMAND(P, C) { P, C },
static const scpi_command_t scpi_commands[] = { SCPI_COMMANDS EXTRA_SCPI_COMMANDS SCPI_CMD_LIST_END };

const scpi_command_t *getBuiltinCommands() {
    return scpi_commands;
}

////////////////////////////////////////////////////////////////////////////////

bool g_messageAvailable = false;
bool g_stbQueryExecuted = false;

////////////////////////////////////////////////////////////////////////////////

void init(scpi_t &scpi_context, scpi_psu_t &scpi_psu_context, scpi_interface_t *interface,
          char *input_buffer, size_t input_buffer_length, scpi_error_t *error_queue_data,
          int16_t error_queue_size) {
    SCPI_Init(&scpi_context, scpi_commands, interface, scpi_units_def, IDN_MANUFACTURER, IDN_MODEL,
              getSerialNumber(), MCU_FIRMWARE, input_buffer, input_buffer_length,
              error_queue_data, error_queue_size);

    if (CH_NUM > 0) {
        scpi_psu_context.selectedChannels.numChannels = 1;
        scpi_psu_context.selectedChannels.channels[0] = power_channels::getChannelAddress(0);
    } else {
        scpi_psu_context.selectedChannels.numChannels = 0;
    }

    scpi_psu_context.currentDirectory[0] = 0;
    scpi_psu_context.isBufferOverrun = false;
    scpi_psu_context.bufferOverrunTimeMs = 0;

    scpi_context.user_context = &scpi_psu_context;

    // command table with built-in and DIB module commands
    eez::scpi::registerContext(&scpi_context);

    emptyBuffer(scpi_context);
}

void emptyBuffer(scpi_t &context) {
    SCPI_Input(&context, 0, 0);
}

void onBufferOverrun(scpi_t &context) {
    emptyBuffer(context);
    scpi_psu_t *psu_context = (scpi_psu_t *)context.user_context;
    psu_context->isBufferOverrun = true;
    psu_context->bufferOverrunTimeMs = millis();
}

void input(scpi_t &context, const char *str, size_t size) {
    // wait for the previous input of this context to finish
    eez::scpi::ContextGuard contextGuard(&context);

    scpi_psu_t *psu_context = (scpi_psu_t *)context.user_context;
    if (psu_context->isBufferOverrun) {
        // wait for 500ms of idle input to declare buffer overrun finished
        uint32_t tickCountMs = millis();
        int32_t diff = tickCountMs - psu_context->bufferOverrunTimeMs;
        if (diff > 500) {
            psu_context->isBufferOverrun = false;
        } else {
            psu_context->bufferOverrunTimeMs = tickCountMs;
            return;
        }
    }

    g_messageAvailable = false;
    g_stbQueryExecuted = false;

    // use the latest command table if DIB module commands were changed
    eez::scpi::beginInput(&context);

    // errors generated since the last input (generateError)
    eez::scpi::pushQueuedErrors(&context);

    int result = SCPI_Input(&context, str, (int)size);
    if (result == -1) {
        onBufferOverrun(context);
    } else {
        if (g_messageAvailable && !g_stbQueryExecuted) {
            // set MAV (Message AVailable) bit
            SCPI_RegSet(&context, SCPI_REG_STB, SCPI_RegGet(&context, SCPI_REG_STB) | STB_MAV);
        }
    }
}

int printError(scpi_t *context, int_fast16_t err, OutputBufferWriter &outputBufferWriter) {
    if (err != 0) {
        sound::playBeep();

        char errorOutputBuffer[512];

        outputBufferWriter.write("**ERROR", strlen("**ERROR"));

        char datetime_buffer[32] = { 0 };
        if (datetime::getDateTimeAsString(datetime_buffer)) {
            snprintf(errorOutputBuffer, sizeof(errorOutputBuffer),  " [%s]", datetime_buffer);
            outputBufferWriter.write(errorOutputBuffer, strlen(errorOutputBuffer));
        }

        snprintf(errorOutputBuffer, sizeof(errorOutputBuffer), ": %d,\"%s\"\r\n", (int16_t)err, SCPI_ErrorTranslate(err));
        outputBufferWriter.write(errorOutputBuffer, strlen(errorOutputBuffer));

        if (err == SCPI_ERROR_INPUT_BUFFER_OVERRUN) {
            scpi::onBufferOverrun(*context);
        }
    }

    return 0;
}

void resultChoiceName(scpi_t *context, scpi_choice_def_t *choice, int tag) {
    for (; choice->name; ++choice) {
        if (choice->tag == tag) {
            char text[64];

            // copy choice name while upper case letter or digit, examples: IMMediate -> IMM, PIN1
            // -> PIN1
            const char *src = choice->name;
            char *dst = text;
            while (*src && (isUperCaseLetter(*src) || isDigit(*src))) {
                *dst++ = *src++;
            }
            *dst = 0;

            SCPI_ResultText(context, text);
            break;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

OutputBufferWriter::OutputBufferWriter(char *buffer, size_t maxBufferSize, size_t(*writeFunc)(const char *data, size_t len))
    : m_buffer(buffer)
    , m_maxBufferSize(maxBufferSize)
    , m_writeFunc(writeFunc)
{
}

#if defined(__EMSCRIPTEN__)
char *strnstr(const char *haystack, const char *needle, size_t len) {
    size_t needle_len = strnlen(needle, len);

    if (needle_len == 0) {
        return (char *)haystack;
    }

    for (int i = 0; i <= (int)(len - needle_len); i++) {
        if (haystack[0] == needle[0] && strncmp(haystack, needle, needle_len) == 0) {
            return (char *)haystack;
        }
        haystack++;
    }

    return NULL;
}
#endif

size_t OutputBufferWriter::write(const char *data, size_t len) {
	if (len == 0) {
		return len;
	}

    g_messageAvailable = true;

    const char *restData = nullptr;
    size_t restLen = 0;

    if (m_bufferSize > 0 && m_buffer[m_bufferSize - 1] == '\r' && data[0] == '\n') {
    	restData = data + 1;
        restLen = len - 1;
        len = 1;
    } else {
        const char *endOfLine = strnstr(data, "\r\n", len);
        if (endOfLine) {
            restData = endOfLine + 2;
            size_t n = restData - data;
            restLen = len - n;
            len = n;
        }
    }

    if (m_bufferSize + len < m_maxBufferSize) {
        memcpy(m_buffer + m_bufferSize, data, len);
        m_bufferSize += len;
        len = 0;
    } else {
        int n = (int)(m_maxBufferSize - m_bufferSize);
        memcpy(m_buffer + m_bufferSize, data, n);
        m_bufferSize += n;
        data += n;
        len -= n;
    }

    if ((m_bufferSize >= 2 && m_buffer[m_bufferSize - 2] == '\r' && m_buffer[m_bufferSize - 1] == '\n') || m_bufferSize == m_maxBufferSize) {
        flush();
    }

    if (len > 0) {
        write(data, len);
    }

    if (restLen > 0) {
        write(restData, restLen);
    }

    return len;
}

void OutputBufferWriter::flush() {
    if (m_bufferSize > 0) {
        m_writeFunc(m_buffer, m_bufferSize);
        m_bufferSize = 0;
    }
}

} // namespace scpi
} // namespace psu
} // namespace eez
