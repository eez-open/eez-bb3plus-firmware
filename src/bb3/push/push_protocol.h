/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/*
    Push port protocol, used by BB3+ (push.h) and by its clients (BenchKick).
    No dependencies, so a client can include it.

    PUSH PORT

    TCP port PUSH_PORT, for the clients that want the data BB3+ sends by itself: the debug log,
    the module fields, the samples of the sampled module fields and the display.

    - Up to MAX_CLIENTS connections at the same time.
    - Each connection has its own SCPI context and its own subscriptions, which end with the connection.
    - The port is open while the Ethernet is enabled.

    SLOTS

    - 1 - 5: the modules.
    - 0: BB3+ itself (bb3/bb3_fields.h). Its own fields, as the module fields are, e.g. "din",
      the digital inputs DIN1 - DIN3 as a sampled bit field. The slot 0 is there only if BB3+
      has fields (the CM5 has none yet).

    CLIENT TO BB3+

    SCPI command lines, as on the SCPI port.

    BB3+ TO CLIENT

    Frames, little endian:

        u32 length    of the type and the payload
        u8  type      FRAME_...
            payload

    The SCPI frames are always queued. A debug log record is dropped (and counted) while too much
    data waits to be sent to the client.

    ----------------------------------------------------------------------------------------------
    FRAME_SCPI_OUTPUT

    The output of the SCPI context, as on the SCPI port: the query results, the "**ERROR ..." and
    "**SRQ ..." lines.

    ----------------------------------------------------------------------------------------------
    FRAME_SCPI_DONE

    A command line is executed. One for every line the client sent, in their order, after the
    output of the line.

        u32 duration     microseconds
        u16 count        number of errors
        i16 errors[]     SCPI error codes

    ----------------------------------------------------------------------------------------------
    FRAME_LOG

    A debug log record (bb3/debug_log.h): the JSON line without the line terminator.

    ----------------------------------------------------------------------------------------------
    FRAME_DROPPED

    What was not sent since the last FRAME_DROPPED, because the client didn't read it fast enough.
    It comes before the next record or samples sent.

        u32 records      number of debug log records
        u32 samples      number of samples

    ----------------------------------------------------------------------------------------------
    FRAME_FIELD_CATALOG

    The module in a slot (or BB3+) and its fields, JSON:

        {
            "slot": 1,
            "state": "ok",
            "moduleType": 39322,
            "moduleName": "DCP405+",
            "moduleBrand": "Envox",
            "firmwareVersion": "1.0",
            "serialNumber": "..",
            "slotLabel": "DCP405+ #1",
            "slotColor": "Dark=#..;Light=#..;..",
            "fields": [
                { "index": 0, "name": "ch_u_set", "type": 11, "flags": 1, "size": 4, "unit": 1, "maxSampleRate": 0, "channel": 0 },
                ...,
                { "index": 7, "name": "ch_u_mon", ..., "flags": 2, ..., "label": "U", "bits": 0, "color": "Dark=#..;..", "channelLabel": "Ch1", "channelColor": "Dark=#..;.." },
                ...
            ]
        }

    - slot: 0 - 5.
    - state: "empty" (no module), "not started" (the module didn't answer, e.g. it has no
      firmware), "ok" or "error" (the slot is in error). The module and its fields are there
      only in "ok" and "error".
    - slotLabel: the user's label of the slot or its default.
    - slotColor: the color BB3+ draws the slot with.
    - type and flags: bb3_field_type_t and BB3_FIELD_FLAG_... of bb3-protocol.h.
    - unit: the eez Unit (255: none).
    - channel: the module channel index of a sampled field or a field with a tracking role.
    - A sampled field (BB3_FIELD_FLAG_SAMPLED) also has:
        - label and color: from the module,
        - bits: the number of bits of a bit field, 0 for the other fields,
        - channelLabel: the user's label of its channel (or its default),
        - channelColor: the color BB3+ draws the channel with,
        - pinLabels (a bit field only): the user's label (or its default) of each pin, the
          first is bit 0.
    - A color is its value in each BB3+ theme, in their order: "<theme>=#RRGGBB" or #RRGGBBAA,
      separated by ";".

    The slot 0 has the state "ok", no moduleType, "moduleName": "BB3+", the BB3+ brand, firmware
    version and serial number, "slotLabel": "BB3+" and one color for the slot, its fields and
    channels. The din field has the label "DIN", the channel label "DIN" and the pin labels of
    the inputs it samples ("DIN1", ...), one bit per input.

    ----------------------------------------------------------------------------------------------
    FRAME_FIELD_VALUES

    The values of the module fields of a slot.

        u8  slot         0 - 5
        u16 count
        count x {
            u16 index    field index
            u8  size
            size bytes   the value (the field type, little endian)
        }

    ----------------------------------------------------------------------------------------------
    FRAME_SAMPLES

    The samples of a sampled module field at the period of the subscription.

        u8  slot         0 - 5
        u16 index        field index
        u8  generation
        u32 sample       the number of the first sample
        f32 period       seconds per sample
        u32 count
        f32 values[count]

    BB3+ takes the readings of the module in blocks of n readings: n is the whole number of
    readings nearest to the subscription period, one fewer if that is more than 1 % longer than
    the period (the clock of the module), at least 1. So every reading if the module doesn't read
    faster.

    Sample k is the block of the readings k * n to (k + 1) * n - 1 of the module stream: their
    average, or, of a bit field, the reading nearest to the middle of the block (the bits are not
    averaged).

    - A jump in the sample number is a gap: the module lost all the readings of the blocks, they
      were not valid, or BB3+ dropped the samples (see FRAME_DROPPED).
    - A block with some readings lost is the average of the others.
    - A new generation is a new start: the stream of the module started again (e.g. its period
      changed) or n changed (e.g. a new subscription period). A client never gets the same
      generation of a field twice in a row.

    ----------------------------------------------------------------------------------------------
    FRAME_SAMPLES_RANGE

    The full range of the values of a sampled module field: what its stream can carry with the
    range and the calibration of the module in use.

        u8  slot         0 - 5
        u16 index        field index
        f32 min
        f32 max

    It comes before the first FRAME_SAMPLES of a subscription, and before the samples whose range
    is not the one sent last (e.g. the module switched the range of an input).

    ----------------------------------------------------------------------------------------------
    FRAME_SAMPLES_TIME

    The time of a position in the samples of a subscription.

        u8  slot         0 - 5
        u16 index        field index
        u8  generation   of the FRAME_SAMPLES
        f64 time         seconds of the BB3+ time: a monotonic clock from an arbitrary point,
                         the same for all the slots
        f64 sample       the position: sample k spans k to k + 1, the numbers of FRAME_SAMPLES,
                         not wrapped at 2^32

    The position is where the stream was at a sync pulse, the time is when BB3+ made the pulse.

    Each module samples on its own clock, so a client places the samples of all the slots by these
    times, not by when they arrive:
    - the middle of sample k (k + 0.5) on a line through the times of the subscription (its slope
      is the period on the BB3+ clock),
    - and the BB3+ time with one offset for all the slots on the time axis of the client.

    A module reading spans its period (the stream position of FIELD_SYNC), the average of a block
    is at its middle. A reading of BB3+ itself is taken in the middle of its period.

    A time can come before the first FRAME_SAMPLES of its generation. None comes while there are
    no sync pulses (see SUBScribe:SAMPles).

    ----------------------------------------------------------------------------------------------
    FRAME_DISPLAY

    A frame of the display.

        u16 width        of the display, 800
        u16 height       of the display, 480
        u32 frame        the number of the frame, it grows with every new frame
        u8  flags        DISPLAY_FLAG_...
        u16 count
        count x {
            u16 x
            u16 y
            u16 w
            u16 h
            u8  encoding DISPLAY_ENCODING_...
            u32 size
            size bytes   the data
        }

    The rectangles of the display that differ from the frame sent before, all of the display in
    the first frame of a subscription. The client keeps the image of the display and copies the
    rectangles into it. A frame can have no rectangle (only the flags changed). The simulator
    sends only its display, not the front panel around it.

    ----------------------------------------------------------------------------------------------
    FRAME_HISTORY_DATA

    The answer to a SENSe:HISTory:REQuest or SENSe:HISTory:RECording:REQuest command.

        u32 id           of the command
        i16 error        SCPI error code, 0: none
        u32 count        number of segments
        count x {
            f64 time     UTC, seconds since 1970: the start of the first point
            f64 period   seconds of a point
            u32 count    number of points
            u8  kind     HISTORY_...
            the points, one after another:
                HISTORY_SAMPLES: f32 value, a sample (of a bit field its bits)
                HISTORY_RECORDS: f32 min, f32 max, f32 avg, f32 valid (the seconds with
                valid readings): of more samples, or of the readings of a sample with a
                period of 0.1 s or longer. Of a bit field min is the AND of the values, max
                the OR and avg is NAN.
        }

    The segments are in the order of their time. The points of a segment follow each other
    without a gap. The next segment starts where the last one ended if nothing is missing.

    ----------------------------------------------------------------------------------------------
    FRAME_HISTORY_STATISTICS

    The answer to a SENSe:HISTory:REQuest:STATistics or SENSe:HISTory:RECording:REQuest:STATistics
    command.

        u32 id           of the command
        i16 error        SCPI error code, 0: none
        u8  partial      1: the values from the 6th one on are not measured yet, they come in
                         another frame. 0: the last frame
        21 x f64         as SENSe:HISTory:STATistics?, NAN for a value that is not there

    ----------------------------------------------------------------------------------------------
    HISTORY

    SENSe:HISTory:REQuest <id>, <source>, <field>, <from>, <to>[, <points>]
        As SENSe:HISTory:DATA?, with up to 1000000 points (default 1000), but the command
        doesn't wait: the answer is a FRAME_HISTORY_DATA with the id, after its FRAME_SCPI_DONE or
        before it. The answers come in the order of the commands. Only on a push port connection.

    SENSe:HISTory:RECording:REQuest <id>, <recording>, <source>, <field>, <from>, <to>[, <points>]
        The same as SENSe:HISTory:RECording:DATA?, of the samples of a recording.

    SENSe:HISTory:REQuest:STATistics <id>, <source>, <field>, <from>, <to>[, <samples>]
        As SENSe:HISTory:STATistics?, but it doesn't hold up the other commands while many samples
        are measured: the answer is a FRAME_HISTORY_STATISTICS with the id, or two of them if it
        takes long. Only on a push port connection.

    SENSe:HISTory:REQuest:STATistics:ABORt <id>
        Stops a SENSe:HISTory:REQuest:STATistics or SENSe:HISTory:RECording:REQuest:STATistics of
        the connection: no more answers come. No error if it is finished already.

    SENSe:HISTory:RECording:REQuest:STATistics <id>, <recording>, <source>, <field>, <from>, <to>[, <samples>]
        The same as SENSe:HISTory:RECording:STATistics?, of the samples of a recording.

    ----------------------------------------------------------------------------------------------
    SUBSCRIPTION COMMANDS

    The SUBScribe commands are accepted only on a push port connection
    (SCPI_ERROR_PUSH_PORT_ONLY on the other contexts).

    SUBScribe:LOG <level>
        The debug log records up to the level (0 - 4, 0: none, see debug_log::Level) are sent as
        FRAME_LOG, independent of the level of the debug log file. The first record is "Debug log
        subscribed" with the firmware version and the level.

    SUBScribe:LOG?
        The level of this connection.

    SUBScribe:FIELds <interval>
        The module fields of all the slots: the FRAME_FIELD_CATALOG of each slot with all its
        values (FRAME_FIELD_VALUES), then, at most every interval milliseconds (10 - 10000), the
        values that changed. 0: none.
        A slot whose state changes, whose module is reloaded (its new firmware has other fields)
        or whose labels or colors change gets its catalog and all its values again.

    SUBScribe:FIELds?
        The interval of this connection.

    SUBScribe:SAMPles <slot>, <field>, <period>
        The samples of the sampled module field (its name) of the module in the slot, as
        FRAME_SAMPLES: the averages of the readings in the period. 0: the subscription ends.
        - The module reads the field at least every period seconds, up to its max sample rate:
          the shortest period of all the subscriptions, the YT history and the data logging.
          While the data logging records, its period stays.
        - Up to MAX_SAMPLE_SUBSCRIPTIONS fields per connection.
        - The subscriptions of a slot end when its module is reloaded (a new catalog comes).
        - The slot 0 (BB3+ itself) reads a field only while a subscription needs it, at the
          shortest period of them (up to the max sample rate).
        - While there are subscriptions of the modules, BB3+ makes a sync pulse every second
          (sooner while a subscription has no FRAME_SAMPLES_TIME of its generation yet). The SYNC
          record goes to all the started modules. The data logging makes its own pulses too.
          Each pulse gives the FRAME_SAMPLES_TIME of each subscription.

    SUBScribe:SAMPles? <slot>, <field>
        The period of the subscription, 0 if none.

    SUBScribe:DISPlay <fps>
        The display as FRAME_DISPLAY, at most fps (1 - MAX_DISPLAY_FPS) frames per second.
        0: none. The first frame is all of the display, then the parts that changed. BB3+ sends
        the newest frame, and only when the connection has taken the frame before: a slow
        connection gets fewer frames, never old ones.

    SUBScribe:DISPlay?
        The fps of this connection.

    SUBScribe:CLEar
        All the subscriptions of this connection end.
*/

#pragma once

#include <stdint.h>

namespace eez {
namespace push {

static const uint16_t PUSH_PORT = 5026;
static const int MAX_CLIENTS = 4;

// u32 length and u8 type
static const int FRAME_HEADER_SIZE = 5;

enum FrameType {
    FRAME_SCPI_OUTPUT = 1,
    FRAME_SCPI_DONE = 2,
    FRAME_LOG = 3,
    FRAME_DROPPED = 4,
    FRAME_FIELD_CATALOG = 5,
    FRAME_FIELD_VALUES = 6,
    FRAME_SAMPLES = 7,
    FRAME_SAMPLES_RANGE = 8,
    FRAME_DISPLAY = 9,
    FRAME_SAMPLES_TIME = 10,
    FRAME_HISTORY_DATA = 11,
    FRAME_HISTORY_STATISTICS = 12
};

// FRAME_HISTORY_DATA: the kinds of a segment, the header before the segments and the
// header of a segment before its points
static const uint8_t HISTORY_SAMPLES = 0;
static const uint8_t HISTORY_RECORDS = 1;
static const int HISTORY_DATA_HEADER_SIZE = 10;
static const int HISTORY_SEGMENT_HEADER_SIZE = 21;

// SUBScribe:FIELds interval limits, milliseconds
static const int MIN_FIELDS_INTERVAL = 10;
static const int MAX_FIELDS_INTERVAL = 10000;

// SUBScribe:SAMPles: the longest period (seconds) and the number of fields
// per connection
static const float MAX_SAMPLES_PERIOD = 300.0f;
static const int MAX_SAMPLE_SUBSCRIPTIONS = 32;

// FRAME_SAMPLES: the header before the values
static const int SAMPLES_HEADER_SIZE = 16;

// FRAME_SAMPLES_RANGE: the payload
static const int SAMPLES_RANGE_SIZE = 11;

// FRAME_SAMPLES_TIME: the payload
static const int SAMPLES_TIME_SIZE = 20;

// SUBScribe:DISPlay: the most frames per second
static const int MAX_DISPLAY_FPS = 60;

// FRAME_DISPLAY: the header before the rectangles, the header of a rectangle
// before its data
static const int DISPLAY_HEADER_SIZE = 11;
static const int DISPLAY_RECT_HEADER_SIZE = 13;

// FRAME_DISPLAY: flags
static const uint8_t DISPLAY_FLAG_ON = 1 << 0;

// FRAME_DISPLAY: encodings of a rectangle, BB3+ sends the shorter
enum DisplayEncoding {
    // w * h pixels of 3 bytes (R, G, B), row by row
    DISPLAY_ENCODING_RAW = 0,
    // a QOI image (https://qoiformat.org) of w x h pixels, 3 channels: the
    // whole file, with the header and the end marker
    DISPLAY_ENCODING_QOI = 1
};

} // namespace push
} // namespace eez
