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

#include <bb3/psu/psu.h>

#include <bb3/psu/channel_dispatcher.h>
#include <bb3/dib-dcp405/adc.h>

#include <bb3/platform/stm32/CM5-H7.h>

namespace eez {
namespace psu {

#if defined(EEZ_PLATFORM_SIMULATOR)
static float g_uMon[CH_MAX];
static float g_iMon[CH_MAX];

float g_uSet[CH_MAX];
float g_iSet[CH_MAX];

void updateValues(uint8_t channelIndex) {
    bool series = false;
    bool parallel = false;
    Channel &channel0 = Channel::get(0);
    Channel &channel1 = Channel::get(1);
    if (channelIndex == 0 || channelIndex == 1) {
        if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_SERIES) {
            series = true;
        } else if (channel_dispatcher::getCouplingType() == channel_dispatcher::COUPLING_TYPE_PARALLEL) {
            parallel = true;
        }
    }

    if (series || parallel) {
        if (channelIndex == 1) {
            return;
        }
    }

    auto &channel = Channel::get(channelIndex);

    if (channel.simulator.getLoadEnabled()) {
        float u_set_v;
        if (series) {
            u_set_v = channel.isRemoteProgrammingEnabled()
                ? remap(channel0.simulator.voltProgExt + channel1.simulator.voltProgExt, 0, 0, 2.5, channel.u.max)
                : g_uSet[0] + g_uSet[1];
        } else {
            u_set_v = channel.isRemoteProgrammingEnabled()
                ? remap(channel.simulator.voltProgExt, 0, 0, 2.5, channel.u.max)
                : g_uSet[channelIndex];
        }

        float i_set_a;
        if (parallel) {
            i_set_a = g_iSet[0] + g_iSet[1];
        } else {
            i_set_a = g_iSet[channelIndex];
        }

        float u_mon_v = i_set_a * channel.simulator.load;
        float i_mon_a = i_set_a;
        if (u_mon_v > u_set_v) {
            u_mon_v = u_set_v;
            i_mon_a = u_set_v / channel.simulator.load;

            simulator::setCV(channelIndex, true);
            simulator::setCC(channelIndex, false);
        } else {
            simulator::setCV(channelIndex, false);
            simulator::setCC(channelIndex, true);
        }

        if (series) {
            g_uMon[0] = u_mon_v / 2;
            g_uMon[1] = u_mon_v / 2;
        } else {
            g_uMon[channelIndex] = u_mon_v;
        }

        if (parallel) {
            g_iMon[0] = i_mon_a / 2;
            g_iMon[1] = i_mon_a / 2;
        } else {
            g_iMon[channelIndex] = i_mon_a;
        }

        return;
    } else {
        if (channel.isOutputEnabled()) {
            if (series) {
                g_uMon[0] = g_uSet[0];
                g_uMon[1] = g_uSet[1];
            } else {
                g_uMon[channelIndex] = g_uSet[channelIndex];
            }

            if (series) {
                g_iMon[0] = 0;
                g_iMon[1] = 0;
            } else {
                g_iMon[channelIndex] = 0;
            }

            if (g_uSet[channelIndex] > 0 && g_iSet[channelIndex] > 0) {
                simulator::setCV(channelIndex, true);
                simulator::setCC(channelIndex, false);
            } else {
                simulator::setCV(channelIndex, false);
                simulator::setCC(channelIndex, true);
            }
            return;
        }
    }

    g_uMon[channelIndex] = 0;
    g_iMon[channelIndex] = 0;
    simulator::setCV(channelIndex, true);
    simulator::setCC(channelIndex, false);
}
#endif

void AnalogDigitalConverter::init() {
    testResult = TEST_OK;
}

bool AnalogDigitalConverter::test() {
    testResult = TEST_OK;
    return testResult != TEST_FAILED;
}

void AnalogDigitalConverter::start(AdcDataType adcDataType_) {
    adcDataType = adcDataType_;
}

float AnalogDigitalConverter::read() {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
    if (adcDataType == ADC_DATA_TYPE_U_MON) {
        return remap(g_ch1_u_mon_dac, 0, 0, (1 << 23) - 1, 40.0f);
    }

    if (adcDataType == ADC_DATA_TYPE_I_MON) {
        return remap(g_ch1_i_mon_dac, 0, 0, (1 << 23) - 1, 5.0f);
    }

    if (adcDataType == ADC_DATA_TYPE_U_MON_DAC) {
        return remap(g_ch1_u_set_dac, 0, 0, (1 << 23) - 1, 40.0f);
    }

    return remap(g_ch1_i_set_dac, 0, 0, (1 << 23) - 1, 5.0f);
#endif

#if defined(EEZ_PLATFORM_SIMULATOR)
    updateValues(channelIndex);

    if (adcDataType == ADC_DATA_TYPE_U_MON) {
        return g_uMon[channelIndex];
    }

    if (adcDataType == ADC_DATA_TYPE_I_MON) {
        return g_iMon[channelIndex];
    }

    if (adcDataType == ADC_DATA_TYPE_U_MON_DAC) {
        return g_uSet[channelIndex];
    }

    return g_iSet[channelIndex];
#endif
}

void AnalogDigitalConverter::readAllRegisters(uint8_t registers[]) {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)   
#endif
}

} // namespace psu
} // namespace eez
