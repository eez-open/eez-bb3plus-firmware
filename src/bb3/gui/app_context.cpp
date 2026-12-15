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

#include <assert.h>

#include <atomic>

#include <eez/core/sound.h>

#include <bb3/module/module.h>
#include <bb3/module/module-gui.h>
#include <bb3/assets.h>
#include <bb3/debug_log.h>
#include <bb3/firmware.h>
#include <bb3/system.h>
#include <bb3/hmi.h>
#include <bb3/keyboard.h>
#include <bb3/scripting/scripting.h>
#include <bb3/scripting/flow.h>
#include <bb3/scripting/script_gui.h>

#include <eez/flow/date.h>

#include <bb3/platform/encoder.h>
#include <bb3/platform/platform.h>

#include <bb3/scpi/regs.h>

#include <bb3/devices.h>
#include <bb3/event_queue.h>
#include <bb3/temperature.h>
#include <bb3/trigger.h>
#include <bb3/dlog/dlog_view.h>
#include <bb3/dlog/dlog_record.h>
#include <bb3/storage/storage.h>
#include <bb3/os_settings/os_settings.h>
#include <bb3/system_update/system_update.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/animations.h>
#include <bb3/gui/edit_mode.h>
#include <bb3/gui/keypad.h>
#include <bb3/gui/page_event_queue.h>
#include <bb3/gui/page_sys_settings.h>
#include <bb3/gui/page_user_profiles.h>
#include <bb3/calibration/channel_calibration.h>
#include <bb3/gui/password.h>
#include <bb3/gui/file_manager.h>
#include <eez/gui/touch.h>
#include <eez/gui/touch_calibration.h>
#include <eez/gui/scrolling.h>
#include <eez/gui/widgets/input.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/push/display_stream.h>
#include <bb3/gui/remote_input.h>
#include <bb3/labels-and-colors/labels-and-colors-gui.h>
#include <bb3/tracking/tracking-gui.h>

#include <bb3/gui/display-hooks.h>

#include <bb3/function-generator/function_generator.h>

#include <bb3/platform/button.h>

#if defined(EEZ_PLATFORM_SIMULATOR)
#include <bb3/platform/simulator/front_panel.h>
#endif

#include <bb3/libs/image/image.h>

#include <bb3/gui/document.h>

#include <bb3/sysmcu.h>

#if defined(EEZ_PLATFORM_CM5_RASPI)
#include <cm5/touch.h>
#endif

#define CONF_GUI_ENTERING_STANDBY_PAGE_TIMEOUT_MS 2000
#define CONF_GUI_STANDBY_PAGE_TIMEOUT_MS 4000
#define CONF_GUI_DISPLAY_OFF_PAGE_TIMEOUT_MS 2000
#define CONF_GUI_WELCOME_PAGE_TIMEOUT_MS 1200

using namespace eez::gui;

////////////////////////////////////////////////////////////////////////////////

namespace eez {
namespace gui {

DeviceAppContext g_deviceAppContext;

// the user switches on the LCD board (platform::g_userSwitchPressed) and of a
// remote GUI (remote_input)
static const int NUM_USER_SWITCHES = 4;
static platform::Button g_userSwitches[NUM_USER_SWITCHES];

Value g_progress;

static WidgetCursor g_externalActionWidgetCursor;
static int16_t g_externalActionId = ACTION_ID_NONE;
static const size_t MAX_NUM_EXTERNAL_DATA_ITEM_VALUES = 20;
static struct {
    Value value;
    char text[128 + 1];
    int textIndex;
} g_externalDataItemValues[MAX_NUM_EXTERNAL_DATA_ITEM_VALUES];

bool g_setFocusCursor = false;
WidgetCursor g_focusCursorToSet;
int16_t g_focusDataIdToSet;

// The focus a list got because the page has no field: the encoder scrolls it,
// but it isn't shown (isFocusWidget) until the encoder press moves the focus to
// another widget.
static bool g_focusHidden;

void onEncoder(int counter, bool clicked);

static void moveToNextFocusCursor(bool byPress);

// the user moved the focus to a value: tickFocus shows the toast of its encoder
// step
static bool g_showEncoderStep;
static void scrollFocusIntoView();
static void testIsEncoderEnabledInActivePage();

////////////////////////////////////////////////////////////////////////////////

DeviceAppContext::DeviceAppContext() {
    app_context_id = APP_CONTEXT_ID_DEVICE;

    m_pushProgressPage = false;
    m_popProgressPage = false;

    m_inputReady = false;
    m_inputPageId = PAGE_ID_NONE;
}

static std::atomic<int> g_lastActivePageId;

int getLastActivePageId() {
    return g_lastActivePageId;
}

static uint32_t g_userInputCount;

uint32_t getUserInputCount() {
    return g_userInputCount;
}

// The touch read in this frame (touch::tick, before guiTick) is on the
// display: every touch has at least the frame of its touch down.
static void countDisplayTouch() {
    const Event &event = touch::getLastEvent();
    const Rect &rect = g_deviceAppContext.rect;
    if (event.type != EVENT_TYPE_TOUCH_NONE &&
        event.x >= rect.x && event.x < rect.x + rect.w &&
        event.y >= rect.y && event.y < rect.y + rect.h
    ) {
        g_userInputCount++;
    }
}

void DeviceAppContext::stateManagment() {
    // the page of this frame: the touches of the frame have been processed
    // (guiTick), a page change of the code below is seen in the next frame
    g_lastActivePageId = getActivePageId();

    countDisplayTouch();

    AppContext::stateManagment();

    // the GUI of a script that was taken off the page stack is closed
    scripting::scriptGuiTick();

    tickInput();

    if (getActivePageId() == PAGE_ID_WELCOME) {
        playPowerUp(sound::PLAY_POWER_UP_CONDITION_WELCOME_PAGE_IS_ACTIVE);
    }

    if (m_popProgressPage) {
        doHideProgressPage();
    }

    removeTextMessagePage();

    uint32_t tickCount = millis();
    int activePageId = getActivePageId();

    if (isTransitionalPageShown(activePageId, tickCount)) {
        return;
    }

    tickUserSwitches();

    if (tickDisplayState(activePageId)) {
        return;
    }

    if (tickWelcomePage(activePageId)) {
        return;
    }

    // the encoder is read also while the display is off, its counts are then
    // discarded
    int counter;
    bool clicked;
    platform::encoder::read(counter, clicked);

    if (activePageId == PAGE_ID_DISPLAY_OFF) {
        tickDisplayOffPage(tickCount);
        return;
    }

    if (counter != 0 || clicked) {
        eez::hmi::noteActivity();
        g_userInputCount++;
    }
    onEncoder(counter, clicked);

    if (m_pushProgressPage) {
        doShowProgressPage();
    }

    showTextMessagePage();

    dlog_view::stateManagment();

    if (getActivePageId() == PAGE_ID_ASYNC_OPERATION_IN_PROGRESS && m_asyncOperationInProgressParams.checkStatus) {
        m_asyncOperationInProgressParams.checkStatus();
    }

    tickSlotSettingsPage();

    tickFocus();
}

// The text message page (DISPlay:TEXT) is removed when the message is cleared.
void DeviceAppContext::removeTextMessagePage() {
    if (m_clearTextMessage) {
        m_clearTextMessage = false;
        if (isPageOnStack(PAGE_ID_TEXT_MESSAGE)) {
            removePageFromStack(PAGE_ID_TEXT_MESSAGE);
            m_textMessage[0] = 0;
        }
    }

    if (isPageOnStack(PAGE_ID_TEXT_MESSAGE) && !m_textMessage[0]) {
    	removePageFromStack(PAGE_ID_TEXT_MESSAGE);
    }
}

void DeviceAppContext::showTextMessagePage() {
    if (m_showTextMessage) {
        m_showTextMessage = false;
        if (!isPageOnStack(PAGE_ID_TEXT_MESSAGE)) {
            pushPage(PAGE_ID_TEXT_MESSAGE);
        }
    }
}

// True while the standby, entering standby or welcome page stays (the rest of
// the state management waits for it).
bool DeviceAppContext::isTransitionalPageShown(int activePageId, uint32_t tickCount) {
    if (activePageId == PAGE_ID_STANDBY) {
        return int32_t(tickCount - m_showPageTime) < CONF_GUI_STANDBY_PAGE_TIMEOUT_MS;
    }

    if (activePageId == PAGE_ID_ENTERING_STANDBY) {
        if (int32_t(tickCount - m_showPageTime) >= CONF_GUI_ENTERING_STANDBY_PAGE_TIMEOUT_MS) {
            uint32_t saved_showPageTime = m_showPageTime;
            showStandbyPage();
            m_showPageTime = saved_showPageTime;
        }
        return true;
    }

    if (activePageId == PAGE_ID_WELCOME) {
        if (!g_isBooted || int32_t(tickCount - m_showPageTime) < CONF_GUI_WELCOME_PAGE_TIMEOUT_MS) {
            return true;
        }
#if defined(EEZ_PLATFORM_CM5_RASPI)
        // stay on welcome page until touch controller initialization is finished
        if (!touch_is_init_done()) {
            return true;
        }
#endif
    }

    return false;
}

// The user switches on the LCD board and of a remote GUI. User switch 4 with
// the encoder button pressed stops the script, a long press selects the user
// switch action.
void DeviceAppContext::tickUserSwitches() {
    static void (*const CLICK_ACTIONS[NUM_USER_SWITCHES])() = {
        action_user_switch1_clicked,
        action_user_switch2_clicked,
        action_user_switch3_clicked,
        action_user_switch4_clicked
    };

    for (int i = 0; i < NUM_USER_SWITCHES; i++) {
        platform::Button &userSwitch = g_userSwitches[i];
        userSwitch.tick(platform::g_userSwitchPressed[i] || remote_input::readUserSwitch(i));

        if (i == NUM_USER_SWITCHES - 1) {
            if (userSwitch.isPressed() && platform::encoder::isButtonPressed()) {
                scripting::stopScript();
            }
            if (userSwitch.isLongPressed()) {
                action_select_user_switch_action();
            }
        }

        if (userSwitch.isClicked()) {
            CLICK_ACTIONS[i]();
        }
    }
}

// The display follows the power state and persist_conf::devConf.displayState.
// True if the rest of the state management is skipped in this tick.
bool DeviceAppContext::tickDisplayState(int activePageId) {
    // turn the screen off if power is down and system is booted
    if (!g_powerIsUp) {
    	if (g_isBooted && !g_shutdownInProgress && getActivePageId() != PAGE_ID_NONE) {
    		showPage(PAGE_ID_NONE);
    		eez::gui::display::turnOff();
    	}
        return true;
    }

    if (persist_conf::devConf.displayState == 0 && activePageId != PAGE_ID_DISPLAY_OFF) {
        showPage(PAGE_ID_DISPLAY_OFF);
        return true;
    }

    if (persist_conf::devConf.displayState == 1 && activePageId == PAGE_ID_DISPLAY_OFF) {
		eez::gui::display::turnOn();
        showPage(getMainPageId());
        return true;
    }

    return false;
}

// After the welcome page the auto recall is started, then the main page is
// shown (unless a script starts at boot). True if the main page was shown.
bool DeviceAppContext::tickWelcomePage(int activePageId) {
    if (activePageId == PAGE_ID_WELCOME) {
        if (!g_autoRecallExecuted) {
            sendMessageToBackgroundThread(BACKGROUND_MESSAGE_AUTO_RECALL);
            g_autoRecallExecuted = true;
        } else if (!scripting::isAutoStartEnabled()) {
            showPage(getMainPageId());
            showSystemUpdateMessages();
            return true;
        }
    }
    return false;
}

// The display off page turns the display off after a while.
void DeviceAppContext::tickDisplayOffPage(uint32_t tickCount) {
    if (eez::gui::display::isOn()) {
        if (int32_t(tickCount - m_showPageTime) >= CONF_GUI_DISPLAY_OFF_PAGE_TIMEOUT_MS) {
            eez::gui::display::turnOff();
            m_showPageTime = tickCount;
        }
    }
}

// The settings page of the selected slot: the page of the module while the
// module is OK, otherwise PAGE_ID_SLOT_SETTINGS.
void DeviceAppContext::tickSlotSettingsPage() {
    if (hmi::g_selectedSlotIndex == -1) {
        return;
    }

    auto slot = g_slots[hmi::g_selectedSlotIndex];
    auto slotSettingsPageId = slot->getSlotSettingsPageId();
    if (isPageOnStack(slotSettingsPageId) && slot->getTestResult() != TEST_OK) {
        showSlotSettingsPage(PAGE_ID_SLOT_SETTINGS);
    } else if (isPageOnStack(PAGE_ID_SLOT_SETTINGS) && slot->getTestResult() == TEST_OK) {
        showSlotSettingsPage(slotSettingsPageId);
    }
}

// the focus cursor set by setFocusCursor and the check of the focused widget
void DeviceAppContext::tickFocus() {
	if (g_setFocusCursor) {
		g_setFocusCursor = false;
		if (g_focusCursor != g_focusCursorToSet || g_focusDataId != g_focusDataIdToSet) {
			g_showEncoderStep = true;
		}
		g_focusCursor = g_focusCursorToSet;
		g_focusDataId = g_focusDataIdToSet;
		g_focusEditValue = Value();
		g_focusHidden = false;
	}

    if (g_widgetStateStructureChanged) {
        testIsEncoderEnabledInActivePage();
    }

    scrollFocusIntoView();

    // after the scroll: the toast frees the widget states of the page below
    // (the lists of the page wouldn't scroll in this frame)
    if (g_showEncoderStep) {
        g_showEncoderStep = false;
        edit_mode_step::showEncoderStep();
    }
}

int DeviceAppContext::getMainPageId() {
    return PAGE_ID_MAIN;
}

static bool isSysSettingsSubPage(int pageId) {
    return pageId == PAGE_ID_SYS_SETTINGS_TEMPERATURE ||
        pageId == PAGE_ID_SYS_SETTINGS_PROTECTIONS ||
        pageId == PAGE_ID_SYS_SETTINGS_IO ||
        pageId == PAGE_ID_SYS_SETTINGS_DATE_TIME ||
        pageId == PAGE_ID_SYS_SETTINGS_ENCODER ||
        pageId == PAGE_ID_SYS_SETTINGS_USB ||
        pageId == PAGE_ID_SYS_SETTINGS_ETHERNET ||
        pageId == PAGE_ID_SYS_SETTINGS_TRIGGER ||
        pageId == PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY ||
        pageId == PAGE_ID_SYS_SETTINGS_TRACKING ||
        pageId == PAGE_ID_SYS_SETTINGS_DISPLAY ||
        pageId == PAGE_ID_SYS_SETTINGS_SOUND ||
        pageId == PAGE_ID_SYS_SETTINGS_MQTT ||
        pageId == PAGE_ID_SYS_SETTINGS_LABELS_AND_COLORS ||
        pageId == PAGE_ID_SYS_INFO ||
		pageId == PAGE_ID_SYS_SETTINGS_SCRIPTING;
}

// page groups in PAGE_TRANSITIONS (the page ids are int16_t)
static const int ANY_PAGE = -0x10000;
static const int SYS_SETTINGS_SUB_PAGE = -0x10001;

static bool isPageInGroup(int pageId, int pageGroup) {
    if (pageGroup == ANY_PAGE) {
        return true;
    }
    if (pageGroup == SYS_SETTINGS_SUB_PAGE) {
        return isSysSettingsSubPage(pageId);
    }
    return pageId == pageGroup;
}

struct PageTransition {
    int fromPageId;
    int toPageId;
    void (*animate)();
};

// the animation of a page change: the first transition that matches
static const PageTransition PAGE_TRANSITIONS[] = {
    { PAGE_ID_NONE, PAGE_ID_WELCOME, animateFadeOutFadeIn },
    { PAGE_ID_WELCOME, ANY_PAGE, animateFadeOutFadeIn },

    { PAGE_ID_MAIN, PAGE_ID_SYS_SETTINGS, animateSlideDown },
    { PAGE_ID_MAIN, SYS_SETTINGS_SUB_PAGE, animateSlideDown },
    { PAGE_ID_MAIN, PAGE_ID_EVENT_QUEUE, animateSlideDown },
    { PAGE_ID_MAIN, PAGE_ID_DLOG_PARAMS, animateSlideDown },
    { PAGE_ID_MAIN, PAGE_ID_USER_PROFILES, animateSlideDown },
    { PAGE_ID_MAIN, PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR, animateSlideDown },
    { PAGE_ID_MAIN, PAGE_ID_DLOG_VIEW, animateSlideDown },
    { PAGE_ID_MAIN, PAGE_ID_FILE_MANAGER, animateSlideDown },
    { PAGE_ID_MAIN, PAGE_ID_SCRIPTS, animateSlideDown },

    { PAGE_ID_EVENT_QUEUE, PAGE_ID_MAIN, animateSlideUp },
    { PAGE_ID_DLOG_PARAMS, PAGE_ID_MAIN, animateSlideUp },
    { PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR, PAGE_ID_MAIN, animateSlideUp },
    { PAGE_ID_DLOG_VIEW, PAGE_ID_MAIN, animateSlideUp },
    { PAGE_ID_FILE_MANAGER, PAGE_ID_MAIN, animateSlideUp },
    { PAGE_ID_SCRIPTS, PAGE_ID_MAIN, animateSlideUp },

    { PAGE_ID_USER_PROFILES, PAGE_ID_USER_PROFILE_0_SETTINGS, animateSlideDown },
    { PAGE_ID_USER_PROFILES, PAGE_ID_USER_PROFILE_SETTINGS, animateSlideDown },
    { PAGE_ID_USER_PROFILES, PAGE_ID_MAIN, animateSlideUp },
    { PAGE_ID_USER_PROFILE_0_SETTINGS, PAGE_ID_MAIN, animateSlideUp },
    { PAGE_ID_USER_PROFILE_0_SETTINGS, PAGE_ID_USER_PROFILES, animateSlideUp },
    { PAGE_ID_USER_PROFILE_SETTINGS, PAGE_ID_MAIN, animateSlideUp },
    { PAGE_ID_USER_PROFILE_SETTINGS, PAGE_ID_USER_PROFILES, animateSlideUp },

    { PAGE_ID_SYS_SETTINGS, PAGE_ID_MAIN, animateSlideUp },
    { PAGE_ID_SYS_SETTINGS, SYS_SETTINGS_SUB_PAGE, animateSlideLeft },
    // back from the pages opened from the Ethernet and Display pages, before
    // the sub page rules that would match them first
    { PAGE_ID_SYS_SETTINGS_MQTT, PAGE_ID_SYS_SETTINGS_ETHERNET, animateSlideRight },
    { PAGE_ID_SYS_SETTINGS_LABELS_AND_COLORS, PAGE_ID_SYS_SETTINGS_DISPLAY, animateSlideRight },
    { SYS_SETTINGS_SUB_PAGE, PAGE_ID_MAIN, animateSlideUp },
    { SYS_SETTINGS_SUB_PAGE, PAGE_ID_SYS_SETTINGS, animateSlideRight },
    { SYS_SETTINGS_SUB_PAGE, PAGE_ID_SYS_SETTINGS_MQTT, animateSlideLeft },
    { SYS_SETTINGS_SUB_PAGE, PAGE_ID_SYS_SETTINGS_LABELS_AND_COLORS, animateSlideLeft },

    { PAGE_ID_IMAGE_VIEW, ANY_PAGE, animateFadeOutFadeIn },
    { ANY_PAGE, PAGE_ID_IMAGE_VIEW, animateFadeOutFadeIn },
};

// a page was opened from the main menu, which closed then: set until the main
// page is the only page again
static bool g_openedFromMainMenu;

bool isOpenedFromMainMenu() {
    return g_openedFromMainMenu;
}

void DeviceAppContext::onPageChanged(int previousPageId, int activePageId, bool activePageIsFromStack, bool previousPageIsStillOnStack) {
    AppContext::onPageChanged(previousPageId, activePageId, activePageIsFromStack, previousPageIsStillOnStack);

    if (activePageId == PAGE_ID_MAIN && getNumPagesOnStack() == 1) {
        g_openedFromMainMenu = false;
    }

    g_focusEditValue = Value();

    if (previousPageId == activePageId) {
        return;
    }

    for (const PageTransition &transition : PAGE_TRANSITIONS) {
        if (isPageInGroup(previousPageId, transition.fromPageId) && isPageInGroup(activePageId, transition.toPageId)) {
            transition.animate();
            return;
        }
    }
}

// main menu is not kept on the stack when another page is opened from it
static void closeMainMenuBefore(int pageId) {
    if (getActivePageId() == PAGE_ID_MAIN_MENU && pageId != PAGE_ID_MAIN_MENU && !isPageInternal(pageId)) {
        popPage();
        g_openedFromMainMenu = true;
    }
}

void DeviceAppContext::onBeforePushPage(int pageId) {
    closeMainMenuBefore(pageId);
}

void DeviceAppContext::onBeforeShowPage(int pageId) {
    closeMainMenuBefore(pageId);
}

// Outside of a list a widget with the data of the focused field is focused too.
// A widget without data (a scrolling Container with the focus) is only the
// focused widget itself.
bool DeviceAppContext::isFocusWidget(const WidgetCursor &widgetCursor) {
    if (g_focusHidden || widgetCursor.widget->data != g_focusDataId || !isEncoderEnabledInActivePage()) {
        return false;
    }
    if (widgetCursor != g_focusCursor && (widgetCursor.cursor != -1 || g_focusDataId == DATA_ID_NONE)) {
        return false;
    }
    return getWidgetAction(widgetCursor) != ACTION_ID_EDIT_NO_FOCUS;
}

bool DeviceAppContext::isAutoRepeatAction(int action) {
    return action == ACTION_ID_KEYPAD_BACK;
}

void DeviceAppContext::onPageTouch(const WidgetCursor &foundWidget, Event &touchEvent) {
    if (isFrontPanelLocked()) {
        errorMessage("Front panel is locked!");
        return;
    }

    int activePageId = getActivePageId();

    if (touchEvent.type == EVENT_TYPE_LONG_TOUCH) {
        if (activePageId == PAGE_ID_NONE || activePageId == PAGE_ID_STANDBY) {
            // wake up on long touch
            eez::changePowerState(true);
        } else if (activePageId == PAGE_ID_DISPLAY_OFF) {
            // turn ON display on long touch
            persist_conf::setDisplayState(1);
        }
    }

    AppContext::onPageTouch(foundWidget, touchEvent);
}

bool DeviceAppContext::testExecuteActionOnTouchDown(int action) {
    return isAutoRepeatAction(action);
}

// The focused value changed with the encoder in confirmation mode blinks and
// shows the new value until the encoder is pressed (set) or the change times
// out (discarded), also when its data isn't a native data item (an Input of a
// module page: the data of a flow).
bool DeviceAppContext::isBlinking(const WidgetCursor &widgetCursor, int16_t id) {
    if (g_focusCursor == widgetCursor && g_focusDataId == id && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
        return true;
    }

    return AppContext::isBlinking(widgetCursor, id);
}

bool DeviceAppContext::getFocusEditValue(const WidgetCursor &widgetCursor, int16_t id, Value &value) {
    if (g_focusCursor == widgetCursor && g_focusDataId == id && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
        value = g_focusEditValue;
        return true;
    }

    return AppContext::getFocusEditValue(widgetCursor, id, value);
}

// The encoder icon before the label of the focused field: the knob of
// Icons_Ui24 ("K") in the style ui_focus_icon (its color, the gap to the label).
const char *DeviceAppContext::getFocusIcon(const WidgetCursor &widgetCursor, const Style *&iconStyle) {
    iconStyle = getStyle(STYLE_ID_UI_FOCUS_ICON);
    return "K";
}

bool DeviceAppContext::isTouchScrollEnabled(const WidgetCursor &widgetCursor) {
    // same rule as for the scroll bars (ACTION_ID_SCROLL)
    return !isFrontPanelLocked();
}

////////////////////////////////////////////////////////////////////////////////
// The page swipes. The main menu is on one side of the main page and the
// settings of a slot are on the other. Where the slots are side by side
// (3 columns, 2 columns and max) the main menu is above the main page and the
// settings are below it: on the main page a swipe down brings the main menu
// from above and a swipe up the settings of the slot from below, a swipe up
// on the main menu and a swipe down on the settings go back to the main page.
// Where the slots are one below the other (3 rows and 2 rows) the main menu
// is left of the main page and the settings are right of it: the swipes are
// right and left. The slot is the one under the finger, or the first slot
// with a module the main page shows where the finger is on no slot.

enum PageSwipeKind {
    PAGE_SWIPE_NONE,
    PAGE_SWIPE_OPEN, // from the main page: the page is pushed over it
    PAGE_SWIPE_BACK  // from the page over the main page: the page is closed
};

// the swipe in progress and its page
static PageSwipeKind g_pageSwipeKind = PAGE_SWIPE_NONE;
static int g_swipePageId = PAGE_ID_NONE;

// the encoder focus of the page a swipe back hides
static WidgetCursor g_swipeFocusCursor;
static int16_t g_swipeFocusDataId;
static bool g_swipeFocusHidden;

// the direction of the swipe that brings the page of the side to the main page
static SwipeDirection getSwipeDirectionToward(PageSwipeSide side) {
    auto layout = persist_conf::getSlotViewConfigurationLayout();
    bool rows = layout == SLOT_VIEW_CONFIGURATION_LAYOUT_3ROWS || layout == SLOT_VIEW_CONFIGURATION_LAYOUT_2ROWS;
    if (side == PAGE_SWIPE_SIDE_MAIN_MENU) {
        return rows ? SWIPE_DIRECTION_RIGHT : SWIPE_DIRECTION_DOWN;
    }
    return rows ? SWIPE_DIRECTION_LEFT : SWIPE_DIRECTION_UP;
}

// The swipe in the direction from the point of the display and its page: the
// page to open (slotIndex: the slot whose settings page it is, else -1) or
// the active page to close.
static PageSwipeKind getPageSwipe(SwipeDirection direction, int x, int y, int &pageId, int &slotIndex) {
    pageId = PAGE_ID_NONE;
    slotIndex = -1;

    if (isFrontPanelLocked() || g_shutdownInProgress) {
        return PAGE_SWIPE_NONE;
    }

    // from the main page
    SwipeDirection toMainMenu = getSwipeDirectionToward(PAGE_SWIPE_SIDE_MAIN_MENU);
    SwipeDirection toSettings = getSwipeDirectionToward(PAGE_SWIPE_SIDE_SLOT_SETTINGS);

    int activePageId = getActivePageId();

    if (getNumPagesOnStack() == 1 && activePageId == PAGE_ID_MAIN) {
        if (direction == toMainMenu) {
            pageId = PAGE_ID_MAIN_MENU;
            return PAGE_SWIPE_OPEN;
        }

        if (direction == toSettings) {
            slotIndex = getMainPageSlotAt(x, y);
            if (slotIndex == -1) {
                slotIndex = getNextShownModuleSlot(-1);
            }
            // an empty slot has no settings
            if (slotIndex == -1 || g_slots[slotIndex]->moduleType == MODULE_TYPE_NONE) {
                return PAGE_SWIPE_NONE;
            }
            pageId = getSlotSettingsPageId(slotIndex);
            return PAGE_SWIPE_OPEN;
        }

        return PAGE_SWIPE_NONE;
    }

    // back to the main page, from the page that is alone over it
    if (getNumPagesOnStack() == 2 && getPreviousPageId() == PAGE_ID_MAIN) {
        bool back =
            activePageId == PAGE_ID_MAIN_MENU ? direction == toSettings :
            isSlotSettingsPage(activePageId) && direction == toMainMenu;
        // a page with unsaved changes is closed with its buttons
        Page *activePage = getActivePage();
        if (back && !(activePage && activePage->getDirty())) {
            pageId = activePageId;
            return PAGE_SWIPE_BACK;
        }
    }

    return PAGE_SWIPE_NONE;
}

bool DeviceAppContext::canPageSwipe(SwipeDirection direction, const WidgetCursor &foundWidget, int x, int y) {
    int pageId;
    int slotIndex;
    return getPageSwipe(direction, x, y, pageId, slotIndex) != PAGE_SWIPE_NONE;
}

bool DeviceAppContext::onPageSwipe(SwipeDirection direction, int x, int y) {
    g_pageSwipeKind = PAGE_SWIPE_NONE;
    g_swipePageId = PAGE_ID_NONE;

    // again: a frame passed since canPageSwipe
    int pageId;
    int slotIndex;
    PageSwipeKind kind = getPageSwipe(direction, x, y, pageId, slotIndex);
    if (kind == PAGE_SWIPE_NONE) {
        return false;
    }

    if (kind == PAGE_SWIPE_BACK) {
        // The page stays on the stack, not drawn, until the swipe is
        // finished: if the swipe is canceled the page is back as it was (its
        // scroll positions, the state of its flow).
        setActivePageHidden(true);
        if (!isActivePageHidden()) {
            return false;
        }

        // The main page is drawn now and takes the encoder focus (tickFocus):
        // the focus of the page is kept for a canceled swipe. The value the
        // encoder changed and didn't set yet is dropped, as when a page is
        // closed.
        g_swipeFocusCursor = g_focusCursor;
        g_swipeFocusDataId = g_focusDataId;
        g_swipeFocusHidden = g_focusHidden;
        g_focusEditValue = Value();
    } else {
        // The page is opened over the main page, which stays as it is if the
        // swipe is canceled.
        if (slotIndex != -1) {
            hmi::selectSlot(slotIndex);
        }
        pushPage(pageId);
        if (getActivePageId() != pageId) {
            return false;
        }
    }

    g_pageSwipeKind = kind;
    g_swipePageId = pageId;
    return true;
}

void DeviceAppContext::onPageSwipeFinished() {
    if (g_pageSwipeKind == PAGE_SWIPE_BACK && getActivePageId() == g_swipePageId) {
        popPage();
    }
    g_pageSwipeKind = PAGE_SWIPE_NONE;
    g_swipePageId = PAGE_ID_NONE;
}

void DeviceAppContext::onPageSwipeCanceled() {
    if (g_pageSwipeKind == PAGE_SWIPE_OPEN) {
        // the page can be gone already (the settings page of a slot is
        // replaced when the test result of its module changes)
        if (isPageOnStack(g_swipePageId) && isPageOnStack(PAGE_ID_MAIN)) {
            removePageFromStack(g_swipePageId);
        }
    } else if (g_pageSwipeKind == PAGE_SWIPE_BACK) {
        g_focusCursor = g_swipeFocusCursor;
        g_focusDataId = g_swipeFocusDataId;
        g_focusHidden = g_swipeFocusHidden;
    }
    g_pageSwipeKind = PAGE_SWIPE_NONE;
    g_swipePageId = PAGE_ID_NONE;
}

void animatePageSwipeToward(PageSwipeSide side) {
    // a swipe in progress is over, without onPageSwipeFinished and
    // onPageSwipeCanceled
    g_pageSwipeKind = PAGE_SWIPE_NONE;
    g_swipePageId = PAGE_ID_NONE;

    animatePageSwipe(&g_deviceAppContext, getSwipeDirectionToward(side));
}

bool DeviceAppContext::isWidgetActionEnabled(const WidgetCursor &widgetCursor) {
    auto action = getWidgetAction(widgetCursor);        
    if (action) {
        if (isFrontPanelLocked()) {
            int activePageId = getActivePageId();
            if (activePageId == PAGE_ID_KEYPAD ||
                activePageId == INTERNAL_PAGE_ID_TOAST_MESSAGE
            ) {
                return true;
            }
            
            if (action != ACTION_ID_SYS_FRONT_PANEL_UNLOCK) {
                return false;
            }
        }
    
        if (action == ACTION_ID_FILE_MANAGER_SELECT_FILE) {
            return file_manager::isSelectFileActionEnabled(widgetCursor.cursor);
        }

        if (
            action == ACTION_ID_EDIT ||
            action == ACTION_ID_SCROLL ||
            action == ACTION_ID_EDIT_NO_FOCUS
        ) {
            return true;
        }
    }

    return AppContext::isWidgetActionEnabled(widgetCursor);
}

void DeviceAppContext::doShowProgressPage() {
    set(WidgetCursor(), DATA_ID_ALERT_MESSAGE, Value(m_progressMessage));
    m_dialogCancelCallback = m_progressAbortCallback;
    pushPage(m_progressWithoutAbort ? PAGE_ID_PROGRESS_WITHOUT_ABORT : PAGE_ID_PROGRESS);
    m_pushProgressPage = false;
}

void DeviceAppContext::showProgressPage(const char *message, void (*abortCallback)()) {
    m_progressMessage = message;
    m_progressWithoutAbort = false;
    m_progressAbortCallback = abortCallback;
    m_pushProgressPage = true;
    g_progress = Value();

    if (isGuiThread()) {
    	doShowProgressPage();
    }
}

void DeviceAppContext::showProgressPageWithoutAbort(const char *message) {
    m_progressMessage = message;
    m_progressWithoutAbort = true;
    m_pushProgressPage = true;
    g_progress = Value();

    if (isGuiThread()) {
    	doShowProgressPage();
    }
}

bool DeviceAppContext::updateProgressPage(size_t processedSoFar, size_t totalSize) {
    // plain numbers (this can be called outside of the GUI thread):
    // data_progress shows an INT32 as the percentage, an UINT32 as the size
    if (totalSize > 0) {
        g_progress = Value((int)round((processedSoFar * 1.0f / totalSize) * 100.0f), VALUE_TYPE_INT32);
    } else {
        g_progress = Value((uint32_t)processedSoFar, VALUE_TYPE_UINT32);
    }

    if (m_pushProgressPage) {
        return true;
    }

    return isPageOnStack(m_progressWithoutAbort ? PAGE_ID_PROGRESS_WITHOUT_ABORT : PAGE_ID_PROGRESS);
}

void DeviceAppContext::doHideProgressPage() {
    removePageFromStack(m_progressWithoutAbort ? PAGE_ID_PROGRESS_WITHOUT_ABORT : PAGE_ID_PROGRESS);
    m_popProgressPage = false;
}

void DeviceAppContext::hideProgressPage() {
    if (m_pushProgressPage) {
        m_pushProgressPage = false;
    } else {
        m_popProgressPage = true;
    }

    if (isGuiThread()) {
    	doHideProgressPage();
    }
}

void DeviceAppContext::showAsyncOperationInProgress(const char *message, void (*checkStatus)()) {
    m_asyncOperationInProgressParams.message = message;
    m_asyncOperationInProgressParams.checkStatus = checkStatus;

    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_SHOW_ASYNC_OPERATION_IN_PROGRESS);
}

void DeviceAppContext::doShowAsyncOperationInProgress() {
    set(WidgetCursor(), DATA_ID_ALERT_MESSAGE, Value(m_asyncOperationInProgressParams.message));

    // a toast can be above the page
    if (!isPageOnStack(PAGE_ID_ASYNC_OPERATION_IN_PROGRESS)) {
        m_asyncOperationInProgressParams.startTime = millis();
        pushPage(PAGE_ID_ASYNC_OPERATION_IN_PROGRESS);
    }
}

void DeviceAppContext::hideAsyncOperationInProgress() {
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_HIDE_ASYNC_OPERATION_IN_PROGRESS);
}

void DeviceAppContext::doHideAsyncOperationInProgress() {
    removePageFromStack(PAGE_ID_ASYNC_OPERATION_IN_PROGRESS);
}

uint32_t DeviceAppContext::getAsyncInProgressStartTime() {
    return m_asyncOperationInProgressParams.startTime;
}

void DeviceAppContext::setTextMessage(const char *message, unsigned int len) {
    stringCopy(m_textMessage, MIN(len + 1, sizeof(m_textMessage)), message);
	DebugLog(debug_log::LEVEL_BASIC, "gui", "Display text changed: %s", m_textMessage);
    m_showTextMessage = true;
}

void DeviceAppContext::clearTextMessage() {
    m_clearTextMessage =  true;
}

const char *DeviceAppContext::getTextMessage() {
    return m_textMessage;
}

void TextInputParams::onSet(char *value) {
    g_deviceAppContext.m_textInputParams.m_input = value;
    g_deviceAppContext.setInputReady();

    popPage();
}

void TextInputParams::onCancel() {
    g_deviceAppContext.m_textInputParams.m_input = nullptr;
    g_deviceAppContext.setInputReady();

    popPage();
}

const char *DeviceAppContext::textInput(const char *label, size_t minChars, size_t maxChars, const char *value) {
    m_inputLabel = label[0] ? label : nullptr;
    m_textInputParams.m_minChars = minChars;
    m_textInputParams.m_maxChars = maxChars;
    m_textInputParams.m_input = value;

    m_inputReady = false;

    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_SHOW_TEXT_INPUT);

    while (!m_inputReady) {
        sleepMs(5);
    }

    return m_textInputParams.m_input;
}

void DeviceAppContext::doShowTextInput() {
    startTextKeypad(m_inputLabel, m_textInputParams.m_input, (int)m_textInputParams.m_minChars, (int)m_textInputParams.m_maxChars, false, m_textInputParams.onSet, m_textInputParams.onCancel);
    inputShown(PAGE_ID_KEYPAD);
}

void NumberInputParams::onSet(float value) {
    g_deviceAppContext.m_numberInputParams.m_input = value;
    g_deviceAppContext.setInputReady();

    popPage();
}

void NumberInputParams::onCancel() {
    g_deviceAppContext.m_numberInputParams.m_input = NAN;
    g_deviceAppContext.setInputReady();

    popPage();
}

float DeviceAppContext::numberInput(const char *label, Unit unit, float min, float max, float value) {
    m_inputLabel = label[0] ? label : nullptr;

    m_numberInputParams.m_options = NumericKeypadOptions();

    m_numberInputParams.m_options.editValueUnit = unit;
    m_numberInputParams.m_options.min = min;
    m_numberInputParams.m_options.enableMinButton();
    m_numberInputParams.m_options.max = max;
    m_numberInputParams.m_options.enableMaxButton();
    m_numberInputParams.m_options.flags.signButtonEnabled = m_numberInputParams.m_options.min < 0;
    m_numberInputParams.m_options.flags.dotButtonEnabled = true;

    m_numberInputParams.m_input = value;

    m_inputReady = false;
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_SHOW_NUMBER_INPUT);

    while (!m_inputReady) {
        sleepMs(5);
    }

    return m_numberInputParams.m_input;
}

void DeviceAppContext::doShowNumberInput() {
    startNumericKeypad(this, m_inputLabel, Value(m_numberInputParams.m_input, m_numberInputParams.m_options.editValueUnit), m_numberInputParams.m_options, m_numberInputParams.onSet, nullptr, m_numberInputParams.onCancel);
    inputShown(m_numberInputParams.m_options.pageId);
}

void IntegerInputParams::onSet(float value) {
    g_deviceAppContext.m_integerInputParams.m_input = (int32_t)value;
    g_deviceAppContext.m_integerInputParams.canceled = false;
    g_deviceAppContext.setInputReady();

    popPage();
}

void IntegerInputParams::onCancel() {
    g_deviceAppContext.m_integerInputParams.canceled = true;
    g_deviceAppContext.setInputReady();

    popPage();
}

bool DeviceAppContext::integerInput(const char *label, int32_t min, int32_t max, int32_t &value) {
    m_inputLabel = label[0] ? label : nullptr;

    m_integerInputParams.m_options = NumericKeypadOptions();

    m_integerInputParams.m_options.editValueUnit = UNIT_UNKNOWN;
    m_integerInputParams.m_options.min = (float)min;
    m_integerInputParams.m_options.enableMinButton();
    m_integerInputParams.m_options.max = (float)max;
    m_integerInputParams.m_options.enableMaxButton();
    m_integerInputParams.m_options.flags.signButtonEnabled = false;
    m_integerInputParams.m_options.flags.dotButtonEnabled = false;

    m_integerInputParams.m_input = value;

    m_inputReady = false;
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_SHOW_INTEGER_INPUT);

    while (!m_inputReady) {
        sleepMs(5);
    }

    if (!m_integerInputParams.canceled) {
        value = m_integerInputParams.m_input;
        return true;
    }

    return false;
}

void DeviceAppContext::doShowIntegerInput() {
    startNumericKeypad(this, m_inputLabel, Value((float)m_integerInputParams.m_input, UNIT_UNKNOWN), m_integerInputParams.m_options, m_integerInputParams.onSet, nullptr, m_integerInputParams.onCancel);
    inputShown(m_integerInputParams.m_options.pageId);
}

bool DeviceAppContext::dialogOpen(int *err) {
    if (isGuiThread()) {
        if (!isExternalPageOnStack()) {
            dialogResetDataItemValues();
            pushPage(getExternalAssetsMainPageId());
        }
    } else {
        sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_DIALOG_OPEN);
        if (err) {
            static const int DIALOG_OPEN_TIMEOUT = 100;
            for (int i = 0; i < DIALOG_OPEN_TIMEOUT; i++) {
                if (isExternalPageOnStack()) {
                    return true;
                }
                sleepMs(1);
            }
            *err = SCPI_ERROR_TIME_OUT;
            return false;
        }
    }
    return true;
}

DialogActionResult DeviceAppContext::dialogAction(uint32_t timeoutMs, const char *&selectedActionName) {
    if (timeoutMs != 0) {
        timeoutMs = millis() + timeoutMs;
        if (timeoutMs == 0) {
            timeoutMs = 1;
        }
    }

    while (
        (timeoutMs == 0 || (int32_t)(millis() - timeoutMs) < 0) &&
        g_externalActionId == ACTION_ID_NONE &&
        isExternalPageOnStack()
    ) {
        sleepMs(5);
    }

    if (g_externalActionId != ACTION_ID_NONE) {
        selectedActionName = getActionName(g_externalActionWidgetCursor, g_externalActionId);
        g_externalActionId = ACTION_ID_NONE;
        return DIALOG_ACTION_RESULT_SELECTED_ACTION;
    }

    return isExternalPageOnStack() ? DIALOG_ACTION_RESULT_TIMEOUT : DIALOG_ACTION_RESULT_EXIT;
}

void DeviceAppContext::dialogResetDataItemValues() {
    for (uint32_t i = 0; i < MAX_NUM_EXTERNAL_DATA_ITEM_VALUES; i++) {
        g_externalDataItemValues[i].value = Value();
        g_externalDataItemValues[i].textIndex = 0;
    }
}

void DeviceAppContext::dialogSetDataItemValue(int16_t dataId, Value& value) {
    if (dataId < 0) {
        dataId = -dataId;
    }
    dataId--;
    if ((uint16_t)dataId < MAX_NUM_EXTERNAL_DATA_ITEM_VALUES) {
        g_externalDataItemValues[dataId].value = value;
    }
}

void DeviceAppContext::dialogSetDataItemValue(int16_t dataId, const char *str) {
    if (dataId < 0) {
        dataId = -dataId;
    }
    dataId--;
    if ((uint16_t)dataId < MAX_NUM_EXTERNAL_DATA_ITEM_VALUES) {
        int textIndex = g_externalDataItemValues[dataId].textIndex;
        if (textIndex == 1) {
            g_externalDataItemValues[dataId].textIndex = 0;
        } else {
            g_externalDataItemValues[dataId].textIndex = 1;
        }
        stringCopy(g_externalDataItemValues[dataId].text + textIndex, sizeof(g_externalDataItemValues[dataId].text) - textIndex, str);
        g_externalDataItemValues[dataId].value = (const char *)g_externalDataItemValues[dataId].text + textIndex;
    }
}

void DeviceAppContext::dialogClose() {
    if (isGuiThread()) {
        if (isExternalPageOnStack()) {
            removePageFromStack(getExternalAssetsMainPageId());
        }
    } else {
        sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_DIALOG_CLOSE);
    }
}

int DeviceAppContext::getLongTouchActionHook(const WidgetCursor &widgetCursor) {
    auto action = getWidgetAction(widgetCursor);        
    if (action == ACTION_ID_HIDE_OVERLAY_LONG_TOUCH) {
        return action;
    }
    return AppContext::getLongTouchActionHook(widgetCursor);
}

bool DeviceAppContext::isExternalPageOnStack() {
    for (int i = 0; i <= m_pageNavigationStackPointer; ++i) {
        if (m_pageNavigationStack[i].pageId < 0) {
            Assets* assets;
            resolveExternalPageHook(m_pageNavigationStack[i].pageId, &assets);
            if (assets == g_scriptExternalAssets) {
                return true;
            }

        }
    }
    return false;
}

bool DeviceAppContext::isExternalPageOnStack(Assets *externalAssets) {
    for (int i = 0; i <= m_pageNavigationStackPointer; ++i) {
        if (m_pageNavigationStack[i].pageId < 0) {
            Assets *assets = nullptr;
            resolveExternalPageHook(m_pageNavigationStack[i].pageId, &assets);
            if (assets == externalAssets) {
                return true;
            }
        }
    }
    return false;
}

void DeviceAppContext::removeExternalPagesFromTheStack() {
	for (int i = 0; i <= m_pageNavigationStackPointer; ++i) {
		if (m_pageNavigationStack[i].pageId < 0) {
            Assets *assets;
            resolveExternalPageHook(m_pageNavigationStack[i].pageId, &assets);
            if (assets == g_scriptExternalAssets || assets == nullptr) {
    			removePageFromStack(m_pageNavigationStack[i].pageId);
	    		i = 0;
            }
		}
	}
}

bool DeviceAppContext::removeExternalPagesFromTheStack(Assets *externalAssets) {
	auto isExternalAssetsPage = [&] (int i) {
		Assets *assets = nullptr;
		if (m_pageNavigationStack[i].pageId < 0) {
			resolveExternalPageHook(m_pageNavigationStack[i].pageId, &assets);
		}
		return assets == externalAssets;
	};

	for (int i = 1; i <= m_pageNavigationStackPointer; ++i) {
		if (isExternalAssetsPage(i)) {
			removePageFromStack(m_pageNavigationStack[i].pageId);
			i = 0;
		}
	}

	return !isExternalAssetsPage(0);
}

void MenuInputParams::onSet(int value) {
    g_deviceAppContext.m_menuInputParams.m_input = value;
    g_deviceAppContext.setInputReady();

    popPage();
}

int DeviceAppContext::menuInput(const char *label, MenuType menuType, const char **menuItems) {
    m_inputLabel = label[0] ? label : nullptr;

    m_menuInputParams.m_type = menuType;
    m_menuInputParams.m_items = menuItems;

    m_inputReady = false;
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_SHOW_MENU_INPUT);

    while (!m_inputReady) {
        sleepMs(5);
    }

    return m_menuInputParams.m_input;
}

void DeviceAppContext::doShowMenuInput() {
    showMenu(this, m_inputLabel, m_menuInputParams.m_type, m_menuInputParams.m_items, m_menuInputParams.onSet);
    inputShown(INTERNAL_PAGE_ID_MENU_WITH_BUTTONS);
}

int DeviceAppContext::select(const char **options, int defaultSelection) {
    m_selectParams.m_options = options;
    m_selectParams.m_defaultSelection = defaultSelection;

    m_inputReady = false;
    sendMessageToGuiThread(GUI_QUEUE_MESSAGE_TYPE_SHOW_SELECT);

    while (!m_inputReady) {
        sleepMs(5);
    }

    return m_selectParams.m_input;
}

void SelectParams::enumDefinition(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto cursor = widgetCursor.cursor;
    if (operation == DATA_OPERATION_GET_VALUE) {
        value = (uint16_t)(cursor + 1);
    } else if (operation == DATA_OPERATION_GET_LABEL) {
        const char *label = g_deviceAppContext.m_selectParams.m_options[cursor];
        if (label) {
            value = label;
        }
    }
}

void SelectParams::onSelect(uint16_t value) {
    g_deviceAppContext.m_selectParams.m_input = value;
    g_deviceAppContext.setInputReady();

    popPage();
}

void DeviceAppContext::doShowSelect() {
    pushSelectFromEnumPage(SelectParams::enumDefinition, m_selectParams.m_defaultSelection, nullptr, SelectParams::onSelect);
    inputShown(INTERNAL_PAGE_ID_SELECT_FROM_ENUM);
}

void DeviceAppContext::inputShown(int pageId) {
    m_inputPageId = pageId;
}

void DeviceAppContext::setInputReady() {
    m_inputPageId = PAGE_ID_NONE;
    m_inputReady = true;
}

// The page of an input asked over SCPI is closed without OK or Cancel (ESC,
// HOME, a page change) or it wasn't shown: the input is canceled, so the SCPI
// thread doesn't wait forever.
void DeviceAppContext::tickInput() {
    if (m_inputPageId != PAGE_ID_NONE && !isPageOnStack(m_inputPageId)) {
        m_textInputParams.m_input = nullptr;
        m_numberInputParams.m_input = NAN;
        m_integerInputParams.canceled = true;
        m_menuInputParams.m_input = -1;
        m_selectParams.m_input = 0;
        setInputReady();
    }
}

bool DeviceAppContext::canExecuteActionWhenTouchedOutsideOfActivePage(int pageId, int action) {
    return false;
}

void DeviceAppContext::pageRenderCustom(int i, WidgetCursor &widgetCursor) {
}

////////////////////////////////////////////////////////////////////////////////

void showErrorMessage(const Value &value) {
	g_deviceAppContext.errorMessage(value);
}

void scpiErrorMessage(int16_t err, int powerChannelIndex) {
    const char *message = SCPI_ErrorTranslate(err);
    if (powerChannelIndex == -1) {
        // a string constant
        g_deviceAppContext.errorMessage(Value(message));
        return;
    }

    char text[128];
    snprintf(text, sizeof(text), "Ch%d: %s", powerChannelIndex + 1, message);
    g_deviceAppContext.errorMessage(Value::makeStringRef(text, -1, 0x6e2d4a17));
}

////////////////////////////////////////////////////////////////////////////////

WidgetCursor g_focusCursor;
int16_t g_focusDataId = DATA_ID_NONE;
Value g_focusEditValue;

void setFocusCursor(const WidgetCursor &widgetCursor, int16_t dataId) {
    g_setFocusCursor = true;
    g_focusCursorToSet = widgetCursor;
	g_focusDataIdToSet = dataId;
}

bool isFocusChanged() {
    return g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED;
}

// The value shown while the field of dataId is edited: the edit value of the
// encoder, or the text on the numeric keypad. false if the field isn't edited.
bool getFocusedEditValue(const WidgetCursor &widgetCursor, int16_t dataId, Value &value) {
    if (g_focusCursor != widgetCursor || g_focusDataId != dataId) {
        return false;
    }
    if (g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
        value = g_focusEditValue;
        return true;
    }
    if (getActivePageId() == PAGE_ID_NUMERIC_KEYPAD && g_numericKeypad.isEditing()) {
        data_keypad_text(DATA_OPERATION_GET, widgetCursor, value);
        return true;
    }
    return false;
}

////////////////////////////////////////////////////////////////////////////////

static bool g_isEncoderEnabledInActivePage;
uint32_t g_focusEditValueChangedTime;

// a field the encoder changes
static bool isEncoderFieldWidget(const WidgetCursor &widgetCursor) {
    // the encoder changes numbers only: a text Input is edited on the keypad
    if (widgetCursor.widget->type == WIDGET_TYPE_INPUT && !(((const InputWidget *)widgetCursor.widget)->flags & INPUT_WIDGET_TYPE_NUMBER)) {
        return false;
    }

    auto action = getWidgetAction(widgetCursor);
    return (
        g_deviceAppContext.isWidgetActionEnabled(widgetCursor) &&
        (action == ACTION_ID_EDIT || action == ACTION_ID_EDIT_VALUE || action == ACTION_ID_SCROLL)
    ) || widgetCursor.widget->type == WIDGET_TYPE_INPUT && widgetCursor.widget->action == ACTION_ID_NONE;
}

// a List, Grid or scrolling Container that can scroll: the encoder scrolls it
static bool isEncoderListWidget(const WidgetCursor &widgetCursor) {
    return isTouchScrollableList(widgetCursor) && !isEncoderFieldWidget(widgetCursor);
}

// The widgets that take the encoder focus: the fields, then the lists (the
// first field gets the focus when a page is shown).
static bool isEncoderEnabledForWidget(const WidgetCursor &widgetCursor) {
    return isEncoderFieldWidget(widgetCursor) || isEncoderListWidget(widgetCursor);
}

static bool g_focusCursorIsEnabled;
static int16_t g_focusCursorAction;

static void isEnabledFocusCursorStep() {
    const WidgetCursor& widgetCursor = g_widgetCursor;

    if (isEncoderEnabledForWidget(widgetCursor)) {
        if (g_focusCursor == widgetCursor && g_focusDataId == widgetCursor.widget->data) {
            g_focusCursorIsEnabled = true;
            auto action = getWidgetAction(widgetCursor);
            g_focusCursorAction = action;
        }
    }
}

static int g_scrollFocusLines;
static bool g_focusIsList;

static void scrollFocusListStep() {
    const WidgetCursor& widgetCursor = g_widgetCursor;

    if (g_focusCursor == widgetCursor && g_focusDataId == widgetCursor.widget->data && isEncoderListWidget(widgetCursor)) {
        g_focusIsList = true;
        if (g_scrollFocusLines != 0) {
            scrollList(widgetCursor, g_scrollFocusLines);
        }
    }
}

// The focused widget is a list: scrolls it by lines (0: doesn't move it).
static bool scrollFocusList(int lines) {
    g_scrollFocusLines = lines;
    g_focusIsList = false;
    g_findEnclosingScrollLists.count = 0;
    g_findClipRect = Rect();
    forEachWidget(scrollFocusListStep);
    return g_focusIsList;
}

bool isFocusOnList() {
    return isEncoderEnabledInActivePage() && scrollFocusList(0);
}

// the focused widget (g_focusCursor, g_focusDataId) is on the page and the
// encoder can edit it
static bool isFocusCursorEnabled() {
    g_focusCursorIsEnabled = false;
    g_focusCursorAction = ACTION_ID_NONE;
    forEachWidget(isEnabledFocusCursorStep);
    return g_focusCursorIsEnabled;
}

void isEncoderEnabledInActivePageCheckWidget() {
    const WidgetCursor& widgetCursor = g_widgetCursor;

    if (widgetCursor.isPage()) {
        g_isEncoderEnabledInActivePage = false;
    } else if (isEncoderEnabledForWidget(widgetCursor)) {
        g_isEncoderEnabledInActivePage = true;
    }
}

static void testIsEncoderEnabledInActivePage() {
    // encoder is enabled if active page contains widget with "edit" action
    g_isEncoderEnabledInActivePage = false;
    forEachWidget(isEncoderEnabledInActivePageCheckWidget);
	
	if (!isFocusCursorEnabled()) {
		moveToNextFocusCursor(false);
	}
}

bool isEncoderEnabledInActivePage() {
    return g_isEncoderEnabledInActivePage;
}

////////////////////////////////////////////////////////////////////////////////

static void doUnlockFrontPanel() {
    popPage();

    persist_conf::lockFrontPanel(false);
	g_deviceAppContext.infoMessage("Front panel is unlocked!");
}

static void checkPasswordToUnlockFrontPanel() {
    checkPassword("Password: ", persist_conf::PASSWORD_TYPE_SYSTEM, doUnlockFrontPanel);
}

void lockFrontPanel() {
    persist_conf::lockFrontPanel(true);
	g_deviceAppContext.infoMessage("Front panel is locked!");
}

void unlockFrontPanel() {
    if (persist_conf::isPasswordSet(persist_conf::PASSWORD_TYPE_SYSTEM)) {
        checkPasswordToUnlockFrontPanel();
    } else {
        persist_conf::lockFrontPanel(false);
		g_deviceAppContext.infoMessage("Front panel is unlocked!");
    }
}

bool isFrontPanelLocked() {
    return eez::g_rlState != eez::RL_STATE_LOCAL;
}

////////////////////////////////////////////////////////////////////////////////

Image g_customLogo;

void loadCustomLogo() {
    // the area of the custom_bitmap widget of the welcome page
    static const uint32_t CONF_MAX_LOGO_WIDTH = SCREEN_WIDTH;
    static const uint32_t CONF_MAX_LOGO_HEIGHT = 208;

    if (imageDecode("/logo.jpg", &g_customLogo) != IMAGE_DECODE_OK || g_customLogo.width > CONF_MAX_LOGO_WIDTH || g_customLogo.height > CONF_MAX_LOGO_HEIGHT) {
        if (imageDecode("/logo.bmp", &g_customLogo) != IMAGE_DECODE_OK || g_customLogo.width > CONF_MAX_LOGO_WIDTH || g_customLogo.height > CONF_MAX_LOGO_HEIGHT) {
            g_customLogo.pixels = nullptr;
        }
    }

}

////////////////////////////////////////////////////////////////////////////////

void showWelcomePage() {
    g_autoRecallExecuted = false;
    if (!platform::isSafeMode()) {
        loadCustomLogo();
    }
    showPage(PAGE_ID_WELCOME);
}

void showEnteringStandbyPage() {
    showPage(PAGE_ID_ENTERING_STANDBY);
}

void showStandbyPage() {
    showPage(PAGE_ID_STANDBY);
}

void showSavingPage() {
    showPage(PAGE_ID_SAVING);
}

void showShutdownPage() {
    showPage(PAGE_ID_SHUTDOWN);
}

////////////////////////////////////////////////////////////////////////////////

void areYouSure(void (*yes_callback)()) {
	g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO, "Are you sure?", yes_callback, 0, 0);
}

void areYouSureWithMessage(const char *message, void (*yes_callback)(), void (*no_callback)(), void (*cancel_callback)()) {
	g_deviceAppContext.yesNoDialog(PAGE_ID_ARE_YOU_SURE_WITH_MESSAGE, message, yes_callback, no_callback, cancel_callback);
}

////////////////////////////////////////////////////////////////////////////////

void showMainPage() {
    showPage(PAGE_ID_MAIN);
}

bool hideScriptGui() {
    if (!scripting::g_backgroundAllowed) {
        g_deviceAppContext.infoMessage("This script doesn't allow running in the background");
        return false;
    }
    scripting::hideGui();
    return true;
}

// The front panel buttons (user switch 4 with the Home action, Home of a
// keyboard). From the GUI of the running script they go to the main page.
void goBack() {
    if (scripting::isGuiActive()) {
        hideScriptGui();
        return;
    }

    if (getNumPagesOnStack() > 1) {
        action_show_previous_page();
    } else if (getActivePageId() != PAGE_ID_MAIN) {
        showMainPage();
    }    
}

////////////////////////////////////////////////////////////////////////////////

static int g_findNextFocusCursorState = 0;
static WidgetCursor g_nextFocusCursor = 0;
static uint16_t g_nextFocusDataId = DATA_ID_NONE;
static bool g_nextFocusIsList;
// the second pass: the lists after the fields
static bool g_findNextFocusList;

void findNextFocusCursor() {
    const WidgetCursor& widgetCursor = g_widgetCursor;

    if (g_findNextFocusList ? isEncoderListWidget(widgetCursor) : isEncoderFieldWidget(widgetCursor)) {
        if (g_findNextFocusCursorState == 0) {
            g_nextFocusCursor = widgetCursor;
            g_nextFocusDataId = widgetCursor.widget->data;
            g_nextFocusIsList = g_findNextFocusList;
            g_findNextFocusCursorState = 1;
        }

        if (g_findNextFocusCursorState == 1) {
            if (g_focusCursor == widgetCursor && g_focusDataId == widgetCursor.widget->data) {
                g_findNextFocusCursorState = 2;
            }
        } else if (g_findNextFocusCursorState == 2) {
            g_nextFocusCursor = widgetCursor;
            g_nextFocusDataId = widgetCursor.widget->data;
            g_nextFocusIsList = g_findNextFocusList;
            g_findNextFocusCursorState = 3;
        }
    }
}

// set when the focus moved or the encoder changed the focused value: the
// focused widget is scrolled into view in the next tickFocus (not in every
// frame, so it can be scrolled away by touch)
static bool g_scrollFocusIntoView;

// The focus chain: the fields, then the lists, each in the order of the page.
// byPress: the encoder press moves the focus; otherwise the focus goes to the
// first widget of the chain (the focused widget isn't on the page), hidden if
// that is a list (a page without a field).
static void moveToNextFocusCursor(bool byPress) {
    g_findNextFocusCursorState = 0;
    g_findNextFocusList = false;
    forEachWidget(findNextFocusCursor);
    if (g_findNextFocusCursorState != 3) {
        g_findNextFocusList = true;
        forEachWidget(findNextFocusCursor);
        g_findNextFocusList = false;
    }
    if (g_findNextFocusCursorState > 0) {
        bool moved = g_focusCursor != g_nextFocusCursor || g_focusDataId != g_nextFocusDataId;
        if (moved) {
            g_scrollFocusIntoView = true;
        }
        g_focusCursor = g_nextFocusCursor;
        g_focusDataId = g_nextFocusDataId;
        if (!byPress) {
            g_focusHidden = g_nextFocusIsList;
        } else if (moved) {
            g_focusHidden = false;
        }
        if (byPress && moved && !g_nextFocusIsList) {
            g_showEncoderStep = true;
        }
    }
}

static void scrollFocusIntoViewStep() {
    const WidgetCursor &widgetCursor = g_widgetCursor;
    if (g_focusCursor == widgetCursor && g_focusDataId == widgetCursor.widget->data) {
        scrollIntoView(widgetCursor);
    }
}

// the focused widget in the Lists and scrolling Containers it is in
static void scrollFocusIntoView() {
    if (!g_scrollFocusIntoView) {
        return;
    }
    g_scrollFocusIntoView = false;
    if (!isEncoderEnabledInActivePage()) {
        return;
    }
    g_findEnclosingScrollLists.count = 0;
    g_findClipRect = Rect();
    forEachWidget(scrollFocusIntoViewStep);
}

void onEncoder(int counter, bool clicked) {
    if (g_shutdownInProgress || isFrontPanelLocked()) {
        return;
    }

    uint32_t tickCount = millis();

    // wait for confirmation of changed value ...
    if (isFocusChanged() && tickCount - g_focusEditValueChangedTime >= ENCODER_CHANGE_TIMEOUT * 1000L) {
        // ... on timeout discard changed value
        g_focusEditValue = Value();
    }

    int activePageId = getActivePageId();
    Page *activePage = getActivePage();

    if (counter != 0) {
#if defined(EEZ_PLATFORM_SIMULATOR)
        if (g_focusCursorAction == ACTION_ID_SCROLL) {
            counter = -counter;
        }
#endif

        bool encoderEnabled = isEncoderEnabledInActivePage();

        // The focused list scrolls (not under a toast or a popup), it is never
        // edited as a value.
        bool focusIsList = false;
        if (encoderEnabled) {
            int lines = 0;
            if (!g_deviceAppContext.isActivePageInternal()) {
#if defined(EEZ_PLATFORM_SIMULATOR)
                // the mouse wheel turned toward the user (the encoder turned
                // counterclockwise) scrolls toward the end, as in other programs
                lines = -counter;
#else
                // clockwise toward the end
                lines = counter;
#endif
            }
            focusIsList = scrollFocusList(lines);
        }

        Value value;
        if (encoderEnabled && !focusIsList) {
            if (persist_conf::devConf.encoderConfirmationMode && g_focusEditValue.getType() != VALUE_TYPE_UNDEFINED) {
                value = g_focusEditValue;
            } else {
                value = getEditValue(g_focusCursor, g_focusDataId);
            }
        }
        // the encoder changes a number only (a string set as a number would be
        // read as a pointer by the data)
        if (encoderEnabled && !focusIsList && (value.isFloat() || value.isDouble() || value.isInt32OrLess())) {
            g_scrollFocusIntoView = true;

            float min = getMin(g_focusCursor, g_focusDataId).toFloat();
            float max = getMax(g_focusCursor, g_focusDataId).toFloat();
            
            float newValue = edit_mode_step::getEncoderValue(value.toFloat(), counter, min, max);
            if (getAllowZero(g_focusCursor, g_focusDataId) && newValue < value.toFloat() && newValue < min) {
                newValue = 0;
            } else {
                newValue = clamp(newValue, min, max);
            }            

            Value limitValue = getLimit(g_focusCursor, g_focusDataId);
            if (limitValue.getType() == VALUE_TYPE_FLOAT) {
                float limit = limitValue.getFloat();
                if (newValue > limit && value.toFloat() < limit) {
                    newValue = limit;
                }
            }

            // with the options of the edited value: the decimals of a module
            // field (its resolution) stay while the new value is shown
            if (persist_conf::devConf.encoderConfirmationMode) {
                g_focusEditValue = Value(newValue, value.getUnit(), value.getOptions());
                g_focusEditValueChangedTime = millis();
            } else {
                set(g_focusCursor, g_focusDataId, Value(newValue, value.getUnit(), value.getOptions()));
            }
        }

        if (activePageId == PAGE_ID_NUMERIC_KEYPAD) {
            ((DeviceNumericKeypad *)getActiveKeypad())->onEncoder(counter);
        }
#if defined(EEZ_PLATFORM_SIMULATOR)
        else if (activePageId == PAGE_ID_FRONT_PANEL_NUMERIC_KEYPAD) {
            ((DeviceNumericKeypad *)getActiveKeypad())->onEncoder(counter);
        }
#endif
        else if (activePage) {
            activePage->onEncoder(counter);
        }
    }

    if (clicked) {
        if (trigger::isInitiated(trigger::SOURCE_MANUAL)) {
            action_trigger_generate_manual();
        } else if (isEncoderEnabledInActivePage()) {
            if (isFocusChanged()) {
                // confirmation
                set(g_focusCursor, g_focusDataId, g_focusEditValue);
                g_focusEditValue = Value();
            } else {
                moveToNextFocusCursor(true);
            }

            sound::playClick();
        } else {
            int activePageId = getActivePageId();
            if (activePageId == PAGE_ID_NUMERIC_KEYPAD) {
                ((DeviceNumericKeypad *)getActiveKeypad())->onEncoderClicked();
            }
#if defined(EEZ_PLATFORM_SIMULATOR)
            else if (activePageId == PAGE_ID_FRONT_PANEL_NUMERIC_KEYPAD) {
                ((DeviceNumericKeypad *)getActiveKeypad())->onEncoderClicked();
            }
#endif
            else if (activePage) {
                activePage->onEncoderClicked();
            }
        }
    }
}

////////////////////////////////////////////////////////////////////////////////

static void initiateTrigger() {
    int powerChannelIndex = -1;
    int err = trigger::initiate(&powerChannelIndex);
    if (err) {
        scpiErrorMessage(err, powerChannelIndex);
    }
}

void triggerManually() {
    if (trigger::isActive() || trigger::isInitiated() || trigger::isTriggered()) {
        trigger::abort();
    } else if (trigger::isIdle()) {
        initiateTrigger();
    }
}

bool isExternalPageOnStack() {
	return g_deviceAppContext.isExternalPageOnStack();
}

} // namespace gui
} // namespace eez

////////////////////////////////////////////////////////////////////////////////

namespace eez {
namespace gui {

void stateManagmentHook() {
#if defined(EEZ_PLATFORM_SIMULATOR)
    g_frontPanelAppContext.stateManagment();
#endif
    g_deviceAppContext.stateManagment();

	// before the flow tick of the frame (guiTick ticks the flow after this
	// hook), which deletes the stopped flow states
	modules::updateFlowsAfterError();
	modules::reloadPendingModules();

	// the Date functions of the flows use the time zone of the OS (its offset
	// now, the daylight saving time included) and the BB3+ format setting
	int utcOffsetMinutes = datetime::getUtcOffsetMinutes();
	flow::date::g_timeZone = (utcOffsetMinutes / 60) * 100 + utcOffsetMinutes % 60;
	flow::date::g_dstRule = flow::date::DST_RULE_OFF;
	flow::date::g_localeFormat = (flow::date::Format)persist_conf::devConf.dateTimeFormat;

	// the script assets that no flow state uses after the previous flow tick
	freeRetiredScriptAssets();
	// and what the module reloads replaced
	modules::freeRetiredModuleData();

}

// the next smaller font of the type scale, for a text that doesn't fit
static bool styleGetSmallerFontHook(font::Font &font) {
    static const struct {
        int fontId;
        int smallerFontId;
    } SMALLER_FONTS[] = {
        { FONT_ID_ROBOTO_CONDENSED_MEDIUM46, FONT_ID_ROBOTO_CONDENSED_MEDIUM29 },
        { FONT_ID_ROBOTO_CONDENSED_MEDIUM29, FONT_ID_ROBOTO_CONDENSED_MEDIUM18 },
        { FONT_ID_ROBOTO_CONDENSED_MEDIUM18, FONT_ID_ROBOTO_CONDENSED_MEDIUM14 },
        { FONT_ID_ROBOTO_CONDENSED_MEDIUM14, FONT_ID_ROBOTO_CONDENSED_MEDIUM11 },
        { FONT_ID_ROBOTO_MEDIUM20, FONT_ID_ROBOTO_MEDIUM17 },
        { FONT_ID_ROBOTO_MEDIUM17, FONT_ID_ROBOTO_MEDIUM14 },
        { FONT_ID_ROBOTO_MEDIUM14, FONT_ID_ROBOTO_CONDENSED_MEDIUM14 },
        { FONT_ID_ROBOTO_REGULAR17, FONT_ID_ROBOTO_REGULAR12 },
    };
    for (const auto &smaller : SMALLER_FONTS) {
        if (font.fontData == getFontData(smaller.fontId)) {
            font.fontData = getFontData(smaller.smallerFontId);
            return true;
        }
    }
    return false;
}

////////////////////////////////////////////////////////////////////////////////

static EventQueuePage g_EventQueuePage;
static SysSettingsDateTimePage g_SysSettingsDateTimePage;
static SysSettingsEthernetPage g_SysSettingsEthernetPage;
static SysSettingsMqttPage g_SysSettingsMqttPage;
static SysSettingsTriggerPage g_SysSettingsTriggerPage;
static SysSettingsIOPinsPage g_SysSettingsIOPinsPage;
static SysSettingsEncoderPage g_SysSettingsEncoderPage;
static UserProfilesPage g_UserProfilesPage;
static file_manager::FileBrowserPage g_FileBrowserPage;
static SysSettingsRampAndDelayPage g_sysSettingsRampAndDelayPage;
static SysSettingsTrackingPage g_sysSettingsTrackingPage;
static LabelsAndColorsPage g_LabelsAndColorsPage;

////////////////////////////////////////////////////////////////////////////////

Page *getPageFromIdHook(int pageId) {
    Page *page = nullptr;

    switch (pageId) {
    case PAGE_ID_EVENT_QUEUE:
        page = &g_EventQueuePage;
        break;
    case PAGE_ID_SYS_SETTINGS_DATE_TIME:
        page = &g_SysSettingsDateTimePage;
        break;
    case PAGE_ID_SYS_SETTINGS_ETHERNET:
        page = &g_SysSettingsEthernetPage;
        break;
    case PAGE_ID_SYS_SETTINGS_MQTT:
        page = &g_SysSettingsMqttPage;
        break;
    case PAGE_ID_SYS_SETTINGS_TRIGGER:
        page = &g_SysSettingsTriggerPage;
        break;
    case PAGE_ID_SYS_SETTINGS_IO:
        page = &g_SysSettingsIOPinsPage;
        break;
    case PAGE_ID_SYS_SETTINGS_ENCODER:
        page = &g_SysSettingsEncoderPage;
        break;
    case PAGE_ID_USER_PROFILES:
    case PAGE_ID_USER_PROFILE_0_SETTINGS:
    case PAGE_ID_USER_PROFILE_SETTINGS:
        page = &g_UserProfilesPage;
        break;
    case PAGE_ID_FILE_BROWSER:
        page = &g_FileBrowserPage;
        break;
    case PAGE_ID_SYS_SETTINGS_RAMP_AND_DELAY:
        page = &g_sysSettingsRampAndDelayPage;
        break;
    case PAGE_ID_SYS_SETTINGS_TRACKING:
        page = &g_sysSettingsTrackingPage;
        break;
    case PAGE_ID_SYS_SETTINGS_LABELS_AND_COLORS:
        page = &g_LabelsAndColorsPage;
        break;
    case PAGE_ID_DLOG_PARAMS:
        page = dlog_record::getParamsPage();
        break;
    case PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR:
        page = function_generator::g_pFunctionGeneratorPage;
        break;
	case PAGE_ID_SYS_SETTINGS_FUNCTION_GENERATOR_SELECT_CHANNELS:
		page = function_generator::g_pFunctionGeneratorSelectChannelsPage;
		break;
	default:
        page = getChannelCalibrationPage(pageId);
        break;
    }

    if (page) {
        page->pageAlloc();
    }

    return page;
}

// the dlog legend labels have the colors of their traces
uint16_t overrideStyleColorHook(const WidgetCursor &widgetCursor, const Style *style) {
    if (widgetCursor.widget->type == WIDGET_TYPE_TEXT && widgetCursor.widget->data == DATA_ID_DLOG_VISIBLE_VALUE_LABEL) {
        return dlog_view::getLegendLabelColor(widgetCursor);
    }
    return style->color;
}

// COLOR_ID_CHANNEL1 and COLOR_ID_CHANNEL1_TEXT are the colors of the selected
// slot or channel, the color rules are in labels-and-colors.h
uint16_t transformColorHook(uint16_t color) {
    if (color == COLOR_ID_CHANNEL1 || color == COLOR_ID_CHANNEL1_TEXT) {
        int slotIndex = hmi::g_selectedSlotIndex;
        if (slotIndex >= 0 && slotIndex < NUM_SLOTS) {
            int channelIndex = hmi::g_selectedChannelIndex;
            int colorOffset = channelIndex >= 0 ?
                labels_and_colors::getChannelColorOffset(ChannelAddress{slotIndex, channelIndex}) :
                labels_and_colors::getSlotColorOffset(slotIndex);
            return color + colorOffset;
        }
    } else if (color == COLOR_ID_LABELS_AND_COLORS_PAGE_SLOT_COLOR) {
        return COLOR_ID_CHANNEL1 + LabelsAndColorsPage::getEditedSlotColorOffset(hmi::g_selectedSlotIndex);
    } else if (color == COLOR_ID_LABELS_AND_COLORS_PAGE_SLOT_COLOR_TEXT) {
        return COLOR_ID_CHANNEL1_TEXT + LabelsAndColorsPage::getEditedSlotColorOffset(hmi::g_selectedSlotIndex);
    } else if (color == COLOR_ID_PICK_COLOR) {
        return COLOR_ID_CHANNEL1 + LabelsAndColorsPage::g_colorIndex;
    }
    return color;
}

AppContext *getAppContextFromId(int16_t id) {
    if (id == APP_CONTEXT_ID_DEVICE) {
        return &g_deviceAppContext;
    }

#if defined(EEZ_PLATFORM_SIMULATOR)
    if (id == APP_CONTEXT_ID_SIMULATOR_FRONT_PANEL) {
        return &g_frontPanelAppContext;
    }
#endif

    return nullptr;
}

void onGuiQueueMessageHook(uint8_t type, int16_t param) {
	if (type == GUI_QUEUE_MESSAGE_FLOW_START) {
		scripting::startFlowScript();
	} else if (type == GUI_QUEUE_MESSAGE_FLOW_STOP) {
		scripting::stopFlowScript();
	} else if (type == GUI_QUEUE_MESSAGE_UNLOAD_SCRIPT_EXTERNAL_ASSETS) {
        unloadScriptExternalAssets();
    } else if (type == GUI_QUEUE_MESSAGE_TYPE_USER_PROFILES_PAGE_ASYNC_OPERATION_FINISHED) {
        g_UserProfilesPage.onAsyncOperationFinished(param);
    } else if (type == GUI_QUEUE_MESSAGE_TYPE_SHOW_TEXT_INPUT) {
        g_deviceAppContext.doShowTextInput();
    } else if (type == GUI_QUEUE_MESSAGE_TYPE_SHOW_NUMBER_INPUT) {
        g_deviceAppContext.doShowNumberInput();
    } else if (type == GUI_QUEUE_MESSAGE_TYPE_SHOW_INTEGER_INPUT) {
        g_deviceAppContext.doShowIntegerInput();
    } else if (type == GUI_QUEUE_MESSAGE_TYPE_SHOW_MENU_INPUT) {
        g_deviceAppContext.doShowMenuInput();
    } else if (type == GUI_QUEUE_MESSAGE_TYPE_SHOW_SELECT) {
        g_deviceAppContext.doShowSelect();
    } else if (type == GUI_QUEUE_MESSAGE_TYPE_DIALOG_OPEN) {
        g_deviceAppContext.dialogOpen(nullptr);
    } else if (type == GUI_QUEUE_MESSAGE_TYPE_DIALOG_CLOSE) {
        g_deviceAppContext.dialogClose();
    } else if (type == GUI_QUEUE_MESSAGE_TYPE_SHOW_ASYNC_OPERATION_IN_PROGRESS) {
        g_deviceAppContext.doShowAsyncOperationInProgress();
    } else if (type == GUI_QUEUE_MESSAGE_TYPE_HIDE_ASYNC_OPERATION_IN_PROGRESS) {
        g_deviceAppContext.doHideAsyncOperationInProgress();
    } else if (type == GUI_QUEUE_MESSAGE_TYPE_MODULE_RESYNC) {
        if (param >= 0 && param < NUM_SLOTS) {
            g_slots[param]->resync();
        }
    } else if (type == GUI_QUEUE_MESSAGE_TYPE_ASK_TO_INSTALL_UPDATE) {
        askToInstallUpdate();
    } else if (type == GUI_QUEUE_MESSAGE_TYPE_OS_SETTINGS_FINISHED) {
        os_settings::onFinished();
    } else if (type == GUI_QUEUE_MESSAGE_KEY_DOWN) {
        keyboard::onKeyDown((uint16_t)param);
    } else if (type == GUI_QUEUE_MESSAGE_SCRIPT_GUI) {
        scripting::onScriptGuiMessage((uint32_t)param);
    }
}

float getDefaultAnimationDurationHook() {
    return persist_conf::devConf.animationsDuration;
}

void executeExternalActionHook(const WidgetCursor &widgetCursor, int16_t actionId, void *param) {
    // a native action of the GUI of a script
    if (scripting::scriptGuiExecuteAction(widgetCursor, actionId)) {
        return;
    }
    if (widgetCursor.flowState && scripting::isFlowRunning()) {
        scripting::executeFlowAction(widgetCursor, actionId, param);
    } else {
        g_externalActionWidgetCursor = widgetCursor;
        g_externalActionId = actionId;
    }
}

void externalDataHook(int16_t dataId, DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    // a native variable of the GUI of a script
    if (scripting::scriptGuiDataOperation(dataId, operation, widgetCursor, value)) {
        return;
    }
    if (widgetCursor.flowState && scripting::isFlowRunning()) {
        scripting::dataOperation(dataId, operation, widgetCursor, value);
    } else {
        if (dataId < 0) {
            dataId = -dataId;
        }
        dataId--;
        if ((uint16_t)dataId < MAX_NUM_EXTERNAL_DATA_ITEM_VALUES) {
            if (operation == DATA_OPERATION_GET) {
                value = g_externalDataItemValues[dataId].value;
            }
        }
    }
}

bool activePageHasBackdropHook() {
    if (getActivePageId() == INTERNAL_PAGE_ID_TOAST_MESSAGE || getActivePageId() == PAGE_ID_ASYNC_OPERATION_IN_PROGRESS) {
        return false;
    }
    return true;
}

OnTouchFunctionType getWidgetTouchFunctionHook(const WidgetCursor &widgetCursor) {
    if (widgetCursor.widget->data == DATA_ID_KEYPAD_TEXT) {
        return eez::gui::onKeypadTextTouch;
    }
    return nullptr;
}

bool isEventHandlingDisabledHook() {
    return g_shutdownInProgress;
}

} // namespace gui
} // namespace eez

////////////////////////////////////////////////////////////////////////////////

namespace eez {
namespace gui {

int getExtraLongTouchActionHook() {
    return ACTION_ID_NONE;
}

// the encoder closes a toast without an action (a toast with an action, e.g.
// the error message box of a flow with its Close button, is not closed by the
// encoder)
void toastMessagePageOnEncoderHook(ToastMessagePage *toast, int counter) {
    if (!toast->hasAction()) {
		toast->appContext->popPage();
    }
}

////////////////////////////////////////////////////////////////////////////////

void initHooks() {
    g_hooks.getExtraLongTouchAction = getExtraLongTouchActionHook;
    g_hooks.getDefaultAnimationDuration = getDefaultAnimationDurationHook;
    g_hooks.executeExternalAction = executeExternalActionHook;
    g_hooks.externalData = externalDataHook;
    g_hooks.resolveExternalPage = resolveExternalPageHook;
    g_hooks.getWidgetTouchFunction = getWidgetTouchFunctionHook;
    g_hooks.getPageFromId = getPageFromIdHook;
    g_hooks.setFocusCursor = setFocusCursor;
    g_hooks.stateManagment = stateManagmentHook;
    g_hooks.activePageHasBackdrop = activePageHasBackdropHook;
    g_hooks.isEventHandlingDisabled = isEventHandlingDisabledHook;
    g_hooks.overrideStyleColor = overrideStyleColorHook;
    g_hooks.transformColor = transformColorHook;
    g_hooks.styleGetSmallerFont = styleGetSmallerFontHook;
    g_hooks.getSelectedThemeIndex = display::getSelectedThemeIndexHook;
    g_hooks.turnOnDisplayStart = display::turnOnDisplayStartHook;
    g_hooks.turnOnDisplayTick = display::turnOnDisplayTickHook;
    g_hooks.turnOffDisplayStart = display::turnOffDisplayStartHook;
    g_hooks.turnOffDisplayTick = display::turnOffDisplayTickHook;
    g_hooks.toastMessagePageOnEncoder = toastMessagePageOnEncoderHook;
    g_hooks.onGuiQueueMessage = onGuiQueueMessageHook;
    g_hooks.onDisplayFrame = push::onDisplayFrame;
}

} // gui
} // eez

////////////////////////////////////////////////////////////////////////////////
