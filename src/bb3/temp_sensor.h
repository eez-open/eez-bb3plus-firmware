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

// The temperatures of the power channels are measured and protected by the
// modules, BB3+ only powers down when one stays too high (checkTemperature in
// power_channels.cpp).
//
// The temperature sensors of BB3+ itself (platform::readTemperature):
// - SYSMCU: the sensor of the SYSMCU chip, the temperature of the mainboard
// - CM5: the CPU of the CM5
// Both have an over-temperature protection (temperature.h).
#define TEMP_SENSORS \
    TEMP_SENSOR(SYSMCU, QUES_TEMP, SCPI_ERROR_SYSMCU_TEMP_SENSOR_TEST_FAILED) \
    TEMP_SENSOR(CM5, QUES_TEMP, SCPI_ERROR_CM5_TEMP_SENSOR_TEST_FAILED)

namespace eez {
namespace temp_sensor {

////////////////////////////////////////////////////////////////////////////////

static const int MAX_NUM_TEMP_SENSORS = 7;

////////////////////////////////////////////////////////////////////////////////

#define TEMP_SENSOR(NAME, QUES_REG_BIT, SCPI_ERROR) NAME,
enum Type {
	TEMP_SENSORS
	NUM_TEMP_SENSORS
};
#undef TEMP_SENSOR

////////////////////////////////////////////////////////////////////////////////

class TempSensor {
public:
	TempSensor(Type type, const char *name, int ques_bit, int scpi_error);

    Type type;
	const char *name;
	int ques_bit;
	int scpi_error;

	TestResult testResult;

	bool isInstalled();

	void init();
	bool test();

	float read();

private:
    float doRead();

	void testTemperatureValidity(float &value);
};

////////////////////////////////////////////////////////////////////////////////

extern TempSensor sensors[NUM_TEMP_SENSORS];

}
} // namespace temp_sensor
