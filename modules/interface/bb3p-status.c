/*
    Status of the module channels, see bb3p-status.h. Compiled by including it
    from a module source file after bb3p-status.h.
*/

#include <string.h>

#ifndef BB3P_STATUS_H
#error "include bb3p-status.h before bb3p-status.c"
#endif

typedef struct {
    uint16_t ques_condition;
    uint16_t ques_event;
    uint16_t oper_condition;
    uint16_t oper_event;
} bb3p_channel_status_t;

static bb3p_channel_status_t bb3p_channel_status[BB3P_STATUS_NUM_CHANNELS];

// a condition changed since BB3+ last read the registers
static bool bb3p_status_ques_changed;
static bool bb3p_status_oper_changed;

typedef struct {
    uint8_t type;
    uint8_t channel;
    char text[BB3P_STATUS_EVENT_TEXT_MAX_LENGTH + 1];
} bb3p_status_event_t;

static bb3p_status_event_t bb3p_status_events[BB3P_STATUS_EVENT_QUEUE_SIZE];
static uint8_t bb3p_status_events_head;
static uint8_t bb3p_status_events_count;

static uint16_t bb3p_status_update(uint16_t condition, uint16_t bits, bool on, uint16_t *event, bool *changed) {
    uint16_t new_condition = on ? (uint16_t)(condition | bits) : (uint16_t)(condition & ~bits);
    if (new_condition != condition) {
        // positive transitions are latched
        *event |= (uint16_t)(new_condition & ~condition);
        *changed = true;
    }
    return new_condition;
}

void bb3p_status_set_ques(uint8_t channel, uint16_t bits, bool on) {
    if (channel < BB3P_STATUS_NUM_CHANNELS) {
        bb3p_channel_status_t *status = &bb3p_channel_status[channel];
        status->ques_condition = bb3p_status_update(status->ques_condition, bits, on, &status->ques_event, &bb3p_status_ques_changed);
    }
}

void bb3p_status_set_oper(uint8_t channel, uint16_t bits, bool on) {
    if (channel < BB3P_STATUS_NUM_CHANNELS) {
        bb3p_channel_status_t *status = &bb3p_channel_status[channel];
        status->oper_condition = bb3p_status_update(status->oper_condition, bits, on, &status->oper_event, &bb3p_status_oper_changed);
    }
}

uint16_t bb3p_status_get_ques(uint8_t channel) {
    return channel < BB3P_STATUS_NUM_CHANNELS ? bb3p_channel_status[channel].ques_condition : 0;
}

uint16_t bb3p_status_get_oper(uint8_t channel) {
    return channel < BB3P_STATUS_NUM_CHANNELS ? bb3p_channel_status[channel].oper_condition : 0;
}

void bb3p_status_push_event(uint8_t type, uint8_t channel, const char *text) {
    if (bb3p_status_events_count == BB3P_STATUS_EVENT_QUEUE_SIZE) {
        return;
    }
    uint8_t i = (uint8_t)((bb3p_status_events_head + bb3p_status_events_count) % BB3P_STATUS_EVENT_QUEUE_SIZE);
    bb3p_status_event_t *event = &bb3p_status_events[i];
    event->type = type;
    event->channel = channel;
    strncpy(event->text, text, BB3P_STATUS_EVENT_TEXT_MAX_LENGTH);
    event->text[BB3P_STATUS_EVENT_TEXT_MAX_LENGTH] = 0;
    bb3p_status_events_count++;
}

uint8_t bb3p_status_get_stb(void) {
    return
        (bb3p_status_events_count > 0 ? BB3P_STB_EAV : 0) |
        (bb3p_status_ques_changed ? BB3P_STB_QUES : 0) |
        (bb3p_status_oper_changed ? BB3P_STB_OPER : 0);
}

void bb3p_status_read_channel(uint8_t channel, uint16_t *ques_condition, uint16_t *ques_event, uint16_t *oper_condition, uint16_t *oper_event) {
    if (channel >= BB3P_STATUS_NUM_CHANNELS) {
        *ques_condition = *ques_event = *oper_condition = *oper_event = 0;
        return;
    }

    bb3p_channel_status_t *status = &bb3p_channel_status[channel];
    *ques_condition = status->ques_condition;
    *ques_event = status->ques_event;
    *oper_condition = status->oper_condition;
    *oper_event = status->oper_event;
    status->ques_event = 0;
    status->oper_event = 0;

    // BB3+ reads all the channels at once
    if (channel == BB3P_STATUS_NUM_CHANNELS - 1) {
        bb3p_status_ques_changed = false;
        bb3p_status_oper_changed = false;
    }
}

bool bb3p_status_pop_event(uint8_t *type, uint8_t *channel, char *text, uint32_t text_size) {
    if (bb3p_status_events_count == 0) {
        return false;
    }
    bb3p_status_event_t *event = &bb3p_status_events[bb3p_status_events_head];
    *type = event->type;
    *channel = event->channel;
    if (text_size > 0) {
        strncpy(text, event->text, text_size - 1);
        text[text_size - 1] = 0;
    }
    bb3p_status_events_head = (uint8_t)((bb3p_status_events_head + 1) % BB3P_STATUS_EVENT_QUEUE_SIZE);
    bb3p_status_events_count--;
    return true;
}

void bb3p_status_reset(void) {
    bb3p_status_events_head = 0;
    bb3p_status_events_count = 0;
}
