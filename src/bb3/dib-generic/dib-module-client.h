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

namespace eez {
namespace dib_generic {

struct GenericModule;
struct DibChannel;

/// BB3+ as a SCPI client of one module (dib-scpi-client.h), in the
/// background. A thread per module:
///
/// - polls the module status every 100 ms (*STB?, the details only when it
///   changed: STATus:INSTrument:ISUMmary? and SYSTem:EVENt?), the high priority thread
///   applies it (tick: the channel status, the BB3+ status registers, the
///   protection trips, the event log), at once when requested (syncStatus),
/// - runs the periodic jobs of the other parts of BB3+ (addPeriodicJob), e.g.
///   the temperature check of the power channels (power_channels.h),
/// - runs the reads of the function generator (function_generator.h): the
///   resources after connect, their state after a command forwarded to the
///   module and every 2 seconds,
/// - sends the date and time after connect and every minute,
/// - polls the trigger state (every 10 ms) while the trigger runs,
/// - runs the jobs other threads give it (post), e.g. the high priority thread, which
///   can't wait for the module.
struct ModuleClient {
    void start(GenericModule *module);

    // The job runs in the module thread, it is dropped if there is no thread.
    void post(std::function<void()> job);
    // In the module thread if called from the high priority thread, otherwise now.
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

    // The function generator resources are read again soon (e.g. after BB3+
    // changed them).
    void refreshFuncgen();

    // The status is polled at once (the module thread), the request is done
    // when the high priority thread applied it: waitStatus(requestStatus()).
    uint32_t requestStatus();
    bool waitStatus(uint32_t requestSeq, uint32_t timeoutMs);

    // High priority thread: applies the status received from the module and pushes
    // the events.
    void tick();

    // Trigger: TRIGger:STATe? of the module is polled while pollTrigger is
    // set, the last one in triggerState (BB3P_TRIGGER_STATE_...).
    std::atomic<bool> pollTrigger{false};
    std::atomic<uint8_t> triggerState{0};
    // INITiate left the module waiting for the trigger (dib-trigger.h)
    std::atomic<bool> triggerArmed{false};

private:
    GenericModule *module = nullptr;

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

    std::atomic<bool> connected{false};
    std::atomic<bool> funcgenRefreshRequested{false};
    uint32_t forwardedCommandCount = 0;

    uint32_t statusPollTime = 0;
    uint32_t funcgenPollTime = 0;
    uint32_t datetimeSentTime = 0;
    uint32_t triggerPollTime = 0;

    // received status, until the high priority thread applies it (tick)
    struct ChannelStatus {
        uint16_t quesCondition;
        uint16_t quesEvent;
        uint16_t operCondition;
        uint16_t operEvent;
    };
    struct Event {
        uint8_t type;
        uint8_t channel;
        std::string text;
    };
    std::mutex statusMutex;
    std::vector<ChannelStatus> receivedStatus;
    bool statusReceived = false;
    std::vector<Event> receivedEvents;

    // status requests (requestStatus): the last one polled (statusMutex) and
    // the last one applied by the high priority thread
    std::atomic<uint32_t> statusRequestSeq{0};
    std::atomic<uint32_t> statusPolledSeq{0};
    std::atomic<uint32_t> statusAppliedSeq{0};

    void threadMain();
    void runJobs();
    void runPeriodicJobs();
    void onConnected();

    void pollStatus();
    // the state of the function generator resources, see
    // function_generator::readState
    void readFuncgen(bool withLimits);
    void sendDateTime();
    void pollTriggerState();

    void applyStatus(DibChannel *channel, const ChannelStatus &status);
    void pushEvent(const Event &event);
};

/// Runs the job in the thread for the jobs of all the modules (e.g. the
/// trigger, which starts the modules together).
void postJob(std::function<void()> job);
/// In that thread if called from the high priority thread, otherwise now.
void runJob(std::function<void()> job);

/// Waits until the jobs posted to the module clients so far are done, e.g. the
/// *RST of the modules the high priority thread posted at the reset of BB3+. Not from the
/// high priority thread, nothing is done there.
void waitForModuleJobs();

/// The status of the modules in the BB3+ status registers is the status they
/// have now, e.g. after a command forwarded to the module (the status queries
/// of BB3+ call it). Not from the high priority thread, nothing is done there.
void syncStatus();

} // namespace dib_generic
} // namespace eez
