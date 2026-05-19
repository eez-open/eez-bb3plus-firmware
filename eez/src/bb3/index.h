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
    struct Channel;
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
static const uint16_t MODULE_TYPE_DCP405 = 405;
static const uint16_t MODULE_TYPE_DCM220 = 220;
static const uint16_t MODULE_TYPE_DCM224 = 224;
static const uint16_t MODULE_TYPE_DIB_MIO168 = 168;
static const uint16_t MODULE_TYPE_DIB_PREL6 = 6;
static const uint16_t MODULE_TYPE_DIB_SMX46 = 46;
static const uint16_t MODULE_TYPE_DIB_MUX14D = 14;
static const uint16_t MODULE_TYPE_DIB_GENERIC = 9999;

enum SlotViewType {
    SLOT_VIEW_TYPE_DEFAULT,
    SLOT_VIEW_TYPE_DEFAULT_2COL,
    SLOT_VIEW_TYPE_MAX
};

enum FlashMethod {
    FLASH_METHOD_NONE,
    FLASH_METHOD_STM32_BOOTLOADER_UART,
    FLASH_METHOD_STM32_BOOTLOADER_SPI
};

enum SourceMode {
    SOURCE_MODE_CURRENT,
    SOURCE_MODE_VOLTAGE
};

enum MeasureMode {
    MEASURE_MODE_CURRENT,
    MEASURE_MODE_VOLTAGE
};

static const int MAX_NUM_CH_IN_CH_LIST = 32;

struct SlotAndSubchannelIndex {
    uint8_t slotIndex;
    uint8_t subchannelIndex;

    // Constructor (rather than plain aggregate members) so that constructing from plain
    // `int` locals - e.g. SlotAndSubchannelIndex{slotIndex, subchannelIndex} - doesn't trip
    // MSVC's narrowing-conversion error (C2397) in brace-init, which GCC only warns about.
    SlotAndSubchannelIndex(int slotIndex_ = 0, int subchannelIndex_ = 0)
        : slotIndex((uint8_t)slotIndex_), subchannelIndex((uint8_t)subchannelIndex_)
    {
    }
};

struct ChannelList {
    int numChannels;
    SlotAndSubchannelIndex channels[MAX_NUM_CH_IN_CH_LIST];
};

enum CalibrationValueType {
    CALIBRATION_VALUE_U,
    CALIBRATION_VALUE_I_HI_RANGE,
    CALIBRATION_VALUE_I_LOW_RANGE
};

/// Header of the every block stored in EEPROM. It contains checksum and version.
struct BlockHeader {
    uint32_t checksum;
    uint16_t version;
};

/// Calibration parameters for the single point.
struct CalibrationValuePointConfiguration {
    /// Value set on DAC by the calibration module.
    float dac;
    /// Real value, in volts, set by the user who reads it on the instrument (voltmeter and ampermeter).
    float value;
    /// Value read from ADC.
    float adc;
};

#define MAX_CALIBRATION_POINTS 20
/// Calibration remark maximum length.
#define CALIBRATION_REMARK_MAX_LENGTH 32

/// Calibration parameters for the voltage and current.
/// There are three points defined: `min`, `mid` and `max`.
/// Only `min` and `max` are used in actual calculations -
/// `mid` is only used for the validity checking.
/// Here is how `DAC` value is calculated from the `real_value` set by user:
/// `DAC = min.dac + (real_value - min.val) * (max.dac - min.dac) / (max.val - min.val);`
/// And here is how `real_value` is calculated from the `ADC` value:
/// `real_value = min.val + (ADC - min.adc) * (max.val - min.val) / (max.adc - min.adc);`
struct CalibrationValueConfiguration {
    unsigned int numPoints;
    CalibrationValuePointConfiguration points[MAX_CALIBRATION_POINTS];
};

/// A structure where calibration parameters for the channel are stored.
struct CalibrationConfiguration {
    /// Used by the persist_conf.
    BlockHeader header;

    /// Calibration parameters for the voltage.
    CalibrationValueConfiguration u;

    /// Calibration parameters for the currents in both ranges.
    CalibrationValueConfiguration i[2];

    /// Date when calibration is saved.
    uint32_t calibrationDate;

    /// Remark about calibration set by user.
    char calibrationRemark[CALIBRATION_REMARK_MAX_LENGTH + 1];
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
    uint16_t latestModuleRevision;
    FlashMethod flashMethod;
    uint32_t spiBaudRatePrescaler;
    bool spiCrcCalculationEnable;
    uint8_t numPowerChannels;
    uint8_t numOtherChannels;
    bool isResyncSupported;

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

    virtual Module *createModule() = 0;

    virtual TestResult getTestResult();
    virtual void setTestResult(TestResult testResult);

    virtual void boot();
    virtual psu::Channel *createPowerChannel(int slotIndex, int channelIndex, int subchannelIndex);
    virtual void initChannels();
    virtual void tick();
    virtual void writeUnsavedData();
    virtual void onPowerDown();
    virtual void resync();

    virtual void onSpiIrq();
    virtual void onSpiDmaTransferCompleted(int status);

    virtual gui::Page *getPageFromId(int pageId);
    virtual void animatePageAppearance(int previousPageId, int activePageId);
    virtual int getSlotView(SlotViewType slotViewType, int slotIndex, int cursor);
    virtual int getSlotSettingsPageId();
    virtual int getLabelsAndColorsPageId();

    virtual void onLowPriorityThreadMessage(uint8_t type, uint32_t param);
    virtual void onHighPriorityThreadMessage(uint8_t type, uint32_t param);

    virtual void resetPowerChannelProfileToDefaults(int channelIndex, uint8_t *buffer);
    virtual void getPowerChannelProfileParameters(int channelIndex, uint8_t *buffer);
    virtual void setPowerChannelProfileParameters(int channelIndex, uint8_t *buffer, bool mismatch, int recallOptions, int &numTrackingChannels);
    virtual bool writePowerChannelProfileProperties(psu::profile::WriteContext &ctx, const uint8_t *buffer);
    virtual bool readPowerChannelProfileProperties(psu::profile::ReadContext &ctx, uint8_t *buffer);
    virtual bool getProfileOutputEnable(uint8_t *buffer);
    virtual float getProfileUSet(uint8_t *buffer);
    virtual float getProfileISet(uint8_t *buffer);
    virtual bool testAutoRecallValuesMatch(uint8_t *bufferRecall, uint8_t *bufferDefault);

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
#ifdef EEZ_PLATFORM_SIMULATOR
    virtual bool setDigitalInputData(int subchannelIndex, uint8_t data, int *err);
#endif

    virtual bool getDigitalInputRange(int subchannelIndex, uint8_t pin, uint8_t &range, int *err);
    virtual bool setDigitalInputRange(int subchannelIndex, uint8_t pin, uint8_t range, int *err);

    virtual bool getDigitalInputSpeed(int subchannelIndex, uint8_t pin, uint8_t &speed, int *err);
    virtual bool setDigitalInputSpeed(int subchannelIndex, uint8_t pin, uint8_t speed, int *err);

    virtual bool getDigitalOutputData(int subchannelIndex, uint8_t &data, int *err);
    virtual bool setDigitalOutputData(int subchannelIndex, uint8_t data, int *err);

    virtual bool getSourceMode(int subchannelIndex, SourceMode &mode, int *err);
    virtual bool setSourceMode(int subchannelIndex, SourceMode mode, int *err);

    virtual bool getSourceCurrentRange(int subchannelIndex, uint8_t &range, int *err);
    virtual bool setSourceCurrentRange(int subchannelIndex, uint8_t range, int *err);

    virtual bool getSourceVoltageRange(int subchannelIndex, uint8_t &range, int *err);
    virtual bool setSourceVoltageRange(int subchannelIndex, uint8_t range, int *err);

    virtual bool getMeasureMode(int subchannelIndex, MeasureMode &mode, int *err);
    virtual bool setMeasureMode(int subchannelIndex, MeasureMode mode, int *err);

    virtual bool getMeasureCurrentRange(int subchannelIndex, uint8_t &range, int *err);
    virtual bool setMeasureCurrentRange(int subchannelIndex, uint8_t range, int *err);

    virtual bool getMeasureVoltageRange(int subchannelIndex, uint8_t &range, int *err);
    virtual bool setMeasureVoltageRange(int subchannelIndex, uint8_t range, int *err);

    virtual bool getMeasureNPLC(int subchannelIndex, float &nplc, int *err);
    virtual bool setMeasureNPLC(int subchannelIndex, float nplc, int *err);
    virtual bool getMeasureAperture(int subchannelIndex, float &aperture, int *err);
    virtual bool setMeasureAperture(int subchannelIndex, float aperture, int *err);

    virtual bool isRouteOpen(int subchannelIndex, bool &isRouteOpen, int *err);
    virtual bool routeOpen(ChannelList channelList, int *err);
    virtual bool routeClose(ChannelList channelList, int *err);
    virtual bool routeCloseExclusive(ChannelList channelList, int *err);

    virtual bool getSwitchMatrixNumRows(int &numRows, int *err);
    virtual bool getSwitchMatrixNumColumns(int &numColumns, int *err);
    static const int MAX_SWITCH_MATRIX_LABEL_LENGTH = 5;
    virtual bool setSwitchMatrixRowLabel(int rowIndex, const char *label, int *err);
    virtual bool getSwitchMatrixRowLabel(int columnIndex, char *label, size_t labelLength, int *err);
    virtual bool setSwitchMatrixColumnLabel(int rowIndex, const char *label, int *err);
    virtual bool getSwitchMatrixColumnLabel(int columnIndex, char *label, size_t labelLength, int *err);

    virtual bool getRelayCycles(int subchannelIndex, uint32_t &relayCycles, int *err);
    
    virtual bool outputEnable(int subchannelIndex, bool enable, int *err);
    virtual bool isOutputEnabled(int subchannelIndex, bool &enabled, int *err);

    virtual bool getVoltage(int subchannelIndex, float &value, int *err);
    virtual bool setVoltage(int subchannelIndex, float value, int *err);
    virtual bool getMeasuredVoltage(int subchannelIndex, float &value, int *err);
    virtual void getVoltageStepValues(int subchannelIndex, StepValues *stepValues, bool calibrationMode);
    virtual void setVoltageEncoderMode(int subchannelIndex, EncoderMode encoderMode);
    virtual float getVoltageResolution(int subchannelIndex);
    virtual float getVoltageMinValue(int subchannelIndex);
    virtual float getVoltageMaxValue(int subchannelIndex);
    virtual bool isConstantVoltageMode(int subchannelIndex);
    virtual bool isVoltageCalibrationExists(int subchannelIndex);
    virtual bool isVoltageCalibrationEnabled(int subchannelIndex);
    virtual void enableVoltageCalibration(int subchannelIndex, bool enable);

    virtual bool getCurrent(int subchannelIndex, float &value, int *err);
    virtual bool setCurrent(int subchannelIndex, float value, int *err);
    virtual bool getMeasuredCurrent(int subchannelIndex, float &value, int *err);
    virtual void getCurrentStepValues(int subchannelIndex, StepValues *stepValues, bool calibrationMode, bool highRange = false);
    virtual void setCurrentEncoderMode(int subchannelIndex, EncoderMode encoderMode);
    virtual float getCurrentResolution(int subchannelIndex);
    virtual float getCurrentMinValue(int subchannelIndex);
    virtual float getCurrentMaxValue(int subchannelIndex);
    virtual bool isCurrentCalibrationExists(int subchannelIndex);
    virtual bool isCurrentCalibrationEnabled(int subchannelIndex);
    virtual void enableCurrentCalibration(int subchannelIndex, bool enable);

    virtual bool loadChannelCalibration(int subchannelIndex, int *err);
    virtual bool saveChannelCalibration(int subchannelIndex, int *err);
    virtual void initChannelCalibration(int subchannelIndex);
    virtual void startChannelCalibration(int subchannelIndex);
    virtual bool calibrationReadAdcValue(int subchannelIndex, float &adcValue, int *err);
    virtual bool calibrationMeasure(int subchannelIndex, float &measuredValue, int *err);
    virtual void stopChannelCalibration(int subchannelIndex);
    virtual unsigned int getMaxCalibrationPoints(int m_subchannelIndex);
    virtual CalibrationValueType getCalibrationValueType(int subchannelIndex);
    virtual const char *getCalibrationValueRangeDescription(int subchannelIndex);
    virtual bool isCalibrationValueSource(int subchannelIndex);
    virtual void getDefaultCalibrationPoints(int subchannelIndex, CalibrationValueType type, unsigned int &numPoints, float *&points);
    virtual bool getCalibrationConfiguration(int subchannelIndex, CalibrationConfiguration &calConf, int *err);
    virtual bool setCalibrationConfiguration(int subchannelIndex, const CalibrationConfiguration &calConf, int *err);
    virtual bool getCalibrationRemark(int subchannelIndex, const char *&calibrationRemark, int *err);
    virtual bool getCalibrationDate(int subchannelIndex, uint32_t &calibrationDate, int *err);

    virtual int getNumDlogResources(int subchannelIndex);
    virtual DlogResourceType getDlogResourceType(int subchannelIndex, int resourceIndex);
    virtual dlog_file::DataType getDlogResourceDataType(int subchannelIndex, int resourceIndex);
    virtual double getDlogResourceTransformOffset(int subchannelIndex, int resourceIndex);
    virtual double getDlogResourceTransformScale(int subchannelIndex, int resourceIndex);
    virtual const char *getDlogResourceLabel(int subchannelIndex, int resourceIndex);
    virtual float getDlogResourceMinPeriod(int subchannelIndex, int resourceIndex);
    virtual bool isDlogPeriodAllowed(int subchannelIndex, int resourceIndex, float period);
    virtual void onStartDlog();
    virtual void onStopDlog();

    virtual int getNumFunctionGeneratorResources(int subchannelIndex);
    virtual FunctionGeneratorResourceType getFunctionGeneratorResourceType(int subchannelIndex, int resourceIndex);
    virtual bool getFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode &triggerMode, int *err);
    virtual bool setFunctionGeneratorResourceTriggerMode(int subchannelIndex, int resourceIndex, TriggerMode triggerMode, int *err);
    virtual const char *getFunctionGeneratorResourceLabel(int subchannelIndex, int resourceIndex);
	virtual void getFunctionGeneratorAmplitudeInfo(int subchannelIndex, int resourceIndex, FunctionGeneratorResourceType resourceType, float &min, float &max, StepValues *stepValues = nullptr);
	virtual void getFunctionGeneratorFrequencyInfo(int subchannelIndex, int resourceIndex, float &min, float &max, StepValues *stepValues = nullptr);

    virtual int diskDriveInitialize();
    virtual int diskDriveStatus();
    virtual int diskDriveRead(uint8_t *buff, uint32_t sector);
    virtual int diskDriveWrite(uint8_t *buff, uint32_t sector);
    virtual int diskDriveIoctl(uint8_t cmd, void *buff);

    virtual bool getSourcePwmState(int subchannelIndex, bool &enabled, int *err);
    virtual bool setSourcePwmState(int subchannelIndex, bool enabled, int *err);

    virtual bool getSourcePwmFrequency(int subchannelIndex, float &frequency, int *err);
    virtual bool setSourcePwmFrequency(int subchannelIndex, float frequency, int *err);

    virtual bool getSourcePwmDuty(int subchannelIndex, float &duty, int *err);
    virtual bool setSourcePwmDuty(int subchannelIndex, float duty, int *err);

    virtual const char *getPinoutFile();

	virtual bool measureTemperature(int subchannelIndex, float &temperature, int *err);

    virtual bool isCopyToAvailable();
    virtual void copyTo(int slotIndex);

	virtual bool isMicroAmperAllowed(int subchannelIndex);
	virtual bool isAmperAllowed(int subchannelIndex);

    virtual float getMaxTemperature();

    ////////////////////////////////////////////////////////////////////////////
    // Power channel operations dispatched from psu::channel_dispatcher.
    // Base implementations are safe no-ops/defaults for modules without power
    // channels (e.g. DIO/relay modules). PsuModule overrides these with the
    // real behaviour, forwarding to the Channel found via
    // Channel::getBySlotIndex(slotIndex, subchannelIndex).
    // Types that live in bb3/psu/channel.h (DisplayValue, TriggerOnListStop,
    // CurrentRangeSelectionMode, channel_dispatcher::CouplingType) are passed
    // as void*/int here to avoid a header dependency from index.h onto those
    // power-channel-specific headers; callers/overriders cast as needed.
    ////////////////////////////////////////////////////////////////////////////

    virtual bool isTrackingAllowed(int subchannelIndex, int couplingType, int *err) { return false; }

    virtual float getValuePrecision(int subchannelIndex, Unit unit, float value) { return 0; }
    virtual float roundChannelValue(int subchannelIndex, Unit unit, float value) { return value; }

    virtual float getUSet(int subchannelIndex) { float value = 0; getVoltage(subchannelIndex, value, nullptr); return value; }
    virtual float getUMon(int subchannelIndex) { return 0; }
    virtual float getUMonLast(int subchannelIndex) { float value = 0; getMeasuredVoltage(subchannelIndex, value, nullptr); return value; }
    virtual float getUMonDac(int subchannelIndex) { return 0; }
    virtual float getUMonDacLast(int subchannelIndex) { return 0; }
    virtual float getULimit(int subchannelIndex) { return 0; }
    virtual float getUMaxLimit(int subchannelIndex) { return 0; }
    virtual float getUMin(int subchannelIndex) { return getVoltageMinValue(subchannelIndex); }
    virtual float getUDef(int subchannelIndex) { return getVoltageMinValue(subchannelIndex); }
    virtual float getUMax(int subchannelIndex) { return getVoltageMaxValue(subchannelIndex); }
    virtual float getUMaxOvpLimit(int subchannelIndex) { return 0; }
    virtual float getUMaxOvpLevel(int subchannelIndex) { return 0; }
    virtual float getUProtectionLevel(int subchannelIndex) { return 0; }
    virtual void setVoltageEx(int subchannelIndex, float voltage) {}
    virtual void setVoltageStep(int subchannelIndex, float voltageStep) {}
    virtual void setVoltageLimit(int subchannelIndex, float limit) {}
    virtual void setOvpParameters(int subchannelIndex, int state, int type, float level, float delay) {}
    virtual void setOvpState(int subchannelIndex, int state) {}
    virtual void setOvpType(int subchannelIndex, int type) {}
    virtual void setOvpLevel(int subchannelIndex, float level) {}
    virtual void setOvpDelay(int subchannelIndex, float delay) {}

    virtual float getISet(int subchannelIndex) { float value = 0; getCurrent(subchannelIndex, value, nullptr); return value; }
    virtual float getIMon(int subchannelIndex) { return 0; }
    virtual float getIMonLast(int subchannelIndex) { float value = 0; getMeasuredCurrent(subchannelIndex, value, nullptr); return value; }
    virtual float getIMonDac(int subchannelIndex) { return 0; }
    virtual float getILimit(int subchannelIndex) { return 0; }
    virtual float getIMaxLimit(int subchannelIndex) { return getCurrentMaxValue(subchannelIndex); }
    virtual float getIMin(int subchannelIndex) { return getCurrentMinValue(subchannelIndex); }
    virtual float getIDef(int subchannelIndex) { return getCurrentMinValue(subchannelIndex); }
    virtual float getIMax(int subchannelIndex) { return getCurrentMaxValue(subchannelIndex); }
    virtual void setCurrentEx(int subchannelIndex, float current) {}
    virtual void setCurrentStep(int subchannelIndex, float currentStep) {}
    virtual void setCurrentLimit(int subchannelIndex, float limit) {}
    virtual void setOcpParameters(int subchannelIndex, int state, float delay) {}
    virtual void setOcpState(int subchannelIndex, int state) {}
    virtual void setOcpDelay(int subchannelIndex, float delay) {}

    virtual float getPowerLimit(int subchannelIndex) { return 0; }
    virtual float getPowerMinLimit(int subchannelIndex) { return 0; }
    virtual float getPowerMaxLimit(int subchannelIndex) { return 0; }
    virtual float getPowerDefaultLimit(int subchannelIndex) { return 0; }
    virtual float getPowerProtectionLevel(int subchannelIndex) { return 0; }
    virtual void setPowerLimit(int subchannelIndex, float limit) {}

    virtual float getOppLevel(int subchannelIndex) { return 0; }
    virtual float getOppMinLevel(int subchannelIndex) { return 0; }
    virtual float getOppMaxLevel(int subchannelIndex) { return 0; }
    virtual float getOppDefaultLevel(int subchannelIndex) { return 0; }
    virtual void setOppParameters(int subchannelIndex, int state, float level, float delay) {}
    virtual void setOppState(int subchannelIndex, int state) {}
    virtual void setOppLevel(int subchannelIndex, float level) {}
    virtual void setOppDelay(int subchannelIndex, float delay) {}

    virtual void setVoltageRampDuration(int subchannelIndex, float duration) {}
    virtual void setCurrentRampDuration(int subchannelIndex, float duration) {}
    virtual void setOutputDelayDuration(int subchannelIndex, float duration) {}

    virtual void outputEnableOnNextSync(int subchannelIndex, bool enable) {}

    virtual void calibrationEnable(int subchannelIndex, bool enable) {}
    virtual void remoteSensingEnable(int subchannelIndex, bool enable) {}

    virtual bool isTripped(int subchannelIndex, int &channelIndex) { return false; }
    virtual bool isErrorInputVoltageDetectedWhenChannellIsOff(int subchannelIndex, int &channelIndex) { return false; }
    virtual void clearProtection(int subchannelIndex) {}
    virtual void clearOvpProtection(int subchannelIndex) {}
    virtual void clearOcpProtection(int subchannelIndex) {}
    virtual void clearOppProtection(int subchannelIndex) {}
    virtual void clearOtpProtection(int subchannelIndex) {}
    virtual void disableProtection(int subchannelIndex) {}

    virtual bool isOvpTripped(int subchannelIndex) { return false; }
    virtual bool isOcpTripped(int subchannelIndex) { return false; }
    virtual bool isOppTripped(int subchannelIndex) { return false; }
    virtual bool isOtpTripped(int subchannelIndex) { return false; }

    virtual void setOtpParameters(int subchannelIndex, int state, float level, float delay) {}

    virtual void setDisplayViewSettings(int subchannelIndex, void *displayValues, float ytViewRate) {}

    virtual TriggerMode getVoltageTriggerMode(int subchannelIndex) { return TRIGGER_MODE_FIXED; }
    virtual void setVoltageTriggerMode(int subchannelIndex, TriggerMode mode) {}
    virtual TriggerMode getCurrentTriggerMode(int subchannelIndex) { return TRIGGER_MODE_FIXED; }
    virtual void setCurrentTriggerMode(int subchannelIndex, TriggerMode mode) {}

    virtual bool getTriggerOutputState(int subchannelIndex) { return false; }
    virtual void setTriggerOutputState(int subchannelIndex, bool enable) {}

    virtual int getTriggerOnListStop(int subchannelIndex) { return 0; }
    virtual void setTriggerOnListStop(int subchannelIndex, int value) {}

    virtual float getTriggerVoltage(int subchannelIndex) { return 0; }
    virtual void setTriggerVoltage(int subchannelIndex, float value) {}
    virtual float getTriggerCurrent(int subchannelIndex) { return 0; }
    virtual void setTriggerCurrent(int subchannelIndex, float value) {}

    virtual void setDwellList(int subchannelIndex, float *list, uint16_t listLength) {}
    virtual void setVoltageList(int subchannelIndex, float *list, uint16_t listLength) {}
    virtual void setCurrentList(int subchannelIndex, float *list, uint16_t listLength) {}
    virtual void setListCount(int subchannelIndex, uint16_t value) {}

    virtual void setCurrentRangeSelectionMode(int subchannelIndex, int mode) {}
    virtual void enableAutoSelectCurrentRange(int subchannelIndex, bool enable) {}

    // The following are thin dispatch points for direct read/write accessors on
    // psu::Channel state (used by psu::channel_dispatcher). Base implementations are
    // safe no-ops/defaults for modules without power channels; PsuModule overrides
    // these with the real behaviour. Types living in bb3/psu/channel.h (ChannelParams,
    // Channel::Value, ChannelMode, DprogState, MaxCurrentLimitCause, DisplayValue) are
    // passed as void*/int here for the same header-dependency reason noted above.

    virtual int getChannelIndex(int subchannelIndex) { return -1; }
    virtual const void *getChannelParams(int subchannelIndex) { return nullptr; }
    virtual float getUMonAdc(int subchannelIndex) { return 0; }
    virtual float getIMonAdc(int subchannelIndex) { return 0; }
    virtual bool isOutputEnabled(int subchannelIndex) { return false; }
    virtual void remoteProgrammingEnable(int subchannelIndex, bool enable) {}
    virtual bool isRemoteProgrammingEnabled(int subchannelIndex) { return false; }
    virtual bool isRemoteSensingEnabled(int subchannelIndex) { return false; }
    virtual bool isCalibrationEnabled(int subchannelIndex) { return false; }
    virtual bool isCalibrationExists(int subchannelIndex) { return false; }
    virtual bool isCurrentCalibrationExists(int subchannelIndex, uint8_t currentRange) { return false; }
    virtual bool isTrackingEnabled(int subchannelIndex) { return false; }
    virtual bool isTestFailed(int subchannelIndex) { return false; }
    virtual bool isChannelOk(int subchannelIndex) { return false; }
    virtual bool isChannelTripped(int subchannelIndex) { return false; }
    virtual bool isPowerOk(int subchannelIndex) { return false; }
    virtual bool hasSupportForCurrentDualRange(int subchannelIndex) { return false; }
    virtual bool isAutoSelectCurrentRangeEnabled(int subchannelIndex) { return false; }
    virtual int getCurrentRangeSelectionMode(int subchannelIndex) { return 0; }
    virtual uint8_t getCurrentCurrentRange(int subchannelIndex) { return 0; }
    virtual float getDualRangeMax(int subchannelIndex) { return 0; }
    virtual void setCurrentRange(int subchannelIndex, uint8_t currentRange) {}
    virtual bool isVoltageWithinRange(int subchannelIndex, float u) { return false; }
    virtual bool isVoltageLimitExceeded(int subchannelIndex, float u) { return false; }
    virtual bool isCurrentWithinRange(int subchannelIndex, float i) { return false; }
    virtual bool isCurrentLimitExceeded(int subchannelIndex, float i) { return false; }
    virtual bool isPowerLimitExceeded(int subchannelIndex, float u, float i, int *err) { return false; }
    virtual bool isMaxCurrentLimited(int subchannelIndex) { return false; }
    virtual int getMaxCurrentLimitCause(int subchannelIndex) { return 0; }
    virtual const void *getUValue(int subchannelIndex) { return nullptr; }
    virtual const void *getIValue(int subchannelIndex) { return nullptr; }
    virtual float getCurrentLimit(int subchannelIndex) { return 0; }
    virtual float getVoltageStep(int subchannelIndex) { return 0; }
    virtual float getCurrentStep(int subchannelIndex) { return 0; }
    virtual void setVoltageStepRaw(int subchannelIndex, float step) {}
    virtual void setCurrentStepRaw(int subchannelIndex, float step) {}
    virtual float getVoltageRampDuration(int subchannelIndex) { return 0; }
    virtual float getCurrentRampDuration(int subchannelIndex) { return 0; }
    virtual float getOutputDelayDuration(int subchannelIndex) { return 0; }
    virtual int getMode(int subchannelIndex) { return 0; }
    virtual const char *getModeStr(int subchannelIndex) { return ""; }
    virtual int getAdvancedOptionsPageId(int subchannelIndex) { return -1; }
    virtual int getOvpState(int subchannelIndex) { return 0; }
    virtual int getOvpType(int subchannelIndex) { return 0; }
    virtual bool isOvpHwOvpDeactivated(int subchannelIndex) { return false; }
    virtual float getOvpDelay(int subchannelIndex) { return 0; }
    virtual int getOcpState(int subchannelIndex) { return 0; }
    virtual float getOcpDelay(int subchannelIndex) { return 0; }
    virtual int getOppState(int subchannelIndex) { return 0; }
    virtual float getOppDelay(int subchannelIndex) { return 0; }
    virtual void getDisplayValues(int subchannelIndex, void *outDisplayValues) {}
    virtual float getDisplayValueRange(int subchannelIndex, int displayValueIndex) { return 0; }
    virtual float getDisplayValueMaxRange(int subchannelIndex, int displayValueIndex) { return 0; }
    virtual float getYtViewRate(int subchannelIndex) { return 0; }
    virtual int getDprogState(int subchannelIndex) { return 0; }
    virtual void setDprogState(int subchannelIndex, int state) {}
    virtual void getPowerStepValues(int subchannelIndex, StepValues *stepValues) {}
    virtual void setPowerEncoderMode(int subchannelIndex, EncoderMode encoderMode) {}
    virtual void resetChannelHistory(int subchannelIndex) {}
    virtual uint32_t getCurrentHistoryValuePosition(int subchannelIndex) { return 0; }
    virtual void setChannelOperBits(int subchannelIndex, int bitMask, bool on) {}
    virtual void setChannelQuesBits(int subchannelIndex, int bitMask, bool on) {}

#ifdef EEZ_PLATFORM_SIMULATOR
    virtual void setLoadEnabled(int subchannelIndex, bool state) {}
    virtual void setLoad(int subchannelIndex, float load) {}
    virtual bool getLoadEnabled(int subchannelIndex) { return false; }
    virtual float getLoad(int subchannelIndex) { return 0; }
    virtual float getVoltProgExt(int subchannelIndex) { return 0; }
    virtual void setVoltProgExt(int subchannelIndex, float value) {}
#endif

    virtual void dumpDebugVariables(int subchannelIndex, void *context) {}
};

static const int NUM_SLOTS = 5;
extern Module *g_slots[NUM_SLOTS];

Module *getModule(uint16_t moduleType);

int getNumModules();

void getModuleSerialInfo(uint8_t slotIndex, char *serialStr);
bool setModuleSerialInfo(uint8_t slotIndex, const char *serialStr, size_t serialStrLen, int *err);

extern bool g_isCol2Mode;
extern int g_slotIndexes[NUM_SLOTS];

} // namespace eez
