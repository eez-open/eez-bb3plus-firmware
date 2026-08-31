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

#include <eez/conf-internal.h>

#include <assert.h>

#include <bb3/firmware.h>
#include <bb3/system.h>

#include <bb3/psu/psu.h>

#if OPTION_FAN
#include <bb3/fan.h>
#endif

#include <bb3/psu/io_pins.h>
#include <bb3/dib-generic/dib-generic.h>
#include <bb3/psu/persist_conf.h>
#include <bb3/psu/trigger.h>
#include <bb3/psu/dlog_record.h>


namespace eez {
namespace psu {
namespace io_pins {

IOPin g_ioPins[4];

static struct {
    unsigned outputFault : 2;
    unsigned outputEnabled : 2;
    unsigned toutputPulse : 1;
    unsigned inhibited : 1;
} g_lastState = { 2, 2, 0, 0 };

static uint32_t g_toutputPulseStartTickCountMs;

float g_pwmFrequency[NUM_IO_PINS - DOUT1] = { PWM_DEFAULT_FREQUENCY, PWM_DEFAULT_FREQUENCY };
float g_pwmDuty[NUM_IO_PINS - DOUT1] = { PWM_DEFAULT_DUTY, PWM_DEFAULT_DUTY };

uart::UartMode g_uartMode;
uint32_t g_uartBaudRate = 115200;
uint32_t g_uartDataBits = 8;
uint32_t g_uartStopBits = 1;
uint32_t g_uartParity = 1;

static int g_pins[NUM_IO_PINS];

int ioPinRead(int pin) {
    return g_pins[pin];
}

void ioPinWrite(int pin, int state) {
	g_pins[pin] = state;
}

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

void initOutputPin(int pin) {
    if (pin == DOUT2 && g_ioPins[pin].function != io_pins::FUNCTION_PWM) {
        ioPinWrite(pin, 0);
    }
}

void reset() {
    for (int i = 0; i < NUM_IO_PINS; i++) {
        g_ioPins[i].polarity = 0;
        g_ioPins[i].function = 0;
        if (i > DOUT1) {
            g_pwmFrequency[i - DOUT1] = PWM_DEFAULT_FREQUENCY;
            g_pwmDuty[i - DOUT1] = PWM_DEFAULT_DUTY;
        }
    }
}

void tick() {
    // execute input pins function
    const IOPin &inputPin1 = g_ioPins[0];
    int inputPin1Value = ioPinRead(EXT_TRIG1);
    bool inputPin1State = (inputPin1Value && inputPin1.polarity == io_pins::POLARITY_POSITIVE) || (!inputPin1Value && inputPin1.polarity == io_pins::POLARITY_NEGATIVE);

    const IOPin &inputPin2 = g_ioPins[1];
    int inputPin2Value = ioPinRead(EXT_TRIG2);
    bool inputPin2State = (inputPin2Value && inputPin2.polarity == io_pins::POLARITY_POSITIVE) || (!inputPin2Value && inputPin2.polarity == io_pins::POLARITY_NEGATIVE);

    unsigned inhibited = persist_conf::devConf.isInhibitedByUser;

    if (!inhibited) {
        if (inputPin1.function == io_pins::FUNCTION_INHIBIT) {
            inhibited = inputPin1State;
        }

        if (inputPin2.function == io_pins::FUNCTION_INHIBIT) {
            inhibited = inputPin2State;
        }
    }

    if (inhibited != g_lastState.inhibited) {
        g_lastState.inhibited = inhibited;
        // the modules disable their outputs while inhibited
        dib_generic::setInhibited(inhibited);
    }

    if ((inputPin1.function == io_pins::FUNCTION_SYSTRIG || inputPin1.function == io_pins::FUNCTION_DLOGTRIG) && inputPin1State && !g_ioPins[0].state) {
        trigger::generateTrigger(trigger::SOURCE_PIN1);
    }

    if ((inputPin2.function == io_pins::FUNCTION_SYSTRIG || inputPin2.function == io_pins::FUNCTION_DLOGTRIG) && inputPin2State && !g_ioPins[1].state) {
        trigger::generateTrigger(trigger::SOURCE_PIN2);
    }

    g_ioPins[0].state = inputPin1State;
    g_ioPins[1].state = inputPin2State;

    // end trigger output pulse
    if (g_lastState.toutputPulse) {
        int32_t diff = millis() - g_toutputPulseStartTickCountMs;
        if (diff > CONF_TOUTPUT_PULSE_WIDTH_MS) {
            for (int pin = 2; pin < NUM_IO_PINS; ++pin) {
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
    for (int pin = 2; pin < NUM_IO_PINS; ++pin) {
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
    for (int pin = 2; pin < NUM_IO_PINS; ++pin) {
        const IOPin &outputPin = g_ioPins[pin];
        if (outputPin.function == io_pins::FUNCTION_TOUTPUT) {
            setPinState(pin, true);
            g_lastState.toutputPulse = 1;
            g_toutputPulseStartTickCountMs = millis();
        }
    }
}

void refresh() {
    if (g_ioPins[0].function != FUNCTION_UART) {
        uart::refresh();
    }

    for (int pin = DOUT1; pin < NUM_IO_PINS; ++pin) {
        initOutputPin(pin);

        const IOPin &ioPin = g_ioPins[pin];
        if (ioPin.function == io_pins::FUNCTION_NONE) {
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
        }
    }

    if (g_ioPins[0].function == FUNCTION_UART) {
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

        if (pin == DIN1 || pin == DIN2) {
            int otherPin = pin == DIN1 ? DIN2 : DIN1;

            if (function == io_pins::FUNCTION_SYSTRIG) {
                if (g_ioPins[otherPin].function == io_pins::FUNCTION_SYSTRIG) {
                    g_ioPins[otherPin].function = io_pins::FUNCTION_NONE;
                }

                trigger::Source triggerSource = pin == 0 ? trigger::SOURCE_PIN1 : trigger::SOURCE_PIN2;

                if (dlog_record::g_recordingParameters.triggerSource == triggerSource) {
                    dlog_record::setTriggerSource(trigger::SOURCE_IMMEDIATE);
                }

                if (trigger::g_triggerSource != triggerSource) {
                    trigger::setSource(triggerSource);
                }
            } else if (function == io_pins::FUNCTION_DLOGTRIG) {
                if (g_ioPins[otherPin].function == io_pins::FUNCTION_DLOGTRIG) {
                    g_ioPins[otherPin].function = io_pins::FUNCTION_NONE;
                }

                trigger::Source triggerSource = pin == 0 ? trigger::SOURCE_PIN1 : trigger::SOURCE_PIN2;

                if (trigger::g_triggerSource == triggerSource) {
                    trigger::setSource(trigger::SOURCE_IMMEDIATE);
                }

                if (dlog_record::g_recordingParameters.triggerSource != triggerSource) {
                    dlog_record::setTriggerSource(triggerSource);
                }
            } else {
                if (
					(pin == 0 && dlog_record::g_recordingParameters.triggerSource == trigger::SOURCE_PIN1) ||
					(pin == 1 && dlog_record::g_recordingParameters.triggerSource == trigger::SOURCE_PIN2)
				) {
                    dlog_record::setTriggerSource(trigger::SOURCE_IMMEDIATE);
                }

                if (
					(pin == 0 && trigger::g_triggerSource == trigger::SOURCE_PIN1) || 
					(pin == 1 && trigger::g_triggerSource == trigger::SOURCE_PIN2)
				) {
                    trigger::setSource(trigger::SOURCE_IMMEDIATE);
                }
            }
        }
    }

    io_pins::refresh();
}

void setPinState(int pin, bool state) {
    if (pin >= 2) {
        g_ioPins[pin].state = state;

        if (g_ioPins[pin].polarity == io_pins::POLARITY_NEGATIVE) {
            state = !state;
        }

        ioPinWrite(pin == 2 ? DOUT1 : DOUT2, state);
    }
}

bool getPinState(int pin) {
    if (pin < 2) {
        bool state;
        if (pin == 0) {
            state = ioPinRead(EXT_TRIG1) ? true : false;
            if (g_ioPins[0].polarity == io_pins::POLARITY_NEGATIVE) {
                state = !state;
            }
        } else {
            state = ioPinRead(EXT_TRIG2) ? true : false;
            if (g_ioPins[1].polarity == io_pins::POLARITY_NEGATIVE) {
                state = !state;
            }
        }
        return state;
    }

    return g_ioPins[pin].state;
}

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
} // namespace psu
} // namespace eez
