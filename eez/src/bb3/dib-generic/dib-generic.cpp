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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <eez/conf-internal.h>
#include <eez/flow/flow.h>

#include <bb3/psu/gui/psu.h>
#include <bb3/assets.h>

#include "dib-generic.h"
#include "dib-bridge.h"
#include "dib-module.h"
#include "dib-module.h"
#include "dib-bridge-local.h"
#include "dib-metadata.h"

namespace eez {
namespace dib_generic {

static const int FRAME_SIZE = 256;
static const uint32_t MAX_ASSETS_SIZE = 16 * 1024 * 1024;

////////////////////////////////////////////////////////////////////////////////

struct GenericModule : public Module {
    friend Module *createModule(uint16_t moduleType);

public:
    GenericModule() {
        moduleType = MODULE_TYPE_GENERIC;
        moduleName = "Generic";
        moduleBrand = "Envox";
        flashMethod = FLASH_METHOD_NONE;
        spiBaudRatePrescaler = 0;
        spiCrcCalculationEnable = false;

        numPowerChannels = 0;
        numOtherChannels = 0;
        isResyncSupported = false;

        testResult = TEST_OK;

        bridge = nullptr;
        bridgeContext = nullptr;
        assets = nullptr;
    }

    void init() {
#if defined(EEZ_PLATFORM_SIMULATOR)
        bridge = &g_dibBridgeLocal;
#endif

        if (bridge) {
            bridgeContext = bridge->init(moduleType);
            if (bridgeContext) {
                assets = readAssets(bridge, bridgeContext);
            }
        }

        if (assets) {
            Metadata *metadata = (Metadata *)(void *)assets->metadata;

            printf("Version: %04x\n", (int)metadata->version);
            printf("Module type: %04x\n", (int)metadata->moduleType);
            printf("Module revision: %04x\n", (int)metadata->moduleRevision);
            printf("Firmware version: %04x\n", (int)metadata->firmwareVersion);
            printf("Module name: %s\n", (const char *)metadata->moduleName);
            printf("Module brand: %s\n", (const char *)metadata->moduleBrand);

            for (uint32_t i = 0; i < metadata->channels.count; i++) {
                DibChannel *channel = metadata->channels[i];
                if (channel->minIndex == channel->maxIndex) {
                    printf("Channel @n%02d\n", (int)channel->minIndex);
                } else {
                    printf("Channels @n%02d - @n%02d\n", (int)channel->minIndex, (int)channel->maxIndex);
                }

                if (channel->type == DIB_CHANNEL_TYPE_POWER) {
                    printf("\tType: POWER\n");

                    PowerChannel *powerChannel = (PowerChannel *)channel;

                    static const Flag FEATURE_FLAGS[] = {
                        { CH_FEATURE_VOLT, "VOLT" },
                        { CH_FEATURE_CURRENT, "CURRENT" },
                        { CH_FEATURE_POWER, "POWER" },
                        { CH_FEATURE_OE, "OE" },
                        { CH_FEATURE_RPROG, "RPROG" },
                        { CH_FEATURE_RPOL, "RPOL" },
                        { CH_FEATURE_CURRENT_DUAL_RANGE, "CURRENT_DUAL_RANGE" },
                        { CH_FEATURE_HW_OVP, "HW_OVP" },
                        { CH_FEATURE_COUPLING, "COUPLING" },
                        { CH_FEATURE_DINPUT, "DINPUT" },
                        { CH_FEATURE_DOUTPUT, "DOUTPUT" },
                        { 0, nullptr }
                    };
                    printFlags("FEATURES", powerChannel->FEATURES, FEATURE_FLAGS);

                    printf("\tU_MIN: %f\n", powerChannel->U_MIN);
                    printf("\tU_DEF: %f\n", powerChannel->U_DEF);
                    printf("\tU_MAX: %f\n", powerChannel->U_MAX);
                    
                    printf("\tU_MIN_STEP: %f\n", powerChannel->U_MIN_STEP);
                    printf("\tU_DEF_STEP: %f\n", powerChannel->U_DEF_STEP);
                    printf("\tU_MAX_STEP: %f\n", powerChannel->U_MAX_STEP);

                    printf("\tI_MIN: %f\n", powerChannel->I_MIN);
                    printf("\tI_DEF: %f\n", powerChannel->I_DEF);
                    printf("\tI_MAX: %f\n", powerChannel->I_MAX);
                    
                    printf("\tI_MON_MIN: %f\n", powerChannel->I_MON_MIN);

                    printf("\tI_MIN_STEP: %f\n", powerChannel->I_MIN_STEP);
                    printf("\tI_DEF_STEP: %f\n", powerChannel->I_DEF_STEP);
                    printf("\tI_MAX_STEP: %f\n", powerChannel->I_MAX_STEP);

                    printFloatList("U_CAL_POINTS", powerChannel->U_CAL_POINTS);
                    printf("\tU_CAL_I_SET: %f\n", powerChannel->U_CAL_I_SET);

                    printFloatList("I_CAL_POINTS", powerChannel->I_CAL_POINTS);
                    printf("\tI_CAL_U_SET: %f\n", powerChannel->I_CAL_U_SET);

                    printFloatList("I_LOW_RANGE_CAL_POINTS", powerChannel->I_LOW_RANGE_CAL_POINTS);
                    printf("\tI_LOW_RANGE_CAL_U_SET: %f\n", powerChannel->I_LOW_RANGE_CAL_U_SET);

                    static const Flag PROTECTION_FLAGS[] = {
                        { OVP_DEFAULT_STATE, "OVP" },
                        { OCP_DEFAULT_STATE, "OCP" },
                        { OPP_DEFAULT_STATE, "OPP" },
                        { 0, nullptr }
                    };
                    printFlags("PROTECTION_DEFAULT_STATE", powerChannel->PROTECTION_DEFAULT_STATE, PROTECTION_FLAGS);

                    printf("\tOVP_MIN_DELAY: %f\n", powerChannel->OVP_MIN_DELAY);
                    printf("\tOVP_DEFAULT_DELAY: %f\n", powerChannel->OVP_DEFAULT_DELAY);
                    printf("\tOVP_MAX_DELAY: %f\n", powerChannel->OVP_MAX_DELAY);

                    printf("\tOCP_MIN_DELAY: %f\n", powerChannel->OCP_MIN_DELAY);
                    printf("\tOCP_DEFAULT_DELAY: %f\n", powerChannel->OCP_DEFAULT_DELAY);
                    printf("\tOCP_MAX_DELAY: %f\n", powerChannel->OCP_MAX_DELAY);

                    printf("\tOPP_MIN_DELAY: %f\n", powerChannel->OPP_MIN_DELAY);
                    printf("\tOPP_DEFAULT_DELAY: %f\n", powerChannel->OPP_DEFAULT_DELAY);
                    printf("\tOPP_MAX_DELAY: %f\n", powerChannel->OPP_MAX_DELAY);
                    printf("\tOPP_MIN_LEVEL: %f\n", powerChannel->OPP_MIN_LEVEL);
                    printf("\tOPP_DEFAULT_LEVEL: %f\n", powerChannel->OPP_DEFAULT_LEVEL);

                    printf("\tPTOT: %f\n", powerChannel->PTOT);

                    printf("\tU_RESOLUTION: %f\n", powerChannel->U_RESOLUTION);
                    printf("\tU_RESOLUTION_DURING_CALIBRATION: %f\n", powerChannel->U_RESOLUTION_DURING_CALIBRATION);
                    printf("\tI_RESOLUTION: %f\n", powerChannel->I_RESOLUTION);
                    printf("\tI_RESOLUTION_DURING_CALIBRATION: %f\n", powerChannel->I_RESOLUTION_DURING_CALIBRATION);
                    printf("\tI_LOW_RESOLUTION: %f\n", powerChannel->I_LOW_RESOLUTION);
                    printf("\tI_LOW_RESOLUTION_DURING_CALIBRATION: %f\n", powerChannel->I_LOW_RESOLUTION_DURING_CALIBRATION);
                    printf("\tP_RESOLUTION: %f\n", powerChannel->P_RESOLUTION);

                    printf("\tVOLTAGE_GND_OFFSET: %f\n", powerChannel->VOLTAGE_GND_OFFSET);
                    printf("\tCURRENT_GND_OFFSET: %f\n", powerChannel->CURRENT_GND_OFFSET);

                    printf("\tCALIBRATION_DATA_TOLERANCE_PERCENT: %f\n", powerChannel->CALIBRATION_DATA_TOLERANCE_PERCENT);
                    printf("\tCALIBRATION_MID_TOLERANCE_PERCENT: %f\n", powerChannel->CALIBRATION_MID_TOLERANCE_PERCENT);

                    printf("\tMON_REFRESH_RATE_MS: %u\n", (unsigned int)powerChannel->MON_REFRESH_RATE_MS);

                    printf("\tU_RAMP_DURATION_MIN_VALUE: %f\n", powerChannel->U_RAMP_DURATION_MIN_VALUE);

                    printf("\tOCP_TRIP_LEVEL_PERCENT: %f\n", powerChannel->OCP_TRIP_LEVEL_PERCENT);
                    printf("\tOCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE: %f\n", powerChannel->OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE);
                    printf("\tOCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE: %f\n", powerChannel->OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE);
                } else if (channel->type == DIB_CHANNEL_TYPE_DIGITAL_INPUT) {
                    printf("\tType: DIGITAL_INPUT\n");
                } else if (channel->type == DIB_CHANNEL_TYPE_DIGITAL_OUTPUT) {
                    printf("\tType: DIGITAL_OUTPUT\n");
                } else if (channel->type == DIB_CHANNEL_TYPE_ANALOG_INPUT) {
                    printf("\tType: ANALOG_INPUT\n");
                } else if (channel->type == DIB_CHANNEL_TYPE_ANALOG_OUTPUT) {
                    printf("\tType: ANALOG_OUTPUT\n");
                } else if (channel->type == DIB_CHANNEL_TYPE_PWM_SOURCE) {
                    printf("\tType: PWM_SOURCE\n");

                    PWMSourceChannel *powerChannel = (PWMSourceChannel *)channel;

                    printf("\tMIN_FREQUENCY: %f\n", powerChannel->MIN_FREQUENCY);
                    printf("\tMAX_FREQUENCY: %f\n", powerChannel->MAX_FREQUENCY);
                } else if (channel->type == DIB_CHANNEL_TYPE_RELAY) {
                    printf("\tType: RELAY\n");
                } else if (channel->type == DIB_CHANNEL_TYPE_ROUTE) {
                    printf("\tType: ROUTE\n");
                } else if (channel->type == DIB_CHANNEL_TYPE_TEMPERATURE) {
                    printf("\tType: TEMPERATURE\n");
                } else {
                    printf("\tType: UNKNOWN\n");
                }
            }

            eez::flow::start(assets);
        }
    }

    void boot() override {
        Module::boot();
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

    struct Flag {
        uint32_t mask;
        const char *name;
    };

    static void printFlags(const char *name, uint32_t value, const Flag *flags) {
        printf("\t%s: ", name);
        bool first = true;
        for (const Flag *flag = flags; flag->name; flag++) {
            if (value & flag->mask) {
                printf(first ? "%s" : " | %s", flag->name);
                first = false;
            }
        }
        printf("\n");
    }

    static void printFloatList(const char *name, const ListOfFundamentalType<float> &list) {
        printf("\t%s: ", name);
        for (uint32_t i = 0; i < list.count; i++) {
            printf(i > 0 ? ", %f" : "%f", list[i]);
        }
        printf("\n");
    }

    // The module starts by sending the assets field (tag, length, data) which can
    // span multiple frames. Unused rest of the last frame is zero filled.
    static Assets *readAssets(DibBridge *bridge, void *bridgeContext) {
        // field header: uint16_t tag followed by uint32_t length
        static const int FIELD_HEADER_SIZE = sizeof(uint16_t) + sizeof(uint32_t);

        Assets *assets = nullptr;

        uint8_t *txFrame = (uint8_t *)calloc(FRAME_SIZE, 1);
        uint8_t *rxFrame = (uint8_t *)malloc(FRAME_SIZE);
        uint8_t *assetsData = nullptr;

        if (!txFrame || !rxFrame) {
            printf("Memory allocation failed in DIB module for frame buffers\n");
        } else if (bridge->transmit(bridgeContext, txFrame, rxFrame, FRAME_SIZE) != 0) {
            printf("DIB module transmit failed\n");
        } else {
            uint16_t tag;
            uint32_t length;
            memcpy(&tag, rxFrame, sizeof(tag));
            memcpy(&length, rxFrame + sizeof(tag), sizeof(length));

            if (tag != BB3_FIELD_TAG_ASSETS) {
                printf("Missing assets field in DIB module\n");
            } else if (length == 0 || length > MAX_ASSETS_SIZE) {
                printf("Invalid assets field length in DIB module: %u\n", (unsigned)length);
            } else if (!(assetsData = (uint8_t *)malloc(length))) {
                printf("Memory allocation failed in DIB module for assets\n");
            } else {
                uint32_t assetsPos = 0;
                uint32_t framePos = FIELD_HEADER_SIZE;
                while (true) {
                    uint32_t n = length - assetsPos;
                    if (n > FRAME_SIZE - framePos) {
                        n = FRAME_SIZE - framePos;
                    }
                    memcpy(assetsData + assetsPos, rxFrame + framePos, n);
                    assetsPos += n;

                    if (assetsPos == length) {
                        assets = loadExternalAssets(assetsData, length, nullptr);
                        if (!assets) {
                            printf("Failed to load assets from DIB module\n");
                        }
                        break;
                    }

                    if (bridge->transmit(bridgeContext, txFrame, rxFrame, FRAME_SIZE) != 0) {
                        printf("DIB module transmit failed\n");
                        break;
                    }
                    framePos = 0;
                }
            }
        }

        // use global free, eez::free belongs to the eez allocator
        ::free(assetsData);
        ::free(rxFrame);
        ::free(txFrame);

        return assets;
    }
};

////////////////////////////////////////////////////////////////////////////////

Module *createModule(uint16_t moduleType) {
    GenericModule *module = new GenericModule();
    module->moduleType = moduleType;
    module->init();
    return module;
}

} // namespace dib_generic
} // namespace eez