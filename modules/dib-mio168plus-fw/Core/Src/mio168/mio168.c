#include "mio168.h"

#include <memory.h>

#include "assets.h"

extern TIM_HandleTypeDef htim4;

#define FIELD_HEADER_SIZE (sizeof(uint16_t) + sizeof(uint32_t))

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// GLOBAL VARIABLES

mio168_global_vars_t global_vars;

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// Frame content, common to all links with the master (SPI2 in spi.c and USB
// CDC in usb.c). A frame contains fields (u16 tag, u32 length, data), see
// mio168.h.

void on_frame_received(mio168_link_t *link, const uint8_t *frame, uint32_t frame_size) {
    uint32_t pos = 0;
    while (pos + FIELD_HEADER_SIZE <= frame_size) {
        uint16_t tag;
        uint32_t length;
        memcpy(&tag, frame + pos, sizeof(tag));
        memcpy(&length, frame + pos + sizeof(tag), sizeof(length));

        if (tag == BB3P_FIELD_TAG_NONE) {
            break;
        }

        pos += FIELD_HEADER_SIZE;

        if (length > frame_size - pos) {
            break;
        }

        if (tag == BB3P_FIELD_TAG_ASSETS) {
            // Assets request, the assets are sent over the same link starting
            // in the next frame. (Re)start from the beginning even if already
            // sending.
            link->assets_sending = true;
            link->assets_pos = 0;
        } else if (tag == BB3P_FIELD_TAG_DIB_SYNC) {
            // All the fields received before DIB_SYNC are already processed,
            // so DIB_SYNC_ACK is sent in the next frame. The master sends DIB
            // SYNC pulse after DIB_SYNC_ACK.
            if (length == sizeof(uint32_t)) {
                memcpy(&link->dib_sync_seq, frame + pos, sizeof(uint32_t));
                link->dib_sync_ack_pending = true;
            }
        } else if (
            tag >= BB3P_CUSTOM_FIELD_TAG_AIN1_RANGE &&
            tag <= BB3P_CUSTOM_FIELD_TAG_AIN4_RANGE &&
            length == sizeof(int32_t)
        ) {
            int32_t value;
            memcpy(&value, frame + pos, sizeof(int32_t));
            adc_set_range(tag - BB3P_CUSTOM_FIELD_TAG_AIN1_RANGE, value);
        }

        pos += length;
    }
}

// Frame being built by build_frame()
typedef struct {
    uint8_t *buffer;
    uint32_t size;
    uint32_t pos;
} frame_writer_t;

// Puts the next part of the assets field (tag, length, data) in the frame.
// The field starts at the beginning of the first frame and can span multiple
// frames, frames carrying the assets contain nothing else.
static void put_assets(frame_writer_t *writer, mio168_link_t *link) {
    uint8_t *frame = writer->buffer;
    uint32_t pos = 0;

    if (link->assets_pos == 0) {
        uint16_t tag = BB3P_FIELD_TAG_ASSETS;
        uint32_t length = sizeof(assets);
        memcpy(frame, &tag, sizeof(tag));
        memcpy(frame + sizeof(tag), &length, sizeof(length));
        pos = FIELD_HEADER_SIZE;
    }

    uint32_t n = sizeof(assets) - link->assets_pos;
    if (n > writer->size - pos) {
        n = writer->size - pos;
    }
    memcpy(frame + pos, assets + link->assets_pos, n);
    link->assets_pos += n;

    if (link->assets_pos == sizeof(assets)) {
        link->assets_sending = false;
    }

    writer->pos = pos + n;
}

// Puts field (tag, length, value) in the frame, the field is dropped if it
// doesn't fit.
static void put_field(frame_writer_t *writer, uint16_t tag, const void *value, uint32_t value_length) {
    if (writer->pos + FIELD_HEADER_SIZE + value_length > writer->size) {
        return;
    }

    uint8_t *p = writer->buffer + writer->pos;
    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &value_length, sizeof(value_length));
    p += sizeof(value_length);
    memcpy(p, value, value_length);

    writer->pos += FIELD_HEADER_SIZE + value_length;
}

// Puts module state fields in the frame.
static void put_state(frame_writer_t *writer, mio168_link_t *link) {
    // transfer rate of the link this frame is sent over
    put_field(writer, BB3P_FIELD_TAG_DIAG_SPI_TRANSFER_RATE, &link->transfer_rate, sizeof(link->transfer_rate));

    put_field(writer, BB3P_CUSTOM_FIELD_TAG_AIN1, &ain1_value, sizeof(ain1_value));
    put_field(writer, BB3P_CUSTOM_FIELD_TAG_AIN2, &ain2_value, sizeof(ain2_value));
    put_field(writer, BB3P_CUSTOM_FIELD_TAG_AIN3, &ain3_value, sizeof(ain3_value));
    put_field(writer, BB3P_CUSTOM_FIELD_TAG_AIN4, &ain4_value, sizeof(ain4_value));

    for (int i = 0; i < 4; i++) {
    	int32_t range = adc_get_range(i);
    	put_field(writer, BB3P_CUSTOM_FIELD_TAG_AIN1_RANGE + i, &range, sizeof(range));
    }

    uint8_t din;
    read_din(&din);
    int32_t din_value = din;
    put_field(writer, BB3P_CUSTOM_FIELD_TAG_DIN, &din_value, sizeof(din_value));
}

uint32_t build_frame(mio168_link_t *link, uint8_t *frame, uint32_t frame_size) {
    frame_writer_t writer = { frame, frame_size, 0 };

    // Frames carrying the assets contain nothing else (see put_assets), so
    // DIB_SYNC_ACK waits for the frame after the assets. It goes first so it
    // always fits.
    if (link->dib_sync_ack_pending && !link->assets_sending) {
        put_field(&writer, BB3P_FIELD_TAG_DIB_SYNC_ACK, &link->dib_sync_seq, sizeof(link->dib_sync_seq));
        link->dib_sync_ack_pending = false;
    }

    if (link->assets_sending) {
        put_assets(&writer, link);
    } else {
        put_state(&writer, link);
    }
    return writer.pos;
}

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

    spi_tick();

    usb_tick();

    // blink DOUT
    write_dout(HAL_GetTick() % 1000 < 500 ? 0xFF : 0x00);
}
