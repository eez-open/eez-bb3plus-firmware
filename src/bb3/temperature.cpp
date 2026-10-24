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

#include <bb3/firmware.h>

#include <bb3/module/module.h>
#include <bb3/event_queue.h>
#include <bb3/persist_conf.h>
#include <bb3/temperature.h>
#include <eez/core/sound.h>

namespace eez {
namespace temperature {

#define TEMP_SENSOR(NAME, QUES_REG_BIT, SCPI_ERROR) TempSensorTemperature(temp_sensor::NAME),
TempSensorTemperature sensors[temp_sensor::NUM_TEMP_SENSORS] = { TEMP_SENSORS };
#undef TEMP_SENSOR

// the OTP tripped events of the sensors follow each other
static_assert(event_queue::EVENT_ERROR_CM5_OTP_TRIPPED == event_queue::EVENT_ERROR_SYSMCU_OTP_TRIPPED + temp_sensor::CM5, "OTP tripped event of a sensor");

////////////////////////////////////////////////////////////////////////////////

static uint32_t g_lastMeasuredTickMs;

void init() {
    for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; ++i) {
        temp_sensor::sensors[i].init();
    }
}

bool test() {
    bool ok = true;
    for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; ++i) {
        if (!temp_sensor::sensors[i].test()) {
            ok = false;
        }
    }
    return ok;
}

void tick() {
	uint32_t tickCountMs = millis();
    if (tickCountMs - g_lastMeasuredTickMs >= TEMP_SENSOR_READ_EVERY_MS) {
		g_lastMeasuredTickMs = tickCountMs;

        for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; ++i) {
            sensors[i].tick(tickCountMs);
        }
    }
}

void getDefaultProtection(int sensorIndex, ProtectionConfiguration &conf) {
    if (sensorIndex == temp_sensor::CM5) {
        conf.delay = OTP_CM5_DEFAULT_DELAY;
        conf.level = OTP_CM5_DEFAULT_LEVEL;
        conf.state = OTP_CM5_DEFAULT_STATE;
    } else {
        conf.delay = OTP_SYSMCU_DEFAULT_DELAY;
        conf.level = OTP_SYSMCU_DEFAULT_LEVEL;
        conf.state = OTP_SYSMCU_DEFAULT_STATE;
    }
}

bool isAnyTripped() {
    for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; ++i) {
        if (sensors[i].isTripped()) {
            return true;
        }
    }
    return false;
}

////////////////////////////////////////////////////////////////////////////////

TempSensorTemperature::TempSensorTemperature(int sensorIndex_)
    : temperature(NAN), sensorIndex(sensorIndex_) {
}

const char *TempSensorTemperature::getName() {
    return temp_sensor::sensors[sensorIndex].name;
}

bool TempSensorTemperature::isInstalled() {
    return temp_sensor::sensors[sensorIndex].isInstalled();
}

bool TempSensorTemperature::isTestOK() {
    return temp_sensor::sensors[sensorIndex].testResult == TEST_OK;
}

// A failed sensor is read too, it is OK again with a valid reading.
void TempSensorTemperature::tick(uint32_t tickMs) {
    if (isInstalled()) {
        measure();
        if (isTestOK()) {
            protection_check(tickMs);
        } else {
            otp_alarmed = false;
        }
    }
}

float TempSensorTemperature::measure() {
    temperature = temp_sensor::sensors[sensorIndex].read();
    return temperature;
}

void TempSensorTemperature::clearProtection() {
    otp_tripped = false;
    set_otp_reg(false);

    if (event_queue::getLastErrorEventId() == event_queue::EVENT_ERROR_SYSMCU_OTP_TRIPPED + sensorIndex) {
        event_queue::markAsRead();
    }
}

bool TempSensorTemperature::isTripped() {
    return otp_tripped;
}

// QUES_TEMP is shared by the sensors: on while any of them is tripped
void TempSensorTemperature::set_otp_reg(bool on) {
    setQuesBits(temp_sensor::sensors[sensorIndex].ques_bit, on || isAnyTripped());
}

void TempSensorTemperature::protection_check(uint32_t tickMs) {
    if (!otp_tripped && prot_conf.state && temperature >= prot_conf.level) {
        float delay = prot_conf.delay;
        if (delay > 0) {
            if (otp_alarmed) {
                if (tickMs - otp_alarmed_started_tick >= delay * 1000) {
                    otp_alarmed = false;
                    protection_enter();
                }
            } else {
                otp_alarmed = true;
                otp_alarmed_started_tick = tickMs;
            }
        } else {
            protection_enter();
        }
    } else {
        otp_alarmed = false;
    }
}

void TempSensorTemperature::protection_enter() {
    otp_tripped = true;

    modules::allOutputsOff();

    event_queue::pushEvent(event_queue::EVENT_ERROR_SYSMCU_OTP_TRIPPED + sensorIndex);

    set_otp_reg(true);

    onProtectionTripped();
}

} // namespace temperature
} // namespace eez
