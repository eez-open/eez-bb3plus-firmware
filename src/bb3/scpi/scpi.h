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

#include <scpi/scpi.h>

#include <bb3/scpi/params.h>
#include <bb3/scpi/regs.h>
#include <bb3/scpi/sequencing.h>

namespace eez {
/// SCPI commands.
namespace scpi {

struct DebugLogCapture;
struct ScpiChannel;

/// SCPI parser context data of BB3+ (scpi_t::user_context).
struct scpi_user_context_t {
    scpi_reg_val_t *registers;
    ChannelList selectedChannels;
    char currentDirectory[MAX_PATH_LENGTH + 1];
    bool isBufferOverrun;
    uint32_t bufferOverrunTimeMs;

    // one input at a time, see bb3/scpi/sequencing.h
    eez::scpi::ContextLock contextLock;

    // name of the context in the debug log ("src" of the "scpi" records)
    const char *debugLogSource;
    // slot of the module whose flow executes the input, -1 if none
    // ("slot" of the "scpi" records)
    int debugLogSlotIndex;
    // output and errors of the input executed with the debug log
    DebugLogCapture *debugLogCapture;

    // the channel of a remote interface context, nullptr for the flow context
    ScpiChannel *channel;

    // set during an input: the context wrote some output, and *STB? was
    // executed (it clears MAV, so MAV is not set at the end of the input)
    bool messageAvailable;
    bool stbQueryExecuted;
};

void init(scpi_t &scpi_context, scpi_user_context_t &scpi_user_context, scpi_interface_t *interface,
          char *input_buffer, size_t input_buffer_length, scpi_error_t *error_queue_data,
          int16_t error_queue_size, const char *debugLogSource);

void input(scpi_t &scpi_context, const char *str, size_t size);

// built-in SCPI commands (commands.h), terminated with SCPI_CMD_LIST_END
const scpi_command_t *getBuiltinCommands();

void emptyBuffer(scpi_t &context);
void onBufferOverrun(scpi_t &context);

// Writes the short form of the choice name of the tag, e.g. IMMediate -> IMM.
void resultChoiceName(scpi_t *context, const scpi_choice_def_t *choice, int tag);

/// Output of a remote interface context: it is passed on to the write
/// function of the interface line by line (a line ends with "\r\n"), or when
/// the buffer is full.
struct OutputBufferWriter {
public:
    OutputBufferWriter(char *buffer, size_t maxBufferSize, size_t (*writeFunc)(const char *data, size_t len));

    // returns the number of bytes accepted, all of them
    size_t write(const char *data, size_t len);
    void flush();

private:
    char *m_buffer;
    size_t m_maxBufferSize;
    size_t (*m_writeFunc)(const char *data, size_t len);
    size_t m_bufferSize = 0;
};

/// SCPI context of a remote interface: serial, ethernet and UART. The
/// interface gives the output buffer and the function that sends the output,
/// the channel implements the libscpi interface: the output, the errors
/// ("**ERROR ..." lines), SRQ and the other controls ("**SRQ ...") and *RST.
struct ScpiChannel {
    ScpiChannel(scpi_t &context, const char *debugLogSource, char *outputBuffer, size_t outputBufferSize, size_t (*writeFunc)(const char *data, size_t len));

    // initializes the context, also when a client connects
    void init();

    // writes to the output of the context
    void write(const char *data, size_t len);
    void flush();

private:
    scpi_t &m_context;
    const char *m_debugLogSource;
    OutputBufferWriter m_outputBufferWriter;
    scpi_reg_val_t m_userRegisters[SCPI_USER_REG_COUNT];
    scpi_user_context_t m_userContext;
    char m_inputBuffer[SCPI_PARSER_INPUT_BUFFER_LENGTH];
    scpi_error_t m_errorQueueData[SCPI_PARSER_ERROR_QUEUE_SIZE + 1];
};

/// Calls fn for the contexts of the remote interfaces that are up: serial and
/// ethernet (connectedOnly: only if a client is connected). They get the
/// device status registers (regs.cpp) and the errors generated outside of
/// the commands (generateError). The UART and flow contexts don't, their
/// status registers and error queues have only what their own commands did.
void forEachRemoteContext(const std::function<void(scpi_t *context)> &fn, bool connectedOnly = false);

// *RST: the selected channel, the current directory and the error queue of
// the remote interface contexts
void resetContext();

// Reports an error that happened outside of the command execution: it goes
// to the event queue and is pushed to the remote interface contexts at their
// next input.
void generateError(int error);

////////////////////////////////////////////////////////////////////////////////
// File transfer (mmem.cpp), also used by the file manager and the dlog view

// The file as an arbitrary block result of the context.
bool mmemUpload(const char *filePath, scpi_t *context, int *err);
// Stops MMEMory:DOWNload and deletes the partly downloaded file.
void abortDownloading();

} // namespace scpi
} // namespace eez
