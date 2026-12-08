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
    if (g_isLongTouch) {
        lockFrontPanel();
    }
}

void action_sys_front_panel_unlock() {
    if (g_isLongTouch) {
        unlockFrontPanel();
    }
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

// The user switches 1-3 toggle the main menu, the slot view configuration and
// the settings page of the first slot of the main page: the page is closed if
// it is shown, otherwise it replaces the page of another of these switches or
// is opened from the main page. From any other page the switch goes back.

static bool isUserSwitchPage(int pageId) {
    return pageId == PAGE_ID_MAIN_MENU || pageId == PAGE_ID_SLOT_VIEW_CONFIGURATION || isSlotSettingsPage(pageId);
}

// Back to the main page. A slot settings page opened from the main menu is
// the only page on the stack.
static void closeUserSwitchPage() {
    if (getNumPagesOnStack() > 1) {
        popPage();
    } else {
        showMainPage();
    }
}

// isShown: the page of the switch is the active page. Returns true if the
// switch opens its page.
static bool toggleUserSwitchPage(bool isShown) {
    int activePageId = getActivePageId();
    if (isShown) {
        closeUserSwitchPage();
        return false;
    }

    if (isUserSwitchPage(activePageId)) {
        closeUserSwitchPage();
        return true;
    }

    if (activePageId != PAGE_ID_MAIN) {
        goBack();
        return false;
    }

    return true;
}

void action_user_switch1_clicked() {
    if (toggleUserSwitchPage(getActivePageId() == PAGE_ID_MAIN_MENU)) {
        pushPage(PAGE_ID_MAIN_MENU);
    }
}

void action_user_switch2_clicked() {
    if (toggleUserSwitchPage(getActivePageId() == PAGE_ID_SLOT_VIEW_CONFIGURATION)) {
        pushPage(PAGE_ID_SLOT_VIEW_CONFIGURATION);
    }
}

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

void action_user_switch3_clicked() {
    int slotIndex;
    if (isNextSlotSettingsClick()) {
        slotIndex = getNextShownModuleSlot(g_userSwitch3SlotIndex);
        if (slotIndex == -1) {
            g_userSwitch3SlotIndex = -1;
            closeUserSwitchPage();
            return;
        }
    } else {
        g_userSwitch3SlotIndex = -1;
        if (!toggleUserSwitchPage(isSlotSettingsPage(getActivePageId()))) {
            return;
        }
        slotIndex = getNextShownModuleSlot(-1);
        if (slotIndex == -1) {
            return;
        }
    }

    showSlotSettings(slotIndex);
    g_userSwitch3SlotIndex = slotIndex;
    g_userSwitch3ClickTime = millis();
    g_userSwitch3InputCount = getUserInputCount();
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
        gui::edit_mode_step::switchToNextEncoderMode();
		refreshScreen();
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
