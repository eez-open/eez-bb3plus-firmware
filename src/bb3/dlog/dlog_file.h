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

#pragma once

/* DLOG file format, version 2

BB3+ writes and reads only version 2 (version 1 was written by the old BB3
firmware). All the numbers are little endian.

Header

OFFSET  TYPE  DESCRIPTION
0       U32   MAGIC1 = 0x2D5A4545 ("EEZ-")
4       U32   MAGIC2 = 0x474F4C44 ("DLOG")
8       U16   VERSION = 2
10      U16   number of columns
12      U32   data offset: where the rows start, a multiple of 4
16            meta fields, up to a U16 0

Meta field

U16    field length, with this length and the ID
U8     field ID (enum Fields)
U8     only the Y axis fields (FIELD_ID_Y_..., not FIELD_ID_Y_SCALE_TYPE): 0
       for the default Y axis, 1 .. number of columns for the Y axis of a
       column
...    value: U8, U16, U32, float, double or the characters of a string (no
       terminator)

A column field is written only if it differs from the default Y axis, so a
reader starts each column as a copy of the default Y axis. A reader skips the
fields it doesn't know (e.g. FIELD_ID_CHANNEL_MODULE_TYPE and _REVISION, which
the old BB3 firmware wrote).

The columns of a recording from the modules have the parts of their names
and their colors (FIELD_ID_Y_MODULE .. FIELD_ID_Y_CHANNEL_COLOR); the viewer
makes the name it shows from them. A column of BB3+ itself (the inputs
DIN1 - DIN3) has all of them but FIELD_ID_Y_SLOT, its module and slot label
are "BB3+". A recording logged with
SENSe:DLOG:TRACe[:DATA] has none of them. A color is the color of each theme
of BB3+, by the theme name: "Dark=#F8B440;Light=#A05C00;Legacy=#F8C858".

View and analysis metadata (written by EEZ Studio, reserved for future BB3+
support; BB3+ Reader currently skips these fields):
- Per-column (with Y axis index 1..N):
  - FIELD_ID_Y_HIDDEN (47): U8 (0 - visible, 1 - hidden)
  - FIELD_ID_Y_CUSTOM_COLOR (48): UTF-8 string ("#RRGGBB")
  - FIELD_ID_Y_MEASUREMENTS (49): U32 bitmask of enabled measurements:
      bit 0=mean, 1=rms, 2=acrms, 3=max, 4=min, 5=pkpk, 6=top, 7=base,
      8=amplitude, 9=overshoot, 10=undershoot, 11=freq, 12=period,
      13=rise, 14=fall, 15=pwidth, 16=nwidth, 17=pduty, 18=nduty
- Global view/analysis state (no Y axis index):
  - FIELD_ID_VIEW_X_SPAN (60): double, visible zoomed time span (s); <=0 full
  - FIELD_ID_VIEW_X_END (61): double, visible zoomed time window end (s)
  - FIELD_ID_VIEW_OPTIONS (62): U8 flags (bit0=alignAxes, bit1=showOptions,
      bit2=channelColors), U8 readoutSize (px)
  - FIELD_ID_VIEW_Y_AXIS (63): repeatable per axis: U8 unit (Unit enum or
      254 for digital bits), U8 flags (bits0..1=mode [0=full,1=auto,2=grow,
      3=fixed], bit2=includeZero, bit3=side [0=left,1=right],
      bit4=hasEnteredRange), double min, double max [, double enteredMin,
      double enteredMax]
  - FIELD_ID_MARKERS (64): U8 flags (bit0=markersX, bit1=markersY,
      bit2=hasX1, bit3=hasX2, bit4=hasY1, bit5=hasY2), U16 markerTraceColumn
      (1-based, 0=default), double x1, double x2, double y1, double y2
  - FIELD_ID_SPECTRUM (65): U8 flags (bit0=shown, bit1=view [0=spectrum,
      1=harmonics], bit2=scale [0=db,1=linear], bit3=axis [0=log,1=linear],
      bit4=range [0=all,1=harmonics], bit5=iecSmoothing, bit6=thdOf
      [0=fundamental,1=total]), U8 window (0=hann, 1=flat-top,
      2=blackman-harris, 3=rectangular), U8 method (0=fft, 1=sync, 2=iec),
      U8 iecValue (0=subgroup, 1=group, 2=harmonic), U8 average (0=off,
      1=exp4, 2=exp16, 3=exp64, 4=linear4, 5=linear16, 6=linear64, 7=peak),
      U8 limitClass (0=off, 1=A, 2=B, 3=C, 4=D), U16 sourceColumn (1-based,
      0=default), U16 limitVoltageColumn (1-based, 0=default),
      U16 harmonics, float height (0.15..0.85), double fundamental,
      double limitPower, double limitPowerFactor

Rows

From the data offset, FIELD_ID_DATA_SIZE rows of the same size. A row is the
columns in order:
- the validity bit first, if FIELD_ID_DATA_CONTAINS_SAMPLE_VALIDITY_BIT is 1
  (1 - the row has valid samples, 0 - not)
- DATA_TYPE_BIT: 1 bit, from the most significant bit of a byte down; the
  following bit columns fill the same byte
- the other types start at the next byte: DATA_TYPE_FLOAT 4 bytes,
  DATA_TYPE_DOUBLE 8 bytes (Studio), DATA_TYPE_INT16_BE 2 bytes,
  DATA_TYPE_INT24_BE 3 bytes (big endian, value =
  transform offset + transform scale * the integer)
A row ends at the end of a byte.

Bookmarks

After the rows, if FIELD_ID_BOOKMARKS_SIZE (N) is not 0:
- N + 1 index entries of 8 bytes: U32 row, U32 offset of the text (the last
  entry has row 0 and the total length of the texts)
- the texts, one after another, without terminators: text i goes from offset
  i to offset i + 1

At the end of a recording BB3+ writes the final duration, the data size, the
bookmarks size and the X axis step (the period of the rows) again, at the
offsets the Writer remembers.
*/

#include <eez/conf-internal.h>

#include <stdint.h>

#include <string>

#include <eez/core/unit.h>

namespace eez {
namespace dlog_file {

static const uint16_t VERSION = 2;

// the header before the meta fields
static const uint32_t HEADER_SIZE = 16;

static const int MAX_COMMENT_LENGTH = 128;

enum Fields {
    FIELD_ID_COMMENT = 1,

    FIELD_ID_START_TIME = 2,
    FIELD_ID_DURATION = 3,

    // If this field is equal to 1 then the first bit of the each row data
    // tells us if that row contains valid sample data  (1 - valid, 0 - invalid).
    // Default is 0.
    FIELD_ID_DATA_CONTAINS_SAMPLE_VALIDITY_BIT = 4,

    FIELD_ID_DATA_SIZE = 5, // no. of data rows

    FIELD_ID_BOOKMARKS_SIZE = 6, // no. of bookmarks

    FIELD_ID_X_UNIT = 10,
    FIELD_ID_X_STEP = 11,
    FIELD_ID_X_RANGE_MIN = 12,
    FIELD_ID_X_RANGE_MAX = 13,
    FIELD_ID_X_LABEL = 14,
    FIELD_ID_X_SCALE_TYPE = 15, // 0 - linear, 1 - logarithmic

    FIELD_ID_Y_UNIT = 30,
    FIELD_ID_Y_DATA_TYPE = 31, // default is DATA_TYPE_FLOAT
    FIELD_ID_Y_RANGE_MIN = 32,
    FIELD_ID_Y_RANGE_MAX = 33,
    FIELD_ID_Y_LABEL = 34, // the item label: "U", "AIN1", "DIN3"
    FIELD_ID_Y_SCALE_TYPE = 36, // 0 - linear, 1 - logarithmic, without the Y axis index
    FIELD_ID_Y_TRANSFORM_OFFSET = 37, // default is 0.0
    FIELD_ID_Y_TRANSFORM_SCALE = 38, // default is 1.0
    FIELD_ID_Y_MODULE = 39, // string, the module name: "DCP405+"
    FIELD_ID_Y_SLOT = 40, // U8, the slot, from 1 (none for a column of BB3+ itself)
    FIELD_ID_Y_CHANNEL = 41, // U8, the module channel, from 1 (with the slot: (@scc))
    FIELD_ID_Y_SLOT_LABEL = 42, // string, the user's slot label (or its default) at the start
    FIELD_ID_Y_CHANNEL_LABEL = 43, // string, the user's channel label (or its default) at the start
    FIELD_ID_Y_PIN_LABEL = 44, // string, the user's pin label (or its default) of a bit column
    FIELD_ID_Y_COLOR = 45, // string, the color of the field (from the module) per theme
    FIELD_ID_Y_CHANNEL_COLOR = 46, // string, the color BB3+ draws the channel with, per theme
    // Extended view/analysis per-column fields (used by EEZ Studio; reserved for BB3+):
    // FIELD_ID_Y_HIDDEN = 47, // U8: 0 - visible, 1 - hidden
    // FIELD_ID_Y_CUSTOM_COLOR = 48, // string: user-chosen color override ("#RRGGBB")
    // FIELD_ID_Y_MEASUREMENTS = 49, // U32 bitmask of enabled measurements
    FIELD_ID_Y_LAST_FIELD,

    // written by the old BB3 firmware, not by BB3+, readers skip them: the
    // power channel index + 1 of a column (35) and the module of each PSU
    // channel (50, 51)
    FIELD_ID_Y_CHANNEL_INDEX = 35,
    FIELD_ID_CHANNEL_MODULE_TYPE = 50,
    FIELD_ID_CHANNEL_MODULE_REVISION = 51,

    // Extended view/analysis global fields (used by EEZ Studio; reserved for BB3+, skipped by Reader):
    // FIELD_ID_VIEW_X_SPAN = 60, // double: visible zoomed time span (s); <= 0 means full span
    // FIELD_ID_VIEW_X_END = 61, // double: visible zoomed time window end (s)
    // FIELD_ID_VIEW_OPTIONS = 62, // U8 flags, U8 readoutSize
    // FIELD_ID_VIEW_Y_AXIS = 63, // repeatable: U8 unit (or 254=bits), U8 flags, f64 min, f64 max [, f64 enteredMin, f64 enteredMax]
    // FIELD_ID_MARKERS = 64, // U8 flags, U16 markerTraceColumn, f64 x1, f64 x2, f64 y1, f64 y2
    // FIELD_ID_SPECTRUM = 65, // spectrum / harmonics analysis configuration
};

enum DataType {
    DATA_TYPE_BIT, // supported
    DATA_TYPE_INT8,
    DATA_TYPE_UINT8,
    DATA_TYPE_INT16,
    DATA_TYPE_INT16_BE, // supported
    DATA_TYPE_UINT16,
    DATA_TYPE_UINT16_BE,
    DATA_TYPE_INT24,
    DATA_TYPE_INT24_BE, // supported
    DATA_TYPE_UINT24,
    DATA_TYPE_UINT24_BE,
    DATA_TYPE_INT32,
    DATA_TYPE_INT32_BE,
    DATA_TYPE_UINT32,
    DATA_TYPE_UINT32_BE,
    DATA_TYPE_INT64,
    DATA_TYPE_INT64_BE,
    DATA_TYPE_UINT64,
    DATA_TYPE_UINT64_BE,
    DATA_TYPE_FLOAT, // supported
    DATA_TYPE_FLOAT_BE,
    DATA_TYPE_DOUBLE,
    DATA_TYPE_DOUBLE_BE,
};

// The text up to the size, not in the middle of a character (UTF-8).
std::string cutText(const std::string &text, size_t size);

static const size_t MAX_BOOKMARK_TEXT_LEN = 25;
static const size_t NUM_BYTES_PER_BOOKMARK_IN_INDEX = 8;

struct Range {
    float min;
    float max;
};

static const int MAX_LABEL_LENGTH = 32;

enum ScaleType {
    SCALE_LINEAR,
    SCALE_LOGARITHMIC
};

struct XAxis {
    Unit unit;
    float step;
	ScaleType scaleType;
    Range range;
    char label[MAX_LABEL_LENGTH + 1] = {0};
};

// a color per theme, see FIELD_ID_Y_COLOR
static const int MAX_COLOR_LENGTH = 127;

struct YAxis {
    Unit unit;
    DataType dataType;
    Range range;
    char label[MAX_LABEL_LENGTH + 1] = {0};
    double transformOffset;
    double transformScale;

    // the parts of the name and the colors of a column from a module or BB3+
    // itself (empty, 0 for the other columns)
    char module[MAX_LABEL_LENGTH + 1] = {0};
    // from 1, 0 for BB3+ itself
    uint8_t slot = 0;
    uint8_t channel = 0;
    char slotLabel[MAX_LABEL_LENGTH + 1] = {0};
    char channelLabel[MAX_LABEL_LENGTH + 1] = {0};
    char pinLabel[MAX_LABEL_LENGTH + 1] = {0};
    char color[MAX_COLOR_LENGTH + 1] = {0};
    char channelColor[MAX_COLOR_LENGTH + 1] = {0};
};

struct Parameters {
    char comment[MAX_COMMENT_LENGTH + 1];

    uint32_t startTime;
    double finalDuration;

    bool dataContainsSampleValidityBit;

    XAxis xAxis;

    // the default Y axis (index 0 in the file)
    YAxis yAxis;
    ScaleType yAxisScaleType;

    uint8_t numYAxes;
    YAxis yAxes[MAX_NUM_OF_Y_AXES];

    // the period of the rows, the duration asked for
    float period;
    float duration;

	uint32_t dataSize;
    uint32_t bookmarksSize;

    // A new column for SCPI (SENSe:DLOG:TRACe:Y...): a copy of the default Y
    // axis, but with an unknown unit and float values.
    void initYAxis(int yAxisIndex);
};

struct Writer {
public:
    Writer();

    void setBuffer(uint8_t *buffer, uint32_t bufferSize);

    void reset();

    void writeFileHeaderAndMetaFields(const Parameters &parameters);

    void writeBit(int bit);
    void writeUint8(uint8_t value);
    void writeUint16(uint16_t value);
    void writeUint32(uint32_t value);
    void writeFloat(float value);
    void writeDouble(double value);

    void flushBits();

    // bytes written since reset (the buffer is a ring of the last bufferSize
    // bytes)
    uint32_t getBufferIndex() { return m_bufferIndex; }
    uint32_t getDataOffset() { return m_dataOffset; }
    uint32_t getFinalDurationFieldOffset() { return m_finalDurationFieldOffset; }
    uint32_t getXAxisStepFieldOffset() { return m_xAxisStepFieldOffset; }
    uint32_t getDataSizeFieldOffset() { return m_dataSizeFieldOffset; };
    uint32_t getBookmarksSizeFieldOffset() { return m_bookmarksSizeFieldOffset; };

private:
    uint8_t *m_buffer;
    uint32_t m_bufferSize;
    uint32_t m_bufferIndex = 0;
    uint8_t m_bitMask = 0;
    uint8_t m_bits = 0;
    uint32_t m_dataOffset = 0;
    uint32_t m_finalDurationFieldOffset = 0;
    uint32_t m_xAxisStepFieldOffset = 0;
    uint32_t m_dataSizeFieldOffset = 0;
    uint32_t m_bookmarksSizeFieldOffset = 0;

    void writeUint8Field(uint8_t id, uint8_t value);
    void writeUint8FieldWithIndex(uint8_t id, uint8_t value, uint8_t index);
    void writeUint32Field(uint8_t id, uint32_t value);
    void writeFloatField(uint8_t id, float value);
    void writeFloatFieldWithIndex(uint8_t id, float value, uint8_t index);
    void writeDoubleField(uint8_t id, double value);
    void writeDoubleFieldWithIndex(uint8_t id, double value, uint8_t index);
    void writeStringField(uint8_t id, const char *str);
    void writeStringFieldWithIndex(uint8_t id, const char *str, uint8_t index);
};

struct Reader {
public:
    explicit Reader(const uint8_t *buffer);

    // The header (HEADER_SIZE bytes in the buffer): false if it is not a DLOG
    // version 2 file. The meta fields go up to getDataOffset().
    bool readHeader();

    // The meta fields, the buffer must have the file up to getDataOffset().
    // False if they are not valid.
    bool readMetaFields(Parameters &parameters);

    uint32_t getDataOffset() { return m_dataOffset; }

private:
    const uint8_t *m_buffer;
    uint32_t m_offset;
    uint32_t m_dataOffset;

    uint8_t readUint8();
    uint16_t readUint16();
    uint32_t readUint32();
    float readFloat();
    double readDouble();
    void readString(char *str, uint16_t length);
    // a string field of the length, cut to fit the buffer of the size
    void readString(char *str, size_t size, uint16_t length);
};

} // namespace dlog_file
} // namespace eez
