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
#include <bb3/dib-generic/dib-generic.h>
#include <bb3/dib-generic/dib-trigger.h>

#include <bb3/trigger.h>
#include <bb3/scpi/regs.h>
#include <bb3/system.h>

#include <bb3/dlog/dlog_record.h>

namespace eez {
namespace trigger {

// The trigger subsystem (INITiate, TRIGger, ABORt, the delay and the
// sources). The modules execute their outputs in a non-fixed trigger mode
// (ramps, lists, waveforms), driven with their SCPI commands (see
// dib-generic/dib-trigger.h): INITiate arms them, the trigger starts them
// together at one DIB SYNC pulse, then BB3+ polls them until they finish (the
// function generator runs until ABORt).

Source g_triggerSource;
float g_triggerDelay;
bool g_triggerContinuousInitializationEnabled;
bool g_triggerInitiateAll;

// set by the high priority thread and the threads that execute the SCPI commands
static std::atomic<State> g_state{STATE_IDLE};
static uint32_t g_triggeredTime;

// the modules were started by the trigger and didn't finish yet
static bool g_dibModulesActive;
// *TRG is being sent to the modules (the job), they are not polled yet
static std::atomic<bool> g_dibModulesStarting{false};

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
// started) or the high priority thread (tick).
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

int generateTrigger(Source source, bool checkImmediatelly) {
    bool seqInitiated = isSeqInitiated(source);
    bool dlogInitiated = isDlogInitiated(source);

    if (!seqInitiated && !dlogInitiated) {
        return SCPI_ERROR_TRIGGER_IGNORED;
    }

    if (dlogInitiated) {
        dlog_record::triggerGenerated();
    }

    if (seqInitiated) {
        // the time before the state, the high priority thread checks the delay
        g_triggeredTime = millis();

        setState(STATE_TRIGGERED);

        if (checkImmediatelly) {
            check(g_triggeredTime);
        }
    }

    return SCPI_RES_OK;
}

void triggerFinished() {
    if (g_triggerContinuousInitializationEnabled) {
        initiate();
    } else {
        setState(STATE_IDLE);
    }
}

// The lists of the power channels in the trigger mode LIST are kept on BB3+,
// checked here (the modules check the rest at INITiate).
static int checkLists() {
    for (int i = 0; i < CH_NUM; ++i) {
        if (!power_channels::isOk(i)) {
            continue;
        }

        TriggerMode uMode;
        TriggerMode iMode;
        power_channels::getTriggerModes(i, uMode, iMode);
        if (uMode != TRIGGER_MODE_LIST) {
            continue;
        }

        if (list::isListEmpty(i)) {
            g_errorPowerChannelIndex = i;
            return SCPI_ERROR_LIST_IS_EMPTY;
        }

        if (!list::areListLengthsEquivalent(i)) {
            return SCPI_ERROR_LIST_LENGTHS_NOT_EQUIVALENT;
        }

        int err = list::checkLimits(i);
        if (err) {
            return err;
        }
    }

    return 0;
}

int startImmediately() {
    // the modules start together, the job sends *TRG (before the state, so
    // tick() doesn't take them as finished)
    g_dibModulesStarting = true;

    g_dibModulesActive = true;
    setState(STATE_EXECUTING);

    io_pins::onTrigger();

    dib_generic::runJob([] {
        dib_generic::triggerModules();
        g_dibModulesStarting = false;
    });

    if (!isHighPriorityThread()) {
    	sendMessageToHighPriorityThread(HIGH_PRIORITY_MESSAGE_TRIGGER_START_IMMEDIATELY, 0, 0);
    } else {
        startImmediatelyInHighPriorityThread();
    }

    return SCPI_RES_OK;
}

void startImmediatelyInHighPriorityThread() {
	function_generator::executionStart();
}

int initiate() {
    if (isHighPriorityThread()) {
        // e.g. the continuous initiation, the modules are initiated by the
        // job
        dib_generic::postJob([] {
            int err = initiate();
            if (err) {
                scpi::generateError(err);
            }
        });
        return SCPI_RES_OK;
    }

    int err = checkLists();
    if (err) {
        return err;
    }

    bool armed;
    err = dib_generic::initiateModules(armed);
    if (err) {
        return err;
    }

    if (!armed) {
        return SCPI_ERROR_CANNOT_INITIATE_WHILE_IN_FIXED_MODE;
    }

    setState(STATE_INITIATED);

    if (g_triggerSource == SOURCE_IMMEDIATE) {
        return trigger::generateTrigger(trigger::SOURCE_IMMEDIATE);
    }

    return SCPI_RES_OK;
}

int enableInitiateContinuous(bool enable) {
    g_triggerContinuousInitializationEnabled = enable;
    if (enable) {
        return initiate();
    } else {
        return SCPI_RES_OK;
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
    return g_dibModulesActive;
}

void abort() {
    dib_generic::runJob(dib_generic::abortModules);

    if (!isHighPriorityThread()) {
        sendMessageToHighPriorityThread(HIGH_PRIORITY_MESSAGE_TRIGGER_ABORT, 0, 0);
    } else {
        abortInHighPriorityThread();
    }
}

void abortInHighPriorityThread() {
    function_generator::abort();
    g_dibModulesActive = false;

    setState(STATE_IDLE);
}

void tick() {
    if (g_state == STATE_TRIGGERED) {
        check(millis());
    }

    if (g_state == STATE_EXECUTING && g_dibModulesActive && !g_dibModulesStarting && dib_generic::areModulesFinished()) {
        g_dibModulesActive = false;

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
