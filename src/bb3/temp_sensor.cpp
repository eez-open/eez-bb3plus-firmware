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
#if defined(EEZ_PLATFORM_SIMULATOR)
#include <bb3/platform/simulator/simulator.h>
#endif
#include <bb3/scpi/scpi.h>

#include <bb3/module/module.h>
#include <bb3/scpi/regs.h>
#include <bb3/temp_sensor.h>

#if OPTION_AUX_TEMP_SENSOR
#include <bb3/fan.h>
#endif

namespace eez {

using namespace scpi;

namespace temp_sensor {

#define TEMP_SENSOR(NAME, QUES_REG_BIT, SCPI_ERROR)            \
    TempSensor(NAME, #NAME, QUES_REG_BIT, SCPI_ERROR)

TempSensor sensors[NUM_TEMP_SENSORS] = { TEMP_SENSORS };

#undef TEMP_SENSOR

////////////////////////////////////////////////////////////////////////////////

TempSensor::TempSensor(Type type_, const char *name_, int ques_bit_, int scpi_error_)
    : type(type_), name(name_), ques_bit(ques_bit_), scpi_error(scpi_error_) {
}

bool TempSensor::isInstalled() {
    if (type == AUX) {
#if OPTION_AUX_TEMP_SENSOR  
        return true;
#else
        return false;
#endif
    } else {
        return false;
    }
}

void TempSensor::init() {
}

float TempSensor::doRead() {
    if (!isInstalled()) {
        return NAN;
    }

#if defined(EEZ_PLATFORM_CM5_RASPI)
    return 25.0;
#endif

#if defined(EEZ_PLATFORM_SIMULATOR)
    return simulator::getTemperature(type);
#endif

}

void TempSensor::testTemperatureValidity(float& value) {
    bool isTemperatureValueInvalid = isNaN(value) || value < TEMP_SENSOR_MIN_VALID_TEMPERATURE || value > TEMP_SENSOR_MAX_VALID_TEMPERATURE;
    if (isTemperatureValueInvalid) {
        if (testResult == TEST_OK) {
            testResult = TEST_FAILED;
            scpi::generateError(scpi_error);
        }
    } else {
        testResult = TEST_OK;
    }
}

bool TempSensor::test() {
    if (isInstalled()) {
        uint32_t start = millis();
    	do {
			float temperature = doRead();
			testTemperatureValidity(temperature);
			if (testResult == TEST_OK) {
				break;
			}
			sleepMs(1);
    	} while (millis() - start < 1000);
        
        if (testResult != TEST_OK) {
            testResult = TEST_FAILED;
            scpi::generateError(scpi_error);
        }
    } else {
        testResult = TEST_SKIPPED;
    }

    return testResult != TEST_FAILED;
}

float TempSensor::read() {
    if (!isInstalled()) {
        return NAN;
    }

    float value = doRead();

    testTemperatureValidity(value);

    return value;
}

} // namespace temp_sensor
} // namespace eez
