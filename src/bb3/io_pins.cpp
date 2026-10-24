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

#include <eez/conf-internal.h>

#include <assert.h>

#include <bb3/firmware.h>
#include <bb3/system.h>


#if OPTION_FAN
#include <bb3/fan.h>
#endif

#include <bb3/io_pins.h>
#include <bb3/platform/platform.h>
#include <bb3/module/module.h>
#include <bb3/persist_conf.h>
#include <bb3/trigger.h>
#include <bb3/dlog/dlog_record.h>


namespace eez {
namespace io_pins {

IOPin g_ioPins[NUM_IO_PINS];

static struct {
    unsigned outputFault : 2;
    unsigned outputEnabled : 2;
    unsigned toutputPulse : 1;
    unsigned inhibited : 1;
} g_lastState = { 2, 2, 0, 0 };

static uint32_t g_toutputPulseStartTickCountMs;

float g_pwmFrequency[NUM_OUTPUT_PINS] = { PWM_DEFAULT_FREQUENCY, PWM_DEFAULT_FREQUENCY, PWM_DEFAULT_FREQUENCY };
float g_pwmDuty[NUM_OUTPUT_PINS] = { PWM_DEFAULT_DUTY, PWM_DEFAULT_DUTY, PWM_DEFAULT_DUTY };

uart::UartMode g_uartMode;
uint32_t g_uartBaudRate = uart::DEFAULT_BAUD_RATE;
uint32_t g_uartDataBits = 8;
uint32_t g_uartStopBits = 1;
uint32_t g_uartParity = 1;

uint8_t isOutputFault() {
#if OPTION_FAN
    if (g_powerIsUp) {
        if (aux_ps::fan::g_testResult == TEST_FAILED) {
            return 1;
        }
    }
#endif

    for (int i = 0; i < CH_NUM; ++i) {
        if (power_channels::isTripped(i) || !power_channels::isOk(i)) {
            return 1;
        }
    }

    return 0;
}

uint8_t isOutputEnabled() {
    for (int i = 0; i < CH_NUM; ++i) {
        if (power_channels::isOutputEnabled(i) && !isInhibited()) {
            return 1;
        }
    }
    return 0;
}

bool isFunctionAllowed(int pin, unsigned function) {
    if (pin < 0 || pin >= NUM_IO_PINS) {
        return false;
    }

    if (function == FUNCTION_NONE) {
        return true;
    }

    if (function == FUNCTION_UART) {
        return pin == DIN1 || pin == DOUT1;
    }

    if (pin < DOUT1) {
        return function == FUNCTION_INPUT || function == FUNCTION_INHIBIT || function == FUNCTION_SYSTRIG ||
            function == FUNCTION_DLOGTRIG;
    }

    if (function == FUNCTION_PWM) {
        return pin == DOUT2;
    }

    return function == FUNCTION_OUTPUT || function == FUNCTION_FAULT || function == FUNCTION_ON_COUPLE ||
        function == FUNCTION_TOUTPUT;
}

int getTriggerSourcePin(int triggerSource) {
    if (triggerSource >= trigger::SOURCE_PIN1 && triggerSource < trigger::SOURCE_PIN1 + NUM_INPUT_PINS) {
        return DIN1 + (triggerSource - trigger::SOURCE_PIN1);
    }
    return -1;
}

int getPinTriggerSource(int pin) {
    return trigger::SOURCE_PIN1 + (pin - DIN1);
}

void reset() {
    for (int i = 0; i < NUM_IO_PINS; i++) {
        g_ioPins[i].polarity = io_pins::POLARITY_POSITIVE;
        g_ioPins[i].function = 0;
        if (i >= DOUT1) {
            g_pwmFrequency[i - DOUT1] = PWM_DEFAULT_FREQUENCY;
            g_pwmDuty[i - DOUT1] = PWM_DEFAULT_DUTY;
        }
    }
}

// the state of an input pin with its polarity
static bool readInputState(int pin) {
    bool value = platform::readPin(pin) ? true : false;
    return g_ioPins[pin].polarity == io_pins::POLARITY_NEGATIVE ? !value : value;
}

void tick() {
    // execute input pins function
    bool inputStates[NUM_INPUT_PINS];
    for (int pin = DIN1; pin < DOUT1; pin++) {
        inputStates[pin] = readInputState(pin);
    }

    unsigned inhibited = persist_conf::devConf.isInhibitedByUser;

    if (!inhibited) {
        for (int pin = DIN1; pin < DOUT1; pin++) {
            if (g_ioPins[pin].function == io_pins::FUNCTION_INHIBIT && inputStates[pin]) {
                inhibited = 1;
            }
        }
    }

    if (inhibited != g_lastState.inhibited) {
        g_lastState.inhibited = inhibited;
        // the modules disable their outputs while inhibited
        modules::setInhibited(inhibited);
    }

    for (int pin = DIN1; pin < DOUT1; pin++) {
        const IOPin &inputPin = g_ioPins[pin];
        if ((inputPin.function == io_pins::FUNCTION_SYSTRIG || inputPin.function == io_pins::FUNCTION_DLOGTRIG) &&
            inputStates[pin] && !inputPin.state) {
            trigger::generateTrigger((trigger::Source)getPinTriggerSource(pin));
        }
        g_ioPins[pin].state = inputStates[pin];
    }

    // end trigger output pulse
    if (g_lastState.toutputPulse) {
        int32_t diff = millis() - g_toutputPulseStartTickCountMs;
        if (diff > CONF_TOUTPUT_PULSE_WIDTH_MS) {
            for (int pin = DOUT1; pin < NUM_IO_PINS; ++pin) {
                const IOPin &outputPin = g_ioPins[pin];
                if (outputPin.function == io_pins::FUNCTION_TOUTPUT) {
                    setPinState(pin, false);
                }
            }

            g_lastState.toutputPulse = 0;
        }
    }

    enum { UNKNOWN, UNCHANGED, CHANGED } trippedState = UNKNOWN, outputEnabledState = UNKNOWN;

    // execute output pins function
    for (int pin = DOUT1; pin < NUM_IO_PINS; ++pin) {
        const IOPin &outputPin = g_ioPins[pin];

        if (outputPin.function == io_pins::FUNCTION_FAULT) {
            if (trippedState == UNKNOWN) {
                uint8_t outputFault = isOutputFault();
                if (g_lastState.outputFault != outputFault) {
                    g_lastState.outputFault = outputFault;
                    trippedState = CHANGED;
                } else {
                    trippedState = UNCHANGED;
                }
            }

            if (trippedState == CHANGED) {
                setPinState(pin, g_lastState.outputFault);
            }
        } else if (outputPin.function == io_pins::FUNCTION_ON_COUPLE) {
            if (outputEnabledState == UNKNOWN) {
                uint8_t outputEnabled = isOutputEnabled();
                if (g_lastState.outputEnabled != outputEnabled) {
                    g_lastState.outputEnabled = outputEnabled;
                    outputEnabledState = CHANGED;
                } else {
                    outputEnabledState = UNCHANGED;
                }
            }

            if (outputEnabledState == CHANGED) {
                setPinState(pin, g_lastState.outputEnabled);
            }
        }
    }
}

void onTrigger() {
    // start trigger output pulse
    for (int pin = DOUT1; pin < NUM_IO_PINS; ++pin) {
        const IOPin &outputPin = g_ioPins[pin];
        if (outputPin.function == io_pins::FUNCTION_TOUTPUT) {
            setPinState(pin, true);
            g_lastState.toutputPulse = 1;
            g_toutputPulseStartTickCountMs = millis();
        }
    }
}

void refresh() {
    // a closed UART gives DOUT1 back before the outputs are set
    if (g_ioPins[DIN1].function != FUNCTION_UART) {
        uart::refresh();
    }

    for (int pin = DOUT1; pin < NUM_IO_PINS; ++pin) {
        const IOPin &ioPin = g_ioPins[pin];
        if (ioPin.function == io_pins::FUNCTION_NONE || ioPin.function == io_pins::FUNCTION_PWM) {
            setPinState(pin, false);
        } else if (ioPin.function == io_pins::FUNCTION_OUTPUT) {
            setPinState(pin, g_ioPins[pin].state);
        } else if (ioPin.function == io_pins::FUNCTION_FAULT) {
            if (g_lastState.outputFault != 2) {
                setPinState(pin, g_lastState.outputFault);
            }
        } else if (ioPin.function == io_pins::FUNCTION_ON_COUPLE) {
            if (g_lastState.outputEnabled != 2) {
                setPinState(pin, g_lastState.outputEnabled);
            }
        } else if (ioPin.function == io_pins::FUNCTION_TOUTPUT) {
            if (!g_lastState.toutputPulse) {
                setPinState(pin, false);
            }
        }
    }

    if (g_ioPins[DIN1].function == FUNCTION_UART) {
        uart::refresh();
    }
}

bool getIsInhibitedByUser() {
    return persist_conf::devConf.isInhibitedByUser;
}

void setIsInhibitedByUser(bool isInhibitedByUser) {
    persist_conf::setIsInhibitedByUser(isInhibitedByUser);
}

bool isInhibited() {
    return g_lastState.inhibited;
}

void setPinPolarity(int pin, unsigned polarity) {
    g_ioPins[pin].polarity = polarity;
    refresh();
}

void setPinFunction(int pin, unsigned function) {
    if (g_ioPins[pin].function != function) {
        if (pin == DIN1 && g_ioPins[DIN1].function == FUNCTION_UART) {
            g_ioPins[DOUT1].function = FUNCTION_NONE;
        }

        if (pin == DOUT1 && g_ioPins[DOUT1].function == FUNCTION_UART) {
            g_ioPins[DIN1].function = FUNCTION_NONE;
        }

        g_ioPins[pin].function = function;

        if (pin == DIN1 && function == FUNCTION_UART) {
            g_ioPins[DOUT1].function = FUNCTION_UART;
        }

        if (pin == DOUT1 && function == FUNCTION_UART) {
            g_ioPins[DIN1].function = FUNCTION_UART;
        }

        if (pin < DOUT1) {
            trigger::Source triggerSource = (trigger::Source)getPinTriggerSource(pin);

            if (function == io_pins::FUNCTION_SYSTRIG || function == io_pins::FUNCTION_DLOGTRIG) {
                // one input at most has the function
                for (int otherPin = DIN1; otherPin < DOUT1; otherPin++) {
                    if (otherPin != pin && g_ioPins[otherPin].function == function) {
                        g_ioPins[otherPin].function = io_pins::FUNCTION_NONE;
                    }
                }
            }

            if (function == io_pins::FUNCTION_SYSTRIG) {
                if (dlog_record::g_recordingParameters.triggerSource == triggerSource) {
                    dlog_record::setTriggerSource(trigger::SOURCE_IMMEDIATE);
                }

                if (trigger::g_triggerSource != triggerSource) {
                    trigger::setSource(triggerSource);
                }
            } else if (function == io_pins::FUNCTION_DLOGTRIG) {
                if (trigger::g_triggerSource == triggerSource) {
                    trigger::setSource(trigger::SOURCE_IMMEDIATE);
                }

                if (dlog_record::g_recordingParameters.triggerSource != triggerSource) {
                    dlog_record::setTriggerSource(triggerSource);
                }
            } else {
                if (dlog_record::g_recordingParameters.triggerSource == triggerSource) {
                    dlog_record::setTriggerSource(trigger::SOURCE_IMMEDIATE);
                }

                if (trigger::g_triggerSource == triggerSource) {
                    trigger::setSource(trigger::SOURCE_IMMEDIATE);
                }
            }
        }
    }

    io_pins::refresh();
}

void setPinState(int pin, bool state) {
    if (pin >= DOUT1) {
        g_ioPins[pin].state = state;

        if (g_ioPins[pin].polarity == io_pins::POLARITY_NEGATIVE) {
            state = !state;
        }

        platform::writePin(pin, state);
    }
}

bool getPinState(int pin) {
    if (pin < DOUT1) {
        return readInputState(pin);
    }
    return g_ioPins[pin].state;
}

// BB3+ has no PWM output yet: the PWM frequency and duty of the output pins
// are only stored (SCPI, the profile).
void setPwmFrequency(int pin, float frequency) {
    if (pin >= DOUT1) {
        g_pwmFrequency[pin - DOUT1] = frequency;
    }
}

float getPwmFrequency(int pin) {
    if (pin >= DOUT1) {
        return g_pwmFrequency[pin - DOUT1];
    }
    return 0;
}

void setPwmDuty(int pin, float duty) {
    if (pin >= DOUT1) {
        g_pwmDuty[pin - DOUT1] = duty;
    }
}

float getPwmDuty(int pin) {
    if (pin >= DOUT1) {
        return g_pwmDuty[pin - DOUT1];
    }
    return 0;
}

} // namespace io_pins
} // namespace eez
