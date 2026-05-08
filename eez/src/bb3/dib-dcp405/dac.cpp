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

#include <math.h>

#include <scpi/scpi.h>

#include <bb3/system.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/ramp.h>

#include <bb3/dib-dcp405/dib-dcp405.h>
#include <bb3/dib-dcp405/dac.h>
#include <bb3/dib-dcp405/adc.h>
#include <bb3/dib-dcp405/ioexp.h>

#include <bb3/platform/stm32/CM5-H7.h>

namespace eez {
namespace psu {

////////////////////////////////////////////////////////////////////////////////

#if defined(EEZ_PLATFORM_SIMULATOR)
extern float g_uSet[CH_MAX];
extern float g_iSet[CH_MAX];
#endif

////////////////////////////////////////////////////////////////////////////////

void DigitalAnalogConverter::init() {
}

bool DigitalAnalogConverter::test(IOExpander &ioexp, AnalogDigitalConverter &adc) {
    testResult = TEST_OK;

    return testResult != TEST_FAILED;
}

void DigitalAnalogConverter::tick() {
}

bool DigitalAnalogConverter::isOverHwOvpThreshold() {
    static const float CONF_OVP_HW_VOLTAGE_THRESHOLD = 1.0f;
    Channel &channel = Channel::get(channelIndex);
    float u_set = remap(m_uRampLastValue, (float)DAC_MIN, channel.params.U_MIN, (float)DAC_MAX, channel.params.U_MAX);
    return u_set > channel.getCalibratedVoltage(CONF_OVP_HW_VOLTAGE_THRESHOLD);
}

////////////////////////////////////////////////////////////////////////////////

void DigitalAnalogConverter::setVoltage(float value, RampOption rampOption) {
#if defined(EEZ_PLATFORM_SIMULATOR)
    Channel &channel = Channel::get(channelIndex);
    g_uSet[channel.channelIndex] = value;
#endif

#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
    g_ch1_u_set = (uint32_t)remap(value, 0, 0, 40.0f, 65535);
#endif
}

void DigitalAnalogConverter::setDacVoltage(uint16_t value) {
#if defined(EEZ_PLATFORM_SIMULATOR)
    Channel &channel = Channel::get(channelIndex);
    g_uSet[channel.channelIndex] = remap(value, (float)DAC_MIN, channel.params.U_MIN, (float)DAC_MAX, channel.params.U_MAX);
#endif

#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
    g_ch1_u_set = value;
#endif
}

void DigitalAnalogConverter::setCurrent(float value, RampOption rampOption) {
#if defined(EEZ_PLATFORM_SIMULATOR)
    Channel &channel = Channel::get(channelIndex);
    g_iSet[channel.channelIndex] = value;
#endif

#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
    g_ch1_i_set = (uint32_t)remap(value, 0, 0, 5.0f, 65535);
#endif
}

void DigitalAnalogConverter::setDacCurrent(uint16_t value) {
#if defined(EEZ_PLATFORM_SIMULATOR)
    Channel &channel = Channel::get(channelIndex);
    g_iSet[channel.channelIndex] = remap(value, (float)DAC_MIN, channel.params.I_MIN, (float)DAC_MAX, channel.getDualRangeMax());
#endif

#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
    g_ch1_i_set = value;
#endif
}

} // namespace psu
} // namespace eez
