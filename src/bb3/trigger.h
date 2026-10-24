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

namespace eez {
namespace trigger {

static const float DELAY_DEFAULT = 0;
static const float DELAY_MIN = 0;
static const float DELAY_MAX = 3600.0f;

enum Source {
    SOURCE_BUS,
    SOURCE_IMMEDIATE,
    SOURCE_MANUAL,
    // DIN1 .. DIN3 of the IO port (io_pins.h)
    SOURCE_PIN1,
    SOURCE_PIN2,
    SOURCE_PIN3
};

extern Source g_triggerSource;
extern float g_triggerDelay;
extern bool g_triggerContinuousInitializationEnabled;
extern bool g_triggerInitiateAll;

void init();
void reset();

void setDelay(float delay);

void setSource(Source source);

enum State { STATE_IDLE, STATE_INITIATED, STATE_TRIGGERED, STATE_EXECUTING };
State getState();
bool isInitiated(Source source);

// These return SCPI_ERROR_NO_ERROR (0) or the SCPI error.
int generateTrigger(Source source, bool checkImmediately = true);
// TRIGger[:SEQuence][:IMMediate]: triggers the initiated trigger system
// whatever its source, SCPI_ERROR_TRIGGER_IGNORED if it is not initiated
int triggerImmediately();
int startImmediately();
// the power channel of an error of the lists or of the INITiate of a module
// is set in errorPowerChannelIndex (-1 for the other errors)
int initiate(int *errorPowerChannelIndex = nullptr);
int enableInitiateContinuous(bool enable);

void startImmediatelyInControlThread();
void enableInitiateAll(bool enable);
bool isIdle();
bool isInitiated();
bool isTriggered();
bool isActive();
void abort();
void abortInControlThread();

void tick();

}
} // namespace trigger