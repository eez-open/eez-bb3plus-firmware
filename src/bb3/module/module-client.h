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

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <bb3-protocol.h>

namespace eez {
namespace modules {

struct Module;
struct ModuleChannel;

/// BB3+ as a SCPI client of one module (module-scpi-client.h), in the
/// background. A thread per module:
///
/// - polls the module status every 100 ms (*STB?, the details only when it
///   changed: STATus:INSTrument:ISUMmary? and SYSTem:EVENt?), the control thread
///   applies it (tick: the channel status, the BB3+ status registers, the
///   protection trips, the event log), at once when requested (syncStatus),
/// - runs the periodic jobs of the other parts of BB3+ (addPeriodicJob), e.g.
///   the temperature check of the power channels (power_channels.h),
/// - runs the module readers (addModuleReader), e.g. the function generator
///   (function_generator.h): after connect, after a command forwarded to the
///   module and periodically,
/// - requests the date and time after connect (dateTimeRequested; the
///   control thread sends it, Module::queueDateTime),
/// - polls the trigger state (every 10 ms) while the trigger runs,
/// - runs the jobs other threads give it (post), e.g. the control thread, which
///   can't wait for the module.
struct ModuleClient {
    void start(Module *module);
    // The module is taken out of its slot: the thread ends (its jobs fail, the
    // link is stopped), this waits for it. Jobs posted later are dropped.
    void stop();

    // The job runs in the module thread, it is dropped if there is no thread.
    void post(std::function<void()> job);
    // In the module thread if called from the control thread, otherwise now.
    void run(std::function<void()> job);
    // Waits until the jobs posted so far are done, false on timeout.
    bool waitJobs(uint32_t timeoutMs);

    // The job runs in the module thread every periodMs while the module is
    // connected (the thread wakes up at least that often).
    void addPeriodicJob(uint32_t periodMs, std::function<void()> job);
    // Incremented when the module (re)connects: what a job knew about the
    // module is unknown again.
    std::atomic<uint32_t> connectionSeq{0};
    // A periodic job needs the thread without pauses (the list feeding of the
    // power channels while the module runs them): the slow reads (the
    // function generator state) wait until it is cleared.
    std::atomic<bool> timeCritical{false};

    // the module is connected and has the SCPI commands
    bool isConnected() { return connected; }

    // The module readers (addModuleReader) read again soon, as after a command
    // forwarded to the module (e.g. after BB3+ changed what they read).
    void requestRefresh();

    // The status is polled at once (the module thread), the request is done
    // when the control thread applied it: waitStatus(requestStatus()).
    uint32_t requestStatus();
    bool waitStatus(uint32_t requestSeq, uint32_t timeoutMs);

    // Control thread: applies the status received from the module and pushes
    // the events.
    void tick();

    // Trigger: TRIGger:STATe? of the module is polled while pollTrigger is
    // set, the last one in triggerState.
    std::atomic<bool> pollTrigger{false};
    std::atomic<bb3_trigger_state_t> triggerState{BB3_TRIGGER_STATE_IDLE};
    // INITiate left the module waiting for the trigger (module-trigger.h)
    std::atomic<bool> triggerArmed{false};

private:
    Module *module = nullptr;

    std::thread thread;
    std::mutex jobsMutex;
    std::condition_variable wakeUp;
    std::deque<std::function<void()>> jobs;
    std::atomic<uint32_t> postedJobs{0};
    std::atomic<uint32_t> doneJobs{0};

    struct PeriodicJob {
        uint32_t periodMs;
        uint32_t lastRunTime;
        std::function<void()> job;
    };
    // guarded by jobsMutex
    std::vector<PeriodicJob> periodicJobs;

    std::atomic<bool> stopRequested{false};
    // under jobsMutex
    bool stopped = false;
    std::atomic<bool> connected{false};
    std::atomic<bool> refreshRequested{false};
    uint32_t forwardedCommandCount = 0;

    uint32_t statusPollTime = 0;
    uint32_t triggerPollTime = 0;
    // the last refresh of each module reader
    std::vector<uint32_t> readerRefreshTimes;

    // received status, until the control thread applies it (tick)
    struct ChannelStatus {
        uint16_t quesCondition;
        uint16_t quesEvent;
        uint16_t operCondition;
        uint16_t operEvent;
    };
    struct Event {
        bb3_event_type_t type;
        uint8_t channel;
        std::string text;
    };
    std::mutex statusMutex;
    std::vector<ChannelStatus> receivedStatus;
    bool statusReceived = false;
    std::vector<Event> receivedEvents;

    // status requests (requestStatus): the last one polled (statusMutex) and
    // the last one applied by the control thread
    std::atomic<uint32_t> statusRequestSeq{0};
    std::atomic<uint32_t> statusPolledSeq{0};
    std::atomic<uint32_t> statusAppliedSeq{0};

    void threadMain();
    void runJobs();
    void runPeriodicJobs();
    void onConnected();

    void pollStatus();
    // the refresh of the module readers that are due, all if changed
    void refreshReaders(bool changed);
    void pollTriggerState();

    void applyStatus(ModuleChannel *channel, const ChannelStatus &status);
    void pushEvent(const Event &event);
};

/// A part of BB3+ that keeps what it reads from every module, e.g. the function
/// generator. Its functions run in the thread of each module client:
/// onConnected after the module (re)connected, refresh after it and then every
/// periodMs, at once after a command forwarded to the module or
/// ModuleClient::requestRefresh() (then changed is true). A refresh can take a
/// while: it calls betweenSteps between its parts (the trigger state is polled
/// there), and it waits while a periodic job needs the thread without pauses
/// (ModuleClient::timeCritical).
struct ModuleReader {
    uint32_t periodMs;
    std::function<void(int slotIndex)> onConnected;
    std::function<void(int slotIndex, bool changed, const std::function<void()> &betweenSteps)> refresh;
};

/// At boot, before the module clients start.
void addModuleReader(const ModuleReader &reader);

/// Runs the job in the thread for the jobs of all the modules (e.g. the
/// trigger, which starts the modules together).
void postJob(std::function<void()> job);
/// In that thread if called from the control thread, otherwise now.
void runJob(std::function<void()> job);

/// Waits until the jobs posted to the module clients so far are done, e.g. the
/// *RST of the modules the control thread posted at the reset of BB3+. Not from the
/// control thread, nothing is done there.
void waitForModuleJobs();

/// Posts the *RST of the module to its client (from the control thread: the
/// resets of resetState at boot, at power up and at a reset from the GUI, the
/// start of a module after boot). The remote SCPI input waits for it
/// (waitForPostedResets): a command sent before the *RST runs would be undone
/// by it.
void postReset(Module *module);
/// Waits until the resets posted so far are done (waitForModuleJobs), only
/// the first time after they were posted. Not from the control thread,
/// nothing is done there.
void waitForPostedResets();

/// The status of the modules in the BB3+ status registers is the status they
/// have now, e.g. after a command forwarded to the module (the status queries
/// of BB3+ call it). Not from the control thread, nothing is done there.
void syncStatus();

} // namespace modules
} // namespace eez
