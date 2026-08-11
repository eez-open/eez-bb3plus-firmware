/* / mcu / sound.h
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

#include <bb3/psu/psu.h>

#include <bb3/index.h>

#include <float.h>

#include <bb3/psu/serial_psu.h>

#if OPTION_ETHERNET
#include <bb3/psu/ethernet_scpi.h>
#endif

#include <bb3/dib-generic/dib-generic.h>
#include <bb3/psu/event_queue.h>
#include <bb3/psu/persist_conf.h>
#include <bb3/psu/temperature.h>
#include <eez/core/sound.h>

namespace eez {
namespace psu {
namespace temperature {

#define TEMP_SENSOR(NAME, QUES_REG_BIT, SCPI_ERROR) TempSensorTemperature(temp_sensor::NAME)
TempSensorTemperature sensors[temp_sensor::NUM_TEMP_SENSORS] = { TEMP_SENSORS };
#undef TEMP_SENSOR

////////////////////////////////////////////////////////////////////////////////

static uint32_t g_lastMeasuredTickMs;
static uint32_t g_maxTempCheckStartTickMs;
static float g_lastMaxChannelTemperature;

void init() {
    for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; ++i) {
        temp_sensor::sensors[i].init();
    }
}

bool test() {
    return temp_sensor::sensors[temp_sensor::AUX].test();
}

void tick() {
	uint32_t tickCountMs = millis();
    if (tickCountMs - g_lastMeasuredTickMs >= TEMP_SENSOR_READ_EVERY_MS) {
		g_lastMeasuredTickMs = tickCountMs;

        for (int i = 0; i < temp_sensor::NUM_TEMP_SENSORS; ++i) {
            sensors[i].tick(tickCountMs);
        }

        // find max. channel temperature (measured by the modules)
        float maxChannelTemperature = FLT_MIN;
        int maxChannelTemperatureIndex = 0;

        for (int i = 0; i < CH_NUM; ++i) {
            float channelTemperature = power_channels::getTemperature(i);
            if (!isNaN(channelTemperature) && channelTemperature > maxChannelTemperature) {
                maxChannelTemperature = channelTemperature;
                maxChannelTemperatureIndex = i;
            }
        }

        // check if max_channel_temperature is too high
        if (g_powerIsUp && maxChannelTemperature > FAN_MAX_TEMP) {
            if (g_lastMaxChannelTemperature <= FAN_MAX_TEMP) {
                g_maxTempCheckStartTickMs = tickCountMs;
            }

            if (tickCountMs - g_maxTempCheckStartTickMs > FAN_MAX_TEMP_DELAY * 1000L) {
                // turn off power
                event_queue::pushEvent(event_queue::EVENT_ERROR_HIGH_TEMPERATURE_CH1 + maxChannelTemperatureIndex);
                changePowerState(false);
            }
        } else {
			g_maxTempCheckStartTickMs = tickCountMs;
        }

        g_lastMaxChannelTemperature = maxChannelTemperature;
    }
}

float getMaxChannelTemperature() {
    return g_lastMaxChannelTemperature;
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
    return temp_sensor::sensors[sensorIndex].g_testResult == TEST_OK;
}

void TempSensorTemperature::tick(uint32_t tickMs) {
    if (isInstalled() && isTestOK()) {
        measure();
        if (temp_sensor::sensors[sensorIndex].g_testResult == TEST_OK) {
            protection_check(tickMs);
        }
    }
}

float TempSensorTemperature::measure() {
    float newTemperature = temp_sensor::sensors[sensorIndex].read();
    if (!isNaN(newTemperature)) {
		if (isNaN(temperature)) {
			temperature = newTemperature;
		} else {
			temperature = temperature + 1.0f * (newTemperature - temperature);
		}
    }
    return temperature;
}

void TempSensorTemperature::clearProtection() {
    otp_tripped = false;
    set_otp_reg(false);

    if (event_queue::getLastErrorEventId() == event_queue::EVENT_ERROR_AUX_OTP_TRIPPED + sensorIndex) {
        event_queue::markAsRead();
    }
}

bool TempSensorTemperature::isTripped() {
    return otp_tripped;
}

void TempSensorTemperature::set_otp_reg(bool on) {
    setQuesBits(temp_sensor::sensors[sensorIndex].ques_bit, on);
}

void TempSensorTemperature::protection_check(uint32_t tickMs) {
    if (temp_sensor::sensors[sensorIndex].isInstalled()) {
        if (!otp_tripped && prot_conf.state && temperature >= prot_conf.level) {
            float delay = prot_conf.delay;
            if (delay > 0) {
                if (otp_alarmed) {
                    if (tickMs - otp_alarmed_started_tick >= delay * 1000) {
                        otp_alarmed = 0;
                        protection_enter(*this);
                    }
                } else {
                    otp_alarmed = 1;
                    otp_alarmed_started_tick = tickMs;
                }
            } else {
                protection_enter(*this);
            }
        } else {
            otp_alarmed = 0;
        }
    }
}

void TempSensorTemperature::protection_enter(TempSensorTemperature &sensor) {
    sensor.protection_enter();

    onProtectionTripped();
}

void TempSensorTemperature::protection_enter() {
    otp_tripped = true;

    dib_generic::allOutputsOff();

    event_queue::pushEvent(event_queue::EVENT_ERROR_AUX_OTP_TRIPPED);

    set_otp_reg(true);
}

} // namespace temperature
} // namespace psu
} // namespace eez
