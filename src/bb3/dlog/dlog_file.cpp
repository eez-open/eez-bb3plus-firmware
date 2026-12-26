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

#include <eez/conf-internal.h>

#include <string.h>
#include <memory.h>

#include <bb3/dlog/dlog_file.h>

namespace eez {
namespace dlog_file {

static const uint32_t MAGIC1 = 0x2D5A4545;
static const uint32_t MAGIC2 = 0x474F4C44;

////////////////////////////////////////////////////////////////////////////////

void Parameters::initYAxis(int yAxisIndex) {
	memcpy(&yAxes[yAxisIndex], &yAxis, sizeof(yAxis));
	yAxes[yAxisIndex].unit = UNIT_UNKNOWN;
	yAxes[yAxisIndex].dataType = DATA_TYPE_FLOAT;
	yAxes[yAxisIndex].transformOffset = 0;
	yAxes[yAxisIndex].transformScale = 1.0f;
}

std::string cutText(const std::string &text, size_t size) {
    if (text.size() <= size) {
        return text;
    }
    while (size > 0 && ((uint8_t)text[size] & 0xC0) == 0x80) {
        size--;
    }
    return text.substr(0, size);
}

////////////////////////////////////////////////////////////////////////////////

RowType getRowType(const XAxis &xAxis) {
    if (xAxis.rowType == ROW_TYPE_POINT || xAxis.rowType == ROW_TYPE_INTERVAL) {
        return xAxis.rowType;
    }
    return xAxis.unit == UNIT_SECOND && xAxis.scaleType == SCALE_LINEAR ? ROW_TYPE_INTERVAL : ROW_TYPE_POINT;
}

Writer::Writer()
    : m_buffer(0)
    , m_bufferSize(0)
	, m_bufferIndex(0)
	, m_bitMask(0)
	, m_bits(0)
	, m_dataOffset(0)
{
}

void Writer::setBuffer(uint8_t *buffer, uint32_t bufferSize) {
	m_buffer = buffer;
	m_bufferSize = bufferSize;
}

void Writer::reset() {
	m_bufferIndex = 0;
	m_bitMask = 0;
	m_bits = 0;
	m_dataOffset = 0;
}

void Writer::writeFileHeaderAndMetaFields(const Parameters &parameters) {
    // header
    writeUint32(MAGIC1);
    writeUint32(MAGIC2);
    writeUint16(VERSION);
    writeUint16(parameters.numYAxes);
    uint32_t savedBufferIndex = m_bufferIndex;
    writeUint32(0);

    // meta fields
    writeStringField(FIELD_ID_COMMENT, parameters.comment);

	writeUint32Field(FIELD_ID_START_TIME, parameters.startTime);
	writeDoubleField(FIELD_ID_DURATION, parameters.finalDuration);
	m_finalDurationFieldOffset = m_bufferIndex - 8;

	writeUint8Field(FIELD_ID_DATA_CONTAINS_SAMPLE_VALIDITY_BIT, parameters.dataContainsSampleValidityBit ? 1 : 0);

	writeUint32Field(FIELD_ID_DATA_SIZE, 0);
	m_dataSizeFieldOffset = m_bufferIndex - 4;

	writeUint32Field(FIELD_ID_BOOKMARKS_SIZE, 0);
	m_bookmarksSizeFieldOffset = m_bufferIndex - 4;

    writeUint8Field(FIELD_ID_X_UNIT, parameters.xAxis.unit);
    writeFloatField(FIELD_ID_X_STEP, parameters.xAxis.step);
	m_xAxisStepFieldOffset = m_bufferIndex - 4;
    writeUint8Field(FIELD_ID_X_SCALE_TYPE, parameters.xAxis.scaleType);
    if (parameters.xAxis.rowType != ROW_TYPE_UNKNOWN) {
        writeUint8Field(FIELD_ID_X_ROW_TYPE, parameters.xAxis.rowType);
    }
    writeFloatField(FIELD_ID_X_RANGE_MIN, parameters.xAxis.range.min);
    writeFloatField(FIELD_ID_X_RANGE_MAX, parameters.xAxis.range.max);
    writeStringField(FIELD_ID_X_LABEL, parameters.xAxis.label);

    if (parameters.yAxis.unit != UNIT_UNKNOWN) {
        writeUint8FieldWithIndex(FIELD_ID_Y_UNIT, parameters.yAxis.unit, 0);
		writeUint8FieldWithIndex(FIELD_ID_Y_DATA_TYPE, parameters.yAxis.dataType, 0);
        writeFloatFieldWithIndex(FIELD_ID_Y_RANGE_MIN, parameters.yAxis.range.min, 0);
        writeFloatFieldWithIndex(FIELD_ID_Y_RANGE_MAX, parameters.yAxis.range.max, 0);
        writeStringFieldWithIndex(FIELD_ID_Y_LABEL, parameters.yAxis.label, 0);
		writeDoubleFieldWithIndex(FIELD_ID_Y_TRANSFORM_OFFSET, parameters.yAxis.transformOffset, 0);
		writeDoubleFieldWithIndex(FIELD_ID_Y_TRANSFORM_SCALE, parameters.yAxis.transformScale, 0);
    }

    for (uint8_t yAxisIndex = 0; yAxisIndex < parameters.numYAxes; yAxisIndex++) {
        if (parameters.yAxis.unit == UNIT_UNKNOWN || parameters.yAxes[yAxisIndex].unit != parameters.yAxis.unit) {
            writeUint8FieldWithIndex(FIELD_ID_Y_UNIT, parameters.yAxes[yAxisIndex].unit, yAxisIndex + 1);
        }

        if (parameters.yAxis.unit == UNIT_UNKNOWN || parameters.yAxes[yAxisIndex].dataType != parameters.yAxis.dataType) {
            writeUint8FieldWithIndex(FIELD_ID_Y_DATA_TYPE, parameters.yAxes[yAxisIndex].dataType, yAxisIndex + 1);
        }

        if (parameters.yAxis.unit == UNIT_UNKNOWN || parameters.yAxes[yAxisIndex].range.min != parameters.yAxis.range.min) {
            writeFloatFieldWithIndex(FIELD_ID_Y_RANGE_MIN, parameters.yAxes[yAxisIndex].range.min, yAxisIndex + 1);
        }

        if (parameters.yAxis.unit == UNIT_UNKNOWN || parameters.yAxes[yAxisIndex].range.max != parameters.yAxis.range.max) {
            writeFloatFieldWithIndex(FIELD_ID_Y_RANGE_MAX, parameters.yAxes[yAxisIndex].range.max, yAxisIndex + 1);
        }

        if (parameters.yAxis.unit == UNIT_UNKNOWN || strcmp(parameters.yAxes[yAxisIndex].label, parameters.yAxis.label) != 0) {
            writeStringFieldWithIndex(FIELD_ID_Y_LABEL, parameters.yAxes[yAxisIndex].label, yAxisIndex + 1);
        }

        if (parameters.yAxis.unit == UNIT_UNKNOWN || parameters.yAxes[yAxisIndex].transformOffset != parameters.yAxis.transformOffset) {
            writeDoubleFieldWithIndex(FIELD_ID_Y_TRANSFORM_OFFSET, parameters.yAxes[yAxisIndex].transformOffset, yAxisIndex + 1);
        }

        if (parameters.yAxis.unit == UNIT_UNKNOWN || parameters.yAxes[yAxisIndex].transformScale != parameters.yAxis.transformScale) {
            writeDoubleFieldWithIndex(FIELD_ID_Y_TRANSFORM_SCALE, parameters.yAxes[yAxisIndex].transformScale, yAxisIndex + 1);
        }

        // the parts of the name and the colors of a column from a module (or
        // BB3+ itself: no slot), the default Y axis has none of them
        const YAxis &yAxis = parameters.yAxes[yAxisIndex];
        if (*yAxis.module) {
            writeStringFieldWithIndex(FIELD_ID_Y_MODULE, yAxis.module, yAxisIndex + 1);
            if (yAxis.slot) {
                writeUint8FieldWithIndex(FIELD_ID_Y_SLOT, yAxis.slot, yAxisIndex + 1);
            }
            writeUint8FieldWithIndex(FIELD_ID_Y_CHANNEL, yAxis.channel, yAxisIndex + 1);
            writeStringFieldWithIndex(FIELD_ID_Y_SLOT_LABEL, yAxis.slotLabel, yAxisIndex + 1);
            writeStringFieldWithIndex(FIELD_ID_Y_CHANNEL_LABEL, yAxis.channelLabel, yAxisIndex + 1);
            if (*yAxis.pinLabel) {
                writeStringFieldWithIndex(FIELD_ID_Y_PIN_LABEL, yAxis.pinLabel, yAxisIndex + 1);
            }
            writeStringFieldWithIndex(FIELD_ID_Y_COLOR, yAxis.color, yAxisIndex + 1);
            writeStringFieldWithIndex(FIELD_ID_Y_CHANNEL_COLOR, yAxis.channelColor, yAxisIndex + 1);
        }
    }

    writeUint8Field(FIELD_ID_Y_SCALE_TYPE, parameters.yAxisScaleType);

    writeUint16(0); // end of meta fields section

    // the rows start at a multiple of 4
    while (m_bufferIndex % 4 != 0) {
        writeUint8(0);
    }
	m_dataOffset = m_bufferIndex;

    m_bufferIndex = savedBufferIndex;
    writeUint32(m_dataOffset);
    m_bufferIndex = m_dataOffset;
}

void Writer::writeBit(int bit) {
    if (m_bitMask == 0) {
        m_bitMask = 0x80;
    } else {
        m_bitMask >>= 1;
    }

    if (bit) {
        m_bits |= m_bitMask;
    }

    if (m_bitMask == 1) {
        flushBits();
    }
}

void Writer::writeUint8(uint8_t value) {
    *(m_buffer + (m_bufferIndex % m_bufferSize)) = value;
    m_bufferIndex++;
}

void Writer::writeUint16(uint16_t value) {
	auto p = (uint8_t *)&value;
	writeUint8(*p++);
	writeUint8(*p);
}

void Writer::writeUint32(uint32_t value) {
	auto p = (uint8_t *)&value;
	writeUint8(*p++);
	writeUint8(*p++);
	writeUint8(*p++);
	writeUint8(*p);
}

void Writer::writeFloat(float value) {
	auto p = (uint8_t *)&value;
    writeUint8(*p++);
    writeUint8(*p++);
	writeUint8(*p++);
	writeUint8(*p);
}

void Writer::writeDouble(double value) {
	auto p = (uint8_t *)&value;
    writeUint8(*p++);
    writeUint8(*p++);
    writeUint8(*p++);
    writeUint8(*p++);
	writeUint8(*p++);
	writeUint8(*p++);
	writeUint8(*p++);
	writeUint8(*p);
}

void Writer::writeUint8Field(uint8_t id, uint8_t value) {
    writeUint16(sizeof(uint16_t) + sizeof(uint8_t) + sizeof(uint8_t));
    writeUint8(id);
    writeUint8(value);
}

void Writer::writeUint8FieldWithIndex(uint8_t id, uint8_t value, uint8_t index) {
    writeUint16(sizeof(uint16_t) + sizeof(uint8_t) + sizeof(uint8_t) + sizeof(uint8_t));
    writeUint8(id);
    writeUint8(index);
    writeUint8(value);
}

void Writer::writeUint32Field(uint8_t id, uint32_t value) {
	writeUint16(sizeof(uint16_t) + sizeof(uint8_t) + sizeof(uint32_t));
	writeUint8(id);
	writeUint32(value);
}

void Writer::writeFloatField(uint8_t id, float value) {
    writeUint16(sizeof(uint16_t) + sizeof(uint8_t) + sizeof(float));
    writeUint8(id);
    writeFloat(value);
}

void Writer::writeFloatFieldWithIndex(uint8_t id, float value, uint8_t index) {
    writeUint16(sizeof(uint16_t) + sizeof(uint8_t) + sizeof(uint8_t) + sizeof(float));
    writeUint8(id);
    writeUint8(index);
    writeFloat(value);
}

void Writer::writeDoubleField(uint8_t id, double value) {
    writeUint16(sizeof(uint16_t) + sizeof(uint8_t) + sizeof(double));
    writeUint8(id);
    writeDouble(value);
}

void Writer::writeDoubleFieldWithIndex(uint8_t id, double value, uint8_t index) {
    writeUint16(sizeof(uint16_t) + sizeof(uint8_t) + sizeof(uint8_t) + sizeof(double));
    writeUint8(id);
    writeUint8(index);
    writeDouble(value);
}

void Writer::writeStringField(uint8_t id, const char *str) {
    writeUint16(sizeof(uint16_t) + sizeof(uint8_t) + (uint16_t)strlen(str));
    writeUint8(id);
    while (*str) {
        writeUint8(*str++);
    }
}

void Writer::writeStringFieldWithIndex(uint8_t id, const char *str, uint8_t index) {
    writeUint16(sizeof(uint16_t) + sizeof(uint8_t) + sizeof(uint8_t) + (uint16_t)strlen(str));
    writeUint8(id);
    writeUint8(index);
    while (*str) {
        writeUint8(*str++);
    }
}

void Writer::flushBits() {
    if (m_bitMask != 0) {
        writeUint8(m_bits);
        m_bits = 0;
        m_bitMask = 0;
    }
}

////////////////////////////////////////////////////////////////////////////////

Reader::Reader(const uint8_t *buffer)
	: m_buffer(buffer)
	, m_offset(0)
	, m_dataOffset(0)
{
}

bool Reader::readHeader() {
	m_offset = 0;
	uint32_t magic1 = readUint32();
	uint32_t magic2 = readUint32();
	uint16_t version = readUint16();
	if (magic1 != MAGIC1 || magic2 != MAGIC2 || version != VERSION) {
		return false;
	}

	readUint16(); // number of columns, the Y axis fields give it too
	m_dataOffset = readUint32();

	return m_dataOffset >= HEADER_SIZE;
}

bool Reader::readMetaFields(Parameters &parameters) {
	// defaults
	parameters.startTime = 0;
	parameters.finalDuration = 0;
	parameters.dataContainsSampleValidityBit = 0;
	parameters.xAxis.rowType = ROW_TYPE_UNKNOWN;

	m_offset = HEADER_SIZE;

	while (m_offset + sizeof(uint16_t) <= m_dataOffset) {
		uint16_t fieldLength = readUint16();
		if (fieldLength == 0) {
			break;
		}

		uint32_t fieldEnd = m_offset - sizeof(uint16_t) + fieldLength;
		if (fieldLength < sizeof(uint16_t) + sizeof(uint8_t) || fieldEnd > m_dataOffset) {
			return false;
		}

		uint8_t fieldId = readUint8();

		uint16_t fieldDataLength = fieldLength - sizeof(uint16_t) - sizeof(uint8_t);

		if (fieldId == FIELD_ID_COMMENT) {
			readString(parameters.comment, sizeof(parameters.comment), fieldDataLength);
		} else if (fieldId == FIELD_ID_START_TIME) {
			parameters.startTime = readUint32();
		} else if (fieldId == FIELD_ID_DURATION) {
			parameters.finalDuration = readDouble();
		} else if (fieldId == FIELD_ID_DATA_CONTAINS_SAMPLE_VALIDITY_BIT) {
			parameters.dataContainsSampleValidityBit = readUint8();
		} else if (fieldId == FIELD_ID_DATA_SIZE) {
			parameters.dataSize = readUint32();
		} else if (fieldId == FIELD_ID_BOOKMARKS_SIZE) {
			parameters.bookmarksSize = readUint32();
		} else if (fieldId == FIELD_ID_X_UNIT) {
			parameters.xAxis.unit = (Unit)readUint8();
		} else if (fieldId == FIELD_ID_X_STEP) {
			parameters.xAxis.step = readFloat();
		} else if (fieldId == FIELD_ID_X_SCALE_TYPE) {
			parameters.xAxis.scaleType = (ScaleType)readUint8();
		} else if (fieldId == FIELD_ID_X_ROW_TYPE) {
			parameters.xAxis.rowType = (RowType)readUint8();
		} else if (fieldId == FIELD_ID_X_RANGE_MIN) {
			parameters.xAxis.range.min = readFloat();
		} else if (fieldId == FIELD_ID_X_RANGE_MAX) {
			parameters.xAxis.range.max = readFloat();
		} else if (fieldId == FIELD_ID_X_LABEL) {
			readString(parameters.xAxis.label, sizeof(parameters.xAxis.label), fieldDataLength);
		} else if (fieldId == FIELD_ID_Y_SCALE_TYPE) {
			// a Y field without the index
			parameters.yAxisScaleType = (ScaleType)readUint8();
		} else if (fieldId >= FIELD_ID_Y_UNIT && fieldId < FIELD_ID_Y_LAST_FIELD) {
			if (fieldDataLength < sizeof(uint8_t)) {
				return false;
			}
			// 0 is the default Y axis
			uint8_t index = readUint8();
			if (index > MAX_NUM_OF_Y_AXES) {
				return false;
			}
			fieldDataLength -= sizeof(uint8_t);

			// a new column starts as a copy of the default Y axis, the writer
			// leaves out the fields that are the same
			while (parameters.numYAxes < index) {
				parameters.yAxes[parameters.numYAxes++] = parameters.yAxis;
			}

			YAxis &destYAxis = index > 0 ? parameters.yAxes[index - 1] : parameters.yAxis;

			if (fieldId == FIELD_ID_Y_UNIT) {
				destYAxis.unit = (Unit)readUint8();
			} else if (fieldId == FIELD_ID_Y_DATA_TYPE) {
				destYAxis.dataType = (DataType)readUint8();
			} else if (fieldId == FIELD_ID_Y_RANGE_MIN) {
				destYAxis.range.min = readFloat();
			} else if (fieldId == FIELD_ID_Y_RANGE_MAX) {
				destYAxis.range.max = readFloat();
			} else if (fieldId == FIELD_ID_Y_LABEL) {
				readString(destYAxis.label, sizeof(destYAxis.label), fieldDataLength);
			} else if (fieldId == FIELD_ID_Y_TRANSFORM_OFFSET) {
				destYAxis.transformOffset = readDouble();
			} else if (fieldId == FIELD_ID_Y_TRANSFORM_SCALE) {
				destYAxis.transformScale = readDouble();
			} else if (fieldId == FIELD_ID_Y_MODULE) {
				readString(destYAxis.module, sizeof(destYAxis.module), fieldDataLength);
			} else if (fieldId == FIELD_ID_Y_SLOT) {
				destYAxis.slot = readUint8();
			} else if (fieldId == FIELD_ID_Y_CHANNEL) {
				destYAxis.channel = readUint8();
			} else if (fieldId == FIELD_ID_Y_SLOT_LABEL) {
				readString(destYAxis.slotLabel, sizeof(destYAxis.slotLabel), fieldDataLength);
			} else if (fieldId == FIELD_ID_Y_CHANNEL_LABEL) {
				readString(destYAxis.channelLabel, sizeof(destYAxis.channelLabel), fieldDataLength);
			} else if (fieldId == FIELD_ID_Y_PIN_LABEL) {
				readString(destYAxis.pinLabel, sizeof(destYAxis.pinLabel), fieldDataLength);
			} else if (fieldId == FIELD_ID_Y_COLOR) {
				readString(destYAxis.color, sizeof(destYAxis.color), fieldDataLength);
			} else if (fieldId == FIELD_ID_Y_CHANNEL_COLOR) {
				readString(destYAxis.channelColor, sizeof(destYAxis.channelColor), fieldDataLength);
			}
		}

		// the next field, also after one that is not known
		m_offset = fieldEnd;
	}

	parameters.period = parameters.xAxis.step;
	parameters.duration = parameters.xAxis.range.max - parameters.xAxis.range.min;

	return true;
}

uint8_t Reader::readUint8() {
	uint32_t i = m_offset;
	m_offset += 1;
	return m_buffer[i];
}

uint16_t Reader::readUint16() {
	uint32_t i = m_offset;
	m_offset += 2;
	return (m_buffer[i + 1] << 8) | m_buffer[i];
}

uint32_t Reader::readUint32() {
	uint32_t i = m_offset;
	m_offset += 4;
	return (m_buffer[i + 3] << 24) | (m_buffer[i + 2] << 16) | (m_buffer[i + 1] << 8) | m_buffer[i];
}

float Reader::readFloat() {
	float num;
	uint32_t value = readUint32();
	memcpy(&num, &value, sizeof(float));
	return num;
}

double Reader::readDouble() {
	double result;
	memcpy(&result, m_buffer + m_offset, sizeof(double));
	m_offset += sizeof(double);
	return result;
}

void Reader::readString(char *str, size_t size, uint16_t length) {
	std::string text = cutText(std::string((const char *)m_buffer + m_offset, length), size - 1);
	memcpy(str, text.c_str(), text.size() + 1);
	m_offset += length;
}

} // namespace dlog_file
} // namespace eez
