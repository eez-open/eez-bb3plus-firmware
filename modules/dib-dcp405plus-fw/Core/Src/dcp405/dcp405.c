#include "dcp405.h"

#include <memory.h>

#include "assets.h"

////////////////////////////////////////////////////////////////////////////////

_Static_assert(sizeof(BB3P_OutputValue) == 28, "BB3P_OutputValue struct size changed");

#define FIELD_HEADER_SIZE (sizeof(uint16_t) + sizeof(uint32_t))

// DCP405 has only one power channel
#define CHANNEL_INDEX 0

// Monitored values are sent as signed 24-bit ADC values: 0 .. MON_MAX maps to
// 0 .. U_MAX (voltage) and 0 .. I_MAX (current).
#define MON_MAX ((1 << 23) - 1)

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

void set_curr_range_high() {
	global_vars.ioexp_outputs_0 |= OUTPUT_CURR_HI;
	global_vars.ioexp_outputs_0 &= ~OUTPUT_CURR_LO;
    ioexp_update();
    global_vars.curr_range = 0;
}

void set_curr_range_low() {
	global_vars.ioexp_outputs_0 &= ~OUTPUT_CURR_HI;
	global_vars.ioexp_outputs_0 |= OUTPUT_CURR_LO;
    ioexp_update();
    global_vars.curr_range = 1;
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

void ovp_enable() {
	global_vars.ioexp_outputs_1 |= OUTPUT_OVP_EN;
    ioexp_update();
    global_vars.ovp_enabled = true;
}

void ovp_disable() {
	global_vars.ioexp_outputs_1 &= ~OUTPUT_OVP_EN;
    ioexp_update();
    global_vars.ovp_enabled = false;
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

void rsense_enable() {
	global_vars.ioexp_outputs_0 |= OUTPUT_RSENSE;
    ioexp_update();
    global_vars.rsense_enabled = true;
}

void rsense_disable() {
	global_vars.ioexp_outputs_0 &= ~OUTPUT_RSENSE;
    ioexp_update();
    global_vars.rsense_enabled = false;
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

void rprog_enable() {
	global_vars.ioexp_outputs_0 |= OUTPUT_AUX_ISET_SW | OUTPUT_AUX_USET_SW;
    ioexp_update();
    global_vars.rprog_enabled = true;
}

void rprog_disable() {
	global_vars.ioexp_outputs_0 &= ~(OUTPUT_AUX_ISET_SW | OUTPUT_AUX_USET_SW);
    ioexp_update();
    global_vars.rprog_enabled = false;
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
// Frame content, common to all links with the master (SPI1 in spi.c and USB
// CDC in usb.c). A frame contains fields (u16 tag, u32 length, data), see
// dcp405.h.

// Applies BB3P_FIELD_TAG_POWER_FLAGS_OUTPUT received from the master.
static void apply_output_flags(uint8_t flags_output) {
    // OE
    bool oe = (flags_output & BB3P_POWER_FLAG_OUTPUT_OE) != 0;
    if (global_vars.oe_enabled != oe) {
        if (oe) {
            oe_on();
        } else {
            oe_off();
        }
    }

    // CURR_RANGE: 0 - HI, 1 - LO
    unsigned curr_range = (flags_output & BB3P_POWER_FLAG_OUTPUT_CURRENT_RANGE) ? 1 : 0;
    if (global_vars.curr_range != curr_range) {
        if (curr_range == 0) {
            set_curr_range_high();
        } else {
            set_curr_range_low();
        }
    }

    // OVP_EN
    bool ovp = (flags_output & BB3P_POWER_FLAG_OUTPUT_OVP_EN) != 0;
    if (global_vars.ovp_enabled != ovp) {
        if (ovp) {
            ovp_enable();
        } else {
            ovp_disable();
        }
    }

    // RSENSE
    bool rsense = (flags_output & BB3P_POWER_FLAG_OUTPUT_REMOTE_SENSE) != 0;
    if (global_vars.rsense_enabled != rsense) {
        if (ovp) {
            rsense_enable();
        } else {
            rsense_disable();
        }
    }    

    // RPROG
    bool rprog = (flags_output & BB3P_POWER_FLAG_OUTPUT_REMOTE_PROGRAMMING) != 0;
    if (global_vars.rprog_enabled != rprog) {
        if (ovp) {
            rprog_enable();
        } else {
            rprog_disable();
        }
    }    
}

// value points to the field value, after the channel index
static void on_power_channel_field(uint16_t tag, const uint8_t *value, uint32_t value_length) {
    if (tag == BB3P_FIELD_TAG_POWER_FLAGS_OUTPUT && value_length == sizeof(uint8_t)) {
        apply_output_flags(value[0]);
    } else if ((tag == BB3P_FIELD_TAG_POWER_U_OUTPUT || tag == BB3P_FIELD_TAG_POWER_I_OUTPUT) && value_length == sizeof(BB3P_OutputValue)) {
        // DAC: record what the master wants (FIXED/RAMP/WAVEFORM). dac_tick(),
        // driven by TIM6 every 250 us, is what actually advances the
        // ramp/waveform and writes the DAC value - see "DAC output execution"
        // in dac.c.
        BB3P_OutputValue output_value;
        memcpy(&output_value, value, sizeof(output_value));
        if (tag == BB3P_FIELD_TAG_POWER_U_OUTPUT) {
            dac_apply_u_command(&output_value);
        } else {
            dac_apply_i_command(&output_value);
        }
    }
}

void on_frame_received(dcp405_link_t *link, const uint8_t *frame, uint32_t frame_size) {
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
            // Fields are handled in order and completely (e.g. IOEXP outputs
            // are written before ioexp_update() returns), so all the fields
            // received before DIB_SYNC are already processed and DIB_SYNC_ACK
            // is sent in the next frame. The master sends DIB SYNC pulse after
            // DIB_SYNC_ACK.
            if (length == sizeof(uint32_t)) {
                memcpy(&link->dib_sync_seq, frame + pos, sizeof(uint32_t));
                link->dib_sync_ack_pending = true;
            }
        } else if (tag >= BB3P_FIELD_TAG_POWER_FLAGS_OUTPUT && tag <= BB3P_FIELD_TAG_POWER_I_MON_DAC) {
            // channel index (u8) is before the field value
            if (length >= sizeof(uint8_t) && frame[pos] == CHANNEL_INDEX) {
                on_power_channel_field(tag, frame + pos + sizeof(uint8_t), length - sizeof(uint8_t));
            }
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
static void put_assets(frame_writer_t *writer, dcp405_link_t *link) {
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

// Puts channel field (tag, length, channel index, value) in the frame, the
// field is dropped if it doesn't fit.
static void put_channel_field(frame_writer_t *writer, uint16_t tag, const void *value, uint32_t value_length) {
    uint32_t length = sizeof(uint8_t) + value_length;
    if (writer->pos + FIELD_HEADER_SIZE + length > writer->size) {
        return;
    }

    uint8_t channel_index = CHANNEL_INDEX;

    uint8_t *p = writer->buffer + writer->pos;
    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &length, sizeof(length));
    p += sizeof(length);
    memcpy(p, &channel_index, sizeof(channel_index));
    p += sizeof(channel_index);
    memcpy(p, value, value_length);

    writer->pos += FIELD_HEADER_SIZE + length;
}

// Converts DAC value to the monitored value scale, full_scale_divider is used
// for the current low range (DAC full scale is I_MAX / 100 in that range while
// monitored value full scale is always I_MAX).
static int32_t dac_to_mon(uint16_t dac_value, uint32_t full_scale_divider) {
    return (int32_t)((uint64_t)dac_value * MON_MAX / 0xFFFF / full_scale_divider);
}

// Puts BB3P_FIELD_TAG_POWER_ADC_VALUES channel field (tag, length, channel
// index, u16 N, N x (i24 U_mon, i24 I_mon), little endian) in the frame with the ADC values
// captured since the last time, as many as fit in the rest of the frame (the
// others are sent in the next frame). The field is not put if there are no
// new values.
static void put_adc_values(frame_writer_t *writer, dcp405_link_t *link) {
    const uint32_t value_header_size = sizeof(uint8_t) + sizeof(uint16_t); // channel index + N
    const uint32_t sample_size = ADC_SAMPLE_SIZE;

    if (writer->pos + FIELD_HEADER_SIZE + value_header_size + sample_size > writer->size) {
        return;
    }

    uint32_t max_samples = (writer->size - writer->pos - FIELD_HEADER_SIZE - value_header_size) / sample_size;
    if (max_samples > UINT16_MAX) {
        max_samples = UINT16_MAX;
    }

    uint8_t *p = writer->buffer + writer->pos;
    uint8_t *samples = p + FIELD_HEADER_SIZE + value_header_size;
    uint16_t n = (uint16_t)adc_read_samples(&link->adc_values_seq, samples, max_samples, &link->adc_values_skipped);
    if (n == 0) {
        return;
    }

    uint16_t tag = BB3P_FIELD_TAG_POWER_ADC_VALUES;
    uint32_t length = value_header_size + n * sample_size;
    uint8_t channel_index = CHANNEL_INDEX;

    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &length, sizeof(length));
    p += sizeof(length);
    memcpy(p, &channel_index, sizeof(channel_index));
    p += sizeof(channel_index);
    memcpy(p, &n, sizeof(n));

    writer->pos += FIELD_HEADER_SIZE + length;
}

// Puts power channel state fields in the frame.
static void put_power_channel_state(frame_writer_t *writer, dcp405_link_t *link) {
    uint8_t flags_input = 0;
    // RSENSE_ERR input is active low, set means reverse polarity error
    if (!(global_vars.ioexp_inputs_2 & INPUT_RSENSE_ERR)) {
        flags_input |= BB3P_POWER_FLAG_INPUT_RSENSE_ERR;
    }
    if (global_vars.ioexp_inputs_2 & INPUT_PWRGOOD) {
        flags_input |= BB3P_POWER_FLAG_INPUT_PWRGOOD;
    }
    if (global_vars.ioexp_outputs_0 & OUTPUT_CC_LED_OUT) {
        flags_input |= BB3P_POWER_FLAG_INPUT_CC_ACTIVE;
    }
    if (global_vars.ioexp_outputs_0 & OUTPUT_CV_LED_OUT) {
        flags_input |= BB3P_POWER_FLAG_INPUT_CV_ACTIVE;
    }
    // OVP_FAULT input is active low, set means OVP fault
    if (!(global_vars.ioexp_inputs_2 & INPUT_OVP_FAULT)) {
        flags_input |= BB3P_POWER_FLAG_INPUT_OVP_FAULT;
    }

    // U/I set values are not measured (ADC channels 3-4 are not enabled, see
    // ADC_NUM_CHANNELS), so they are derived from the current DAC values.
    int32_t u_mon_dac = dac_to_mon(global_vars.u_dac, 1);
    int32_t i_mon_dac = dac_to_mon(global_vars.i_dac, global_vars.curr_range ? 100 : 1);

    put_channel_field(writer, BB3P_FIELD_TAG_POWER_FLAGS_INPUT, &flags_input, sizeof(flags_input));
    put_channel_field(writer, BB3P_FIELD_TAG_POWER_U_MON, &global_vars.u_mon, sizeof(global_vars.u_mon));
    put_channel_field(writer, BB3P_FIELD_TAG_POWER_I_MON, &global_vars.i_mon, sizeof(global_vars.i_mon));
    put_channel_field(writer, BB3P_FIELD_TAG_POWER_U_MON_DAC, &u_mon_dac, sizeof(u_mon_dac));
    put_channel_field(writer, BB3P_FIELD_TAG_POWER_I_MON_DAC, &i_mon_dac, sizeof(i_mon_dac));

    put_field(writer, BB3P_FIELD_TAG_DIAG_ADC_SPS_RATE, &global_vars.adc_sps_rate, sizeof(global_vars.adc_sps_rate));
    // transfer rate of the link this frame is sent over
    put_field(writer, BB3P_FIELD_TAG_DIAG_SPI_TRANSFER_RATE, &link->transfer_rate, sizeof(link->transfer_rate));
    // ADC values skipped on this link, updated by put_adc_values() below, so
    // this is the total before this frame
    put_field(writer, BB3P_FIELD_TAG_DIAG_ADC_SAMPLES_SKIPPED, &link->adc_values_skipped, sizeof(link->adc_values_skipped));

    put_adc_values(writer, link);
}

uint32_t build_frame(dcp405_link_t *link, uint8_t *frame, uint32_t frame_size) {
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
        put_power_channel_state(&writer, link);
    }
    return writer.pos;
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
