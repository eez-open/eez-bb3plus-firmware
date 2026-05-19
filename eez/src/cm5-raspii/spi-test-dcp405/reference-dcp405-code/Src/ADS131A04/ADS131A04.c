#include "ADS131A04.h"
#include <string.h>

/* ------------------------------------------------------------------ helpers */

static void cs_low(ADS131_Handle *h)
{
    HAL_GPIO_WritePin(h->cs_port, h->cs_pin, GPIO_PIN_RESET);
}

static void cs_high(ADS131_Handle *h)
{
    HAL_GPIO_WritePin(h->cs_port, h->cs_pin, GPIO_PIN_SET);
}

/* Sign-extend a 24-bit value to 32 bits */
static int32_t sign_extend_24(uint32_t val)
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

/* ---- Transfer a full 6-word frame (18 bytes) ---------------------------- */
/* Used after FIXED=1 is set and ADCs are enabled.                           */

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

/* ================================================================== public */

HAL_StatusTypeDef ADS131_Init(ADS131_Handle *h)
{
    HAL_StatusTypeDef st;
    uint16_t resp;
    uint8_t val;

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

    /* ---- Step 5: Configure CLK1 ------------------------------------------ */
    st = write_reg_verify(h, ADS_REG_CLK1, 0x08, 1);
    if (st != HAL_OK)
        return st;

    /* ---- Step 6: Configure CLK2 ------------------------------------------ */
    st = write_reg_verify(h, ADS_REG_CLK2, 0x86, 1);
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

    /* ---- Step 8: Enable all four ADC channels ---------------------------- */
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

HAL_StatusTypeDef ADS131_ReadFrame(ADS131_Handle *h, ADS131_Frame *f,
                                   uint32_t timeout_ms)
{
    /* Wait until conversion data is ready */
    HAL_StatusTypeDef st = wait_drdy(h, timeout_ms);
    if (st != HAL_OK)
        return st;

    /* Transfer a full 6-word NULL frame to clock out data */
    uint8_t rx[ADS_FRAME_BYTES];
    st = xfer_frame(h, ADS_CMD_NULL, 0, rx);
    if (st != HAL_OK)
        return st;

    /* Parse status (upper 16 bits of word 0) */
    f->status = ((uint16_t)rx[0] << 8) | rx[1];

    /* Parse 4 channel words (words 1..4) */
    for (int i = 0; i < ADS_NUM_CH; i++) {
        const uint8_t *w = &rx[ADS_WORD_BYTES * (i + 1)];
        uint32_t raw = ((uint32_t)w[0] << 16) |
                       ((uint32_t)w[1] <<  8) |
                        (uint32_t)w[2];
        f->ch[i] = sign_extend_24(raw);
    }

    return HAL_OK;
}
