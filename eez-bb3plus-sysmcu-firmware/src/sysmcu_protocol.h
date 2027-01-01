/*
 * SPI protocol between the master (CM5) and SYSMCU (SPI slave).
 *
 * Every transfer is exactly SYSMCU_FRAME_SIZE bytes followed by one CRC8 byte
 * (poly 0x07, init 0x00, checked by the SPI1 hardware CRC unit). The master
 * may start a transfer only while SYSMCU_IRQ is low (slave armed).
 *
 * The slave prepares its TX frame before the master clocks the transfer, so
 * the reply to frame N is received by the master during frame N+1.
 *
 * Frame types (by tag):
 *
 *   SYSMCU_TAG          regular data frame (SYSMCU_Data), both directions.
 *   SYSMCU_FW_TAG       firmware update command, master -> slave (SYSMCU_FwData).
 *   SYSMCU_FW_REPLY_TAG reply to the previous firmware command, slave -> master
 *                       (SYSMCU_FwReply). Uses a different tag than the command,
 *                       so a master that echoes received frames back can never
 *                       issue a firmware command by accident.
 *
 * Firmware update sequence (image = application .bin, max FW_APP_MAX_SIZE):
 *
 *   1. BEGIN  param = image size. Invalidates any previously staged image.
 *   2. DATA   offset = byte offset in image (multiple of 8),
 *             param  = payload length (1..512, multiple of 8 except for the
 *             last chunk). Chunks can be resent; an identical chunk is accepted
 *             again, a different one for already written flash is an error.
 *   3. END    param = CRC32 (zlib) of the whole image. On success the staged
 *             image is marked valid.
 *   4. APPLY  SYSMCU resets ~100 ms later; the bootloader installs the image.
 *
 *   STATUS    no-op, used to clock out the reply to the last command.
 *
 * A reply echoes cmd and offset of the command it answers. Flash erase takes
 * up to ~40 ms per 2 KB page, during which SYSMCU_IRQ stays high.
 */

#ifndef SYSMCU_PROTOCOL_H
#define SYSMCU_PROTOCOL_H

#include <stdint.h>
#include <stddef.h>
#include <assert.h>

#define SYSMCU_FRAME_SIZE   528

#define SYSMCU_TAG          0xA2EF1780
#define SYSMCU_FW_TAG       0xA2EF1781
#define SYSMCU_FW_REPLY_TAG 0xA2EF1782

#define SYSMCU_ACTION_DIB1_RESET_HIGH  (1 << 1)
#define SYSMCU_ACTION_DIB1_RESET_LOW   (1 << 2)
#define SYSMCU_ACTION_DIB1_BOOT0_HIGH  (1 << 3)
#define SYSMCU_ACTION_DIB1_BOOT0_LOW   (1 << 4)
#define SYSMCU_ACTION_DIB2_RESET_HIGH  (1 << 5)
#define SYSMCU_ACTION_DIB2_RESET_LOW   (1 << 6)
#define SYSMCU_ACTION_DIB2_BOOT0_HIGH  (1 << 7)
#define SYSMCU_ACTION_DIB2_BOOT0_LOW   (1 << 8)
#define SYSMCU_ACTION_DIB3_RESET_HIGH  (1 << 9)
#define SYSMCU_ACTION_DIB3_RESET_LOW   (1 << 10)
#define SYSMCU_ACTION_DIB3_BOOT0_HIGH  (1 << 11)
#define SYSMCU_ACTION_DIB3_BOOT0_LOW   (1 << 12)
#define SYSMCU_ACTION_DIB4_RESET_HIGH  (1 << 13)
#define SYSMCU_ACTION_DIB4_RESET_LOW   (1 << 14)
#define SYSMCU_ACTION_DIB4_BOOT0_HIGH  (1 << 15)
#define SYSMCU_ACTION_DIB4_BOOT0_LOW   (1 << 16)
#define SYSMCU_ACTION_DIB5_RESET_HIGH  (1 << 17)
#define SYSMCU_ACTION_DIB5_RESET_LOW   (1 << 18)
#define SYSMCU_ACTION_DIB5_BOOT0_HIGH  (1 << 19)
#define SYSMCU_ACTION_DIB5_BOOT0_LOW   (1 << 20)

// SYSMCU_Data buzzer_pattern, BUZZER_PATTERN_SIZE of buzzer.h
#define SYSMCU_BUZZER_PATTERN_SIZE 8

// The data frame. SYSMCU_FRAME_SIZE bytes are transferred: the bytes after
// SYSMCU_Data are zeros.
typedef struct {
	uint32_t tag; // SYSMCU_TAG

	// output
	int32_t encoder_value_delta; // detents turned since the previous frame
	uint32_t encoder_sw;

	uint32_t action;

	// output: bit per slot (bit 0 is DIB1), set if the slot has no module.
	// Detected once, when SYSMCU starts.
	uint32_t dib_empty_slots;
	// input: the coupling relays to switch to (COUPLING_RELAY_* of
	// coupling_relays.h), in every frame. SYSMCU switches through "all off"
	// with a dead time and refuses a forbidden combination.
	uint32_t coupling_relays_request;
	// output: the coupling relays switched now
	uint32_t coupling_relays;
	// output: SYSMCU_COUPLING_STATUS_*
	uint32_t coupling_status;
	// input: SYSMCU_FAN_REQUEST_SET | the fan level in percent (0..100), in
	// every frame. Without SYSMCU_FAN_REQUEST_SET SYSMCU keeps its own level:
	// 10 % after power up, 50 % when no request came for 3 s.
	uint32_t fan_request;
	// output: SYSMCU_STATUS_*
	uint32_t status;
	// output: the level the fan is driven at, percent
	uint32_t fan_level;
	// output: the fan speed in RPM, 0 when the fan doesn't turn
	uint32_t fan_rpm;
	// output: the temperature of SYSMCU (the mainboard) in 0.01 degrees
	// Celsius, if SYSMCU_STATUS_TEMPERATURE_VALID
	int32_t temperature;
	// output: the version of the SYSMCU firmware, (major << 8) | minor
	uint32_t firmware_version;
	// output: SYSMCU_BOARD_REVISION_*
	uint32_t board_revision;
	// input: SYSMCU_HOST_*, in every frame
	uint32_t host_flags;
	// output: how many times the modules were reset because the host was lost
	// (SYSMCU_HOST_WATCHDOG), since power up
	uint32_t host_lost_count;
	// input: SYSMCU_BACKLIGHT_ON | the brightness of the display in percent
	// (0..100), in every frame. Off without SYSMCU_BACKLIGHT_ON, not changed
	// with SYSMCU_BACKLIGHT_KEEP. SYSMCU maps the brightness to the PWM range
	// it allows (backlight.h).
	uint32_t backlight;
	// input: the buzzer (buzzer.h), in every frame. SYSMCU plays buzzer_pattern
	// when buzzer_seq differs from the one of the previous data frame: BB3+
	// changes it for each sound.
	uint32_t buzzer_seq;
	// input: durations in ms, alternately on and off, starting with on; a 0
	// ends a shorter pattern
	uint16_t buzzer_pattern[SYSMCU_BUZZER_PATTERN_SIZE];
} SYSMCU_Data;

// SYSMCU_Data board_revision
#define SYSMCU_BOARD_REVISION_UNKNOWN 0 // no EEPROM answers
#define SYSMCU_BOARD_REVISION_R1B2    2
#define SYSMCU_BOARD_REVISION_R1B3    3
#define SYSMCU_BOARD_REVISION_R1B4    4

// SYSMCU_Data host_flags, see supervisor.h
// the modules must be reset when the frames stop
#define SYSMCU_HOST_WATCHDOG  (1 << 0)
// the host is powering off the CM5, the power can be cut when it is off
#define SYSMCU_HOST_POWER_OFF (1 << 1)
// the AC power of the modules on (ac_power.h); off without it, and when SYSMCU
// resets the modules because the host is lost
#define SYSMCU_HOST_AC_POWER  (1 << 2)

// SYSMCU_Data backlight
#define SYSMCU_BACKLIGHT_ON         (1UL << 31)
#define SYSMCU_BACKLIGHT_KEEP       (1UL << 30) // the other bits are ignored
#define SYSMCU_BACKLIGHT_BRIGHTNESS 0xFFUL // mask of the brightness

// SYSMCU_Data fan_request
#define SYSMCU_FAN_REQUEST_SET   (1UL << 31)
#define SYSMCU_FAN_REQUEST_LEVEL 0xFFUL // mask of the level

// SYSMCU_Data status
#define SYSMCU_STATUS_TEMPERATURE_VALID (1 << 0) // temperature is measured
#define SYSMCU_STATUS_FAN_CONTROLLER    (1 << 1) // the fan controller answers
#define SYSMCU_STATUS_FAN_STALL         (1 << 2) // the fan doesn't turn while it is driven (level > 0)
#define SYSMCU_STATUS_POWER_OFF         (1 << 3) // power off requested: the host must power off the CM5
#define SYSMCU_STATUS_AC_POWER          (1 << 4) // the AC power of the modules is on (switched on, not switching)
#define SYSMCU_STATUS_AC_POWER_BUSY     (1 << 5) // the AC power of the modules is switching on or off

// SYSMCU_Data coupling_status
#define SYSMCU_COUPLING_STATUS_SUPPORTED   (1 << 0) // the board can switch the coupling relays
#define SYSMCU_COUPLING_STATUS_BUSY        (1 << 1) // switching
#define SYSMCU_COUPLING_STATUS_REFUSED     (1 << 2) // the requested combination is forbidden
#define SYSMCU_COUPLING_STATUS_K3C_SWAPPED (1 << 3) // r1B4 with the swapped K3C contacts (COUPLING_BOARD_K3C_SWAPPED)
#define SYSMCU_COUPLING_STATUS_DIB_FAULT   (1 << 4) // ~DIB_FAULT is low

#define SYSMCU_FW_CMD_STATUS 0
#define SYSMCU_FW_CMD_BEGIN  1
#define SYSMCU_FW_CMD_DATA   2
#define SYSMCU_FW_CMD_END    3
#define SYSMCU_FW_CMD_APPLY  4

#define SYSMCU_FW_PAYLOAD_SIZE 512

typedef struct {
	uint32_t tag;    // SYSMCU_FW_TAG
	uint32_t cmd;    // SYSMCU_FW_CMD_*
	uint32_t offset; // DATA: byte offset in image
	uint32_t param;  // BEGIN: image size, DATA: payload length, END: image CRC32
	uint8_t data[SYSMCU_FW_PAYLOAD_SIZE];
} SYSMCU_FwData;

#define SYSMCU_FW_STATUS_OK        0
#define SYSMCU_FW_STATUS_ERR_CMD   1 // unknown command
#define SYSMCU_FW_STATUS_ERR_STATE 2 // command not valid in current state (e.g. DATA before BEGIN)
#define SYSMCU_FW_STATUS_ERR_PARAM 3 // bad size, offset or length
#define SYSMCU_FW_STATUS_ERR_FLASH 4 // flash erase/program failed or chunk conflicts with written data
#define SYSMCU_FW_STATUS_ERR_CRC   5 // image CRC32 mismatch

typedef struct {
	uint32_t tag;    // SYSMCU_FW_REPLY_TAG
	uint32_t cmd;    // echo of the answered command
	uint32_t offset; // echo of the answered command's offset
	uint32_t status; // SYSMCU_FW_STATUS_*
} SYSMCU_FwReply;

typedef union {
	SYSMCU_Data data;
	SYSMCU_FwData fw;
	SYSMCU_FwReply fw_reply;
	uint8_t raw[SYSMCU_FRAME_SIZE];
} SYSMCU_Frame;

static_assert(sizeof(SYSMCU_Data) <= SYSMCU_FRAME_SIZE, "SYSMCU data frame too large");
static_assert(offsetof(SYSMCU_Data, dib_empty_slots) == 16, "Unexpected SYSMCU packet layout");
static_assert(offsetof(SYSMCU_Data, coupling_status) == 28, "Unexpected SYSMCU packet layout");
static_assert(offsetof(SYSMCU_Data, temperature) == 48, "Unexpected SYSMCU packet layout");
static_assert(offsetof(SYSMCU_Data, host_flags) == 60, "Unexpected SYSMCU packet layout");
static_assert(offsetof(SYSMCU_Data, buzzer_seq) == 72, "Unexpected SYSMCU packet layout");
static_assert(sizeof(SYSMCU_FwData) == SYSMCU_FRAME_SIZE, "SYSMCU firmware packet layout changed");
static_assert(sizeof(SYSMCU_Frame) == SYSMCU_FRAME_SIZE, "SYSMCU frame size changed");

#endif /* SYSMCU_PROTOCOL_H */
