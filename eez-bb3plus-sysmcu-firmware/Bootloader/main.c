/*
 * SYSMCU bootloader (2 KB at 0x08000000).
 *
 * 1. Detects the board revision from the EEPROM I2C address (see board_rev.h)
 *    and drives SOFT_PWR high, so the system stays powered. SOFT_PWR is PB12
 *    on R1B2 and PC2 on R1B3.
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
#include "board_rev.h"

#define SOFT_PWR_R1B2_PORT GPIOB
#define SOFT_PWR_R1B2_PIN  12
#define SOFT_PWR_R1B3_PORT GPIOC
#define SOFT_PWR_R1B3_PIN  2

// I2C1 on PB6 (SCL) and PB7 (SDA), alternate function 6
#define I2C_PORT    GPIOB
#define I2C_SCL_PIN 6
#define I2C_SDA_PIN 7
#define I2C_AF      6UL

#define I2C_PINS       ((1UL << I2C_SCL_PIN) | (1UL << I2C_SDA_PIN))
#define I2C_PINS_X2(v) (((v) << (I2C_SCL_PIN * 2)) | ((v) << (I2C_SDA_PIN * 2))) // 2-bit fields (MODER, PUPDR)
#define I2C_PINS_X4(v) (((v) << (I2C_SCL_PIN * 4)) | ((v) << (I2C_SDA_PIN * 4))) // 4-bit fields (AFR[0])

// 100 kHz from HSI16 (RM0444 timing example), same speed as in the application
#define I2C_TIMING 0x30420F13UL

// a probe takes ~0.1 ms, this is a few ms at 16 MHz
#define I2C_PROBE_LOOPS 5000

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

static void soft_pwr_on(uint32_t revision) {
	GPIO_TypeDef *port = revision == BOARD_REV_R1B2 ? SOFT_PWR_R1B2_PORT : SOFT_PWR_R1B3_PORT;
	uint32_t pin = revision == BOARD_REV_R1B2 ? SOFT_PWR_R1B2_PIN : SOFT_PWR_R1B3_PIN;

	RCC->IOPENR |= RCC_IOPENR_GPIOBEN | RCC_IOPENR_GPIOCEN;
	(void)RCC->IOPENR;

	// set output level before switching the pin to push-pull output
	port->BSRR = 1UL << pin;
	port->MODER = (port->MODER & ~(3UL << (pin * 2))) | (1UL << (pin * 2));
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

static void i2c_init(void) {
	RCC->IOPENR |= RCC_IOPENR_GPIOBEN;
	RCC->APBENR1 |= RCC_APBENR1_I2C1EN;
	(void)RCC->APBENR1;

	// open-drain with pull-up as in the application, alternate function set last
	I2C_PORT->OTYPER |= I2C_PINS;
	I2C_PORT->PUPDR = (I2C_PORT->PUPDR & ~I2C_PINS_X2(3UL)) | I2C_PINS_X2(1UL);
	I2C_PORT->AFR[0] = (I2C_PORT->AFR[0] & ~I2C_PINS_X4(0xFUL)) | I2C_PINS_X4(I2C_AF);
	I2C_PORT->MODER = (I2C_PORT->MODER & ~I2C_PINS_X2(3UL)) | I2C_PINS_X2(2UL);

	I2C1->TIMINGR = I2C_TIMING;
	I2C1->CR1 = I2C_CR1_PE;
}

// leaves I2C1 and its pins in the reset state for the application
static void i2c_deinit(void) {
	I2C_PORT->MODER |= I2C_PINS_X2(3UL);
	I2C_PORT->OTYPER &= ~I2C_PINS;
	I2C_PORT->PUPDR &= ~I2C_PINS_X2(3UL);
	I2C_PORT->AFR[0] &= ~I2C_PINS_X4(0xFUL);

	RCC->APBRSTR1 |= RCC_APBRSTR1_I2C1RST;
	RCC->APBRSTR1 &= ~RCC_APBRSTR1_I2C1RST;
	RCC->APBENR1 &= ~RCC_APBENR1_I2C1EN;
}

// Returns 1 if a device acknowledges the 7-bit address. Sends START, address
// (write) and STOP, as HAL_I2C_IsDeviceReady() does.
static int i2c_probe(uint32_t address) {
	I2C1->CR2 = (address << 1) | I2C_CR2_AUTOEND | I2C_CR2_START;

	for (uint32_t i = 0; i < I2C_PROBE_LOOPS; i++) {
		uint32_t isr = I2C1->ISR;
		if (isr & I2C_ISR_STOPF) {
			I2C1->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF;
			return (isr & I2C_ISR_NACKF) == 0;
		}
	}

	return 0; // the bus doesn't work, I2C1 is reset by i2c_deinit()
}

// Returns the board_revs[] index of the revision whose EEPROM answers, or -1.
static int probe_eeprom(void) {
	for (int attempt = 0; attempt < BOARD_DETECT_ATTEMPTS; attempt++) {
		for (uint32_t i = 0; i < BOARD_REVS_COUNT; i++) {
			if (i2c_probe(board_revs[i].eeprom_address)) {
				return i;
			}
		}
		delay_ms(1);
	}
	return -1;
}

static uint32_t detect_revision(void) {
	i2c_init();
	int i = probe_eeprom();
	i2c_deinit();

	return i >= 0 ? board_revs[i].revision : BOARD_REV_DEFAULT;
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
	soft_pwr_on(detect_revision());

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
