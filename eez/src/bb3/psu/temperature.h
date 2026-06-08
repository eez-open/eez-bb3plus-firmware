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

#pragma once

#include <bb3/psu/temp_sensor.h>

namespace eez {
namespace psu {

struct PowerChannel;

/// Temperature measurement and protection.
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

bool isChannelSensorInstalled(PowerChannel *channel);
bool getChannelSensorState(PowerChannel *channel);
float getChannelSensorLevel(PowerChannel *channel);
float getChannelSensorDelay(PowerChannel *channel);

bool isAnySensorTripped(PowerChannel *channel);

void clearChannelProtection(PowerChannel *channel);
void disableChannelProtection(PowerChannel *channel);

float getMaxChannelTemperature();

class TempSensorTemperature {
public:
	ProtectionConfiguration prot_conf;
	float temperature;

	TempSensorTemperature(int sensorIndex);

    const char *getName();
	bool isInstalled();
	bool isTestOK();
	void tick(uint32_t tickMs);
	PowerChannel *getChannel();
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
    static void protection_enter(TempSensorTemperature& sensor);
	void protection_enter();
};

extern TempSensorTemperature sensors[temp_sensor::NUM_TEMP_SENSORS];

}
}
} // namespace eez::psu::temperature
