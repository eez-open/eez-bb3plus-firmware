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

#include <bb3/temperature.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/io_pins.h>
#include <bb3/storage/storage.h>
#include <bb3/storage/buffered_file.h>
#include <bb3/storage/file.h>

#define PROFILE_EXT ".profile"

namespace eez {
/// Configuration profiles (save, recall, ...).
namespace profile {

// the location saved and recalled in memory, not in a file (e.g. the state
// before the self-test, *SAV/*RCL 10)
static const int MEMORY_LOCATION = NUM_PROFILE_LOCATIONS - 1;

// the module settings saved in the profile (the persistent module fields), the
// labels are in SlotParameters::labelsAndColors
#define MAX_SLOT_PARAMETERS_SIZE 1024

/// Slot (module) parameters stored in profile: the slot label and color and
/// the channel labels (labels-and-colors.h) and the module settings (the
/// module fields of the power channels are saved here).
struct SlotParameters {
    uint16_t moduleType;
    uint16_t moduleRevision;
    bool parametersAreValid;
    labels_and_colors::SlotParameters labelsAndColors;
    uint32_t parameters[MAX_SLOT_PARAMETERS_SIZE  / 4];
};

/// Channel binary flags stored in profile.
struct ProfileFlags {
    unsigned isValid: 1;
    unsigned powerIsUp: 1;
    unsigned triggerContinuousInitializationEnabled: 1;
    unsigned triggerInitiateAll: 1;
    unsigned reserved : 12;
};

enum LoadStatus {
    LOAD_STATUS_ONLY_NAME,
    LOAD_STATUS_LOADING,
    LOAD_STATUS_LOADED
};

// the encoder modes (edit_mode_step), in the group encoderModes of the profile
struct EncoderModes {
    unsigned frequency: 3;
    unsigned duty: 3;

    unsigned rampAndDelayDuration: 3;

    unsigned recording: 3;
    unsigned visibleValueDiv: 3;
    unsigned xAxisOffset: 3;

    unsigned scrollBar: 3;    

	unsigned functionGeneratorFrequency: 3;
    unsigned functionGeneratorPhaseShift: 3;
	unsigned functionGeneratorAmplitude: 3;
	unsigned functionGeneratorOffset: 3;
	unsigned functionGeneratorDutyCycle: 3;
    unsigned functionGeneratorPreviewPeriod: 3;
};

struct FunctionGeneratorOptions {
	unsigned isFreq : 1;
	unsigned isAmpl : 1;
};

struct FunctionGeneratorParameters {
	FunctionGeneratorOptions options;
    float previewPeriod;
};

struct ScriptingOptions {
    unsigned autoStartConfirmation : 1;
};

struct ScriptingParameters {
	char autoStartScript[MAX_PATH_LENGTH + 1];
	ScriptingOptions options;
};

/// Profile parameters.
struct Parameters {
    LoadStatus loadStatus;
    ProfileFlags flags;
    char name[PROFILE_NAME_MAX_LENGTH + 1];
    SlotParameters slots[NUM_SLOTS];
    // label and color of the power channels (CHn, labels-and-colors.h), the
    // rest of a power channel is in the module fields of its slot, the lists
    // are in List
    labels_and_colors::PowerChannelParameters powerChannels[CH_MAX];
    // the power channels that track each other, bit n - 1 for CHn
    // (tracking.h), 0 if none
    unsigned int trackingGroup;
    // coupling::Type, TYPE_NONE if not coupled
    unsigned int couplingType;
    temperature::ProtectionConfiguration tempProt[temp_sensor::MAX_NUM_TEMP_SENSORS];
    uint16_t triggerSource;
    float triggerDelay;
    io_pins::IOPin ioPins[NUM_IO_PINS];
    float ioPinsPwmFrequency[NUM_IO_PINS - DOUT1];
    float ioPinsPwmDuty[NUM_IO_PINS - DOUT1];
    uint8_t uartMode;
    unsigned int uartBaudRate;
    unsigned int uartDataBits;
    unsigned int uartStopBits;
    unsigned int uartParity;    
    EncoderModes encoderModes;
    FunctionGeneratorParameters functionGeneratorParameters;
    ScriptingParameters scriptingParameters;
};

void init();


void saveIfDirty();
// Saves the state to profile 0 now, also if it didn't change (e.g. before a
// firmware update, system_update.h).
bool saveProfile0(int *err);

Parameters *getProfileParameters(int location);

enum {
    RECALL_OPTION_FORCE_DISABLE_OUTPUT = 0x01,
    RECALL_OPTION_IGNORE_POWER = 0x02,
    // don't wait for the modules to execute the posted commands (e.g. the
    // auto recall at boot, nobody waits for the result)
    RECALL_OPTION_NO_WAIT_FOR_MODULES = 0x04
};

bool recallFromLocation(int location);
bool recallFromLocation(int location, int recallOptions, bool showProgress, int *err);
bool recallFromFile(const char *filePath, int recallOptions, bool showProgress, int *err);

void recallStateFromControlThread();

bool saveToLocation(int location);
bool saveToLocation(int location, const char *name, bool showProgress, int *err);
bool saveToFile(const char *filePath, bool showProgress, int *err);

bool importFileToLocation(const char *filePath, int location, bool showProgress, int *err);
bool exportLocationToFile(int location, const char *filePath, bool showProgress, int *err);

bool deleteLocation(int location, bool showProgress, int *err);
bool deleteAllLocations(int *err);

bool isLoaded(int location);
bool isValid(int location);

void getSaveName(int location, char *name, size_t nameLength);

bool setName(int location, const char *name, bool showProgress, int *err);
void getName(int location, char *name, int count);

bool getFreezeState();
void setFreezeState(bool value);

void loadProfileParametersToCache(int location);

class WriteContext {
public:
    WriteContext(storage::File &file_);

    bool group(const char *groupName);
    bool group(const char *groupNamePrefix, unsigned int index);

    bool property(const char *propertyName, int value);
    bool property(const char *propertyName, unsigned int value);
    bool property(const char *propertyName, int64_t value);
    bool property(const char *propertyName, uint64_t value);
    bool property(const char *propertyName, float value);
    bool property(const char *propertyName, double value);
    bool property(const char *propertyName, const char *str);
    bool property(
        const char *propertyName,
        float *dwellList, uint16_t &dwellListLength,
        float *voltageList, uint16_t &voltageListLength,
        float *currentList, uint16_t &currentListLength
        );

    bool flush();

private:
    storage::BufferedFileWrite file;
};

#define WRITE_PROPERTY(p1, p2) if (!ctx.property(p1, p2)) return false
#define WRITE_LIST_PROPERTY(p1, p2, p3, p4, p5, p6, p7) if (!ctx.property(p1, p2, p3, p4, p5, p6, p7)) return false

struct List;

class ReadContext {
public:
    ReadContext(storage::File &file_);

    bool doRead(bool(*callback)(ReadContext &ctx, Parameters &parameters, List *lists), Parameters &parameters, List *lists, int options, bool showProgress);

    // Moves to the value of the next property, after the group lines before
    // it. False at the end of the file. A line without '=' is skipped.
    bool nextProperty();

    bool matchGroup(const char *groupName);
    bool matchGroup(const char *groupNamePrefix, int &index);
    bool matchProperty(const char *name);

    const char *getGroupName() { return groupName; }
    const char *getPropertyName() { return propertyName; }

    // True if the rest of the line is empty: the property has no value.
    bool isValueMissing();
    // Skips the rest of the line.
    void skipLine();

	bool property(const char *name, int &value);
    bool property(const char *name, unsigned int &value);
    bool property(const char *name, uint16_t &value);
    bool property(const char *name, uint8_t &value);
    bool property(const char *name, bool &value);

    bool property(const char *name, float &value);
    bool property(const char *name, double &value);
    bool property(const char *name, int64_t &value);
    bool property(const char *name, uint64_t &value);
    bool property(const char *name, char *str, unsigned int strLength);

    bool listProperty(const char *name, int powerChannelIndex, List *lists);

    void skipPropertyValue();

    bool result;

private:
    storage::BufferedFileRead file;
    char groupName[100];
    char propertyName[100];
};

#define READ_FLAG(name, value) \
    { \
        auto temp = value; \
        if (ctx.property(name, temp)) { \
            value = temp; \
            return true; \
        } \
    }

#define READ_PROPERTY(name, value) \
    if (ctx.property(name, value)) { \
        return true; \
    }

#define READ_STRING_PROPERTY(name, str, strLength) \
    if (ctx.property(name, str, strLength)) { \
        return true; \
    }

#define READ_LIST_PROPERTY(name, powerChannelIndex, lists) \
    if (ctx.listProperty(name, powerChannelIndex, lists)) { \
        return true; \
    }

}
} // namespace profile
