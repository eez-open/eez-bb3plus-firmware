/*
 * EEZ DIB Generic
 * Copyright (C) 2015-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <eez/conf-internal.h>
#include <eez/flow/flow.h>

#include <bb3/psu/gui/psu.h>
#include <bb3/assets.h>

#include "./dib-generic.h"
#include "./dib-bridge.h"

#include "dib-bridge-local.h"

namespace eez {
namespace dib_generic {

static const uint16_t MODULE_REVISION_R1B1  = 0x0101;

uint16_t g_currentModuleType;

////////////////////////////////////////////////////////////////////////////////

struct GenericModule : public Module {
public:
    GenericModule() {
        moduleType = MODULE_TYPE_DIB_GENERIC;
        moduleName = "Generic";
        moduleBrand = "Envox";
        latestModuleRevision = MODULE_REVISION_R1B1;
        flashMethod = FLASH_METHOD_NONE;
        spiBaudRatePrescaler = 0;
        spiCrcCalculationEnable = false;

        numPowerChannels = 0;
        numOtherChannels = 0;
        isResyncSupported = false;

        testResult = TEST_OK;

        bridge = nullptr;
    }

    void boot() override {
        Module::boot();
    }

    Module *createModule() override {
        GenericModule *module = new GenericModule();
        
        module->moduleType = g_currentModuleType;

#if defined(EEZ_PLATFORM_SIMULATOR)
        bridge = &g_dibBridgeLocal;
#endif

        if (bridge) {
            bridgeContext = bridge->init(g_currentModuleType);
        }

        if (assets) {
            eez::flow::start(assets);
        }

        return module;
    }

    void initChannels() override {
    }

    void tick() override {
    }

    void onSpiIrq() override {
    }

    void onSpiDmaTransferCompleted(int status) override {
    }

    void onPowerDown() override {
    }

    void resync() override {
    }

    void writeUnsavedData() override {
    }

    int getSlotView(SlotViewType slotViewType, int slotIndex, int cursor) override {
        return getExternalAssetsPageId(assets, 1);
    }

    int getSlotSettingsPageId() override {
        return getExternalAssetsPageId(assets, 2);
    }

private:
    DibBridge *bridge;
    void *bridgeContext;

    Assets *assets;
};

////////////////////////////////////////////////////////////////////////////////

static GenericModule g_genericModule;
Module *g_module = &g_genericModule;

} // namespace dib_generic
} // namespace eez