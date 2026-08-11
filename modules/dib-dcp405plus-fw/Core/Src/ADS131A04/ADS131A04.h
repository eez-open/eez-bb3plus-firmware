#ifndef ADS131A04_H
#define ADS131A04_H

#include "main.h"

/* ---------- ADS131A04 register map ---------------------------------------- */
#define ADS_REG_ID_MSB      0x00
#define ADS_REG_ID_LSB      0x01
#define ADS_REG_STAT_1      0x02
#define ADS_REG_STAT_P      0x03
#define ADS_REG_STAT_N      0x04
#define ADS_REG_STAT_S      0x05
#define ADS_REG_ERROR_CNT   0x06
#define ADS_REG_STAT_M2     0x07
#define ADS_REG_A_SYS_CFG   0x0B
#define ADS_REG_D_SYS_CFG   0x0C
#define ADS_REG_CLK1        0x0D
#define ADS_REG_CLK2        0x0E
#define ADS_REG_ADC_ENA     0x0F
#define ADS_REG_ADC1        0x11
#define ADS_REG_ADC2        0x12
#define ADS_REG_ADC3        0x13
#define ADS_REG_ADC4        0x14

/* ---------- SPI commands -------------------------------------------------- */
#define ADS_CMD_NULL         0x0000
#define ADS_CMD_RESET        0x0011
#define ADS_CMD_STANDBY      0x0022
#define ADS_CMD_WAKEUP       0x0033
#define ADS_CMD_LOCK         0x0555
#define ADS_CMD_UNLOCK       0x0655

/* Command builders */
#define ADS_CMD_RREG(addr)   (0x2000 | (((uint16_t)(addr) & 0x3F) << 8))
#define ADS_CMD_WREG(addr)   (0x4000 | (((uint16_t)(addr) & 0x3F) << 8))

/* Number of ADC channels */
#define ADS_NUM_CH           4

/* ---------- Frame geometry ------------------------------------------------ */
/* 1 command/status word + 4 data words + 1 CRC word = 6 words × 3 bytes */
#define ADS_FRAME_WORDS      6
#define ADS_WORD_BYTES       3
#define ADS_FRAME_BYTES      (ADS_FRAME_WORDS * ADS_WORD_BYTES)

/* ---------- Types --------------------------------------------------------- */

typedef struct {
    SPI_HandleTypeDef *hspi;
    GPIO_TypeDef      *cs_port;
    uint16_t           cs_pin;
    GPIO_TypeDef      *drdy_port;
    uint16_t           drdy_pin;

    /* Set by ADS131_Init() from its num_channels argument. num_channels is
     * how many ADC channels are enabled (2 or 4); frame_bytes is the actual
     * wire frame size that results (see ADS131_Init) and is what
     * ADS131_StartFrame/ADS131_StartFrameDMA/ADS131_ReadFrame transfer per
     * frame - callers just need txZero/rxBuf buffers of at least
     * ADS_FRAME_BYTES (the 4-channel size, the largest possible). */
    uint8_t            num_channels;
    uint16_t           frame_bytes;
} ADS131_Handle;

typedef struct {
    uint16_t  status;          /* 16-bit response word (upper bits of 24-bit word) */
    int32_t   ch[ADS_NUM_CH]; /* 24-bit signed data, sign-extended to 32 bits;     */
                              /* entries beyond h->num_channels read back as 0    */
} ADS131_Frame;

/* All fDATA values reachable with CLK_DIV and ICLK_DIV fixed at /2 each
 * (fMOD = fCLKIN/4 = 4.096 MHz, assuming the standard 16.384 MHz crystal -
 * the datasheet's own characterization point, proven stable on this board),
 * varying only OSR. Values are the exact fMOD/OSR result, floored to a
 * whole SPS where it doesn't divide evenly (5333, 10666, 21333, 42666,
 * 85333 are really .333.../.333.../.333.../.666.../.333... SPS). */
typedef enum {
    ADS131_SPS_1000   = 1000,
    ADS131_SPS_2000   = 2000,
    ADS131_SPS_4000   = 4000,
    ADS131_SPS_5120   = 5120,
    ADS131_SPS_5333   = 5333,
    ADS131_SPS_8000   = 8000,
    ADS131_SPS_10240  = 10240,
    ADS131_SPS_10666  = 10666,
    ADS131_SPS_16000  = 16000,
    ADS131_SPS_20480  = 20480,
    ADS131_SPS_21333  = 21333,
    ADS131_SPS_32000  = 32000,
    ADS131_SPS_42666  = 42666,
    ADS131_SPS_64000  = 64000,
    ADS131_SPS_85333  = 85333,
    ADS131_SPS_128000 = 128000, /* fastest the chip supports */
} ADS131_Sps;

/* ---------- API ----------------------------------------------------------- */

/* Brings the ADC up and configures it for the given output data rate (see
 * ADS131_Sps) and channel count. num_channels must be 4 (all channels,
 * fixed 6-word/18-byte frames) or 2 (channels 1-2 only, using the chip's
 * dynamic-frame mode to shrink the frame to 3 words/9 bytes - see
 * "Fixed versus Dynamic-Frame Mode" in the ADS131A04 datasheet). Returns
 * HAL_ERROR without touching the device if sps isn't one of the
 * ADS131_Sps values or num_channels isn't 2 or 4. h->num_channels and
 * h->frame_bytes are set on success and stay fixed until the next
 * ADS131_Init() call. */
HAL_StatusTypeDef ADS131_Init(ADS131_Handle *h, ADS131_Sps sps, uint8_t num_channels);

/* Changes the output data rate of the ADC brought up by ADS131_Init(), in
 * h->frame_bytes frames: UNLOCK, STANDBY (the conversions stop, ADC_ENA is
 * left as it is so the frame size doesn't change), CLK2 with the OSR of the
 * new rate, WAKEUP (the conversions start at the new rate) and LOCK. The
 * digital filter settles in the first conversions after WAKEUP (see
 * ADS131_SETTLE_FRAMES). Returns HAL_ERROR without touching the device if
 * sps isn't one of the ADS131_Sps values, or if the device doesn't confirm
 * UNLOCK or the CLK2 value (its state is not known then, ADS131_Reset() and
 * ADS131_Init() bring it up again). */
HAL_StatusTypeDef ADS131_SetSps(ADS131_Handle *h, ADS131_Sps sps);

/* The frames with the conversions of the not yet settled digital filter after
 * WAKEUP (sinc3: the third conversion is the first settled one). */
#define ADS131_SETTLE_FRAMES 2

/* Sends the RESET command in a h->frame_bytes frame: the device resets to its
 * power-up state (up to 4.5 ms), ADS131_Init() configures it again. */
HAL_StatusTypeDef ADS131_Reset(ADS131_Handle *h);

HAL_StatusTypeDef ADS131_ReadFrame(ADS131_Handle *h, ADS131_Frame *f, uint32_t timeout_ms);

/* Parse a raw h->frame_bytes NULL-command response into a frame. */
void ADS131_ParseFrame(const ADS131_Handle *h, const uint8_t *rx, ADS131_Frame *f);

HAL_StatusTypeDef ADS131_StartFrame(ADS131_Handle *h, uint8_t *txZero, uint8_t *rxBuf);

/* Non-blocking counterparts to ADS131_ReadFrame, used to read a frame as soon
 * as DRDY falls without waiting for it: ADS131_StartFrameDMA pulls CS low and
 * starts a DMA transfer of a NULL-command frame (txZero must be ADS_FRAME_BYTES
 * of zeros, rxBuf must be an ADS_FRAME_BYTES buffer that stays valid until the
 * transfer completes); ADS131_EndFrameDMA raises CS again once the caller's
 * SPI DMA-complete callback fires. Parse rxBuf with ADS131_ParseFrame once
 * ADS131_EndFrameDMA has been called. */
HAL_StatusTypeDef ADS131_StartFrameDMA(ADS131_Handle *h, uint8_t *txZero, uint8_t *rxBuf);
void ADS131_EndFrameDMA(ADS131_Handle *h);

#endif /* ADS131A04_H */
