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

#include <math.h>

#include <atomic>

#include <scpi/scpi.h>

#include <bb3/system.h>

#include <bb3/list/list_program.h>
#include <bb3/tracking/tracking.h>
#include <bb3/storage/storage.h>
#include <bb3/scpi/scpi.h>

#include <bb3/gui/app_context.h>

#include <bb3/module/module-scpi-client.h>

#include <bb3/storage/file.h>
#include <bb3/storage/buffered_file.h>

#define CONF_SAVE_LIST_TIMEOUT_MS 2000

namespace eez {
namespace list {

// the file of the list saved in the background thread
static char g_saveListFilePath[CH_MAX][MAX_PATH_LENGTH];

static struct {
    float dwellList[MAX_LIST_LENGTH];
    uint16_t dwellListLength;

    float voltageList[MAX_LIST_LENGTH];
    uint16_t voltageListLength;

    float currentList[MAX_LIST_LENGTH];
    uint16_t currentListLength;

    uint16_t count;
} g_channelsLists[CH_MAX];

static std::atomic<uint32_t> g_version;

////////////////////////////////////////////////////////////////////////////////

void init() {
    reset();
}

uint32_t getVersion() {
    return g_version;
}

void resetChannelList(int powerChannelIndex) {
    g_channelsLists[powerChannelIndex].voltageListLength = 0;
    g_channelsLists[powerChannelIndex].currentListLength = 0;
    g_channelsLists[powerChannelIndex].dwellListLength = 0;

    g_channelsLists[powerChannelIndex].count = 1;

    g_version++;
}

void moveChannelList(int fromPowerChannelIndex, int toPowerChannelIndex) {
    g_channelsLists[toPowerChannelIndex] = g_channelsLists[fromPowerChannelIndex];
    g_version++;
}

void reset() {
    for (int powerChannelIndex = 0; powerChannelIndex < CH_NUM; ++powerChannelIndex) {
        resetChannelList(powerChannelIndex);
    }
}

// A list set on a power channel of the tracking group is set on all of them
// (tracking.h): the group runs the same list, started by one *TRG.
template <typename Copy>
static void copyToTrackingGroup(int powerChannelIndex, Copy copy) {
    if (!tracking::isTracked(powerChannelIndex)) {
        return;
    }
    for (int i = 0; i < CH_NUM; i++) {
        if (i != powerChannelIndex && tracking::isTracked(i)) {
            copy(g_channelsLists[powerChannelIndex], g_channelsLists[i]);
        }
    }
}

void setDwellList(int powerChannelIndex, float *list, uint16_t listLength) {
    memcpy(g_channelsLists[powerChannelIndex].dwellList, list, listLength * sizeof(float));
    g_channelsLists[powerChannelIndex].dwellListLength = listLength;
    copyToTrackingGroup(powerChannelIndex, [](const auto &from, auto &to) {
        memcpy(to.dwellList, from.dwellList, from.dwellListLength * sizeof(float));
        to.dwellListLength = from.dwellListLength;
    });
    g_version++;
}

float *getDwellList(int powerChannelIndex, uint16_t *listLength) {
    *listLength = g_channelsLists[powerChannelIndex].dwellListLength;
    return g_channelsLists[powerChannelIndex].dwellList;
}

void setVoltageList(int powerChannelIndex, float *list, uint16_t listLength) {
    memcpy(g_channelsLists[powerChannelIndex].voltageList, list, listLength * sizeof(float));
    g_channelsLists[powerChannelIndex].voltageListLength = listLength;
    copyToTrackingGroup(powerChannelIndex, [](const auto &from, auto &to) {
        memcpy(to.voltageList, from.voltageList, from.voltageListLength * sizeof(float));
        to.voltageListLength = from.voltageListLength;
    });
    g_version++;
}

float *getVoltageList(int powerChannelIndex, uint16_t *listLength) {
    *listLength = g_channelsLists[powerChannelIndex].voltageListLength;
    return g_channelsLists[powerChannelIndex].voltageList;
}

void setCurrentList(int powerChannelIndex, float *list, uint16_t listLength) {
    memcpy(g_channelsLists[powerChannelIndex].currentList, list, listLength * sizeof(float));
    g_channelsLists[powerChannelIndex].currentListLength = listLength;
    copyToTrackingGroup(powerChannelIndex, [](const auto &from, auto &to) {
        memcpy(to.currentList, from.currentList, from.currentListLength * sizeof(float));
        to.currentListLength = from.currentListLength;
    });
    g_version++;
}

float *getCurrentList(int powerChannelIndex, uint16_t *listLength) {
    *listLength = g_channelsLists[powerChannelIndex].currentListLength;
    return g_channelsLists[powerChannelIndex].currentList;
}

uint16_t getListCount(int powerChannelIndex) {
    return g_channelsLists[powerChannelIndex].count;
}

void setListCount(int powerChannelIndex, uint16_t value) {
    g_channelsLists[powerChannelIndex].count = value;
    copyToTrackingGroup(powerChannelIndex, [](const auto &from, auto &to) {
        to.count = from.count;
    });
    g_version++;
}

bool isListEmpty(int powerChannelIndex) {
    return g_channelsLists[powerChannelIndex].dwellListLength == 0 &&
           g_channelsLists[powerChannelIndex].voltageListLength == 0 &&
           g_channelsLists[powerChannelIndex].currentListLength == 0;
}

bool areListLengthsEquivalent(uint16_t size1, uint16_t size2) {
    return size1 != 0 && size2 != 0 && (size1 == 1 || size2 == 1 || size1 == size2);
}

bool areListLengthsEquivalent(uint16_t size1, uint16_t size2, uint16_t size3) {
    return list::areListLengthsEquivalent(size1, size2) &&
           list::areListLengthsEquivalent(size1, size3) &&
           list::areListLengthsEquivalent(size2, size3);
}

bool areListLengthsEquivalent(int powerChannelIndex) {
    return list::areListLengthsEquivalent(g_channelsLists[powerChannelIndex].dwellListLength,
                                          g_channelsLists[powerChannelIndex].voltageListLength,
                                          g_channelsLists[powerChannelIndex].currentListLength);
}

// The steps against the limits of the channel (VOLTage:LIMit?, CURRent:LIMit?
// and POWer:LIMit? of the module), the module rounds the values.
int checkLimits(int powerChannelIndex) {
    modules::ScpiClient scpi(power_channels::getChannelAddress(powerChannelIndex));
    float uLimit = 0, iLimit = 0, pLimit = 0;
    int err = scpi.queryNumber("VOLT:LIM?", uLimit);
    if (!err) {
        err = scpi.queryNumber("CURR:LIM?", iLimit);
    }
    if (!err) {
        err = scpi.queryNumber("POW:LIM?", pLimit);
    }
    if (err) {
        return err;
    }

    uint16_t voltageListLength = g_channelsLists[powerChannelIndex].voltageListLength;
    uint16_t currentListLength = g_channelsLists[powerChannelIndex].currentListLength;

    for (int j = 0; j < voltageListLength || j < currentListLength; ++j) {
        float voltage = g_channelsLists[powerChannelIndex].voltageList[j % voltageListLength];
        float current = g_channelsLists[powerChannelIndex].currentList[j % currentListLength];

        if (voltage > uLimit) {
            return SCPI_ERROR_VOLTAGE_LIMIT_EXCEEDED;
        }

        if (current > iLimit) {
            return SCPI_ERROR_CURRENT_LIMIT_EXCEEDED;
        }

        if (voltage * current > pLimit) {
            return SCPI_ERROR_POWER_LIMIT_EXCEEDED;
        }
    }

    return 0;
}

bool loadList(
    storage::BufferedFileRead &file,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength,
    bool showProgress
) {
    dwellListLength = 0;
    voltageListLength = 0;
    currentListLength = 0;

    bool success = true;

    size_t totalSize = file.size();

    for (int i = 0; i < MAX_LIST_LENGTH; ++i) {
        storage::matchZeroOrMoreSpaces(file);
        if (!file.available() || file.peek() == '`') {
            break;
        }

        float value;

        if (storage::match(file, LIST_CSV_FILE_NO_VALUE_CHAR)) {
            if (i < dwellListLength) {
                success = false;
                break;
            }
        } else if (storage::match(file, value)) {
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

        storage::match(file, CSV_SEPARATOR);

        if (storage::match(file, LIST_CSV_FILE_NO_VALUE_CHAR)) {
            if (i < voltageListLength) {
                success = false;
                break;
            }
        } else if (storage::match(file, value)) {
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

        storage::match(file, CSV_SEPARATOR);

        if (storage::match(file, LIST_CSV_FILE_NO_VALUE_CHAR)) {
            if (i < currentListLength) {
                success = false;
                break;
            }
        } else if (storage::match(file, value)) {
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

        if (showProgress) {
            gui::updateProgressPage(file.tell(), totalSize);
        }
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
    if (!storage::exists(filePath, err)) {
        if (err) {
            *err = SCPI_ERROR_FILE_NOT_FOUND;
        }
        return false;
    }

    storage::File file;
    if (!file.open(filePath, storage::File::MODE_READ)) {
        if (err) {
            *err = SCPI_ERROR_MASS_STORAGE_ERROR;
        }
        return false;
    }

    storage::BufferedFileRead bufferedFile(file);

    bool success = loadList(bufferedFile, dwellList, dwellListLength, voltageList, voltageListLength, currentList, currentListLength, showProgress);

    file.close();

    if (err) {
        if (success) {
            *err = SCPI_ERROR_NO_ERROR;
        } else {
            // TODO replace with more specific error
            *err = SCPI_ERROR_EXECUTION_ERROR;
        }
    }

    return success;
}

bool loadList(int powerChannelIndex, const char *filePath, int *err) {
    float dwellList[MAX_LIST_LENGTH];
    uint16_t dwellListLength = 0;

    float voltageList[MAX_LIST_LENGTH];
    uint16_t voltageListLength = 0;

    float currentList[MAX_LIST_LENGTH];
    uint16_t currentListLength = 0;
    
    if (loadList(filePath, dwellList, dwellListLength, voltageList, voltageListLength, currentList, currentListLength, false, err)) {
        setDwellList(powerChannelIndex, dwellList, dwellListLength);
        setVoltageList(powerChannelIndex, voltageList, voltageListLength);
        setCurrentList(powerChannelIndex, currentList, currentListLength);
        return true;
    }

    return false;
}

bool saveList(
    storage::BufferedFileWrite &file,
    float *dwellList, uint16_t &dwellListLength,
    float *voltageList, uint16_t &voltageListLength,
    float *currentList, uint16_t &currentListLength,
    bool showProgress
) {
    uint16_t maxListLength = MAX(MAX(dwellListLength, voltageListLength), currentListLength);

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

        if (showProgress) {
            gui::updateProgressPage(i, maxListLength);
        }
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
    if (!storage::makeParentDir(filePath, err)) {
        return false;
    }

    uint32_t timeout = millis() + CONF_SAVE_LIST_TIMEOUT_MS;
    while (millis() < timeout) {
        storage::File file;
        if (file.open(filePath, storage::File::MODE_CREATE)) {
            storage::BufferedFileWrite bufferedFile(file);

            if (saveList(bufferedFile, dwellList, dwellListLength, voltageList, voltageListLength, currentList, currentListLength, showProgress)) {
                if (bufferedFile.flush()) {
                    if (file.close()) {
                        onStorageFileChangeHook(filePath);
                        if (err) {
                            *err = SCPI_ERROR_NO_ERROR;
                        }
                        return true;
                    }
                }
            }
        }
    }

    if (err) {
        *err = SCPI_ERROR_MASS_STORAGE_ERROR;
    }
    return false;
}

bool saveList(int powerChannelIndex, const char *filePath, int *err) {
    if (!g_shutdownInProgress && !isBackgroundThread()) {
        stringCopy(g_saveListFilePath[powerChannelIndex], sizeof(g_saveListFilePath[powerChannelIndex]), filePath);
        sendMessageToBackgroundThread(BACKGROUND_MESSAGE_SAVE_LIST, powerChannelIndex);
        return true;
    }

    auto &channelList = g_channelsLists[powerChannelIndex];
    return saveList(
        filePath,
        channelList.dwellList, channelList.dwellListLength,
        channelList.voltageList, channelList.voltageListLength,
        channelList.currentList, channelList.currentListLength,
        false,
        err
    );
}

void onSaveListMessage(int powerChannelIndex) {
    int err;
    if (!saveList(powerChannelIndex, g_saveListFilePath[powerChannelIndex], &err)) {
        scpi::generateError(err);
    }
}

} // namespace list
} // namespace eez
