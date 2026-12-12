/*
 * Firmware update: receives a new application image over SPI into the staging
 * area. See sysmcu_protocol.h for the protocol and fw_layout.h for the flash
 * layout. The image is installed by the bootloader after reset.
 */

#include "main.h"

#include <stdbool.h>
#include <string.h>

#include "fw_layout.h"
#include "fw_update.h"

#define STAGING_PAGES (FW_APP_MAX_SIZE / FW_FLASH_PAGE_SIZE)

#define APPLY_RESET_DELAY_MS 100

static_assert(STAGING_PAGES <= 16, "erased_pages bitmap too small");
static_assert(FW_STAGING_ADDR + FW_APP_MAX_SIZE == FW_STAGING_HDR_ADDR, "staging area overlaps header page");

typedef enum {
	FW_STATE_IDLE,
	FW_STATE_RECEIVING,
	FW_STATE_VERIFIED
} FW_State;

static FW_State state = FW_STATE_IDLE;
static uint32_t image_size;
static uint16_t erased_pages; // staging pages erased since BEGIN

static bool reset_pending;
static uint32_t reset_tick;

static bool erase_page(uint32_t address) {
	FLASH_EraseInitTypeDef erase = {
		.TypeErase = FLASH_TYPEERASE_PAGES,
		.Banks = FLASH_BANK_1,
		.Page = FW_PAGE_INDEX(address),
		.NbPages = 1
	};
	uint32_t page_error;

	HAL_FLASH_Unlock();
	HAL_StatusTypeDef res = HAL_FLASHEx_Erase(&erase, &page_error);
	HAL_FLASH_Lock();

	return res == HAL_OK;
}

static bool program_double_word(uint32_t address, uint64_t value) {
	HAL_FLASH_Unlock();
	HAL_StatusTypeDef res = HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, address, value);
	HAL_FLASH_Lock();

	return res == HAL_OK;
}

static uint32_t cmd_begin(uint32_t size) {
	if (size == 0 || size > FW_APP_MAX_SIZE) {
		return SYSMCU_FW_STATUS_ERR_PARAM;
	}

	state = FW_STATE_IDLE;

	// invalidate previously staged image
	if (!erase_page(FW_STAGING_HDR_ADDR)) {
		return SYSMCU_FW_STATUS_ERR_FLASH;
	}

	image_size = size;
	erased_pages = 0;
	state = FW_STATE_RECEIVING;

	return SYSMCU_FW_STATUS_OK;
}

static uint32_t cmd_data(uint32_t offset, uint32_t length, const uint8_t *data) {
	if (state != FW_STATE_RECEIVING) {
		return SYSMCU_FW_STATUS_ERR_STATE;
	}

	if (length == 0 || length > SYSMCU_FW_PAYLOAD_SIZE ||
		offset % 8 != 0 || offset >= image_size || length > image_size - offset ||
		(length % 8 != 0 && offset + length != image_size)) {
		return SYSMCU_FW_STATUS_ERR_PARAM;
	}

	uint32_t first_page = offset / FW_FLASH_PAGE_SIZE;
	uint32_t last_page = (offset + length - 1) / FW_FLASH_PAGE_SIZE;
	for (uint32_t page = first_page; page <= last_page; page++) {
		if ((erased_pages & (1 << page)) == 0) {
			if (!erase_page(FW_STAGING_ADDR + page * FW_FLASH_PAGE_SIZE)) {
				return SYSMCU_FW_STATUS_ERR_FLASH;
			}
			erased_pages |= 1 << page;
		}
	}

	for (uint32_t i = 0; i < length; i += 8) {
		// last chunk is padded with 0xFF up to the double-word
		uint8_t buffer[8];
		memset(buffer, 0xFF, sizeof(buffer));
		memcpy(buffer, data + i, length - i < 8 ? length - i : 8);

		uint64_t value;
		memcpy(&value, buffer, sizeof(value));

		uint32_t address = FW_STAGING_ADDR + offset + i;
		uint64_t current = *(volatile const uint64_t *)address;

		if (current == value) {
			continue; // already written (resent chunk)
		}

		if (current != UINT64_MAX) {
			return SYSMCU_FW_STATUS_ERR_FLASH;
		}

		if (!program_double_word(address, value)) {
			return SYSMCU_FW_STATUS_ERR_FLASH;
		}
	}

	return SYSMCU_FW_STATUS_OK;
}

static uint32_t cmd_end(uint32_t crc32) {
	if (state != FW_STATE_RECEIVING) {
		return SYSMCU_FW_STATUS_ERR_STATE;
	}

	if (fw_crc32((const uint8_t *)FW_STAGING_ADDR, image_size) != crc32) {
		return SYSMCU_FW_STATUS_ERR_CRC;
	}

	FW_Header header = {
		.magic = FW_HEADER_MAGIC,
		.size = image_size,
		.crc32 = crc32,
		.magic_inv = ~FW_HEADER_MAGIC
	};
	uint64_t value[2];
	memcpy(value, &header, sizeof(header));

	if (!program_double_word(FW_STAGING_HDR_ADDR, value[0]) ||
		!program_double_word(FW_STAGING_HDR_ADDR + 8, value[1])) {
		return SYSMCU_FW_STATUS_ERR_FLASH;
	}

	state = FW_STATE_VERIFIED;

	return SYSMCU_FW_STATUS_OK;
}

static uint32_t cmd_apply(void) {
	if (state != FW_STATE_VERIFIED) {
		return SYSMCU_FW_STATUS_ERR_STATE;
	}

	// delay the reset, so the master can clock out this reply
	reset_pending = true;
	reset_tick = HAL_GetTick();

	return SYSMCU_FW_STATUS_OK;
}

void fw_update_handle(const SYSMCU_FwData *cmd, SYSMCU_FwReply *reply) {
	uint32_t status;

	switch (cmd->cmd) {
	case SYSMCU_FW_CMD_STATUS:
		status = SYSMCU_FW_STATUS_OK;
		break;
	case SYSMCU_FW_CMD_BEGIN:
		status = cmd_begin(cmd->param);
		break;
	case SYSMCU_FW_CMD_DATA:
		status = cmd_data(cmd->offset, cmd->param, cmd->data);
		break;
	case SYSMCU_FW_CMD_END:
		status = cmd_end(cmd->param);
		break;
	case SYSMCU_FW_CMD_APPLY:
		status = cmd_apply();
		break;
	default:
		status = SYSMCU_FW_STATUS_ERR_CMD;
		break;
	}

	reply->tag = SYSMCU_FW_REPLY_TAG;
	reply->cmd = cmd->cmd;
	reply->offset = cmd->offset;
	reply->status = status;
}

void fw_update_tick(void) {
	if (reset_pending && HAL_GetTick() - reset_tick >= APPLY_RESET_DELAY_MS) {
		// NVIC_SystemReset();
	}
}
