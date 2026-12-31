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

#include <atomic>
#include <functional>
#include <mutex>
#include <vector>

#include <scpi/scpi.h>

#include <bb3/scpi/params.h>
#include <bb3/scpi/regs.h>
#include <bb3/scpi/sequencing.h>

namespace eez {
/// SCPI commands.
namespace scpi {

struct DebugLogCapture;
struct ScpiChannel;

/// The operations that the commands of a context started and that end later,
/// in another thread: the module syncs after the commands that the modules
/// apply on sync (e.g. OUTPut[:STATe]), see addPendingSyncs. *OPC, *OPC? and
/// *WAI wait for them; the other commands are done when they return.
struct PendingOperations {
    static const int MAX_SLOTS = 8;

    std::mutex mutex;
    // the slots with a sync that is not done yet and the sync request
    // (Module::syncRequestSeq) that has to be done (Module::syncDoneSeq)
    bool sync[MAX_SLOTS] = {};
    uint32_t syncSeq[MAX_SLOTS] = {};

    // *OPC: the Operation Complete bit of the ESR is set when they are done
    std::atomic<bool> opc{false};
};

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

    PendingOperations pendingOperations;
};

void init(scpi_t &scpi_context, scpi_user_context_t &scpi_user_context, scpi_interface_t *interface,
          char *input_buffer, size_t input_buffer_length, scpi_error_t *error_queue_data,
          int16_t error_queue_size, const char *debugLogSource);

void input(scpi_t &scpi_context, const char *str, size_t size);

// built-in SCPI commands (commands.h), terminated with SCPI_CMD_LIST_END
const scpi_command_t *getBuiltinCommands();

void emptyBuffer(scpi_t &context);
void onBufferOverrun(scpi_t &context);

// Writes the short form of the choice name of the tag as character response
// data (no quotes), e.g. IMMediate -> IMM. Empty if no choice has the tag, a
// query always has an answer.
void resultChoiceName(scpi_t *context, const scpi_choice_def_t *choice, int tag);

/// Sends the output of a remote interface context, writeContext is the one
/// given to the ScpiChannel.
typedef size_t (*ScpiWriteFunc)(void *writeContext, const char *data, size_t len);

/// Output of a remote interface context: it is passed on to the write
/// function of the interface by flush (libscpi calls it at the end of an
/// answer), or when the buffer is full. A line end in the data, e.g. of a text
/// file, doesn't matter.
struct OutputBufferWriter {
public:
    OutputBufferWriter(char *buffer, size_t maxBufferSize, ScpiWriteFunc writeFunc, void *writeContext);

    // returns the number of bytes accepted, all of them
    size_t write(const char *data, size_t len);
    void flush();

    // the write function wrote less than it was given (the client is gone):
    // the output is dropped until reset
    bool hasFailed() const {
        return m_failed;
    }
    // a new client: the output that was not sent and the failure are cleared
    void reset();

private:
    char *m_buffer;
    size_t m_maxBufferSize;
    ScpiWriteFunc m_writeFunc;
    void *m_writeContext;
    size_t m_bufferSize = 0;
    bool m_failed = false;
};

/// SCPI context of a remote interface: serial, ethernet, UART and the push
/// port connections. The interface gives the output buffer and the function
/// that sends the output, the channel implements the libscpi interface: the
/// output, the errors ("**ERROR ..." lines), SRQ and the other controls
/// ("**SRQ ...") and *RST.
struct ScpiChannel {
    ScpiChannel(scpi_t &context, const char *debugLogSource, char *outputBuffer, size_t outputBufferSize,
                ScpiWriteFunc writeFunc, void *writeContext = nullptr);

    // initializes the context
    void init();

    // initializes the context when a client connects (serial, ethernet), the
    // first client after a power up also gets the power on status (see
    // beginPowerOn)
    void connect();

    // the PON bit and the errors of the last power up, once after each power up
    void sendPowerOn();

    // the channels of one interface (the connections of the SCPI port): the status of a
    // power up goes to the first of them only
    void sharePowerOn(unsigned &powerOnCount) {
        m_powerOnCountOf = &powerOnCount;
    }

    // writes to the output of the context
    void write(const char *data, size_t len);
    void flush();

    // the output can't be sent any more, see OutputBufferWriter::hasFailed
    bool hasOutputFailed() const {
        return m_outputBufferWriter.hasFailed();
    }

    // the response of the current program message is not complete yet (it
    // ends with "\r\n"), for MAV (Message AVailable) in *STB?
    bool isResponsePending() const {
        return m_responsePending;
    }

private:
    scpi_t &m_context;
    const char *m_debugLogSource;
    OutputBufferWriter m_outputBufferWriter;
    bool m_responsePending = false;
    // the power up whose status the context got (see sendPowerOn)
    unsigned m_powerOnCount = 0;
    unsigned *m_powerOnCountOf = &m_powerOnCount;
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

// The output of the context can't be sent any more, its client is gone (see
// ScpiChannel::hasOutputFailed); false for a context without a channel.
bool hasOutputFailed(scpi_t *context);

// *RST: the selected channel, the current directory and the wait of *OPC of
// the remote interface contexts
void resetContext();

// Power on: the error queues of the remote interface contexts.
void clearErrorQueues();

// The pending operations (PendingOperations). addPendingSyncs: the sync just
// requested for the slots (modules::endSyncGroup) is a pending operation of
// the context.
void addPendingSyncs(scpi_t *context, const bool *slots);
// true if the pending operations of the context are done
bool arePendingOperationsDone(scpi_t *context);
// *OPC? and *WAI: waits until they are done (at most a few seconds, the sync
// of a module that doesn't answer ends with a timeout)
void waitForPendingOperations(scpi_t *context);
// *OPC: sets the Operation Complete bit of the ESR when they are done
void setOperationCompleteWhenDone(scpi_t *context);
// *CLS: the Operation Complete bit is not set any more
void cancelOperationComplete(scpi_t *context);
// the background thread: sets the Operation Complete bit of the contexts
// whose operations are done
void tickPendingOperations();

// *TST?: the errors generated between beginTestErrors and endTestErrors (the
// tests) are not pushed to the remote interface contexts, endTestErrors
// returns them for the context that sent *TST?
void beginTestErrors();
std::vector<QueuedError> endTestErrors();

// The errors of a channel (e.g. fault detected) have one code for all the
// channels. The channel is the device-dependent information of the error,
// after a semicolon in the description: -260,"Fault detected;(@101)".
bool isChannelError(int error);

// The channel of an error as one number, (slotIndex + 1) * 100 + channelIndex
// + 1 like in a channel list, 0 if none (slotIndex or channelIndex is -1).
int16_t toErrorChannel(int slotIndex, int channelIndex);

// Pushes the error to the context. A channel error (isChannelError) gets the
// channel (toErrorChannel) as the device-dependent information.
void pushError(scpi_t *context, int error, int16_t errorChannel = 0);
inline void pushError(scpi_t *context, int error, int slotIndex, int channelIndex) {
    pushError(context, error, toErrorChannel(slotIndex, channelIndex));
}

// Reports an error that happened outside of the command execution: it goes
// to the event queue and is pushed to the remote interface contexts at their
// next input. The channel as in pushError.
void generateError(int error, int16_t errorChannel = 0);
inline void generateError(int error, int slotIndex, int channelIndex) {
    generateError(error, toErrorChannel(slotIndex, channelIndex));
}

// BACKGROUND_MESSAGE_GENERATE_ERROR of generateError
void onGenerateErrorMessage(uint32_t param);

// The power on status of the remote interface contexts (serial, ethernet): the
// PON bit of the ESR and the errors generated between beginPowerOn and
// endPowerOn (the power up test). The contexts that are connected get them at
// endPowerOn, the others when a client connects (ScpiChannel::connect), each
// context once after a power up.
void beginPowerOn();
void endPowerOn();

} // namespace scpi
} // namespace eez
