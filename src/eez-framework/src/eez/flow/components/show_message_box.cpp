/*
 * eez-framework
 *
 * MIT License
 * Copyright 2024 Envox d.o.o.
 * Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
 * The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
 * THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */

#include <eez/conf-internal.h>

#if EEZ_OPTION_GUI

#include <eez/flow/flow.h>
#include <eez/flow/components.h>
#include <eez/flow/flow_defs_v3.h>
#include <eez/flow/expression.h>

#include <eez/gui/gui.h>

namespace eez {
namespace flow {

const uint8_t MESSAGE_BOX_TYPE_INFO = 1;
const uint8_t MESSAGE_BOX_TYPE_ERROR = 2;
const uint8_t MESSAGE_BOX_TYPE_QUESTION = 3;

struct ShowMessagePageActionComponent : public Component {
	uint8_t type;
};

// keeps the flow state alive while the message box is open
struct ShowMessagePageComponentExecutionState : public ComponenentExecutionState {
};

// The components waiting for the answer to the message box they opened: weak
// references, the flow state can be freed while the message box is open (its
// flow stopped), then the answer is ignored. Info and error messages share the
// toast page.
static ComponentRefStack<4> g_messageRefs;
static ComponentRefStack<4> g_questionRefs;

static void messageClosed() {
    auto ref = g_messageRefs.pop();
    auto flowState = ref.getFlowState();
    if (!flowState) {
        return;
    }

    deallocateComponentExecutionState(flowState, ref.componentIndex);

    propagateValueThroughSeqout(flowState, ref.componentIndex);
}

void infoMessageCallback() {
    messageClosed();
}

void errorMessageCallback(int userParam) {
    messageClosed();
}

void questionCallback(void *userParam, unsigned buttonIndex) {
    auto ref = g_questionRefs.pop();
    auto flowState = ref.getFlowState();
    if (!flowState) {
        return;
    }

    auto componentIndex = ref.componentIndex;

    deallocateComponentExecutionState(flowState, componentIndex);

    auto component = flowState->flow->components[componentIndex];

    if (buttonIndex < component->outputs.count - 1) {
        propagateValue(flowState, componentIndex, 1 + buttonIndex);
    }
}

void executeShowMessageBoxComponent(FlowState *flowState, unsigned componentIndex) {
	auto component = (ShowMessagePageActionComponent *)flowState->flow->components[componentIndex];

    Value messageValue;
    if (!evalProperty(flowState, componentIndex, defs_v3::SHOW_MESSAGE_BOX_ACTION_COMPONENT_PROPERTY_MESSAGE, messageValue, FlowError::Property("ShowMessageBox", "Message"))) {
        return;
    }

    allocateComponentExecutionState<ShowMessagePageComponentExecutionState>(flowState, componentIndex);

	if (component->type == MESSAGE_BOX_TYPE_INFO) {
        g_messageRefs.push(ComponentRef(flowState, componentIndex));
		getAppContextFromId(APP_CONTEXT_ID_DEVICE)->infoMessage(messageValue.getString(), infoMessageCallback, "Close");
	} else if (component->type == MESSAGE_BOX_TYPE_ERROR) {
        g_messageRefs.push(ComponentRef(flowState, componentIndex));
		getAppContextFromId(APP_CONTEXT_ID_DEVICE)->errorMessageWithAction(messageValue, errorMessageCallback, "Close", 0);
	} else if (component->type == MESSAGE_BOX_TYPE_QUESTION) {
        Value buttonsValue;
        if (!evalProperty(flowState, componentIndex, defs_v3::SHOW_MESSAGE_BOX_ACTION_COMPONENT_PROPERTY_BUTTONS, buttonsValue, FlowError::Property("ShowMessageBox", "Buttons"))) {
            return;
        }

        if (!buttonsValue.isArray()) {
            throwError(flowState, componentIndex, FlowError::Plain("Buttons in ShowMessageBox is not an array"));
            return;
        }

        auto buttonsArray = buttonsValue.getArray();
        for (uint32_t i = 0; i < buttonsArray->arraySize; i++) {
            if (!buttonsArray->values[i].isString()) {
                char errorMessage[256];
                snprintf(errorMessage, sizeof(errorMessage), "Element at index %d is not a string in Buttons array in ShowMessageBox", (int)i);
                throwError(flowState, componentIndex, FlowError::Plain(errorMessage));
                return;
            }
        }

        g_questionRefs.push(ComponentRef(flowState, componentIndex));
        getAppContextFromId(APP_CONTEXT_ID_DEVICE)->questionDialog(messageValue, buttonsValue, nullptr, questionCallback);
    }
}

} // namespace flow
} // namespace eez

#endif // EEZ_OPTION_GUI
