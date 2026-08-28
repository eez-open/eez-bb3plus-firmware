/*
 * SYSMCU bootloader (2 KB at 0x08000000).
 *
 * 1. Drives SOFT_PWR (PB12) high, so the system stays powered.
 * 2. If the staging area holds a valid image (see fw_layout.h), copies it to
 *    the application area, verifies it, erases the staging header and plays
 *    a 2 s beep.
 * 3. Jumps to the application at FW_APP_ADDR.
 *
 * Runs from the reset clock (HSI16), uses no interrupts, no HAL and no global
 * variables (enforced by the linker script), only the stack.
 */

#include "stm32g0xx.h"
#include "fw_layout.h"

#define SOFT_PWR_PORT GPIOB
#define SOFT_PWR_PIN  12

#define FLASH_SR_ERRORS (FLASH_SR_OPERR | FLASH_SR_PROGERR | FLASH_SR_WRPERR | FLASH_SR_PGAERR | \
	FLASH_SR_SIZERR | FLASH_SR_PGSERR | FLASH_SR_MISERR | FLASH_SR_FASTERR | FLASH_SR_RDERR | FLASH_SR_OPTVERR)

#define SPKR_OUT_PORT GPIOA
#define SPKR_OUT_PIN  4

#define COPY_ATTEMPTS 3

#define INSTALLED_BEEP_MS 2000

#define HSI_FREQ 16000000UL

extern uint32_t _estack;

void Reset_Handler(void);
void NMI_Handler(void);
void Default_Handler(void);

__attribute__((section(".isr_vector"), used))
static void (* const vectors[16])(void) = {
	(void (*)(void))&_estack,
	Reset_Handler,
	NMI_Handler,
	Default_Handler, // HardFault
	0, 0, 0, 0, 0, 0, 0,
	Default_Handler, // SVC
	0, 0,
	Default_Handler, // PendSV
	Default_Handler  // SysTick
};

static void soft_pwr_on(void) {
	RCC->IOPENR |= RCC_IOPENR_GPIOBEN;
	(void)RCC->IOPENR;

	// set output level before switching the pin to push-pull output
	SOFT_PWR_PORT->BSRR = 1UL << SOFT_PWR_PIN;
	SOFT_PWR_PORT->MODER = (SOFT_PWR_PORT->MODER & ~(3UL << (SOFT_PWR_PIN * 2))) | (1UL << (SOFT_PWR_PIN * 2));
}

// busy wait using SysTick in polling mode (no interrupt), CPU runs from HSI16
static void delay_ms(uint32_t ms) {
	SysTick->LOAD = HSI_FREQ / 1000 - 1;
	SysTick->VAL = 0;
	SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;

	while (ms--) {
		while ((SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) == 0) {
		}
	}

	SysTick->CTRL = 0;
}

static void beep(uint32_t ms) {
	RCC->IOPENR |= RCC_IOPENR_GPIOAEN;
	(void)RCC->IOPENR;

	SPKR_OUT_PORT->BSRR = 1UL << SPKR_OUT_PIN;
	SPKR_OUT_PORT->MODER = (SPKR_OUT_PORT->MODER & ~(3UL << (SPKR_OUT_PIN * 2))) | (1UL << (SPKR_OUT_PIN * 2));

	delay_ms(ms);

	SPKR_OUT_PORT->BRR = 1UL << SPKR_OUT_PIN;
}

static void flash_wait(void) {
	while (FLASH->SR & (FLASH_SR_BSY1 | FLASH_SR_CFGBSY)) {
	}
}

static void flash_unlock(void) {
	if (FLASH->CR & FLASH_CR_LOCK) {
		FLASH->KEYR = 0x45670123UL;
		FLASH->KEYR = 0xCDEF89ABUL;
	}
}

static void flash_lock(void) {
	FLASH->CR |= FLASH_CR_LOCK;
}

static int flash_erase_page(uint32_t address) {
	flash_wait();
	FLASH->SR = FLASH_SR_ERRORS | FLASH_SR_EOP;

	FLASH->CR = (FLASH->CR & ~FLASH_CR_PNB) | (FW_PAGE_INDEX(address) << FLASH_CR_PNB_Pos) | FLASH_CR_PER;
	FLASH->CR |= FLASH_CR_STRT;
	flash_wait();
	FLASH->CR &= ~(FLASH_CR_PER | FLASH_CR_PNB);

	return (FLASH->SR & FLASH_SR_ERRORS) == 0;
}

static int flash_program_double_word(uint32_t address, uint32_t lo, uint32_t hi) {
	flash_wait();
	FLASH->SR = FLASH_SR_ERRORS | FLASH_SR_EOP;

	FLASH->CR |= FLASH_CR_PG;
	*(volatile uint32_t *)address = lo;
	__ISB();
	*(volatile uint32_t *)(address + 4) = hi;
	flash_wait();
	FLASH->CR &= ~FLASH_CR_PG;

	return (FLASH->SR & FLASH_SR_ERRORS) == 0;
}

static int copy_staging_to_app(uint32_t size) {
	for (uint32_t offset = 0; offset < size; offset += FW_FLASH_PAGE_SIZE) {
		if (!flash_erase_page(FW_APP_ADDR + offset)) {
			return 0;
		}
	}

	// last double-word is copied whole, bytes past size are padding
	for (uint32_t offset = 0; offset < size; offset += 8) {
		const volatile uint32_t *src = (const volatile uint32_t *)(FW_STAGING_ADDR + offset);
		if (!flash_program_double_word(FW_APP_ADDR + offset, src[0], src[1])) {
			return 0;
		}
	}

	return 1;
}

static void install_staged_image(void) {
	const FW_Header *hdr = (const FW_Header *)FW_STAGING_HDR_ADDR;

	if (!fw_header_valid(hdr)) {
		return;
	}

	uint32_t size = hdr->size;
	uint32_t crc32 = hdr->crc32;

	if (fw_crc32((const uint8_t *)FW_STAGING_ADDR, size) != crc32) {
		return; // staging is damaged, keep the current application
	}

	flash_unlock();

	int installed = 0;
	for (int attempt = 0; attempt < COPY_ATTEMPTS; attempt++) {
		if (copy_staging_to_app(size) && fw_crc32((const uint8_t *)FW_APP_ADDR, size) == crc32) {
			// installed, don't copy again on next boot
			flash_erase_page(FW_STAGING_HDR_ADDR);
			installed = 1;
			break;
		}
	}

	flash_lock();

	if (installed) {
		beep(INSTALLED_BEEP_MS);
	}
}

static void jump_to_app(void) {
	uint32_t sp = *(const volatile uint32_t *)FW_APP_ADDR;
	uint32_t pc = *(const volatile uint32_t *)(FW_APP_ADDR + 4);

	if (sp < FW_RAM_START || sp > FW_RAM_END ||
		pc < FW_APP_ADDR || pc >= FW_APP_ADDR + FW_APP_MAX_SIZE) {
		return; // no valid application
	}

	SCB->VTOR = FW_APP_ADDR;

	__asm volatile(
		"msr msp, %0\n"
		"bx %1\n"
		:
		: "r"(sp), "r"(pc)
	);
}

void Reset_Handler(void) {
	soft_pwr_on();

	install_staged_image();

	jump_to_app();

	// no valid application: stay here with power kept on, SWD still works
	while (1) {
	}
}

// A double ECC error on flash read raises NMI. This can only come from a page
// whose erase/program was interrupted by power loss. Drop the staged image so
// the bootloader doesn't touch it again and restart.
void NMI_Handler(void) {
	if (FLASH->ECCR & FLASH_ECCR_ECCD) {
		FLASH->ECCR = FLASH_ECCR_ECCD;

		flash_unlock();
		flash_erase_page(FW_STAGING_HDR_ADDR);
		flash_lock();

		NVIC_SystemReset();
	}

	while (1) {
	}
}

void Default_Handler(void) {
	while (1) {
	}
}
