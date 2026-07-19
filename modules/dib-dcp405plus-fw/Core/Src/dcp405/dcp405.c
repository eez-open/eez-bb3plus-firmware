#include "dcp405.h"

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// GLOBAL VARIABLES

dcp405_global_vars_t global_vars;

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// OE and DP handling

void oe_on(void) {
	global_vars.ioexp_outputs_0 &= ~OUTPUT_SET_DP;
	global_vars.switch_dp_off_start_tick = 0;
	global_vars.ioexp_outputs_1 |= OUTPUT_OE_TRIG | OUTPUT_PREG_OE | OUTPUT_OE_LED_GREEN;
	ioexp_update();
	global_vars.oe_enabled = true;
}

void oe_off(void) {
	global_vars.ioexp_outputs_1 &= ~(OUTPUT_OE_TRIG | OUTPUT_PREG_OE | OUTPUT_OE_LED_GREEN);
	ioexp_update();
	global_vars.oe_enabled = false;

	global_vars.switch_dp_off_start_tick = HAL_GetTick();
	if (global_vars.switch_dp_off_start_tick == 0) global_vars.switch_dp_off_start_tick = 1;
}

void DP_tick(void) {
	if (global_vars.switch_dp_off_start_tick != 0) {
		static const uint32_t SWITCH_DP_OFF_TIMEOUT = 1000;
		if (HAL_GetTick() - global_vars.switch_dp_off_start_tick >= SWITCH_DP_OFF_TIMEOUT) {
			global_vars.ioexp_outputs_0 |= OUTPUT_SET_DP;
			ioexp_update();
			global_vars.switch_dp_off_start_tick = 0;
		}
	}
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

// LED

enum {
  LED_AUTO,
  LED_ON,
  LED_OFF
};

void active_led_init(void) {
	global_vars.led_state = LED_AUTO;
}

void active_led_tick(void) {
	if (global_vars.led_state == LED_AUTO) {
		if (HAL_GetTick() % 1000 < 500 && (global_vars.ioexp_inputs_2 & INPUT_PWRGOOD)) {
			// blink ACT_LED
			HAL_GPIO_WritePin(ACT_LED_GPIO_Port, ACT_LED_Pin, GPIO_PIN_SET);
		} else {
			// blink ACT_LED
			HAL_GPIO_WritePin(ACT_LED_GPIO_Port, ACT_LED_Pin, GPIO_PIN_RESET);
		}
	} else if (global_vars.led_state == LED_ON) {
    	HAL_GPIO_WritePin(ACT_LED_GPIO_Port, ACT_LED_Pin, GPIO_PIN_SET);
    } else if (global_vars.led_state == LED_OFF) {
    	HAL_GPIO_WritePin(ACT_LED_GPIO_Port, ACT_LED_Pin, GPIO_PIN_RESET);
    }
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// EEPROM

#define EEPROM_ADDRESS 0b10100000 // 0xA0
#define EEPROM_PAGE_SIZE 32
#define NRETRIES 10

bool eeprom_write(uint16_t mem_address, uint8_t *buffer, uint16_t buffer_size) {
	for (int i = 0; i < NRETRIES; i++) {
		if (HAL_I2C_Mem_Write(&hi2c1, EEPROM_ADDRESS, mem_address, I2C_MEMADD_SIZE_16BIT, buffer, buffer_size, HAL_MAX_DELAY) == HAL_OK) {
			return true;
		}
		HAL_Delay(1);
	}
	return false;
}

bool eeprom_read(uint16_t mem_address, uint8_t *buffer, uint16_t buffer_size) {
	for (int i = 0; i < NRETRIES; i++) {
		if (HAL_I2C_Mem_Read(&hi2c1, EEPROM_ADDRESS, mem_address, I2C_MEMADD_SIZE_16BIT, buffer, buffer_size, HAL_MAX_DELAY) == HAL_OK) {
			return true;
		}
		HAL_Delay(1);
	}
	return false;
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

// Picks up the latest ADC frame and updates the measured rates.
static void update_measurements(void) {
	// ADC: pick up the latest frame captured by the DRDY-triggered SPI2
	// DMA transfer (see "Continuous ADC capture" in adc.c). This never
	// blocks and never touches SPI2 - if no new frame arrived since the
	// last call, the previous values are left in place.
	ADS131_Frame adc_frame;
	if (adc_get_latest(&adc_frame, &global_vars.adc_last_seq)) {
		global_vars.u_mon = adc_frame.ch[0];
		global_vars.i_mon = adc_frame.ch[1];
	}

	// adc_sps_rate / link transfer_rate: the real measured ADC sample rate
	// and frames per second sent over each link, averaged over a rolling
	// ~1 s window so the reported values don't jitter. Between updates the
	// fields just hold the previous window's rate.
	static uint32_t rate_last_tick;
	static uint32_t rate_last_adc_seq;
	static uint32_t rate_last_spi_count;
	static uint32_t rate_last_usb_count;

	uint32_t tick = HAL_GetTick();
	uint32_t elapsed = tick - rate_last_tick;
	if (elapsed >= 1000) {
		uint32_t adc_seq = adc_get_write_seq();
		uint32_t spi_count = spi_get_transfer_count();
		uint32_t usb_count = usb_get_transfer_count();

		global_vars.adc_sps_rate = (adc_seq - rate_last_adc_seq) * 1000U / elapsed;
		global_vars.spi_link.transfer_rate = (spi_count - rate_last_spi_count) * 1000U / elapsed;
		global_vars.usb_link.transfer_rate = (usb_count - rate_last_usb_count) * 1000U / elapsed;

		rate_last_tick = tick;
		rate_last_adc_seq = adc_seq;
		rate_last_spi_count = spi_count;
		rate_last_usb_count = usb_count;
	}
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

void dcp405_init(void) {
	active_led_init();

    ioexp_init();

    adc_init();

    oe_off();

    dac_init();

    spi_init();

    dac_start();
}

void dcp405_tick(void) {
    active_led_tick();

    ioexp_tick();

    update_measurements();

    spi_tick();

    usb_tick();

    DP_tick();
}
