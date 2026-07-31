/*
* EEZ Generic Firmware
* Copyright (C) 2018-present, Envox d.o.o.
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

#pragma once

#include <stdint.h>
#include <stdlib.h>

#include <eez/core/os.h>
#include <eez/core/step_values.h>
#include <eez/core/unit.h>

#include <bb3/dlog_file.h>
#include <bb3/firmware.h>

namespace eez {

namespace psu {
    namespace profile {
        class WriteContext;
        class ReadContext;
        struct List;
    }
}

namespace gui {
    class Page;
}

static const uint16_t MODULE_TYPE_NONE = 0;
static const uint16_t MODULE_TYPE_GENERIC = 1;

enum SourceMode {
    SOURCE_MODE_CURRENT,
    SOURCE_MODE_VOLTAGE
};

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

static const size_t SLOT_LABEL_MAX_LENGTH = 10;

typedef int eez_err_t;

enum DlogResourceType {
    DLOG_RESOURCE_TYPE_NONE,

    DLOG_RESOURCE_TYPE_U,
    DLOG_RESOURCE_TYPE_I,
    DLOG_RESOURCE_TYPE_P,
    
    DLOG_RESOURCE_TYPE_DIN0,
    DLOG_RESOURCE_TYPE_DIN1,
    DLOG_RESOURCE_TYPE_DIN2,
    DLOG_RESOURCE_TYPE_DIN3,
    DLOG_RESOURCE_TYPE_DIN4,
    DLOG_RESOURCE_TYPE_DIN5,
    DLOG_RESOURCE_TYPE_DIN6,
    DLOG_RESOURCE_TYPE_DIN7,
};

enum FunctionGeneratorResourceType {
    FUNCTION_GENERATOR_RESOURCE_TYPE_NONE,

    FUNCTION_GENERATOR_RESOURCE_TYPE_U,
    FUNCTION_GENERATOR_RESOURCE_TYPE_I,
    FUNCTION_GENERATOR_RESOURCE_TYPE_U_AND_I,
    
    FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL,
};

enum TriggerMode {
    TRIGGER_MODE_FIXED,
    TRIGGER_MODE_LIST,
    TRIGGER_MODE_STEP,
    TRIGGER_MODE_FUNCTION_GENERATOR,
};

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
    char label[SLOT_LABEL_MAX_LENGTH + 1] = { 0 };
    uint8_t color = 0;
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

    struct ProfileParameters {
        char label[SLOT_LABEL_MAX_LENGTH + 1];
        uint8_t color;
    };

    virtual void resetProfileToDefaults(uint8_t *buffer);
    virtual void getProfileParameters(uint8_t *buffer);
    virtual void setProfileParameters(uint8_t *buffer, bool mismatch, int recallOptions);
    virtual bool writeProfileProperties(psu::profile::WriteContext &ctx, const uint8_t *buffer);
    virtual bool readProfileProperties(psu::profile::ReadContext &ctx, uint8_t *buffer);

    virtual void resetConfiguration();

    int getNumSubchannels();
    virtual bool isValidSubchannelIndex(int subchannelIndex);
    virtual int getSubchannelIndexFromRelativeChannelIndex(int relativeChannelIndex);

    const char *getLabel();
    const char *getDefaultLabel();
    const char *getLabelOrDefault() {return *label ? label : getDefaultLabel(); }
    virtual eez_err_t getLabel(const char *&label);
    virtual eez_err_t setLabel(const char *label, int length = -1);
    uint8_t getColor();
    virtual eez_err_t getColor(uint8_t &color);
    virtual eez_err_t setColor(uint8_t color);

    virtual size_t getChannelLabelMaxLength(int subchannelIndex);
    virtual const char *getChannelLabel(int subchannelIndex);
    virtual const char *getDefaultChannelLabel(int subchannelIndex);

    virtual eez_err_t getChannelLabel(int subchannelIndex, const char *&label);
    virtual eez_err_t setChannelLabel(int subchannelIndex, const char *label, int length = -1);
    
    virtual size_t getChannelPinLabelMaxLength(int subchannelIndex, int pin);
    virtual const char *getDefaultChannelPinLabel(int subchannelIndex, int pin);
    virtual eez_err_t getChannelPinLabel(int subchannelIndex, int pin, const char *&label);
    virtual eez_err_t setChannelPinLabel(int subchannelIndex, int pin, const char *label, int length = -1);

    virtual uint8_t getChannelColor(int subchannelIndex);

    virtual eez_err_t getChannelColor(int subchannelIndex, uint8_t &color);
    virtual eez_err_t setChannelColor(int subchannelIndex, uint8_t color);

    virtual bool getDigitalInputData(int subchannelIndex, uint8_t &data, int *err);

    virtual bool getSourceMode(int subchannelIndex, SourceMode &mode, int *err);
    virtual bool setSourceMode(int subchannelIndex, SourceMode mode, int *err);

    
    virtual bool outputEnable(int subchannelIndex, bool enable, int *err);
    virtual bool isOutputEnabled(int subchannelIndex, bool &enabled, int *err);

    virtual bool getMeasuredVoltage(int subchannelIndex, float &value, int *err);
    virtual float getVoltageMinValue(int subchannelIndex);
    virtual float getVoltageMaxValue(int subchannelIndex);

    virtual bool getMeasuredCurrent(int subchannelIndex, float &value, int *err);
    virtual float getCurrentMinValue(int subchannelIndex);
    virtual float getCurrentMaxValue(int subchannelIndex);

    virtual int getNumDlogResources(int subchannelIndex);
    virtual DlogResourceType getDlogResourceType(int subchannelIndex, int resourceIndex);
    virtual const char *getDlogResourceLabel(int subchannelIndex, int resourceIndex);

    virtual int getNumFunctionGeneratorResources(int subchannelIndex);
    virtual FunctionGeneratorResourceType getFunctionGeneratorResourceType(int subchannelIndex, int resourceIndex);
    virtual bool getFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode &triggerMode, int *err);
    virtual bool setFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode triggerMode, int *err);
    virtual const char *getFunctionGeneratorResourceLabel(int subchannelIndex, int resourceIndex);
	virtual void getFunctionGeneratorAmplitudeInfo(int subchannelIndex, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues = nullptr);
	virtual void getFunctionGeneratorFrequencyInfo(int subchannelIndex, int resourceIndex, float &min, float &max, StepValues *stepValues = nullptr);

    virtual const char *getPinoutFile();

    virtual float getMaxTemperature();

};

static const int NUM_SLOTS = 5;
extern Module *g_slots[NUM_SLOTS];

Module *createModule(uint16_t moduleType);

int getNumModules();

void getModuleSerialInfo(uint8_t slotIndex, char *serialStr);
bool setModuleSerialInfo(uint8_t slotIndex, const char *serialStr, size_t serialStrLen, int *err);

} // namespace eez
