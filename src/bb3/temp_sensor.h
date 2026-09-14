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
// AUX is reserved for a temperature sensor on the BB3+ board, which is not
// installed (OPTION_AUX_TEMP_SENSOR 0): its protection settings are kept in
// the profiles (tempProt, MAX_NUM_TEMP_SENSORS entries for the file format)
// and in SCPI, but it is never read, so the protection never trips.
#define TEMP_SENSORS \
    TEMP_SENSOR(AUX, QUES_TEMP, SCPI_ERROR_AUX_TEMP_SENSOR_TEST_FAILED)

namespace eez {
namespace temp_sensor {

////////////////////////////////////////////////////////////////////////////////

static const int MAX_NUM_TEMP_SENSORS = 7;

////////////////////////////////////////////////////////////////////////////////

#define TEMP_SENSOR(NAME, QUES_REG_BIT, SCPI_ERROR) NAME
enum Type {
	TEMP_SENSORS,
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
