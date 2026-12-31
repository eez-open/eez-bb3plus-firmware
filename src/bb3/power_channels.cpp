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

#include <math.h>
#include <string.h>
#include <stdio.h>

#include <atomic>

#include <eez/conf-internal.h>
#include <eez/core/util.h>

#include <scpi/scpi.h>

#include <bb3-protocol.h>

#include <bb3/tasks.h>
#include <bb3/debug_log.h>
#include <bb3/platform/platform.h>
#include <bb3/firmware.h>
#include <bb3/system.h>
#include <bb3/event_queue.h>
#include <bb3/calibration/module_calibration.h>
#include <bb3/history/history.h>
#include <bb3/list/list_program.h>
#include <bb3/list/list_feeder.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/mqtt.h>
#include <bb3/power_channels.h>
#include <bb3/coupling/coupling.h>
#include <bb3/scpi/regs.h>
#include <bb3/scpi/scpi.h>
#include <bb3/tracking/tracking.h>
#include <bb3/trigger.h>

#include <bb3/module/module.h>
#include <bb3/module/module-channel.h>
#include <bb3/module/module-client.h>
#include <bb3/module/module-scpi-client.h>

namespace eez {

int CH_NUM = 0;

namespace power_channels {

using namespace modules;

// the registry (CHn)
static ModuleChannel *g_powerChannels[CH_MAX];

// from the status of the channel (STATus:INSTrument:ISUMmary?)
static bool isTripped(const ModuleChannel *powerChannel) {
    return (powerChannel->quesCondition & (BB3_QUES_OVP | BB3_QUES_OCP | BB3_QUES_OPP)) != 0;
}

static bool isOutputEnabled(const ModuleChannel *powerChannel) {
    return !(powerChannel->operCondition & BB3_OPER_OE_OFF);
}

// Temperature: a power channel above CH_OTP_POWER_DOWN_TEMP for more than
// CH_OTP_POWER_DOWN_DELAY while the power is up (checkTemperature, the module
// thread every TEMPERATURE_POLL_PERIOD_MS) trips a bit in
// g_highTemperatureTripped, the control thread powers down (tick).
static const uint32_t TEMPERATURE_POLL_PERIOD_MS = 1000;
struct HighTemperature {
    bool high = false;
    uint32_t since = 0;
    // the module connection the state belongs to (ModuleClient::connectionSeq)
    uint32_t connectionSeq = 0;
};
static HighTemperature g_highTemperature[CH_MAX];
static std::atomic<uint32_t> g_highTemperatureTripped{0};
// the last temperature read by checkTemperature (NAN if not known), when it
// was read (millis) and if the module has the command; a temperature older
// than TEMPERATURE_MAX_AGE_MS is not known (the module thread doesn't poll)
static const uint32_t TEMPERATURE_MAX_AGE_MS = 3 * TEMPERATURE_POLL_PERIOD_MS;
static std::atomic<float> g_temperature[CH_MAX];
static std::atomic<uint32_t> g_temperatureTime[CH_MAX];
static std::atomic<bool> g_hasTemperature[CH_MAX];

// checkCalibration, the module thread
static const uint32_t CALIBRATION_POLL_PERIOD_MS = 1000;
static std::atomic<bool> g_highCurrentCalibrated[CH_MAX];

// the output in the last status (addToHistory)
static bool g_outputOn[CH_MAX];

// Lists: a feeder per power channel, fed from the module thread while the
// module runs the trigger (runLists .. stopLists), see list_feeder.h
static list::ListFeeder g_listFeeders[CH_MAX];
static std::atomic<bool> g_feedLists[NUM_SLOTS];
// the channel in the trigger mode LIST has the exit condition STANDBY
static bool g_listExitStandby[CH_MAX];

// The AC power of the modules (platform::setAcPower): on while the power is up
// (SYSTem:POWer ON), BB3+ doesn't shut down and there is a power channel, as
// BB3 switched it with the power (board::powerUp, board::powerDown). The
// module of a power channel reports a fault while it has no supply (DCP405+:
// PWRGOOD low), so a fault is reported only from AC_POWER_SETTLE_MS after the
// AC power is on; a fault that is still there then is reported at that time.
static const uint32_t AC_POWER_SETTLE_MS = 1000;
// longer than the soft start (ac_power.h): the AC power didn't switch on
static const uint32_t AC_POWER_ON_TIMEOUT_MS = 5000;
static bool g_acPowerRequest;
static uint32_t g_acPowerRequestTime;
static bool g_acPowerOnTimeoutReported;
static bool g_acPowerOn;
static uint32_t g_acPowerOnTime;
static std::atomic<bool> g_acPowerSettled{false};

static void checkTemperature(int slotIndex);
static void checkCalibration(int slotIndex);
static void feedLists(int slotIndex);

static ModuleChannel *get(int powerChannelIndex) {
    if (powerChannelIndex < 0 || powerChannelIndex >= CH_NUM) {
        return nullptr;
    }
    return g_powerChannels[powerChannelIndex];
}

////////////////////////////////////////////////////////////////////////////////
// Hooks

// what BB3+ keeps by the power channel index, for a channel that gets another
// one
static void moveChannel(int from, int to) {
    g_powerChannels[to] = g_powerChannels[from];
    g_highTemperature[to] = g_highTemperature[from];
    g_temperature[to] = g_temperature[from].load();
    g_temperatureTime[to] = g_temperatureTime[from].load();
    g_hasTemperature[to] = g_hasTemperature[from].load();
    g_highCurrentCalibrated[to] = g_highCurrentCalibrated[from].load();
    g_outputOn[to] = g_outputOn[from];
    g_listExitStandby[to] = g_listExitStandby[from];
    list::moveChannelList(from, to);
    labels_and_colors::movePowerChannel(from, to);
}

static void applyRegisterBits(int powerChannelIndex, uint16_t condition, uint16_t event, bool ques);

// After the power channels got other numbers: oldNum is CH_NUM before it.
static void onChannelsRenumbered(int oldNum) {
    for (int i = 0; i < CH_NUM || i < oldNum; i++) {
        bool exists = i < CH_NUM;
        applyRegisterBits(i, exists ? g_powerChannels[i]->quesCondition : 0, 0, true);
        applyRegisterBits(i, exists ? g_powerChannels[i]->operCondition : 0, 0, false);
    }
    labels_and_colors::onPowerChannelsRenumbered();
    mqtt::onPowerChannelsChanged();
}

bool onChannelCreated(ModuleChannel *channel) {
    if (channel->channelType != BB3_CHANNEL_TYPE_POWER || CH_NUM >= CH_MAX) {
        return false;
    }

    ControlThreadLock lock;

    int oldNum = CH_NUM;
    int powerChannelIndex = oldNum;
    while (powerChannelIndex > 0 && g_powerChannels[powerChannelIndex - 1]->channelAddress.slotIndex > channel->channelAddress.slotIndex) {
        powerChannelIndex--;
    }
    bool renumbered = powerChannelIndex < oldNum;
    for (int i = oldNum; i > powerChannelIndex; i--) {
        moveChannel(i - 1, i);
    }

    g_powerChannels[powerChannelIndex] = channel;
    g_highTemperature[powerChannelIndex] = {};
    g_temperature[powerChannelIndex] = NAN;
    g_hasTemperature[powerChannelIndex] = false;
    g_highCurrentCalibrated[powerChannelIndex] = false;
    g_outputOn[powerChannelIndex] = false;
    g_listExitStandby[powerChannelIndex] = false;
    CH_NUM = oldNum + 1;

    list::resetChannelList(powerChannelIndex);

    if (renumbered) {
        labels_and_colors::clearPowerChannel(powerChannelIndex);
        tracking::onPowerChannelInserted(powerChannelIndex);
        onChannelsRenumbered(oldNum);
    }

    // the first power channel of the module: the jobs in the module thread
    int slotIndex = channel->channelAddress.slotIndex;
    if (getFirstPowerChannelIndex(slotIndex) == powerChannelIndex) {
        Module *module = getModule(slotIndex);
        if (module) {
            module->client.addPeriodicJob(TEMPERATURE_POLL_PERIOD_MS, [slotIndex] { checkTemperature(slotIndex); });
            module->client.addPeriodicJob(CALIBRATION_POLL_PERIOD_MS, [slotIndex] { checkCalibration(slotIndex); });
            module->client.addPeriodicJob(list::ListFeeder::POLL_PERIOD_MS, [slotIndex] { feedLists(slotIndex); });
        }
    }

    return true;
}

void onModuleRemoved(int slotIndex) {
    ControlThreadLock lock;

    stopLists(slotIndex);

    int oldNum = CH_NUM;
    for (int i = CH_NUM - 1; i >= 0; i--) {
        if (g_powerChannels[i]->channelAddress.slotIndex != slotIndex) {
            continue;
        }
        tracking::onPowerChannelRemoved(i);
        // first the others move, so g_powerChannels never has an index
        // without a channel below CH_NUM
        for (int j = i; j + 1 < CH_NUM; j++) {
            moveChannel(j + 1, j);
        }
        CH_NUM--;
        labels_and_colors::clearPowerChannel(CH_NUM);
    }

    if (CH_NUM != oldNum) {
        onChannelsRenumbered(oldNum);
    }
}

// The status of the channel to the BB3+ registers: a bit that went to 1 and
// back between the polls is set and cleared, so the BB3+ event register
// latches it, as the module event register did.
static void applyRegisterBits(int powerChannelIndex, uint16_t condition, uint16_t event, bool ques) {
    for (int bit = 0; bit < 16; bit++) {
        uint16_t mask = (uint16_t)(1 << bit);
        bool on = (condition & mask) != 0;
        if ((event & mask) && !on) {
            if (ques) {
                scpi::reg_set_ques_isum_bit(powerChannelIndex, mask, true);
            } else {
                scpi::reg_set_oper_isum_bit(powerChannelIndex, mask, true);
            }
        }
        if (ques) {
            scpi::reg_set_ques_isum_bit(powerChannelIndex, mask, on);
        } else {
            scpi::reg_set_oper_isum_bit(powerChannelIndex, mask, on);
        }
    }
}

// The output and the protections of the channel to the field history.
static void addToHistory(ModuleChannel *channel, int powerChannelIndex, uint16_t quesEvent, uint16_t operCondition,
                         uint16_t operEvent) {
    int slotIndex = channel->channelAddress.slotIndex;
    int channelIndex = channel->channelAddress.channelIndex;

    bool on = !(operCondition & BB3_OPER_OE_OFF);
    bool wasOn = g_outputOn[powerChannelIndex];
    g_outputOn[powerChannelIndex] = on;
    // switched off since the last status: if it was off then, it was on in
    // between (e.g. a protection tripped at once)
    bool switchedOff = !on && (wasOn || (operEvent & BB3_OPER_OE_OFF));
    if (!wasOn && (on || switchedOff)) {
        history::addEvent(history::EVENT_OUTPUT_ON, slotIndex, channelIndex);
    }

    static const struct {
        uint16_t bit;
        const char *name;
    } TRIPS[] = {
        { BB3_QUES_OVP, "OVP" },
        { BB3_QUES_OCP, "OCP" },
        { BB3_QUES_OPP, "OPP" },
        { BB3_QUES_TEMP, "OTP" },
        { BB3_QUES_FAULT, "FAULT" },
    };
    for (const auto &trip : TRIPS) {
        // without the AC power every channel has a fault
        if ((quesEvent & trip.bit) && (trip.bit != BB3_QUES_FAULT || (g_powerIsUp && g_acPowerSettled))) {
            history::addEvent(history::EVENT_TRIP, slotIndex, channelIndex, trip.name);
        }
    }

    if (switchedOff) {
        history::addEvent(history::EVENT_OUTPUT_OFF, slotIndex, channelIndex);
    }
}

void onChannelStatus(ModuleChannel *channel, uint16_t quesCondition, uint16_t quesEvent, uint16_t operCondition, uint16_t operEvent) {
    int powerChannelIndex = getPowerChannelIndex(channel->channelAddress);
    if (powerChannelIndex == -1) {
        return;
    }

    applyRegisterBits(powerChannelIndex, quesCondition, quesEvent, true);
    applyRegisterBits(powerChannelIndex, operCondition, operEvent, false);

    addToHistory(channel, powerChannelIndex, quesEvent, operCondition, operEvent);

    // the module already handled them, BB3+ applies its own settings
    // (shutdown or all outputs off when tripped)
    if (quesEvent & (BB3_QUES_OVP | BB3_QUES_OCP | BB3_QUES_OPP)) {
        onProtectionTripped();
    }

    // over-temperature of a coupled channel: the other coupled channels off too
    if ((quesEvent & BB3_QUES_TEMP) && (quesCondition & BB3_QUES_TEMP)) {
        coupling::onChannelOverTemperature(powerChannelIndex);
    }

    if ((quesEvent & BB3_QUES_FAULT) && g_powerIsUp && g_acPowerSettled) {
        scpi::generateError(SCPI_ERROR_FAULT_DETECTED, channel->channelAddress.slotIndex, channel->channelAddress.channelIndex);
        powerDownOnlyPowerChannels();
    }
}

static void acPowerTick() {
    uint32_t now = millis();

    bool request = CH_NUM > 0 && g_powerIsUp && !g_shutdownInProgress;
    if (request != g_acPowerRequest) {
        g_acPowerRequest = request;
        g_acPowerRequestTime = now;
        g_acPowerOnTimeoutReported = false;
        platform::setAcPower(request);
        DebugLogInfo(debug_log::LEVEL_BASIC, "system", "AC power of the modules %s", request ? "on" : "off");
    }

    bool on = request && platform::isAcPowerOn();
    if (on && !g_acPowerOn) {
        g_acPowerOnTime = now;
    }
    g_acPowerOn = on;

    if (request && !on && !g_acPowerOnTimeoutReported && now - g_acPowerRequestTime > AC_POWER_ON_TIMEOUT_MS) {
        g_acPowerOnTimeoutReported = true;
        DebugLogError(debug_log::LEVEL_BASIC, "system", "The AC power of the modules has not switched on");
    }

    bool settled = on && now - g_acPowerOnTime >= AC_POWER_SETTLE_MS;
    if (settled == g_acPowerSettled) {
        return;
    }
    g_acPowerSettled = settled;

    if (settled) {
        for (int i = 0; i < CH_NUM; i++) {
            ModuleChannel *channel = g_powerChannels[i];
            if (channel->statusReceived && (channel->quesCondition & BB3_QUES_FAULT) && g_powerIsUp) {
                scpi::generateError(SCPI_ERROR_FAULT_DETECTED, channel->channelAddress.slotIndex, channel->channelAddress.channelIndex);
                powerDownOnlyPowerChannels();
            }
        }
    }
}

// The module measures the temperature of the channel (MEASure:TEMPerature?,
// NAN if it can't).
static void checkTemperature(int slotIndex) {
    Module *module = getModule(slotIndex);
    if (!module) {
        return;
    }
    uint32_t connectionSeq = module->client.connectionSeq;

    uint32_t now = millis();
    for (int i = 0; i < CH_NUM; i++) {
        ModuleChannel *channel = g_powerChannels[i];
        if (channel->channelAddress.slotIndex != slotIndex) {
            continue;
        }

        HighTemperature &state = g_highTemperature[i];
        if (state.connectionSeq != connectionSeq) {
            // the temperature while disconnected is unknown
            state.connectionSeq = connectionSeq;
            state.high = false;
        }

        float temperature = NAN;
        ScpiClient scpi(channel->channelAddress);
        bool hasTemperature = scpi.has("MEAS:TEMP?");
        if (g_powerIsUp && hasTemperature) {
            if (scpi.queryNumber("MEAS:TEMP?", temperature)) {
                temperature = NAN;
            }
        }
        g_hasTemperature[i] = hasTemperature;
        g_temperature[i] = temperature;
        g_temperatureTime[i] = now;

        if (isNaN(temperature) || temperature <= CH_OTP_POWER_DOWN_TEMP) {
            state.high = false;
        } else if (!state.high) {
            state.high = true;
            state.since = now;
        } else if (now - state.since > CH_OTP_POWER_DOWN_DELAY * 1000u) {
            g_highTemperatureTripped |= 1u << i;
            state.high = false;
        }
    }
}

static bool isCalibrating(const ModuleChannel *channel) {
    return (channel->operCondition & BB3_OPER_CALI) != 0;
}

static bool readHighCurrentCalibrated(const ModuleChannel *channel) {
    calibration::CalibratedValue value;
    value.channelAddress = channel->channelAddress;
    if (calibration::readSelectedIndex(value.channelAddress, value.index) || value.index == calibration::NO_VALUE) {
        return false;
    }
    calibration::ValueInfo info;
    return calibration::readInfo(value, info) == 0 && info.unit == UNIT_AMPER && info.max >= FAN_CALIBRATION_CURRENT;
}

static void checkCalibration(int slotIndex) {
    for (int i = 0; i < CH_NUM; i++) {
        ModuleChannel *channel = g_powerChannels[i];
        if (channel->channelAddress.slotIndex == slotIndex) {
            g_highCurrentCalibrated[i] = isCalibrating(channel) && readHighCurrentCalibrated(channel);
        }
    }
}

void tick() {
    acPowerTick();

    uint32_t tripped = g_highTemperatureTripped.exchange(0);
    for (int powerChannelIndex = 0; tripped; powerChannelIndex++, tripped >>= 1) {
        if (tripped & 1) {
            event_queue::pushEvent(event_queue::EVENT_ERROR_HIGH_TEMPERATURE_CH1 + powerChannelIndex);
            changePowerState(false);
        }
    }
}

float getTemperature(int powerChannelIndex) {
    if (powerChannelIndex < 0 || powerChannelIndex >= CH_NUM) {
        return NAN;
    }
    if (millis() - g_temperatureTime[powerChannelIndex] > TEMPERATURE_MAX_AGE_MS) {
        return NAN;
    }
    return g_temperature[powerChannelIndex];
}

bool hasTemperature(int powerChannelIndex) {
    return powerChannelIndex >= 0 && powerChannelIndex < CH_NUM && g_hasTemperature[powerChannelIndex];
}

// isOk: the flag stays set when the module stops answering
bool isHighCurrentCalibrated(int powerChannelIndex) {
    return isOk(powerChannelIndex) && g_highCurrentCalibrated[powerChannelIndex] && isCalibrating(g_powerChannels[powerChannelIndex]);
}

int startLists(int slotIndex, int &errorPowerChannelIndex) {
    for (int i = 0; i < CH_NUM; i++) {
        ModuleChannel *channel = g_powerChannels[i];
        if (channel->channelAddress.slotIndex != slotIndex) {
            continue;
        }

        ScpiClient scpi(channel->channelAddress);
        if (!scpi.has("LIST:BUFF:DEF")) {
            continue;
        }

        bb3_trigger_mode_t uMode;
        bb3_trigger_mode_t iMode;
        getTriggerModes(i, uMode, iMode);
        if (uMode != BB3_TRIGGER_MODE_LIST) {
            continue;
        }

        // the follower of a coupling runs the leader's list, halved
        int listPowerChannelIndex = i;
        float uScale = 1.0f;
        float iScale = 1.0f;
        coupling::getFollowerList(slotIndex, listPowerChannelIndex, uScale, iScale);

        int err = g_listFeeders[i].start(channel->channelAddress, listPowerChannelIndex, uScale, iScale);
        if (err) {
            errorPowerChannelIndex = i;
            return err;
        }

        // the STANDBY exit condition is done by BB3+ (trigger.cpp)
        ScpiResult result;
        int exitCondition;
        g_listExitStandby[i] =
            !scpi.query("TRIG:EXIT:COND?", result) &&
            result.getChoice(0, TRIGGER_ON_LIST_STOP_MNEMONICS, sizeof(TRIGGER_ON_LIST_STOP_MNEMONICS) / sizeof(TRIGGER_ON_LIST_STOP_MNEMONICS[0]), exitCondition) &&
            exitCondition == BB3_LIST_STOP_STANDBY;
    }
    return 0;
}

// the feeding needs the module thread without pauses (ModuleClient::timeCritical)
static void setFeedLists(int slotIndex, bool feed) {
    g_feedLists[slotIndex] = feed;
    Module *module = getModule(slotIndex);
    if (module) {
        module->client.timeCritical = feed;
    }
}

void runLists(int slotIndex) {
    bool active = false;
    for (int i = 0; i < CH_NUM; i++) {
        if (g_powerChannels[i]->channelAddress.slotIndex == slotIndex && g_listFeeders[i].isActive()) {
            active = true;
        }
    }
    setFeedLists(slotIndex, active);
}

void stopLists(int slotIndex) {
    setFeedLists(slotIndex, false);
    for (int i = 0; i < CH_NUM; i++) {
        if (g_powerChannels[i]->channelAddress.slotIndex == slotIndex) {
            g_listFeeders[i].stop();
            g_listExitStandby[i] = false;
        }
    }
}

// the module thread, every ListFeeder::POLL_PERIOD_MS
static void feedLists(int slotIndex) {
    if (!g_feedLists[slotIndex]) {
        return;
    }
    for (int i = 0; i < CH_NUM; i++) {
        if (g_powerChannels[i]->channelAddress.slotIndex == slotIndex) {
            g_listFeeders[i].tick();
        }
    }
}

bool isListExitStandby() {
    for (int i = 0; i < CH_NUM; i++) {
        if (g_listExitStandby[i]) {
            return true;
        }
    }
    return false;
}

////////////////////////////////////////////////////////////////////////////////
// The power channels

int getPowerChannelIndex(ChannelAddress channelAddress) {
    for (int i = 0; i < CH_NUM; i++) {
        auto powerChannel = g_powerChannels[i];
        if (
            powerChannel->channelAddress.slotIndex == channelAddress.slotIndex &&
            powerChannel->channelAddress.channelIndex == channelAddress.channelIndex
        ) {
            return i;
        }
    }
    return -1;
}

bool isPowerChannel(ChannelAddress channelAddress) {
    return getPowerChannelIndex(channelAddress) != -1;
}

ChannelAddress getChannelAddress(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    return powerChannel ? powerChannel->channelAddress : ChannelAddress{};
}

bool getChannelAddress(int powerChannelIndex, int &slotIndex, int &channelIndex) {
    auto powerChannel = get(powerChannelIndex);
    if (!powerChannel) {
        return false;
    }
    slotIndex = powerChannel->channelAddress.slotIndex;
    channelIndex = powerChannel->channelAddress.channelIndex;
    return true;
}

int16_t getErrorChannel(int powerChannelIndex) {
    int slotIndex;
    int channelIndex;
    if (!getChannelAddress(powerChannelIndex, slotIndex, channelIndex)) {
        return 0;
    }
    return scpi::toErrorChannel(slotIndex, channelIndex);
}

int getFirstPowerChannelIndex(int slotIndex) {
    for (int i = 0; i < CH_NUM; i++) {
        if (g_powerChannels[i]->channelAddress.slotIndex == slotIndex) {
            return i;
        }
    }
    return -1;
}

bool isOk(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    if (!powerChannel) {
        return false;
    }
    Module *module = getModule(powerChannel->channelAddress.slotIndex);
    return module && module->enabled && module->canTalk() &&
        module->getTestResult() == TEST_OK && module->client.isConnected() && powerChannel->statusReceived;
}

bool isOutputEnabled(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    return powerChannel && isOutputEnabled(powerChannel);
}

bool isTripped(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    return powerChannel && isTripped(powerChannel);
}

int outputEnable(int powerChannelIndex, bool enable, bool byUser, int *errorPowerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    if (!powerChannel) {
        return SCPI_ERROR_HARDWARE_MISSING;
    }

    ChannelAddress channelAddress = powerChannel->channelAddress;
    auto send = [channelAddress, enable, byUser](int *errorPowerChannelIndex) {
        ScpiClient scpi(channelAddress);
        return byUser ? scpi.userCommand("OUTP", { enable }, errorPowerChannelIndex) : scpi.command("OUTP", { enable });
    };
    if (isControlThread()) {
        Module *module = getModule(channelAddress.slotIndex);
        if (module) {
            module->client.post([send] {
                send(nullptr);
            });
        }
        return 0;
    }
    return send(errorPowerChannelIndex);
}

// The SCPI client of the power channel. For an invalid index one without a
// module: its commands return SCPI_ERROR_HARDWARE_MISSING and its queries
// fail, instead of going to the module channel of ChannelAddress{}.
static ScpiClient getScpiClient(int powerChannelIndex) {
    auto powerChannel = get(powerChannelIndex);
    return powerChannel ? ScpiClient(powerChannel->channelAddress) : ScpiClient(-1);
}

static bb3_trigger_mode_t readTriggerMode(const ScpiClient &scpi, const char *header) {
    ScpiResult result;
    int mode;
    if (scpi.query(header, result) || !result.getChoice(0, TRIGGER_MODE_MNEMONICS, sizeof(TRIGGER_MODE_MNEMONICS) / sizeof(TRIGGER_MODE_MNEMONICS[0]), mode)) {
        return BB3_TRIGGER_MODE_FIXED;
    }
    return (bb3_trigger_mode_t)mode;
}

void getTriggerModes(int powerChannelIndex, bb3_trigger_mode_t &uMode, bb3_trigger_mode_t &iMode) {
    ScpiClient scpi = getScpiClient(powerChannelIndex);
    uMode = readTriggerMode(scpi, "VOLT:MODE?");
    iMode = readTriggerMode(scpi, "CURR:MODE?");
}

int setTriggerModes(int powerChannelIndex, bb3_trigger_mode_t mode) {
    ScpiClient scpi = getScpiClient(powerChannelIndex);
    int err = scpi.command("VOLT:MODE", { TRIGGER_MODE_MNEMONICS[mode] });
    if (!err) {
        err = scpi.command("CURR:MODE", { TRIGGER_MODE_MNEMONICS[mode] });
    }
    return err;
}

void getRampAndDelay(int powerChannelIndex, RampAndDelay &rampAndDelay) {
    bb3_trigger_mode_t uMode, iMode;
    getTriggerModes(powerChannelIndex, uMode, iMode);
    rampAndDelay.enabled = uMode == BB3_TRIGGER_MODE_STEP || iMode == BB3_TRIGGER_MODE_STEP;

    ScpiClient scpi = getScpiClient(powerChannelIndex);

    rampAndDelay.triggerVoltage = 0;
    scpi.queryNumber("VOLT:TRIG?", rampAndDelay.triggerVoltage);
    rampAndDelay.triggerVoltageMin = 0;
    scpi.queryNumber("VOLT?", { BB3_SCPI_NUMBER_MIN }, rampAndDelay.triggerVoltageMin);
    rampAndDelay.triggerVoltageMax = 0;
    scpi.queryNumber("VOLT?", { BB3_SCPI_NUMBER_MAX }, rampAndDelay.triggerVoltageMax);

    rampAndDelay.triggerCurrent = 0;
    scpi.queryNumber("CURR:TRIG?", rampAndDelay.triggerCurrent);
    rampAndDelay.triggerCurrentMin = 0;
    scpi.queryNumber("CURR?", { BB3_SCPI_NUMBER_MIN }, rampAndDelay.triggerCurrentMin);
    rampAndDelay.triggerCurrentMax = 0;
    scpi.queryNumber("CURR?", { BB3_SCPI_NUMBER_MAX }, rampAndDelay.triggerCurrentMax);

    rampAndDelay.voltageRampDuration = 0;
    scpi.queryNumber("VOLT:RAMP:DUR?", rampAndDelay.voltageRampDuration);
    rampAndDelay.voltageRampDurationMin = RAMP_DURATION_MIN_VALUE;
    scpi.queryNumber("VOLT:RAMP:DUR?", { BB3_SCPI_NUMBER_MIN }, rampAndDelay.voltageRampDurationMin);

    rampAndDelay.currentRampDuration = 0;
    scpi.queryNumber("CURR:RAMP:DUR?", rampAndDelay.currentRampDuration);

    rampAndDelay.outputDelayDuration = 0;
    scpi.queryNumber("OUTP:DEL:DUR?", rampAndDelay.outputDelayDuration);
}

int setRampAndDelay(const RampAndDelay *rampAndDelay) {
    bool triggerAborted = false;
    auto abortTrigger = [&triggerAborted] {
        if (!triggerAborted) {
            trigger::abort();
            triggerAborted = true;
        }
    };

    for (int i = 0; i < CH_NUM; i++) {
        // the follower of a series or parallel coupling gets the leader's ramp
        // and delay through the leader's coupling fields
        int slotIndex, channelIndex;
        if (getChannelAddress(i, slotIndex, channelIndex) && coupling::isFollower(slotIndex)) {
            continue;
        }

        const RampAndDelay &channel = rampAndDelay[i];
        ScpiClient scpi = getScpiClient(i);

        bb3_trigger_mode_t uMode, iMode;
        getTriggerModes(i, uMode, iMode);

        int err = 0;
        if (channel.enabled) {
            err = scpi.command("VOLT:TRIG", { channel.triggerVoltage });
            if (!err) {
                err = scpi.command("VOLT:RAMP:DUR", { channel.voltageRampDuration });
            }
            if (!err) {
                err = scpi.command("CURR:TRIG", { channel.triggerCurrent });
            }
            if (!err) {
                err = scpi.command("CURR:RAMP:DUR", { channel.currentRampDuration });
            }
            if (!err) {
                err = scpi.command("OUTP:DEL:DUR", { channel.outputDelayDuration });
            }

            if (!err && !(uMode == BB3_TRIGGER_MODE_STEP && iMode == BB3_TRIGGER_MODE_STEP)) {
                abortTrigger();
                err = setTriggerModes(i, BB3_TRIGGER_MODE_STEP);
                if (!err) {
                    err = scpi.command("OUTP:TRIG", { true });
                }
            }
        } else if (uMode == BB3_TRIGGER_MODE_STEP || iMode == BB3_TRIGGER_MODE_STEP) {
            abortTrigger();
            err = setTriggerModes(i, BB3_TRIGGER_MODE_FIXED);
        }

        if (err) {
            return err;
        }
    }

    return 0;
}

} // namespace power_channels
} // namespace eez
