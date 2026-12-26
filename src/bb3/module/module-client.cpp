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
#include <stdio.h>
#include <string.h>

#include <chrono>

#include <eez/conf-internal.h>
#include <eez/core/util.h>

#include <scpi/scpi.h>

#include <bb3-protocol.h>

#include <bb3/firmware.h>
#include <bb3/system.h>
#include <bb3/tasks.h>
#include <bb3/event_queue.h>
#include <bb3/fault_alarm.h>
#include <bb3/power_channels.h>
#include <bb3/labels-and-colors/labels-and-colors.h>

#include "module.h"
#include "module-client.h"
#include "module-scpi-client.h"

namespace eez {
namespace modules {

static const uint32_t STATUS_POLL_PERIOD_MS = 100;
// the end of the trigger (BB3+ idle again) soon after the module
static const uint32_t TRIGGER_POLL_PERIOD_MS = 10;
static const uint32_t IDLE_PERIOD_MS = 20;
static const uint32_t SYNC_STATUS_TIMEOUT_MS = 100;
static const uint32_t WAIT_JOBS_TIMEOUT_MS = 2000;

// events read in one status poll at most
static const int MAX_EVENTS_PER_POLL = 8;

// added at boot, before the threads of the clients work (waitForBoot)
static std::vector<ModuleReader> g_moduleReaders;

void addModuleReader(const ModuleReader &reader) {
    g_moduleReaders.push_back(reader);
}

////////////////////////////////////////////////////////////////////////////////

// The threads of the clients start working after the boot: before it every
// thread is "the control thread" (isControlThread()), the SCPI client refuses it.
static void waitForBoot() {
    while (!g_isBooted) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

void ModuleClient::start(Module *module_) {
    module = module_;
    std::thread(&ModuleClient::threadMain, this).detach();
}

void ModuleClient::stop() {
    if (!module) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(jobsMutex);
        stopRequested = true;
    }
    wakeUp.notify_all();
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(jobsMutex);
            if (stopped) {
                return;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void ModuleClient::post(std::function<void()> job) {
    if (!module) {
        // not started: a module without assets, nothing would ever run the job
        return;
    }

    {
        std::lock_guard<std::mutex> lock(jobsMutex);
        if (stopped) {
            return;
        }
        jobs.push_back(std::move(job));
        postedJobs++;
    }
    wakeUp.notify_one();
}

void ModuleClient::run(std::function<void()> job) {
    if (isControlThread()) {
        post(std::move(job));
    } else {
        job();
    }
}

void ModuleClient::addPeriodicJob(uint32_t periodMs, std::function<void()> job) {
    std::lock_guard<std::mutex> lock(jobsMutex);
    periodicJobs.push_back(PeriodicJob{ periodMs, 0, std::move(job) });
}

void ModuleClient::runPeriodicJobs() {
    uint32_t now = millis();
    for (size_t i = 0;; i++) {
        std::function<void()> job;
        {
            std::lock_guard<std::mutex> lock(jobsMutex);
            if (i >= periodicJobs.size()) {
                return;
            }
            PeriodicJob &periodicJob = periodicJobs[i];
            if (now - periodicJob.lastRunTime < periodicJob.periodMs) {
                continue;
            }
            periodicJob.lastRunTime = now;
            job = periodicJob.job;
        }
        job();
    }
}

void ModuleClient::requestRefresh() {
    refreshRequested = true;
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
            uint32_t waitMs = pollTrigger ? TRIGGER_POLL_PERIOD_MS : IDLE_PERIOD_MS;
            for (auto &periodicJob : periodicJobs) {
                if (periodicJob.periodMs < waitMs) {
                    waitMs = periodicJob.periodMs;
                }
            }
            wakeUp.wait_for(lock, std::chrono::milliseconds(waitMs), [this] {
                return stopRequested || !jobs.empty() || (refreshRequested && !timeCritical) || statusRequestSeq != statusPolledSeq;
            });
        }

        if (stopRequested) {
            connected = false;
            for (;;) {
                runJobs();
                std::lock_guard<std::mutex> lock(jobsMutex);
                if (jobs.empty()) {
                    stopped = true;
                    return;
                }
            }
        }

        if (!getScpiTransport(module->slotIndex)) {
            // not connected, the jobs fail at once, no status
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

        runPeriodicJobs();

        // the readers at once after a command forwarded to the module (e.g. a
        // range change) or a change BB3+ made; a refresh takes a while, so it
        // waits for the end of a list run (the lists are fed without pauses)
        if (!timeCritical) {
            uint32_t count = getForwardedCommandCount(module->slotIndex);
            bool changed = refreshRequested.exchange(false) || count != forwardedCommandCount;
            forwardedCommandCount = count;
            refreshReaders(changed);
        }
    }
}

// After the module (re)connected: BB3+ reads everything again.
void ModuleClient::onConnected() {
    connectionSeq++;

    {
        std::lock_guard<std::mutex> lock(statusMutex);
        receivedStatus.clear();
        receivedEvents.clear();
    }

    // the module runtime counts the time from it (Module::queueDateTime)
    module->dateTimeRequested = true;

    for (auto &reader : g_moduleReaders) {
        reader.onConnected(module->slotIndex);
    }

    // the status at once, then only when it changes
    statusPollTime = 0;
    pollStatus();

    refreshReaders(true);
    forwardedCommandCount = getForwardedCommandCount(module->slotIndex);
}

////////////////////////////////////////////////////////////////////////////////
// Status and events

void ModuleClient::pollStatus() {
    ScpiClient scpi(module->slotIndex);

    int stb;
    if (scpi.queryInt(BB3_RUNTIME_COMMAND_STB, stb)) {
        return;
    }

    bool firstPoll;
    {
        std::lock_guard<std::mutex> lock(statusMutex);
        firstPoll = receivedStatus.empty();
    }

    if (firstPoll || (stb & (BB3_STB_QUES | BB3_STB_OPER))) {
        ScpiResult isum;
        if (!scpi.query(BB3_RUNTIME_COMMAND_ISUMMARY, isum)) {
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
                // the events the control thread didn't take yet are kept
                status.quesEvent |= (uint16_t)quesEvent;
                // a fault the module had before the connect (e.g. it kept
                // running while BB3+ restarted) is reported as a new one,
                // its event was read before
                if (firstPoll) {
                    status.quesEvent |= (uint16_t)(quesCondition & BB3_QUES_FAULT);
                    // from the start of the module, not from an output that
                    // was switched off
                    operEvent &= ~BB3_OPER_OE_OFF;
                }
                status.operEvent |= (uint16_t)operEvent;
            }
            statusReceived = true;
        }
    }

    if (stb & BB3_STB_EAV) {
        for (int n = 0; n < MAX_EVENTS_PER_POLL; n++) {
            ScpiResult result;
            int type = BB3_EVENT_TYPE_NONE, channel = BB3_SCPI_NO_CHANNEL;
            std::string text;
            if (scpi.query(BB3_RUNTIME_COMMAND_EVENT_NEXT, result) || !result.getInt(0, type) || type == BB3_EVENT_TYPE_NONE) {
                break;
            }
            result.getInt(1, channel);
            result.getText(2, text);

            std::lock_guard<std::mutex> lock(statusMutex);
            receivedEvents.push_back(Event{ (bb3_event_type_t)type, (uint8_t)channel, text });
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

// Control thread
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

void ModuleClient::applyStatus(ModuleChannel *channel, const ChannelStatus &status) {
    if ((channel->quesCondition & BB3_QUES_PROTECTION) && !(status.quesCondition & BB3_QUES_PROTECTION)) {
        fault_alarm::onProtectionCleared(channel->channelAddress.slotIndex, channel->channelAddress.channelIndex);
    }

    channel->quesCondition = status.quesCondition;
    channel->operCondition = status.operCondition;
    channel->statusReceived = true;

    power_channels::onChannelStatus(channel, status.quesCondition, status.quesEvent, status.operCondition, status.operEvent);
}

// the event to the event log, with the label of the channel: a power channel has its
// own number (CHn), the others also need the one of the slot
void ModuleClient::pushEvent(const Event &event) {
    char text[event_queue::MODULE_EVENT_TEXT_MAX_SIZE];
    ModuleChannel *channel = module->getChannel(event.channel);
    if (channel && channel->channelType == BB3_CHANNEL_TYPE_POWER) {
        snprintf(text, sizeof(text), "%s %s", labels_and_colors::getChannelLabelOrDefault(channel->channelAddress), event.text.c_str());
    } else if (channel) {
        snprintf(text, sizeof(text), "Slot %d %s %s", module->slotIndex + 1,
            labels_and_colors::getChannelLabelOrDefault(channel->channelAddress), event.text.c_str());
    } else {
        snprintf(text, sizeof(text), "Slot %d %s", module->slotIndex + 1, event.text.c_str());
    }

    if (event.type == BB3_EVENT_TYPE_FAULT) {
        event_queue::pushModuleFault(module->slotIndex, channel ? (int)event.channel : -1, text);
        return;
    }

    int eventType =
        event.type == BB3_EVENT_TYPE_ERROR ? event_queue::EVENT_TYPE_ERROR :
        event.type == BB3_EVENT_TYPE_WARNING ? event_queue::EVENT_TYPE_WARNING :
        event_queue::EVENT_TYPE_INFO;
    event_queue::pushModuleEvent(eventType, text);
}

////////////////////////////////////////////////////////////////////////////////
// Module readers

void ModuleClient::refreshReaders(bool changed) {
    readerRefreshTimes.resize(g_moduleReaders.size(), 0);
    for (size_t i = 0; i < g_moduleReaders.size(); i++) {
        uint32_t now = millis();
        if (changed || now - readerRefreshTimes[i] >= g_moduleReaders[i].periodMs) {
            readerRefreshTimes[i] = now;
            g_moduleReaders[i].refresh(module->slotIndex, changed, [this] {
                // the trigger state doesn't wait for the whole refresh
                if (pollTrigger) {
                    pollTriggerState();
                }
            });
        }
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
    if (!ScpiClient(module->slotIndex).queryInt(BB3_RUNTIME_COMMAND_TRIGGER_STATE, state)) {
        triggerState = (bb3_trigger_state_t)state;
        if (state == BB3_TRIGGER_STATE_FINISHED) {
            pollTrigger = false;
            power_channels::stopLists(module->slotIndex);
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
    if (isControlThread()) {
        postJob(std::move(job));
    } else {
        job();
    }
}

void waitForModuleJobs() {
    if (isControlThread()) {
        return;
    }

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        if (module) {
            module->client.waitJobs(WAIT_JOBS_TIMEOUT_MS);
        }
    }
}

// the resets posted (postReset) and the count waitForPostedResets waited for
static std::atomic<uint32_t> g_postedResets{0};
static std::atomic<uint32_t> g_waitedResets{0};

void postReset(Module *module) {
    module->client.post([module] {
        module->resetModule();
    });
    // after the post, so the waiter that sees the count waits for the job
    g_postedResets++;
}

void waitForPostedResets() {
    uint32_t posted = g_postedResets;
    if (posted == g_waitedResets || isControlThread()) {
        return;
    }
    waitForModuleJobs();
    g_waitedResets = posted;
}

void syncStatus() {
    if (isControlThread()) {
        return;
    }

    // all the modules at once
    bool requested[NUM_SLOTS] = {};
    uint32_t requestSeqs[NUM_SLOTS];
    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        Module *module = getModule(slotIndex);
        if (module && module->client.isConnected()) {
            requestSeqs[slotIndex] = module->client.requestStatus();
            requested[slotIndex] = true;
        }
    }

    for (int slotIndex = 0; slotIndex < NUM_SLOTS; slotIndex++) {
        if (requested[slotIndex]) {
            getModule(slotIndex)->client.waitStatus(requestSeqs[slotIndex], SYNC_STATUS_TIMEOUT_MS);
        }
    }
}

} // namespace modules
} // namespace eez
