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
#include <string.h>

#include <mutex>
#include <string>
#include <vector>

#include <eez/core/os.h>
#include <eez/core/sound.h>
#include <bb3/system.h>
#include <bb3/module/module.h>
#include <bb3/debug_log.h>

#include <bb3/scpi/commands.h>
#include <bb3/scpi/registry.h>
#include <bb3/scpi/sequencing.h>

#include <bb3/firmware.h>
#include <bb3/datetime.h>
#include <bb3/event_queue.h>
#include <bb3/scpi/scpi.h>
#include <bb3/serial_scpi.h>
#include <bb3/ethernet_scpi.h>

namespace eez {
namespace scpi {

////////////////////////////////////////////////////////////////////////////////

// Debug commands defined here, not in the project (commands.h is generated
// from the project).
#define SCPI_COMMAND(P, C) scpi_result_t C(scpi_t *context);
SCPI_COMMANDS
#undef SCPI_COMMAND

#define SCPI_COMMAND(P, C) { P, C },
static const scpi_command_t scpi_commands[] = { SCPI_COMMANDS SCPI_CMD_LIST_END };

const scpi_command_t *getBuiltinCommands() {
    return scpi_commands;
}

////////////////////////////////////////////////////////////////////////////////

// after a buffer overrun the input is dropped until there is no input for
// this long
static const uint32_t BUFFER_OVERRUN_IDLE_TIME_MS = 500;

// CH1, or no channel if there is no power channel
static void setDefaultSelectedChannel(scpi_user_context_t &userContext) {
    if (CH_NUM > 0) {
        userContext.selectedChannels.numChannels = 1;
        userContext.selectedChannels.channels[0] = power_channels::getChannelAddress(0);
    } else {
        userContext.selectedChannels.numChannels = 0;
    }
}

void init(scpi_t &scpi_context, scpi_user_context_t &scpi_user_context, scpi_interface_t *interface,
          char *input_buffer, size_t input_buffer_length, scpi_error_t *error_queue_data,
          int16_t error_queue_size, const char *debugLogSource) {
    SCPI_Init(&scpi_context, scpi_commands, interface, scpi_units_def, IDN_MANUFACTURER, IDN_MODEL,
              getSerialNumber(), FIRMWARE_VERSION_STRING, input_buffer, input_buffer_length,
              error_queue_data, error_queue_size);

    setDefaultSelectedChannel(scpi_user_context);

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

    // a *RST of the modules the control thread posted (e.g. at power up)
    // runs first, it would undo the commands of this input
    modules::waitForPostedResets();

    scpi_user_context_t *userContext = (scpi_user_context_t *)context.user_context;
    if (userContext->isBufferOverrun) {
        uint32_t tickCountMs = millis();
        int32_t diff = tickCountMs - userContext->bufferOverrunTimeMs;
        if (diff > (int32_t)BUFFER_OVERRUN_IDLE_TIME_MS) {
            userContext->isBufferOverrun = false;
        } else {
            userContext->bufferOverrunTimeMs = tickCountMs;
            return;
        }
    }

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
    }
}

void resultChoiceName(scpi_t *context, const scpi_choice_def_t *choice, int tag) {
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

            // character response data, without quotes
            SCPI_ResultMnemonic(context, text);
            return;
        }
    }
    SCPI_ResultCharacters(context, "", 0);
}

////////////////////////////////////////////////////////////////////////////////

OutputBufferWriter::OutputBufferWriter(char *buffer, size_t maxBufferSize, ScpiWriteFunc writeFunc, void *writeContext)
    : m_buffer(buffer)
    , m_maxBufferSize(maxBufferSize)
    , m_writeFunc(writeFunc)
    , m_writeContext(writeContext)
{
}

size_t OutputBufferWriter::write(const char *data, size_t len) {
    const char *end = data + len;
    while (data < end) {
        // up to the end of the line or until the buffer is full
        size_t n = MIN((size_t)(end - data), m_maxBufferSize - m_bufferSize);
        const char *lineEnd = (const char *)memchr(data, '\n', n);
        if (lineEnd) {
            n = lineEnd - data + 1;
        }

        memcpy(m_buffer + m_bufferSize, data, n);
        m_bufferSize += n;
        data += n;

        bool isLineEnd = m_bufferSize >= 2 && m_buffer[m_bufferSize - 2] == '\r' && m_buffer[m_bufferSize - 1] == '\n';
        if (isLineEnd || m_bufferSize == m_maxBufferSize) {
            flush();
        }
    }

    return len;
}

void OutputBufferWriter::flush() {
    if (m_bufferSize > 0) {
        if (!m_failed && m_writeFunc(m_writeContext, m_buffer, m_bufferSize) < m_bufferSize) {
            m_failed = true;
        }
        m_bufferSize = 0;
    }
}

void OutputBufferWriter::reset() {
    m_bufferSize = 0;
    m_failed = false;
}

////////////////////////////////////////////////////////////////////////////////
// The libscpi interface of the remote interface contexts

static ScpiChannel *getChannel(scpi_t *context) {
    return ((scpi_user_context_t *)context->user_context)->channel;
}

static size_t channelWrite(scpi_t *context, const char *data, size_t len) {
    getChannel(context)->write(data, len);
    return len;
}

static scpi_result_t channelFlush(scpi_t *context) {
    getChannel(context)->flush();
    return SCPI_RES_OK;
}

// the device-dependent information of the error pushError pushes now, for the
// "**ERROR" line
static thread_local const char *g_pushedErrorInfo;

static int channelError(scpi_t *context, int_fast16_t err) {
    if (err != 0) {
        sound::playBeep();

        char description[256];
        if (g_pushedErrorInfo) {
            snprintf(description, sizeof(description), "%s;%s", SCPI_ErrorTranslate(err), g_pushedErrorInfo);
        } else {
            stringCopy(description, sizeof(description), SCPI_ErrorTranslate(err));
        }

        char text[512];
        char datetimeText[32] = { 0 };
        if (datetime::getDateTimeAsString(datetimeText, sizeof(datetimeText))) {
            snprintf(text, sizeof(text), "**ERROR [%s]: %d,\"%s\"\r\n", datetimeText, (int16_t)err, description);
        } else {
            snprintf(text, sizeof(text), "**ERROR: %d,\"%s\"\r\n", (int16_t)err, description);
        }
        getChannel(context)->write(text, strlen(text));

        if (err == SCPI_ERROR_INPUT_BUFFER_OVERRUN) {
            onBufferOverrun(*context);
        }
    }

    return 0;
}

static scpi_result_t channelControl(scpi_t *context, scpi_ctrl_name_t ctrl, scpi_reg_val_t val) {
    char text[64];
    if (ctrl == SCPI_CTRL_SRQ) {
        snprintf(text, sizeof(text), "**SRQ: 0x%X (%d)\r\n", (unsigned)val, (int)val);
    } else {
        snprintf(text, sizeof(text), "**CTRL %02x: 0x%X (%d)\r\n", (unsigned)ctrl, (unsigned)val, (int)val);
    }
    getChannel(context)->write(text, strlen(text));
    return SCPI_RES_OK;
}

static scpi_result_t channelReset(scpi_t *context) {
    return eez::reset() ? SCPI_RES_OK : SCPI_RES_ERR;
}

static scpi_interface_t g_channelInterface = {
    channelError, channelWrite, channelControl, channelFlush, channelReset,
};

ScpiChannel::ScpiChannel(scpi_t &context, const char *debugLogSource, char *outputBuffer, size_t outputBufferSize,
                         ScpiWriteFunc writeFunc, void *writeContext)
    : m_context(context)
    , m_debugLogSource(debugLogSource)
    , m_outputBufferWriter(outputBuffer, outputBufferSize, writeFunc, writeContext)
    , m_userRegisters()
    , m_userContext()
    , m_inputBuffer()
    , m_errorQueueData()
{
    m_userContext.registers = m_userRegisters;
    m_userContext.channel = this;
}

void ScpiChannel::init() {
    scpi::init(m_context, m_userContext, &g_channelInterface, m_inputBuffer, sizeof(m_inputBuffer), m_errorQueueData, SCPI_PARSER_ERROR_QUEUE_SIZE + 1, m_debugLogSource);
}

void ScpiChannel::connect() {
    init();
    m_outputBufferWriter.reset();
    sendPowerOn();
}

void ScpiChannel::write(const char *data, size_t len) {
    if (len > 0) {
        // libscpi ends the response of a program message with "\r\n", also
        // the "**ERROR" and "**SRQ" lines end with it
        m_responsePending = data[len - 1] != '\n';
        m_outputBufferWriter.write(data, len);
    }
}

void ScpiChannel::flush() {
    m_outputBufferWriter.flush();
}

////////////////////////////////////////////////////////////////////////////////

void forEachRemoteContext(const std::function<void(scpi_t *context)> &fn, bool connectedOnly) {
    if (serial::g_testResult == TEST_OK && (!connectedOnly || serial::isConnected())) {
        fn(&serial::g_scpiContext);
    }

    if (ethernet::g_testResult == TEST_OK) {
        ethernet::forEachContext(fn, connectedOnly);
    }
}

bool hasOutputFailed(scpi_t *context) {
    ScpiChannel *channel = getChannel(context);
    return channel && channel->hasOutputFailed();
}

void resetContext() {
    forEachRemoteContext([](scpi_t *context) {
        auto userContext = (scpi_user_context_t *)context->user_context;
        setDefaultSelectedChannel(*userContext);
        userContext->currentDirectory[0] = 0;
        // *RST ends the wait for the pending operations of *OPC
        userContext->pendingOperations.opc = false;
    });
}

void clearErrorQueues() {
    forEachRemoteContext([](scpi_t *context) {
        SCPI_ErrorClear(context);
    });
}

////////////////////////////////////////////////////////////////////////////////
// The power on status (beginPowerOn, endPowerOn)

static std::mutex g_powerOnMutex;
// the errors are kept between beginPowerOn and endPowerOn
static bool g_powerOnCollecting;
static std::vector<QueuedError> g_powerOnErrors;
// incremented at endPowerOn, ScpiChannel::m_powerOnCount is the last one the
// context got
static unsigned g_powerOnCount;

void beginPowerOn() {
    std::lock_guard<std::mutex> guard(g_powerOnMutex);
    g_powerOnCollecting = true;
    g_powerOnErrors.clear();
}

void endPowerOn() {
    {
        std::lock_guard<std::mutex> guard(g_powerOnMutex);
        g_powerOnCollecting = false;
        g_powerOnCount++;
    }

    forEachRemoteContext([](scpi_t *context) {
        ((scpi_user_context_t *)context->user_context)->channel->sendPowerOn();
    }, true);
}

// true if the error is kept for the power on status
static bool collectPowerOnError(int error, int16_t errorChannel) {
    std::lock_guard<std::mutex> guard(g_powerOnMutex);
    if (!g_powerOnCollecting) {
        return false;
    }
    // same limit as the error queue of the context
    if (g_powerOnErrors.size() < SCPI_PARSER_ERROR_QUEUE_SIZE) {
        g_powerOnErrors.push_back(QueuedError{ (int16_t)error, errorChannel });
    }
    return true;
}

// the errors of *TST? (beginTestErrors, endTestErrors)
static bool g_testErrorsCollecting;
static std::vector<QueuedError> g_testErrors;

void beginTestErrors() {
    std::lock_guard<std::mutex> guard(g_powerOnMutex);
    g_testErrorsCollecting = true;
    g_testErrors.clear();
}

std::vector<QueuedError> endTestErrors() {
    std::lock_guard<std::mutex> guard(g_powerOnMutex);
    g_testErrorsCollecting = false;
    std::vector<QueuedError> errors;
    errors.swap(g_testErrors);
    return errors;
}

// true if the error is kept for *TST?
static bool collectTestError(int error, int16_t errorChannel) {
    std::lock_guard<std::mutex> guard(g_powerOnMutex);
    if (!g_testErrorsCollecting) {
        return false;
    }
    if (g_testErrors.size() < SCPI_PARSER_ERROR_QUEUE_SIZE) {
        g_testErrors.push_back(QueuedError{ (int16_t)error, errorChannel });
    }
    return true;
}

void ScpiChannel::sendPowerOn() {
    std::vector<QueuedError> errors;
    {
        std::lock_guard<std::mutex> guard(g_powerOnMutex);
        if (*m_powerOnCountOf == g_powerOnCount) {
            return;
        }
        *m_powerOnCountOf = g_powerOnCount;
        errors = g_powerOnErrors;
    }

    // Power On (PON) bit of the ESR register
    SCPI_RegSetBits(&m_context, SCPI_REG_ESR, ESR_PON);

    // the context can be executing a command in another thread, the errors
    // are pushed at its next input
    for (auto &error : errors) {
        eez::scpi::queueError(&m_context, error.error, error.errorChannel);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Pending operations (*OPC, *OPC?, *WAI)

static_assert(NUM_SLOTS <= PendingOperations::MAX_SLOTS, "PendingOperations::MAX_SLOTS");

// how long *OPC? and *WAI wait at most (a sync that the module doesn't
// acknowledge ends with a timeout in the control thread before this)
static const uint32_t PENDING_OPERATIONS_TIMEOUT_MS = 5000;

static PendingOperations &getPendingOperations(scpi_t *context) {
    return ((scpi_user_context_t *)context->user_context)->pendingOperations;
}

void addPendingSyncs(scpi_t *context, const bool *slots) {
    PendingOperations &pending = getPendingOperations(context);
    std::lock_guard<std::mutex> guard(pending.mutex);
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        modules::Module *module = modules::getModule(slotIndex);
        if (slots[slotIndex] && module) {
            pending.sync[slotIndex] = true;
            pending.syncSeq[slotIndex] = module->syncRequestSeq;
        }
    }
}

bool arePendingOperationsDone(scpi_t *context) {
    PendingOperations &pending = getPendingOperations(context);
    std::lock_guard<std::mutex> guard(pending.mutex);
    bool done = true;
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (!pending.sync[slotIndex]) {
            continue;
        }
        modules::Module *module = modules::getModule(slotIndex);
        // no sync is sent to a module BB3+ can't talk to
        if (!module || !module->canTalk() || (int32_t)(module->syncDoneSeq - pending.syncSeq[slotIndex]) >= 0) {
            pending.sync[slotIndex] = false;
        } else {
            done = false;
        }
    }
    return done;
}

void waitForPendingOperations(scpi_t *context) {
    uint32_t startTime = millis();
    while (!arePendingOperationsDone(context) && millis() - startTime < PENDING_OPERATIONS_TIMEOUT_MS) {
        sleepMs(1);
    }
}

void setOperationCompleteWhenDone(scpi_t *context) {
    if (arePendingOperationsDone(context)) {
        SCPI_RegSetBits(context, SCPI_REG_ESR, ESR_OPC);
        return;
    }

    if (((scpi_user_context_t *)context->user_context)->channel) {
        // set by tickPendingOperations
        getPendingOperations(context).opc = true;
    } else {
        // the flow context is not in tickPendingOperations
        waitForPendingOperations(context);
        SCPI_RegSetBits(context, SCPI_REG_ESR, ESR_OPC);
    }
}

void cancelOperationComplete(scpi_t *context) {
    getPendingOperations(context).opc = false;
}

void tickPendingOperations() {
    forEachRemoteContext([](scpi_t *context) {
        PendingOperations &pending = getPendingOperations(context);
        if (pending.opc && arePendingOperationsDone(context)) {
            bool expected = true;
            if (pending.opc.compare_exchange_strong(expected, false)) {
                SCPI_RegSetBits(context, SCPI_REG_ESR, ESR_OPC);
            }
        }
    });
}

////////////////////////////////////////////////////////////////////////////////
// Errors

bool isChannelError(int error) {
    switch (error) {
    case SCPI_ERROR_FAULT_DETECTED:
    case SCPI_ERROR_OUTPUT_FAULT_DETECTED:
    case SCPI_ERROR_IOEXP_TEST_FAILED:
    case SCPI_ERROR_ADC_TEST_FAILED:
    case SCPI_ERROR_DAC_TEST_FAILED:
    case SCPI_ERROR_DOWN_PROGRAMMER_SWITCHED_OFF:
    case SCPI_ERROR_EXTERNAL_VOLTAGE_DETECTED:
    case SCPI_ERROR_CHANNEL_TEMP_SENSOR_TEST_FAILED:
    case SCPI_ERROR_MODULE_FAULT_DETECTED:
        return true;
    default:
        return false;
    }
}

int16_t toErrorChannel(int slotIndex, int channelIndex) {
    if (slotIndex < 0 || channelIndex < 0) {
        return 0;
    }
    return (int16_t)((slotIndex + 1) * 100 + channelIndex + 1);
}

// "(@101)" of a channel error, false if the error has no channel
static bool getErrorInfo(int error, int16_t errorChannel, char *info, size_t size) {
    if (errorChannel <= 0 || !isChannelError(error)) {
        return false;
    }
    snprintf(info, size, "(@%d)", (int)errorChannel);
    return true;
}

void pushError(scpi_t *context, int error, int16_t errorChannel) {
    char info[16];
    if (getErrorInfo(error, errorChannel, info, sizeof(info))) {
        g_pushedErrorInfo = info;
        SCPI_ErrorPushEx(context, (int16_t)error, info, 0);
        g_pushedErrorInfo = nullptr;
    } else {
        SCPI_ErrorPush(context, (int16_t)error);
    }
}

// in the parameter of BACKGROUND_MESSAGE_GENERATE_ERROR: the error code is in
// the low 16 bits, then the flag that the error is kept for the power on
// status or *TST?, then the channel (toErrorChannel)
static const uint32_t GENERATE_ERROR_COLLECTED = 1u << 16;
static const int GENERATE_ERROR_CHANNEL_SHIFT = 17;

static void doGenerateError(int16_t error, int16_t errorChannel, bool collected) {
    if (!collected) {
        // the contexts can be executing a command in another thread, the
        // error is pushed at once to an idle one, else at its next input
        forEachRemoteContext([error, errorChannel](scpi_t *context) {
            eez::scpi::queueError(context, error, errorChannel);
            eez::scpi::pushQueuedErrorsIfIdle(context);
        }, true);
    }

    char info[16];
    event_queue::pushEvent(error, getErrorInfo(error, errorChannel, info, sizeof(info)) ? info : nullptr);
}

void generateError(int error, int16_t errorChannel) {
    // kept for the power on status or *TST? before it goes to the background
    // thread: the power up and the test run in the control thread
    bool collected = collectPowerOnError(error, errorChannel) || collectTestError(error, errorChannel);

    if (g_isBooted && !isBackgroundThread()) {
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_GENERATE_ERROR,
            (uint16_t)(int16_t)error |
            (collected ? GENERATE_ERROR_COLLECTED : 0) |
            ((uint32_t)(uint16_t)errorChannel << GENERATE_ERROR_CHANNEL_SHIFT));
        return;
    }

    doGenerateError((int16_t)error, errorChannel, collected);
}

void onGenerateErrorMessage(uint32_t param) {
    doGenerateError(
        (int16_t)(param & 0xFFFF),
        (int16_t)(param >> GENERATE_ERROR_CHANNEL_SHIFT),
        (param & GENERATE_ERROR_COLLECTED) != 0
    );
}

} // namespace scpi
} // namespace eez
