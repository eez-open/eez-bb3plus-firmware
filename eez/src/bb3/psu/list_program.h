/*
 * EEZ Modular Firmware
 * Copyright (C) 2015-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */
 
#pragma once

#define LIST_EXT ".list"

namespace eez {

// forward declaration
class File;
    
namespace psu {

// forward declaration
namespace sd_card {
class BufferedFileRead;
class BufferedFileWrite;
}

namespace list {

void init();

void resetChannelList(PowerChannel &channel);
void reset();

void setDwellList(PowerChannel &channel, float *list, uint16_t listLength);
float *getDwellList(PowerChannel &channel, uint16_t *listLength);

void setVoltageList(PowerChannel &channel, float *list, uint16_t listLength);
float *getVoltageList(PowerChannel &channel, uint16_t *listLength);

void setCurrentList(PowerChannel &channel, float *list, uint16_t listLength);
float *getCurrentList(PowerChannel &channel, uint16_t *listLength);

uint16_t getListCount(PowerChannel &channel);
void setListCount(PowerChannel &channel, uint16_t value);

bool isListEmpty(PowerChannel &channel);

bool areListLengthsEquivalent(uint16_t size1, uint16_t size2);
bool areListLengthsEquivalent(uint16_t size1, uint16_t size2, uint16_t size3);
bool areListLengthsEquivalent(PowerChannel &channel);
bool areVoltageAndDwellListLengthsEquivalent(PowerChannel &channel);
bool areCurrentAndDwellListLengthsEquivalent(PowerChannel &channel);
bool areVoltageAndCurrentListLengthsEquivalent(PowerChannel &channel);

int checkLimits(int iChannel);

bool loadList(
    sd_card::BufferedFileRead &file,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength,
    bool showProgress,
    int *err
);
bool loadList(
    const char *filePath,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength,
    bool showProgress,
    int *err
);
bool loadList(int iChannel, const char *filePath, int *err);

bool saveList(
    sd_card::BufferedFileWrite &file,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength,
    bool showProgress,
    int *err
);
bool saveList(
    const char *filePath,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength,
    bool showProgress,
    int *err
);
bool saveList(int iChannel, const char *filePath, int *err);

void executionStart(PowerChannel &channel);

int maxListsSize(PowerChannel &channel);

bool setListValue(PowerChannel &channel, int16_t it, int *err);

void tick();

bool isActive();
bool isActive(PowerChannel &channel);

extern int g_numChannelsWithVisibleCounters;
extern int g_channelsWithVisibleCounters[CH_MAX];
bool getCurrentDwellTime(PowerChannel &channel, int32_t &remaining, uint32_t &total);

void abort();

}
}
} // namespace eez::psu::list