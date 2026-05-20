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

#include <bb3/index.h>
#include <bb3/function_generator.h>

static const uint16_t MODULE_REVISION_DCP405_PLUS_R1B1  = 0x0303;

#define DCP405_PLUS_TAG 0x43A2D57CU

#define DCP_FLAG_OE (1U << 0)
#define DCP_FLAG_CURR_RANGE (1U << 1)
#define DCP_FLAG_OVP_EN (1U << 2)
#define DCP_FLAG_RSENSE_ERR (1U << 3)
#define DCP_FLAG_PWRGOOD (1U << 4)
#define DCP_FLAG_CC_ACTIVE (1U << 5)
#define DCP_FLAG_CV_ACTIVE (1U << 6)
#define DCP_FLAG_OVP_FAULT (1U << 7)

typedef struct {
    uint32_t mode; // 0 - none, 0 - fixed, 1 - ramp, 2 - waveform
    union {
        struct {
            float value; // this is not DAC value, but real value in voltage (DCP405+ will calculate DAC value from calibration parameters)
        } fixed;

        struct {
            float delay; // (outputDelayDuration)
            float duration; // (rampDuration) 
            float value; // (triggerLevel)  // this is not DAC value, but real value in voltage (DCP405+ will calculate DAC value from calibration parameters)
        } ramp;

        struct {
            eez::function_generator::Waveform waveform;
            float frequency;
            float phaseShift;
            float amplitude;
            float offset;
            float dutyCycle;
        } waveform;
    };
} OutputValue;

typedef struct {
	uint32_t tag;

    uint32_t flags;

    OutputValue u_out;
    OutputValue i_out;
    
    //uint32_t u_dac;
    //uint32_t i_dac; 

    int32_t u_mon;
	int32_t i_mon;
    int32_t u_set;
	int32_t i_set;

    uint8_t ioexp_diag_flags;
	uint8_t ioexp_spi_error_count;
	uint8_t ioexp_diag_expected;
	uint8_t ioexp_diag_actual;

    //eez::CalibrationConfiguration cal_conf;
} __attribute__((packed)) DcpSpiPacket;

enum {
	DCP_PACKET_SIZE = sizeof(DcpSpiPacket),
	SPI_TRANSFER_SIZE = sizeof(DcpSpiPacket) + 1
};

static_assert(sizeof(DcpSpiPacket) == 84, "DCP SPI packet layout changed");
static_assert(offsetof(DcpSpiPacket, u_mon) == 64, "Unexpected DCP SPI flags layout");
//static_assert(offsetof(DcpSpiPacket, cal_conf) == 36, "Unexpected DCP calibration layout");

namespace eez {
namespace dcp405 {

extern Module *g_module;

bool isDacRampActive();
void tickDacRamp();

} // namespace dcp405
} // namespace eez
