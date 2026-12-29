/*
 * EEZ DIB DCP405+ firmware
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

#include "ADS131A04.h"
#include <string.h>

/* How long ADS131_Init() polls for the READY word: a reset takes up to 4.5 ms.
 * Two tries (adc_power_up) of a device that doesn't answer must stay below the
 * 100 ms that BB3+ waits for the module on the SPI link. */
#define READY_TIMEOUT_MS 40

/* ------------------------------------------------------------------ helpers */

static inline void cs_low(ADS131_Handle *h)
{
    HAL_GPIO_WritePin(h->cs_port, h->cs_pin, GPIO_PIN_RESET);
}

static inline void cs_high(ADS131_Handle *h)
{
    HAL_GPIO_WritePin(h->cs_port, h->cs_pin, GPIO_PIN_SET);
}

/* ---- Transfer one command word (1 word = 3 bytes) ----------------------- */
/* Used during init when frame size is 1 word (FIXED=0, no ADCs, no CRC).   */

static HAL_StatusTypeDef xfer_cmd(ADS131_Handle *h,
                                  uint16_t       cmd,
                                  uint8_t        data,
                                  uint16_t      *resp)
{
    uint8_t tx[ADS_WORD_BYTES] = {0};
    uint8_t rx[ADS_WORD_BYTES] = {0};

    tx[0] = (cmd >> 8) & 0xFF;
    tx[1] = (cmd & 0xFF) | data;

    cs_low(h);
    HAL_StatusTypeDef st = HAL_SPI_TransmitReceive(h->hspi, tx, rx,
                                                   ADS_WORD_BYTES, 100);
    cs_high(h);
    if (st != HAL_OK)
        return st;

    if (resp)
        *resp = ((uint16_t)rx[0] << 8) | rx[1];
    return HAL_OK;
}

/* ---- Transfer a full 6-word frame --------------------------------------- */
/* Used after FIXED=1 is set.                                                */

static HAL_StatusTypeDef xfer_frame(ADS131_Handle *h,
                                    uint16_t       cmd,
                                    uint8_t        data,
                                    uint8_t       *rx)
{
    uint8_t tx[ADS_FRAME_BYTES];
    memset(tx, 0, sizeof(tx));

    tx[0] = (cmd >> 8) & 0xFF;
    tx[1] = (cmd & 0xFF) | data;

    cs_low(h);
    HAL_StatusTypeDef st = HAL_SPI_TransmitReceive(h->hspi, tx, rx,
                                                   ADS_FRAME_BYTES, 100);
    cs_high(h);
    return st;
}

/* ---- Send command using full 6-word frame, return response word ---------- */
static HAL_StatusTypeDef send_full(ADS131_Handle *h, uint16_t cmd,
                                   uint8_t data, uint16_t *resp)
{
    uint8_t rx[ADS_FRAME_BYTES];
    HAL_StatusTypeDef st = xfer_frame(h, cmd, data, rx);
    if (st != HAL_OK)
        return st;
    if (resp)
        *resp = ((uint16_t)rx[0] << 8) | rx[1];
    return HAL_OK;
}

/* ---- Write a register and read-back verify ------------------------------ */
/* full = 0 → 1-word frames (before FIXED=1), full = 1 → 6-word frames     */
static HAL_StatusTypeDef write_reg_verify(ADS131_Handle *h, uint8_t addr,
                                          uint8_t value, int full)
{
    uint16_t resp;
    HAL_StatusTypeDef st;

    if (full) {
        st = send_full(h, ADS_CMD_WREG(addr), value, NULL);
        if (st != HAL_OK) return st;
        st = send_full(h, ADS_CMD_NULL, 0, &resp);
    } else {
        st = xfer_cmd(h, ADS_CMD_WREG(addr), value, NULL);
        if (st != HAL_OK) return st;
        st = xfer_cmd(h, ADS_CMD_NULL, 0, &resp);
    }
    if (st != HAL_OK)
        return st;

    /* Verify: lower 8 bits of response = register data */
    if ((resp & 0xFF) != value)
        return HAL_ERROR;

    return HAL_OK;
}

/* ---- Read a register (1-word frames) ------------------------------------ */
static HAL_StatusTypeDef read_reg(ADS131_Handle *h, uint8_t addr,
                                  uint8_t *value)
{
    uint16_t resp;

    /* Send RREG command */
    HAL_StatusTypeDef st = xfer_cmd(h, ADS_CMD_RREG(addr), 0, NULL);
    if (st != HAL_OK)
        return st;

    /* Send NULL to clock out the response: 001a_aaaa dddd_dddd */
    st = xfer_cmd(h, ADS_CMD_NULL, 0, &resp);
    if (st != HAL_OK)
        return st;

    if (value)
        *value = resp & 0xFF;
    return HAL_OK;
}

/* ---- OSR selection ---------------------------------------------------- */

/* Maps an ADS131_Sps value to the OSR[3:0] register field that produces it
 * (fDATA = fMOD / OSR, fMOD fixed at 4.096 MHz - see ADS131_Init). Returns
 * HAL_ERROR for anything not in ADS131_Sps instead of guessing. */
static HAL_StatusTypeDef osr_field_for_sps(ADS131_Sps sps, uint8_t *field)
{
    switch (sps) {
    case ADS131_SPS_1000:   *field = 0x0; break;
    case ADS131_SPS_2000:   *field = 0x1; break;
    case ADS131_SPS_4000:   *field = 0x2; break;
    case ADS131_SPS_5120:   *field = 0x3; break;
    case ADS131_SPS_5333:   *field = 0x4; break;
    case ADS131_SPS_8000:   *field = 0x5; break;
    case ADS131_SPS_10240:  *field = 0x6; break; /* reset default */
    case ADS131_SPS_10666:  *field = 0x7; break;
    case ADS131_SPS_16000:  *field = 0x8; break;
    case ADS131_SPS_20480:  *field = 0x9; break;
    case ADS131_SPS_21333:  *field = 0xA; break;
    case ADS131_SPS_32000:  *field = 0xB; break;
    case ADS131_SPS_42666:  *field = 0xC; break;
    case ADS131_SPS_64000:  *field = 0xD; break;
    case ADS131_SPS_85333:  *field = 0xE; break;
    case ADS131_SPS_128000: *field = 0xF; break;
    default:
        return HAL_ERROR;
    }
    return HAL_OK;
}

/* ================================================================== public */

HAL_StatusTypeDef ADS131_Init(ADS131_Handle *h, ADS131_Sps sps)
{
    HAL_StatusTypeDef st;
    uint16_t resp;
    uint8_t val;
    uint8_t osrField;

    st = osr_field_for_sps(sps, &osrField);
    if (st != HAL_OK)
        return st;

    /* CS idle high */
    cs_high(h);

    /* ---- Step 1: Poll for READY (0xFF04) --------------------------------- */
    /* After POR the device outputs READY = 0xFF[DD] where DD = channel count.
       All frames in READY/locked state are 1-word. Until then DOUT isn't
       driven, it reads as 0x0000 or 0xFFFF (the default level of the isolator),
       so only the whole word means that the device is ready. */
    uint32_t start = HAL_GetTick();
    for (;;) {
        st = xfer_cmd(h, ADS_CMD_NULL, 0, &resp);
        if (st != HAL_OK)
            return st;
        if (resp == 0xFF04)
            break;
        if ((HAL_GetTick() - start) > READY_TIMEOUT_MS)
            return HAL_TIMEOUT;
    }

    /* ---- Step 2: Unlock registers ---------------------------------------- */
    st = xfer_cmd(h, ADS_CMD_UNLOCK, 0, NULL);
    if (st != HAL_OK)
        return st;

    /* NULL to get ACK (expect 0x0655) */
    st = xfer_cmd(h, ADS_CMD_NULL, 0, &resp);
    if (st != HAL_OK)
        return st;
    if (resp != 0x0655)
        return HAL_ERROR;

    /* ---- Step 3: Verify SPI by reading ID register ----------------------- */
    /* After UNLOCK, frame is still 1 word (FIXED=0, 0 ADCs, no CRC) */
    st = read_reg(h, ADS_REG_ID_MSB, &val);
    if (st != HAL_OK)
        return st;
    if (val != 0x04)
        return HAL_ERROR;

    /* ---- Step 4: Set FIXED=1 in D_SYS_CFG for 6-word frames ------------- */
    /* D_SYS_CFG default = 0x3C, set bit 1 (FIXED) → 0x3E
       Special case: WREG is sent as 1-word (device is still in variable mode),
       but FIXED=1 takes effect immediately, so the verify NULL must be 6-word. */
    st = xfer_cmd(h, ADS_CMD_WREG(ADS_REG_D_SYS_CFG), 0x3E, NULL);
    if (st != HAL_OK)
        return st;
    st = send_full(h, ADS_CMD_NULL, 0, &resp);
    if (st != HAL_OK)
        return st;
    if ((resp & 0xFF) != 0x3E)
        return HAL_ERROR;

    /* From here on, the device uses fixed 6-word frames. */

    /* ---- Step 5: Configure CLK1 -------------------------------------------
     * CLK_DIV = 001 (/2): fICLK = fCLKIN/2 = 8.192 MHz (fCLKIN = 16.384 MHz
     * crystal). Reset default is CLK_DIV = 100 (/8, fICLK = 2.048 MHz). */
    st = write_reg_verify(h, ADS_REG_CLK1, 0x02, 1);
    if (st != HAL_OK)
        return st;

    /* ---- Step 6: Configure CLK2 -------------------------------------------
     * ICLK_DIV = 001 (/2): fMOD = fICLK/2 = 4.096 MHz (datasheet's typical
     * characterization point, well inside the 0.1-4.25 MHz allowed range).
     * OSR = osrField, selected above from the requested sps. */
    st = write_reg_verify(h, ADS_REG_CLK2, (uint8_t)(0x20 | osrField), 1);
    if (st != HAL_OK)
        return st;

    /* ---- Step 7: Configure per-channel gain (1×) ------------------------- */
    st = write_reg_verify(h, ADS_REG_ADC1, 0x00, 1);
    if (st != HAL_OK)
        return st;
    st = write_reg_verify(h, ADS_REG_ADC2, 0x00, 1);
    if (st != HAL_OK)
        return st;
    st = write_reg_verify(h, ADS_REG_ADC3, 0x00, 1);
    if (st != HAL_OK)
        return st;
    st = write_reg_verify(h, ADS_REG_ADC4, 0x00, 1);
    if (st != HAL_OK)
        return st;

    /* ---- Step 7b: Negative charge pump -----------------------------------
     * A_SYS_CFG = 0xE0: VNCPEN (bit 7) set, the other bits at their reset
     * values (HRM = 1, bit 5 = 1, external reference, COMP_TH = 0). Without
     * it the readings with AINxN at AVSS (GND) are 60-70 mV low and wrong
     * near zero. The pump runs only in wake-up mode with all channels enabled
     * (ADC_ENA = 0Fh, Step 8). */
    st = write_reg_verify(h, ADS_REG_A_SYS_CFG, 0xE0, 1);
    if (st != HAL_OK)
        return st;

    /* ---- Step 8: Enable all four channels ---------------------------------
     * ADC_ENA allows only 0000 or 1111, and the charge pump needs all four. */
    st = write_reg_verify(h, ADS_REG_ADC_ENA, 0x0F, 1);
    if (st != HAL_OK)
        return st;

    /* ---- Step 9: Send WAKEUP to start conversions ------------------------ */
    st = send_full(h, ADS_CMD_WAKEUP, 0, NULL);
    if (st != HAL_OK)
        return st;
    st = send_full(h, ADS_CMD_NULL, 0, NULL);
    if (st != HAL_OK)
        return st;

    /* ---- Step 10: Lock registers ----------------------------------------- */
    st = send_full(h, ADS_CMD_LOCK, 0, NULL);
    if (st != HAL_OK)
        return st;
    st = send_full(h, ADS_CMD_NULL, 0, NULL);
    if (st != HAL_OK)
        return st;

    return HAL_OK;
}

HAL_StatusTypeDef ADS131_SetSps(ADS131_Handle *h, ADS131_Sps sps)
{
    HAL_StatusTypeDef st;
    uint16_t resp;
    uint8_t osrField;

    st = osr_field_for_sps(sps, &osrField);
    if (st != HAL_OK)
        return st;

    /* Unlock, NULL to get ACK (expect 0x0655) */
    st = send_full(h, ADS_CMD_UNLOCK, 0, NULL);
    if (st != HAL_OK)
        return st;
    st = send_full(h, ADS_CMD_NULL, 0, &resp);
    if (st != HAL_OK)
        return st;
    if (resp != 0x0655)
        return HAL_ERROR;

    /* The registers are written in standby (see the "Initialization Set Up"
     * flow in the datasheet), the conversions restart cleanly at WAKEUP. The
     * datasheet's STANDBY description asks for ADC_ENA = 0 first, but that is
     * only for the current consumption. */
    st = send_full(h, ADS_CMD_STANDBY, 0, NULL);
    if (st != HAL_OK)
        return st;
    st = send_full(h, ADS_CMD_NULL, 0, NULL);
    if (st != HAL_OK)
        return st;

    /* ICLK_DIV = 001 (/2) as in ADS131_Init, the OSR of the new rate */
    st = write_reg_verify(h, ADS_REG_CLK2, (uint8_t)(0x20 | osrField), 1);
    if (st != HAL_OK)
        return st;

    st = send_full(h, ADS_CMD_WAKEUP, 0, NULL);
    if (st != HAL_OK)
        return st;
    st = send_full(h, ADS_CMD_NULL, 0, NULL);
    if (st != HAL_OK)
        return st;

    st = send_full(h, ADS_CMD_LOCK, 0, NULL);
    if (st != HAL_OK)
        return st;
    return send_full(h, ADS_CMD_NULL, 0, NULL);
}

HAL_StatusTypeDef ADS131_Reset(ADS131_Handle *h)
{
    return send_full(h, ADS_CMD_RESET, 0, NULL);
}
