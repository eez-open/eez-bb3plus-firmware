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

#include <atomic>

#include <eez/conf-internal.h>

#include <bb3/firmware.h>
#include <bb3/scpi/scpi.h>

#include <bb3/io_pins.h>
#include <bb3/list/list_program.h>
#include <bb3/function-generator/function_generator.h>
#include <bb3/module/module.h>
#include <bb3/module/module-trigger.h>
#include <bb3/coupling/coupling.h>
#include <bb3/power_channels.h>

#include <bb3/trigger.h>
#include <bb3/scpi/regs.h>
#include <bb3/system.h>

#include <bb3/dlog/dlog_record.h>

namespace eez {
namespace trigger {

// The trigger subsystem (INITiate, TRIGger, ABORt, the delay and the
// sources). The modules execute their outputs in a non-fixed trigger mode
// (ramps, lists, waveforms), driven with their SCPI commands (see
// module/module-trigger.h): INITiate arms them, the trigger starts them
// together at one sync pulse, then BB3+ polls them until they finish (the
// function generator runs until ABORt).

Source g_triggerSource;
float g_triggerDelay;
bool g_triggerContinuousInitializationEnabled;
bool g_triggerInitiateAll;

// set by the control thread and the threads that execute the SCPI commands
static std::atomic<State> g_state{STATE_IDLE};
static uint32_t g_triggeredTime;

// the modules were started by the trigger and didn't finish yet
static bool g_modulesActive;
// *TRG is being sent to the modules (the job), they are not polled yet
static std::atomic<bool> g_modulesStarting{false};

void setState(State newState) {
    // the modules set the OPER INSTrument "waiting for trigger" bits of their
    // channels
    g_state = newState;
}

void reset() {
	abort();

    g_triggerDelay = trigger::DELAY_DEFAULT;
    setSource(trigger::SOURCE_IMMEDIATE);
    g_triggerContinuousInitializationEnabled = 0;
    g_triggerInitiateAll = 1;

    setState(STATE_IDLE);
}

void init() {
    setState(STATE_IDLE);

    if (g_triggerContinuousInitializationEnabled) {
        initiate();
    }
}

void setDelay(float delay) {
    g_triggerDelay = delay;
}

void setSource(Source triggerSource) {
    g_triggerSource = triggerSource;

    if (triggerSource == trigger::SOURCE_PIN1) {
        if (io_pins::g_ioPins[0].function != io_pins::FUNCTION_SYSTRIG) {
            io_pins::setPinFunction(0, io_pins::FUNCTION_SYSTRIG);
        }
    } else if (triggerSource == trigger::SOURCE_PIN2) {
        if (io_pins::g_ioPins[1].function != io_pins::FUNCTION_SYSTRIG) {
            io_pins::setPinFunction(1, io_pins::FUNCTION_SYSTRIG);
        }
    } else {
        if (io_pins::g_ioPins[0].function == io_pins::FUNCTION_SYSTRIG) {
            io_pins::setPinFunction(0, io_pins::FUNCTION_NONE);
        } else if (io_pins::g_ioPins[1].function == io_pins::FUNCTION_SYSTRIG) {
            io_pins::setPinFunction(1, io_pins::FUNCTION_NONE);
        }
    }
}

// After the trigger delay the execution starts once, in the thread that
// takes the state from TRIGGERED: the thread that generated the trigger
// (without delay, e.g. INITiate or *TRG, which return after the modules
// started) or the control thread (tick).
void check(uint32_t currentTime) {
    if (currentTime - g_triggeredTime >= g_triggerDelay * 1000L) {
        State triggered = STATE_TRIGGERED;
        if (g_state.compare_exchange_strong(triggered, STATE_EXECUTING)) {
            startImmediately();
        }
    }
}

bool isSeqInitiated(Source source) {
    return g_triggerSource == source && g_state == STATE_INITIATED;

}

bool isDlogInitiated(Source source) {
    return dlog_record::g_recordingParameters.triggerSource == source && dlog_record::isInitiated();

}

bool isInitiated(Source source) {
    return isSeqInitiated(source) || isDlogInitiated(source);
}

int generateTrigger(Source source, bool checkImmediately) {
    bool seqInitiated = isSeqInitiated(source);
    bool dlogInitiated = isDlogInitiated(source);

    if (!seqInitiated && !dlogInitiated) {
        return SCPI_ERROR_TRIGGER_IGNORED;
    }

    if (dlogInitiated) {
        dlog_record::triggerGenerated();
    }

    if (seqInitiated) {
        // the time before the state, the control thread checks the delay
        g_triggeredTime = millis();

        setState(STATE_TRIGGERED);

        if (checkImmediately) {
            check(g_triggeredTime);
        }
    }

    return SCPI_ERROR_NO_ERROR;
}

int triggerImmediately() {
    // the time before the state, the control thread checks the delay
    g_triggeredTime = millis();

    State initiated = STATE_INITIATED;
    if (!g_state.compare_exchange_strong(initiated, STATE_TRIGGERED)) {
        return SCPI_ERROR_TRIGGER_IGNORED;
    }

    check(g_triggeredTime);

    return SCPI_ERROR_NO_ERROR;
}

void triggerFinished() {
    if (g_triggerContinuousInitializationEnabled) {
        initiate();
    } else {
        setState(STATE_IDLE);
    }
}

// The lists of the power channels in the trigger mode LIST are kept on BB3+,
// checked here (the modules check the rest at INITiate). The power channel of
// an error is set in errorPowerChannelIndex.
static int checkLists(int &errorPowerChannelIndex) {
    for (int i = 0; i < CH_NUM; ++i) {
        if (!power_channels::isOk(i)) {
            continue;
        }
        // the follower of a coupling runs the leader's list
        if (coupling::isFollower(power_channels::getChannelAddress(i).slotIndex)) {
            continue;
        }

        bb3_trigger_mode_t uMode;
        bb3_trigger_mode_t iMode;
        power_channels::getTriggerModes(i, uMode, iMode);
        if (uMode != BB3_TRIGGER_MODE_LIST) {
            continue;
        }

        int err;
        if (list::isListEmpty(i)) {
            err = SCPI_ERROR_LIST_IS_EMPTY;
        } else if (!list::areListLengthsEquivalent(i)) {
            err = SCPI_ERROR_LIST_LENGTHS_NOT_EQUIVALENT;
        } else {
            err = list::checkLimits(i);
        }
        if (err) {
            errorPowerChannelIndex = i;
            return err;
        }
    }

    return SCPI_ERROR_NO_ERROR;
}

int startImmediately() {
    // the modules start together, the job sends *TRG (before the state, so
    // tick() doesn't take them as finished)
    g_modulesStarting = true;

    g_modulesActive = true;
    setState(STATE_EXECUTING);

    io_pins::onTrigger();

    modules::runJob([] {
        modules::triggerModules();
        g_modulesStarting = false;
    });

    if (!isControlThread()) {
    	sendMessageToControlThread(CONTROL_MESSAGE_TRIGGER_START_IMMEDIATELY);
    } else {
        startImmediatelyInControlThread();
    }

    return SCPI_ERROR_NO_ERROR;
}

void startImmediatelyInControlThread() {
	function_generator::executionStart();
}

int initiate(int *errorPowerChannelIndex) {
    if (isControlThread()) {
        // e.g. the continuous initiation, the modules are initiated by the
        // job
        modules::postJob([] {
            int powerChannelIndex = -1;
            int err = initiate(&powerChannelIndex);
            if (err) {
                scpi::generateError(err, power_channels::getErrorChannel(powerChannelIndex));
            }
        });
        return SCPI_ERROR_NO_ERROR;
    }

    int powerChannelIndex = -1;
    int err = checkLists(powerChannelIndex);
    if (!err) {
        bool armed;
        err = modules::initiateModules(armed, powerChannelIndex);
        if (!err && !armed) {
            err = SCPI_ERROR_CANNOT_INITIATE_WHILE_IN_FIXED_MODE;
        }
    }
    if (err) {
        if (errorPowerChannelIndex) {
            *errorPowerChannelIndex = powerChannelIndex;
        }
        return err;
    }

    setState(STATE_INITIATED);

    if (g_triggerSource == SOURCE_IMMEDIATE) {
        return trigger::generateTrigger(trigger::SOURCE_IMMEDIATE);
    }

    return SCPI_ERROR_NO_ERROR;
}

int enableInitiateContinuous(bool enable) {
    g_triggerContinuousInitializationEnabled = enable;
    if (enable) {
        return initiate();
    } else {
        return SCPI_ERROR_NO_ERROR;
    }
}

void enableInitiateAll(bool enable) {
    g_triggerInitiateAll = enable;
}

State getState() {
	return g_state;
}

bool isIdle() {
    return g_state == STATE_IDLE;
}

bool isInitiated() {
    return g_state == STATE_INITIATED;
}

bool isTriggered() {
    return g_state == STATE_TRIGGERED;
}

bool isActive() {
    return g_modulesActive;
}

void abort() {
    modules::runJob(modules::abortModules);

    if (!isControlThread()) {
        sendMessageToControlThread(CONTROL_MESSAGE_TRIGGER_ABORT);
    } else {
        abortInControlThread();
    }
}

void abortInControlThread() {
    function_generator::abort();
    g_modulesActive = false;

    setState(STATE_IDLE);
}

void tick() {
    if (g_state == STATE_TRIGGERED) {
        check(millis());
    }

    if (g_state == STATE_EXECUTING && g_modulesActive && !g_modulesStarting && modules::areModulesFinished()) {
        g_modulesActive = false;

        // the list stop STANDBY of the power channels is done by BB3+
        if (power_channels::isListExitStandby()) {
            changePowerState(false);
            return;
        }

        triggerFinished();
    }
}

} // namespace trigger
} // namespace eez
