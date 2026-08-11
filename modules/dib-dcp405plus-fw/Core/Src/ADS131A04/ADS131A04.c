#include "ADS131A04.h"
#include <string.h>

/* ------------------------------------------------------------------ helpers */

static inline void cs_low(ADS131_Handle *h)
{
    HAL_GPIO_WritePin(h->cs_port, h->cs_pin, GPIO_PIN_RESET);
}

static inline void cs_high(ADS131_Handle *h)
{
    HAL_GPIO_WritePin(h->cs_port, h->cs_pin, GPIO_PIN_SET);
}

/* Sign-extend a 24-bit value to 32 bits */
static inline int32_t sign_extend_24(uint32_t val)
{
    if (val & 0x800000)
        return (int32_t)(val | 0xFF000000);
    return (int32_t)val;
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

/* ---- Transfer a full h->frame_bytes frame -------------------------------- */
/* Used after FIXED=1 is set (or, once enabled, in 2-channel dynamic-frame   */
/* mode) and ADCs are enabled. h->frame_bytes must already reflect whatever  */
/* frame size is in effect for the *next* frame - see ADS131_Init.          */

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
                                                   h->frame_bytes, 100);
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

/* ---- Wait for DRDY to go low -------------------------------------------- */
static HAL_StatusTypeDef wait_drdy(ADS131_Handle *h, uint32_t timeout_ms)
{
    uint32_t start = HAL_GetTick();
    while (HAL_GPIO_ReadPin(h->drdy_port, h->drdy_pin) != GPIO_PIN_RESET) {
        if ((HAL_GetTick() - start) > timeout_ms)
            return HAL_TIMEOUT;
    }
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

HAL_StatusTypeDef ADS131_Init(ADS131_Handle *h, ADS131_Sps sps, uint8_t num_channels)
{
    HAL_StatusTypeDef st;
    uint16_t resp;
    uint8_t val;
    uint8_t osrField;

    st = osr_field_for_sps(sps, &osrField);
    if (st != HAL_OK)
        return st;

    if (num_channels != 2 && num_channels != 4)
        return HAL_ERROR;

    /* Frames stay fixed-size (6 words, all 4 channel slots present) all the
     * way through Step 8 below, regardless of num_channels - this keeps the
     * SPI framing stable while ADC_ENA is being changed, avoiding the
     * F_FRAME errors the datasheet warns dynamic-frame mode can produce when
     * the enabled-channel count changes frame-to-frame. If num_channels == 2,
     * Step 8b below switches to the shorter dynamic frame only after
     * ADC_ENA already reflects the final 2-channel configuration. */
    h->num_channels = 4;
    h->frame_bytes  = ADS_FRAME_BYTES;

    /* CS idle high */
    cs_high(h);

    /* Power-up delay */
    HAL_Delay(50);

    /* ---- Step 1: Poll for READY (0xFFxx) --------------------------------- */
    /* After POR the device outputs READY = 0xFF[DD] where DD = channel count.
       All frames in READY/locked state are 1-word. */
    uint32_t start = HAL_GetTick();
    for (;;) {
        st = xfer_cmd(h, ADS_CMD_NULL, 0, &resp);
        if (st != HAL_OK)
            return st;
        if ((resp & 0xFF00) == 0xFF00)
            break;
        if ((HAL_GetTick() - start) > 100)
            return HAL_TIMEOUT;
    }

    /* Verify channel count from READY word */
    if ((resp & 0xFF) != 0x04)
        return HAL_ERROR;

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

    /* ---- Step 8: Enable channels 1-2 (2ch mode) or all four (4ch mode) --- */
    st = write_reg_verify(h, ADS_REG_ADC_ENA, num_channels == 4 ? 0x0F : 0x03, 1);
    if (st != HAL_OK)
        return st;

    /* ---- Step 8b: 2ch mode only - switch to dynamic-frame mode -----------
     * Now that ADC_ENA has settled on exactly 2 enabled channels, clear
     * D_SYS_CFG.FIXED so the chip's own dynamic frame-size logic (device
     * words = 1 status + one per enabled ADC, CRC still off) takes over,
     * shrinking every subsequent frame from 6 words/18 bytes to 3 words/9
     * bytes. Same "takes effect immediately" pattern as Step 4's FIXED=1:
     * the WREG itself still goes out in the current (6-word) frame, but the
     * verify NULL right after must already use the new 3-word frame size. */
    if (num_channels == 2) {
        st = send_full(h, ADS_CMD_WREG(ADS_REG_D_SYS_CFG), 0x3C, NULL);
        if (st != HAL_OK)
            return st;

        h->num_channels = 2;
        h->frame_bytes  = (uint16_t)((1 + num_channels) * ADS_WORD_BYTES);

        st = send_full(h, ADS_CMD_NULL, 0, &resp);
        if (st != HAL_OK)
            return st;
        if ((resp & 0xFF) != 0x3C)
            return HAL_ERROR;
    }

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
     * only for the current consumption, and in dynamic-frame mode it would
     * shrink the frame. */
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

HAL_StatusTypeDef ADS131_ReadFrame(ADS131_Handle *h, ADS131_Frame *f,
                                   uint32_t timeout_ms)
{
    /* Wait until conversion data is ready */
    HAL_StatusTypeDef st = wait_drdy(h, timeout_ms);
    if (st != HAL_OK)
        return st;

    /* Transfer a full h->frame_bytes NULL frame to clock out data */
    uint8_t rx[ADS_FRAME_BYTES];
    st = xfer_frame(h, ADS_CMD_NULL, 0, rx);
    if (st != HAL_OK)
        return st;

    ADS131_ParseFrame(h, rx, f);

    return HAL_OK;
}

void ADS131_ParseFrame(const ADS131_Handle *h, const uint8_t *rx, ADS131_Frame *f)
{
    /* Parse status (upper 16 bits of word 0) */
    f->status = ((uint16_t)rx[0] << 8) | rx[1];

    const uint8_t *w;
    uint32_t raw;

    w = &rx[ADS_WORD_BYTES * (0 + 1)];
    raw = ((uint32_t)w[0] << 16) | ((uint32_t)w[1] <<  8) | (uint32_t)w[2];
    f->ch[0] = sign_extend_24(raw);

    w = &rx[ADS_WORD_BYTES * (1 + 1)];
    raw = ((uint32_t)w[0] << 16) | ((uint32_t)w[1] <<  8) | (uint32_t)w[2];
    f->ch[1] = sign_extend_24(raw);

    if (h->num_channels == 2) {
        return;
    }

    w = &rx[ADS_WORD_BYTES * (2 + 1)];
    raw = ((uint32_t)w[0] << 16) | ((uint32_t)w[1] <<  8) | (uint32_t)w[2];
    f->ch[2] = sign_extend_24(raw);

    w = &rx[ADS_WORD_BYTES * (3 + 1)];
    raw = ((uint32_t)w[0] << 16) | ((uint32_t)w[1] <<  8) | (uint32_t)w[2];
    f->ch[3] = sign_extend_24(raw);
}

HAL_StatusTypeDef ADS131_StartFrame(ADS131_Handle *h, uint8_t *txZero, uint8_t *rxBuf)
{
    cs_low(h);
    HAL_StatusTypeDef st = HAL_SPI_TransmitReceive(h->hspi, txZero, rxBuf, h->frame_bytes, 10);
	cs_high(h);
    return st;
}

HAL_StatusTypeDef ADS131_StartFrameDMA(ADS131_Handle *h, uint8_t *txZero, uint8_t *rxBuf)
{
    cs_low(h);

    HAL_StatusTypeDef st = HAL_SPI_TransmitReceive_DMA(h->hspi, txZero, rxBuf, h->frame_bytes);
    if (st != HAL_OK)
        cs_high(h);

    return st;
}

void ADS131_EndFrameDMA(ADS131_Handle *h)
{
    cs_high(h);
}
