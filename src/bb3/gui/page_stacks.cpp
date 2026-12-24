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

#include <vector>

#include <bb3/firmware.h>
#include <bb3/assets.h>
#include <bb3/hmi.h>
#include <bb3/persist_conf.h>
#include <bb3/system.h>
#include <bb3/module/module.h>
#include <bb3/module/module-gui.h>
#include <bb3/scripting/scripting.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/page_stacks.h>

#include <bb3/gui/document.h>

namespace eez {
namespace gui {

static PageStack g_mainMenuStack;
static PageStack g_slotSettingsStacks[NUM_SLOTS];
static PageStack g_noModuleSettingsStack;

////////////////////////////////////////////////////////////////////////////////
// The pages

// The page context (AppContext::getPageContext): the selected slot and channel.

static int32_t makePageContext(int slotIndex, int channelIndex) {
    return (int32_t)((uint32_t)(uint16_t)slotIndex | ((uint32_t)(uint16_t)channelIndex << 16));
}

int32_t DeviceAppContext::getPageContext() {
    return makePageContext(hmi::g_selectedSlotIndex, hmi::g_selectedChannelIndex);
}

void DeviceAppContext::setPageContext(int32_t context) {
    hmi::selectSlot((int16_t)(context & 0xFFFF));
    hmi::g_selectedChannelIndex = (int16_t)((uint32_t)context >> 16);
}

// the page is smaller than the display, also a page of assets that are gone
static bool isPopup(int pageId) {
    if (isPageInternal(pageId)) {
        return true;
    }
    int x, y, w, h;
    const Rect &displayRect = g_deviceAppContext.rect;
    return !g_deviceAppContext.getPageRect(pageId, nullptr, x, y, w, h) || w < displayRect.w || h < displayRect.h;
}

// the assets of the page, nullptr if they are gone
static Assets *getPageAssets(int pageId) {
    if (pageId >= 0) {
        return g_mainAssets;
    }
    Assets *assets = nullptr;
    resolveExternalPageHook(pageId, &assets);
    return assets;
}

// a page of an app or of the GUI of a script, not of a module
static bool isScriptPage(int pageId) {
    return pageId < 0 && modules::findModuleSlot(getPageAssets(pageId)) == -1;
}

void pushPage(int pageId) {
    pushPage(pageId, isPopup(pageId) ? PAGE_ANIMATION_FADE : PAGE_ANIMATION_SLIDE_LEFT);
}

void pushPage(int pageId, PageAnimation animation, Page *page) {
    g_deviceAppContext.pushPage(pageId, animation, page);
}

void openPage(int pageId) {
    if (callInGuiThread([](void *param) { openPage((int)(intptr_t)param); }, (void *)(intptr_t)pageId)) {
        return;
    }

    int index = g_deviceAppContext.getShownStack().findPage(pageId);
    if (index != -1) {
        g_deviceAppContext.popPages(getNumPagesOnStack() - 1 - index);
    } else {
        pushPage(pageId);
    }
}

bool isPageOnShownStack(int pageId) {
    return g_deviceAppContext.getShownStack().findPage(pageId) != -1;
}

////////////////////////////////////////////////////////////////////////////////
// The places

// the slots are one below the other on the main page
static bool areSlotsInRows() {
    auto layout = persist_conf::getSlotViewConfigurationLayout();
    return layout == SLOT_VIEW_CONFIGURATION_LAYOUT_3ROWS || layout == SLOT_VIEW_CONFIGURATION_LAYOUT_2ROWS;
}

static PageAnimation getMainMenuAnimation() {
    return areSlotsInRows() ? PAGE_ANIMATION_SLIDE_RIGHT : PAGE_ANIMATION_SLIDE_DOWN;
}

static PageAnimation getSlotSettingsAnimation() {
    return areSlotsInRows() ? PAGE_ANIMATION_SLIDE_LEFT : PAGE_ANIMATION_SLIDE_UP;
}

static PageStack &getMainMenuStack() {
    g_mainMenuStack.setRootPage(PAGE_ID_MAIN_MENU);
    return g_mainMenuStack;
}

// The stack of the slot, not shown now. It starts with the settings page the
// module has now: after a reload of the module or a change of its state the
// pages opened from the old one are closed.
static PageStack &getSlotSettingsStack(int slotIndex) {
    PageStack &stack = g_slotSettingsStacks[slotIndex];
    int pageId = getSlotSettingsPageId(slotIndex);
    if (!stack.isEmpty() && stack.getPage(0).pageId != pageId) {
        g_deviceAppContext.clearStack(stack);
    }
    stack.setRootPage(pageId, makePageContext(slotIndex, hmi::g_selectedChannelIndex));
    return stack;
}

static PageStack &getNoModuleSettingsStack() {
    g_noModuleSettingsStack.setRootPage(PAGE_ID_NO_MODULE_SETTINGS);
    return g_noModuleSettingsStack;
}

// the main page is under the place
static void showPlace(PageStack &stack, PageAnimation animation) {
    if (g_deviceAppContext.getMainStack().getPage(0).pageId != PAGE_ID_MAIN) {
        // e.g. the welcome page under the page of an app started at boot
        showMainPage();
    }
    g_deviceAppContext.showStack(stack, animation);
}

void showMainPage() {
    if (callInGuiThread([](void *) { showMainPage(); }, nullptr)) {
        return;
    }

    if (g_deviceAppContext.getMainStack().getPage(0).pageId != PAGE_ID_MAIN) {
        g_deviceAppContext.showPage(PAGE_ID_MAIN);
    } else if (g_deviceAppContext.isMainStackShown()) {
        g_deviceAppContext.popPages(getNumPagesOnStack() - 1);
    } else {
        g_deviceAppContext.showMainStack();
    }
}

bool isMainPageShown() {
    return g_deviceAppContext.isMainStackShown() && getActivePageId() == PAGE_ID_MAIN;
}

void showMainMenu() {
    if (!isMainMenuShown()) {
        showPlace(getMainMenuStack(), getMainMenuAnimation());
    }
}

bool isMainMenuShown() {
    return &g_deviceAppContext.getShownStack() == &g_mainMenuStack;
}

void showSlotSettings(int slotIndex) {
    if (getShownSlotSettings() != slotIndex) {
        showPlace(getSlotSettingsStack(slotIndex), getSlotSettingsAnimation());
    }
}

int getShownSlotSettings() {
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (&g_deviceAppContext.getShownStack() == &g_slotSettingsStacks[slotIndex]) {
            return slotIndex;
        }
    }
    return -1;
}

void closeSlotSettings(int slotIndex) {
    if (getShownSlotSettings() == slotIndex) {
        showMainPage();
    }
    // also while it slides out
    g_deviceAppContext.clearStack(g_slotSettingsStacks[slotIndex]);
}

void showNoModuleSettings() {
    if (!isNoModuleSettingsShown()) {
        showPlace(getNoModuleSettingsStack(), getSlotSettingsAnimation());
    }
}

bool isNoModuleSettingsShown() {
    return &g_deviceAppContext.getShownStack() == &g_noModuleSettingsStack;
}

// The shown settings of a slot follow its module: the settings page of the
// module while it is OK, otherwise PAGE_ID_SLOT_SETTINGS. The page without a
// module closes when there is a module to show.
void DeviceAppContext::tickSlotSettingsPage() {
    if (isNoModuleSettingsShown()) {
        if (isAnyModuleToShow()) {
            showMainPage();
        }
        return;
    }

    int slotIndex = getShownSlotSettings();
    if (slotIndex == -1) {
        return;
    }
    int pageId = getSlotSettingsPageId(slotIndex);
    if (getShownStack().getPage(0).pageId != pageId) {
        popPages(getNumPagesOnStack() - 1, PAGE_ANIMATION_NONE);
        replacePage(pageId);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The pages that don't stay open

bool DeviceAppContext::isPageClosedWhenHidden(const PageStack &stack, int index) {
    int pageId = stack.getPage(index).pageId;
    return
        (&stack == &getMainStack() && index > 0) ||
        isPopup(pageId) ||
        // a script GUI the user sent to the background stays, as the other
        // pages do
        (isScriptPage(pageId) && !scripting::isHiddenGuiPage(pageId)) ||
        pageId == PAGE_ID_RESET_AND_POWER_MENU ||
        AppContext::isPageClosedWhenHidden(stack, index);
}

bool hasChangesToDiscard() {
    const PageStack &stack = g_deviceAppContext.getShownStack();
    bool isClosed = false;
    for (int i = 0; i < stack.getNumPages(); i++) {
        // the pages above a closed one are closed too
        isClosed = isClosed || g_deviceAppContext.isPageClosedWhenHidden(stack, i);
        Page *page = stack.getPage(i).page;
        if (isClosed && page && page->getDirty() && page->showAreYouSureOnDiscard()) {
            return true;
        }
    }
    return false;
}

// the number of pages on the top of the shown stack for which the function
// returns true
static int countTopPages(bool (*isCounted)(int pageId)) {
    const PageStack &stack = g_deviceAppContext.getShownStack();
    int numPages = 0;
    while (numPages < stack.getNumPages() && isCounted(stack.getPage(stack.getNumPages() - 1 - numPages).pageId)) {
        numPages++;
    }
    return numPages;
}

void closePopups() {
    g_deviceAppContext.popPages(countTopPages(isPopup), PAGE_ANIMATION_NONE);
}

void closeScriptPages() {
    int numPages = countTopPages(isScriptPage);
    if (numPages < getNumPagesOnStack()) {
        g_deviceAppContext.popPages(numPages);
    } else {
        showMainPage();
    }
}

bool DeviceAppContext::isExternalPageOnStack(Assets *externalAssets) {
    bool isOnStack = false;
    forEachPageOnStack([&](const PageStack &, const PageOnStack &pageOnStack) {
        isOnStack = isOnStack || (pageOnStack.pageId < 0 && getPageAssets(pageOnStack.pageId) == externalAssets);
    });
    return isOnStack;
}

void DeviceAppContext::closeExternalPages(Assets *externalAssets) {
    // the closed pages are not drawn anymore, their assets are freed
    finishPageTransition();

    std::vector<int> pageIds;
    forEachPageOnStack([&](const PageStack &, const PageOnStack &pageOnStack) {
        if (pageOnStack.pageId < 0) {
            Assets *assets = getPageAssets(pageOnStack.pageId);
            if (assets == externalAssets || !assets) {
                pageIds.push_back(pageOnStack.pageId);
            }
        }
    });

    for (int pageId : pageIds) {
        if (getShownStack().getPage(0).pageId != pageId) {
            removePageFromStack(pageId);
        } else if (isMainStackShown()) {
            showMainPage();
        } else {
            // the settings of a slot, see tickSlotSettingsPage
            popPages(getNumPagesOnStack() - 1, PAGE_ANIMATION_NONE);
            replacePage(PAGE_ID_SLOT_SETTINGS);
        }
    }

    finishPageTransition();
}

void DeviceAppContext::closeHiddenExternalPages(Assets *externalAssets) {
    std::vector<int> pageIds;
    forEachPageOnStack([&](const PageStack &stack, const PageOnStack &pageOnStack) {
        if (&stack != &getShownStack() && pageOnStack.pageId < 0 && getPageAssets(pageOnStack.pageId) == externalAssets) {
            pageIds.push_back(pageOnStack.pageId);
        }
    });

    for (int pageId : pageIds) {
        // not on the shown stack: removePageFromStack takes it from the other one
        if (getShownStack().findPage(pageId) == -1) {
            removePageFromStack(pageId);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// The page swipes, in the direction the places move. From the main page to the
// main menu and to the settings of the slot under the finger (of the first slot
// with a module the main page shows where the finger is on no slot, of no
// module if there is none to show), and back
// from every page of them that is not a popup. The GUI of a script goes to the
// background then and stays on its stack, the next swipe shows it again
// (onShownStackChanged).

PageStack *DeviceAppContext::getPageSwipeStack(SwipeDirection direction, const WidgetCursor &foundWidget, int x, int y) {
    if (isFrontPanelLocked() || g_shutdownInProgress || (scripting::isGuiActive() && !scripting::g_backgroundAllowed)) {
        return nullptr;
    }

    PageAnimation animation = getSwipeAnimation(direction);

    if (isMainPageShown()) {
        if (animation == getMainMenuAnimation()) {
            return &getMainMenuStack();
        }
        if (animation == getSlotSettingsAnimation()) {
            if (!isAnyModuleToShow()) {
                return &getNoModuleSettingsStack();
            }
            int slotIndex = getMainPageSlotAt(x, y);
            if (slotIndex == -1) {
                slotIndex = getNextShownModuleSlot(-1);
            }
            // an empty slot has no settings
            if (slotIndex != -1 && g_slots[slotIndex]->moduleType != MODULE_TYPE_NONE) {
                return &getSlotSettingsStack(slotIndex);
            }
        }
        return nullptr;
    }

    if (!isMainStackShown() && !isPopup(getActivePageId()) && !hasChangesToDiscard()) {
        PageAnimation placeAnimation = isMainMenuShown() ? getMainMenuAnimation() : getSlotSettingsAnimation();
        if (animation == getOppositeAnimation(placeAnimation)) {
            return &getMainStack();
        }
    }

    return nullptr;
}

} // namespace gui
} // namespace eez
