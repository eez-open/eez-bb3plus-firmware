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

#include <eez/core/alloc.h>
#include <bb3/module/module.h>
#include <bb3/debug_log.h>

#include <eez/flow/flow.h>
#include <eez/flow/components.h>
#include <eez/flow/flow_defs_v3.h>
#include <eez/flow/expression.h>
#include <eez/flow/queue.h>
#include <eez/flow/debugger.h>
#include <eez/flow/hooks.h>

#include <bb3/firmware.h>
#include <bb3/datetime.h>
#include <bb3/scpi/scpi.h>

using namespace eez::gui;

namespace eez {
namespace flow {

////////////////////////////////////////////////////////////////////////////////

using namespace eez::scpi;

static char g_scpiData[SCPI_PARSER_INPUT_BUFFER_LENGTH + 1];
static size_t g_scpiDataLen;
static int_fast16_t g_lastError;

size_t SCPI_Write(scpi_t *context, const char *data, size_t len) {
    len = MIN(len, SCPI_PARSER_INPUT_BUFFER_LENGTH - g_scpiDataLen);
    if (len > 0) {
        memcpy(g_scpiData + g_scpiDataLen, data, len);
        g_scpiDataLen += len;
        g_scpiData[g_scpiDataLen] = 0;
    }
    return len;
}

scpi_result_t SCPI_Flush(scpi_t *context) {
    return SCPI_RES_OK;
}

int SCPI_Error(scpi_t *context, int_fast16_t err) {
    g_lastError = err;

    if (err != 0) {
        DebugLogError(debug_log::LEVEL_BASIC, "flow", "SCPI error %d,\"%s\"", (int16_t)err, SCPI_ErrorTranslate(err));

        if (err == SCPI_ERROR_INPUT_BUFFER_OVERRUN) {
            scpi::onBufferOverrun(*context);
        }
    }

    return 0;
}

scpi_result_t SCPI_Control(scpi_t *context, scpi_ctrl_name_t ctrl, scpi_reg_val_t val) {
    return SCPI_RES_OK;
}

scpi_result_t SCPI_Reset(scpi_t *context) {
    return eez::reset() ? SCPI_RES_OK : SCPI_RES_ERR;
}

static scpi_reg_val_t g_scpiUserRegs[SCPI_USER_REG_COUNT];
static scpi_user_context_t g_scpiUserContext = { g_scpiUserRegs };

static scpi_interface_t g_scpiInterface = {
    SCPI_Error, SCPI_Write, SCPI_Control, SCPI_Flush, SCPI_Reset,
};

static char g_scpiInputBuffer[SCPI_PARSER_INPUT_BUFFER_LENGTH];
static scpi_error_t g_errorQueueData[SCPI_PARSER_ERROR_QUEUE_SIZE + 1];

scpi_t g_scpiContext;

////////////////////////////////////////////////////////////////////////////////

// The output of the last command of the SCPI component: without the line end
// and, for a quoted string, without the quotes doubling ("" -> ").
bool getLatestScpiResult(const char **resultText, size_t *resultTextLen, int *err) {
	if (g_lastError != 0) {
		if (err) {
			*err = g_lastError;
		}
		return false;
	}

	if (g_scpiDataLen >= 2 && g_scpiData[g_scpiDataLen - 2] == '\r' && g_scpiData[g_scpiDataLen - 1] == '\n') {
		g_scpiDataLen -= 2;
		g_scpiData[g_scpiDataLen] = 0;
	}

	if (g_scpiDataLen >= 3 && g_scpiData[0] == '"' && g_scpiData[g_scpiDataLen - 1] == '"') {
		// replace "" with "
		size_t j = 1;
		size_t i;
		for (i = 1; i < g_scpiDataLen - 2; i++, j++) {
			g_scpiData[j] = g_scpiData[i];
			if (g_scpiData[i] == '"' && g_scpiData[i + 1] == '"') {
				i++;
			}
		}
		g_scpiData[j] = g_scpiData[i];
		g_scpiData[j + 1] = '"';
		g_scpiDataLen -= i - j;
	}

	*resultText = g_scpiData;
	*resultTextLen = g_scpiDataLen;
	return true;
}

////////////////////////////////////////////////////////////////////////////////

// When passed quoted string as '"str"' it will return unquoted string as 'str'.
// Returns false if passed value is not a valid string.
bool parseScpiString(const char *&textArg, size_t &textLenArg) {
	const char *text = textArg;
	size_t textLen = textLenArg;

	if (textLen < 2 || text[0] != '"' || text[textLen - 1] != '"') {
		return false;
	}

	text++;
	textLen -= 2;

	// make sure there is no single quote (") inside
	// scpi can return list of strings as "str1","str2","str3",...
	// and we don't want to recognize this as string
	for (size_t i = 0; i < textLen; i++) {
		if (text[i] == '"') {
			if (i == textLen - 1 || text[i + 1] != '"') {
				return false;
			}
			i++;
		}
	}

	textArg = text;
	textLenArg = textLen;
	return true;
}

////////////////////////////////////////////////////////////////////////////////

enum ScpiResultStatus {
    SCPI_RESULT_STATUS_NOT_READY = 0,
    SCPI_RESULT_STATUS_READY = 1,
    SCPI_RESULT_STATUS_QUEUED = 2
};

static const uint32_t TIMEOUT = 5;

// The command the SCPI thread executes for the flow. The GUI thread copies it
// here and sets g_scpiBusy (release), the SCPI thread executes it, writes the
// result (g_scpiData, g_lastError) and clears g_scpiBusy (release). The GUI
// thread reads the result after it sees g_scpiBusy cleared (acquire) and sends
// the next command only then, so the two threads never use these at the same
// time, even when the component that sent the command is freed meanwhile.
static char g_scpiCommand[256];
static int g_scpiCommandSlotIndex;
static std::atomic<bool> g_scpiBusy(false);

struct ScpiComponentExecutionState : public ComponenentExecutionState {
	uint8_t op;
	int instructionIndex;
	char commandOrQueryText[256];
	// slot of the module whose flow executes the component, -1 if none
	// (for the debug log)
	int slotIndex;

	// the component whose command the SCPI thread executes, nullptr if none
	// or if that component is gone
	static ScpiComponentExecutionState *g_waitingForScpiResult;

	ScpiComponentExecutionState() {
		instructionIndex = 0;
		commandOrQueryText[0] = 0;
		slotIndex = -1;
	}

	~ScpiComponentExecutionState() {
		if (g_waitingForScpiResult == this) {
			g_waitingForScpiResult = nullptr;
		}
	}

	bool waitForResult() {
		uint32_t time = millis();
		while (true) {
			if (!g_scpiBusy.load(std::memory_order_acquire)) {
				g_waitingForScpiResult = nullptr;
				return true;
			}
			if (millis() - time > TIMEOUT) {
				return false;
			}
			sleepMs(0);
		}
	}

	ScpiResultStatus scpi(FlowState *flowState, unsigned componentIndex, bool isQuery) {
		if (g_waitingForScpiResult == this) {
			return waitForResult() ? SCPI_RESULT_STATUS_READY : SCPI_RESULT_STATUS_NOT_READY;
		}

		// another component waits for its result, or the SCPI thread still
		// executes the command of a component that is gone
		if (g_waitingForScpiResult || g_scpiBusy.load(std::memory_order_acquire)) {
			return SCPI_RESULT_STATUS_NOT_READY;
		}

		if (isQuery) {
			logScpiQuery(flowState, componentIndex, commandOrQueryText);
		} else {
			logScpiCommand(flowState, componentIndex, commandOrQueryText);
		}

		stringCopy(g_scpiCommand, sizeof(g_scpiCommand), commandOrQueryText);
		g_scpiCommandSlotIndex = slotIndex;
		g_waitingForScpiResult = this;
		g_scpiBusy.store(true, std::memory_order_release);

		sendMessageToScpiThread(SCPI_MESSAGE_FLOW_EXECUTE);

		return waitForResult() ? SCPI_RESULT_STATUS_READY : SCPI_RESULT_STATUS_QUEUED;
	}
};

ScpiComponentExecutionState *ScpiComponentExecutionState::g_waitingForScpiResult;

////////////////////////////////////////////////////////////////////////////////

void scpiComponentInit() {
	static bool g_scpiComponentInitialized = false;
	if (g_scpiComponentInitialized) {
		return;
	}
	g_scpiComponentInitialized = true;

	eez::scpi::init(g_scpiContext, g_scpiUserContext, &g_scpiInterface, g_scpiInputBuffer, SCPI_PARSER_INPUT_BUFFER_LENGTH, g_errorQueueData, SCPI_PARSER_ERROR_QUEUE_SIZE + 1, "flow");

	ScpiComponentExecutionState::g_waitingForScpiResult = nullptr;
}

// SCPI thread: executes the command in g_scpiCommand.
void executeScpi() {
	if (!g_scpiBusy.load(std::memory_order_acquire)) {
		return;
	}

	g_scpiDataLen = 0;
	g_lastError = 0;

	// a command sent just before the flow stopped is not executed
	if (!isFlowStopped()) {
		g_scpiUserContext.debugLogSlotIndex = g_scpiCommandSlotIndex;
		input(g_scpiContext, g_scpiCommand, strlen(g_scpiCommand));
		input(g_scpiContext, "\r\n", 2);
		g_scpiUserContext.debugLogSlotIndex = -1;
	}

	g_scpiBusy.store(false, std::memory_order_release);
}

////////////////////////////////////////////////////////////////////////////////

struct ScpiActionComponent : public Component {
	uint8_t instructions[1];
};

void executeScpiComponent(FlowState *flowState, unsigned componentIndex) {
    auto component = (ScpiActionComponent *)flowState->flow->components[componentIndex];

	auto instructions = component->instructions;

	static const int SCPI_PART_STRING = 1;
	static const int SCPI_PART_EXPR = 2;
	static const int SCPI_PART_QUERY_WITH_ASSIGNMENT = 3;
	static const int SCPI_PART_QUERY = 4;
	static const int SCPI_PART_COMMAND = 5;
	static const int SCPI_PART_END = 6;

	auto scpiComponentExecutionState = (ScpiComponentExecutionState *)flowState->componenentExecutionStates[componentIndex];

	if (!scpiComponentExecutionState) {
		scpiComponentExecutionState = allocateComponentExecutionState<ScpiComponentExecutionState>(flowState, componentIndex);
		scpiComponentExecutionState->op = instructions[scpiComponentExecutionState->instructionIndex++];
		// Module::boot sets reserved of the module assets to the slot
		// index
		Assets *assets = flowState->assets;
		if (assets->external && assets->reserved < NUM_SLOTS) {
			scpiComponentExecutionState->slotIndex = assets->reserved;
		}
	}

	while (true) {
		if (scpiComponentExecutionState->op == SCPI_PART_STRING) {
			uint16_t sizeLowByte = instructions[scpiComponentExecutionState->instructionIndex++];
			uint16_t sizeHighByte = instructions[scpiComponentExecutionState->instructionIndex++];
			uint16_t stringLength = sizeLowByte | (sizeHighByte << 8);
			stringAppendStringLength(
				scpiComponentExecutionState->commandOrQueryText,
				sizeof(scpiComponentExecutionState->commandOrQueryText),
				(const char *)instructions + scpiComponentExecutionState->instructionIndex,
				(size_t)stringLength
			);
			scpiComponentExecutionState->instructionIndex += stringLength;
		} else if (scpiComponentExecutionState->op == SCPI_PART_EXPR) {
			Value value;
			int numInstructionBytes;
			if (!evalExpression(flowState, componentIndex, instructions + scpiComponentExecutionState->instructionIndex, value, FlowError::Plain("Failed to evaluate assignable expression in SCPI"), &numInstructionBytes)) {
				deallocateComponentExecutionState(flowState, componentIndex);

				return;
			}
			scpiComponentExecutionState->instructionIndex += numInstructionBytes;

			char valueStr[256];
			value.toText(valueStr, sizeof(valueStr));

			stringAppendString(
				scpiComponentExecutionState->commandOrQueryText,
				sizeof(scpiComponentExecutionState->commandOrQueryText),
				valueStr
			);
		} else if (scpiComponentExecutionState->op == SCPI_PART_QUERY_WITH_ASSIGNMENT) {
			auto scpiResultStatus = scpiComponentExecutionState->scpi(flowState, componentIndex, true);
			if (scpiResultStatus != SCPI_RESULT_STATUS_READY) {
				if (!addToQueue(flowState, componentIndex, -1, -1, -1, scpiResultStatus == SCPI_RESULT_STATUS_NOT_READY)) {
					throwError(flowState, componentIndex, "Execution queue is full\n");
				}
				return;
			}

			const char *resultText;
			size_t resultTextLen;
			int err = 0;
			if (!getLatestScpiResult(&resultText, &resultTextLen, &err)) {
				char errorMessage[300];
				snprintf(errorMessage, sizeof(errorMessage), "%s\n", SCPI_ErrorTranslate(err));

				throwError(flowState, componentIndex, errorMessage);

				deallocateComponentExecutionState(flowState, componentIndex);

				return;
			}

			logScpiQueryResult(flowState, componentIndex, resultText, resultTextLen);

			Value dstValue;
			int numInstructionBytes;
			if (!evalAssignableExpression(flowState, componentIndex, instructions + scpiComponentExecutionState->instructionIndex, dstValue, FlowError::Plain("Failed to evaluate assignable expression in SCPI"), &numInstructionBytes)) {
				deallocateComponentExecutionState(flowState, componentIndex);

				return;
			}
			scpiComponentExecutionState->instructionIndex += numInstructionBytes;

			scpiComponentExecutionState->commandOrQueryText[0] = 0;

			Value srcValue;
			if (parseScpiString(resultText, resultTextLen)) {
				srcValue = Value::makeStringRef(resultText, (int)resultTextLen, 0x09143fa4);
			} else {
				char *strEnd;
				long num = strtol(resultText, &strEnd, 10);
				if (strEnd == resultText + resultTextLen) {
					srcValue = Value((int)num, VALUE_TYPE_INT32);
				} else {
					float fnum = strtof(resultText, &strEnd);
					if (strEnd == resultText + resultTextLen) {
						srcValue = Value(fnum, VALUE_TYPE_FLOAT);
					} else {
						srcValue = Value::makeStringRef(resultText, (int)resultTextLen, 0x09143fa4);
					}
				}
			}

			assignValue(flowState, componentIndex, dstValue, srcValue);
		} else if (scpiComponentExecutionState->op == SCPI_PART_QUERY) {
			auto scpiResultStatus = scpiComponentExecutionState->scpi(flowState, componentIndex, true);
			if (scpiResultStatus != SCPI_RESULT_STATUS_READY) {
				if (!addToQueue(flowState, componentIndex, -1, -1, -1, scpiResultStatus == SCPI_RESULT_STATUS_NOT_READY)) {
					throwError(flowState, componentIndex, "Execution queue is full\n");
				}
				return;
			}

			const char *resultText;
			size_t resultTextLen;
			int err = 0;
			if (!getLatestScpiResult(&resultText, &resultTextLen, &err)) {
				char errorMessage[300];
				snprintf(errorMessage, sizeof(errorMessage), "%s\n", SCPI_ErrorTranslate(err));

				throwError(flowState, componentIndex, errorMessage);

				deallocateComponentExecutionState(flowState, componentIndex);

				return;
			}

			scpiComponentExecutionState->commandOrQueryText[0] = 0;
		} else if (scpiComponentExecutionState->op == SCPI_PART_COMMAND) {
			auto scpiResultStatus = scpiComponentExecutionState->scpi(flowState, componentIndex, false);
			if (scpiResultStatus != SCPI_RESULT_STATUS_READY) {
				if (!addToQueue(flowState, componentIndex, -1, -1, -1, scpiResultStatus == SCPI_RESULT_STATUS_NOT_READY)) {
					throwError(flowState, componentIndex, "Execution queue is full\n");
				}
				return;
			}

			const char *resultText;
			size_t resultTextLen;
			int err = 0;
			if (!getLatestScpiResult(&resultText, &resultTextLen, &err)) {
				char errorMessage[300];
				snprintf(errorMessage, sizeof(errorMessage), "%s\n", SCPI_ErrorTranslate(err));

				throwError(flowState, componentIndex, errorMessage);

				deallocateComponentExecutionState(flowState, componentIndex);

				return;
			}

			scpiComponentExecutionState->commandOrQueryText[0] = 0;
		} else if (scpiComponentExecutionState->op == SCPI_PART_END) {
			deallocateComponentExecutionState(flowState, componentIndex);

			propagateValueThroughSeqout(flowState, componentIndex);
			return;
		}

		scpiComponentExecutionState->op = instructions[scpiComponentExecutionState->instructionIndex++];
	}
}

} // namespace flow
} // namespace eez
