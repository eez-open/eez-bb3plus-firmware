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

// The calibration pages. A module opens them with the action show_calibration, for the
// module in the selected slot:
//
//   calibration            all the calibrated values of the module and their state
//   calibration_saved      the saved calibration of a value
//   calibration_session    the same list while the module is calibrated: the password was
//                          entered, and the new points of the values are saved together,
//                          with one remark
//   calibration_value      the calibration of one value, step by step
//
// The module does the calibration itself, see module_calibration.h.

#include <eez/conf-internal.h>

#include <math.h>

#include <string>
#include <vector>

#include <eez/core/util.h>
#include <eez/gui/gui.h>

#include <bb3/firmware.h>
#include <bb3/datetime.h>
#include <bb3/hmi.h>
#include <bb3/persist_conf.h>

#include <bb3/calibration/calibration_chart.h>
#include <bb3/calibration/calibration_gui.h>
#include <bb3/calibration/module_calibration.h>
#include <bb3/coupling/coupling.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/document.h>
#include <bb3/gui/keypad.h>
#include <bb3/gui/page_stacks.h>
#include <bb3/gui/password.h>
#include <bb3/labels-and-colors/labels-and-colors.h>
#include <bb3/module/module-scpi-client.h>

namespace eez {
namespace gui {

using calibration::CalibratedValue;
using calibration::formatShort;
using calibration::NUM_POINTS;
using calibration::Point;
using calibration::SavedInfo;
using calibration::ValueInfo;
using calibration::ValueState;

static const uint32_t POLL_PERIOD_MS = 500;

static Value makeText(const std::string &text) {
    return Value::makeStringRef(text.c_str(), -1, 0x63d0a1f4);
}

static void getText(DataOperationEnum operation, Value &value, const std::string &text) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(text);
    }
}

// "0.1000 V", with the decimals of the resolution
static Value makeQuantity(float number, const ValueInfo &info) {
    if (isnan(number)) {
        return Value("-");
    }
    // without the sign of a small negative number: "-0.0000 V"
    float rounded = roundPrec(number, info.resolution);
    return getValueInUnit(Value(rounded == 0 ? 0.0f : rounded, info.unit), info.unit, info.resolution);
}

////////////////////////////////////////////////////////////////////////////////
// The calibrated values of the modules, read again when something changed

// the changes made by these pages
static uint32_t g_numChanges;

static uint32_t getNumChanges(int slotIndex) {
    // and the ones made over SCPI
    return g_numChanges + modules::getForwardedCommandCount(slotIndex);
}

struct ModuleValues {
    bool isRead = false;
    uint32_t numChanges;
    int err;
    std::vector<CalibratedValue> values;
};

static const ModuleValues &getModuleValues(int slotIndex) {
    static ModuleValues g_moduleValues[NUM_SLOTS];
    static const ModuleValues NO_VALUES = {};
    if (slotIndex < 0 || slotIndex >= NUM_SLOTS) {
        return NO_VALUES;
    }
    ModuleValues &moduleValues = g_moduleValues[slotIndex];
    uint32_t numChanges = getNumChanges(slotIndex);
    if (!moduleValues.isRead || moduleValues.numChanges != numChanges) {
        moduleValues.isRead = true;
        moduleValues.numChanges = numChanges;
        moduleValues.err = calibration::readValues(slotIndex, moduleValues.values);
    }
    return moduleValues;
}

static const std::vector<CalibratedValue> &getShownValues() {
    return getModuleValues(hmi::g_selectedSlotIndex).values;
}

static int countValues(const std::vector<CalibratedValue> &values, bool (*isCounted)(ValueState)) {
    int count = 0;
    for (const CalibratedValue &value : values) {
        count += isCounted(value.state) ? 1 : 0;
    }
    return count;
}

static int countNewValues(const std::vector<CalibratedValue> &values) {
    return countValues(values, [](ValueState state) { return state == calibration::VALUE_STATE_NEW_POINTS; });
}

// false: the names of the values are enough, the module has only one calibrated channel
static bool hasMoreChannels(const std::vector<CalibratedValue> &values) {
    return !values.empty() && values.front().channelAddress.channelIndex != values.back().channelAddress.channelIndex;
}

static std::string getChannelName(const CalibratedValue &value) {
    return labels_and_colors::getChannelLabelOrDefault(value.channelAddress);
}

static const char *getStateText(ValueState state) {
    return
        state == calibration::VALUE_STATE_CALIBRATED ? "Calibrated" :
        state == calibration::VALUE_STATE_NOT_USED ? "Not used" :
        state == calibration::VALUE_STATE_NEW_POINTS ? "New points" :
        "Not calibrated";
}

////////////////////////////////////////////////////////////////////////////////
// The calibration of the module: page calibration_session

class CalibrationSessionPage : public SetPage {
public:
    static void start();

    void pageAlloc() override;
    void pageClosed() override;
    // the module is calibrated only while the page is shown
    bool closeWhenHidden() override { return true; }

    // there is something to save
    int getDirty() override;
    void set() override;

    void tick();

    bool isCalibrating() { return m_isCalibrating; }

private:
    int m_slotIndex;
    // any calibrated channel, for the commands of the whole module
    ChannelAddress m_channelAddress;
    bool m_isCalibrating = false;
    uint32_t m_pollTime;
    // offered again the next time, it is about the instruments that are used
    std::string m_remark;

    static void onPasswordOk();
    static void onRemarkOk(char *remark);
};

static CalibrationSessionPage g_sessionPage;

void CalibrationSessionPage::start() {
    if (getShownValues().empty()) {
        return;
    }
    int err = coupling::checkCalibration(hmi::g_selectedSlotIndex);
    if (err) {
        scpiErrorMessage((int16_t)err);
        return;
    }
    checkPassword("Password: ", persist_conf::PASSWORD_TYPE_CALIBRATION, onPasswordOk);
}

void CalibrationSessionPage::onPasswordOk() {
    removePageFromStack(PAGE_ID_KEYPAD);

    const std::vector<CalibratedValue> &values = getShownValues();
    if (values.empty()) {
        return;
    }
    g_sessionPage.m_slotIndex = hmi::g_selectedSlotIndex;
    g_sessionPage.m_channelAddress = values.front().channelAddress;
    int err = calibration::setMode(g_sessionPage.m_channelAddress, true);
    if (err) {
        scpiErrorMessage((int16_t)err);
        return;
    }
    pushPage(PAGE_ID_CALIBRATION_SESSION);
}

void CalibrationSessionPage::pageAlloc() {
    m_isCalibrating = true;
    m_pollTime = millis();
}

void CalibrationSessionPage::pageClosed() {
    if (m_isCalibrating) {
        m_isCalibrating = false;
        calibration::setMode(m_channelAddress, false);
    }
    g_numChanges++;
}

int CalibrationSessionPage::getDirty() {
    return m_isCalibrating && countNewValues(getModuleValues(m_slotIndex).values) > 0;
}

void CalibrationSessionPage::set() {
    startTextKeypad("Remark: ", m_remark.c_str(), 0, calibration::REMARK_MAX_LENGTH, false, onRemarkOk, popPage);
}

void CalibrationSessionPage::onRemarkOk(char *remark) {
    g_sessionPage.m_remark = remark;
    popPage();
    if (!g_sessionPage.m_isCalibrating) {
        return;
    }

    int err = calibration::save(g_sessionPage.m_channelAddress, g_sessionPage.m_remark);
    g_numChanges++;
    if (err) {
        scpiErrorMessage((int16_t)err);
        return;
    }
    popPage();
    g_deviceAppContext.infoMessage("Calibration saved");
}

// The module can also end the calibration itself (*RST, CALibration OFF over SCPI): the
// page and the pages above it are closed.
void CalibrationSessionPage::tick() {
    if (!m_isCalibrating || millis() - m_pollTime < POLL_PERIOD_MS) {
        return;
    }
    m_pollTime = millis();

    bool isCalibrating;
    if (calibration::readMode(m_channelAddress, isCalibrating) != 0 || isCalibrating) {
        return;
    }

    m_isCalibrating = false;
    const PageStack &stack = g_deviceAppContext.getShownStack();
    int index = stack.findPage(PAGE_ID_CALIBRATION_SESSION);
    if (index != -1) {
        g_deviceAppContext.popPages(stack.getNumPages() - index);
    }
    g_deviceAppContext.errorMessage("The calibration of the module was ended");
}

////////////////////////////////////////////////////////////////////////////////
// The calibration of one value, step by step: page calibration_value

class CalibrationValuePage : public Page {
public:
    enum Step {
        STEP_CONNECT, // the output is safe
        STEP_FIRST_POINT,
        STEP_SECOND_POINT,
        STEP_CHECK, // the output is safe again
        NUM_STEPS
    };

    // of CalibrationSessionPage
    static void open(int listIndex);

    void pageClosed() override;
    // leaving the page now drops points
    int getDirty() override;

    void tick();

    Step getStep() { return m_step; }
    bool canGoToNextStep();
    void goToNextStep();
    void goToPreviousStep();
    // of the list, -1: this is the last one
    int getNextListIndex();
    void calibrateNextValue();

    const CalibratedValue &getValue() { return m_value; }
    const ValueInfo &getInfo() { return m_info; }
    const std::vector<Point> &getPoints() { return m_points; }

    float getSuggestedLevel(int pointIndex) { return m_suggestedLevels[pointIndex]; }

    // the point of the step
    float getSuggestedLevel() { return isPointStep() ? getSuggestedLevel(getPointIndex()) : NAN; }
    // of an input: what the meter shows, NAN until it is entered
    float getLevel() { return isPointStep() ? getPoint().level : NAN; }
    void enterLevel();
    // of an output: what the meter shows
    float getEnteredValue() { return isPointStep() ? getPoint().value : NAN; }
    void enterValue();
    // what an input measures now
    float getReading() { return m_reading; }
    // what the meter shows
    bool isMeterEntered() { return isPointStep() && !isnan(m_info.isInput ? getPoint().level : getPoint().value); }

    struct Note {
        std::string text;
        bool isWarning;
    };
    Note getNote();

private:
    int m_listIndex;
    CalibratedValue m_value;
    ValueInfo m_info;
    Step m_step;
    std::vector<Point> m_points; // NUM_POINTS
    float m_suggestedLevels[NUM_POINTS];
    // new points from before, lost when the first point is started
    bool m_hadNewPoints;

    // the output, or the input, at the level that is set now
    bool m_isPolled;
    uint32_t m_pollTime;
    float m_reading;
    calibration::OutputMode m_outputMode;

    void startPolling();
    void setLevel(float level);
    void startKeypad(const char *label, float value, float min, float max, void (*onOk)(float));
    bool load(int listIndex);
    bool isPointStep() { return m_step == STEP_FIRST_POINT || m_step == STEP_SECOND_POINT; }
    int getPointIndex() { return m_step - STEP_FIRST_POINT; }
    Point &getPoint() { return m_points[getPointIndex()]; }
    float getValueNow() { return m_info.isInput ? m_reading : getPoint().value; }
    bool isDifferentFromFirstPoint();
    bool isModeRight() { return m_isPolled && (m_info.outputMode == calibration::OUTPUT_MODE_ANY || m_outputMode == m_info.outputMode); }
    bool showError(int err);
    bool startPoint(int pointIndex);
    void finishPoint();
    void dropPoints();
    void poll();

    static void onLevelEntered(float level);
    static void onValueEntered(float value);
};

static CalibrationValuePage g_valuePage;

// The user applies a level like 1 V, not the 1.0023 V of the saved calibration.
static float roundAppliedLevel(float level, const ValueInfo &info) {
    if (level == 0) {
        return 0;
    }
    // two digits
    float precision = powf(10, floorf(log10f(fabsf(level))) - 1);
    return clamp(roundPrec(level, precision), info.min, info.max);
}

// of the keypad for what the meter shows
static const char *getMeterLabel(const ValueInfo &info) {
    return info.unit == UNIT_AMPER ? "Ammeter" : "Voltmeter";
}

bool CalibrationValuePage::showError(int err) {
    if (err) {
        scpiErrorMessage((int16_t)err);
    }
    return err != 0;
}

bool CalibrationValuePage::load(int listIndex) {
    const std::vector<CalibratedValue> &values = getShownValues();
    if (listIndex < 0 || listIndex >= (int)values.size()) {
        return false;
    }

    CalibratedValue value = values[listIndex];
    ValueInfo info;
    std::vector<Point> points;
    if (showError(calibration::readInfo(value, info)) || showError(calibration::readPoints(value, points)) || points.size() != NUM_POINTS) {
        return false;
    }

    m_listIndex = listIndex;
    m_value = value;
    m_info = info;
    m_points = points;
    for (int i = 0; i < NUM_POINTS; i++) {
        float level = m_points[i].level;
        m_suggestedLevels[i] = m_info.isInput ? roundAppliedLevel(level, m_info) : level;
        m_points[i].value = NAN;
    }
    m_hadNewPoints = value.state == calibration::VALUE_STATE_NEW_POINTS;
    m_step = STEP_CONNECT;
    return true;
}

void CalibrationValuePage::open(int listIndex) {
    if (g_valuePage.load(listIndex)) {
        pushPage(PAGE_ID_CALIBRATION_VALUE);
    }
}

void CalibrationValuePage::pageClosed() {
    if (g_sessionPage.isCalibrating() && isPointStep()) {
        dropPoints();
    }
    m_step = STEP_CONNECT;
}

int CalibrationValuePage::getDirty() {
    return isPointStep() && (m_step == STEP_SECOND_POINT || m_hadNewPoints || isMeterEntered());
}

// The calibration of the value ends without its points.
void CalibrationValuePage::dropPoints() {
    calibration::dropPoints(m_value);
    calibration::deselect(m_value);
    for (Point &point : m_points) {
        point.value = NAN;
    }
    m_hadNewPoints = false;
    g_numChanges++;
}

bool CalibrationValuePage::startPoint(int pointIndex) {
    Point &point = m_points[pointIndex];
    if (m_info.isInput) {
        // each time the user has to apply the level and enter what the meter shows
        point = Point();
    }
    if (showError(calibration::setLevel(m_value, pointIndex, m_info.isInput ? m_suggestedLevels[pointIndex] : point.level))) {
        return false;
    }
    m_step = (Step)(STEP_FIRST_POINT + pointIndex);
    startPolling();
    return true;
}

void CalibrationValuePage::finishPoint() {
    if (showError(m_info.isInput ? calibration::measure(m_value) : calibration::setMeasuredValue(m_value, getPoint().value))) {
        return;
    }
    if (m_step == STEP_FIRST_POINT) {
        getPoint().value = getValueNow();
        startPoint(1);
        return;
    }

    calibration::deselect(m_value);
    g_numChanges++;
    // with the values an input has measured
    std::vector<Point> points;
    if (!showError(calibration::readPoints(m_value, points)) && points.size() == NUM_POINTS) {
        m_points = points;
    }
    m_hadNewPoints = true;
    m_step = STEP_CHECK;
}

// The value has to change with the level, at least half as much: otherwise nothing was
// changed on the terminals, or the meter is not connected right.
bool CalibrationValuePage::isDifferentFromFirstPoint() {
    float levelChange = m_points[1].level - m_points[0].level;
    float valueChange = getValueNow() - m_points[0].value;
    return levelChange != 0 && valueChange / levelChange >= 0.5f;
}

bool CalibrationValuePage::canGoToNextStep() {
    if (m_step == STEP_CONNECT) {
        return true;
    }
    if (!isMeterEntered() || isnan(getValueNow()) || !isModeRight()) {
        return false;
    }
    return m_step == STEP_FIRST_POINT || isDifferentFromFirstPoint();
}

void CalibrationValuePage::goToNextStep() {
    if (!canGoToNextStep()) {
        return;
    }
    if (m_step != STEP_CONNECT) {
        finishPoint();
    } else if (!showError(calibration::select(m_value)) && !startPoint(0)) {
        calibration::deselect(m_value);
    }
}

void CalibrationValuePage::goToPreviousStep() {
    if (m_step == STEP_FIRST_POINT) {
        dropPoints();
        m_step = STEP_CONNECT;
    } else if (m_step == STEP_SECOND_POINT) {
        startPoint(0);
    } else if (m_step == STEP_CHECK && !showError(calibration::select(m_value)) && !startPoint(1)) {
        calibration::deselect(m_value);
    }
}

int CalibrationValuePage::getNextListIndex() {
    return m_listIndex + 1 < (int)getShownValues().size() ? m_listIndex + 1 : -1;
}

void CalibrationValuePage::calibrateNextValue() {
    if (m_step == STEP_CHECK) {
        load(getNextListIndex());
    }
}

void CalibrationValuePage::startKeypad(const char *label, float value, float min, float max, void (*onOk)(float)) {
    NumericKeypadOptions options;
    options.min = roundPrec(min, m_info.resolution);
    options.max = roundPrec(max, m_info.resolution);
    options.editValueUnit = m_info.unit;
    options.encoderPrecision = m_info.resolution;
    options.flags.dotButtonEnabled = true;
    auto keypad = startNumericKeypad(label, makeQuantity(value, m_info), options, onOk, nullptr, popPage);
    // the number is typed in the unit that is shown on the page, not in mV for 0.3 V
    keypad->m_options.editValueUnit = m_info.unit;
}

void CalibrationValuePage::enterLevel() {
    if (isPointStep()) {
        const char *label = m_info.isInput ? getMeterLabel(m_info) : m_info.unit == UNIT_AMPER ? "Set current" : "Set voltage";
        float level = isnan(getPoint().level) ? getSuggestedLevel() : getPoint().level;
        startKeypad(label, level, m_info.min, m_info.max, onLevelEntered);
    }
}

void CalibrationValuePage::onLevelEntered(float level) {
    popPage();
    g_valuePage.setLevel(level);
}

void CalibrationValuePage::setLevel(float level) {
    if (!isPointStep() || showError(calibration::setLevel(m_value, getPointIndex(), level))) {
        return;
    }
    getPoint().level = level;
    getPoint().value = NAN;
    startPolling();
}

void CalibrationValuePage::enterValue() {
    if (isPointStep() && !m_info.isInput) {
        // an output that is not calibrated can be a bit outside of its range
        float tolerance = (m_info.max - m_info.min) * 0.1f;
        float value = isnan(getPoint().value) ? getPoint().level : getPoint().value;
        startKeypad(getMeterLabel(m_info), value, m_info.min - tolerance, m_info.max + tolerance, onValueEntered);
    }
}

void CalibrationValuePage::onValueEntered(float value) {
    popPage();
    if (g_valuePage.isPointStep()) {
        g_valuePage.getPoint().value = value;
    }
}

// the first time after a while: the output needs some time to settle
void CalibrationValuePage::startPolling() {
    m_isPolled = false;
    m_pollTime = millis();
    m_reading = NAN;
}

void CalibrationValuePage::poll() {
    m_isPolled = true;
    m_pollTime = millis();
    m_reading = m_info.isInput ? calibration::readMeasuredValue(m_value) : NAN;
    if (m_info.outputMode != calibration::OUTPUT_MODE_ANY) {
        m_outputMode = calibration::readOutputMode(m_value);
    }
}

void CalibrationValuePage::tick() {
    if (!isPointStep() || millis() - m_pollTime < POLL_PERIOD_MS) {
        return;
    }

    bool isSelected;
    if (calibration::readIsSelected(m_value, isSelected) == 0 && !isSelected) {
        // a protection, OUTPut OFF
        dropPoints();
        m_step = STEP_CONNECT;
        g_deviceAppContext.errorMessage("The output was turned off. Check the connection and calibrate again.");
        return;
    }

    poll();
}

CalibrationValuePage::Note CalibrationValuePage::getNote() {
    if (m_step == STEP_CHECK) {
        return { "The points are not saved yet. Press Done and save them, or calibrate more values first.", false };
    }
    if (!isPointStep() || !m_isPolled) {
        return { "", false };
    }

    if (!isModeRight()) {
        std::string mode =
            m_outputMode == calibration::OUTPUT_MODE_CV ? "The output is in CV mode" :
            m_outputMode == calibration::OUTPUT_MODE_CC ? "The output is in CC mode" :
            "The output is not in regulation";
        return {
            m_info.outputMode == calibration::OUTPUT_MODE_CC ?
                mode + ", the current is calibrated in CC mode. Connect the ammeter directly to the output terminals." :
                mode + ", the voltage is calibrated in CV mode. Disconnect the load, only the voltmeter stays.",
            true
        };
    }

    float range = m_info.max - m_info.min;
    float distance = fabsf(m_points[0].level - m_points[1].level);
    if (m_step == STEP_SECOND_POINT && distance == 0) {
        return { "The second point has to be different from the first one.", true };
    }

    float value = getValueNow();
    if (m_info.isInput && isnan(value)) {
        return { "The input has no reading.", true };
    }
    if (m_step == STEP_SECOND_POINT && isMeterEntered() && !isDifferentFromFirstPoint()) {
        return {
            m_info.isInput ?
                "The reading is almost the same as at the first point. Apply the value of this point." :
                "The entered value is almost the same as at the first point. Check the meter.",
            true
        };
    }
    if (isMeterEntered() && fabsf(value - getPoint().level) > range * 0.05f) {
        return {
            m_info.isInput ?
                "The reading is far from the applied value. Check the connection and the value." :
                "The entered value is far from the set one. Check the connection and the meter.",
            true
        };
    }
    if (m_step == STEP_SECOND_POINT && distance < range * 0.2f) {
        return { "The points are close to each other, the calibration is better with points far apart.", true };
    }

    return {
        m_info.outputMode == calibration::OUTPUT_MODE_CC ? "The output is in CC mode, as needed." :
        m_info.outputMode == calibration::OUTPUT_MODE_CV ? "The output is in CV mode, as needed." :
        "",
        false
    };
}

////////////////////////////////////////////////////////////////////////////////
// The saved calibration of a value: page calibration_saved. The page can be open in the
// settings of several slots.

struct SavedCalibration {
    int listIndex;
    bool isRead = false;
    uint32_t numChanges;
    ValueInfo info;
    std::vector<Point> points;
    SavedInfo savedInfo;
};

static SavedCalibration g_savedCalibrations[NUM_SLOTS];

// nullptr: no such value
static const CalibratedValue *getSavedValue() {
    const std::vector<CalibratedValue> &values = getShownValues();
    if (values.empty()) {
        return nullptr;
    }
    int listIndex = g_savedCalibrations[hmi::g_selectedSlotIndex].listIndex;
    return listIndex < (int)values.size() ? &values[listIndex] : nullptr;
}

static const SavedCalibration &getSavedCalibration() {
    static const SavedCalibration NO_CALIBRATION = {};
    const CalibratedValue *value = getSavedValue();
    if (!value) {
        return NO_CALIBRATION;
    }
    SavedCalibration &saved = g_savedCalibrations[hmi::g_selectedSlotIndex];
    uint32_t numChanges = getNumChanges(hmi::g_selectedSlotIndex);
    if (!saved.isRead || saved.numChanges != numChanges) {
        saved.isRead = true;
        saved.numChanges = numChanges;
        calibration::readInfo(*value, saved.info);
        calibration::readPoints(*value, saved.points);
        calibration::readSavedInfo(*value, saved.savedInfo);
    }
    return saved;
}

static void openSavedCalibration(int listIndex) {
    SavedCalibration &saved = g_savedCalibrations[hmi::g_selectedSlotIndex];
    saved.listIndex = listIndex;
    saved.isRead = false;
    pushPage(PAGE_ID_CALIBRATION_SAVED);
}

////////////////////////////////////////////////////////////////////////////////

Page *getCalibrationPage(int pageId) {
    if (pageId == PAGE_ID_CALIBRATION_SESSION) {
        return &g_sessionPage;
    }
    if (pageId == PAGE_ID_CALIBRATION_VALUE) {
        return &g_valuePage;
    }
    return nullptr;
}

static bool isValuePageOpen() {
    return getPage(PAGE_ID_CALIBRATION_VALUE) != nullptr;
}

void tickCalibration() {
    g_sessionPage.tick();
    if (g_sessionPage.isCalibrating() && isValuePageOpen()) {
        g_valuePage.tick();
    }
}

////////////////////////////////////////////////////////////////////////////////
// The list of the values

void data_calibration_values(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT || operation == DATA_OPERATION_GET) {
        value = (int)getShownValues().size();
    }
}

void data_calibration_message(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = getModuleValues(hmi::g_selectedSlotIndex).err == 0 ?
            "The module has nothing to calibrate" :
            "The calibration of the module can't be read";
    }
}

void data_calibration_summary(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const std::vector<CalibratedValue> &values = getShownValues();
    int numCalibrated = countValues(values, [](ValueState state) {
        return state == calibration::VALUE_STATE_CALIBRATED || state == calibration::VALUE_STATE_NOT_USED;
    });
    getText(operation, value, std::to_string(numCalibrated) + " of " + std::to_string(values.size()) + " calibrated");
}

void data_calibration_num_new(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = countNewValues(getShownValues());
    }
}

static const CalibratedValue *getListedValue(const WidgetCursor &widgetCursor) {
    const std::vector<CalibratedValue> &values = getShownValues();
    int i = widgetCursor.cursor;
    return i >= 0 && i < (int)values.size() ? &values[i] : nullptr;
}

// the name of the channel, or of the value in a module with one channel
void data_calibration_item_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const CalibratedValue *item = getListedValue(widgetCursor);
    if (item) {
        getText(operation, value, hasMoreChannels(getShownValues()) ? getChannelName(*item) : item->name);
    }
}

void data_calibration_item_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const CalibratedValue *item = getListedValue(widgetCursor);
    if (item) {
        getText(operation, value, hasMoreChannels(getShownValues()) ? item->name : "");
    }
}

void data_calibration_item_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const CalibratedValue *item = getListedValue(widgetCursor);
    if (operation == DATA_OPERATION_GET && item) {
        value = (int)item->state;
    }
}

void data_calibration_item_state_text(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const CalibratedValue *item = getListedValue(widgetCursor);
    if (operation == DATA_OPERATION_GET && item) {
        value = getStateText(item->state);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The steps of the calibration of a value

// "the output": the module has only one
static std::string getTerminals(const CalibratedValue &value) {
    return hasMoreChannels(getShownValues()) ? getChannelName(value) : "the output";
}

static const char *getMeter(const ValueInfo &info) {
    return info.unit == UNIT_AMPER ? "ammeter" : "voltmeter";
}

static const char *getQuantity(const ValueInfo &info) {
    return info.unit == UNIT_AMPER ? "current" : "voltage";
}

void data_calibration_channel(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const CalibratedValue *calibratedValue = isValuePageOpen() ? &g_valuePage.getValue() : getSavedValue();
    if (calibratedValue) {
        getText(operation, value, hasMoreChannels(getShownValues()) ? getChannelName(*calibratedValue) : calibratedValue->name);
    }
}

void data_calibration_value_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const CalibratedValue *calibratedValue = isValuePageOpen() ? &g_valuePage.getValue() : getSavedValue();
    if (calibratedValue) {
        getText(operation, value, calibratedValue->name);
    }
}

void data_calibration_step(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = (int)g_valuePage.getStep();
    }
}

void data_calibration_step_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const ValueInfo &info = g_valuePage.getInfo();
    auto step = g_valuePage.getStep();
    getText(operation, value,
        step == CalibrationValuePage::STEP_FIRST_POINT ? "First point" :
        step == CalibrationValuePage::STEP_SECOND_POINT ? "Second point" :
        step == CalibrationValuePage::STEP_CHECK ? "Check the points" :
        std::string("Connect the ") + (info.isInput ? "source and the " : "") + getMeter(info)
    );
}

void data_calibration_connect_text(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (g_valuePage.getStep() != CalibrationValuePage::STEP_CONNECT) {
        return;
    }
    const ValueInfo &info = g_valuePage.getInfo();
    std::string terminals = getTerminals(g_valuePage.getValue());
    std::string meter = getMeter(info);
    std::string levels = formatShort(g_valuePage.getSuggestedLevel(0), info) + " and " + formatShort(g_valuePage.getSuggestedLevel(1), info);

    std::string text = "1. Let the module and the " + meter + " warm up.\n2. Disconnect everything from " + terminals + ".\n3. ";
    if (info.isInput) {
        text += info.unit == UNIT_AMPER ?
            "Connect an adjustable current source to " + terminals + ", with an ammeter in series." :
            "Connect an adjustable voltage source to " + terminals + ", with a voltmeter in parallel.";
        text += "\n\nYou need " + levels + ".";
    } else {
        text += "Connect the " + meter + " directly to " + terminals + ", without a load.";
        text += "\n\nThe output is set after you press Next, to " + levels + ".";
    }
    text += " Use " + std::string(info.unit == UNIT_AMPER ? "an " : "a ") + meter + " as precise as possible, the calibration can't be better than the " + meter + ".";
    getText(operation, value, text);
}

void data_calibration_level_instruction(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const ValueInfo &info = g_valuePage.getInfo();
    std::string text;
    if (info.isInput) {
        float level = g_valuePage.getSuggestedLevel();
        std::string levelText = formatShort(level, info);
        std::string enterText = "enter here exactly what the " + std::string(getMeter(info)) + " shows.";
        text =
            level != 0 ? "Apply " + levelText + " and " + enterText :
            info.unit == UNIT_AMPER ? "Disconnect the source, or apply " + levelText + ", and " + enterText :
            "Short the input, or apply " + levelText + ", and " + enterText;
    } else {
        text = "The output is set to this " + std::string(getQuantity(info)) + ". Tap it if you need another one.";
    }
    getText(operation, value, text);
}

void data_calibration_value_instruction(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const ValueInfo &info = g_valuePage.getInfo();
    getText(operation, value, info.isInput ?
        "This is what the module measures. When it is steady, press Next." :
        "Wait until the " + std::string(getMeter(info)) + " is steady, then enter here what it shows."
    );
}

static Value makeEnteredQuantity(float number) {
    return isnan(number) ? Value("Enter") : makeQuantity(number, g_valuePage.getInfo());
}

void data_calibration_level(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeEnteredQuantity(g_valuePage.getLevel());
    }
}

void data_calibration_is_input(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = isValuePageOpen() ? g_valuePage.getInfo().isInput : getSavedCalibration().info.isInput;
    }
}

void data_calibration_entered_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeEnteredQuantity(g_valuePage.getEnteredValue());
    }
}

void data_calibration_is_value_entered(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_valuePage.isMeterEntered();
    }
}

void data_calibration_reading(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeQuantity(g_valuePage.getReading(), g_valuePage.getInfo());
    }
}

void data_calibration_note(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    getText(operation, value, g_valuePage.getNote().text);
}

void data_calibration_note_is_warning(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_valuePage.getNote().isWarning;
    }
}

void data_calibration_can_go_next(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_valuePage.canGoToNextStep();
    }
}

// the button of the value after this one in the list, "": there is none
void data_calibration_next_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const std::vector<CalibratedValue> &values = getShownValues();
    int listIndex = isValuePageOpen() ? g_valuePage.getNextListIndex() : -1;
    std::string text;
    if (listIndex != -1) {
        const CalibratedValue &next = values[listIndex];
        bool isSameChannel = next.channelAddress.channelIndex == g_valuePage.getValue().channelAddress.channelIndex;
        text = "Next: " + (isSameChannel ? next.name : getChannelName(next));
    }
    getText(operation, value, text);
}

////////////////////////////////////////////////////////////////////////////////
// The points: of the value that is calibrated or of the saved calibration

static const std::vector<Point> &getShownPoints() {
    return isValuePageOpen() ? g_valuePage.getPoints() : getSavedCalibration().points;
}

static const ValueInfo &getShownInfo() {
    return isValuePageOpen() ? g_valuePage.getInfo() : getSavedCalibration().info;
}

void data_calibration_points(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_COUNT || operation == DATA_OPERATION_GET) {
        value = (int)getShownPoints().size();
    }
}

static Point getListedPoint(const WidgetCursor &widgetCursor) {
    const std::vector<Point> &points = getShownPoints();
    int i = widgetCursor.cursor;
    return i >= 0 && i < (int)points.size() ? points[i] : Point();
}

void data_calibration_point_level(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeQuantity(getListedPoint(widgetCursor).level, getShownInfo());
    }
}

void data_calibration_point_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeQuantity(getListedPoint(widgetCursor).value, getShownInfo());
    }
}

void data_calibration_point_difference(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        Point point = getListedPoint(widgetCursor);
        value = makeQuantity(point.value - point.level, getShownInfo());
    }
}

static void drawCalibrationChart(const WidgetCursor &widgetCursor) {
    calibration::drawChart(widgetCursor, getShownInfo(), getShownPoints());
}

void data_calibration_chart(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((void *)drawCalibrationChart, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_GET_CANVAS_REFRESH_STATE) {
        value = g_numChanges;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The saved calibration

void data_calibration_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const CalibratedValue *savedValue = getSavedValue();
    if (operation == DATA_OPERATION_GET && savedValue) {
        value = (int)savedValue->state;
    }
}

void data_calibration_state_text(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const CalibratedValue *savedValue = getSavedValue();
    if (operation == DATA_OPERATION_GET && savedValue) {
        value = getStateText(savedValue->state);
    }
}

void data_calibration_date(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    uint32_t date = getSavedCalibration().savedInfo.date;
    char text[32] = "-";
    if (date != 0) {
        int format = persist_conf::devConf.dateTimeFormat;
        bool isDayFirst = format == datetime::FORMAT_DMY_24 || format == datetime::FORMAT_DMY_12;
        datetime::formatDate(date, isDayFirst, text, sizeof(text));
    }
    getText(operation, value, text);
}

void data_calibration_remark(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const std::string &remark = getSavedCalibration().savedInfo.remark;
    getText(operation, value, remark.empty() ? "-" : remark);
}

void data_calibration_use_label(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const CalibratedValue *savedValue = getSavedValue();
    if (savedValue) {
        getText(operation, value, "Use the calibration" + (hasMoreChannels(getShownValues()) ? " of " + getChannelName(*savedValue) : ""));
    }
}

void data_calibration_is_used(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const CalibratedValue *savedValue = getSavedValue();
    if (operation == DATA_OPERATION_GET) {
        value = getSavedCalibration().savedInfo.isUsed;
    } else if (operation == DATA_OPERATION_SET && savedValue) {
        int err = coupling::checkCalibration(savedValue->channelAddress.slotIndex);
        if (!err) {
            err = calibration::setUsed(savedValue->channelAddress, value.getInt() != 0);
        }
        if (err) {
            scpiErrorMessage((int16_t)err);
        }
        g_numChanges++;
    }
}

////////////////////////////////////////////////////////////////////////////////

void action_show_calibration() {
    g_numChanges++;
    pushPage(PAGE_ID_CALIBRATION);
}

void action_calibration_start() {
    CalibrationSessionPage::start();
}

void action_calibration_show_saved() {
    openSavedCalibration(getFoundWidgetAtDown().cursor);
}

void action_calibration_calibrate_value() {
    CalibrationValuePage::open(getFoundWidgetAtDown().cursor);
}

void action_calibration_next_step() {
    g_valuePage.goToNextStep();
}

void action_calibration_previous_step() {
    g_valuePage.goToPreviousStep();
}

void action_calibration_enter_level() {
    g_valuePage.enterLevel();
}

void action_calibration_enter_value() {
    g_valuePage.enterValue();
}

void action_calibration_next_value() {
    g_valuePage.calibrateNextValue();
}

} // namespace gui
} // namespace eez
