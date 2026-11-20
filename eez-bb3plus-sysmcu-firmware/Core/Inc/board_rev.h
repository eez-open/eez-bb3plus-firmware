/*
 * SYSMCU board revisions, shared by the bootloader (Bootloader/) and the
 * application.
 *
 * Each revision has the EEPROM at a different I2C address, so the revision is
 * detected at startup by probing the addresses from board_revs[]:
 *
 *   R1B2  0x51 (also R1B1, it has the same EEPROM address and SYSMCU pins)
 *   R1B3  0x52
 *   R1B4  0x53
 *
 * R1B4 is only detected (reported to the host), it has the pins of R1B3. Its
 * power relays and coupling relays, behind an FXL6408, are not supported yet.
 *
 * The .ioc and the generated code (main.h, MX_GPIO_Init) are for R1B3. The R1B2
 * pin positions are in main.h (USER CODE Private defines, R1B2_*) and the R1B2
 * GPIO initialization is MX_GPIO_Init_R1B2() in main.c.
 */

#ifndef BOARD_REV_H
#define BOARD_REV_H

#include <stdint.h>

#define BOARD_REV_R1B2 0
#define BOARD_REV_R1B3 1
#define BOARD_REV_R1B4 2

// used when no EEPROM answers
#define BOARD_REV_DEFAULT BOARD_REV_R1B3

// 7-bit I2C addresses
#define BOARD_EEPROM_ADDR_R1B2 0x51
#define BOARD_EEPROM_ADDR_R1B3 0x52
#define BOARD_EEPROM_ADDR_R1B4 0x53

typedef struct {
	uint8_t revision;
	uint8_t eeprom_address;
} BoardRev;

// probed in this order, newest revision first
static const BoardRev board_revs[] = {
	{ BOARD_REV_R1B4, BOARD_EEPROM_ADDR_R1B4 },
	{ BOARD_REV_R1B3, BOARD_EEPROM_ADDR_R1B3 },
	{ BOARD_REV_R1B2, BOARD_EEPROM_ADDR_R1B2 },
};

#define BOARD_REVS_COUNT (sizeof(board_revs) / sizeof(board_revs[0]))

// the EEPROM doesn't answer during a write cycle (max 5 ms), so the addresses
// are probed in a few attempts, 1 ms apart
#define BOARD_DETECT_ATTEMPTS 10

#endif /* BOARD_REV_H */
