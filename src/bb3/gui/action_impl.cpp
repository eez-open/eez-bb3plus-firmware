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
#include <bb3/system.h>
#include <bb3/io_pins.h>
#include <bb3/persist_conf.h>
#include <bb3/power_channels.h>
#include <bb3/trigger.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/edit_mode.h>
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

void action_show_stand_by_menu() {
    pushPage(PAGE_ID_STAND_BY_MENU);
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

void action_shutdown() {
    popPage();
	g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO, "Do you want to shutdown?", eez::shutdown, nullptr, nullptr);
}

void action_turn_display_off() {
    popPage();
    persist_conf::setDisplayState(0);
}

// The user switches 1-3 toggle the main menu, the slot view configuration and
// the debug info page: the page is closed if it is shown, otherwise it replaces
// one of the other two pages or is opened from the main page. From any other
// page the switch goes back.
static void toggleUserSwitchPage(int pageId) {
    static const int USER_SWITCH_PAGES[] = { PAGE_ID_MAIN_MENU, PAGE_ID_SLOT_VIEW_CONFIGURATION, PAGE_ID_DEBUG_INFO };

    int activePageId = getActivePageId();
    if (activePageId == pageId) {
        popPage();
        return;
    }

    bool isOtherUserSwitchPage = false;
    for (int otherPageId : USER_SWITCH_PAGES) {
        if (activePageId == otherPageId) {
            isOtherUserSwitchPage = true;
        }
    }

    if (activePageId != PAGE_ID_MAIN && !isOtherUserSwitchPage) {
        goBack();
        return;
    }

    if (isOtherUserSwitchPage) {
        popPage();
    }
    pushPage(pageId);
}

void action_user_switch1_clicked() {
    toggleUserSwitchPage(PAGE_ID_MAIN_MENU);
}

void action_user_switch2_clicked() {
    toggleUserSwitchPage(PAGE_ID_SLOT_VIEW_CONFIGURATION);
}

void action_user_switch3_clicked() {
    toggleUserSwitchPage(PAGE_ID_DEBUG_INFO);
}

void action_user_switch4_clicked() {
	if (g_shutdownInProgress || persist_conf::devConf.displayState == 0) {
		return;
	}

    if (getActivePageId() == PAGE_ID_SYS_SETTINGS_DISPLAY_TEST) {
        popPage();
        return;
    }

    if (isFrontPanelLocked()) {
		g_deviceAppContext.errorMessage("Front panel is locked!");
        return;
    }

    if (SelectFromEnumPage::getActiveSelectEnumDefinition() == g_enumDefinitions[ENUM_DEFINITION_USER_SWITCH_ACTION]) {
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
            for (int i = 0; i < CH_NUM; ++i) {
                if (power_channels::isOk(i)) {
                    power_channels::outputEnable(i, !anyEnabled);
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
