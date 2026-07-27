#include "mio168.h"

#include "dib_scpi.h"

extern TIM_HandleTypeDef htim4;

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// GLOBAL VARIABLES

mio168_global_vars_t global_vars;

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

// Updates the measured rates.
static void update_measurements(void) {
    // link transfer_rate: the real measured frames per second sent over the
    // link, averaged over a rolling ~1 s window so the reported value doesn't
    // jitter. Between updates the field just holds the previous window's rate.
    static uint32_t rate_last_tick;
    static uint32_t rate_last_spi_count;
    static uint32_t rate_last_usb_count;

    uint32_t tick = HAL_GetTick();
    uint32_t elapsed = tick - rate_last_tick;
    if (elapsed >= 1000) {
        uint32_t spi_count = spi_get_transfer_count();
        uint32_t usb_count = usb_get_transfer_count();

        global_vars.spi_link.transfer_rate = (spi_count - rate_last_spi_count) * 1000U / elapsed;
        global_vars.usb_link.transfer_rate = (usb_count - rate_last_usb_count) * 1000U / elapsed;

        rate_last_tick = tick;
        rate_last_spi_count = spi_count;
        rate_last_usb_count = usb_count;
    }
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

void mio168_init(void) {
    if (HAL_TIM_PWM_Start(&htim4, TIM_CHANNEL_1) != HAL_OK) {
        Error_Handler();
    }
    if (HAL_TIM_PWM_Start(&htim4, TIM_CHANNEL_2) != HAL_OK) {
        Error_Handler();
    }

    delay_init();
    cs_set_code(CS_CODE_NONE);

    adc_init();

    bool dout_ok = dout_ioexp_init();
    bool din_ok = din_ioexp_init();

    bool ok = dout_ok && din_ok;
    if (!ok) {
    	HAL_Delay(1);
    }

    dib_scpi_init();

    spi_init();

    adc_set_range(0, 0);
    adc_set_range(1, 0);
    adc_set_range(2, 0);
    adc_set_range(3, 0);
}

void mio168_tick(void) {
	HAL_GPIO_WritePin(TEST1_GPIO_Port, TEST1_Pin, HAL_GetTick() % 1000 < 500 ? GPIO_PIN_SET : GPIO_PIN_RESET);

    adc_tick();

    update_measurements();

    // execute the SCPI command received from BB3+, the response is sent in
    // the next frame
    dib_scpi_poll();

    spi_tick();

    usb_tick();
}
