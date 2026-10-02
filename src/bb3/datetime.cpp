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

#include <bb3/firmware.h>
#include <bb3/debug_log.h>

#include <stdio.h>
#include <time.h>

#include <bb3/datetime.h>
#include <bb3/persist_conf.h>

namespace eez {
namespace datetime {

#define SECONDS_PER_MINUTE 60UL
#define SECONDS_PER_HOUR (SECONDS_PER_MINUTE * 60)
#define SECONDS_PER_DAY (SECONDS_PER_HOUR * 24)

// leap year calulator expects year argument as years offset from 1970
#define LEAP_YEAR(Y)                                                                               \
    (((1970 + Y) > 0) && !((1970 + Y) % 4) && (((1970 + Y) % 100) || !((1970 + Y) % 400)))

////////////////////////////////////////////////////////////////////////////////

// API starts months from 1, this array starts from 0
static const uint8_t monthDays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

////////////////////////////////////////////////////////////////////////////////

enum Week { Last, First, Second, Third, Fourth };
enum DayOfWeek { Sun = 1, Mon, Tue, Wed, Thu, Fri, Sat };
enum Month { Jan = 1, Feb, Mar, Apr, May, Jun, Jul, Aug, Sep, Oct, Nov, Dec };

struct TimeChangeRule {
    Week week;
    DayOfWeek dow;
    uint8_t month;
    uint8_t hour;
};

static struct {
    TimeChangeRule dstStart;
    TimeChangeRule dstEnd;
} g_dstRules[] = {
    { { Last, Sun, Mar, 2 }, { Last, Sun, Oct, 3 } },    // EUROPE
    { { Second, Sun, Mar, 2 }, { First, Sun, Nov, 2 } }, // USA
    { { First, Sun, Oct, 2 }, { First, Sun, Apr, 3 } },  // Australia
};

////////////////////////////////////////////////////////////////////////////////

uint32_t nowUtc() {
    return (uint32_t)time(nullptr);
}

uint32_t now() {
    return utcToLocal(nowUtc(), persist_conf::devConf.timeZone, (DstRule)persist_conf::devConf.dstRule);
}

bool getDateTime(uint8_t &year, uint8_t &month, uint8_t &day, uint8_t &hour, uint8_t &minute, uint8_t &second) {
    int year_, month_, day_, hour_, minute_, second_;
    breakTime(now(), year_, month_, day_, hour_, minute_, second_);
    year = (uint8_t)(year_ - 2000);
    month = (uint8_t)month_;
    day = (uint8_t)day_;
    hour = (uint8_t)hour_;
    minute = (uint8_t)minute_;
    second = (uint8_t)second_;
    return true;
}

bool getDate(uint8_t &year, uint8_t &month, uint8_t &day) {
    uint8_t hour, minute, second;
    return getDateTime(year, month, day, hour, minute, second);
}

bool getTime(uint8_t &hour, uint8_t &minute, uint8_t &second) {
    uint8_t year, month, day;
    return getDateTime(year, month, day, hour, minute, second);
}

void convertTime24to12(int &hour, bool &am) {
    if (hour == 0) {
        hour = 12;
        am = true;
    } else if (hour < 12) {
        am = true;
    } else if (hour == 12) {
        am = false;
    } else {
        hour = hour - 12;
        am = false;
    }
}

void convertTime24to12(uint8_t &hour, bool &am) {
    int h = hour;
    convertTime24to12(h, am);
    hour = h;
}

void convertTime12to24(int &hour, bool am) {
    if (am) {
        if (hour == 12) {
            hour = 0;
        }
    } else {
        if (hour < 12) {
            hour += 12;
        }
    }
}

void convertTime12to24(uint8_t &hour, bool am) {
    int h = hour;
    convertTime12to24(h, am);
    hour = h;
}

// The current date and time in the date/time format of the settings, e.g.
// "05-11-26 17:30:00 PM" (separators '-', ' ', ':' and ' ') or for a file
// name "05_11_26-17_30_00_PM" (separators '_', '-', '_' and '_').
static bool formatDateTime(char *buffer, size_t size, bool forFileName) {
    uint8_t year, month, day, hour, minute, second;
    if (!datetime::getDateTime(year, month, day, hour, minute, second)) {
        return false;
    }

    auto format = persist_conf::devConf.dateTimeFormat;
    bool dayFirst = format == FORMAT_DMY_24 || format == FORMAT_DMY_12;
    bool is12h = format == FORMAT_DMY_12 || format == FORMAT_MDY_12;

    bool am = false;
    if (is12h) {
        convertTime24to12(hour, am);
    }

    snprintf(buffer, size,
        forFileName ? "%02d_%02d_%02d-%02d_%02d_%02d%s%s" : "%02d-%02d-%02d %02d:%02d:%02d%s%s",
        (int)(dayFirst ? day : month), (int)(dayFirst ? month : day), (int)year,
        (int)hour, (int)minute, (int)second,
        is12h ? (forFileName ? "_" : " ") : "", is12h ? (am ? "AM" : "PM") : "");

    return true;
}

bool getDateTimeAsString(char *buffer, size_t size) {
    return formatDateTime(buffer, size, false);
}

bool getDateTimeAsFileName(char *buffer, size_t size) {
    return formatDateTime(buffer, size, true);
}

uint32_t makeTime(int year, int month, int day, int hour, int minute, int second) {
    // seconds from 1970 till 1 jan 00:00:00 of the given year
    year -= 1970;

    uint32_t seconds = year * 365 * SECONDS_PER_DAY;

    for (int i = 0; i < year; i++) {
        if (LEAP_YEAR(i)) {
            seconds += SECONDS_PER_DAY; // add extra days for leap years
        }
    }

    // add days for this year, months start from 1
    for (int i = 1; i < month; i++) {
        if ((i == 2) && LEAP_YEAR(year)) {
            seconds += SECONDS_PER_DAY * 29;
        } else {
            seconds += SECONDS_PER_DAY * monthDays[i - 1]; // monthDay array starts from 0
        }
    }
    seconds += (day - 1) * SECONDS_PER_DAY;
    seconds += hour * SECONDS_PER_HOUR;
    seconds += minute * SECONDS_PER_MINUTE;
    seconds += second;

    return seconds;
}

void breakTime(uint32_t time, int &resultYear, int &resultMonth, int &resultDay, int &resultHour,
               int &resultMinute, int &resultSecond) {
    // break the given time_t into time components
    uint8_t year;
    uint8_t month, monthLength;
    uint32_t days;

    resultSecond = time % 60;
    time /= 60; // now it is minutes

    resultMinute = time % 60;
    time /= 60; // now it is hours

    resultHour = time % 24;
    time /= 24; // now it is days

    year = 0;
    days = 0;
    while ((unsigned)(days += (LEAP_YEAR(year) ? 366 : 365)) <= time) {
        year++;
    }
    resultYear = year + 1970; // year is offset from 1970

    days -= LEAP_YEAR(year) ? 366 : 365;
    time -= days; // now it is days in this year, starting at 0

    days = 0;
    month = 0;
    monthLength = 0;
    for (month = 0; month < 12; ++month) {
        if (month == 1) { // february
            if (LEAP_YEAR(year)) {
                monthLength = 29;
            } else {
                monthLength = 28;
            }
        } else {
            monthLength = monthDays[month];
        }

        if (time >= monthLength) {
            time -= monthLength;
        } else {
            break;
        }
    }

    resultMonth = month + 1; // jan is month 1
    resultDay = time + 1;    // day of month
}

void formatDate(uint32_t time, bool dmy, char *text, int count) {
    int year, month, day, hour, minute, second;
    breakTime(time, year, month, day, hour, minute, second);
    if (dmy) {
        snprintf(text, count, "%02d - %02d - %d", day, month, year);
    } else {
        snprintf(text, count, "%02d - %02d - %d", month, day, year);
    }
}

uint8_t dayOfWeek(int y, int m, int d) {
    static int t[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) {
        --y;
    }
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7 + 1;
}

uint32_t timeChangeRuleToLocal(TimeChangeRule &r, int year) {
    uint8_t month = r.month;
    uint8_t week = r.week;
    if (week == 0) {        // Last week == 0
        if (++month > 12) { // for "Last", go to the next month
            month = 1;
            ++year;
        }
        week = 1; // and treat as first week of next month, subtract 7 days later
    }

    uint32_t t = makeTime(year, month, 1, r.hour, 0, 0);

    uint8_t dow = dayOfWeek(year, month, 1);

    t += (7 * (week - 1) + (r.dow - dow + 7) % 7) * SECONDS_PER_DAY;
    if (r.week == 0) {
        t -= 7 * SECONDS_PER_DAY; // back up a week if this is a "Last" rule
    }

    return t;
}

bool isDst(uint32_t local, DstRule dstRule) {
    if (dstRule == DST_RULE_OFF) {
        return false;
    }

    int year, month, day, hour, minute, second;
    breakTime(local, year, month, day, hour, minute, second);

    uint32_t dstStart = timeChangeRuleToLocal(g_dstRules[dstRule - 1].dstStart, year);
    uint32_t dstEnd = timeChangeRuleToLocal(g_dstRules[dstRule - 1].dstEnd, year);

    return (dstStart < dstEnd && (local >= dstStart && local < dstEnd)) ||
           (dstStart > dstEnd && (local >= dstStart || local < dstEnd));
}

uint32_t utcToLocal(uint32_t utc, int16_t timeZone, DstRule dstRule) {
    uint32_t local = utc + ((timeZone / 100) * 60 + timeZone % 100) * 60L;
    if (isDst(local, dstRule)) {
        local += SECONDS_PER_HOUR;
    }
    return local;
}

uint32_t localToUtc(uint32_t local, int16_t timeZone, DstRule dstRule) {
    uint32_t utc = local - ((timeZone / 100) * 60 + timeZone % 100) * 60L;
    if (isDst(local, dstRule)) {
        utc -= SECONDS_PER_HOUR;
    }
    return utc;
}

////////////////////////////////////////////////////////////////////////////////

DateTime::DateTime() {
}

DateTime::DateTime(uint16_t year_, uint8_t month_, uint8_t day_, uint8_t hour_, uint8_t minute_,
                   uint8_t second_)
    : year(year_), month(month_), day(day_), hour(hour_), minute(minute_), second(second_) {
}

DateTime::DateTime(const DateTime &rhs) {
    memcpy(this, &rhs, sizeof(DateTime));
}

DateTime DateTime::now() {
    uint8_t year, month, day, hour, minute, second;
    getDateTime(year, month, day, hour, minute, second);
    return DateTime(2000 + year, month, day, hour, minute, second);
}

bool DateTime::operator==(const DateTime &rhs) {
    return memcmp(this, &rhs, sizeof(DateTime)) == 0;
}

bool DateTime::operator!=(const DateTime &rhs) {
    return memcmp(this, &rhs, sizeof(DateTime)) != 0;
}

} // namespace datetime
} // namespace eez
