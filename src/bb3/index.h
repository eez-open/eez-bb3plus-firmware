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

#include <stdint.h>
#include <stdlib.h>

#include <eez/core/os.h>
#include <eez/core/step_values.h>
#include <eez/core/unit.h>

#include <bb3/dlog/dlog_file.h>

namespace eez {

    namespace profile {
        class WriteContext;
        class ReadContext;
        struct List;
    }

namespace gui {
    class Page;
}

static const uint16_t MODULE_TYPE_NONE = 0;
static const uint16_t MODULE_TYPE_GENERIC = 1;

static const int MAX_NUM_CH_IN_CH_LIST = 32;

struct ChannelAddress {
    uint8_t slotIndex;
    uint8_t subchannelIndex;

    ChannelAddress(int slotIndex_ = 0, int subchannelIndex_ = 0)
        : slotIndex((uint8_t)slotIndex_), subchannelIndex((uint8_t)subchannelIndex_)
    {
    }
};

struct ChannelList {
    int numChannels;
    ChannelAddress channels[MAX_NUM_CH_IN_CH_LIST];
};

/// Header of the every block stored in EEPROM. It contains checksum and version.
struct BlockHeader {
    uint32_t checksum;
    uint16_t version;
};

typedef int eez_err_t;

struct Module {
    uint16_t moduleType;
    const char *moduleName;
    const char *moduleBrand;
    uint8_t numPowerChannels;
    uint8_t numOtherChannels;

    uint8_t slotIndex;
    bool enabled;
    uint16_t moduleRevision = 0;
    bool firmareBasedModule = true;
    bool firmwareInstalled = false;
    bool firmwareVersionAcquired = false;
	uint8_t firmwareMajorVersion = 0;
	uint8_t firmwareMinorVersion = 0;
	uint32_t idw0 = 0;
	uint32_t idw1 = 0;
	uint32_t idw2 = 0;
    TestResult testResult = TEST_NONE;

    virtual void setEnabled(bool value);

    virtual TestResult getTestResult();
    virtual void setTestResult(TestResult testResult);

    virtual void boot();
    virtual void resync() {}
    virtual void initChannels();
    virtual void tick();
    virtual void writeUnsavedData();
    virtual void onPowerDown();

    virtual int getSlotView();
    virtual int getSlotSettingsPageId();
    virtual int getLabelsAndColorsPageId();

    // the module settings in the slot parameters of the profile (profile.h,
    // MAX_SLOT_PARAMETERS_SIZE); the labels and colors are not here
    // (labels-and-colors.h)
    virtual void resetProfileToDefaults(uint8_t *buffer);
    virtual void getProfileParameters(uint8_t *buffer);
    virtual void setProfileParameters(uint8_t *buffer, bool mismatch, int recallOptions);
    virtual bool writeProfileProperties(profile::WriteContext &ctx, const uint8_t *buffer);
    virtual bool readProfileProperties(profile::ReadContext &ctx, uint8_t *buffer);

    virtual void resetConfiguration();

    int getNumSubchannels();
    virtual bool isValidSubchannelIndex(int subchannelIndex);
    virtual int getSubchannelIndexFromRelativeChannelIndex(int relativeChannelIndex);

    virtual const char *getPinoutFile();

};

static const int NUM_SLOTS = 5;
extern Module *g_slots[NUM_SLOTS];

Module *createModule(uint16_t moduleType);

void getModuleSerialInfo(uint8_t slotIndex, char *serialStr);
bool setModuleSerialInfo(uint8_t slotIndex, const char *serialStr, size_t serialStrLen, int *err);

} // namespace eez
