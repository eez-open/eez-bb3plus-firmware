// Note: SCPI support is not yet integrated. We will do that later.

#include <stdint.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <math.h>

#include <scpi/scpi.h>

#include "scpi-def.h"

#include "gui/document.h"
#include "cmsis_os2.h"

#include "../../../bb3p-dib-module.h"

/*
Simulated DCP405 power channel.
*/

// field header: uint16_t tag followed by uint32_t length
#define FIELD_HEADER_SIZE (sizeof(uint16_t) + sizeof(uint32_t))

// DCP405 has only one power channel
#define CHANNEL_INDEX 0

// Must match module metadata (U_MAX, I_MAX) and DAC range used by BB3+.
#define U_MAX 40.0f
#define I_MAX 5.0f
#define I_MAX_LOW_RANGE (I_MAX / 100.0f)
#define DAC_MAX 65535

// Monitored values are sent as 24-bit ADC values: 0 .. MON_MAX maps to
// 0 .. U_MAX (voltage) and 0 .. I_MAX (current, in both current ranges).
#define MON_MAX ((1 << 23) - 1)

// Resistive load connected to the output, set to 0 for no load (open circuit).
#define LOAD_OHM 10.0f

#define PI_F 3.14159265358979323846f

typedef struct {
    BB3P_OutputValue output_value;

    // time (ms) when output_value was received
    uint32_t start_time;

    // DAC value when output_value was received, ramp starts from it
    float start_dac;

    // last evaluated DAC value
    float dac;
} output_t;

typedef struct {
    uint8_t flags_output; // BB3P_POWER_FLAG_OUTPUT_...
    output_t u;
    output_t i;
} power_channel_t;

typedef struct {
    scpi_t *scpi_context;
    char *scpi_input_buffer;
    scpi_error_t *scpi_error_queue_data;

    char *total_data;
    size_t total_data_len;

    // Module thread and its synchronization with the caller of transmit().
    // Each transmit() call lends its buffers to the module thread for one
    // frame: frame_ready is released by transmit() when a frame is available,
    // frame_done is released by the module thread when it is finished with it.
    osThreadId_t thread;
    osSemaphoreId_t frame_ready;
    osSemaphoreId_t frame_done;
    volatile int stop;

    uint8_t *frame_in;
    uint8_t *frame_out;
    int frame_length;
    int frame_pos;
    int frame_open; // owned by the module thread

    power_channel_t power_channel; // owned by the module thread
} module_context_t;

void addData(module_context_t *module_context, const char* data, size_t len) {
    if (module_context->total_data == NULL) {
        module_context->total_data = (char*)malloc(len);
    } else {
        module_context->total_data = (char*)realloc((void*)module_context->total_data, module_context->total_data_len + len);
    }
    memcpy(module_context->total_data + module_context->total_data_len, data, len);
    module_context->total_data_len += len;
}

/*
*/

size_t SCPI_Write(scpi_t * context, const char * data, size_t len) {
    module_context_t *module_context = (module_context_t *)context->user_context;

    addData(module_context, data, len);

    return len;
}

scpi_result_t SCPI_Flush(scpi_t * context) {
    (void) context;
    return SCPI_RES_OK;
}

int SCPI_Error(scpi_t * context, int_fast16_t err) {
    module_context_t *module_context = (module_context_t *)context->user_context;

    char data[1024];
    snprintf(data, sizeof(data), "**ERROR: %d, \"%s\"\r\n", (int)err, SCPI_ErrorTranslate(err));
    data[1023] = 0;

    addData(module_context, data, strlen(data));

    return 0;
}

scpi_result_t SCPI_Control(scpi_t * context, scpi_ctrl_name_t ctrl, scpi_reg_val_t val) {
    module_context_t *module_context = (module_context_t *)context->user_context;

    char data[1024];
    if (SCPI_CTRL_SRQ == ctrl) {
        snprintf(data, sizeof(data), "**SRQ: 0x%X (%d)\r\n", val, val);
    } else {
        snprintf(data, sizeof(data), "**CTRL %02x: 0x%X (%d)\r\n", ctrl, val, val);
    }
    data[1023] = 0;

    addData(module_context, data, strlen(data));

    return SCPI_RES_OK;
}

scpi_result_t SCPI_Reset(scpi_t * context) {
    (void) context;
    return SCPI_RES_OK;
}

scpi_result_t SCPI_SystemCommTcpipControlQ(scpi_t * context) {
    (void) context;
    return SCPI_RES_ERR;
}

/*
*/

// Waits until transmit() provides the next frame. Returns 0 if the module is
// being destroyed.
static int wait_frame(module_context_t *module_context) {
    osSemaphoreAcquire(module_context->frame_ready, osWaitForever);
    if (module_context->stop) return 0;
    module_context->frame_pos = 0;
    module_context->frame_open = 1;
    return 1;
}

// Hands the current frame back to transmit(), zero filling the unused rest.
static void complete_frame(module_context_t *module_context) {
    memset(module_context->frame_out + module_context->frame_pos, 0,
        module_context->frame_length - module_context->frame_pos);
    module_context->frame_open = 0;
    osSemaphoreRelease(module_context->frame_done);
}

// Sends data spanning as many frames as needed. The last frame stays open,
// so subsequent sends continue in it; call complete_frame() to send it off.
// Returns 0 if the module is being destroyed.
static int send_data(module_context_t *module_context, const void *data, size_t len) {
    const uint8_t *src = (const uint8_t *)data;
    while (len > 0) {
        if (!module_context->frame_open && !wait_frame(module_context)) return 0;

        size_t available = (size_t)(module_context->frame_length - module_context->frame_pos);
        size_t n = len < available ? len : available;
        memcpy(module_context->frame_out + module_context->frame_pos, src, n);
        module_context->frame_pos += (int)n;
        src += n;
        len -= n;

        if (module_context->frame_pos == module_context->frame_length) {
            complete_frame(module_context);
        }
    }
    return 1;
}

// Sends the assets field (tag, length, data) and completes the last frame.
// Returns 0 if the module is being destroyed.
static int send_assets(module_context_t *module_context) {
    uint16_t tag = BB3P_FIELD_TAG_ASSETS;
    uint32_t assets_length = sizeof(assets);
    if (!send_data(module_context, &tag, sizeof(tag)) ||
        !send_data(module_context, &assets_length, sizeof(assets_length)) ||
        !send_data(module_context, assets, sizeof(assets))) {
        return 0;
    }
    if (module_context->frame_open) complete_frame(module_context);
    return 1;
}

/*
Power channel simulation.
*/

// Waveform functions, same as in BB3+ function generator, t is in [0, 2 * PI).
static float waveform_function(uint32_t waveform, float duty_cycle, float t) {
    switch (waveform) {
    case BB3P_WAVEFORM_SINE:
        return sinf(t);
    case BB3P_WAVEFORM_HALF_RECTIFIED:
        return t < PI_F ? 2.0f * sinf(t) : 0.0f;
    case BB3P_WAVEFORM_FULL_RECTIFIED:
        return 2.0f * sinf(t / 2.0f);
    case BB3P_WAVEFORM_TRIANGLE:
        if (t < PI_F / 2.0f) {
            return t / (PI_F / 2.0f);
        } else if (t < 3.0f * PI_F / 2.0f) {
            return 1.0f - (t - PI_F / 2.0f) / (PI_F / 2.0f);
        } else {
            return -1.0f + (t - 3.0f * PI_F / 2.0f) / (PI_F / 2.0f);
        }
    case BB3P_WAVEFORM_SQUARE:
        return t < PI_F ? 1.0f : -1.0f;
    case BB3P_WAVEFORM_PULSE:
        return t < duty_cycle * 2.0f * PI_F / 100.0f ? 1.0f : -1.0f;
    case BB3P_WAVEFORM_SAWTOOTH:
        return -1.0f + t / PI_F;
    default:
        // BB3P_WAVEFORM_DC (level is in offset), BB3P_WAVEFORM_ARBITRARY (not supported)
        return 0.0f;
    }
}

// Returns DAC value of the output at the given time.
static float evaluate_output(const output_t *output, uint32_t now) {
    const BB3P_OutputValue *value = &output->output_value;
    float t = (now - output->start_time) / 1000.0f;

    float dac;

    if (value->mode == BB3P_OUTPUT_VALUE_MODE_RAMP) {
        float target = (float)value->ramp.value_dac;
        if (t < value->ramp.delay) {
            dac = output->start_dac;
        } else if (value->ramp.duration <= 0 || t >= value->ramp.delay + value->ramp.duration) {
            dac = target;
        } else {
            dac = output->start_dac + (target - output->start_dac) * (t - value->ramp.delay) / value->ramp.duration;
        }
    } else if (value->mode == BB3P_OUTPUT_VALUE_MODE_WAVEFORM) {
        // phase in periods, computed in double to keep precision over time
        double periods = (double)value->waveform.frequency * t + value->waveform.phaseShift / 360.0;
        periods -= floor(periods);
        float phi = (float)(periods * 2.0 * 3.14159265358979323846);
        float f = waveform_function(value->waveform.waveform, value->waveform.dutyCycle, phi);
        dac = (float)value->waveform.offset_dac + (float)value->waveform.amplitude_dac * f / 2.0f;
    } else {
        dac = (float)value->fixed.value_dac;
    }

    if (dac < 0) {
        dac = 0;
    } else if (dac > DAC_MAX) {
        dac = DAC_MAX;
    }

    return dac;
}

static void set_output_value(output_t *output, const BB3P_OutputValue *value, uint32_t now) {
    output->start_dac = output->dac;
    output->start_time = now;
    output->output_value = *value;
}

static void on_power_channel_field(power_channel_t *channel, uint16_t tag, const uint8_t *value, uint32_t value_length, uint32_t now) {
    if (tag == BB3P_FIELD_TAG_POWER_FLAGS_OUTPUT && value_length == sizeof(uint8_t)) {
        channel->flags_output = value[0];
    } else if (tag == BB3P_FIELD_TAG_POWER_U_OUTPUT && value_length == sizeof(BB3P_OutputValue)) {
        BB3P_OutputValue output_value;
        memcpy(&output_value, value, sizeof(output_value));
        set_output_value(&channel->u, &output_value, now);
    } else if (tag == BB3P_FIELD_TAG_POWER_I_OUTPUT && value_length == sizeof(BB3P_OutputValue)) {
        BB3P_OutputValue output_value;
        memcpy(&output_value, value, sizeof(output_value));
        set_output_value(&channel->i, &output_value, now);
    }
}

static int32_t to_mon(float value, float full_scale) {
    float mon = value * MON_MAX / full_scale;
    if (mon < -MON_MAX - 1) {
        return -MON_MAX - 1;
    }
    if (mon > MON_MAX) {
        return MON_MAX;
    }
    return (int32_t)lroundf(mon);
}

/*
Fields exchange.
*/

// Handles fields (tag, length, data) received in the current frame.
// Returns 1 if BB3+ requested assets. If DIB_SYNC is received, *dib_sync is
// set to 1 and *dib_sync_seq to its sequence number.
static int on_frame_received(module_context_t *module_context, uint32_t now, int *dib_sync, uint32_t *dib_sync_seq) {
    const uint8_t *frame = module_context->frame_in;
    uint32_t frame_length = (uint32_t)module_context->frame_length;
    int assets_requested = 0;

    uint32_t pos = 0;
    while (pos + FIELD_HEADER_SIZE <= frame_length) {
        uint16_t tag;
        uint32_t length;
        memcpy(&tag, frame + pos, sizeof(tag));
        memcpy(&length, frame + pos + sizeof(tag), sizeof(length));

        if (tag == BB3P_FIELD_TAG_NONE) {
            break;
        }

        pos += FIELD_HEADER_SIZE;

        if (length > frame_length - pos) {
            break;
        }

        if (tag == BB3P_FIELD_TAG_ASSETS) {
            assets_requested = 1;
        } else if (tag == BB3P_FIELD_TAG_DIB_SYNC && length == sizeof(uint32_t)) {
            *dib_sync = 1;
            memcpy(dib_sync_seq, frame + pos, sizeof(uint32_t));
        } else if (tag >= BB3P_FIELD_TAG_POWER_FLAGS_OUTPUT && tag <= BB3P_FIELD_TAG_POWER_I_MON_DAC) {
            // channel index (u8) is before the field value
            if (length >= sizeof(uint8_t) && frame[pos] == CHANNEL_INDEX) {
                on_power_channel_field(&module_context->power_channel, tag,
                    frame + pos + sizeof(uint8_t), length - sizeof(uint8_t), now);
            }
        }

        pos += length;
    }

    return assets_requested;
}

// Puts channel field (tag, length, channel index, value) in the current frame,
// the field is dropped if it doesn't fit.
static void put_channel_field(module_context_t *module_context, uint16_t tag, const void *value, uint32_t value_length) {
    uint32_t length = sizeof(uint8_t) + value_length;
    if (module_context->frame_pos + FIELD_HEADER_SIZE + length > (uint32_t)module_context->frame_length) {
        return;
    }

    uint8_t channel_index = CHANNEL_INDEX;

    uint8_t *p = module_context->frame_out + module_context->frame_pos;
    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &length, sizeof(length));
    p += sizeof(length);
    memcpy(p, &channel_index, sizeof(channel_index));
    p += sizeof(channel_index);
    memcpy(p, value, value_length);

    module_context->frame_pos += (int)(FIELD_HEADER_SIZE + length);
}

// Puts DIB_SYNC_ACK (module field, i.e. without channel index) in the current
// frame, the field is dropped if it doesn't fit.
static void put_dib_sync_ack(module_context_t *module_context, uint32_t seq) {
    uint16_t tag = BB3P_FIELD_TAG_DIB_SYNC_ACK;
    uint32_t length = sizeof(seq);
    if (module_context->frame_pos + FIELD_HEADER_SIZE + length > (uint32_t)module_context->frame_length) {
        return;
    }

    uint8_t *p = module_context->frame_out + module_context->frame_pos;
    memcpy(p, &tag, sizeof(tag));
    p += sizeof(tag);
    memcpy(p, &length, sizeof(length));
    p += sizeof(length);
    memcpy(p, &seq, sizeof(seq));

    module_context->frame_pos += (int)(FIELD_HEADER_SIZE + length);
}

// Updates simulated outputs and puts power channel state into the current frame.
static void send_power_channel_state(module_context_t *module_context, uint32_t now) {
    power_channel_t *channel = &module_context->power_channel;

    channel->u.dac = evaluate_output(&channel->u, now);
    channel->i.dac = evaluate_output(&channel->i, now);

    float i_max = (channel->flags_output & BB3P_POWER_FLAG_OUTPUT_CURR_RANGE) ? I_MAX_LOW_RANGE : I_MAX;
    float u_set = channel->u.dac * U_MAX / DAC_MAX;
    float i_set = channel->i.dac * i_max / DAC_MAX;

    float u_mon = 0;
    float i_mon = 0;

    uint8_t flags_input = 0;

    flags_input |= BB3P_POWER_FLAG_INPUT_PWRGOOD;

    if (channel->flags_output & BB3P_POWER_FLAG_OUTPUT_OE) {
        if (LOAD_OHM > 0 && u_set / LOAD_OHM > i_set) {
            // load wants more current than the limit
            i_mon = i_set;
            u_mon = i_set * LOAD_OHM;
            flags_input |= BB3P_POWER_FLAG_INPUT_CC_ACTIVE;
        } else {
            u_mon = u_set;
            i_mon = LOAD_OHM > 0 ? u_set / LOAD_OHM : 0;
            flags_input |= BB3P_POWER_FLAG_INPUT_CV_ACTIVE;
        }
    }

    int32_t u_mon_adc = to_mon(u_mon, U_MAX);
    int32_t i_mon_adc = to_mon(i_mon, I_MAX);
    int32_t u_mon_dac_adc = to_mon(u_set, U_MAX);
    int32_t i_mon_dac_adc = to_mon(i_set, I_MAX);

    put_channel_field(module_context, BB3P_FIELD_TAG_POWER_FLAGS_INPUT, &flags_input, sizeof(flags_input));
    put_channel_field(module_context, BB3P_FIELD_TAG_POWER_U_MON, &u_mon_adc, sizeof(u_mon_adc));
    put_channel_field(module_context, BB3P_FIELD_TAG_POWER_I_MON, &i_mon_adc, sizeof(i_mon_adc));
    put_channel_field(module_context, BB3P_FIELD_TAG_POWER_U_MON_DAC, &u_mon_dac_adc, sizeof(u_mon_dac_adc));
    put_channel_field(module_context, BB3P_FIELD_TAG_POWER_I_MON_DAC, &i_mon_dac_adc, sizeof(i_mon_dac_adc));
}

static void module_thread(void *argument) {
    module_context_t *module_context = (module_context_t *)argument;

    // Every frame received from BB3+ is answered with the current power
    // channel state. When BB3+ requests assets (empty assets field in the
    // received frame) the answer is empty and the assets are sent starting in
    // the following frame. DIB_SYNC is acknowledged in the answer to the frame
    // it was received in, all the fields before it are already handled then.
    // TODO: integrate SCPI
    // SCPI_Input(module_context->scpi_context, (const char *)module_context->frame_in, module_context->frame_length);
    while (wait_frame(module_context)) {
        uint32_t now = osKernelGetTickCount();

        int dib_sync = 0;
        uint32_t dib_sync_seq = 0;
        int assets_requested = on_frame_received(module_context, now, &dib_sync, &dib_sync_seq);

        if (!assets_requested) {
            send_power_channel_state(module_context, now);
        }

        if (dib_sync) {
            put_dib_sync_ack(module_context, dib_sync_seq);
        }

        complete_frame(module_context);

        if (assets_requested && !send_assets(module_context)) {
            return;
        }
    }
}

static void *create_module_context() {
    module_context_t *module_context = (module_context_t *)calloc(1, sizeof(module_context_t));

    module_context->scpi_context = (scpi_t *)malloc(sizeof(scpi_t));
    module_context->scpi_context->user_context = module_context;

    module_context->scpi_input_buffer = (char *)malloc(SCPI_INPUT_BUFFER_LENGTH * sizeof(char));
    module_context->scpi_error_queue_data = (scpi_error_t *)malloc(SCPI_ERROR_QUEUE_SIZE * sizeof(scpi_error_t));

    SCPI_Init(
        module_context->scpi_context,
        scpi_commands,
        &scpi_interface,
        scpi_units_def,
        SCPI_IDN1, SCPI_IDN2, SCPI_IDN3, SCPI_IDN4,
        module_context->scpi_input_buffer, SCPI_INPUT_BUFFER_LENGTH,
        module_context->scpi_error_queue_data, SCPI_ERROR_QUEUE_SIZE
    );

    module_context->total_data = NULL;
    module_context->total_data_len = 0;

    module_context->frame_ready = osSemaphoreNew(1, 0, NULL);
    module_context->frame_done = osSemaphoreNew(1, 0, NULL);

    osThreadAttr_t thread_attr = { 0 };
    thread_attr.name = "dcp405";
    thread_attr.attr_bits = osThreadJoinable;
    module_context->thread = osThreadNew(module_thread, module_context, &thread_attr);

    return module_context;
}

static void destroy_module_context(void *module_context_) {
    module_context_t *module_context = (module_context_t *)module_context_;

    module_context->stop = 1;
    osSemaphoreRelease(module_context->frame_ready);
    osThreadJoin(module_context->thread);

    osSemaphoreDelete(module_context->frame_done);
    osSemaphoreDelete(module_context->frame_ready);

    free(module_context->scpi_error_queue_data);
    free(module_context->scpi_input_buffer);
    free(module_context->scpi_context);
    free(module_context);
}

// Lends the given buffers to the module thread for one frame and waits until
// the thread has filled out_data.
static int transmit(void *module_context_, uint8_t* in_data, uint8_t* out_data, int data_length) {
    module_context_t *module_context = (module_context_t *)module_context_;

    module_context->frame_in = in_data;
    module_context->frame_out = out_data;
    module_context->frame_length = data_length;
    osSemaphoreRelease(module_context->frame_ready);
    osSemaphoreAcquire(module_context->frame_done, osWaitForever);
    return 0;
}

#define MODULE_TYPE 10405

static BB3P_DIBModuleLibrary dib_module_library = {
    .module_type = MODULE_TYPE,
    .name = "DCP405 Sim",
    .create_module_context = create_module_context,
    .destroy_module_context = destroy_module_context,
    .transmit = transmit
};

BB3P_DLLEXPORT BB3P_DIBModuleLibrary *BB3P_get_dib_module_library() {
    return &dib_module_library;
}
