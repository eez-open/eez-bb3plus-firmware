    /*
 * EEZ Modular Firmware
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

#pragma once

#include <math.h>

#include <eez/core/util.h>
#include <bb3/psu/persist_conf.h>
#include <bb3/psu/temp_sensor.h>

#include <scpi/types.h>

#define IS_OVP_VALUE(channel, cpv) (&cpv == &channel->ovp)
#define IS_OCP_VALUE(channel, cpv) (&cpv == &channel->ocp)
#define IS_OPP_VALUE(channel, cpv) (&cpv == &channel->opp)

namespace eez {

struct StepValues;
   
namespace psu {

enum MaxCurrentLimitCause {
    MAX_CURRENT_LIMIT_CAUSE_NONE,
    MAX_CURRENT_LIMIT_CAUSE_FAN,
    MAX_CURRENT_LIMIT_CAUSE_TEMPERATURE
};

extern int CH_NUM;

namespace calibration {
struct Value;
}

enum DisplayValueType {
    DISPLAY_VALUE_VOLTAGE,
    DISPLAY_VALUE_CURRENT,
    DISPLAY_VALUE_POWER 
};

enum DisplayValueScale {
    DISPLAY_VALUE_SCALE_AUTO,
    DISPLAY_VALUE_SCALE_LIMIT,
    DISPLAY_VALUE_SCALE_MAXIMUM,
    DISPLAY_VALUE_SCALE_CUSTOM,
};

struct DisplayValue {
    uint8_t type;
	uint8_t scale;
    float range;

    Unit getUnit();
    float getRange(PowerChannel *channel);
    float getMaxRange(PowerChannel *channel);
};

enum TriggerOnListStop {
    TRIGGER_ON_LIST_STOP_OUTPUT_OFF,
    TRIGGER_ON_LIST_STOP_SET_TO_FIRST_STEP,
    TRIGGER_ON_LIST_STOP_SET_TO_LAST_STEP,
    TRIGGER_ON_LIST_STOP_STANDBY
};

enum CurrentRangeSelectionMode {
    CURRENT_RANGE_SELECTION_USE_BOTH,
    CURRENT_RANGE_SELECTION_ALWAYS_HIGH,
    CURRENT_RANGE_SELECTION_ALWAYS_LOW
};

enum CurrentRange { CURRENT_RANGE_HIGH, CURRENT_RANGE_LOW };

enum VoltageProtectionType {
    VOLTAGE_PROTECTION_TYPE_HW = 1,
    VOLTAGE_PROTECTION_TYPE_SW = 0
};

enum AdcDataType {
    ADC_DATA_TYPE_U_MON,
    ADC_DATA_TYPE_I_MON,
    ADC_DATA_TYPE_U_MON_DAC,
    ADC_DATA_TYPE_I_MON_DAC,
};

enum ChannelFeatures {
    CH_FEATURE_VOLT = (1 << 0),
    CH_FEATURE_CURRENT = (1 << 1),
    CH_FEATURE_POWER = (1 << 2),
    CH_FEATURE_OE = (1 << 3),
    CH_FEATURE_RPROG = (1 << 5),
    CH_FEATURE_RPOL = (1 << 6),
    CH_FEATURE_CURRENT_DUAL_RANGE = (1 << 7),
    CH_FEATURE_HW_OVP = (1 << 8),
    CH_FEATURE_COUPLING = (1 << 9),
    CH_FEATURE_DINPUT = (1 << 10),
    CH_FEATURE_DOUTPUT = (1 << 11)
};

struct ChannelParams {
    float U_MIN;
    float U_DEF;
    float U_MAX;
    
    float U_MIN_STEP;
    float U_DEF_STEP;
    float U_MAX_STEP;

    unsigned int U_CAL_NUM_POINTS;
    float *U_CAL_POINTS;
    float U_CAL_I_SET;

    float I_MIN;
    float I_DEF;
    float I_MAX;
    
    float I_MON_MIN;

    float I_MIN_STEP;
    float I_DEF_STEP;
    float I_MAX_STEP; 

    float I_LOW_RANGE_MAX;
    
    unsigned int I_CAL_NUM_POINTS;
    float *I_CAL_POINTS;
    float I_CAL_U_SET;

    unsigned int I_LOW_RANGE_CAL_NUM_POINTS;
    float *I_LOW_RANGE_CAL_POINTS;
    float I_LOW_RANGE_CAL_U_SET;

    bool OVP_DEFAULT_STATE;
    float OVP_MIN_DELAY;
    float OVP_DEFAULT_DELAY;
    float OVP_MAX_DELAY;

    bool OCP_DEFAULT_STATE;
    float OCP_MIN_DELAY;
    float OCP_DEFAULT_DELAY;
    float OCP_MAX_DELAY;

    bool OPP_DEFAULT_STATE;
    float OPP_MIN_DELAY;
    float OPP_DEFAULT_DELAY;
    float OPP_MAX_DELAY;
    float OPP_MIN_LEVEL;
    float OPP_DEFAULT_LEVEL;

    float PTOT;

    float U_RESOLUTION;
    float U_RESOLUTION_DURING_CALIBRATION;
    float I_RESOLUTION;
    float I_RESOLUTION_DURING_CALIBRATION;
    float I_LOW_RESOLUTION;
    float I_LOW_RESOLUTION_DURING_CALIBRATION;
    float P_RESOLUTION;

    float VOLTAGE_GND_OFFSET; // [V], (1375 / 65535) * (40V | 50V)
    float CURRENT_GND_OFFSET; // [A]

    /// Maximum difference, in percentage, between ADC
    /// and real value during calibration.
    float CALIBRATION_DATA_TOLERANCE_PERCENT;

    /// Maximum difference, in percentage, between calculated mid value
    /// and real mid value during calibration.
    float CALIBRATION_MID_TOLERANCE_PERCENT;

    /// Returns features present (check ChannelFeatures) in board revision of this channel.
    uint32_t features;

    uint32_t MON_REFRESH_RATE_MS;

    float U_RAMP_DURATION_MIN_VALUE;

    float OCP_TRIP_LEVEL_PERCENT;
    float OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_HIGH_RANGE;
    float OCP_TRIP_LEVEL_PERCENT_MIN_VALUE_LOW_RANGE;

    uint32_t DAC_MIN;
    uint32_t DAC_MAX;
};

/// Runtime protection binary flags (alarmed, tripped)
struct ProtectionFlags {
    unsigned alarmed : 1;
    unsigned tripped : 1;
};

/// Runtime protection values
struct ProtectionValue {
    ProtectionFlags flags;
    uint32_t alarmStartedMs;
};

enum ChannelMode {
    CHANNEL_MODE_UR,
    CHANNEL_MODE_CC,
    CHANNEL_MODE_CV
};

static const float OUTPUT_DELAY_DURATION_MIN_VALUE = 0.001f;
static const float OUTPUT_DELAY_DURATION_MAX_VALUE = 10.0f;
static const float OUTPUT_DELAY_DURATION_DEF_VALUE = 0.01f;
static const float OUTPUT_DELAY_DURATION_PREC = 0.001f;

static const float RAMP_DURATION_MIN_VALUE = 0.002f;
static const float RAMP_DURATION_MAX_VALUE = 10.0f;
static const float RAMP_DURATION_DEF_VALUE_U = 0.01f;
static const float RAMP_DURATION_DEF_VALUE_I = 0;
static const float RAMP_DURATION_PREC = 0.001f;

typedef float(*YtDataGetValueFunctionPointer)(uint32_t rowIndex, uint8_t columnIndex, float *max);

struct ChannelHistory {
    friend struct PowerChannel;

    ChannelHistory(PowerChannel& channel_) : channel(channel_) {}

    void reset();
    void update();

    static YtDataGetValueFunctionPointer getChannelHistoryValueFuncs(int powerChannelIndex);

protected:
    bool historyStarted;
    float uHistory[CHANNEL_HISTORY_SIZE];
    float iHistory[CHANNEL_HISTORY_SIZE];
    uint32_t historyPosition;
    uint32_t historyLastTickMs;

private: 
    PowerChannel& channel;

    static inline float getChannelHistoryValue(PowerChannel &channel, uint32_t rowIndex, uint8_t columnIndex, float *max);

    static float getChannel0HistoryValue(uint32_t rowIndex, uint8_t columnIndex, float *max);
    static float getChannel1HistoryValue(uint32_t rowIndex, uint8_t columnIndex, float *max);
    static float getChannel2HistoryValue(uint32_t rowIndex, uint8_t columnIndex, float *max);
    static float getChannel3HistoryValue(uint32_t rowIndex, uint8_t columnIndex, float *max);
    static float getChannel4HistoryValue(uint32_t rowIndex, uint8_t columnIndex, float *max);
    static float getChannel5HistoryValue(uint32_t rowIndex, uint8_t columnIndex, float *max);
};

enum DibChannelType {
    DIB_CHANNEL_TYPE_POWER = 0,
    DIB_CHANNEL_TYPE_DIGITAL_INPUT = 1,
    DIB_CHANNEL_TYPE_DIGITAL_OUTPUT = 2,
    DIB_CHANNEL_TYPE_ANALOG_INPUT = 3,
    DIB_CHANNEL_TYPE_ANALOG_OUTPUT = 4,
    DIB_CHANNEL_TYPE_PWM_SOURCE = 5,
    DIB_CHANNEL_TYPE_RELAY = 6,
    DIB_CHANNEL_TYPE_ROUTE = 7,
    DIB_CHANNEL_TYPE_TEMPERATURE = 8,
    DIB_CHANNEL_TYPE_USER = 1000,
};


/// PSU channel.
struct DibChannel {
    // Slot and subchannel index. Slot index starts from 0. Subchannel index is used in case
    // when module has multiple channels, and starts from 0.
    DibChannelType channelType;
    ChannelAddress channelAddress;

    DibChannel(DibChannelType channelType_, uint8_t slotIndex, uint8_t subchannelIndex)
        : channelType(channelType_)
    {
        channelAddress.slotIndex = slotIndex;
        channelAddress.subchannelIndex = subchannelIndex;
    }

    virtual void init() = 0;
    virtual void queueFields() = 0;
};

struct PowerChannel : public DibChannel {
    friend class DigitalAnalogConverter;
    friend struct calibration::Value;
    friend struct ChannelHistory;

public:
    /// Binary flags for the channel protection configuration
    struct ProtectionConfigurationFlags {
        /// Is OVP enabled?
        unsigned u_state : 1;
        /// Is OCP enabled?
        unsigned i_state : 1;
        /// Is OPP enabled?
        unsigned p_state : 1;
        /// HW(1) or SW(0)?
        unsigned u_type : 1;
    };

    /// Channel OVP, OVP and OPP configuration parameters like level and delay.
    struct ChannelProtectionConfiguration {
        BlockHeader header;

        ProtectionConfigurationFlags flags;

        float u_delay;
        float u_level;
        float i_delay;
        float p_delay;
        float p_level;
    };

    /// Channel binary flags like output enabled, sense enabled, ...
    struct Flags {
        unsigned outputEnabled : 1;
        unsigned doOutputEnableOnNextSync: 1;
        unsigned outputEnabledValueOnNextSync: 1;
        unsigned reserved1 : 1;
        unsigned senseEnabled : 1;
        unsigned cvMode : 1;
        unsigned ccMode : 1;
        unsigned powerOk : 1;
        unsigned calEnabled : 1;
        unsigned rprogEnabled : 1;
        unsigned reserved2 : 1;
        unsigned rpol : 1; // remote sense reverse polarity is detected
        unsigned voltageTriggerMode : 2;
        unsigned currentTriggerMode : 2;
        unsigned triggerOutputState : 1;
        unsigned triggerOnListStop : 3;
        unsigned currentRangeSelectionMode : 2; // see enum CurrentRangeSelectionMode
        unsigned autoSelectCurrentRange : 1;    // switch between 5A/50mA depending on Imon
        unsigned currentCurrentRange : 1;       // 0: 5A, 1:50mA
        unsigned trackingEnabled : 1;
    };

    /// Voltage and current data set and measured during runtime.
    struct Value {
        float set;
    
        float mon_adc; // uncalibrated

        float mon_last; // calibrated, latest measurement
        float mon; // calibrated, average value
        float mon_prev;
        MovingAverage<float, double, NUM_ADC_AVERAGING_VALUES> monMovingAverage;
        bool mon_measured;

        float mon_dac_last;
        float mon_dac;
        float mon_dac_prev;
        MovingAverage<float, double, NUM_ADC_AVERAGING_VALUES> monDacMovingAverage;
        bool mon_dac_measured;

        float step;
        float limit;

        float min;
        float def;
        float max;

        float triggerLevel;
        float rampDuration;

        void init(float set_, float step_, float limit_);
        void resetMonValues();
        void addMonDacValue(float value, float precision);
        void addMonValue(float value, float precision);
    };

#ifdef EEZ_PLATFORM_SIMULATOR
    /// Per channel simulator data
    struct Simulator {
        bool oe;
        bool load_enabled;
        float load;
        float u_set;
        float u_dac;
        float i_set;
        float i_dac;
        float temperature[temp_sensor::NUM_TEMP_SENSORS];
        float voltProgExt;

        void setLoadEnabled(bool value);
        bool getLoadEnabled();

        void setLoad(float value);
        float getLoad();

        void setVoltProgExt(float value);
        float getVoltProgExt();
    };
#endif // EEZ_PLATFORM_SIMULATOR

    static PowerChannel *g_channels[CH_MAX];
    /// Slot and subchannel index of each power channel, indexed by (power) channel index.
    /// Subchannel indexes of the power channels in a slot are not necessarily 0, 1, ...
    /// (e.g. DIB generic module takes them from the metadata).
    static ChannelAddress g_channelAddress[CH_MAX];

    /// Get channel instance
    /// \param channel_index Zero based channel index, greater then or equal to 0 and less then
    /// CH_MAX. \returns Reference to channel.
    static inline PowerChannel &get(int powerChannelIndex) {
        if (powerChannelIndex < 0 || powerChannelIndex >= CH_NUM) {
            powerChannelIndex = 0;
        }
        return *g_channels[powerChannelIndex];
    }

    static inline PowerChannel *getBySlotIndex(ChannelAddress channelAddress) {
        for (int powerChannelIndex = 0; powerChannelIndex < CH_NUM; powerChannelIndex++) {
            if (
                g_channelAddress[powerChannelIndex].slotIndex == channelAddress.slotIndex &&
                g_channelAddress[powerChannelIndex].subchannelIndex == channelAddress.subchannelIndex
            ) {
                return g_channels[powerChannelIndex];
            }
        }
        return nullptr;
    }

    /// Save and disable OE for all the channels.
    static void saveAndDisableOE();

    /// Restore previously saved OE state for all the channels.
    static void restoreOE();

    /// Starts from 0.
    uint8_t powerChannelIndex;

    ChannelParams params;

    Flags flags;

    Value u;
    Value i;

    float p_limit;

    CalibrationConfiguration cal_conf;
    ChannelProtectionConfiguration prot_conf;

    ProtectionValue ovp;
    ProtectionValue ocp;
    ProtectionValue opp;

    DisplayValue displayValues[2];
    float ytViewRate;

    float outputDelayDuration;

    static const size_t CHANNEL_LABEL_MAX_LENGTH = 10;
    char label[CHANNEL_LABEL_MAX_LENGTH + 1];
    uint8_t color;

#ifdef EEZ_PLATFORM_SIMULATOR
    Simulator simulator;
#endif // EEZ_PLATFORM_SIMULATOR

    PowerChannel(uint8_t slotIndex, uint8_t powerChannelIndex, uint8_t subchannelIndex);

    void init() override {}

    void initParams(uint16_t moduleRevision);

    /// Is channel test failed?
    bool isTestFailed();

    /// Is channel test ok?
    bool isTestOk();

    /// Is channel ready to work with?
    bool isOk();

    /// Called by main loop, used for channel maintenance.
    void tick();

    /// Called from channel driver when ADC data is ready.
    void onAdcData(AdcDataType adcDataType, float value);

    static void updateAllChannels();

    /// Is channel output enabled?
    bool isOutputEnabled();

    static void syncOutputEnable();

    /// Enable/disable channel output on all channels depending on inhibited state
    static void onInhibitedChanged(bool inhibited);

    /// Enable/disable channel calibration.
    void calibrationEnable(bool enabled);
    void calibrationEnableNoEvent(bool enabled);

    /// Is channel calibration enabled?
    bool isCalibrationEnabled();

    /// Enable/disable remote sensing.
    void remoteSensingEnable(bool enable);

    /// Is remote sensing enabled?
    bool isRemoteSensingEnabled();

    /// Enable/disable remote programming.
    void remoteProgrammingEnable(bool enable);

    /// Is remote programming enabled?
    bool isRemoteProgrammingEnabled();

    float getCalibratedVoltage(float value);
    float getCalibratedCurrent(float value);

    /// Set channel voltage level.
    void setVoltage(float voltage);

    /// Set channel current level
    void setCurrent(float current);

    /// Is channel calibrated, voltage or current?
    bool isCalibrationExists();

    bool isVoltageCalibrationExists();
    bool isCurrentCalibrationExists(uint8_t currentRange);

    virtual bool isOvpEnabled() { return prot_conf.flags.u_state; }

    /// Is OVP, OCP or OPP tripped?
    bool isTripped();

    /// Clear channel protection tripp state.
    void clearProtection(bool clearOTP = true);
    void clearOvpProtection();
    void clearOcpProtection();
    void clearOppProtection();
    void clearOtpProtection();

    /// Disable protection for this channel
    void disableProtection();

    /// Turn on/off bit in SCPI Questinable Instrument Isummary register for this channel.
    void setQuesBits(int bit_mask, bool on);

    /// Turn on/off bit in SCPI Operational Instrument Isummary register for this channel.
    void setOperBits(int bit_mask, bool on);

    /// Is channel in CV (constant voltage) mode?
    bool isCvMode() const {
        return flags.cvMode && !flags.ccMode;
    }

    /// Is channel in CC (constant current) mode?
    bool isCcMode() const {
        return flags.ccMode && !flags.cvMode;
    }

    /// Returns "CC", "CV" or "UR"
    ChannelMode getMode() const;
    const char *getModeStr() const;

    /// Returns currently set voltage limit
    float getVoltageLimit() const;

    /// Returns max. voltage limit
    float getVoltageMaxLimit() const;

    /// Change voltage limit, it will adjust U_SET if necessary.
    void setVoltageLimit(float limit);

    /// Returns currently set current limit
    float getCurrentLimit() const;

    /// Change current limit, it will adjust I_SET if necessary.
    void setCurrentLimit(float limit);

    /// Returns ERR_MAX_CURRENT if max. current is limited or i.max if not
    float getMaxCurrentLimit() const;

    /// Returns true if max current is limited to ERR_MAX_CURRENT.
    bool isMaxCurrentLimited() const;

    /// Returns max. current limit cause
    MaxCurrentLimitCause getMaxCurrentLimitCause() const;

    /// Set current max. limit to ERR_MAX_CURRENT
    void limitMaxCurrent(MaxCurrentLimitCause cause);

    /// Unset current max. limit
    void unlimitMaxCurrent();

    /// Returns currently set power limit
    float getPowerLimit() const;

    /// Returns max. power limit
    float getPowerMaxLimit() const;

    /// Change power limit, it will adjust U_SET or I_SET if necessary.
    void setPowerLimit(float limit);

    bool isVoltageWithinRange(float u);
    bool isVoltageLimitExceeded(float u);

    bool isCurrentWithinRange(float i);
    bool isCurrentLimitExceeded(float i);

    uint32_t getCurrentHistoryValuePosition();

    static void resetHistoryForAllChannels();
    void resetHistory();

    TriggerMode getVoltageTriggerMode();
    void setVoltageTriggerMode(TriggerMode mode);

    TriggerMode getCurrentTriggerMode();
    void setCurrentTriggerMode(TriggerMode mode);

    bool getTriggerOutputState();
    void setTriggerOutputState(bool enabled);

    TriggerOnListStop getTriggerOnListStop();
    void setTriggerOnListStop(TriggerOnListStop value);

    bool hasSupportForCurrentDualRange() const;
    float getLowRangeMaxCurrent() const { return params.I_LOW_RANGE_MAX; }
    float getHighRangeMaxCurrent() const { return params.I_MAX; }
    void setCurrentRangeSelectionMode(CurrentRangeSelectionMode mode);
    CurrentRangeSelectionMode getCurrentRangeSelectionMode() {
        return (CurrentRangeSelectionMode)flags.currentRangeSelectionMode;
    }
    void enableAutoSelectCurrentRange(bool enable);
    bool isAutoSelectCurrentRangeEnabled() {
        return flags.autoSelectCurrentRange ? true : false;
    }
    float getDualRangeMax();
    void setCurrentRange(uint8_t currentRange);

    float getVoltageResolution() const;
    float getCurrentResolution(float value) const;
    float getCurrentResolution() const;
    float getPowerResolution() const;

    bool isMicroAmperAllowed() const;
    bool isAmperAllowed() const;

    float getValuePrecision(Unit unit, float value) const;

    float roundChannelValue(Unit unit, float value) const;

    void doSetVoltage(float value);
    void doSetCurrent(float value);

    float getDualRangeGndOffset();

    //
    // VIRTUAL METHODS
    //

    virtual void getParams(uint16_t moduleRevision) = 0;

    /// Called when device power is turned off, so channel
    /// can do its own housekeeping.
    virtual void onPowerDown();

    /// Reset the channel to default values.
    virtual void reset(bool resetLabelAndColor = true);

    /// Test the channel.
    virtual bool test() = 0;

    virtual void tickSpecific() = 0;

    TestResult getTestResult();

    virtual unsigned getRPol();

    virtual bool isInCcMode() = 0;
    virtual bool isInCvMode() = 0;

    virtual void setOutputEnable(bool enable) = 0;

    virtual void setDacVoltage(uint16_t value) = 0;
    virtual void setDacVoltageFloat(float value) = 0;
    virtual void setDacCurrent(uint16_t value) = 0;
    virtual void setDacCurrentFloat(float value) = 0;

    /// True if the channel's output ramp (TRIGGER_MODE_STEP) is executed by the
    /// module's own onboard MCU (parameters are handed off once and the module
    /// drives the DAC itself) instead of by ramp.cpp interpolating every tick.
    virtual bool hasHardwareOutputRamp() { return false; }
    virtual void setVoltageRamp(float delay, float duration, float triggerLevel) {}
    virtual void setCurrentRamp(float delay, float duration, float triggerLevel) {}

    /// True if the channel's function generator waveform is generated by the
    /// module's own onboard MCU instead of by function_generator.cpp computing
    /// and setting a new DAC value every tick.
    virtual bool hasHardwareOutputWaveform() { return false; }

    virtual void setRemoteSense(bool enable);
    virtual void setRemoteProgramming(bool enable);

    virtual void doSetCurrentRange();

    virtual float getUSet() const;
    virtual float getISet() const;

    virtual void getVoltageStepValues(StepValues *stepValues, bool calibrationMode) = 0;
    virtual void setVoltageEncoderMode(EncoderMode encoderMode) = 0;
    virtual void getCurrentStepValues(StepValues *stepValues, bool calibrationMode, bool highRange = false) = 0;
    virtual void setCurrentEncoderMode(EncoderMode encoderMode) = 0;
    virtual void getPowerStepValues(StepValues *stepValues) = 0;
    virtual void setPowerEncoderMode(EncoderMode encoderMode) = 0;

    virtual bool isPowerLimitExceeded(float u, float i, int *err) = 0;

    virtual float readTemperature() = 0;

    virtual int getAdvancedOptionsPageId();

    const char *getLabel();
    const char *getDefaultLabel();
    const char *getLabelOrDefault() { return *label ? label : getDefaultLabel(); }

    virtual void dumpDebugVariables(scpi_t *context) = 0;

    virtual bool isSignificantInputVoltageDetectedWhenChannellIsOff();
    virtual bool isErrorInputVoltageDetectedWhenChannellIsOff();

    //
    //
    //

protected:
    void doRemoteSensingEnable(bool enable);
    void doRemoteProgrammingEnable(bool enable);
    float getITrip();
    void protectionEnter(ProtectionValue &cpv, bool hwOvp);

    ChannelHistory *channelHistory;

private:
    MaxCurrentLimitCause maxCurrentLimitCause;

    int reg_get_ques_isum_bit_mask_for_channel_protection_value(ProtectionValue &cpv);

    void clearProtectionConf();
    void protectionCheck(ProtectionValue &cpv);
    void protectionCheck();

    bool checkSwOvpCondition();
    float getSwOvpProtectionLevel();

    void doCalibrationEnable(bool enable);
    bool isVoltageCalibrationEnabled();
    bool isCurrentCalibrationEnabled();

    void addUMonAdcValue(float value);
    void addIMonAdcValue(float value);
    void addUMonDacAdcValue(float value);
    void addIMonDacAdcValue(float value);

    void setCcMode(bool cc_mode);
    void setCvMode(bool cv_mode);

    void executeOutputEnable(bool enable);
    static void executeOutputEnableForAllPowerChannels(bool inhibited);

    uint32_t autoRangeCheckLastTickCountMs;
    void doAutoSelectCurrentRange();
};

extern int g_errorPowerChannelIndex;

} // namespace psu
} // namespace eez
