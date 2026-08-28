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

// The lists (trigger mode LIST) of the power channels are kept on BB3+ and
// streamed to the module during the execution, see dib_generic::ListFeeder.
namespace list {

void init();

void resetChannelList(int iChannel);
void reset();

void setDwellList(int iChannel, float *list, uint16_t listLength);
float *getDwellList(int iChannel, uint16_t *listLength);

void setVoltageList(int iChannel, float *list, uint16_t listLength);
float *getVoltageList(int iChannel, uint16_t *listLength);

void setCurrentList(int iChannel, float *list, uint16_t listLength);
float *getCurrentList(int iChannel, uint16_t *listLength);

uint16_t getListCount(int iChannel);
void setListCount(int iChannel, uint16_t value);

bool isListEmpty(int iChannel);

bool areListLengthsEquivalent(uint16_t size1, uint16_t size2);
bool areListLengthsEquivalent(uint16_t size1, uint16_t size2, uint16_t size3);
bool areListLengthsEquivalent(int iChannel);
bool areVoltageAndDwellListLengthsEquivalent(int iChannel);
bool areCurrentAndDwellListLengthsEquivalent(int iChannel);
bool areVoltageAndCurrentListLengthsEquivalent(int iChannel);

// the steps against the limits of the channel, from the module (not from the
// PSU thread)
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

}
}
} // namespace eez::psu::list