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

#include <bb3/function_generator.h>

#define DCP405_PLUS_TAG 0x43A2D57CU

#define DCP_FLAG_OE (1U << 0)
#define DCP_FLAG_CURR_RANGE (1U << 1)
#define DCP_FLAG_OVP_EN (1U << 2)
#define DCP_FLAG_RSENSE_ERR (1U << 3)
#define DCP_FLAG_PWRGOOD (1U << 4)
#define DCP_FLAG_CC_ACTIVE (1U << 5)
#define DCP_FLAG_CV_ACTIVE (1U << 6)
#define DCP_FLAG_OVP_FAULT (1U << 7)

/// DAC chip resolution in number of bits.
#define DAC_RES 16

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

    //OutputValue u_out;
    //OutputValue i_out;
    
    uint32_t u_dac;
    uint32_t i_dac; 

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

static_assert(sizeof(DcpSpiPacket) == 36, "DCP SPI packet layout changed");
static_assert(offsetof(DcpSpiPacket, u_dac) == 8, "Unexpected DCP SPI flags layout");
//static_assert(offsetof(DcpSpiPacket, cal_conf) == 36, "Unexpected DCP calibration layout");

struct Sync {
    static const uint16_t DAC_MIN = 0;
    static const uint16_t DAC_MAX = (1L << DAC_RES) - 1;

    uint8_t slotIndex;
    uint8_t channelIndex;

    bool m_ch1_on;
    uint32_t m_ch1_u_set;
    uint32_t m_ch1_i_set;
    int32_t m_ch1_u_mon_dac;
    int32_t m_ch1_i_mon_dac;
    int32_t m_ch1_u_set_dac;
    int32_t m_ch1_i_set_dac;

    bool m_CV_ACTIVE;
    bool m_CC_ACTIVE;
    bool m_RPOL;
    bool m_PWRGOOD;

	uint16_t m_uLastValue;
	uint16_t m_iLastValue;

    void init();
    void tick();

    enum RampOption {
        NO_RAMP,
        WITH_RAMP,
        FROM_RAMP
    };

    void setVoltage(float voltage, RampOption rampOption = NO_RAMP);
    void setDacVoltage(uint16_t voltage);

    void setCurrent(float voltage, RampOption rampOption = NO_RAMP);
    void setDacCurrent(uint16_t current);

    bool isRampActive();

private:
    DcpSpiPacket m_txData;
    DcpSpiPacket m_rxData;
    bool m_calConfLoaded;

#if defined(EEZ_PLATFORM_CM5_RASPI)
    int m_spiFd;
    int m_irqFd;
    int m_syncFd;
    uint64_t m_nextOpenAttemptMs;
    unsigned m_consecutiveErrors;
    bool m_waitForIrqHigh;
    bool m_syncPending;
    bool m_forceOeTransfer;

    int openSpi(const char *device);
    int openGpioLine(const char *chipPath, unsigned offset, uint64_t flags, const char *consumer);
    void closeDevices();
    bool openDevices();
    int readIrq();
    int consumeIrqRisingEdge();
    bool pulseSync();
    bool transferPacket();
    void reportError(const char *operation, bool closeTransport);
#endif

#if defined(EEZ_PLATFORM_STM32)
    int m_sync;
#endif
};

#define IOEXP_DIAG_SPI_ERROR       (1U << 0)
#define IOEXP_DIAG_OUTPUT_0        (1U << 1)
#define IOEXP_DIAG_OUTPUT_1        (1U << 2)
#define IOEXP_DIAG_CONF_0          (1U << 3)
#define IOEXP_DIAG_CONF_1          (1U << 4)
#define IOEXP_DIAG_CONF_2          (1U << 5)
#define IOEXP_DIAG_INTERRUPT_MASK  (1U << 6)

//
extern uint32_t g_debugDIB1Tick;
extern uint32_t g_debugDIB1WaitForIrq;
extern uint32_t g_debugDIB1SpiSuccess;
extern uint32_t g_debugDIB1SpiError;
extern uint8_t g_debugDIB1IoexpDiagFlags;
extern uint8_t g_debugDIB1IoexpSpiErrorCount;
extern uint8_t g_debugDIB1IoexpDiagExpected;
extern uint8_t g_debugDIB1IoexpDiagActual;
