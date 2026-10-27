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

#include <string.h>

#include <eez/core/util.h>

#include <bb3/firmware.h>
#include <bb3/platform/platform.h>
#include <bb3/serial_scpi.h>

#include <bb3/gui/app_context.h>

#include <bb3/gui/document.h>

// The enum definitions of the BB3+ GUI and the data handlers of the pages that
// have no code of their own: the general pages (progress, messages, the page
// stack), the welcome page, the main page and the main menu. The data and
// action handlers of the other pages are next to their code (page_*.cpp,
// file_manager.cpp, module/module-gui.cpp, dlog/, function-generator/, ...).

namespace eez {
namespace gui {

// The enum definitions by ENUM_DEFINITION_... (data.h). Each table is next to
// the code of its page.
#define ENUM_DEFINITION(NAME) g_enumDefinition_##NAME,
const EnumItem *g_enumDefinitions[] = {
    ENUM_DEFINITIONS
};
#undef ENUM_DEFINITION

////////////////////////////////////////////////////////////////////////////////
// The pages

void data_set_page_dirty(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        SetPage *page = (SetPage *)getActivePage();
        if (page) {
            value = Value(page->getDirty());
        }
    }
}

void data_can_show_previous_page(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getPreviousPageId() != PAGE_ID_NONE;
    }
}

void data_is_single_page_on_stack(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getNumPagesOnStack() == 1 ? 1 : 0;
    }
}

void data_text_message(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getTextMessage();
    }
}

// the progress of updateProgressPage: the percentage, or the processed size
// when the total size is not known
void data_progress(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        Value progress = g_progress;
        if (progress.getType() == VALUE_TYPE_INT32) {
            static char text[16];
            snprintf(text, sizeof(text), "%d%%", progress.getInt());
            value = text;
        } else {
            value = progress;
        }
    }
}

// The progress bar of an operation without a known progress: a bar of 25 %
// that moves from the left end to the right end and back in a second, in steps
// of 40 ms.
void data_async_progress(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    static const uint32_t STEP_MS = 40;
    static const uint32_t PERIOD_MS = 1000;
    static const uint32_t BAR_PERCENT = 25;

    if (operation == DATA_OPERATION_GET) {
        auto x = ((millis() / STEP_MS) * STEP_MS - g_deviceAppContext.getAsyncInProgressStartTime()) % PERIOD_MS;
        if (x < PERIOD_MS / 2) {
            x = x * (100 - BAR_PERCENT) / (PERIOD_MS / 2);
        } else {
            x = (PERIOD_MS - x) * (100 - BAR_PERCENT) / (PERIOD_MS / 2);
        }
        value = MakeRangeValue(x, x + BAR_PERCENT);
    }
}

void data_alert_message_is_set(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_alertMessage.getString() != nullptr;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The welcome page

void data_master_info_with_fw_ver(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static char text[64];
        const char *revision = platform::getBoardRevision();
        snprintf(text, sizeof(text), "%s%s%s v%s", CPU_NAME, *revision ? " " : "", revision, FIRMWARE_VERSION_STRING);
        value = text;
    }
}

// the TestResult of the BB3+, the Select widget shows a child for each
void data_master_test_result(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)g_masterTestResult;
    }
}

void data_master_error_message(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_masterErrorMessage;
    }
}

void data_has_custom_bitmap(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = !!g_customLogo.pixels;
    }
}

void data_custom_bitmap(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET_BITMAP_IMAGE) {
        if (g_customLogo.pixels) {
            value = Value(&g_customLogo, VALUE_TYPE_POINTER);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// The main page and the main menu

void data_serial_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(serial::g_testResult);
    }
}

void data_serial_is_connected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(serial::isConnected());
    }
}

void data_sys_rl_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value(g_rlState);
    }
}

} // namespace gui
} // namespace eez
