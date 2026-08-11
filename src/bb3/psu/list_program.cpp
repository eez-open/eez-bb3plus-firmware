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

#include <eez/conf-internal.h>

#include <bb3/psu/psu.h>

#include <math.h>

#include <scpi/scpi.h>

#include <bb3/system.h>
#include <bb3/firmware.h>

#include <bb3/psu/psu.h>
#include <bb3/psu/list_program.h>
#include <bb3/psu/sd_card.h>

#include <bb3/psu/gui/psu.h>

#include <eez/fs/fs.h>

#define CONF_SAVE_LIST_TIMEOUT_MS 2000

namespace eez {

extern char g_listFilePath[CH_MAX][MAX_PATH_LENGTH];

namespace psu {
namespace list {

static EXTRAM_DATA struct {
    float dwellList[MAX_LIST_LENGTH];
    uint16_t dwellListLength;

    float voltageList[MAX_LIST_LENGTH];
    uint16_t voltageListLength;

    float currentList[MAX_LIST_LENGTH];
    uint16_t currentListLength;

    uint16_t count;
} g_channelsLists[CH_MAX];

////////////////////////////////////////////////////////////////////////////////

void init() {
    reset();
}

void resetChannelList(int i) {
    g_channelsLists[i].voltageListLength = 0;
    g_channelsLists[i].currentListLength = 0;
    g_channelsLists[i].dwellListLength = 0;

    g_channelsLists[i].count = 1;
}

void reset() {
    for (int i = 0; i < CH_NUM; ++i) {
        resetChannelList(i);
    }
}

void setDwellList(int i, float *list, uint16_t listLength) {
    memcpy(g_channelsLists[i].dwellList, list, listLength * sizeof(float));
    g_channelsLists[i].dwellListLength = listLength;
}

float *getDwellList(int i, uint16_t *listLength) {
    *listLength = g_channelsLists[i].dwellListLength;
    return g_channelsLists[i].dwellList;
}

void setVoltageList(int i, float *list, uint16_t listLength) {
    memcpy(g_channelsLists[i].voltageList, list, listLength * sizeof(float));
    g_channelsLists[i].voltageListLength = listLength;
}

float *getVoltageList(int i, uint16_t *listLength) {
    *listLength = g_channelsLists[i].voltageListLength;
    return g_channelsLists[i].voltageList;
}

void setCurrentList(int i, float *list, uint16_t listLength) {
    memcpy(g_channelsLists[i].currentList, list, listLength * sizeof(float));
    g_channelsLists[i].currentListLength = listLength;
}

float *getCurrentList(int i, uint16_t *listLength) {
    *listLength = g_channelsLists[i].currentListLength;
    return g_channelsLists[i].currentList;
}

uint16_t getListCount(int i) {
    return g_channelsLists[i].count;
}

void setListCount(int i, uint16_t value) {
    g_channelsLists[i].count = value;
}

bool isListEmpty(int i) {
    return g_channelsLists[i].dwellListLength == 0 &&
           g_channelsLists[i].voltageListLength == 0 &&
           g_channelsLists[i].currentListLength == 0;
}

bool areListLengthsEquivalent(uint16_t size1, uint16_t size2) {
    return size1 != 0 && size2 != 0 && (size1 == 1 || size2 == 1 || size1 == size2);
}

bool areListLengthsEquivalent(uint16_t size1, uint16_t size2, uint16_t size3) {
    return list::areListLengthsEquivalent(size1, size2) &&
           list::areListLengthsEquivalent(size1, size3) &&
           list::areListLengthsEquivalent(size2, size3);
}

bool areListLengthsEquivalent(int i) {
    return list::areListLengthsEquivalent(g_channelsLists[i].dwellListLength,
                                          g_channelsLists[i].voltageListLength,
                                          g_channelsLists[i].currentListLength);
}

bool areVoltageAndDwellListLengthsEquivalent(int i) {
    return areListLengthsEquivalent(g_channelsLists[i].voltageListLength,
                                    g_channelsLists[i].dwellListLength);
}

bool areCurrentAndDwellListLengthsEquivalent(int i) {
    return areListLengthsEquivalent(g_channelsLists[i].currentListLength,
                                    g_channelsLists[i].dwellListLength);
}

bool areVoltageAndCurrentListLengthsEquivalent(int i) {
    return areListLengthsEquivalent(g_channelsLists[i].voltageListLength,
                                    g_channelsLists[i].currentListLength);
}

int checkLimits(int iChannel) {
    float uLimit = power_channels::get(iChannel, power_channels::SETTING_U_LIMIT);
    float iLimit = power_channels::get(iChannel, power_channels::SETTING_I_LIMIT);
    float pLimit = power_channels::get(iChannel, power_channels::SETTING_P_LIMIT);

    uint16_t voltageListLength = g_channelsLists[iChannel].voltageListLength;
    uint16_t currentListLength = g_channelsLists[iChannel].currentListLength;

    for (int j = 0; j < voltageListLength || j < currentListLength; ++j) {
        float voltage = g_channelsLists[iChannel].voltageList[j % voltageListLength];

        if (j < voltageListLength) {
            float roundedValue = power_channels::roundValue(iChannel, UNIT_VOLT, voltage);
            float diff = fabsf(roundedValue - voltage);
            if (diff > 5E-6f) {
                return SCPI_ERROR_CANNOT_SET_LIST_VALUE;
            }
            voltage = roundedValue;
        }

        float current = g_channelsLists[iChannel].currentList[j % currentListLength];

        if (j < currentListLength) {
            float roundedValue = power_channels::roundValue(iChannel, UNIT_AMPER, current);
            float diff = fabsf(roundedValue - current);
            if (diff > 5E-6f) {
                return SCPI_ERROR_CANNOT_SET_LIST_VALUE;
            }
            current = roundedValue;
        }

                if (voltage > uLimit) {
            g_errorPowerChannelIndex = iChannel;
            return SCPI_ERROR_VOLTAGE_LIMIT_EXCEEDED;
        }

        if (current > iLimit) {
            g_errorPowerChannelIndex = iChannel;
            return SCPI_ERROR_CURRENT_LIMIT_EXCEEDED;
        }

        if (voltage * current > pLimit) {
            g_errorPowerChannelIndex = iChannel;
            return SCPI_ERROR_POWER_LIMIT_EXCEEDED;
        }
    }

    return 0;
}

bool loadList(
    sd_card::BufferedFileRead &file,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength,
    bool showProgress,
    int *err
) {
    dwellListLength = 0;
    voltageListLength = 0;
    currentListLength = 0;

    bool success = true;

#if OPTION_DISPLAY
    size_t totalSize = file.size();
#endif

    for (int i = 0; i < MAX_LIST_LENGTH; ++i) {
        sd_card::matchZeroOrMoreSpaces(file);
        if (!file.available() || file.peek() == '`') {
            break;
        }

        float value;

        if (sd_card::match(file, LIST_CSV_FILE_NO_VALUE_CHAR)) {
            if (i < dwellListLength) {
                success = false;
                break;
            }
        } else if (sd_card::match(file, value)) {
            if (i == dwellListLength) {
                dwellList[i] = value;
                dwellListLength = i + 1;
            } else {
                success = false;
                break;
            }
        } else {
            success = false;
            break;
        }

        sd_card::match(file, CSV_SEPARATOR);

        if (sd_card::match(file, LIST_CSV_FILE_NO_VALUE_CHAR)) {
            if (i < voltageListLength) {
                success = false;
                break;
            }
        } else if (sd_card::match(file, value)) {
            if (i == voltageListLength) {
                voltageList[i] = value;
                ++voltageListLength;
            } else {
                success = false;
                break;
            }
        } else {
            success = false;
            break;
        }

        sd_card::match(file, CSV_SEPARATOR);

        if (sd_card::match(file, LIST_CSV_FILE_NO_VALUE_CHAR)) {
            if (i < currentListLength) {
                success = false;
                break;
            }
        } else if (sd_card::match(file, value)) {
            if (i == currentListLength) {
                currentList[i] = value;
                ++currentListLength;
            } else {
                success = false;
                break;
            }
        } else {
            success = false;
            break;
        }

#if OPTION_DISPLAY
        if (showProgress) {
            psu::gui::updateProgressPage(file.tell(), totalSize);
        }
#endif
    }

    return success;
}


bool loadList(
    const char *filePath,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength,
    bool showProgress,
    int *err
) {
    if (!sd_card::isMounted(filePath, err)) {
        return false;
    }

    if (!sd_card::exists(filePath, err)) {
        if (err) {
            *err = SCPI_ERROR_FILE_NOT_FOUND;
        }
        return false;
    }

    File file;
    if (!file.open(filePath, FILE_OPEN_EXISTING | FILE_READ)) {
        if (err) {
            *err = SCPI_ERROR_MASS_STORAGE_ERROR;
        }
        return false;
    }

    sd_card::BufferedFileRead bufferedFile(file);

    bool success = loadList(bufferedFile, dwellList, dwellListLength, voltageList, voltageListLength, currentList, currentListLength, showProgress, err);

    file.close();

    if (err) {
        if (success) {
            *err = SCPI_RES_OK;
        } else {
            // TODO replace with more specific error
            *err = SCPI_ERROR_EXECUTION_ERROR;
        }
    }

    return success;
}

bool loadList(int iChannel, const char *filePath, int *err) {
    float dwellList[MAX_LIST_LENGTH];
    uint16_t dwellListLength = 0;

    float voltageList[MAX_LIST_LENGTH];
    uint16_t voltageListLength = 0;

    float currentList[MAX_LIST_LENGTH];
    uint16_t currentListLength = 0;
    
    if (loadList(filePath, dwellList, dwellListLength, voltageList, voltageListLength, currentList, currentListLength, false, err)) {
        setDwellList(iChannel, dwellList, dwellListLength);
        setVoltageList(iChannel, voltageList, voltageListLength);
        setCurrentList(iChannel, currentList, currentListLength);
        return true;
    }

    return false;
}

bool saveList(
    sd_card::BufferedFileWrite &file,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength,
    bool showProgress,
    int *err
) {
#if OPTION_DISPLAY
    uint16_t maxListLength = MAX(MAX(dwellListLength, voltageListLength), currentListLength);
#endif

    for (int i = 0; i < dwellListLength || i < voltageListLength || i < currentListLength; i++) {
        if (i < dwellListLength) {
            if (!file.print(dwellList[i], 4)) {
                return false;
            }
        } else {
            if (!file.print(LIST_CSV_FILE_NO_VALUE_CHAR)) {
                return false;
            }
        }

        if (!file.print(CSV_SEPARATOR)) {
            return false;
        }

        if (i < voltageListLength) {
            if (!file.print(voltageList[i], 4)) {
                return false;
            }
        } else {
            if (!file.print(LIST_CSV_FILE_NO_VALUE_CHAR)) {
                return false;
            }
        }

        if (!file.print(CSV_SEPARATOR)) {
            return false;
        }

        if (i < currentListLength) {
            if (!file.print(currentList[i], 4)) {
                return false;
            }
        } else {
            if (!file.print(LIST_CSV_FILE_NO_VALUE_CHAR)) {
                return false;
            }
        }

        if (!file.print('\n')) {
            return false;
        }

#if OPTION_DISPLAY
        if (showProgress) {
            psu::gui::updateProgressPage(i, maxListLength);
        }
#endif
    }

    return true;
}

bool saveList(
    const char *filePath,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength,
    bool showProgress,
    int *err
) {
    if (!sd_card::isMounted(filePath, err)) {
        return false;
    }

    if (!sd_card::makeParentDir(filePath, err)) {
        return false;
    }

    uint32_t timeout = millis() + CONF_SAVE_LIST_TIMEOUT_MS;
    while (millis() < timeout) {
        File file;
        if (file.open(filePath, FILE_CREATE_ALWAYS | FILE_WRITE)) {
            sd_card::BufferedFileWrite bufferedFile(file);

            if (saveList(bufferedFile, dwellList, dwellListLength, voltageList, voltageListLength, currentList, currentListLength, showProgress, err)) {
                if (bufferedFile.flush()) {
                    if (file.close()) {
                        onSdCardFileChangeHook(filePath);
                        if (err) {
                            *err = SCPI_RES_OK;
                        }
                        return true;
                    }
                }
            }
        }

        sd_card::reinitialize();  
    }

    if (err) {
        *err = SCPI_ERROR_MASS_STORAGE_ERROR;
    }
    return false;
}

bool saveList(int iChannel, const char *filePath, int *err) {
    if (!g_shutdownInProgress && !isLowPriorityThread()) {
        stringCopy(&g_listFilePath[iChannel][0], sizeof(g_listFilePath[iChannel]), filePath);
        sendMessageToLowPriorityThread(THREAD_MESSAGE_SAVE_LIST, iChannel);
        return true;
    }

    auto &channelList = g_channelsLists[iChannel];
    return saveList(
        filePath,
        channelList.dwellList, channelList.dwellListLength,
        channelList.voltageList, channelList.voltageListLength,
        channelList.currentList, channelList.currentListLength,
        false,
        err
    );
}

} // namespace list
} // namespace psu
} // namespace eez
