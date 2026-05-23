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

enum {
	OUTPUT_VALUE_MODE_FIXED,
	OUTPUT_VALUE_MODE_RAMP,
	OUTPUT_VALUE_MODE_WAVEFORM,
};

typedef struct {
    uint32_t mode; // OUTPUT_VALUE_MODE_...
    union {
        struct {
            uint32_t value_dac;
        } fixed;

        struct {
            float delay; // (outputDelayDuration)
            float duration; // (rampDuration) 
            uint32_t value_dac; // (triggerLevel)
        } ramp;

        struct {
            eez::function_generator::Waveform waveform;
            float frequency;
            float phaseShift;
            uint32_t amplitude_dac;
            uint32_t offset_dac;
            float dutyCycle;
        } waveform;
    };
} OutputValue;

static_assert(sizeof(OutputValue) == 28, "OutputValue struct size changed");

typedef struct {
	uint32_t tag;

    uint32_t flags;

    OutputValue u_out;
    OutputValue i_out;
    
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

struct Sync {
    static const uint16_t DAC_MIN = 0;
    static const uint16_t DAC_MAX = (1L << DAC_RES) - 1;

    uint8_t slotIndex;
    uint8_t channelIndex;

    bool m_is_on;

    uint32_t m_u_set;
    uint32_t m_i_set;

    int32_t m_u_mon_dac;
    int32_t m_i_mon_dac;
    int32_t m_u_set_dac;
    int32_t m_i_set_dac;

    bool m_CV_ACTIVE;
    bool m_CC_ACTIVE;
    bool m_RPOL;
    bool m_PWRGOOD;

	uint16_t m_uLastValue;
	uint16_t m_iLastValue;

    void init();
    void tick();

    void setVoltage(float voltage);
    void setDacVoltage(uint16_t voltage);

    void setCurrent(float voltage);
    void setDacCurrent(uint16_t current);

    // Hand off a hardware ramp (OUTPUT_VALUE_MODE_RAMP) to the DCP405+ onboard MCU.
    // Called once when the ramp starts; the DCP405+ drives the DAC through the
    // ramp on its own. BB3+ still tracks the delay/duration locally (see
    // psu::ramp) to know when to switch the channel back to a fixed value.
    void setVoltageRamp(float delay, float duration, float triggerLevel);
    void setCurrentRamp(float delay, float duration, float triggerLevel);

    // Hand off function generator waveform parameters (OUTPUT_VALUE_MODE_WAVEFORM)
    // to the DCP405+ onboard MCU. Called every tick while the function generator
    // is active for this resource; the DCP405+ generates the waveform samples.
    void setVoltageWaveform(eez::function_generator::Waveform waveform, float frequency, float phaseShift, float amplitude, float offset, float dutyCycle);
    void setCurrentWaveform(eez::function_generator::Waveform waveform, float frequency, float phaseShift, float amplitude, float offset, float dutyCycle);

    bool isVoltageWaveformActive();
    bool isCurrentWaveformActive();

    bool isVoltageRampActive();
    bool isCurrentRampActive();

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
