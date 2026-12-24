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

#define LIST_EXT ".list"

namespace eez {

namespace storage {
class BufferedFileRead;
class BufferedFileWrite;
}

// The lists (trigger mode LIST) of the power channels are kept on BB3+ and
// streamed to the module during the execution, see list_feeder.h.
namespace list {

void init();

// incremented by every change of a list of any channel
uint32_t getVersion();

void resetChannelList(int powerChannelIndex);
// the power channel gets another index (power_channels.cpp)
void moveChannelList(int fromPowerChannelIndex, int toPowerChannelIndex);
void reset();

void setDwellList(int powerChannelIndex, float *list, uint16_t listLength);
float *getDwellList(int powerChannelIndex, uint16_t *listLength);

void setVoltageList(int powerChannelIndex, float *list, uint16_t listLength);
float *getVoltageList(int powerChannelIndex, uint16_t *listLength);

void setCurrentList(int powerChannelIndex, float *list, uint16_t listLength);
float *getCurrentList(int powerChannelIndex, uint16_t *listLength);

uint16_t getListCount(int powerChannelIndex);
void setListCount(int powerChannelIndex, uint16_t value);

bool isListEmpty(int powerChannelIndex);

bool areListLengthsEquivalent(uint16_t size1, uint16_t size2);
bool areListLengthsEquivalent(uint16_t size1, uint16_t size2, uint16_t size3);
bool areListLengthsEquivalent(int powerChannelIndex);

// the steps against the limits of the channel, from the module (not from the
// control thread)
int checkLimits(int powerChannelIndex);

bool loadList(
    storage::BufferedFileRead &file,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength,
    bool showProgress
);
bool loadList(
    const char *filePath,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength,
    bool showProgress,
    int *err
);
bool loadList(int powerChannelIndex, const char *filePath, int *err);

bool saveList(
    storage::BufferedFileWrite &file,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength,
    bool showProgress
);
bool saveList(
    const char *filePath,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength,
    bool showProgress,
    int *err
);
bool saveList(int powerChannelIndex, const char *filePath, int *err);
// BACKGROUND_MESSAGE_SAVE_LIST
void onSaveListMessage(int powerChannelIndex);

} // namespace list
} // namespace eez
