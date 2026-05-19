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

/* ---------- Frame geometry ------------------------------------------------ */
/* 1 command/status word + 4 data words + 1 CRC word = 6 words × 3 bytes */
#define ADS_FRAME_WORDS      6
#define ADS_WORD_BYTES       3
#define ADS_FRAME_BYTES      (ADS_FRAME_WORDS * ADS_WORD_BYTES)

/* Number of ADC channels */
#define ADS_NUM_CH           4

/* ---------- Types --------------------------------------------------------- */

typedef struct {
    SPI_HandleTypeDef *hspi;
    GPIO_TypeDef      *cs_port;
    uint16_t           cs_pin;
    GPIO_TypeDef      *drdy_port;
    uint16_t           drdy_pin;
} ADS131_Handle;

typedef struct {
    uint16_t  status;          /* 16-bit response word (upper bits of 24-bit word) */
    int32_t   ch[ADS_NUM_CH]; /* 24-bit signed data, sign-extended to 32 bits      */
} ADS131_Frame;

/* ---------- API ----------------------------------------------------------- */

HAL_StatusTypeDef ADS131_Init(ADS131_Handle *h);
HAL_StatusTypeDef ADS131_ReadFrame(ADS131_Handle *h, ADS131_Frame *f, uint32_t timeout_ms);

#endif /* ADS131A04_H */
