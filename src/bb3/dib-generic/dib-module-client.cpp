/*
 * Copyright (C) 2026-present, Envox d.o.o.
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

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <chrono>

#include <eez/conf-internal.h>

#include <scpi/scpi.h>

#include <bb3p-dib-module.h>

#include <bb3/firmware.h>
#include <bb3/system.h>
#include <bb3/tasks.h>
#include <bb3/psu/psu.h>
#include <bb3/psu/datetime.h>
#include <bb3/psu/event_queue.h>
#include <bb3/scpi/regs.h>

#include "dib-generic.h"
#include "dib-funcgen-scpi.h"
#include "dib-module-client.h"
#include "dib-scpi-client.h"

namespace eez {
namespace dib_generic {

using namespace psu;

static const uint32_t STATUS_POLL_PERIOD_MS = 100;
// the end of the trigger (BB3+ idle again) soon after the module
static const uint32_t TRIGGER_POLL_PERIOD_MS = ListFeeder::POLL_PERIOD_MS;
static const uint32_t VALUES_POLL_PERIOD_MS = 1000;
static const uint32_t FUNCGEN_POLL_PERIOD_MS = 2000;
static const uint32_t DATETIME_PERIOD_MS = 60000;
static const uint32_t IDLE_PERIOD_MS = 20;
static const uint32_t SYNC_STATUS_TIMEOUT_MS = 100;
static const uint32_t WAIT_JOBS_TIMEOUT_MS = 2000;

// events read in one status poll at most
static const int MAX_EVENTS_PER_POLL = 8;

////////////////////////////////////////////////////////////////////////////////

// The threads of the clients start working after the boot: before it every
// thread is "the PSU thread" (isPsuThread()), the SCPI client refuses it.
static void waitForBoot() {
    while (!g_isBooted) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

void ModuleClient::start(GenericModule *module_) {
    module = module_;
    std::thread(&ModuleClient::threadMain, this).detach();
}

void ModuleClient::post(std::function<void()> job) {
    {
        std::lock_guard<std::mutex> lock(jobsMutex);
        jobs.push_back(std::move(job));
        postedJobs++;
    }
    wakeUp.notify_one();
}

void ModuleClient::run(std::function<void()> job) {
    if (isPsuThread()) {
        post(std::move(job));
    } else {
        job();
    }
}

void ModuleClient::refreshFuncgen() {
    funcgenRefreshRequested = true;
    wakeUp.notify_one();
}

void ModuleClient::runJobs() {
    for (;;) {
        std::function<void()> job;
        {
            std::lock_guard<std::mutex> lock(jobsMutex);
            if (jobs.empty()) {
                return;
            }
            job = std::move(jobs.front());
            jobs.pop_front();
        }
        job();
        doneJobs++;
    }
}

bool ModuleClient::waitJobs(uint32_t timeoutMs) {
    uint32_t posted = postedJobs;
    uint32_t startTime = millis();
    while ((int32_t)(doneJobs - posted) < 0) {
        if (millis() - startTime >= timeoutMs) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

void ModuleClient::threadMain() {
    waitForBoot();

    for (;;) {
        {
            std::unique_lock<std::mutex> lock(jobsMutex);
            uint32_t waitMs = feedLists || pollTrigger ? ListFeeder::POLL_PERIOD_MS : IDLE_PERIOD_MS;
            wakeUp.wait_for(lock, std::chrono::milliseconds(waitMs), [this] {
                return !jobs.empty() || (funcgenRefreshRequested && !feedLists) || statusRequestSeq != statusPolledSeq;
            });
        }

        if (!getScpiTransport(module->slotIndex) || !ScpiClient(module->slotIndex).has("*STB?")) {
            // not connected (or the module doesn't have the status commands),
            // the jobs fail at once, no status
            connected = false;
            runJobs();
            statusPolledSeq = statusRequestSeq.load();
            continue;
        }

        if (!connected) {
            onConnected();
            connected = true;
        }

        runJobs();

        uint32_t now = millis();

        uint32_t statusSeq = statusRequestSeq;
        if (statusSeq != statusPolledSeq || now - statusPollTime >= STATUS_POLL_PERIOD_MS) {
            statusPollTime = now;
            pollStatus();
            std::lock_guard<std::mutex> lock(statusMutex);
            statusPolledSeq = statusSeq;
        }

        if (pollTrigger) {
            pollTriggerState();
        }

        if (feedLists) {
            for (auto &listFeeder : listFeeders) {
                listFeeder.tick();
            }
        }

        if (now - valuesPollTime >= VALUES_POLL_PERIOD_MS) {
            valuesPollTime = now;
            pollValues();
        }

        // the limits too after a command forwarded to the module (e.g. a
        // range change) or a change BB3+ made; it takes a while, so it waits
        // for the end of a list run, the lists are fed without pauses
        if (!feedLists) {
            uint32_t count = getForwardedCommandCount(module->slotIndex);
            bool changed = funcgenRefreshRequested.exchange(false) || count != forwardedCommandCount;
            if (changed || now - funcgenPollTime >= FUNCGEN_POLL_PERIOD_MS) {
                forwardedCommandCount = count;
                funcgenPollTime = now;
                readFuncgen(changed);
            }
        }

        if (now - datetimeSentTime >= DATETIME_PERIOD_MS) {
            sendDateTime();
        }
    }
}

// After the module (re)connected: BB3+ reads everything again.
void ModuleClient::onConnected() {
    {
        std::lock_guard<std::mutex> lock(statusMutex);
        receivedStatus.clear();
        receivedEvents.clear();
    }

    sendDateTime();

    for (unsigned i = 0; i < module->numChannels; i++) {
        DibChannel *channel = module->channels[i];
        if (channel->isPowerChannel()) {
            readLimits(channel);
        }
        readFuncgenCatalog(channel);
    }

    // the status at once, then only when it changes
    statusPollTime = 0;
    pollStatus();

    pollValues();
    valuesPollTime = millis();

    readFuncgen(true);
    funcgenPollTime = millis();
    forwardedCommandCount = getForwardedCommandCount(module->slotIndex);
}

////////////////////////////////////////////////////////////////////////////////
// Status and events

void ModuleClient::pollStatus() {
    ScpiClient scpi(module->slotIndex);

    int stb;
    if (scpi.queryInt("*STB?", stb)) {
        return;
    }

    bool firstPoll;
    {
        std::lock_guard<std::mutex> lock(statusMutex);
        firstPoll = receivedStatus.empty();
    }

    if (firstPoll || (stb & (BB3P_STB_QUES | BB3P_STB_OPER))) {
        ScpiResult isum;
        if (!scpi.query("STAT:INST:ISUM?", isum)) {
            std::lock_guard<std::mutex> lock(statusMutex);
            unsigned numChannels = (unsigned)isum.count() / 4;
            if (receivedStatus.size() < numChannels) {
                receivedStatus.resize(numChannels, ChannelStatus{ 0, 0, 0, 0 });
            }
            for (unsigned i = 0; i < numChannels; i++) {
                int quesCondition = 0, quesEvent = 0, operCondition = 0, operEvent = 0;
                isum.getInt(4 * i, quesCondition);
                isum.getInt(4 * i + 1, quesEvent);
                isum.getInt(4 * i + 2, operCondition);
                isum.getInt(4 * i + 3, operEvent);
                ChannelStatus &status = receivedStatus[i];
                status.quesCondition = (uint16_t)quesCondition;
                status.operCondition = (uint16_t)operCondition;
                // the events the PSU thread didn't take yet are kept
                status.quesEvent |= (uint16_t)quesEvent;
                status.operEvent |= (uint16_t)operEvent;
            }
            statusReceived = true;
        }
    }

    if (stb & BB3P_STB_EAV) {
        for (int n = 0; n < MAX_EVENTS_PER_POLL; n++) {
            ScpiResult result;
            int type = BB3P_EVENT_TYPE_NONE, channel = BB3P_SCPI_NO_CHANNEL;
            std::string text;
            if (scpi.query("SYST:EVEN?", result) || !result.getInt(0, type) || type == BB3P_EVENT_TYPE_NONE) {
                break;
            }
            result.getInt(1, channel);
            result.getText(2, text);

            std::lock_guard<std::mutex> lock(statusMutex);
            receivedEvents.push_back(Event{ (uint8_t)type, (uint8_t)channel, text });
        }
    }
}

uint32_t ModuleClient::requestStatus() {
    uint32_t requestSeq = ++statusRequestSeq;
    wakeUp.notify_one();
    return requestSeq;
}

bool ModuleClient::waitStatus(uint32_t requestSeq, uint32_t timeoutMs) {
    uint32_t startTime = millis();
    while ((int32_t)(statusAppliedSeq - requestSeq) < 0) {
        if (!connected || millis() - startTime >= timeoutMs) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

// PSU thread
void ModuleClient::tick() {
    std::vector<ChannelStatus> status;
    std::vector<Event> events;
    uint32_t polledSeq;
    {
        std::lock_guard<std::mutex> lock(statusMutex);
        polledSeq = statusPolledSeq;
        if (statusReceived) {
            statusReceived = false;
            status = receivedStatus;
            for (auto &channelStatus : receivedStatus) {
                channelStatus.quesEvent = 0;
                channelStatus.operEvent = 0;
            }
        }
        events.swap(receivedEvents);
    }

    for (unsigned i = 0; i < status.size() && i < module->numChannels; i++) {
        applyStatus(module->channels[i], status[i]);
    }

    for (auto &event : events) {
        pushEvent(event);
    }

    statusAppliedSeq = polledSeq;
}

// The status of the channel to the BB3+ registers (power channels): a bit
// that went to 1 and back between the polls is set and cleared, so the BB3+
// event register latches it, as the module event register did.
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

void ModuleClient::applyStatus(DibChannel *channel, const ChannelStatus &status) {
    channel->quesCondition = status.quesCondition;
    channel->operCondition = status.operCondition;
    channel->statusReceived = true;

    int powerChannelIndex = channel->powerChannelIndex;
    if (powerChannelIndex == -1) {
        return;
    }

    applyRegisterBits(powerChannelIndex, status.quesCondition, status.quesEvent, true);
    applyRegisterBits(powerChannelIndex, status.operCondition, status.operEvent, false);

    // the module already handled them, BB3+ applies its own settings
    // (shutdown or all outputs off when tripped)
    if (status.quesEvent & (BB3P_QUES_OVP | BB3P_QUES_OCP | BB3P_QUES_OPP)) {
        onProtectionTripped();
    }

    if ((status.quesEvent & BB3P_QUES_FAULT) && g_powerIsUp) {
        generateChannelError(SCPI_ERROR_CH1_FAULT_DETECTED, powerChannelIndex);
        powerDownOnlyPowerChannels();
    }
}

// the event to the event log, with the label of the channel
void ModuleClient::pushEvent(const Event &event) {
    char text[event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
    DibChannel *channel = module->findChannel(event.channel);
    if (channel && channel->isPowerChannel()) {
        snprintf(text, sizeof(text), "%s %s", power_channels::getLabelOrDefault(channel->powerChannelIndex), event.text.c_str());
    } else if (channel) {
        snprintf(text, sizeof(text), "%s %s", *channel->label ? channel->label : channel->getDefaultLabel(), event.text.c_str());
    } else {
        snprintf(text, sizeof(text), "Slot %d %s", module->slotIndex + 1, event.text.c_str());
    }

    int eventType =
        event.type == BB3P_EVENT_TYPE_ERROR ? event_queue::EVENT_TYPE_ERROR :
        event.type == BB3P_EVENT_TYPE_WARNING ? event_queue::EVENT_TYPE_WARNING :
        event_queue::EVENT_TYPE_INFO;
    event_queue::pushModuleEvent(eventType, text, module->slotIndex, channel ? channel->powerChannelIndex : -1);
}

////////////////////////////////////////////////////////////////////////////////
// Values of the power channels

void ModuleClient::readLimits(DibChannel *channel) {
    ScpiClient scpi(channel->channelAddress);

    float uMin, uMax, iMin, iMax, pMax;
    if (
        scpi.queryNumber("VOLT?", { ScpiArg::MINIMUM }, uMin) ||
        scpi.queryNumber("VOLT?", { ScpiArg::MAXIMUM }, uMax) ||
        scpi.queryNumber("CURR?", { ScpiArg::MINIMUM }, iMin) ||
        scpi.queryNumber("CURR?", { ScpiArg::MAXIMUM }, iMax) ||
        scpi.queryNumber("POW:LIM?", { ScpiArg::MAXIMUM }, pMax)
    ) {
        return;
    }

    float uRampDurationMin;
    if (!scpi.has("VOLT:RAMP:DUR?") || scpi.queryNumber("VOLT:RAMP:DUR?", { ScpiArg::MINIMUM }, uRampDurationMin)) {
        uRampDurationMin = RAMP_DURATION_MIN_VALUE;
    }

    channel->uMin = uMin;
    channel->uMax = uMax;
    channel->iMin = iMin;
    channel->iMax = iMax;
    channel->pMax = pMax;
    channel->uRampDurationMin = uRampDurationMin;
}

void ModuleClient::pollValues() {
    for (unsigned i = 0; i < module->numChannels; i++) {
        DibChannel *channel = module->channels[i];
        ScpiClient scpi(channel->channelAddress);

        if (channel->isPowerChannel()) {
            float value;
            if (!scpi.queryNumber("VOLT?", value)) {
                channel->uSet = value;
            }
            if (!scpi.queryNumber("CURR?", value)) {
                channel->iSet = value;
            }
            if (!scpi.queryNumber("MEAS:VOLT?", value)) {
                channel->uMon = value;
            }
            if (!scpi.queryNumber("MEAS:CURR?", value)) {
                channel->iMon = value;
            }
            if (scpi.has("MEAS:TEMP?")) {
                channel->temperature = !scpi.queryNumber("MEAS:TEMP?", value) ? value : NAN;
            }
        } else if (channel->channelType == DIB_CHANNEL_TYPE_ANALOG_INPUT) {
            // the range of the analog input, for the data logging
            float value;
            const char *header = module->getAnalogInputUnit(i) == UNIT_AMPER ? "SENS:CURR:RANG:UPP?" : "SENS:VOLT:RANG:UPP?";
            if (scpi.has(header) && !scpi.queryNumber(header, value)) {
                channel->rangeUpper = value;
            }
        }
    }
}

void ModuleClient::sendDateTime() {
    datetimeSentTime = millis();

    uint32_t now = datetime::now();
    int year, month, day, hour, minute, second;
    datetime::breakTime(now, year, month, day, hour, minute, second);

    ScpiClient scpi(module->slotIndex);
    if (scpi.has("SYST:DATE") && scpi.has("SYST:TIME")) {
        scpi.command("SYST:DATE", { year, month, day });
        scpi.command("SYST:TIME", { hour, minute, second });
    }
}

////////////////////////////////////////////////////////////////////////////////
// Function generator resources

static std::atomic<uint32_t> g_funcgenCatalogVersion{0};

void ModuleClient::readFuncgenCatalog(DibChannel *channel) {
    ScpiClient scpi(channel->channelAddress);

    std::vector<FuncgenResource> resources;

    ScpiResult catalog;
    if (scpi.has("SYST:CHAN:FUNC?") && !scpi.query("SYST:CHAN:FUNC?", catalog)) {
        for (size_t i = 0; i + 1 < catalog.count(); i += 2) {
            std::string type, label;
            catalog.getText(i, type);
            catalog.getText(i + 1, label);

            FuncgenResource resource;
            memset(&resource, 0, sizeof(resource));
            if (type == "U") {
                resource.type = FUNCTION_GENERATOR_RESOURCE_TYPE_U;
            } else if (type == "I") {
                resource.type = FUNCTION_GENERATOR_RESOURCE_TYPE_I;
            } else if (type == "UI") {
                resource.type = FUNCTION_GENERATOR_RESOURCE_TYPE_U_AND_I;
            } else if (type == "DIG") {
                resource.type = FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL;
            } else {
                continue;
            }
            snprintf(resource.label, sizeof(resource.label), "%s", label.c_str());
            resource.currentType = resource.type == FUNCTION_GENERATOR_RESOURCE_TYPE_U_AND_I ? FUNCTION_GENERATOR_RESOURCE_TYPE_U : resource.type;
            resource.triggerMode = TRIGGER_MODE_FIXED;
            resources.push_back(resource);
        }
    }

    {
        std::lock_guard<std::mutex> lock(module->clientMutex);
        channel->funcgenResources = resources;
    }
    g_funcgenCatalogVersion++;
}

uint32_t getFuncgenCatalogVersion() {
    return g_funcgenCatalogVersion;
}

// Reads the state of the resource from the module, the limits if readLimits.
// Returns false if it couldn't be read.
static bool readFuncgenResource(DibChannel *channel, int resourceIndex, FuncgenResource &resource, bool readLimits) {
    FuncgenScpi scpi(channel->channelAddress, resourceIndex, resource.type);

    if (resource.type == FUNCTION_GENERATOR_RESOURCE_TYPE_U_AND_I) {
        // voltage or current by the source mode of the channel
        ScpiResult result;
        int sourceMode;
        static const char *const SOURCE_MODE_MNEMONICS[] = { "CURR", "VOLT" };
        if (ScpiClient(channel->channelAddress).query("SOUR:FUNC?", result) || !result.getChoice(0, SOURCE_MODE_MNEMONICS, 2, sourceMode)) {
            return false;
        }
        FunctionGeneratorResourceType currentType = sourceMode == SOURCE_MODE_CURRENT ? FUNCTION_GENERATOR_RESOURCE_TYPE_I : FUNCTION_GENERATOR_RESOURCE_TYPE_U;
        if (currentType != resource.currentType) {
            resource.currentType = currentType;
            // the limits of the other mode
            readLimits = true;
        }
        scpi = FuncgenScpi(channel->channelAddress, resourceIndex, resource.currentType);
    }

    TriggerMode triggerMode;
    if (scpi.getTriggerMode(triggerMode)) {
        return false;
    }
    resource.triggerMode = triggerMode;

    if (readLimits) {
        if (
            scpi.getParameterLimit(FuncgenScpi::FREQUENCY, ScpiArg::MINIMUM, resource.frequencyMin) ||
            scpi.getParameterLimit(FuncgenScpi::FREQUENCY, ScpiArg::MAXIMUM, resource.frequencyMax)
        ) {
            return false;
        }
        if (resource.type == FUNCTION_GENERATOR_RESOURCE_TYPE_DIGITAL) {
            // low and high
            resource.amplitudeMin = 0;
            resource.amplitudeMax = 1.0f;
        } else if (
            scpi.getParameterLimit(FuncgenScpi::AMPLITUDE, ScpiArg::MINIMUM, resource.amplitudeMin) ||
            scpi.getParameterLimit(FuncgenScpi::AMPLITUDE, ScpiArg::MAXIMUM, resource.amplitudeMax)
        ) {
            return false;
        }
    }

    // the parameters while the resource is in the function generator, and
    // with the limits (BB3+ starts from them when the resource is added)
    if (triggerMode == TRIGGER_MODE_FUNCTION_GENERATOR || readLimits) {
        if (scpi.getParameters(resource)) {
            return false;
        }
    }

    return true;
}

void ModuleClient::readFuncgen(bool withLimits) {
    for (unsigned i = 0; i < module->numChannels; i++) {
        DibChannel *channel = module->channels[i];

        uint32_t ticket = module->takeReadTicket();

        std::vector<FuncgenResource> resources;
        {
            std::lock_guard<std::mutex> lock(module->clientMutex);
            resources = channel->funcgenResources;
        }

        if (resources.empty()) {
            continue;
        }

        bool ok = true;
        for (size_t j = 0; j < resources.size() && ok; j++) {
            ok = readFuncgenResource(channel, (int)j, resources[j], withLimits);
            if (pollTrigger) {
                pollTriggerState();
            }
        }
        if (!ok) {
            continue;
        }

        std::lock_guard<std::mutex> lock(module->clientMutex);
        if (ticket < channel->funcgenReadTicket || resources.size() != channel->funcgenResources.size()) {
            // a newer read already finished
            continue;
        }
        channel->funcgenReadTicket = ticket;
        for (size_t j = 0; j < resources.size(); j++) {
            FuncgenResource &cached = channel->funcgenResources[j];
            resources[j].version = cached.version;
            if (memcmp(&resources[j], &cached, sizeof(FuncgenResource)) != 0) {
                resources[j].version = cached.version + 1;
                cached = resources[j];
            }
        }
    }
}

void ModuleClient::readFuncgenResourceNow(int subchannelIndex, int resourceIndex) {
    DibChannel *channel = module->findChannel(subchannelIndex);
    if (!channel) {
        return;
    }

    uint32_t ticket = module->takeReadTicket();

    FuncgenResource resource;
    {
        std::lock_guard<std::mutex> lock(module->clientMutex);
        if (resourceIndex < 0 || resourceIndex >= (int)channel->funcgenResources.size()) {
            return;
        }
        resource = channel->funcgenResources[resourceIndex];
    }

    if (!readFuncgenResource(channel, resourceIndex, resource, true)) {
        return;
    }

    std::lock_guard<std::mutex> lock(module->clientMutex);
    if (ticket < channel->funcgenReadTicket || resourceIndex >= (int)channel->funcgenResources.size()) {
        return;
    }
    // a read of the whole channel started before this one is dropped
    channel->funcgenReadTicket = ticket;
    FuncgenResource &cached = channel->funcgenResources[resourceIndex];
    resource.version = cached.version;
    if (memcmp(&resource, &cached, sizeof(FuncgenResource)) != 0) {
        resource.version = cached.version + 1;
        cached = resource;
    }
}

////////////////////////////////////////////////////////////////////////////////
// Trigger

void ModuleClient::pollTriggerState() {
    uint32_t now = millis();
    if (now - triggerPollTime < TRIGGER_POLL_PERIOD_MS) {
        return;
    }
    triggerPollTime = now;

    int state;
    if (!ScpiClient(module->slotIndex).queryInt("TRIG:STAT?", state)) {
        triggerState = (uint8_t)state;
        if (state == BB3P_TRIGGER_STATE_FINISHED) {
            pollTrigger = false;
            feedLists = false;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// The thread for the jobs of all the modules

static std::mutex g_jobsMutex;
static std::condition_variable g_jobsWakeUp;
static std::deque<std::function<void()>> g_jobs;
static bool g_jobsThreadStarted;

static void jobsThreadMain() {
    waitForBoot();

    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> lock(g_jobsMutex);
            g_jobsWakeUp.wait(lock, [] { return !g_jobs.empty(); });
            job = std::move(g_jobs.front());
            g_jobs.pop_front();
        }
        job();
    }
}

void postJob(std::function<void()> job) {
    {
        std::lock_guard<std::mutex> lock(g_jobsMutex);
        if (!g_jobsThreadStarted) {
            g_jobsThreadStarted = true;
            std::thread(jobsThreadMain).detach();
        }
        g_jobs.push_back(std::move(job));
    }
    g_jobsWakeUp.notify_one();
}

void runJob(std::function<void()> job) {
    if (isPsuThread()) {
        postJob(std::move(job));
    } else {
        job();
    }
}

void waitForModuleJobs() {
    if (isPsuThread()) {
        return;
    }

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        GenericModule *module = getGenericModule(slotIndex);
        if (module) {
            module->client.waitJobs(WAIT_JOBS_TIMEOUT_MS);
        }
    }
}

void syncStatus() {
    if (isPsuThread()) {
        return;
    }

    // all the modules at once
    bool requested[NUM_SLOTS] = {};
    uint32_t requestSeqs[NUM_SLOTS];
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        GenericModule *module = getGenericModule(slotIndex);
        if (module && module->client.isConnected()) {
            requestSeqs[slotIndex] = module->client.requestStatus();
            requested[slotIndex] = true;
        }
    }

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (requested[slotIndex]) {
            getGenericModule(slotIndex)->client.waitStatus(requestSeqs[slotIndex], SYNC_STATUS_TIMEOUT_MS);
        }
    }
}

} // namespace dib_generic
} // namespace eez
