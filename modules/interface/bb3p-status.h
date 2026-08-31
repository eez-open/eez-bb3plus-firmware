#ifndef BB3P_STATUS_H
#define BB3P_STATUS_H

/*
    Status of the module channels, as BB3+ reads it (see "Status and events"
    in bb3p-dib-module.h), shared by the DIB module firmwares:

    - per channel the QUEStionable and OPERation condition registers (the
      bits are the BB3 INSTrument summary bits, BB3P_QUES_... and
      BB3P_OPER_...) and the event registers, which latch the condition bits
      that went from 0 to 1, so BB3+ sees a short trip between its polls,

    - the event queue (separate from the SCPI error queue) with the events
      for the BB3+ event log, GUI and beeper, e.g. "OCP tripped".

    The module sets the condition bits and pushes the events from its main
    loop. Its SCPI handlers of the internal status commands use the read
    functions:

        *STB?                          bb3p_status_get_stb()
        STATus:INSTrument:ISUMmary?    bb3p_status_read_channel(), for every channel
        SYSTem:EVENt?                  bb3p_status_pop_event()

    Compiled by including bb3p-status.c from a module source file, after
    defining BB3P_STATUS_NUM_CHANNELS (the number of the module channels).
*/

#include <stdbool.h>
#include <stdint.h>

#include "bb3p-dib-module.h"

#ifndef BB3P_STATUS_NUM_CHANNELS
#error "define BB3P_STATUS_NUM_CHANNELS before including bb3p-status.h"
#endif

// events kept until BB3+ reads them, more are dropped
#ifndef BB3P_STATUS_EVENT_QUEUE_SIZE
#define BB3P_STATUS_EVENT_QUEUE_SIZE 8
#endif

#define BB3P_STATUS_EVENT_TEXT_MAX_LENGTH 31

// Sets (on) or clears the condition bits of the channel.
void bb3p_status_set_ques(uint8_t channel, uint16_t bits, bool on);
void bb3p_status_set_oper(uint8_t channel, uint16_t bits, bool on);

uint16_t bb3p_status_get_ques(uint8_t channel);
uint16_t bb3p_status_get_oper(uint8_t channel);

// Pushes the event (BB3P_EVENT_TYPE_...) of the channel (BB3P_SCPI_NO_CHANNEL
// for the module), the text is without the channel, BB3+ adds it.
void bb3p_status_push_event(uint8_t type, uint8_t channel, const char *text);

// Status byte (BB3P_STB_...)
uint8_t bb3p_status_get_stb(void);

// The condition and event registers of the channel, the event registers are
// cleared.
void bb3p_status_read_channel(uint8_t channel, uint16_t *ques_condition, uint16_t *ques_event, uint16_t *oper_condition, uint16_t *oper_event);

// The oldest event, false if there is none.
bool bb3p_status_pop_event(uint8_t *type, uint8_t *channel, char *text, uint32_t text_size);

// *RST: the event queue is cleared (the conditions stay, they follow the
// channel state).
void bb3p_status_reset(void);

#endif // BB3P_STATUS_H
