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

#include <bb3/firmware.h>
#include <bb3/hmi.h>
#include <bb3/system.h>
#include <bb3/io_pins.h>
#include <bb3/persist_conf.h>
#include <bb3/power_channels.h>
#include <bb3/trigger.h>
#include <bb3/module/module-gui.h>
#include <bb3/scripting/scripting.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/edit_mode.h>
#include <bb3/gui/page_sys_settings.h>
#include <bb3/gui/screenshot.h>

#include <bb3/gui/document.h>

// The actions of the pages that have no code of their own: the general page
// actions (back, set, discard), the main menu, the standby menu and the user
// switches. The actions of the other pages are next to their code.

using namespace eez::gui;

namespace eez {
namespace gui {

const char *g_discardMessage = "All changes will be lost.";

void action_pop_page() {
    popPage();
}

void action_show_previous_page() {
    Page *page = getActivePage();
    if (page && page->getDirty()) {
        areYouSureWithMessage(g_discardMessage, popPage);
    } else {
        popPage();
    }
}

void action_show_main_page() {
	Page *page = getActivePage();
	if (page && page->getDirty()) {
		areYouSureWithMessage(g_discardMessage, showMainPage);
	}
	else {
		showMainPage();
	}
}

void action_set() {
    ((SetPage *)getActivePage())->set();
}

static void discard() {
	((SetPage *)getActivePage())->discard();
}

void action_discard() {
	Page *page = getActivePage();
	if (page) {
        if (page->getDirty() && page->showAreYouSureOnDiscard()) {
            areYouSureWithMessage(g_discardMessage, discard);
        } else {
            discard();
        }
	}
}

void action_edit_field() {
    ((SetPage *)getActivePage())->edit();
}

void action_trigger_manually() {
    triggerManually();
}

void action_trigger_generate_manual() {
    trigger::generateTrigger(trigger::SOURCE_MANUAL, false);
}

void action_sys_front_panel_lock() {
    lockFrontPanel();
}

void action_sys_front_panel_unlock() {
    unlockFrontPanel();
}

void action_show_reset_and_power_menu() {
    pushPage(PAGE_ID_RESET_AND_POWER_MENU);
}

void action_reset() {
    popPage();
    eez::reset();
}

void action_stand_by() {
    popPage();
    eez::standBy();
}

void action_restart() {
    popPage();
    g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO, "Do you want to restart?", eez::restart, nullptr, nullptr);
}

void action_reboot() {
    popPage();
    g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO, "Do you want to reboot?", eez::reboot, nullptr, nullptr);
}

void action_shutdown() {
    popPage();
	g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO, "Do you want to shutdown?", eez::powerOff, nullptr, nullptr);
}

void action_turn_display_off() {
    popPage();
    persist_conf::setDisplayState(0);
}

// The user switches 1-3 and their pages: the main menu, the slot view
// configuration and the settings of the first slot the main page shows. While
// the page of the switch is on the page stack, a click goes back one page, to
// the main page at the end. User switch 1 goes back the same way from the
// pages opened from the main menu, which closed then: from the first of them
// back to the main menu. Otherwise the click goes back to the main page at
// once and shows the page of the switch there. A page with unsaved changes
// asks first, "No" stays on it.
//
// The main menu and the settings of a slot are also opened from the main page
// and closed by the page swipes (app_context.cpp). When a click shows one of
// them, or closes the one that is alone over the main page, the screens move
// as with that swipe: user switches 1 and 3 and the swipes look the same.

// User switch 3 clicked again within 2 s, without a touch of the display or
// the encoder in between, shows the settings of the next slot the main page
// shows, and after the last one the main page.
static const uint32_t NEXT_SLOT_SETTINGS_CLICK_MS = 2000;

// the slot whose settings user switch 3 showed last, -1 if none
static int g_userSwitch3SlotIndex = -1;
static uint32_t g_userSwitch3ClickTime;
static uint32_t g_userSwitch3InputCount;

static bool isNextSlotSettingsClick() {
    return g_userSwitch3SlotIndex != -1 &&
        isSlotSettingsPage(getActivePageId()) &&
        hmi::g_selectedSlotIndex == g_userSwitch3SlotIndex &&
        millis() - g_userSwitch3ClickTime < NEXT_SLOT_SETTINGS_CLICK_MS &&
        getUserInputCount() == g_userSwitch3InputCount;
}

static void showSlotSettingsOfUserSwitch3(int slotIndex) {
    showSlotSettings(slotIndex);
    g_userSwitch3SlotIndex = slotIndex;
    g_userSwitch3ClickTime = millis();
    g_userSwitch3InputCount = getUserInputCount();
}

enum UserSwitchPage {
    USER_SWITCH_PAGE_NONE,
    USER_SWITCH_PAGE_MAIN_MENU,
    USER_SWITCH_PAGE_SLOT_VIEW_CONFIGURATION,
    USER_SWITCH_PAGE_SLOT_SETTINGS
};

static bool isUserSwitchPageOnStack(UserSwitchPage page) {
    switch (page) {
    case USER_SWITCH_PAGE_MAIN_MENU:
        return isPageOnStack(PAGE_ID_MAIN_MENU);
    case USER_SWITCH_PAGE_SLOT_VIEW_CONFIGURATION:
        return isPageOnStack(PAGE_ID_SLOT_VIEW_CONFIGURATION);
    case USER_SWITCH_PAGE_SLOT_SETTINGS:
        return isSlotSettingsPageOnStack();
    default:
        return false;
    }
}

// The active page is the main menu or the settings of a slot, alone over the
// main page: the page a swipe back closes. side: the side of the main page it
// is on in the page swipes.
static bool isActivePageOfSwipeSide(PageSwipeSide &side) {
    if (getNumPagesOnStack() != 2 || getPreviousPageId() != PAGE_ID_MAIN) {
        return false;
    }
    int activePageId = getActivePageId();
    if (activePageId == PAGE_ID_MAIN_MENU) {
        side = PAGE_SWIPE_SIDE_MAIN_MENU;
        return true;
    }
    if (isSlotSettingsPage(activePageId)) {
        side = PAGE_SWIPE_SIDE_SLOT_SETTINGS;
        return true;
    }
    return false;
}

// opened from the main page
static void showUserSwitchPage(UserSwitchPage page) {
    switch (page) {
    case USER_SWITCH_PAGE_MAIN_MENU:
        pushPage(PAGE_ID_MAIN_MENU);
        break;
    case USER_SWITCH_PAGE_SLOT_VIEW_CONFIGURATION:
        pushPage(PAGE_ID_SLOT_VIEW_CONFIGURATION);
        break;
    case USER_SWITCH_PAGE_SLOT_SETTINGS:
        {
            int slotIndex = getNextShownModuleSlot(-1);
            if (slotIndex != -1) {
                showSlotSettingsOfUserSwitch3(slotIndex);
            }
        }
        break;
    default:
        break;
    }
}

static bool isOnMainPage() {
    return getNumPagesOnStack() == 1 && getActivePageId() == PAGE_ID_MAIN;
}

// back to the page under the active one, to the main page from the only page
// on the stack (a page shown with showPage)
static void closeActivePage() {
    if (getNumPagesOnStack() > 1) {
        popPage();
    } else {
        showMainPage();
    }
}

// The clicked user switch goes back one page or to the main page at once, and
// shows the page when it gets to the main page (kept for the question of a
// page with unsaved changes).
static bool g_userSwitchOnePageBack;
static UserSwitchPage g_userSwitchPageOnMainPage = USER_SWITCH_PAGE_NONE;

// discard: the active page is closed without the question of its unsaved
// changes ("Yes" to it)
static void continueUserSwitchClick(bool discard) {
    PageSwipeSide sideBefore;
    bool swipePageBefore = isActivePageOfSwipeSide(sideBefore);

    while (!isOnMainPage()) {
        if (scripting::isGuiActive()) {
            if (!hideScriptGui()) {
                return;
            }
            continue;
        }

        Page *activePage = getActivePage();
        if (!discard && activePage && activePage->getDirty() && activePage->showAreYouSureOnDiscard()) {
            areYouSureWithMessage(g_discardMessage, [] { continueUserSwitchClick(true); });
            return;
        }
        discard = false;

        closeActivePage();

        if (g_userSwitchOnePageBack) {
            break;
        }
    }

    if (!isOnMainPage()) {
        return;
    }

    showUserSwitchPage(g_userSwitchPageOnMainPage);

    PageSwipeSide side;
    if (isActivePageOfSwipeSide(side)) {
        // the click showed the main menu or the settings of a slot: as the
        // swipe that opens the page
        animatePageSwipeToward(side);
    } else if (swipePageBefore && isOnMainPage()) {
        // the click closed it: as the swipe back from the page
        animatePageSwipeToward(
            sideBefore == PAGE_SWIPE_SIDE_MAIN_MENU ? PAGE_SWIPE_SIDE_SLOT_SETTINGS : PAGE_SWIPE_SIDE_MAIN_MENU
        );
    }
}

static void userSwitchClicked(UserSwitchPage page) {
    if (isUserSwitchPageOnStack(page)) {
        g_userSwitchOnePageBack = true;
        g_userSwitchPageOnMainPage = USER_SWITCH_PAGE_NONE;
    } else if (page == USER_SWITCH_PAGE_MAIN_MENU && isOpenedFromMainMenu()) {
        // the main menu closed when a page was opened from it: back from that
        // page to the main menu
        g_userSwitchOnePageBack = true;
        g_userSwitchPageOnMainPage = page;
    } else {
        g_userSwitchOnePageBack = false;
        g_userSwitchPageOnMainPage = page;
    }
    continueUserSwitchClick(false);
}

void action_user_switch1_clicked() {
    userSwitchClicked(USER_SWITCH_PAGE_MAIN_MENU);
}

void action_user_switch2_clicked() {
    userSwitchClicked(USER_SWITCH_PAGE_SLOT_VIEW_CONFIGURATION);
}

void action_user_switch3_clicked() {
    if (isNextSlotSettingsClick()) {
        int slotIndex = getNextShownModuleSlot(g_userSwitch3SlotIndex);
        if (slotIndex != -1) {
            showSlotSettingsOfUserSwitch3(slotIndex);
            // the settings of the next slot come in as the settings of the
            // first one did
            animatePageSwipeToward(PAGE_SWIPE_SIDE_SLOT_SETTINGS);
            return;
        }
    }

    g_userSwitch3SlotIndex = -1;
    userSwitchClicked(USER_SWITCH_PAGE_SLOT_SETTINGS);
}

void action_user_switch4_clicked() {
	if (g_shutdownInProgress || persist_conf::devConf.displayState == 0) {
		return;
	}

    if (isFrontPanelLocked()) {
		g_deviceAppContext.errorMessage("Front panel is locked!");
        return;
    }

    if (isUserSwitchActionSelectActive()) {
		SelectFromEnumPage::popSelectFromEnumPage();
        return;
    }

    switch (persist_conf::devConf.userSwitchAction) {
    case persist_conf::USER_SWITCH_ACTION_NONE:
        action_select_user_switch_action();
    	break;

    case persist_conf::USER_SWITCH_ACTION_ENCODER_STEP:
        if (getActivePageId() == INTERNAL_PAGE_ID_TOAST_MESSAGE && !((ToastMessagePage *)getActivePage())->hasAction()) {
            popPage();
        }
        gui::edit_mode_step::selectEncoderStep();
        break;

    case persist_conf::USER_SWITCH_ACTION_SCREENSHOT:
        takeScreenshot();
        break;

    case persist_conf::USER_SWITCH_ACTION_MANUAL_TRIGGER:
        action_trigger_generate_manual();
        break;

    case persist_conf::USER_SWITCH_ACTION_OUTPUT_ENABLE:
        // all the power channels off if any is on, otherwise all on
        {
            bool anyEnabled = false;
            for (int i = 0; i < CH_NUM; ++i) {
                if (power_channels::isOutputEnabled(i)) {
                    anyEnabled = true;
                }
            }
            // as the user: the follower of a pair refuses it (its leader
            // switches it)
            for (int i = 0; i < CH_NUM; ++i) {
                if (power_channels::isOk(i)) {
                    power_channels::outputEnable(i, !anyEnabled, true);
                }
            }
        }
        break;

    case persist_conf::USER_SWITCH_ACTION_HOME:
        goBack();
        break;

    case persist_conf::USER_SWITCH_ACTION_INHIBIT:
        io_pins::setIsInhibitedByUser(!io_pins::getIsInhibitedByUser());
        break;

    case persist_conf::USER_SWITCH_ACTION_STANDBY:
    	changePowerState(g_powerIsUp ? false : true);
    	break;
    }
}

} // namespace gui
} // namespace eez
