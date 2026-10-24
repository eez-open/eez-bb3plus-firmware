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

// The pins of the IO port: three inputs and three outputs. The index + 1 is
// the pin number of SCPI (SYSTem:DIGital:PIN<n>) and of the IO pins page. The
// inputs are also the external trigger inputs (trigger::SOURCE_PIN1 ..
// SOURCE_PIN3, the same number). DIN1 and DOUT1 are also the UART (RX, TX).
static const uint8_t DIN1 = 0;
static const uint8_t DIN2 = 1;
static const uint8_t DIN3 = 2;
static const uint8_t DOUT1 = 3;
static const uint8_t DOUT2 = 4;
static const uint8_t DOUT3 = 5;
static const uint8_t NUM_IO_PINS = 6;
static const uint8_t NUM_INPUT_PINS = DOUT1;
static const uint8_t NUM_OUTPUT_PINS = NUM_IO_PINS - DOUT1;

#include <bb3/uart.h>

namespace eez {
namespace io_pins {

enum Polarity {
    POLARITY_NEGATIVE,
    POLARITY_POSITIVE
};

enum Function {
    FUNCTION_NONE,
    FUNCTION_INPUT,
    FUNCTION_OUTPUT,
    FUNCTION_FAULT,
    FUNCTION_INHIBIT,
    FUNCTION_ON_COUPLE,
    FUNCTION_SYSTRIG,
    FUNCTION_TOUTPUT,
    FUNCTION_PWM,
    FUNCTION_DLOGTRIG,
    FUNCTION_UART
};

struct IOPin {
    unsigned polarity : 1;
    unsigned function : 6;
    unsigned state : 1;
};

extern IOPin g_ioPins[NUM_IO_PINS];
extern float g_pwmFrequency[NUM_OUTPUT_PINS];
extern float g_pwmDuty[NUM_OUTPUT_PINS];

extern uart::UartMode g_uartMode;
extern uint32_t g_uartBaudRate;
extern uint32_t g_uartDataBits;
extern uint32_t g_uartStopBits;
extern uint32_t g_uartParity; // 0 - None, 1 - Even, 2 - Odd

void reset();
void tick();
void onTrigger();
void refresh();

// When BB3+ is in inhibited state all outputs are disabled and execution of LIST on channels is stopped.
bool isInhibited();

// The functions a pin has (SCPI refuses the others with -224):
//   inputs: NONE, INPUT, INHIBIT, SYSTRIG, DLOGTRIG, DIN1 also UART
//   outputs: NONE, OUTPUT, FAULT, ON_COUPLE, TOUTPUT, DOUT1 also UART, DOUT2
//   also PWM (no PWM driver yet, SCPI refuses it with -241)
bool isFunctionAllowed(int pin, unsigned function);

// The pin of a trigger source (trigger::SOURCE_PIN1 ..), -1 if the source is
// not a pin, and the source of an input pin.
int getTriggerSourcePin(int triggerSource);
int getPinTriggerSource(int pin);

void setPinPolarity(int pin, unsigned polarity);
// Sets the function, without checking isFunctionAllowed. UART on DIN1 or
// DOUT1 sets it on both, SYSTRIG and DLOGTRIG are on one input at most and
// set the trigger source of the trigger system or the data logging.
void setPinFunction(int pin, unsigned function);

void setPinState(int pin, bool state);
bool getPinState(int pin);

static const float PWM_MIN_FREQUENCY = 0.03f;
static const float PWM_MAX_FREQUENCY = 5000000.0f;
static const float PWM_DEFAULT_FREQUENCY = 0.0f;

void setPwmFrequency(int pin, float frequency);
float getPwmFrequency(int pin);

static const float PWM_MIN_DUTY = 0.0f;
static const float PWM_MAX_DUTY = 100.0f;
static const float PWM_DEFAULT_DUTY = 50.0f;

void setPwmDuty(int pin, float duty);
float getPwmDuty(int pin);


bool getIsInhibitedByUser();
void setIsInhibitedByUser(bool isInhibitedByUser);

}
} // namespace io_pins
