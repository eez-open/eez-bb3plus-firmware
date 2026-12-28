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
#include <bb3/platform/platform.h>
#include <bb3/platform/encoder.h>
#if defined(EEZ_PLATFORM_SIMULATOR)
#include <bb3/platform/simulator/simulator.h>
#include <bb3/platform/simulator/board.h>
#endif

#include <bb3/scpi/scpi.h>
#include <bb3/sound.h>

#ifdef EEZ_PLATFORM_SIMULATOR

#include <bb3/io_pins.h>
#include <bb3/module/module-bridge-local.h>
#include <bb3/module/module-slot-change.h>

#include <eez/platform/simulator/events.h>

#include <math.h>
#include <string.h>

#include <string>

// the range of the simulated temperatures (SIMUlator:TEMPerature)
static const float SIM_TEMP_MIN = -100.0f;
static const float SIM_TEMP_DEF = 25.0f;
static const float SIM_TEMP_MAX = 200.0f;

// a module is taken out of a slot and another one started (SIMUlator:SLOT:MODule)
static const uint32_t SLOT_CHANGE_TIMEOUT_MS = 20000;

namespace eez {

using namespace simulator;

namespace scpi {

////////////////////////////////////////////////////////////////////////////////

scpi_result_t scpi_cmd_simulatorTemperature(scpi_t *context) {
    float value;
    if (!getNumberParam(context, UNIT_CELSIUS, SIM_TEMP_MIN, SIM_TEMP_MAX, SIM_TEMP_DEF, value)) {
        return SCPI_RES_ERR;
    }

    int32_t sensor;
    if (!getTempSensorParam(context, sensor)) {
        return SCPI_RES_ERR;
    }

    simulator::setTemperature(sensor, value);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_simulatorTemperatureQ(scpi_t *context) {
    int32_t sensor;
    if (!getTempSensorParam(context, sensor)) {
        return SCPI_RES_ERR;
    }

    float value;

    int32_t spec;
    if (!SCPI_ParamChoice(context, scpi_special_numbers_def, &spec, false)) {
        if (SCPI_ParamErrorOccurred(context)) {
            return SCPI_RES_ERR;
        }

        value = simulator::getTemperature(sensor);
    } else {
        if (spec == SCPI_NUM_MIN) {
            value = SIM_TEMP_MIN;
        } else if (spec == SCPI_NUM_MAX) {
            value = SIM_TEMP_MAX;
        } else if (spec == SCPI_NUM_DEF) {
            value = SIM_TEMP_DEF;
        } else {
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return SCPI_RES_ERR;
        }
    }

    resultNumber(context, value);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_simulatorExit(scpi_t *context) {
    simulator::exit();

    return SCPI_RES_OK;
}

// turns the encoder by counter detents (negative: the other way) and, with
// click, presses it, for the GUI tests (as the mouse wheel and the middle
// button over the display)
scpi_result_t scpi_cmd_simulatorEncoder(scpi_t *context) {
    int32_t counter;
    if (!SCPI_ParamInt(context, &counter, true)) {
        return SCPI_RES_ERR;
    }

    bool clicked = false;
    if (!SCPI_ParamBool(context, &clicked, false)) {
        if (SCPI_ParamErrorOccurred(context)) {
            return SCPI_RES_ERR;
        }
    }

    eez::platform::encoder::write(counter, clicked);

    return SCPI_RES_OK;
}

// touch at the simulator window coordinates (the display is at 204, 126), for
// the GUI tests
scpi_result_t scpi_cmd_simulatorTouch(scpi_t *context) {
    int32_t x;
    if (!SCPI_ParamInt(context, &x, true)) {
        return SCPI_RES_ERR;
    }

    int32_t y;
    if (!SCPI_ParamInt(context, &y, true)) {
        return SCPI_RES_ERR;
    }

    // optional end point and duration (ms): drag, e.g. SIMU:TOUCH 500,300,200,300,300;
    // then the start and the end point of a second finger
    int32_t x2 = x;
    int32_t y2 = y;
    int32_t duration = 150;
    if (SCPI_ParamInt(context, &x2, false)) {
        if (!SCPI_ParamInt(context, &y2, true)) {
            return SCPI_RES_ERR;
        }
        if (SCPI_ParamInt(context, &duration, false)) {
            int32_t second[4];
            if (SCPI_ParamInt(context, &second[0], false)) {
                for (int i = 1; i < 4; i++) {
                    if (!SCPI_ParamInt(context, &second[i], true)) {
                        return SCPI_RES_ERR;
                    }
                }
                eez::platform::simulator::simulateTwoFingers(
                    { x, y, x2, y2 }, { second[0], second[1], second[2], second[3] }, (uint32_t)duration
                );
                return SCPI_RES_OK;
            }
        }
    }

    eez::platform::simulator::simulateDrag(x, y, x2, y2, (uint32_t)duration);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_simulatorQuit(scpi_t *context) {
    return scpi_cmd_simulatorExit(context);
}

scpi_result_t scpi_cmd_simulatorPin1(scpi_t *context) {
    bool value;
    if (!SCPI_ParamBool(context, &value, TRUE)) {
        return SCPI_RES_ERR;
    }

    platform::writePin(DIN1, value ? 1 : 0);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_simulatorPin1Q(scpi_t *context) {
    SCPI_ResultBool(context, platform::readPin(DIN1) ? 1 : 0);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_simulatorPin2(scpi_t *context) {
    bool value;
    if (!SCPI_ParamBool(context, &value, TRUE)) {
        return SCPI_RES_ERR;
    }

    platform::writePin(DIN2, value ? 1 : 0);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_simulatorPin2Q(scpi_t *context) {
    SCPI_ResultBool(context, platform::readPin(DIN2) ? 1 : 0);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_simulatorPin3(scpi_t *context) {
    bool value;
    if (!SCPI_ParamBool(context, &value, TRUE)) {
        return SCPI_RES_ERR;
    }

    platform::writePin(DIN3, value ? 1 : 0);

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_simulatorPin3Q(scpi_t *context) {
    SCPI_ResultBool(context, platform::readPin(DIN3) ? 1 : 0);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_simulatorUart(scpi_t *context) {
	const char *text;
	size_t textLen;

	if (!SCPI_ParamCharacters(context, &text, &textLen, true)) {
		return SCPI_RES_ERR;
	}

	simulator::uartReceive(text, textLen);

	return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_simulatorUartQ(scpi_t *context) {
	std::string text = simulator::uartTakeTransmitted();
	SCPI_ResultArbitraryBlock(context, text.data(), text.size());
	return SCPI_RES_OK;
}

// the coupling relays of the simulated mainboard (board.h)
static const scpi_choice_def_t g_relayChoices[] = {
    { "NONE", 0 },
    { "SRA", COUPLING_RELAY_SRA },
    { "CGND", COUPLING_RELAY_CGND },
    { "SER", COUPLING_RELAY_SER },
    { "PAR", COUPLING_RELAY_PAR },
    { "PAR3", COUPLING_RELAY_PAR3 },
    SCPI_CHOICE_LIST_END
};

// the most the relays need to switch (coupling_relays.h)
static const uint32_t RELAY_SWITCH_TIMEOUT_MS = 200;

// SIMUlator:RELay <relay>[,<relay>[,<relay>]]: energizes these relays (NONE:
// none), without the checks of the coupling service, but with those of
// SYSMCU (a forbidden combination fails with "Settings conflict"). Returns
// when the relays are switched.
scpi_result_t scpi_cmd_simulatorRelay(scpi_t *context) {
    int32_t relay;
    if (!SCPI_ParamChoice(context, g_relayChoices, &relay, true)) {
        return SCPI_RES_ERR;
    }
    uint8_t combination = (uint8_t)relay;
    for (int i = 0; i < 2; i++) {
        if (!SCPI_ParamChoice(context, g_relayChoices, &relay, false)) {
            if (SCPI_ParamErrorOccurred(context)) {
                return SCPI_RES_ERR;
            }
            break;
        }
        combination |= (uint8_t)relay;
    }

    if (board::requestRelays(combination) != COUPLING_RELAYS_OK) {
        SCPI_ErrorPush(context, SCPI_ERROR_SETTINGS_CONFLICT);
        return SCPI_RES_ERR;
    }

    for (uint32_t i = 0; i < RELAY_SWITCH_TIMEOUT_MS && board::isSwitchingRelays(); i++) {
        sleepMs(1);
    }

    return SCPI_RES_OK;
}

// the energized relays, NONE if none
scpi_result_t scpi_cmd_simulatorRelayQ(scpi_t *context) {
    uint8_t relays = board::getRelays();
    if (relays == 0) {
        SCPI_ResultCharacters(context, "NONE", 4);
        return SCPI_RES_OK;
    }
    for (const scpi_choice_def_t *choice = g_relayChoices + 1; choice->name; choice++) {
        if (relays & choice->tag) {
            SCPI_ResultCharacters(context, choice->name, strlen(choice->name));
        }
    }
    return SCPI_RES_OK;
}

// SIMUlator:DIBFault <bool>: the test pulls ~DIB_FAULT low (ON) or releases
// it (OFF), as a module would.
scpi_result_t scpi_cmd_simulatorDibfault(scpi_t *context) {
    bool value;
    if (!SCPI_ParamBool(context, &value, TRUE)) {
        return SCPI_RES_ERR;
    }

    board::setTestDibFault(value);

    return SCPI_RES_OK;
}

// 1 while ~DIB_FAULT is low (pulled by a module or the test)
scpi_result_t scpi_cmd_simulatorDibfaultQ(scpi_t *context) {
    SCPI_ResultBool(context, board::isDibFaultLow() ? 1 : 0);
    return SCPI_RES_OK;
}

// The buzzer of the simulated board: the number of patterns BB3+ played since
// the start, then the durations of the last pattern (ms, alternately on and
// off, without the zeros at the end).
scpi_result_t scpi_cmd_simulatorBuzzerQ(scpi_t *context) {
    uint16_t pattern[BUZZER_PATTERN_SIZE];
    uint32_t numPatterns = board::getBuzzerPatterns(pattern);
    SCPI_ResultUInt32(context, numPatterns);
    for (int i = 0; i < BUZZER_PATTERN_SIZE && pattern[i] != 0; i++) {
        SCPI_ResultUInt32(context, pattern[i]);
    }
    return SCPI_RES_OK;
}

// The audio output: the number of sounds BB3+ started on it since the start,
// then the file of the last one and how long it plays (ms).
scpi_result_t scpi_cmd_simulatorAudioQ(scpi_t *context) {
    uint32_t count;
    const char *fileName;
    uint32_t durationMs;
    sound::getAudioPlayed(count, fileName, durationMs);
    SCPI_ResultUInt32(context, count);
    SCPI_ResultText(context, fileName);
    SCPI_ResultUInt32(context, durationMs);
    return SCPI_RES_OK;
}

// SIMUlator:SLOT:MODule <slot>,<module type>: puts another module in the slot
// (0: none), as the dropdown of the slot on the front panel. Returns when it is
// done. A module that covers the next slot takes out the module there.
scpi_result_t scpi_cmd_simulatorSlotModule(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    uint32_t moduleType;
    if (!SCPI_ParamUInt32(context, &moduleType, true)) {
        return SCPI_RES_ERR;
    }
    if (moduleType > 0xFFFF) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }

    if (!modules::changeSlotModule(slotIndex, (uint16_t)moduleType)) {
        // it doesn't fit in the slot, or a wide module covers the slot
        SCPI_ErrorPush(context, SCPI_ERROR_SETTINGS_CONFLICT);
        return SCPI_RES_ERR;
    }

    if (!modules::waitSlotChanges(SLOT_CHANGE_TIMEOUT_MS)) {
        SCPI_ErrorPush(context, SCPI_ERROR_EXECUTION_ERROR);
        return SCPI_RES_ERR;
    }

    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_simulatorSlotModuleQ(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    SCPI_ResultUInt32(context, modules::getSlotModuleType(slotIndex));
    return SCPI_RES_OK;
}

// The LEDs on the front mask of the module: 0 is off, n is on in the color n.
// NONE if it has none.
scpi_result_t scpi_cmd_simulatorSlotLedsQ(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    const ModuleLibraryInfo *library = findModuleLibrary(modules::getSlotModuleType(slotIndex));
    if (!library || library->leds.empty()) {
        SCPI_ResultCharacters(context, "NONE", 4);
        return SCPI_RES_OK;
    }

    uint32_t leds = getModuleLeds(slotIndex);
    for (size_t i = 0; i < library->leds.size(); i++) {
        SCPI_ResultUInt32(context, (leds >> (4 * i)) & 0xF);
    }
    return SCPI_RES_OK;
}

////////////////////////////////////////////////////////////////////////////////
// The load on the terminals of a slot (load.h). It stays in the slot also when
// the module there is changed.

static void getLoadTypeChoices(scpi_choice_def_t choices[NUM_LOAD_TYPES + 1]) {
    for (int type = 0; type < NUM_LOAD_TYPES; type++) {
        choices[type] = { getLoadTypeInfo(type).scpiName, type };
    }
    choices[NUM_LOAD_TYPES] = SCPI_CHOICE_LIST_END;
}

static void getLoadParamChoices(int type, scpi_choice_def_t choices[MAX_LOAD_PARAMS + 1]) {
    const LoadTypeInfo &info = getLoadTypeInfo(type);
    for (int i = 0; i < info.numParams; i++) {
        choices[i] = { info.params[i].scpiName, i };
    }
    choices[info.numParams] = SCPI_CHOICE_LIST_END;
}

static const int MAX_LOAD_OPTIONS = 8;

static void getLoadOptionChoices(const LoadParam &param, scpi_choice_def_t choices[MAX_LOAD_OPTIONS + 1]) {
    int count = 0;
    for (; param.options[count] && count < MAX_LOAD_OPTIONS; count++) {
        choices[count] = { param.options[count], count };
    }
    choices[count] = SCPI_CHOICE_LIST_END;
}

static scpi_unit_t getLoadParamUnit(const LoadParam &param) {
    static const struct {
        const char *name;
        scpi_unit_t unit;
    } UNITS[] = {
        { "V", SCPI_UNIT_VOLT },
        { "A", SCPI_UNIT_AMPER },
        { "ohm", SCPI_UNIT_OHM },
        { "W", SCPI_UNIT_WATT },
        { "s", SCPI_UNIT_SECOND },
        { "Hz", SCPI_UNIT_HERTZ },
        { "F", SCPI_UNIT_FARAD },
        { "H", SCPI_UNIT_HENRY },
    };
    for (const auto &unit : UNITS) {
        if (strcmp(unit.name, param.baseUnit) == 0) {
            return unit.unit;
        }
    }
    return SCPI_UNIT_NONE;
}

static void resultLoadParam(scpi_t *context, const LoadParam &param, float value) {
    if (param.options) {
        scpi_choice_def_t choices[MAX_LOAD_OPTIONS + 1];
        getLoadOptionChoices(param, choices);
        resultChoiceName(context, choices, (int)value);
    } else {
        resultNumber(context, value);
    }
}

// the slot and the name of a parameter of its load
static bool getLoadParamParams(scpi_t *context, int &slotIndex, board::LoadState &state, int32_t &index) {
    if (!getSlotParam(context, slotIndex)) {
        return false;
    }
    board::getLoadState(slotIndex, state);
    scpi_choice_def_t choices[MAX_LOAD_PARAMS + 1];
    getLoadParamChoices(state.type, choices);
    return SCPI_ParamChoice(context, choices, &index, true);
}

// SIMUlator:SLOT:LOAD <slot>,<type>: the load starts from its initial state.
scpi_result_t scpi_cmd_simulatorSlotLoad(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    scpi_choice_def_t choices[NUM_LOAD_TYPES + 1];
    getLoadTypeChoices(choices);
    int32_t type;
    if (!SCPI_ParamChoice(context, choices, &type, true)) {
        return SCPI_RES_ERR;
    }

    board::setLoadType(slotIndex, type);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_simulatorSlotLoadQ(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    board::LoadState state;
    board::getLoadState(slotIndex, state);
    scpi_choice_def_t choices[NUM_LOAD_TYPES + 1];
    getLoadTypeChoices(choices);
    resultChoiceName(context, choices, state.type);
    return SCPI_RES_OK;
}

// all the load types
scpi_result_t scpi_cmd_simulatorSlotLoadCatalogQ(scpi_t *context) {
    scpi_choice_def_t choices[NUM_LOAD_TYPES + 1];
    getLoadTypeChoices(choices);
    for (int type = 0; type < NUM_LOAD_TYPES; type++) {
        resultChoiceName(context, choices, type);
    }
    return SCPI_RES_OK;
}

// SIMUlator:SLOT:LOAD:PARameter <slot>,<name>,<value>: a parameter of the
// load in the slot, in the base unit (F, s, A, ...) or with a suffix.
scpi_result_t scpi_cmd_simulatorSlotLoadParameter(scpi_t *context) {
    int slotIndex;
    board::LoadState state;
    int32_t index;
    if (!getLoadParamParams(context, slotIndex, state, index)) {
        return SCPI_RES_ERR;
    }

    const LoadParam &param = getLoadTypeInfo(state.type).params[index];
    float value;
    if (param.options) {
        scpi_choice_def_t choices[MAX_LOAD_OPTIONS + 1];
        getLoadOptionChoices(param, choices);
        int32_t option;
        if (!SCPI_ParamChoice(context, choices, &option, true)) {
            return SCPI_RES_ERR;
        }
        value = (float)option;
    } else {
        scpi_number_t number;
        if (!SCPI_ParamNumber(context, scpi_special_numbers_def, &number, true)) {
            return SCPI_RES_ERR;
        }
        if (!number.special) {
            if (number.unit != SCPI_UNIT_NONE && number.unit != getLoadParamUnit(param)) {
                SCPI_ErrorPush(context, SCPI_ERROR_INVALID_SUFFIX);
                return SCPI_RES_ERR;
            }
            value = (float)number.content.value;
        } else if (number.content.tag == SCPI_NUM_MIN) {
            value = param.min;
        } else if (number.content.tag == SCPI_NUM_MAX) {
            value = param.max;
        } else if (number.content.tag == SCPI_NUM_DEF) {
            value = param.def;
        } else if (number.content.tag == SCPI_NUM_INF) {
            value = INFINITY;
        } else {
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return SCPI_RES_ERR;
        }
    }

    if (!board::setLoadParam(slotIndex, state.type, index, value)) {
        SCPI_ErrorPush(context, SCPI_ERROR_DATA_OUT_OF_RANGE);
        return SCPI_RES_ERR;
    }
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_simulatorSlotLoadParameterQ(scpi_t *context) {
    int slotIndex;
    board::LoadState state;
    int32_t index;
    if (!getLoadParamParams(context, slotIndex, state, index)) {
        return SCPI_RES_ERR;
    }

    const LoadParam &param = getLoadTypeInfo(state.type).params[index];
    float value = state.params[index];
    int32_t spec;
    if (SCPI_ParamChoice(context, scpi_special_numbers_def, &spec, false)) {
        if (spec == SCPI_NUM_MIN) {
            value = param.min;
        } else if (spec == SCPI_NUM_MAX) {
            value = param.max;
        } else if (spec == SCPI_NUM_DEF) {
            value = param.def;
        } else {
            SCPI_ErrorPush(context, SCPI_ERROR_ILLEGAL_PARAMETER_VALUE);
            return SCPI_RES_ERR;
        }
    } else if (SCPI_ParamErrorOccurred(context)) {
        return SCPI_RES_ERR;
    }

    resultLoadParam(context, param, value);
    return SCPI_RES_OK;
}

// the names of the parameters of the load in the slot
scpi_result_t scpi_cmd_simulatorSlotLoadParameterCatalogQ(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    board::LoadState state;
    board::getLoadState(slotIndex, state);
    scpi_choice_def_t choices[MAX_LOAD_PARAMS + 1];
    getLoadParamChoices(state.type, choices);
    for (int i = 0; i < state.numParams; i++) {
        resultChoiceName(context, choices, i);
    }
    return SCPI_RES_OK;
}

// SIMUlator:SLOT:LOAD:STATe <slot>,<bool>: connects or disconnects the load
scpi_result_t scpi_cmd_simulatorSlotLoadState(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    bool isConnected;
    if (!SCPI_ParamBool(context, &isConnected, TRUE)) {
        return SCPI_RES_ERR;
    }

    board::setLoadConnected(slotIndex, isConnected);
    return SCPI_RES_OK;
}

scpi_result_t scpi_cmd_simulatorSlotLoadStateQ(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    board::LoadState state;
    board::getLoadState(slotIndex, state);
    SCPI_ResultBool(context, state.isConnected);
    return SCPI_RES_OK;
}

// SIMUlator:SLOT:LOAD:RESet <slot>: back to the initial state, e.g. a stopped
// motor. The parameters stay.
scpi_result_t scpi_cmd_simulatorSlotLoadReset(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    board::resetLoad(slotIndex);
    return SCPI_RES_OK;
}

// The voltage and the current of the load, then the values of its type, e.g.
// the speed of a motor.
scpi_result_t scpi_cmd_simulatorSlotLoadMeasureQ(scpi_t *context) {
    int slotIndex;
    if (!getSlotParam(context, slotIndex)) {
        return SCPI_RES_ERR;
    }

    board::LoadState state;
    board::getLoadState(slotIndex, state);
    resultNumber(context, state.voltage);
    resultNumber(context, state.current);
    for (int i = 0; i < state.numValues; i++) {
        const LoadValue &value = state.values[i];
        if (value.text) {
            SCPI_ResultMnemonic(context, value.text);
        } else {
            resultNumber(context, value.value);
        }
    }
    return SCPI_RES_OK;
}

} // namespace scpi
} // namespace eez

#else

// Studio writes the same command list for both builds (commands.h), so the
// CM5 build has the SIMUlator commands too: they answer as an unknown command.

namespace eez {
namespace scpi {

scpi_result_t scpi_cmd_simulatorTemperature(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorTemperatureQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorExit(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorEncoder(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorTouch(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorQuit(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorPin1(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorPin1Q(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorPin2(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorPin2Q(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorPin3(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorPin3Q(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorSlotModule(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorSlotModuleQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorSlotLedsQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorSlotLoad(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorSlotLoadQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorSlotLoadCatalogQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorSlotLoadParameter(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorSlotLoadParameterQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorSlotLoadParameterCatalogQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorSlotLoadState(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorSlotLoadStateQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorSlotLoadReset(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorSlotLoadMeasureQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorRelay(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorRelayQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorDibfault(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorDibfaultQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorBuzzerQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorAudioQ(scpi_t *context) {
    SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
    return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorUart(scpi_t *context) {
	SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
	return SCPI_RES_ERR;
}

scpi_result_t scpi_cmd_simulatorUartQ(scpi_t *context) {
	SCPI_ErrorPush(context, SCPI_ERROR_UNDEFINED_HEADER);
	return SCPI_RES_ERR;
}

} // namespace scpi
} // namespace eez

#endif
