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

#if defined(EEZ_PLATFORM_SIMULATOR_UNIX) && !defined(__EMSCRIPTEN__) && !defined(__APPLE__) || defined(EEZ_PLATFORM_CM5_RASPI)
#include <bsd/string.h>
#endif

#include <string>
#include <vector>

#include <eez/core/sound.h>
#include <bb3/system.h>
#include <bb3/debug_log.h>

#include <bb3/scpi/commands.h>
#include <bb3/scpi/registry.h>
#include <bb3/scpi/sequencing.h>

#include <bb3/firmware.h>
#include <bb3/datetime.h>
#include <bb3/event_queue.h>
#include <bb3/scpi/scpi.h>
#include <bb3/serial_scpi.h>
#if OPTION_ETHERNET
#include <bb3/ethernet_scpi.h>
#endif

namespace eez {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

// Debug commands defined here, not in the project (commands.h is generated
// from the project).
#define EXTRA_SCPI_COMMANDS \
    SCPI_COMMAND("DEBUg:MODule:FIELd", scpi_cmd_debugModuleField) \
    SCPI_COMMAND("DEBUg:MODule:FIELd?", scpi_cmd_debugModuleFieldQ) \
    SCPI_COMMAND("DEBUg:MODule:SAMPles?", scpi_cmd_debugModuleSamplesQ) \
    SCPI_COMMAND("DEBUg:MODule:RESYnc", scpi_cmd_debugModuleResync) \
    SCPI_COMMAND("DEBUg:LOG:LEVel", scpi_cmd_debugLogLevel) \
    SCPI_COMMAND("DEBUg:LOG:LEVel?", scpi_cmd_debugLogLevelQ)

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

void init(scpi_t &scpi_context, scpi_user_context_t &scpi_user_context, scpi_interface_t *interface,
          char *input_buffer, size_t input_buffer_length, scpi_error_t *error_queue_data,
          int16_t error_queue_size, const char *debugLogSource) {
    SCPI_Init(&scpi_context, scpi_commands, interface, scpi_units_def, IDN_MANUFACTURER, IDN_MODEL,
              getSerialNumber(), MCU_FIRMWARE, input_buffer, input_buffer_length,
              error_queue_data, error_queue_size);

    if (CH_NUM > 0) {
        scpi_user_context.selectedChannels.numChannels = 1;
        scpi_user_context.selectedChannels.channels[0] = power_channels::getChannelAddress(0);
    } else {
        scpi_user_context.selectedChannels.numChannels = 0;
    }

    scpi_user_context.currentDirectory[0] = 0;
    scpi_user_context.isBufferOverrun = false;
    scpi_user_context.bufferOverrunTimeMs = 0;

    scpi_user_context.debugLogSource = debugLogSource;
    scpi_user_context.debugLogSlotIndex = -1;
    scpi_user_context.debugLogCapture = nullptr;

    scpi_context.user_context = &scpi_user_context;

    // command table with built-in and module commands
    eez::scpi::registerContext(&scpi_context);

    emptyBuffer(scpi_context);
}

void emptyBuffer(scpi_t &context) {
    SCPI_Input(&context, 0, 0);
}

void onBufferOverrun(scpi_t &context) {
    emptyBuffer(context);
    scpi_user_context_t *userContext = (scpi_user_context_t *)context.user_context;
    userContext->isBufferOverrun = true;
    userContext->bufferOverrunTimeMs = millis();
}

////////////////////////////////////////////////////////////////////////////////
// SCPI commands in the debug log (debug_log::LEVEL_SCPI). While the input is
// executed the interface of the context is g_debugLogInterface, it captures
// the output and the errors and passes them to the interface of the context.

// longer command and output are truncated in the debug log
static const size_t DEBUG_LOG_MAX_TEXT_LENGTH = 1024;

struct DebugLogCapture {
    scpi_interface_t *interface;
    std::string output;
    size_t outputLength = 0;
    std::vector<int16_t> errors;
};

static DebugLogCapture *getDebugLogCapture(scpi_t *context) {
    return ((scpi_user_context_t *)context->user_context)->debugLogCapture;
}

static int debugLogError(scpi_t *context, int_fast16_t err) {
    DebugLogCapture *capture = getDebugLogCapture(context);
    if (err != 0) {
        capture->errors.push_back((int16_t)err);
    }
    return capture->interface->error ? capture->interface->error(context, err) : 0;
}

static size_t debugLogWrite(scpi_t *context, const char *data, size_t len) {
    DebugLogCapture *capture = getDebugLogCapture(context);
    if (capture->output.size() < DEBUG_LOG_MAX_TEXT_LENGTH) {
        capture->output.append(data, MIN(len, DEBUG_LOG_MAX_TEXT_LENGTH - capture->output.size()));
    }
    capture->outputLength += len;
    return capture->interface->write(context, data, len);
}

static scpi_result_t debugLogControl(scpi_t *context, scpi_ctrl_name_t ctrl, scpi_reg_val_t val) {
    DebugLogCapture *capture = getDebugLogCapture(context);
    return capture->interface->control ? capture->interface->control(context, ctrl, val) : SCPI_RES_OK;
}

static scpi_result_t debugLogFlush(scpi_t *context) {
    DebugLogCapture *capture = getDebugLogCapture(context);
    return capture->interface->flush ? capture->interface->flush(context) : SCPI_RES_OK;
}

static scpi_result_t debugLogReset(scpi_t *context) {
    DebugLogCapture *capture = getDebugLogCapture(context);
    return capture->interface->reset ? capture->interface->reset(context) : SCPI_RES_OK;
}

static scpi_interface_t g_debugLogInterface = {
    debugLogError, debugLogWrite, debugLogControl, debugLogFlush, debugLogReset,
};

static void trimLineEnd(const std::string &text, size_t &length) {
    while (length > 0 && (text[length - 1] == '\r' || text[length - 1] == '\n')) {
        length--;
    }
}

// SCPI_Input of one line (or the start of a line), with the debug log record
// of the command line if it was executed.
static int debugLogInputLine(scpi_t &context, const char *str, size_t size) {
    scpi_user_context_t *userContext = (scpi_user_context_t *)context.user_context;

    // the line could be started in the previous inputs, its start is in the
    // input buffer
    size_t bufferedLength = context.buffer.position;
    std::string cmd(context.buffer.data, MIN(bufferedLength, DEBUG_LOG_MAX_TEXT_LENGTH));
    cmd.append(str, MIN(size, DEBUG_LOG_MAX_TEXT_LENGTH - cmd.size()));

    DebugLogCapture capture;
    capture.interface = context.interface;
    userContext->debugLogCapture = &capture;
    context.interface = &g_debugLogInterface;

    uint64_t startTimeUs = debug_log::getTimeUs();
    int result = SCPI_Input(&context, str, (int)size);
    uint64_t durationUs = debug_log::getTimeUs() - startTimeUs;

    context.interface = capture.interface;
    userContext->debugLogCapture = nullptr;

    // if it is not executed the line waits in the input buffer for the rest
    size_t executedLength = bufferedLength + size - context.buffer.position;
    if (executedLength == 0 && capture.outputLength == 0 && capture.errors.empty()) {
        return result;
    }

    debug_log::Record record(debug_log::LEVEL_SCPI, "scpi");

    if (!capture.errors.empty()) {
        record.severity("error");
    }

    record.slot(userContext->debugLogSlotIndex);
    record.str("src", userContext->debugLogSource);

    size_t cmdLength = MIN(executedLength, cmd.size());
    trimLineEnd(cmd, cmdLength);
    record.str("cmd", cmd.data(), cmdLength);
    if (executedLength > cmd.size()) {
        record.num("cmdLength", executedLength);
    }

    if (capture.outputLength > 0) {
        size_t outLength = capture.output.size();
        trimLineEnd(capture.output, outLength);
        record.str("out", capture.output.data(), outLength);
        if (capture.outputLength > capture.output.size()) {
            record.num("outLength", capture.outputLength);
        }
    }

    if (!capture.errors.empty()) {
        std::string errors = "[";
        for (size_t i = 0; i < capture.errors.size(); i++) {
            if (i > 0) {
                errors += ',';
            }
            errors += std::to_string(capture.errors[i]);
        }
        errors += ']';
        record.json("errors", errors.c_str());
    }

    record.num("durationUs", durationUs);

    record.write();

    return result;
}

// SCPI_Input line by line, so each command line gets its own debug log
// record. Splitting the input doesn't change how it is executed, the parser
// executes the line when it finds its terminator.
static int debugLogInput(scpi_t &context, const char *str, size_t size) {
    if (size == 0) {
        return debugLogInputLine(context, "", 0);
    }

    int result = TRUE;
    while (size > 0) {
        const char *lineEnd = (const char *)memchr(str, '\n', size);
        size_t length = lineEnd ? lineEnd - str + 1 : size;
        result = debugLogInputLine(context, str, length);
        str += length;
        size -= length;
    }
    return result;
}

void input(scpi_t &context, const char *str, size_t size) {
    // wait for the previous input of this context to finish
    eez::scpi::ContextGuard contextGuard(&context);

    scpi_user_context_t *userContext = (scpi_user_context_t *)context.user_context;
    if (userContext->isBufferOverrun) {
        // wait for 500ms of idle input to declare buffer overrun finished
        uint32_t tickCountMs = millis();
        int32_t diff = tickCountMs - userContext->bufferOverrunTimeMs;
        if (diff > 500) {
            userContext->isBufferOverrun = false;
        } else {
            userContext->bufferOverrunTimeMs = tickCountMs;
            return;
        }
    }

    g_messageAvailable = false;
    g_stbQueryExecuted = false;

    // use the latest command table if module commands were changed
    eez::scpi::beginInput(&context);

    // errors generated since the last input (generateError)
    eez::scpi::pushQueuedErrors(&context);

    int result;
    if (DebugLogEnabled(debug_log::LEVEL_SCPI)) {
        result = debugLogInput(context, str, size);
    } else {
        result = SCPI_Input(&context, str, (int)size);
    }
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

////////////////////////////////////////////////////////////////////////////////

void resetContext(scpi_t *context) {
    auto userContext = (eez::scpi::scpi_user_context_t *)context->user_context;

    if (CH_NUM > 0) {
        userContext->selectedChannels.numChannels = 1;
        userContext->selectedChannels.channels[0] = power_channels::getChannelAddress(0);
    } else {
        userContext->selectedChannels.numChannels = 0;
    }

    userContext->currentDirectory[0] = 0;
    SCPI_ErrorClear(context);
}

void resetContext() {
    // SYST:ERR:COUN? 0
    if (serial::g_testResult == TEST_OK) {
        scpi::resetContext(&serial::g_scpiContext);
    }

#if OPTION_ETHERNET
    if (ethernet::g_testResult == TEST_OK) {
        scpi::resetContext(&ethernet::g_scpiContext);
    }
#endif
}

void generateError(int error) {
    if (g_isBooted && !isLowPriorityThread()) {
        sendMessageToLowPriorityThread(THREAD_MESSAGE_GENERATE_ERROR, error);
    } else {
        // the contexts can be executing a command in another thread, the
        // error is pushed at their next input
        if (serial::g_testResult == TEST_OK && serial::isConnected()) {
            eez::scpi::queueError(&serial::g_scpiContext, (int16_t)error);
        }

#if OPTION_ETHERNET
        if (ethernet::g_testResult == TEST_OK && ethernet::isConnected()) {
            eez::scpi::queueError(&ethernet::g_scpiContext, (int16_t)error);
        }
#endif

        event_queue::pushEvent(error);
    }
}

} // namespace scpi
} // namespace eez
