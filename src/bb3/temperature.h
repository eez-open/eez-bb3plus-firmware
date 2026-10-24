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

#include <bb3/temp_sensor.h>

namespace eez {

/// Temperature measurement and protection of the BB3+ temperature sensors
/// (temp_sensor.h). The control thread reads them every
/// TEMP_SENSOR_READ_EVERY_MS.
namespace temperature {

/// Configuration data for the temperature protection.
struct ProtectionConfiguration {
    float delay;
    float level;
    bool state;
};

void init();
bool test();
void tick();

/// The default protection of a sensor (OTP_SYSMCU_DEFAULT_..., OTP_CM5_DEFAULT_...).
void getDefaultProtection(int sensorIndex, ProtectionConfiguration &conf);

/// True if the protection of any sensor is tripped.
bool isAnyTripped();

class TempSensorTemperature {
public:
	ProtectionConfiguration prot_conf;
	/// the last reading, NAN if the sensor failed
	float temperature;

	TempSensorTemperature(int sensorIndex);

    const char *getName();

	bool isInstalled();
	bool isTestOK();

	void tick(uint32_t tickMs);

	float measure();

	void clearProtection();

	bool isTripped();

private:
	int sensorIndex;

	bool otp_alarmed;
	uint32_t otp_alarmed_started_tick;
	bool otp_tripped;

	void set_otp_reg(bool on);
	void protection_check(uint32_t tickMs);
	void protection_enter();
};

extern TempSensorTemperature sensors[temp_sensor::NUM_TEMP_SENSORS];

}
} // namespace temperature
