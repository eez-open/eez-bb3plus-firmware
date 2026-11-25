#include "board.h"

////////////////////////////////////////////////////////////////////////////////
// The hw_... functions of mio168.h

uint32_t hw_tick_ms(void) {
    return HAL_GetTick();
}

void hw_delay_ms(uint32_t ms) {
    HAL_Delay(ms);
}

void hw_get_unique_id(uint32_t id[3]) {
    id[0] = HAL_GetUIDw0();
    id[1] = HAL_GetUIDw1();
    id[2] = HAL_GetUIDw2();
}

////////////////////////////////////////////////////////////////////////////////
// Init, the IO reset and the main loop

// for the BB3+ event log (after protocol_init, which starts the runtime)
static void report_init_error(bool ok, uint8_t channel, const char *text) {
    if (!ok) {
        bb3_status_push_event(BB3_EVENT_TYPE_ERROR, channel, text);
    }
}

void mio168_init(void) {
    // the ADC and the SPI4 devices are held in reset (IO_RESET low since
    // MX_GPIO_Init)
    HAL_Delay(10);
    HAL_GPIO_WritePin(IO_RESET_GPIO_Port, IO_RESET_Pin, GPIO_PIN_SET);

    pwm_tim4_init();
    pwm_init();

    delay_init();
    cs_set_code(CS_CODE_NONE);

    // the time base of the field sample streams, before the ranges are set
    readings_init();

    // calibration first, the outputs are set calibrated
    cal_init();

    bool dout_ok = dout_hw_init();
    // IOEXP1 first, AFE ID is read from it
    bool din_ok = din_init();
    bool aout_ok = aout_init();
    // analog inputs are not available if the AFE is missing
    bool ain_ok = ain_init();
    bool adc_ok = ain_is_afe_present() ? adc_init() : true;

    funcgen_init();
    funcgen_tim7_init();

    if (!protocol_init()) {
        Error_Handler();
    }
    spi_init();
    usb_init();

    // the devices that didn't answer, a missing AFE is not an error
    report_init_error(dout_ok, CHANNEL_DOUT, "DOUT switch not responding");
    report_init_error(din_ok, CHANNEL_DIN, "DIN IOEXP not responding");
    report_init_error(aout_ok, BB3_SCPI_NO_CHANNEL, "AOUT DACs not responding");
    report_init_error(ain_ok || !ain_is_afe_present(), BB3_SCPI_NO_CHANNEL, "AFE not responding");
    report_init_error(adc_ok, BB3_SCPI_NO_CHANNEL, "ADC not responding");
}

void mio168_io_reset(void) {
    HAL_GPIO_WritePin(IO_RESET_GPIO_Port, IO_RESET_Pin, GPIO_PIN_RESET);
    HAL_Delay(10);
    HAL_GPIO_WritePin(IO_RESET_GPIO_Port, IO_RESET_Pin, GPIO_PIN_SET);
    HAL_Delay(10);

    // the last set state
    uint8_t dout = dout_hw_get();
    dout_hw_init();
    dout_hw_write(dout);

    din_init();

    aout_restore();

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
        // sample streams and sync actions (*TRG starts the waveforms at the pulse)
        bb3_sync_on_pulse();
    }
}

void mio168_tick(void) {
    // the TEST1 test point blinks (1 s period) while the main loop runs
    HAL_GPIO_WritePin(TEST1_GPIO_Port, TEST1_Pin, HAL_GetTick() % 1000 < 500 ? GPIO_PIN_SET : GPIO_PIN_RESET);

    adc_tick();

    // the AIN samples and the field sample streams from the ADC readings
    readings_tick();

    // trigger start after sync pulse (funcgen.c) and pending SCPI command
    bb3_tick();

    spi_tick();

    usb_tick();
}
