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
#include <bb3/dib-dcp405/dib-dcp405.h>
#include <bb3/dib-dcp405/ioexp.h>

#include <bb3/platform/stm32/CM5-H7.h>

volatile uint32_t g_debugOvp;
volatile uint32_t g_debugDP;
volatile uint32_t g_debugOE;

namespace eez {
namespace psu {

////////////////////////////////////////////////////////////////////////////////

void IOExpander::init() {
}

bool IOExpander::test() {
    Channel &channel = Channel::get(channelIndex);
    testResult = TEST_OK;
    channel.flags.powerOk = 1;
	return testResult != TEST_FAILED;
}

void IOExpander::tick() {
#if defined(EEZ_PLATFORM_STM32) || defined(EEZ_PLATFORM_CM5_RASPI)
    gpio |= 1 << IOExpander::IO_BIT_IN_PWRGOOD;
    gpio |= 1 << IOExpander::IO_BIT_IN_RPOL;

    if (g_CV_ACTIVE) {
        gpio |= 1 << IOExpander::IO_BIT_IN_CV_ACTIVE;
    } else {
        gpio &= ~(1 << IOExpander::IO_BIT_IN_CV_ACTIVE);
    }

    if (g_CC_ACTIVE) {
        gpio |= 1 << IOExpander::IO_BIT_IN_CC_ACTIVE;
    } else {
        gpio &= ~(1 << IOExpander::IO_BIT_IN_CC_ACTIVE);
    }

    Channel &channel = Channel::get(channelIndex);
    g_ch1_on = channel.isOutputEnabled();
#endif

#if defined(EEZ_PLATFORM_SIMULATOR)
    Channel &channel = Channel::get(channelIndex);
    if (simulator::getPwrgood(channel.channelIndex)) {
        gpio |= 1 << IOExpander::IO_BIT_IN_PWRGOOD;
    } else {
        gpio &= ~(1 << IOExpander::IO_BIT_IN_PWRGOOD);
    }

    if (channel.params.features & CH_FEATURE_RPOL) {
        if (!simulator::getRPol(channelIndex)) {
            gpio |= 1 << IOExpander::IO_BIT_IN_RPOL;
        } else {
            gpio &= ~(1 << IOExpander::IO_BIT_IN_RPOL);
        }
    }

    if (simulator::getCV(channelIndex)) {
        gpio |= 1 << IOExpander::IO_BIT_IN_CV_ACTIVE;
    } else {
        gpio &= ~(1 << IOExpander::IO_BIT_IN_CV_ACTIVE);
    }

    if (simulator::getCC(channelIndex)) {
        gpio |= 1 << IOExpander::IO_BIT_IN_CC_ACTIVE;
    } else {
        gpio &= ~(1 << IOExpander::IO_BIT_IN_CC_ACTIVE);
    }
#endif
}

bool IOExpander::testBit(int io_bit) {
    auto result = (gpio & (1 << io_bit)) ? true : false;

    auto &slot = *g_slots[slotIndex];
	if (slot.moduleRevision >= MODULE_REVISION_DCP405_R3B1 && slot.moduleRevision < MODULE_REVISION_DCP405_R3B3) {
		if (io_bit == IO_BIT_OUT_OVP_ENABLE) {
			result = !result;
		}
	}

    return result;
}

bool IOExpander::isAdcReady() {
    return true;
}

void IOExpander::changeBit(int io_bit, bool set) {
	auto &slot = *g_slots[slotIndex];

	if (slotIndex == 2) {
		if (io_bit == IO_BIT_OUT_OVP_ENABLE) {
			g_debugOvp = set;
		}

		if (io_bit == IO_BIT_OUT_DP_ENABLE) {
			g_debugDP = set;
		}

		if (io_bit == IO_BIT_OUT_OUTPUT_ENABLE) {
			g_debugOE = set;
		}        
	}

	if (slot.moduleRevision >= MODULE_REVISION_DCP405_R3B1 && slot.moduleRevision < MODULE_REVISION_DCP405_R3B3) {
		if (io_bit == IO_BIT_OUT_OVP_ENABLE) {
			set = !set;
		}
	}

    gpio = set ? (gpio | (1 << io_bit)) : (gpio & ~(1 << io_bit));
}

void IOExpander::readAllRegisters(uint8_t registers[]) {
    for (int i = 0; i < 22; i++) {
        registers[i] = 0;
    }
}

}
} // namespace eez::psu
