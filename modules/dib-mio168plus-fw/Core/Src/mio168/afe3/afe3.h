#ifndef AFE3_H
#define AFE3_H

#include "../mio168.h"

////////////////////////////////////////////////////////////////////////////////
// spi4.c - SPI4 is shared between IOEXP (SPI mode 0) and relay driver (SPI
// mode 1), both up to 5 MHz.

// Selects the device with the CS code and transfers data (rx can be NULL).
// SPI4 is reconfigured for the clock phase if needed.
// The IO is locked (io_lock) during the transfer.
#ifndef MIO168_SIMULATOR
HAL_StatusTypeDef afe3_spi4_transfer(uint8_t cs_code, uint32_t clk_phase, const uint8_t *tx, uint8_t *rx, uint16_t size);
// With the SPI_BAUDRATEPRESCALER_... (the default is /32, 2.8 MHz).
HAL_StatusTypeDef afe3_spi4_transfer_ex(uint8_t cs_code, uint32_t clk_phase, uint32_t prescaler, const uint8_t *tx, uint8_t *rx, uint16_t size);
// without the IO lock: in the interrupt, or with the IO already locked
HAL_StatusTypeDef afe3_spi4_transfer_unlocked(uint8_t cs_code, uint32_t clk_phase, const uint8_t *tx, uint8_t *rx, uint16_t size);
#endif

////////////////////////////////////////////////////////////////////////////////
// ioexp.c - IO Expander PCAL9714

// port 0 outputs
#define AFE3_IOEXP_USEL1_3     (1 << 0)
#define AFE3_IOEXP_USEL20_3    (1 << 1)
#define AFE3_IOEXP_USEL100_3   (1 << 2)
#define AFE3_IOEXP_USEL_1      (1 << 3)
#define AFE3_IOEXP_ISEL_LOW_4  (1 << 4)
#define AFE3_IOEXP_ISEL_MID_4  (1 << 5)

// Configures port 0 outputs (all zero), returns false if the IOEXP doesn't
// respond.
bool afe3_ioexp_init(void);
// Sets port 0 outputs (AFE3_IOEXP_...), returns false on SPI error.
bool afe3_ioexp_set_outputs(uint8_t outputs);
uint8_t afe3_ioexp_get_outputs(void);

// port 1 inputs: AMC3330 (AIN1) and AMC3301 (AIN2) DIAG outputs, open drain,
// low - fault
#define AFE3_IOEXP_DIAG_1 (1 << 0)
#define AFE3_IOEXP_DIAG_2 (1 << 1)

// Reads port 1 DIAG inputs (AFE3_IOEXP_DIAG_...), returns false on SPI
// error.
bool afe3_ioexp_read_diag(uint8_t *diag);

////////////////////////////////////////////////////////////////////////////////
// relay.c - Relay driver TLE75004

// outputs
#define AFE3_RELAY_ISEL5_2  (1 << 0)
#define AFE3_RELAY_ISEL5_4  (1 << 1)
#define AFE3_RELAY_ISEL_2   (1 << 2)
#define AFE3_RELAY_ISEL_4   (1 << 3)

// Resets the relay driver (all outputs off), returns false if it doesn't
// respond.
bool afe3_relay_init(void);
// Sets outputs (AFE3_RELAY_...), returns false on SPI error.
bool afe3_relay_set_outputs(uint8_t outputs);
uint8_t afe3_relay_get_outputs(void);

#endif // AFE3_H
