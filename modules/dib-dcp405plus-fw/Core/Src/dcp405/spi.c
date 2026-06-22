#include "dcp405.h"

#include <memory.h>

////////////////////////////////////////////////////////////////////////////////
// SPI1 comm with the master, see "SPI comm protocol with the master" in
// dcp405.h. Frame content is built and handled in dcp405.c.

// Bumped once per completed SPI1 transfer with the master, used by
// update_measurements() to report the real measured transfer rate.
static volatile uint32_t spi1_transfer_count;

void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi) {
    if (hspi == &hspi1) {
        spi1_transfer_count++;
        HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
        global_vars.spiDone = 2;
    } else if (hspi == &hspi2) {
        adc_capture_complete();
    }
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi) {
    if (hspi == &hspi1) {
        HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
        global_vars.spiDone = 3;
    } else if (hspi == &hspi2) {
        adc_capture_error();
    }
}

#define CAL_CONF_START_ADDRESS 128

void spi_init(void) {
	global_vars.spiDone = 1;

//	for (size_t address = 0; address < CAL_CONF_SIZE; address += EEPROM_PAGE_SIZE) {
//		size_t remains = CAL_CONF_SIZE - address;
//		size_t size = remains > EEPROM_PAGE_SIZE ? EEPROM_PAGE_SIZE : remains;
//		eeprom_read(CAL_CONF_START_ADDRESS + address, ((uint8_t *)&global_vars.dcp_data_tx.cal_conf) + address, size);
//	}
}

void spi_tick(void) {
	if (global_vars.spiDone) {
        if (global_vars.spiDone == 2) {
            on_frame_received(&global_vars.spi_link, global_vars.spi_rx_frame, FRAME_SIZE);

//          uint32_t crc = HAL_CRC_Calculate(&hcrc, (uint32_t *)((uint8_t *)&global_vars.dcp_data_rx.cal_conf + sizeof(uint32_t)), CAL_CONF_SIZE - sizeof(uint32_t));
//        	if (crc == global_vars.dcp_data_rx.cal_conf.header.checksum) {
//        		if (memcmp(&global_vars.dcp_data_tx.cal_conf, &global_vars.dcp_data_rx.cal_conf, CAL_CONF_SIZE) != 0) {
//					for (size_t address = 0; address < CAL_CONF_SIZE; address += EEPROM_PAGE_SIZE) {
//						size_t remains = sizeof(global_vars.dcp_data_rx.cal_conf) - address;
//						size_t size = remains > EEPROM_PAGE_SIZE ? EEPROM_PAGE_SIZE : remains;
//						eeprom_write(CAL_CONF_START_ADDRESS + address, (uint8_t *)&global_vars.dcp_data_rx.cal_conf + address, size);
//					}
//					memcpy(&global_vars.dcp_data_tx.cal_conf, &global_vars.dcp_data_rx.cal_conf, CAL_CONF_SIZE);
//        		}
//        	}

            global_vars.spiDone = 1;
        }

		// Build the next frame: the rest of the frame after the fields is
		// zero filled (BB3P_FIELD_TAG_NONE).
		memset(global_vars.spi_tx_frame, 0, FRAME_SIZE);
		build_frame(&global_vars.spi_link, global_vars.spi_tx_frame, FRAME_SIZE);

		global_vars.spiDone = 0;
        if (HAL_SPI_TransmitReceive_DMA(&hspi1, global_vars.spi_tx_frame, global_vars.spi_rx_frame, FRAME_SIZE) == HAL_OK) {
            HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_RESET);
        } else {
            global_vars.spiDone = 3;
            HAL_GPIO_WritePin(DIB_IRQ_GPIO_Port, DIB_IRQ_Pin, GPIO_PIN_SET);
        }
	}
}

uint32_t spi_get_transfer_count(void) {
    return spi1_transfer_count;
}
