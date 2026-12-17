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

// Channel calibration pages: ch_settings_calibration (the state of the
// calibration), ch_settings_calibration_edit (the calibration procedure) and
// ch_settings_calibration_view (the saved points). A module opens them with
// the show_ch_settings_cal action for the channel it set in
// calibration_channel (a channel of the selected slot).
//
// The calibration itself is done by the module: the points, the output levels
// and the measurements, the checks and the storage. The pages drive it with
// the CALibration:VALue and CALibration:POINt commands of the module (see
// "Calibration" in docs/module_protocol.md) and
// keep a copy of the points for the display and the chart. The pages are the
// BB3 ChSettingsCalibrationEditPage and ChSettingsCalibrationViewPage
// (modular-psu-firmware psu/gui/channel_calibration.cpp) with the module
// instead of the calibration editor.

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include <eez/conf-internal.h>

#include <eez/core/util.h>
#include <eez/gui/gui.h>
#include <eez/gui/draw.h>
#include <eez/gui/geometry.h>

#include <bb3/firmware.h>
#include <bb3/datetime.h>
#include <bb3/hmi.h>
#include <bb3/persist_conf.h>
#include <bb3/power_channels.h>
#include <bb3/coupling/coupling.h>

#include <bb3/module/module-scpi-client.h>

#include <bb3/gui/app_context.h>
#include <bb3/gui/data.h>
#include <bb3/gui/edit_mode.h>
#include <bb3/gui/keypad.h>
#include <bb3/gui/password.h>

#include <bb3/gui/document.h>
#include <bb3/gui/icon_fonts.h>

#include <bb3/calibration/channel_calibration.h>

using namespace eez::gui;

namespace eez {
namespace gui {

////////////////////////////////////////////////////////////////////////////////
// The calibrated channel and its values

// module channel index of the selected slot, set by the module
// (calibration_channel) before show_ch_settings_cal
static int g_calibrationChannel;

// incremented when the saved calibration of the channel changes (saved,
// enabled or disabled), the state page reads it again
static uint32_t g_storageVersion = 1;

static const int MAX_VALUE_TYPES = 8;
static const int CALIBRATION_REMARK_MAX_LENGTH = 32;

// CALibration:VALue:INFO?: the number of items in the response, the source
// (CAL_SOURCE_MODULE: the module measures the value, 0: the user enters it)
// and the channel mode needed to calibrate the value
static const size_t CAL_VALUE_INFO_ITEMS = 7;
static const int CAL_SOURCE_MODULE = 1;
static const int CAL_MODE_ANY = 0;
static const int CAL_MODE_CV = 1;
static const int CAL_MODE_CC = 2;

// glyphs: the warning sign before the channel mode (Oswald17 text) and the
// zoom sign before the zoom factor (Oswald14 text), both from the icon fonts
#define GLYPH_WARNING FONT_TAG_ICONS_MISC_MEDIUM "\u0081" FONT_TAG_END
#define GLYPH_ZOOM FONT_TAG_ICONS_MISC_SMALL "\u00b8" FONT_TAG_END

static ChannelAddress getCalibrationChannelAddress() {
    return ChannelAddress(hmi::g_selectedSlotIndex, g_calibrationChannel);
}

static modules::ScpiClient calibrationScpi() {
    return modules::ScpiClient(getCalibrationChannelAddress());
}

static bool isPowerChannel() {
    return power_channels::getPowerChannelIndex(getCalibrationChannelAddress()) != -1;
}

static void showScpiError(int err) {
    scpiErrorMessage((int16_t)err);
}

struct CalibrationPoint {
    float level; // the value set (the output, or the input applied)
    float value; // the value measured, NAN if not set yet
};

// CALibration:VALue:INFO?
struct CalibrationValueInfo {
    Unit unit = UNIT_VOLT;
    float min = 0;
    float max = 1;
    float resolution = 1E-4f;
    int maxPoints = 2;
    // the module measures the value (CALibration:POINt:MEASure?), the user
    // enters it otherwise
    bool moduleMeasures = false;
    // channel mode needed to calibrate the value: CAL_MODE_ANY, CAL_MODE_CV or
    // CAL_MODE_CC
    int mode = CAL_MODE_ANY;
};

// no names on error (e.g. the range of the analog input is not set)
static bool readValueNames(std::vector<std::string> &names) {
    names.clear();
    modules::ScpiResult result;
    if (calibrationScpi().query("CAL:VAL:CAT?", result)) {
        return false;
    }
    for (size_t i = 0; i < result.count() && (int)names.size() < MAX_VALUE_TYPES; i++) {
        names.push_back(result.items[i].text);
    }
    return true;
}

// the defaults on error
static bool readValueInfo(int valueType, CalibrationValueInfo &info) {
    info = CalibrationValueInfo();
    modules::ScpiResult result;
    if (calibrationScpi().query("CAL:VAL:INFO?", { valueType }, result) || result.count() < CAL_VALUE_INFO_ITEMS) {
        return false;
    }
    std::string unit;
    result.getText(0, unit);
    info.unit = unit == "A" ? UNIT_AMPER : UNIT_VOLT;
    result.getNumber(1, info.min);
    result.getNumber(2, info.max);
    result.getNumber(3, info.resolution);
    result.getInt(4, info.maxPoints);
    int source = 0;
    result.getInt(5, source);
    info.moduleMeasures = source == CAL_SOURCE_MODULE;
    result.getInt(6, info.mode);
    if (info.maxPoints < 2) {
        info.maxPoints = 2;
    }
    return true;
}

// the points sorted by the level
static bool readPoints(int valueType, std::vector<CalibrationPoint> &points) {
    modules::ScpiResult result;
    if (calibrationScpi().query("CAL:POIN:CAT?", { valueType }, result)) {
        return false;
    }
    points.clear();
    for (size_t i = 0; i + 1 < result.count(); i += 2) {
        CalibrationPoint point;
        if (!result.getNumber(i, point.level)) {
            break;
        }
        if (!result.getNumber(i + 1, point.value)) {
            point.value = NAN;
        }
        points.push_back(point);
    }
    std::sort(points.begin(), points.end(), [](const CalibrationPoint &a, const CalibrationPoint &b) {
        return a.level < b.level;
    });
    return true;
}

// The value the module would measure at the level with the points (BB3
// remapDacValue), the level itself with less than two points.
static float remapLevel(const std::vector<CalibrationPoint> &points, float resolution, float level) {
    if (points.size() < 2) {
        return level;
    }

    size_t i;
    for (i = 1; i < points.size() - 1 && level > points[i].level; i++) {
    }

    float value = remap(level, points[i - 1].level, points[i - 1].value, points[i].level, points[i].value);
    return roundPrec(value, resolution);
}

////////////////////////////////////////////////////////////////////////////////
// The common part of the calibration procedure page and the saved points
// page: the calibration values of the channel, the points of the selected
// value, the point navigation and the chart

class CalibrationPointsPage : public SetPage {
public:
    void pageAlloc() override;

    uint32_t getChartVersion() { return m_chartVersion; }
    int getChartZoom() { return m_chartZoom; }
    void zoomChart();

    const std::vector<std::string> &getValueNames() { return m_valueNames; }
    bool isCalibrationValueTypeSelectable() { return m_valueNames.size() > 1; }
    int getCalibrationValueType() { return m_valueType; }
    const char *getCalibrationValueTypeName();
    virtual void setCalibrationValueType(int type) = 0;

    const CalibrationValueInfo &getInfo() { return m_info; }
    const std::vector<CalibrationPoint> &getPoints() { return m_points; }
    int getNumPoints() { return (int)m_points.size(); }

    // the level shown in the chart, NAN if none
    virtual float getLevel() = 0;

    virtual bool canMoveToPreviousPoint() = 0;
    virtual void moveToPreviousPoint() = 0;
    virtual bool canMoveToNextPoint() = 0;
    virtual void moveToNextPoint() = 0;
    // index of the current point, -1 if there is none
    virtual int getCurrentPointIndex() = 0;

protected:
    static const int MAX_CHART_ZOOM = 64;

    std::vector<std::string> m_valueNames;
    int m_valueType;
    CalibrationValueInfo m_info;
    std::vector<CalibrationPoint> m_points;

    uint32_t m_chartVersion;
    uint16_t m_chartZoom;
};

// the chart is not zoomed and the first value is selected
void CalibrationPointsPage::pageAlloc() {
    m_chartVersion = 0;
    m_chartZoom = 1;
    readValueNames(m_valueNames);
    setCalibrationValueType(0);
}

void CalibrationPointsPage::zoomChart() {
    m_chartZoom *= 2;
    if (m_chartZoom > MAX_CHART_ZOOM) {
        m_chartZoom = 1;
    }

    m_chartVersion++;
}

const char *CalibrationPointsPage::getCalibrationValueTypeName() {
    return m_valueType < (int)m_valueNames.size() ? m_valueNames[m_valueType].c_str() : "";
}

////////////////////////////////////////////////////////////////////////////////
// The calibration procedure (BB3 ChSettingsCalibrationEditPage)

class ChSettingsCalibrationEditPage : public CalibrationPointsPage {
public:
    static void start();

    void pageAlloc() override;
    void pageClosed() override;
    void pageFree() override;
    // the module calibrates only while the page is shown
    bool closeWhenHidden() override { return true; }

    int getDirty() override;
    void set() override;

    void setCalibrationValueType(int type) override;

    // the level (the set value)
    float getLevel() override { return m_level; }
    void setLevel(float level);

    // the value measured (entered, or measured by the module) at the level
    float getMeasuredValue() { return m_measuredValue; }
    void setMeasuredValue(float value);
    // measured by the module now, NAN if the module doesn't measure the value
    float getLiveMeasuredValue();
    // "" or the channel mode needed to calibrate the value (with the warning
    // sign) when the channel is not in it
    const char *getModeWarning();

    bool canEditSetValue();
    bool canMoveToPreviousPoint() override;
    void moveToPreviousPoint() override;
    bool canMoveToNextPoint() override;
    void moveToNextPoint() override;
    bool canSavePoint();
    void savePoint();
    bool canDeletePoint();
    void deletePoint();
    // index of the point at the level, -1 if there is none
    int getCurrentPointIndex() override;

private:
    static const uint32_t POLL_PERIOD_MS = 500;

    // the channel in the calibration
    ChannelAddress m_channelAddress;
    // false: the calibration has ended, the page can still be drawn
    bool m_isCalibrating;

    float m_level;
    float m_measuredValue;
    bool m_measuredValueChanged;

    // the points were changed
    uint32_t m_version;

    // polled from the module every POLL_PERIOD_MS: CALibration:POINt:MEASure?
    // and OUTPut:MODE?
    float m_liveMeasuredValue;
    // CAL_MODE_CV, CAL_MODE_CC, or CAL_MODE_ANY if not known
    int m_channelMode;
    uint32_t m_pollTick;

    std::string m_remark;

    static void onStartPasswordOk();
    static void onSetRemarkOk(char *remark);

    void poll(bool now);
    void reloadPoints();
    int findPoint(float level);
    int compareValues(float a, float b);
    void selectPointAtIndex(int i);
};

static ChSettingsCalibrationEditPage g_editPage;

void ChSettingsCalibrationEditPage::start() {
    int err = coupling::checkCalibration(hmi::g_selectedSlotIndex);
    if (err) {
        showScpiError(err);
        return;
    }
    checkPassword("Password: ", persist_conf::PASSWORD_TYPE_CALIBRATION, onStartPasswordOk);
}

void ChSettingsCalibrationEditPage::onStartPasswordOk() {
    removePageFromStack(PAGE_ID_KEYPAD);
    removePageFromStack(PAGE_ID_CH_SETTINGS_CALIBRATION_VIEW);

    // the module calibrates a power channel with its output enabled
    int err = 0;
    if (isPowerChannel()) {
        err = calibrationScpi().command("OUTP", { true });
    }
    if (!err) {
        err = calibrationScpi().command("CAL", { true });
    }
    if (err) {
        showScpiError(err);
        return;
    }

    pushPage(PAGE_ID_CH_SETTINGS_CALIBRATION_EDIT);
}

void ChSettingsCalibrationEditPage::pageAlloc() {
    m_channelAddress = getCalibrationChannelAddress();
    m_isCalibrating = true;
    m_version = 0;
    m_liveMeasuredValue = NAN;
    m_channelMode = CAL_MODE_ANY;
    m_pollTick = 0;
    m_remark.clear();

    CalibrationPointsPage::pageAlloc();
}

void ChSettingsCalibrationEditPage::pageClosed() {
    m_isCalibrating = false;
    // the module restores the channel; another slot can be selected now
    modules::ScpiClient(m_channelAddress).command("CAL", { false });
}

void ChSettingsCalibrationEditPage::pageFree() {
    m_points.clear();
    m_valueNames.clear();
}

int ChSettingsCalibrationEditPage::getDirty() {
    return m_version != 0;
}

void ChSettingsCalibrationEditPage::set() {
    if (m_version == 0) {
        g_deviceAppContext.errorMessage("Incomplete calibration data");
        return;
    }
    startTextKeypad("Remark: ", m_remark.c_str(), 0, CALIBRATION_REMARK_MAX_LENGTH, false, onSetRemarkOk, popPage);
}

void ChSettingsCalibrationEditPage::onSetRemarkOk(char *remark) {
    g_editPage.m_remark = remark;

    popPage();

    int err = calibrationScpi().command("CAL:REM", { remark });
    if (!err) {
        err = calibrationScpi().command("CAL:SAVE");
    }
    if (err) {
        showScpiError(err);
        return;
    }

    g_storageVersion++;
    g_editPage.m_version = 0;
    popPage();
    g_deviceAppContext.infoMessage("Calibration data saved!");
}

void ChSettingsCalibrationEditPage::setCalibrationValueType(int type) {
    m_valueType = type;

    // the module sets the current range and the output of the value
    int err = calibrationScpi().command("CAL:VAL", { type });
    if (err) {
        showScpiError(err);
    }

    readValueInfo(type, m_info);
    reloadPoints();

    m_measuredValueChanged = false;
    if (!m_points.empty()) {
        selectPointAtIndex(0);
    } else {
        float level;
        m_level = calibrationScpi().queryNumber("CAL:POIN:LEV?", level) == 0 ? level : m_info.min;
        m_measuredValue = m_level;
    }

    poll(true);
    m_chartVersion++;
}

void ChSettingsCalibrationEditPage::poll(bool now) {
    if (!m_isCalibrating) {
        return;
    }

    uint32_t tick = millis();
    if (!now && m_pollTick != 0 && tick - m_pollTick < POLL_PERIOD_MS) {
        return;
    }
    m_pollTick = tick ? tick : 1;

    if (m_info.moduleMeasures) {
        float value;
        m_liveMeasuredValue = calibrationScpi().queryNumber("CAL:POIN:MEAS?", value) == 0 ? value : NAN;
    } else {
        m_liveMeasuredValue = NAN;
    }

    if (m_info.mode != CAL_MODE_ANY) {
        modules::ScpiResult result;
        std::string mode;
        m_channelMode = CAL_MODE_ANY;
        if (calibrationScpi().query("OUTP:MODE?", result) == 0 && result.getText(0, mode)) {
            m_channelMode = mode == "CV" ? CAL_MODE_CV : mode == "CC" ? CAL_MODE_CC : CAL_MODE_ANY;
        }
    }
}

void ChSettingsCalibrationEditPage::reloadPoints() {
    readPoints(m_valueType, m_points);
}

int ChSettingsCalibrationEditPage::findPoint(float level) {
    for (size_t i = 0; i < m_points.size(); i++) {
        if (compareValues(m_points[i].level, level) == 0) {
            return (int)i;
        }
    }
    return -1;
}

int ChSettingsCalibrationEditPage::compareValues(float a, float b) {
    a = roundPrec(a, m_info.resolution);
    b = roundPrec(b, m_info.resolution);
    return a > b ? 1 : a < b ? -1 : 0;
}

void ChSettingsCalibrationEditPage::selectPointAtIndex(int i) {
    m_level = m_points[i].level;
    m_measuredValue = isnan(m_points[i].value) ? m_level : m_points[i].value;
    m_measuredValueChanged = false;

    int err = calibrationScpi().command("CAL:POIN:LEV", { m_level });
    if (err) {
        showScpiError(err);
    }

    m_chartVersion++;
}

void ChSettingsCalibrationEditPage::setLevel(float level) {
    int err = calibrationScpi().command("CAL:POIN:LEV", { level });
    if (err) {
        showScpiError(err);
        return;
    }

    m_level = level;

    if (m_info.moduleMeasures) {
        poll(true);
        m_measuredValue = m_liveMeasuredValue;
        m_measuredValueChanged = true;
    } else {
        m_measuredValue = remapLevel(m_points, m_info.resolution, level);
        m_measuredValueChanged = false;
    }

    m_chartVersion++;
}

void ChSettingsCalibrationEditPage::setMeasuredValue(float value) {
    m_measuredValue = value;
    m_measuredValueChanged = true;
    m_chartVersion++;
}

float ChSettingsCalibrationEditPage::getLiveMeasuredValue() {
    poll(false);
    return m_liveMeasuredValue;
}

const char *ChSettingsCalibrationEditPage::getModeWarning() {
    poll(false);
    if (m_info.mode == CAL_MODE_CV && m_channelMode != CAL_MODE_CV) {
        return GLYPH_WARNING "CV";
    }
    if (m_info.mode == CAL_MODE_CC && m_channelMode != CAL_MODE_CC) {
        return GLYPH_WARNING "CC";
    }
    return "";
}

bool ChSettingsCalibrationEditPage::canEditSetValue() {
    return (int)m_points.size() < m_info.maxPoints;
}

bool ChSettingsCalibrationEditPage::canMoveToPreviousPoint() {
    for (int i = (int)m_points.size() - 1; i >= 0; i--) {
        if (compareValues(m_points[i].level, m_level) < 0) {
            return true;
        }
    }
    return false;
}

void ChSettingsCalibrationEditPage::moveToPreviousPoint() {
    for (int i = (int)m_points.size() - 1; i >= 0; i--) {
        if (compareValues(m_points[i].level, m_level) < 0) {
            selectPointAtIndex(i);
            break;
        }
    }
}

bool ChSettingsCalibrationEditPage::canMoveToNextPoint() {
    for (size_t i = 0; i < m_points.size(); i++) {
        if (compareValues(m_points[i].level, m_level) > 0) {
            return true;
        }
    }
    return false;
}

void ChSettingsCalibrationEditPage::moveToNextPoint() {
    for (size_t i = 0; i < m_points.size(); i++) {
        if (compareValues(m_points[i].level, m_level) > 0) {
            selectPointAtIndex((int)i);
            break;
        }
    }
}

bool ChSettingsCalibrationEditPage::canSavePoint() {
    float measuredValue;
    if (m_info.moduleMeasures) {
        measuredValue = getLiveMeasuredValue();
        if (isnan(measuredValue)) {
            return false;
        }
        if (!m_measuredValueChanged && compareValues(measuredValue, m_measuredValue) == 0) {
            return false;
        }
    } else {
        if (!m_measuredValueChanged) {
            return false;
        }
        measuredValue = m_measuredValue;
    }

    if (getModeWarning()[0]) {
        return false;
    }

    if (m_points.empty()) {
        return true;
    }

    int i = findPoint(m_level);
    if (i != -1) {
        return m_points[i].value != measuredValue;
    }
    return (int)m_points.size() < m_info.maxPoints;
}

void ChSettingsCalibrationEditPage::savePoint() {
    if (!canSavePoint()) {
        return;
    }

    // the module adds the point at the level or replaces it, with the value
    // measured by it or the one entered
    int err = m_info.moduleMeasures ?
        calibrationScpi().command("CAL:POIN:DATA") :
        calibrationScpi().command("CAL:POIN:DATA", { m_measuredValue });
    if (err) {
        showScpiError(err);
        return;
    }

    reloadPoints();

    int i = findPoint(m_level);
    if (i != -1 && !isnan(m_points[i].value)) {
        m_measuredValue = m_points[i].value;
    }
    m_measuredValueChanged = false;

    m_version++;
    m_chartVersion++;
}

bool ChSettingsCalibrationEditPage::canDeletePoint() {
    return findPoint(m_level) != -1;
}

void ChSettingsCalibrationEditPage::deletePoint() {
    if (!canDeletePoint()) {
        return;
    }

    int err = calibrationScpi().command("CAL:POIN:DEL");
    if (err) {
        showScpiError(err);
        return;
    }

    reloadPoints();

    m_version++;
    m_chartVersion++;

    if (canMoveToNextPoint()) {
        moveToNextPoint();
    } else if (canMoveToPreviousPoint()) {
        moveToPreviousPoint();
    }
}

int ChSettingsCalibrationEditPage::getCurrentPointIndex() {
    return findPoint(m_level);
}

////////////////////////////////////////////////////////////////////////////////
// The saved points (BB3 ChSettingsCalibrationViewPage)

class ChSettingsCalibrationViewPage : public CalibrationPointsPage {
public:
    static void start();

    void setCalibrationValueType(int type);

    // of the selected point, NAN if none
    float getLevel();
    float getMeasuredValue();

    bool canMoveToPreviousPoint() { return m_selectedPointIndex > 0; }
    void moveToPreviousPoint();
    bool canMoveToNextPoint() { return m_selectedPointIndex < (int)m_points.size() - 1; }
    void moveToNextPoint();
    int getCurrentPointIndex() { return m_selectedPointIndex; }

private:
    int m_selectedPointIndex;
};

static ChSettingsCalibrationViewPage g_viewPage;

void ChSettingsCalibrationViewPage::start() {
    pushPage(PAGE_ID_CH_SETTINGS_CALIBRATION_VIEW);
}

void ChSettingsCalibrationViewPage::setCalibrationValueType(int type) {
    m_valueType = type;
    readValueInfo(type, m_info);
    readPoints(type, m_points);
    m_selectedPointIndex = m_points.empty() ? -1 : 0;
    m_chartVersion++;
}

float ChSettingsCalibrationViewPage::getLevel() {
    return m_selectedPointIndex == -1 ? NAN : m_points[m_selectedPointIndex].level;
}

float ChSettingsCalibrationViewPage::getMeasuredValue() {
    return m_selectedPointIndex == -1 ? NAN : m_points[m_selectedPointIndex].value;
}

void ChSettingsCalibrationViewPage::moveToPreviousPoint() {
    if (canMoveToPreviousPoint()) {
        m_selectedPointIndex--;
        m_chartVersion++;
    }
}

void ChSettingsCalibrationViewPage::moveToNextPoint() {
    if (canMoveToNextPoint()) {
        m_selectedPointIndex++;
        m_chartVersion++;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The state of the calibration (page ch_settings_calibration)

class ChSettingsCalibrationPage : public Page {
public:
    void pageWillAppear() override;

    bool isCalibrated();
    bool isEnabled();
    uint32_t getDate();
    const char *getRemark();

    void toggleEnabled();

private:
    uint32_t m_storageVersion = 0;
    bool m_calibrated;
    bool m_enabled;
    uint32_t m_date;
    std::string m_remark;

    void refresh();
};

static ChSettingsCalibrationPage g_statePage;

// The state is read again: it can be changed over SCPI while the page is
// hidden.
void ChSettingsCalibrationPage::pageWillAppear() {
    m_storageVersion = 0;
}

// Reads the state from the module when it changed.
void ChSettingsCalibrationPage::refresh() {
    if (m_storageVersion == g_storageVersion) {
        return;
    }
    m_storageVersion = g_storageVersion;

    modules::ScpiResult result;

    bool enabled;
    m_enabled = calibrationScpi().query("CAL:STAT?", result) == 0 && result.getBool(0, enabled) && enabled;

    float date;
    m_date = calibrationScpi().queryNumber("CAL:DATE?", date) == 0 ? (uint32_t)date : 0;

    m_remark.clear();
    if (calibrationScpi().query("CAL:REM?", result) == 0) {
        result.getText(0, m_remark);
    }

    // calibrated if any of the values has its points
    m_calibrated = false;
    std::vector<std::string> names;
    readValueNames(names);
    for (size_t i = 0; i < names.size() && !m_calibrated; i++) {
        std::vector<CalibrationPoint> points;
        m_calibrated = readPoints((int)i, points) && points.size() >= 2;
    }
}

bool ChSettingsCalibrationPage::isCalibrated() {
    refresh();
    return m_calibrated;
}

bool ChSettingsCalibrationPage::isEnabled() {
    refresh();
    return m_enabled;
}

uint32_t ChSettingsCalibrationPage::getDate() {
    refresh();
    return m_date;
}

const char *ChSettingsCalibrationPage::getRemark() {
    refresh();
    return m_remark.c_str();
}

void ChSettingsCalibrationPage::toggleEnabled() {
    refresh();
    int err = coupling::checkCalibration(hmi::g_selectedSlotIndex);
    if (!err) {
        err = calibrationScpi().command("CAL:STAT", { !m_enabled });
    }
    if (err) {
        showScpiError(err);
    }
    g_storageVersion++;
}

////////////////////////////////////////////////////////////////////////////////

Page *getChannelCalibrationPage(int pageId) {
    if (pageId == PAGE_ID_CH_SETTINGS_CALIBRATION) {
        return &g_statePage;
    }
    if (pageId == PAGE_ID_CH_SETTINGS_CALIBRATION_EDIT) {
        return &g_editPage;
    }
    if (pageId == PAGE_ID_CH_SETTINGS_CALIBRATION_VIEW) {
        return &g_viewPage;
    }
    return nullptr;
}

static ChSettingsCalibrationEditPage *getEditPage() {
    return (ChSettingsCalibrationEditPage *)getPage(PAGE_ID_CH_SETTINGS_CALIBRATION_EDIT);
}

static ChSettingsCalibrationViewPage *getViewPage() {
    return (ChSettingsCalibrationViewPage *)getPage(PAGE_ID_CH_SETTINGS_CALIBRATION_VIEW);
}

static ChSettingsCalibrationPage *getStatePage() {
    return (ChSettingsCalibrationPage *)getPage(PAGE_ID_CH_SETTINGS_CALIBRATION);
}

// the calibration procedure page or, if it is not open, the saved points
// page; nullptr if neither is open
static CalibrationPointsPage *getPointsPage() {
    auto editPage = getEditPage();
    if (editPage) {
        return editPage;
    }
    return getViewPage();
}

////////////////////////////////////////////////////////////////////////////////
// The chart: the measured value over the level, the points and the current
// level (BB3 drawCalibrationChart)

// The height of a digit of the label font: the glyph of a bitmap font, the
// ascent of a vector font (it has no glyphs in the assets).
static int getDigitHeight(font::Font &font) {
    auto glyph = font.getGlyph('0');
    return glyph ? glyph->height : font.getAscent();
}

// A point of the chart: a dot centered on x, y.
static const int MARKER_SIZE = 6;

static void drawMarker(uint16_t colorIndex, int x, int y, int clip_x1, int clip_y1, int clip_x2, int clip_y2) {
    display::setBackColor(colorIndex);
    int x1 = x - MARKER_SIZE / 2;
    int y1 = y - MARKER_SIZE / 2;
    display::fillRoundedRect(
        x1, y1, x1 + MARKER_SIZE - 1, y1 + MARKER_SIZE - 1,
        0, MARKER_SIZE / 2,
        false, true,
        clip_x1, clip_y1, clip_x2, clip_y2
    );
}

static void drawCalibrationChart(const WidgetCursor &widgetCursor) {
    auto page = getPointsPage();
    if (!page) {
        return;
    }
    const CalibrationValueInfo *info = &page->getInfo();
    const std::vector<CalibrationPoint> *points = &page->getPoints();
    float level = page->getLevel();
    int chartZoom = page->getChartZoom();

    const Widget *widget = widgetCursor.widget;
    const Style *style = getStyle(widget->style);

    int x = widgetCursor.x;
    int y = widgetCursor.y;
    int w = widgetCursor.w;
    int h = widgetCursor.h;

    drawRectangle(x, y, w, h, style);

    font::Font font(getFontData(FONT_ID_ROBOTO_CONDENSED_MEDIUM14));
    const int digitHeight = getDigitHeight(font);

    static const int GAP_BETWEEN_LABEL_AND_AXIS = 4;
    static const int GAP_BETWEEN_LABEL_AND_EDGE = 4;
    const int MARGIN = GAP_BETWEEN_LABEL_AND_AXIS + digitHeight + GAP_BETWEEN_LABEL_AND_EDGE;

    float minLimit = info->min;
    float maxLimit = info->max;
    Unit unit = info->unit;

    float d = (maxLimit - minLimit) / chartZoom;

    float min = (isnan(level) ? minLimit : level) - d / 2;
    float max;
    if (min < minLimit) {
        min = minLimit;
        max = minLimit + d;
    } else {
        max = (isnan(level) ? minLimit : level) + d / 2;
        if (max > maxLimit) {
            max = maxLimit;
        }
        min = max - d;
    }

    auto scale = [&](float value) {
        return (value - min) / d;
    };

    // x axis labels
    display::setColor(style->color);

    char text[128];
    int labelTextWidth;
    int xLabelText;

    Value(min, unit).toText(text, sizeof(text));
    labelTextWidth = display::measureStr(text, -1, font);
    xLabelText = x + MARGIN - labelTextWidth / 2;
    if (xLabelText < x) {
        xLabelText = x;
    }
    display::drawStr(text, -1,
        xLabelText,
        y + h - MARGIN + GAP_BETWEEN_LABEL_AND_AXIS - (font.getAscent() - digitHeight),
        x, y, x + w - 1, y + h - 1,
        font, -1);

    Value(max, unit).toText(text, sizeof(text));
    labelTextWidth = display::measureStr(text, -1, font);
    xLabelText = x + w - MARGIN - labelTextWidth / 2;
    if (xLabelText + labelTextWidth > x + w) {
        xLabelText = x + w - labelTextWidth;
    }
    display::drawStr(text, -1,
        xLabelText,
        y + h - MARGIN + GAP_BETWEEN_LABEL_AND_AXIS - (font.getAscent() - digitHeight),
        x, y, x + w - 1, y + h - 1,
        font, -1);

    // diagonal line from (min, min) to (max, max): no correction
    drawAntialiasedLine(x + MARGIN, y + h - MARGIN - 1, x + w - MARGIN - 1, y + MARGIN);

    // the points and the lines between them, extended to the limits
    display::setColor(COLOR_ID_YT_GRAPH_Y1);

    size_t numPoints = points->size();
    std::vector<float> xPoints(numPoints + 2);
    std::vector<float> yPoints(numPoints + 2);

    for (size_t i = 0; i < numPoints; i++) {
        xPoints[i + 1] = (w - 2 * MARGIN - 1) * scale((*points)[i].level);
        yPoints[i + 1] = (h - 2 * MARGIN - 1) * scale((*points)[i].value);
    }

    if (numPoints > 1) {
        xPoints[0] = (w - 2 * MARGIN - 1) * scale(minLimit);
        yPoints[0] = (h - 2 * MARGIN - 1) * scale(remapLevel(*points, info->resolution, minLimit));

        xPoints[numPoints + 1] = (w - 2 * MARGIN - 1) * scale(maxLimit);
        yPoints[numPoints + 1] = (h - 2 * MARGIN - 1) * scale(remapLevel(*points, info->resolution, maxLimit));

        RectangleF clipRectangle = { 0.0f, 0.0f, 1.0f * (w - 2 * MARGIN - 1), 1.0f * (h - 2 * MARGIN - 1) };

        for (size_t i = 0; i < numPoints + 1; i++) {
            PointF p1 = { xPoints[i], yPoints[i] };
            PointF p2 = { xPoints[i + 1], yPoints[i + 1] };
            if (clipSegment(clipRectangle, p1, p2)) {
                if (!isnan(p1.x) && !isnan(p1.y) && !isnan(p2.x) && !isnan(p2.y)) {
                    drawAntialiasedLine(
                        x + MARGIN + (int)roundf(p1.x),
                        y + h - MARGIN - 1 - (int)roundf(p1.y),
                        x + MARGIN + (int)roundf(p2.x),
                        y + h - MARGIN - 1 - (int)roundf(p2.y)
                    );
                }
            }
        }
    }

    for (size_t i = 0; i < numPoints; i++) {
        if (xPoints[i + 1] >= 0.0f && xPoints[i + 1] <= 1.0f * (w - 2 * MARGIN - 1) &&
            yPoints[i + 1] >= 0.0f && yPoints[i + 1] <= 1.0f * (h - 2 * MARGIN - 1))
        {
            drawMarker(COLOR_ID_YT_GRAPH_Y1,
                x + MARGIN + (int)roundf(xPoints[i + 1]),
                y + h - MARGIN - 1 - (int)roundf(yPoints[i + 1]),
                x, y, x + w - 1, y + h - 1
            );
        }
    }

    // frame
    display::setColor(style->color);
    display::drawRect(x + MARGIN, y + MARGIN, x + w - MARGIN - 1, y + h - MARGIN - 1);

    // the current level
    if (!isnan(level)) {
        auto x1 = (w - 2 * MARGIN - 1) * scale(level);
        if (x1 >= 0.0f && x1 <= 1.0f * (w - 2 * MARGIN - 1)) {
            display::setColor(COLOR_ID_YT_GRAPH_Y2);

            display::drawVLine(
                x + MARGIN + (int)roundf(x1),
                y + MARGIN + 1,
                h - 2 * MARGIN - 3
            );

            auto y1 = (h - 2 * MARGIN - 1) * scale(remapLevel(*points, info->resolution, level));
            if (y1 >= 0.0f && y1 <= 1.0f * (h - 2 * MARGIN - 1)) {
                drawMarker(COLOR_ID_YT_GRAPH_Y2,
                    x + MARGIN + (int)roundf(x1),
                    y + h - MARGIN - 1 - (int)roundf(y1),
                    x, y, x + w - 1, y + h - 1
                );
            }
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// Native variables

void data_calibration_channel(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_calibrationChannel;
    } else if (operation == DATA_OPERATION_SET) {
        g_calibrationChannel = value.toInt32();
    }
}

void data_channel_calibration_status(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getStatePage();
        value = page ? page->isCalibrated() : false;
    }
}

void data_channel_calibration_state(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getStatePage();
        value = page ? page->isEnabled() : false;
    }
}

void data_channel_calibration_date(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getStatePage();
        uint32_t date = page ? page->getDate() : 0;
        if (date == 0) {
            value = "-";
        } else {
            bool dmy = persist_conf::devConf.dateTimeFormat == datetime::FORMAT_DMY_24 || persist_conf::devConf.dateTimeFormat == datetime::FORMAT_DMY_12;
            static char text[32];
            datetime::formatDate(date, dmy, text, sizeof(text));
            value = text;
        }
    }
}

void data_channel_calibration_remark(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getStatePage();
        value = page ? page->getRemark() : "";
    }
}

void data_channel_calibration_value_type_is_selectable(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getPointsPage();
        value = page ? page->isCalibrationValueTypeSelectable() : false;
    }
}

// the name of the calibrated value (CALibration:VALue:CATalog? of the module)
void data_channel_calibration_value_type(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getPointsPage();
        value = page ? page->getCalibrationValueTypeName() : "";
    }
}

// the dropdown of the calibrated value, if the module has more than one: the
// index of the value in channel_calibration_value_types
void data_channel_calibration_value_type_index(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto page = getPointsPage();
    if (!page) {
        return;
    }
    if (operation == DATA_OPERATION_GET) {
        value = page->getCalibrationValueType();
    } else if (operation == DATA_OPERATION_SET) {
        int type = value.getInt();
        if (type >= 0 && type < (int)page->getValueNames().size() && type != page->getCalibrationValueType()) {
            page->setCalibrationValueType(type);
        }
    }
}

// the names of the values of the module, the options of the dropdown
void data_channel_calibration_value_types(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getPointsPage();
        if (page) {
            const std::vector<std::string> &names = page->getValueNames();
            value = makeOptions((int)names.size(), [&](int i) {
                return Value::makeStringRef(names[i].c_str(), (int)names[i].size(), 0x63d0a1f4);
            });
        }
    }
}

void data_channel_is_calibration_value_source(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        // the value is entered by the user (measured with an external
        // instrument)
        auto page = getPointsPage();
        value = page ? !page->getInfo().moduleMeasures : true;
    }
}

void data_channel_calibration_mode_warning(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto editPage = getEditPage();
        value = editPage ? editPage->getModeWarning() : "";
    }
}

void data_calibration_point_can_edit_set_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto editPage = getEditPage();
        value = editPage ? editPage->canEditSetValue() : false;
    }
}

void data_calibration_point_set_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto editPage = getEditPage();
    if (editPage) {
        auto &info = editPage->getInfo();
        if (operation == DATA_OPERATION_GET) {
            value = Value(editPage->getLevel(), info.unit);
        } else if (operation == DATA_OPERATION_GET_MIN) {
            value = Value(info.min, info.unit);
        } else if (operation == DATA_OPERATION_GET_MAX) {
            value = Value(info.max, info.unit);
        } else if (operation == DATA_OPERATION_GET_PRECISION) {
            value = Value(info.resolution, info.unit);
        } else if (operation == DATA_OPERATION_GET_NAME) {
            value = info.unit == UNIT_VOLT ? "Voltage" : "Current";
        } else if (operation == DATA_OPERATION_GET_UNIT) {
            value = info.unit;
        } else if (operation == DATA_OPERATION_SET) {
            editPage->setLevel(value.getFloat());
        }
    } else {
        auto viewPage = getViewPage();
        if (viewPage && operation == DATA_OPERATION_GET) {
            float level = viewPage->getLevel();
            if (isnan(level)) {
                value = "-";
            } else {
                value = Value(level, viewPage->getInfo().unit);
            }
        }
    }
}

void data_calibration_point_measured_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    auto editPage = getEditPage();
    if (editPage) {
        auto &info = editPage->getInfo();
        if (operation == DATA_OPERATION_GET) {
            value = Value(editPage->getMeasuredValue(), info.unit);
        } else if (operation == DATA_OPERATION_GET_MIN) {
            value = Value(roundPrec(info.min - fabsf(info.max - info.min) * 0.1f, 1E-4f), info.unit);
        } else if (operation == DATA_OPERATION_GET_MAX) {
            value = Value(roundPrec(info.max + fabsf(info.max - info.min) * 0.1f, 1E-4f), info.unit);
        } else if (operation == DATA_OPERATION_GET_PRECISION) {
            value = Value(info.resolution, info.unit);
        } else if (operation == DATA_OPERATION_GET_NAME) {
            value = info.unit == UNIT_VOLT ? "Voltage" : "Current";
        } else if (operation == DATA_OPERATION_GET_UNIT) {
            value = info.unit;
        } else if (operation == DATA_OPERATION_SET) {
            editPage->setMeasuredValue(value.getFloat());
        }
    } else {
        auto viewPage = getViewPage();
        if (viewPage && operation == DATA_OPERATION_GET) {
            float measuredValue = viewPage->getMeasuredValue();
            if (isnan(measuredValue)) {
                value = "-";
            } else {
                value = Value(measuredValue, viewPage->getInfo().unit);
            }
        }
    }
}

void data_calibration_point_live_measured_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto editPage = getEditPage();
        if (editPage) {
            float liveValue = editPage->getLiveMeasuredValue();
            if (isnan(liveValue)) {
                value = "";
            } else {
                value = Value(liveValue, editPage->getInfo().unit);
            }
        }
    }
}

void data_channel_calibration_point_can_move_to_previous(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getPointsPage();
        value = page ? page->canMoveToPreviousPoint() : false;
    }
}

void data_channel_calibration_point_can_move_to_next(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto page = getPointsPage();
        value = page ? page->canMoveToNextPoint() : false;
    }
}

void data_channel_calibration_point_can_save(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto editPage = getEditPage();
        value = editPage ? editPage->canSavePoint() : false;
    }
}

void data_channel_calibration_point_can_delete(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto editPage = getEditPage();
        value = editPage ? editPage->canDeletePoint() : false;
    }
}

// "<n> of <N>" for the point at the level, else "<N> points"
void data_channel_calibration_point_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static char text[32];

        int currentPointIndex = -1;
        int numPoints = 0;
        auto page = getPointsPage();
        if (page) {
            currentPointIndex = page->getCurrentPointIndex();
            numPoints = page->getNumPoints();
        }

        if (currentPointIndex != -1) {
            snprintf(text, sizeof(text), "%d of %d", currentPointIndex + 1, numPoints);
        } else if (numPoints == 1) {
            stringCopy(text, sizeof(text), "1 point");
        } else {
            snprintf(text, sizeof(text), "%d points", numPoints);
        }

        // a copy: the widget compares the text, not the buffer
        value = Value::makeStringRef(text, -1, 0x3b1e7a40);
    }
}

void data_channel_calibration_chart(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((void *)drawCalibrationChart, VALUE_TYPE_POINTER);
    } else if (operation == DATA_OPERATION_GET_CANVAS_REFRESH_STATE) {
        auto page = getPointsPage();
        value = page ? page->getChartVersion() : 0;
    }
}

void data_channel_calibration_chart_zoom(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        static char text[32];

        auto page = getPointsPage();
        int zoom = page ? page->getChartZoom() : 1;

        snprintf(text, sizeof(text), GLYPH_ZOOM " x%d", zoom);
        value = Value::makeStringRef(text, -1, 0x3b1e7a41);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Native actions

void action_show_ch_settings_cal() {
    pushPage(PAGE_ID_CH_SETTINGS_CALIBRATION);
}

void action_ch_settings_calibration_start_calibration() {
    ChSettingsCalibrationEditPage::start();
}

void action_ch_settings_calibration_toggle_enable() {
    auto page = getStatePage();
    if (page) {
        page->toggleEnabled();
    }
}

void action_ch_settings_calibration_view_points() {
    ChSettingsCalibrationViewPage::start();
}

void action_channel_calibration_point_previous() {
    auto page = getPointsPage();
    if (page) {
        page->moveToPreviousPoint();
    }
}

void action_channel_calibration_point_next() {
    auto page = getPointsPage();
    if (page) {
        page->moveToNextPoint();
    }
}

void action_channel_calibration_point_save() {
    auto editPage = getEditPage();
    if (editPage) {
        editPage->savePoint();
    }
}

void action_channel_calibration_point_delete() {
    auto editPage = getEditPage();
    if (editPage) {
        editPage->deletePoint();
    }
}

void action_channel_calibration_chart_zoom() {
    auto page = getPointsPage();
    if (page) {
        page->zoomChart();
    }
}

} // namespace gui
} // namespace eez
