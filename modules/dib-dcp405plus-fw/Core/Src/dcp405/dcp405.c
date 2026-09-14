#include "dcp405.h"

#include "channel.h"
#include "module_scpi.h"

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

// main loop iterations (dcp405_tick), for the CPU load
static uint32_t main_loop_count;

// Updates the measured rates (the power channel measurement is in channel.c).
static void update_measurements(void) {
	// adc_sps_rate / link transfer_rate: the real measured ADC sample rate
	// and frames per second sent over each link, averaged over a rolling
	// ~1 s window so the reported values don't jitter. Between updates the
	// fields just hold the previous window's rate.
	static uint32_t rate_last_tick;
	static uint32_t rate_last_adc_seq;
	static uint32_t rate_last_spi_count;
	static uint32_t rate_last_usb_count;

	// CPU load (DWT cycle counter, wraps after 17 s at 250 MHz)
	static uint32_t last_adc_isr_cycles;
	static uint32_t last_usb_isr_cycles;
	static uint32_t last_usb_build_cycles;
	static uint32_t last_loops;

	uint32_t tick = HAL_GetTick();
	uint32_t elapsed = tick - rate_last_tick;
	if (elapsed >= 1000) {
		uint32_t adc_seq = adc_get_write_seq();
		uint32_t spi_count = spi_get_transfer_count();
		uint32_t usb_count = usb_get_transfer_count();

		global_vars.adc_sps_rate = (adc_seq - rate_last_adc_seq) * 1000U / elapsed;
		bb3_set_adc_sps_rate(global_vars.adc_sps_rate);
		global_vars.spi_link.transfer_rate = (spi_count - rate_last_spi_count) * 1000U / elapsed;
		global_vars.usb_link.transfer_rate = (usb_count - rate_last_usb_count) * 1000U / elapsed;

		rate_last_tick = tick;
		rate_last_adc_seq = adc_seq;
		rate_last_spi_count = spi_count;
		rate_last_usb_count = usb_count;

		uint32_t adc_isr_cycles, usb_isr_cycles, usb_build_cycles;
		adc_get_diag(&global_vars.diag.adc_busy, &global_vars.diag.adc_errors, &global_vars.diag.adc_stalls, &adc_isr_cycles);
		usb_get_cycles(&usb_isr_cycles, &usb_build_cycles);

		uint64_t cycles = (uint64_t)elapsed * (SystemCoreClock / 1000U);
		global_vars.diag.adc_isr = (uint16_t)((uint64_t)(adc_isr_cycles - last_adc_isr_cycles) * 1000U / cycles);
		global_vars.diag.usb_isr = (uint16_t)((uint64_t)(usb_isr_cycles - last_usb_isr_cycles) * 1000U / cycles);
		global_vars.diag.usb_build = (uint16_t)((uint64_t)(usb_build_cycles - last_usb_build_cycles) * 1000U / cycles);
		global_vars.diag.loops_per_second = (main_loop_count - last_loops) * 1000U / elapsed;

		last_adc_isr_cycles = adc_isr_cycles;
		last_usb_isr_cycles = usb_isr_cycles;
		last_usb_build_cycles = usb_build_cycles;
		last_loops = main_loop_count;
	}
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

void dcp405_init(void) {
	active_led_init();

    // DWT cycle counter for the CPU load (update_measurements)
    DCB->DEMCR |= DCB_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    ioexp_init();

    adc_init(CH_MON_SAMPLE_RATE_DEFAULT);

    oe_off();

    dac_init();

    protocol_init();
    spi_init();
    usb_init();

    dac_start();

    ch_init();
    ch.test_ok = global_vars.testResult_ioexp;
}

void dcp405_tick(void) {
    main_loop_count++;

    active_led_tick();

    ioexp_tick();

    adc_tick();

    update_measurements();

    ch_tick();

    bb3_scpi_poll();

    spi_tick();

    usb_tick();

    DP_tick();
}
