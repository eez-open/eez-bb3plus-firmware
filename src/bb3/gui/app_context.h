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

#include <eez/gui/gui.h>
#include <eez/gui/thread.h>

#include <bb3/assets.h>

using namespace eez::gui;

#include <bb3/gui/data.h>
#include <bb3/gui/keypad.h>

namespace eez {

namespace gui {
void initHooks();
void onGuiQueueMessageHook(uint8_t type, int16_t param);

void triggerManually();


extern WidgetCursor g_focusCursor;
extern int16_t g_focusDataId;
extern Value g_focusEditValue;
bool isFocusChanged();
// The value shown while the field of dataId is edited: the edit value of the
// encoder, or the text on the numeric keypad. false if the field isn't edited.
bool getFocusedEditValue(const WidgetCursor &widgetCursor, int16_t dataId, Value &value);

void showErrorMessage(const Value &value);
// the error of a SCPI error code, "Ch<n>: <message>" for the error of a power
// channel
void scpiErrorMessage(int16_t err, int powerChannelIndex = -1);

bool isEncoderEnabledInActivePage();
// the encoder focus is on a list (it scrolls the list), not on a field
bool isFocusOnList();

void lockFrontPanel();
void unlockFrontPanel();
bool isFrontPanelLocked();

void showWelcomePage();
void showStandbyPage();
void showEnteringStandbyPage();
void showSavingPage();
void showShutdownPage();

void areYouSure(void (*yes_callback)());
void areYouSureWithMessage(const char *message, void (*yes_callback)(), void (*no_callback)() = 0, void (*cancel_callback)() = 0);

void showMainPage();
void goBack();
// The GUI of the running script is left for the main page by the front panel
// buttons, the script runs on in the background. Returns false, with a
// message, if the script doesn't allow it (SCRipt:BACKground).
bool hideScriptGui();

// the question of a page with unsaved changes that is closed
extern const char *g_discardMessage;

// The pages on the stack were opened from the main menu, which closes when a
// page is opened from it. Until the main page is the only page again.
bool isOpenedFromMainMenu();

// The sides of the main page in the page swipes (see app_context.cpp): the
// main menu is on one side, the settings of a slot are on the other.
enum PageSwipeSide {
    PAGE_SWIPE_SIDE_MAIN_MENU,
    PAGE_SWIPE_SIDE_SLOT_SETTINGS
};

// The screens move as with the swipe that brings the page of the side to the
// main page, in the present layout: it is also the swipe back from the page of
// the other side. For pages changed without a finger (the user switches),
// called right after they are changed.
void animatePageSwipeToward(PageSwipeSide side);

// Goes up in every frame in which the display is touched (in the simulator not
// the front panel around it) and with every turn or click of the encoder. The
// user switches are not counted.
uint32_t getUserInputCount();

extern Image g_customLogo;
void loadCustomLogo();

extern Value g_progress;

struct AsyncOperationInProgressParams {
    const char *message;
    void (*checkStatus)();
    uint32_t startTime;
};

struct TextInputParams {
    size_t m_minChars;
    size_t m_maxChars;
    const char *m_input;
    static void onSet(char *);
    static void onCancel();
};

struct NumberInputParams {
    NumericKeypadOptions m_options;
    float m_input;
    static void onSet(float value);
    static void onCancel();
};

struct IntegerInputParams {
    NumericKeypadOptions m_options;
    int32_t m_input;
    bool canceled;
    static void onSet(float value);
    static void onCancel();
};

struct MenuInputParams {
    MenuType m_type;
    const char **m_items;
    int m_input;
    static void onSet(int value);
};

struct SelectParams {
    const char **m_options;
    int m_defaultSelection;
    int m_input;
    static void enumDefinition(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value);
    static void onSelect(uint16_t value);
};

enum DialogActionResult {
    DIALOG_ACTION_RESULT_EXIT,
    DIALOG_ACTION_RESULT_TIMEOUT,
    DIALOG_ACTION_RESULT_SELECTED_ACTION
};

class DeviceAppContext : public AppContext {
    friend void eez::gui::onGuiQueueMessageHook(uint8_t type, int16_t param);

public:
    DeviceAppContext();

    void stateManagment() override;

    bool isFocusWidget(const WidgetCursor &widgetCursor) override;

    bool isBlinking(const WidgetCursor &widgetCursor, int16_t id) override;

    bool getFocusEditValue(const WidgetCursor &widgetCursor, int16_t id, Value &value) override;

    const char *getFocusIcon(const WidgetCursor &widgetCursor, const Style *&iconStyle) override;

    bool isWidgetActionEnabled(const WidgetCursor &widgetCursor) override;
    bool isTouchScrollEnabled(const WidgetCursor &widgetCursor) override;

    bool canPageSwipe(SwipeDirection direction, const WidgetCursor &foundWidget, int x, int y) override;
    bool onPageSwipe(SwipeDirection direction, int x, int y) override;
    void onPageSwipeFinished() override;
    void onPageSwipeCanceled() override;

    void showProgressPage(const char *message, void (*abortCallback)() = 0);
    void showProgressPageWithoutAbort(const char *message);
    bool updateProgressPage(size_t processedSoFar, size_t totalSize);
    void hideProgressPage();

    void showAsyncOperationInProgress(const char *message = nullptr, void (*checkStatus)() = nullptr);
    void hideAsyncOperationInProgress();
    uint32_t getAsyncInProgressStartTime();

    static const size_t MAX_TEXT_MESSAGE_LEN = 64;
    void setTextMessage(const char *message, unsigned int len);
    void clearTextMessage();
    const char *getTextMessage();

    const char *textInput(const char *label, size_t minChars, size_t maxChars, const char *value);
    float numberInput(const char *label, Unit unit, float min, float max, float value);
    bool integerInput(const char *label, int32_t min, int32_t max, int32_t &value);
    int menuInput(const char *label, MenuType menuType, const char **menuItems);
    int select(const char **options, int defaultSelection);

    bool dialogOpen(int *err);
    DialogActionResult dialogAction(uint32_t timeoutMs, const char *&selectedActionName);
    void dialogResetDataItemValues();
    void dialogSetDataItemValue(int16_t dataId, Value& value);
    void dialogSetDataItemValue(int16_t dataId, const char *str);
    void dialogClose();

    int getLongTouchActionHook(const WidgetCursor &widgetCursor) override;

    bool isExternalPageOnStack();
    // a page of the external assets is on the page stack
    bool isExternalPageOnStack(Assets *assets);
	void removeExternalPagesFromTheStack();
	// false if the first page of the stack is of the assets, it can't be
	// removed
	bool removeExternalPagesFromTheStack(Assets *externalAssets);
    int getExternalAssetsMainPageId() { return getExternalAssetsPageId(g_scriptExternalAssets, 1); }

protected:
    bool m_pushProgressPage;
    const char *m_progressMessage;
    bool m_progressWithoutAbort;
    void (*m_progressAbortCallback)();
    bool m_popProgressPage;

    char m_textMessage[MAX_TEXT_MESSAGE_LEN + 1];
    bool m_showTextMessage;
    bool m_clearTextMessage;

    const char *m_inputLabel;

    AsyncOperationInProgressParams m_asyncOperationInProgressParams;

    friend struct TextInputParams;
    TextInputParams m_textInputParams;
    
    friend struct NumberInputParams;
    NumberInputParams m_numberInputParams;
    
    friend struct IntegerInputParams;
    IntegerInputParams m_integerInputParams;

    friend struct MenuInputParams;
    MenuInputParams m_menuInputParams;

    friend struct SelectParams;
    SelectParams m_selectParams;

    // An input asked over SCPI: the SCPI thread waits for m_inputReady. The
    // page of the input while it is shown, PAGE_ID_NONE otherwise (GUI thread
    // only).
    std::atomic<bool> m_inputReady;
    int m_inputPageId;
    void inputShown(int pageId);
    void setInputReady();

    int getMainPageId() override;
    void onPageChanged(int previousPageId, int activePageId, bool activePageIsFromStack, bool previousPageIsStillOnStack) override;
    void onBeforePushPage(int pageId) override;
    void onBeforeShowPage(int pageId) override;
    bool isAutoRepeatAction(int action) override;
    void onPageTouch(const WidgetCursor &foundWidget, Event &touchEvent) override;
    bool testExecuteActionOnTouchDown(int action) override;
    bool canExecuteActionWhenTouchedOutsideOfActivePage(int pageId, int action) override;
    void pageRenderCustom(int i, WidgetCursor &widgetCursor) override;

private:
    // the steps of stateManagment
    void removeTextMessagePage();
    void showTextMessagePage();
    bool isTransitionalPageShown(int activePageId, uint32_t tickCount);
    void tickUserSwitches();
    bool tickDisplayState(int activePageId);
    bool tickWelcomePage(int activePageId);
    void tickDisplayOffPage(uint32_t tickCount);
    void tickSlotSettingsPage();
    void tickFocus();
    void tickInput();

    void doShowProgressPage();
    void doHideProgressPage();

    void doShowAsyncOperationInProgress();
    void doHideAsyncOperationInProgress();

    void doShowTextInput();
    void doShowNumberInput();
    void doShowIntegerInput();
    void doShowMenuInput();
    void doShowSelect();
};

extern DeviceAppContext g_deviceAppContext;

inline int getActivePageId() {
    return g_deviceAppContext.getActivePageId();
}

// The active page as of the last frame, from any thread (DEBUg:PAGE?): the
// page stack changes only in the GUI thread, which writes it once per frame.
int getLastActivePageId();

inline Page *getActivePage() {
    return g_deviceAppContext.getActivePage();
}

inline int getPreviousPageId() {
    return g_deviceAppContext.getPreviousPageId();
}

inline bool isPageOnStack(int pageId) {
    return g_deviceAppContext.isPageOnStack(pageId);
}

inline Page *getPage(int pageId) {
    return g_deviceAppContext.getPage(pageId);
}

inline int getNumPagesOnStack() {
    return g_deviceAppContext.getNumPagesOnStack();
}

inline void showPage(int pageId) {
    g_deviceAppContext.showPage(pageId);
}

inline void replacePage(int pageId, Page *page = nullptr) {
    g_deviceAppContext.replacePage(pageId, page);
}

inline void pushPage(int pageId, Page *page = nullptr) {
    g_deviceAppContext.pushPage(pageId, page);
}

// defined by the framework (eez/gui/gui.cpp)
void popPage();

inline void removePageFromStack(int pageId) {
    g_deviceAppContext.removePageFromStack(pageId);
}

inline void showProgressPage(const char *message, void (*abortCallback)() = 0) {
    g_deviceAppContext.showProgressPage(message, abortCallback);
}

inline void showProgressPageWithoutAbort(const char *message) {
    g_deviceAppContext.showProgressPageWithoutAbort(message);
}

inline bool updateProgressPage(size_t processedSoFar, size_t totalSize) {
    return g_deviceAppContext.updateProgressPage(processedSoFar, totalSize);
}

inline void hideProgressPage() {
    g_deviceAppContext.hideProgressPage();
}

// A list to select from (a popup), the items from enumDefinitionFunc: the
// label (DATA_OPERATION_GET_LABEL) and the value (DATA_OPERATION_GET_VALUE)
// of the item at widgetCursor.cursor, an undefined label after the last item.
// A field to select a value of has a Dropdown widget instead.
inline void pushSelectFromEnumPage(
    void(*enumDefinitionFunc)(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value),
    uint16_t currentValue,
    bool(*disabledCallback)(uint16_t value),
    void(*onSet)(uint16_t)
) {
	SelectFromEnumPage::pushSelectFromEnumPage(&g_deviceAppContext, enumDefinitionFunc, currentValue, disabledCallback, onSet);
}

inline void showAsyncOperationInProgress(const char *message = nullptr, void (*checkStatus)() = nullptr) {
    g_deviceAppContext.showAsyncOperationInProgress(message, checkStatus);
}

inline void hideAsyncOperationInProgress() {
    g_deviceAppContext.hideAsyncOperationInProgress();
}

inline void setTextMessage(const char *message, unsigned int len) {
	g_deviceAppContext.setTextMessage(message, len);
}

inline void clearTextMessage() {
    g_deviceAppContext.clearTextMessage();
}

inline const char *getTextMessage() {
    return g_deviceAppContext.getTextMessage();
}

enum {
    GUI_QUEUE_MESSAGE_FLOW_START = 100,
    GUI_QUEUE_MESSAGE_FLOW_STOP,

    GUI_QUEUE_MESSAGE_UNLOAD_SCRIPT_EXTERNAL_ASSETS,

    GUI_QUEUE_MESSAGE_TYPE_USER_PROFILES_PAGE_ASYNC_OPERATION_FINISHED,
    GUI_QUEUE_MESSAGE_TYPE_SHOW_TEXT_INPUT,
    GUI_QUEUE_MESSAGE_TYPE_SHOW_NUMBER_INPUT,
    GUI_QUEUE_MESSAGE_TYPE_SHOW_INTEGER_INPUT,
    GUI_QUEUE_MESSAGE_TYPE_SHOW_MENU_INPUT,
    GUI_QUEUE_MESSAGE_TYPE_SHOW_SELECT,
    GUI_QUEUE_MESSAGE_TYPE_DIALOG_OPEN,
    GUI_QUEUE_MESSAGE_TYPE_DIALOG_CLOSE,
    GUI_QUEUE_MESSAGE_TYPE_SHOW_ASYNC_OPERATION_IN_PROGRESS,
    GUI_QUEUE_MESSAGE_TYPE_HIDE_ASYNC_OPERATION_IN_PROGRESS,
    // param: the slot index, Module::resync (the system update starts a
    // module which had no firmware)
    GUI_QUEUE_MESSAGE_TYPE_MODULE_RESYNC,
    GUI_QUEUE_MESSAGE_TYPE_ASK_TO_INSTALL_UPDATE,
    GUI_QUEUE_MESSAGE_TYPE_OS_SETTINGS_FINISHED,
    // param: the index of the script, scripting::onScriptGuiMessage
    GUI_QUEUE_MESSAGE_SCRIPT_GUI
};

bool isExternalPageOnStack();

} // namespace gui
} // namespace eez
