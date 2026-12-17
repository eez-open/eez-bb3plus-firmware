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
#include <bb3/persist_conf.h>
#include <bb3/trigger.h>

#include <bb3/gui/app_context.h>

#include <bb3/gui/document.h>

// The actions of the pages that have no code of their own: the general page
// actions (back, set, discard) and the Reset and power page. The actions of the
// other pages are next to their code.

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
    if (hasChangesToDiscard()) {
        areYouSureWithMessage(g_discardMessage, showMainPage);
    } else {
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
    showMainPage();
    eez::reset();
}

void action_stand_by() {
    showMainPage();
    eez::standBy();
}

void action_restart() {
    showMainPage();
    g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO, "Do you want to restart?", eez::restart, nullptr, nullptr);
}

void action_reboot() {
    showMainPage();
    g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO, "Do you want to reboot?", eez::reboot, nullptr, nullptr);
}

void action_shutdown() {
    showMainPage();
	g_deviceAppContext.yesNoDialog(PAGE_ID_YES_NO, "Do you want to shutdown?", eez::powerOff, nullptr, nullptr);
}

void action_turn_display_off() {
    showMainPage();
    persist_conf::setDisplayState(0);
}

} // namespace gui
} // namespace eez
