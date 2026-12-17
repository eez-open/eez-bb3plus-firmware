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
#include <bb3/io_pins.h>
#include <bb3/persist_conf.h>
#include <bb3/power_channels.h>
#include <bb3/system.h>
#include <bb3/trigger.h>
#include <bb3/module/module-gui.h>
#include <bb3/scripting/scripting.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/edit_mode.h>
#include <bb3/gui/page_stacks.h>
#include <bb3/gui/page_sys_settings.h>
#include <bb3/gui/screenshot.h>

#include <bb3/gui/document.h>

using namespace eez::gui;

namespace eez {
namespace gui {

////////////////////////////////////////////////////////////////////////////////
// The user switches 1-3 have a place each: the main menu, the slot view
// configuration (a popup over the main page) and the settings of the first slot
// the main page shows. Switch 3 is also for the settings of another slot.
//
// While its place is shown a click goes back one page, from the first page of
// the place to the main page. Otherwise the click shows the place, as it was
// left. Pages with unsaved changes that a click would close are asked about
// first, "No" stays there.

enum UserSwitchPlace {
    USER_SWITCH_PLACE_MAIN_MENU,
    USER_SWITCH_PLACE_SLOT_VIEW_CONFIGURATION,
    USER_SWITCH_PLACE_SLOT_SETTINGS
};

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
        getShownSlotSettings() == g_userSwitch3SlotIndex &&
        millis() - g_userSwitch3ClickTime < NEXT_SLOT_SETTINGS_CLICK_MS &&
        getUserInputCount() == g_userSwitch3InputCount;
}

static void showSlotSettingsOfUserSwitch3(int slotIndex) {
    showSlotSettings(slotIndex);
    g_userSwitch3SlotIndex = slotIndex;
    g_userSwitch3ClickTime = millis();
    g_userSwitch3InputCount = getUserInputCount();
}

static bool isPlaceShown(UserSwitchPlace place) {
    switch (place) {
    case USER_SWITCH_PLACE_MAIN_MENU:
        return isMainMenuShown();
    case USER_SWITCH_PLACE_SLOT_VIEW_CONFIGURATION:
        return isPageOnShownStack(PAGE_ID_SLOT_VIEW_CONFIGURATION);
    case USER_SWITCH_PLACE_SLOT_SETTINGS:
        return getShownSlotSettings() != -1;
    }
    return false;
}

static void showPlace(UserSwitchPlace place) {
    switch (place) {
    case USER_SWITCH_PLACE_MAIN_MENU:
        showMainMenu();
        break;

    case USER_SWITCH_PLACE_SLOT_VIEW_CONFIGURATION:
        showMainPage();
        pushPage(PAGE_ID_SLOT_VIEW_CONFIGURATION);
        break;

    case USER_SWITCH_PLACE_SLOT_SETTINGS:
        {
            int slotIndex = getNextShownModuleSlot(-1);
            if (slotIndex != -1) {
                showSlotSettingsOfUserSwitch3(slotIndex);
            } else {
                showMainPage();
            }
        }
        break;
    }
}

static void goBackOnePage() {
    if (scripting::isGuiActive()) {
        if (hideScriptGui()) {
            closeScriptPages();
        }
        return;
    }

    Page *page = getActivePage();
    if (page && page->getDirty() && page->showAreYouSureOnDiscard()) {
        areYouSureWithMessage(g_discardMessage, popPage);
    } else {
        popPage();
    }
}

static void goToPlace(UserSwitchPlace place) {
    // also the question of a click before this one
    closePopups();

    if (scripting::isGuiActive() && !hideScriptGui()) {
        return;
    }

    if (hasChangesToDiscard()) {
        static UserSwitchPlace g_placeAfterDiscard;
        g_placeAfterDiscard = place;
        areYouSureWithMessage(g_discardMessage, [] { showPlace(g_placeAfterDiscard); });
    } else {
        showPlace(place);
    }
}

// the pages of the power and display states are not left with the user switches
static bool areUserSwitchesEnabled() {
    return g_powerIsUp && !g_shutdownInProgress && persist_conf::devConf.displayState != 0;
}

static void onPlaceSwitchClicked(UserSwitchPlace place) {
    if (!areUserSwitchesEnabled()) {
        return;
    }
    if (isPlaceShown(place)) {
        goBackOnePage();
    } else {
        goToPlace(place);
    }
}

void action_user_switch1_clicked() {
    onPlaceSwitchClicked(USER_SWITCH_PLACE_MAIN_MENU);
}

void action_user_switch2_clicked() {
    onPlaceSwitchClicked(USER_SWITCH_PLACE_SLOT_VIEW_CONFIGURATION);
}

void action_user_switch3_clicked() {
    if (areUserSwitchesEnabled() && isNextSlotSettingsClick()) {
        int slotIndex = getNextShownModuleSlot(g_userSwitch3SlotIndex);
        if (slotIndex != -1) {
            showSlotSettingsOfUserSwitch3(slotIndex);
        } else {
            g_userSwitch3SlotIndex = -1;
            showMainPage();
        }
        return;
    }

    g_userSwitch3SlotIndex = -1;
    onPlaceSwitchClicked(USER_SWITCH_PLACE_SLOT_SETTINGS);
}

////////////////////////////////////////////////////////////////////////////////
// User switch 4 has the action selected by the user (persist_conf
// userSwitchAction).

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
