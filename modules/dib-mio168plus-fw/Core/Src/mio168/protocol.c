#include "mio168.h"

#include <string.h>

#include "assets.h"
#include "dib_scpi.h"

#define FIELD_HEADER_SIZE (sizeof(uint16_t) + sizeof(uint32_t))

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

        if (dib_scpi_on_field(tag, frame + pos, length)) {
            // SCPI request chunk, executed in dib_scpi_poll()
        } else if (tag == BB3P_FIELD_TAG_ASSETS) {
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
        } else if (tag == BB3P_FIELD_TAG_DATETIME) {
            if (length == sizeof(uint32_t)) {
                uint32_t now;
                memcpy(&now, frame + pos, sizeof(now));
                datetime_set(now);
            }
        } else if (tag == BB3P_FIELD_TAG_TRIGGER_STATE) {
            if (length == sizeof(uint8_t)) {
                funcgen_set_trigger_state(frame[pos]);
            }
        } else if (
            tag >= BB3P_CUSTOM_FIELD_TAG_AIN1_RANGE &&
            tag <= BB3P_CUSTOM_FIELD_TAG_AIN4_RANGE &&
            length == sizeof(int32_t)
        ) {
            int32_t value;
            memcpy(&value, frame + pos, sizeof(int32_t));
            ain_set_range(tag - BB3P_CUSTOM_FIELD_TAG_AIN1_RANGE, (uint8_t)value);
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

// Puts BB3P_FIELD_TAG_CHANNEL_VALUE (channel index, f32 value, f32 min, f32 max,
// u8 unit) in the frame.
static void put_channel_value(frame_writer_t *writer, uint8_t channel, float value, float min, float max, uint8_t unit) {
    uint8_t data[1 + 3 * sizeof(float) + 1];
    data[0] = channel;
    memcpy(data + 1, &value, sizeof(float));
    memcpy(data + 5, &min, sizeof(float));
    memcpy(data + 9, &max, sizeof(float));
    data[13] = unit;
    put_field(writer, BB3P_FIELD_TAG_CHANNEL_VALUE, data, sizeof(data));
}

// Puts module state fields in the frame.
static void put_state(frame_writer_t *writer, mio168_link_t *link) {
    // transfer rate of the link this frame is sent over
    put_field(writer, BB3P_FIELD_TAG_DIAG_SPI_TRANSFER_RATE, &link->transfer_rate, sizeof(link->transfer_rate));

    uint8_t trigger_flags = funcgen_is_armed() ? BB3P_TRIGGER_ARMED : 0;
    put_field(writer, BB3P_FIELD_TAG_TRIGGER_MODULE_FLAGS, &trigger_flags, sizeof(trigger_flags));

    put_field(writer, BB3P_CUSTOM_FIELD_TAG_AIN1, &ain1_value, sizeof(ain1_value));
    put_field(writer, BB3P_CUSTOM_FIELD_TAG_AIN2, &ain2_value, sizeof(ain2_value));
    put_field(writer, BB3P_CUSTOM_FIELD_TAG_AIN3, &ain3_value, sizeof(ain3_value));
    put_field(writer, BB3P_CUSTOM_FIELD_TAG_AIN4, &ain4_value, sizeof(ain4_value));

    for (int i = 0; i < 4; i++) {
        int32_t range = ain_get_range(i);
        put_field(writer, BB3P_CUSTOM_FIELD_TAG_AIN1_RANGE + i, &range, sizeof(range));
    }

    uint8_t din;
    read_din(&din);
    int32_t din_value = din;
    put_field(writer, BB3P_CUSTOM_FIELD_TAG_DIN, &din_value, sizeof(din_value));

    // channel values for the BB3+ data logging (BB3P_FIELD_TAG_CHANNEL_VALUE)
    put_channel_value(writer, CHANNEL_DIN, din, 0, 255, BB3P_UNIT_NONE);
    for (uint8_t ain = 0; ain < AIN_NUM_CHANNELS; ain++) {
        uint8_t range = ain_get_range(ain);
        if (range != AIN_RANGE_NOT_SET) {
            float full_scale = ain_get_full_scale(ain, range);
            // AIN2 and AIN4 measure the current
            uint8_t unit = ain == 1 || ain == 3 ? BB3P_UNIT_AMPER : BB3P_UNIT_VOLT;
            put_channel_value(writer, CHANNEL_AIN1 + ain, ain_get_value(ain), -full_scale, full_scale, unit);
        }
    }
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
        // SCPI response before the state fields, which are sent in every
        // frame anyway
        writer.pos += dib_scpi_put_response(writer.buffer + writer.pos, writer.size - writer.pos);
        put_state(&writer, link);
    }
    return writer.pos;
}
