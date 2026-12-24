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

#include <stddef.h>
#include <stdint.h>

namespace eez {
/// System date and time: the clock, the time zone and the daylight saving
/// time are those of the OS (os_settings.h sets them).
namespace datetime {

bool getDate(uint8_t &year, uint8_t &month, uint8_t &day);

bool getTime(uint8_t &hour, uint8_t &minute, uint8_t &second);

bool getDateTime(uint8_t &year, uint8_t &month, uint8_t &day, uint8_t &hour, uint8_t &minute, uint8_t &second);

void convertTime24to12(int &hour, bool &am);
void convertTime24to12(uint8_t &hour, bool &am);

void convertTime12to24(int &hour, bool am);
void convertTime12to24(uint8_t &hour, bool am);

/// Returns date time as string in system date time format.
/// \param buffer Pointer to the buffer of at least 20 characters.
/// \returns true if successful.
bool getDateTimeAsString(char *buffer, size_t size);
// for a file name: no ':' and no spaces
bool getDateTimeAsFileName(char *buffer, size_t size);

/// local time, seconds since 1970
uint32_t now();
/// the system clock, seconds since 1970
uint32_t nowUtc();

uint32_t makeTime(int year, int month, int day, int hour, int minute, int second);
void breakTime(uint32_t time, int &resultYear, int &resultMonth, int &resultDay, int &resultHour, int &resultMinute, int &resultSecond);
// "dd - mm - yyyy" (dmy) or "mm - dd - yyyy"
void formatDate(uint32_t time, bool dmy, char *text, int count);

enum Format { FORMAT_DMY_24, FORMAT_MDY_24, FORMAT_DMY_12, FORMAT_MDY_12 };

/// the time zone of the OS can be another one now
void updateTimeZone();

/// the local time of the OS of the time (seconds since 1970)
uint32_t utcToLocal(uint32_t utc);
/// the other way around; of a local time that is twice in the year (the end of the daylight
/// saving time) the first one, one that doesn't exist (its start) is an hour later
uint32_t localToUtc(uint32_t local);
/// the offset of the local time from UTC now in minutes, the daylight saving
/// time included
int getUtcOffsetMinutes();
/// the local time is the daylight saving time now
bool isDst();

uint8_t dayOfWeek(int y, int m, int d);

struct DateTime {
    uint16_t year;
    uint8_t month, day, hour, minute, second;

    DateTime();
    DateTime(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute,
             uint8_t second);
    DateTime(const DateTime &rhs);

    static DateTime now();

    bool operator==(const DateTime &rhs);
    bool operator!=(const DateTime &rhs);
};

} // namespace datetime
} // namespace eez
