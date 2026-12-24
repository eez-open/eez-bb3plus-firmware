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

#include <string>

#include <eez/core/unit.h>

#include <bb3/firmware.h>
#include <bb3/persist_conf.h>

// Parameter and result helpers of the built-in SCPI commands. A helper that
// returns false has pushed exactly one error, the handler only returns
// SCPI_RES_ERR.

namespace eez {
namespace scpi {

// the units of SENS:DLOG:TRAC:X:UNIT, SENS:DLOG:TRAC:Y:UNIT and DISP:INPut?
extern scpi_choice_def_t unitChoice[];

////////////////////////////////////////////////////////////////////////////////
// Channels
//
// A channel number is 1-based, as the user writes it: 1 .. CH_NUM is the power
// channel CHn, slot * 100 + n is the channel n of the module in the slot (e.g.
// 101 is the first channel of the module in slot 1).

bool channelNumberToChannelAddress(int channelNumber, ChannelAddress &channelAddress);

// The channel list parameter: a channel list (@...) of channel numbers, CHn or
// ALL (all the power channels). Without the parameter (mandatory false) it is
// the selected channel, or an empty list if no channel is selected. The power
// channels in the list are checked with checkPowerChannel unless
// skipPowerChannelCheck.
bool getChannelListParam(scpi_t *context, ChannelList &channelList, bool mandatory = false, bool skipPowerChannelCheck = false);
// The same for a parameter already read with SCPI_Parameter.
bool getChannelListFromParam(scpi_t *context, scpi_parameter_t &parameter, ChannelList &channelList, bool skipPowerChannelCheck = false);
// the parameter is ALL or CHn (a channel list as a keyword)
bool isChannelListMnemonic(const scpi_parameter_t &parameter);

// One channel from the channel list parameter (or the selected channel).
bool getChannelFromParam(scpi_t *context, ChannelAddress &channelAddress, bool mandatory = false);
// One power channel from the channel list parameter (or the selected channel).
bool getPowerChannelFromParam(scpi_t *context, ChannelAddress &channelAddress, bool mandatory = false, bool skipPowerChannelCheck = false);
// The power channel of the header suffix (e.g. SOURce2), without the suffix
// the selected power channel.
bool getPowerChannelFromCommandNumber(scpi_t *context, ChannelAddress &channelAddress);

// The selected channel if exactly one channel is selected, else nullptr.
ChannelAddress *getSelectedChannel(scpi_t *context);
// The selected channel if it is a power channel. Pushes no error.
bool getSelectedPowerChannel(scpi_t *context, ChannelAddress &channelAddress);

// The power channel exists, the power is up and the channel is OK.
bool checkPowerChannel(scpi_t *context, int powerChannelIndex);

////////////////////////////////////////////////////////////////////////////////
// Other parameters

// A number parameter in the unit (a number without a suffix is in that unit,
// another suffix is an error). MIN, MAX and DEF give min, max and def, a
// number out of [min, max] is an error.
bool getNumberParam(scpi_t *context, Unit unit, float min, float max, float def, float &value);
// The same for a parameter without MIN, MAX and DEF (they are an error) and
// without a range.
bool getNumberParam(scpi_t *context, Unit unit, float &value);

// The slot number parameter (1 .. NUM_SLOTS), slotIndex is 0-based.
bool getSlotParam(scpi_t *context, int &slotIndex);

// The temperature sensor parameter, the sensor has to be installed.
// The sensor parameter of the built-in temperature commands: SYSMCU (the
// default) or CM5. A channel list or CHn gives -241: the module commands of the same
// pattern take the channels (see scpi_cmd_dispatch), so the module of the
// channel has no such sensor.
bool getTempSensorParam(scpi_t *context, int32_t &sensor);

// The profile location parameter, 0 (the last state) only if allLocations.
bool getProfileLocationParam(scpi_t *context, int &location, bool allLocations = false);

// The password parameter, it has to be againstPassword.
// the password parameter, SCPI_ERROR_INVALID_PASSWORD if it is wrong
bool checkPassword(scpi_t *context, persist_conf::PasswordType passwordType);

// The file path parameter as an absolute path. Without the parameter
// (mandatory false) the current directory of the context.
bool getFilePath(scpi_t *context, char *filePath, bool mandatory, bool *isParameterSpecified = nullptr);

// A quoted string of at most maxLength bytes, false also if an optional one is omitted.
bool getStringParam(scpi_t *context, std::string &text, size_t maxLength, bool mandatory = true);

// A number from min to max, without a unit.
bool getRangeParam(scpi_t *context, double &value, double min, double max);

// UTC, seconds since 1970, up to the year 9999.
static const double MAX_TIME = 253402300800.0;
// The start and the end of a time range, UTC. reversed: from can be later than to.
bool getTimeRangeParams(scpi_t *context, double &from, double &to, bool reversed = false);

////////////////////////////////////////////////////////////////////////////////
// Results

// A number result. All the commands write their numbers with it, in one
// format: the shortest text that reads back as the same value. A value that
// is exactly a float (most values are, the modules compute in float) reads
// back as a float, so 0.1f is "0.1" and not "0.100000001490116". An integer
// below 1e15 has no exponent.
void resultNumber(scpi_t *context, double value);
void resultNumbers(scpi_t *context, const float *values, int count);

void resultOnTime(scpi_t *context, uint32_t time);

} // namespace scpi
} // namespace eez
