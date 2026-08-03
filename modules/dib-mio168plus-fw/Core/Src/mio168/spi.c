#include "mio168.h"

#include <memory.h>

////////////////////////////////////////////////////////////////////////////////
// SPI2 comm with the master, see "SPI comm protocol with the master" in
// mio168.h. Frame content is built and handled in mio168.c.

extern SPI_HandleTypeDef hspi3;

// Bumped once per completed SPI2 transfer with the master, used by
// update_measurements() to report the real measured transfer rate.
static volatile uint32_t spi2_transfer_count;

void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi) {
    if (hspi == &hspi2) {
        spi2_transfer_count++;
        HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
        global_vars.spi_done = 2;
    } else if (hspi == &hspi3) {
        // the ADC reading (afe3/adc.c)
        adc_on_transfer_complete();
    }
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi) {
    if (hspi == &hspi2) {
        HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
        global_vars.spi_done = 3;
    } else if (hspi == &hspi3) {
        adc_on_transfer_error();
    }
}

// Starts the next transfer, returns false if it can't be started now.
static bool spi_start_transfer(void) {
    // Master is in the middle of a transfer (e.g. the previous one ended with
    // an error before the master finished it), wait until it ends, otherwise
    // the frames would be misaligned.
    if (HAL_GPIO_ReadPin(DIB_CSA_GPIO_Port, DIB_CSA_Pin) == GPIO_PIN_RESET) {
        return false;
    }

    // HAL_SPI_TransmitReceive_DMA resets the CRC by toggling CRCEN, which may
    // only be done with the SPI disabled (on F4 the SPI stays enabled after
    // the transfer). Disabling also drops the byte left in the data register
    // (and OVR flag) if the previous transfer ended with an error.
    __HAL_SPI_DISABLE(&hspi2);
    __HAL_SPI_CLEAR_OVRFLAG(&hspi2);

    global_vars.spi_done = 0;
    if (HAL_SPI_TransmitReceive_DMA(&hspi2, global_vars.spi_tx_frame, global_vars.spi_rx_frame, FRAME_SIZE) != HAL_OK) {
        global_vars.spi_done = 3;
        HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
        return false;
    }

    HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_RESET);
    return true;
}

void spi_init(void) {
    // busy until the first transfer is started
    HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
    global_vars.spi_done = 1;
}

void spi_tick(void) {
    static bool frame_ready;

    if (global_vars.spi_done) {
        if (global_vars.spi_done == 2) {
            on_frame_received(&global_vars.spi_link, global_vars.spi_rx_frame, FRAME_SIZE);
            global_vars.spi_done = 1;
        }

        // Build the next frame (once, the transfer start can be retried): the
        // rest of the frame after the fields is zero filled
        // (BB3P_FIELD_TAG_NONE).
        if (!frame_ready) {
            memset(global_vars.spi_tx_frame, 0, FRAME_SIZE);
            build_frame(&global_vars.spi_link, global_vars.spi_tx_frame, FRAME_SIZE);
            frame_ready = true;
        }

        if (spi_start_transfer()) {
            frame_ready = false;
        }
    }
}

uint32_t spi_get_transfer_count(void) {
    return spi2_transfer_count;
}
