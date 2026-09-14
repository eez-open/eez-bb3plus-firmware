#include "mio168.h"

#include "module_scpi.h"
#include "streams.h"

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
    pwm_init();

    delay_init();
    cs_set_code(CS_CODE_NONE);

    // the time base of the field sample streams, before the ranges are set
    readings_init();

    // calibration first, the outputs are set calibrated
    cal_init();

    bool dout_ok = dout_ioexp_init();
    // IOEXP1 first, AFE ID is read from it
    bool din_ok = din_ioexp_init();
    bool aout_ok = aout_init();
    // analog inputs are not available if the AFE is missing
    bool ain_ok = ain_init();
    bool adc_ok = ain_is_afe_present() ? adc_init() : true;

    funcgen_init();
    funcgen_tim7_init();

    bool ok = dout_ok && din_ok && aout_ok && ain_ok && adc_ok;
    if (!ok) {
    	HAL_Delay(1);
    }

    protocol_init();
    spi_init();
    usb_init();
}

void mio168_io_reset(void) {
    HAL_GPIO_WritePin(IO_RESET_GPIO_Port, IO_RESET_Pin, GPIO_PIN_RESET);
    HAL_Delay(10);
    HAL_GPIO_WritePin(IO_RESET_GPIO_Port, IO_RESET_Pin, GPIO_PIN_SET);
    HAL_Delay(10);

    // the last set state
    uint8_t dout = get_dout();
    dout_ioexp_init();
    write_dout(dout);

    din_ioexp_init();

    ain_restore();
    adc_init();
}

// EXTI9_5: AFE_DRDY (falling edge), DIB_OE_SYNC (rising edge), the same
// priority as the function generator timer interrupt
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin) {
    if (GPIO_Pin == AFE_DRDY_Pin) {
        adc_on_drdy();
    } else if (GPIO_Pin == DIB_OE_SYNC_Pin) {
        // the field sample streams take the reading at the pulse as its time
        bb3_streams_on_sync_pulse(adc_get_conversion_count(), adc_get_conversion_fraction());
        // the sync actions: *TRG starts the waveforms at the pulse
        bb3_on_sync_pulse();
    }
}

void mio168_tick(void) {
	HAL_GPIO_WritePin(TEST1_GPIO_Port, TEST1_Pin, HAL_GetTick() % 1000 < 500 ? GPIO_PIN_SET : GPIO_PIN_RESET);

    adc_tick();

    // the AIN samples and the field sample streams from the ADC readings
    readings_tick();

    update_measurements();

    // the waveforms start after the trigger pulse (the start callback in
    // funcgen.c)
    bb3_trigger_tick();

    // execute the SCPI command received from BB3+, the response is sent in
    // the next frame
    bb3_scpi_poll();

    spi_tick();

    usb_tick();
}
