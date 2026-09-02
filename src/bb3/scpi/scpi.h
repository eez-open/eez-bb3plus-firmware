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

#include <scpi/scpi.h>

#include <bb3/scpi/params.h>
#include <bb3/scpi/regs.h>
#include <bb3/scpi/sequencing.h>

namespace eez {
/// SCPI commands.
namespace scpi {

extern bool g_messageAvailable;
extern bool g_stbQueryExecuted;

struct DebugLogCapture;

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
    // slot of the DIB module whose flow executes the input, -1 if none
    // ("slot" of the "scpi" records)
    int debugLogSlotIndex;
    // output and errors of the input executed with the debug log
    DebugLogCapture *debugLogCapture;
};

void init(scpi_t &scpi_context, scpi_user_context_t &scpi_user_context, scpi_interface_t *interface,
          char *input_buffer, size_t input_buffer_length, scpi_error_t *error_queue_data,
          int16_t error_queue_size, const char *debugLogSource);

void input(scpi_t &scpi_context, const char *str, size_t size);

// built-in SCPI commands (commands.h), terminated with SCPI_CMD_LIST_END
const scpi_command_t *getBuiltinCommands();

void emptyBuffer(scpi_t &context);
void onBufferOverrun(scpi_t &context);

void resultChoiceName(scpi_t *context, scpi_choice_def_t *choice, int tag);

void abortDownloading();

bool mmemUpload(const char *filePath, scpi_t *context, int *err);

struct OutputBufferWriter {
public:
    OutputBufferWriter(char *buffer, size_t maxBufferSize, size_t (*writeFunc)(const char *data, size_t len));

    size_t write(const char *data, size_t len);
    void flush();

private:
    char *m_buffer;
    size_t m_maxBufferSize;
    size_t (*m_writeFunc)(const char *data, size_t len);
    size_t m_bufferSize;
};

int printError(scpi_t *context, int_fast16_t err, OutputBufferWriter &outputBufferWriter);

void resetContext();
void generateError(int error);

} // namespace scpi
} // namespace eez
