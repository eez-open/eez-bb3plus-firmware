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

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <eez/core/util.h>

#include <bb3-protocol.h>

#include <bb3/firmware.h>
#include <bb3/gui/app_context.h>
#include <bb3/gui/data.h>
#include <bb3/gui/document.h>
#include <bb3/gui/keypad.h>
#include <bb3/gui/page_stacks.h>
#include <bb3/gui/settings_page.h>
#include <bb3/history/history.h>
#include <bb3/history/history_gui.h>
#include <bb3/history/history_settings_gui.h>
#include <bb3/history/history_view.h>
#include <bb3/history/history_view_gui.h>
#include <bb3/module/module.h>

namespace eez {
namespace gui {

using history::Condition;
using history::ProtectedRange;
using history::Result;
using history::Rule;
using history_view::CatalogField;
using namespace history_gui;

// the sizes on the pages change
static const uint32_t READ_INTERVAL_MS = 5000;

static const size_t MAX_TERMS = 8;

// of a value the user enters in a condition
static const float MAX_TERM_VALUE = 1e9f;

////////////////////////////////////////////////////////////////////////////////
// What the history thread has read. It reads and changes the history, the rest is done in the
// GUI thread.

struct RecordedModule {
    std::string sourceKey;
    std::string name; // "DCP405+ #1"
    // -1: BB3+ itself or not in use
    int slotIndex = -1;
    bool isInUse = false;
    std::vector<CatalogField> fields;
    std::vector<Rule> rules;
    int64_t firstTime = 0; // UTC, 0: there is no history of it
    history::Usage::SourceSize size;

    const CatalogField *findField(const std::string &fieldName) const {
        for (const auto &field : fields) {
            if (field.info.name == fieldName) {
                return &field;
            }
        }
        return nullptr;
    }
};

struct Settings {
    Result result = history::RESULT_OK;
    history::Usage usage;
    std::vector<ProtectedRange> ranges;
    std::vector<history::CatalogEntry> catalog;
    std::map<std::string, std::vector<Rule>> rules; // by the key of the source
    std::vector<RecordedModule> modules; // made of them in the GUI thread
};
static Settings g_settings;
static bool g_isRead;
static uint32_t g_readTime;

static std::string g_moduleKey; // of the page of a module
static ProtectedRange g_range; // of the menu of a protected range

static void setSettings(const Settings &settings) {
    g_settings = settings;
    g_isRead = true;
    for (const auto &field : history_view::makeCatalog(settings.catalog)) {
        if (g_settings.modules.empty() || g_settings.modules.back().sourceKey != field.sourceKey) {
            RecordedModule module;
            module.sourceKey = field.sourceKey;
            module.name = field.sourceName;
            module.slotIndex = field.slotIndex;
            module.isInUse = field.isInUse;
            module.rules = g_settings.rules[field.sourceKey];
            module.size = g_settings.usage.sources[field.sourceKey];
            for (const auto &entry : settings.catalog) {
                int64_t time = entry.field.firstTime;
                if (entry.source.key == field.sourceKey && time > 0 && (module.firstTime == 0 || time < module.firstTime)) {
                    module.firstTime = time;
                }
            }
            g_settings.modules.push_back(module);
        }
        g_settings.modules.back().fields.push_back(field);
    }
}

static void readSettings() {
    g_readTime = millis();
    bool ok = history::post("history_settings", [] {
        auto settings = std::make_shared<Settings>();
        settings->result = history::getUsage(settings->usage);
        if (settings->result == history::RESULT_OK) {
            settings->result = history::getProtectedRanges(settings->ranges);
        }
        if (settings->result == history::RESULT_OK) {
            settings->result = history::getCatalog(settings->catalog);
        }
        for (const auto &entry : settings->catalog) {
            const std::string &key = entry.source.key;
            if (settings->result == history::RESULT_OK && settings->rules.count(key) == 0) {
                settings->result = history::getRules(key, settings->rules[key]);
            }
        }
        callInGui([settings] { setSettings(*settings); });
    });
    if (!ok) {
        Settings settings;
        settings.result = history::RESULT_OFF;
        setSettings(settings);
    }
}

void tickHistorySettings() {
    if (millis() - g_readTime >= READ_INTERVAL_MS && isPageOnShownStack(PAGE_ID_SYS_SETTINGS_HISTORY)) {
        readSettings();
    }
}

// Changes the history, then everything is read again. onDone is called if it was changed.
static void change(const std::function<Result()> &function, void (*onDone)() = nullptr) {
    run(function, [onDone](Result result) {
        if (result != history::RESULT_OK) {
            showError(result);
        } else if (onDone) {
            onDone();
        }
        readSettings();
    });
}

static const RecordedModule *findModule(const std::string &sourceKey) {
    for (const auto &module : g_settings.modules) {
        if (module.sourceKey == sourceKey) {
            return &module;
        }
    }
    return nullptr;
}

static const RecordedModule *getShownModule() {
    return findModule(g_moduleKey);
}

static std::string formatRange(const ProtectedRange &range) {
    history::TimeFormat format = history_view::getTimeFormat();
    std::string from = formatDateAndTime(range.from);
    std::string to = formatDateAndTime(range.to);
    std::string toTime = history::formatTime(range.to + history_view::getUtcOffset(range.to), format, 0);
    // the date once if it is the same
    size_t dateLength = to.size() - toTime.size();
    return from + " \u2013 " + (from.compare(0, dateLength, to, 0, dateLength) == 0 ? toTime : to);
}

////////////////////////////////////////////////////////////////////////////////
// The first page: the disk and the modules

void action_show_sys_settings_history() {
    readSettings();
    pushPage(PAGE_ID_SYS_SETTINGS_HISTORY);
}

// 0: there is something to say instead of the settings (history_settings_message)
void data_history_settings_are_read(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_isRead && g_settings.result == history::RESULT_OK ? 1 : 0;
    }
}

void data_history_settings_message(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_isRead ? getErrorText(g_settings.result) : "Reading the history...";
    }
}

static void dataLimit(double history::Limits::*limit, const char *name, float min, DataOperationEnum operation, Value &value) {
    history::Limits &limits = g_settings.usage.limits;
    if (operation == DATA_OPERATION_GET) {
        value = Value((float)(limits.*limit), UNIT_PERCENT);
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = name;
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_PERCENT;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value(min, UNIT_PERCENT);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(100.0f, UNIT_PERCENT);
    } else if (operation == DATA_OPERATION_SET) {
        limits.*limit = value.toFloat();
        history::Limits newLimits = limits;
        change([newLimits]() { return history::setLimits(newLimits); });
    }
}

void data_history_max_size(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataLimit(&history::Limits::maxSize, "Largest size", 1, operation, value);
}

void data_history_min_free(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataLimit(&history::Limits::minFree, "Always left free", 0, operation, value);
}

// "3.1 GB (1 %)"
static std::string getPartOfDisk(uint64_t size) {
    double percents = g_settings.usage.diskSize > 0 ? 100.0 * (double)size / (double)g_settings.usage.diskSize : 0;
    char text[32];
    snprintf(text, sizeof(text), percents > 0 && percents < 1 ? " (< 1 %%)" : " (%.0f %%)", percents);
    return formatSize(size) + text;
}

void data_history_disk_now(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const history::Usage &usage = g_settings.usage;
        value = makeText("history " + getPartOfDisk(usage.size) + ", free " + getPartOfDisk(usage.freeSpace), 0x5e1ab820);
    }
}

////////////////////////////////////////////////////////////////////////////////
// How much space the rules need. A star: only if a rule with a condition is recorded all the time.

// the sum of the rules
static history::Usage::SourceSize::RuleEstimate getEstimate(const RecordedModule &module) {
    history::Usage::SourceSize::RuleEstimate sum;
    for (const auto &rule : module.size.estimates) {
        sum.size += rule.second.size;
        sum.isConditional = sum.isConditional || rule.second.isConditional;
    }
    return sum;
}

static history::Usage::SourceSize::RuleEstimate getTotalEstimate() {
    history::Usage::SourceSize::RuleEstimate sum;
    for (const auto &module : g_settings.modules) {
        auto estimate = getEstimate(module);
        sum.size += estimate.size;
        sum.isConditional = sum.isConditional || estimate.isConditional;
    }
    return sum;
}

// "needs 1.07 GB *", empty if nothing is recorded
static std::string formatEstimate(const history::Usage::SourceSize::RuleEstimate &estimate) {
    if (estimate.size == 0) {
        return "";
    }
    if (isinf(estimate.size)) {
        return "no limit";
    }
    return "needs " + formatSize((uint64_t)estimate.size) + (estimate.isConditional ? " *" : "");
}

// of several rules
static std::string formatTotalEstimate(const history::Usage::SourceSize::RuleEstimate &estimate) {
    std::string text = formatEstimate(estimate);
    return text.empty() || isinf(estimate.size) ? text : text + " in total";
}

static bool hasStar(const history::Usage::SourceSize::RuleEstimate &estimate) {
    return estimate.isConditional && !isinf(estimate.size);
}

void data_history_total_estimate(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        auto estimate = getTotalEstimate();
        std::string text = formatTotalEstimate(estimate);
        const history::Usage &usage = g_settings.usage;
        if (!isinf(estimate.size) && estimate.size > (double)usage.diskSize * usage.limits.maxSize / 100) {
            text += ", more than the largest size";
        }
        value = makeText(text, 0x5e1ab83d);
    }
}

void data_history_total_has_star(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = hasStar(getTotalEstimate()) ? 1 : 0;
    }
}

////////////////////////////////////////////////////////////////////////////////
// The modules

// The number of the items of a list, also for the expressions of its items.
static void dataCount(size_t count, DataOperationEnum operation, Value &value) {
    if (operation == DATA_OPERATION_GET || operation == DATA_OPERATION_COUNT) {
        value = (int)count;
    }
}

void data_history_modules(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataCount(g_settings.modules.size(), operation, value);
}

static const RecordedModule *getListedModule(const WidgetCursor &widgetCursor) {
    int i = widgetCursor.cursor;
    return i >= 0 && i < (int)g_settings.modules.size() ? &g_settings.modules[i] : nullptr;
}

void data_history_module_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const RecordedModule *module = getListedModule(widgetCursor);
    if (operation == DATA_OPERATION_GET && module) {
        value = makeText(module->name, 0x5e1ab822);
    }
}

void data_history_module_size(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const RecordedModule *module = getListedModule(widgetCursor);
    if (operation == DATA_OPERATION_GET && module) {
        std::string estimate = formatEstimate(getEstimate(*module));
        value = makeText(
            (module->isInUse ? "now " : "not installed, ") + formatSize(module->size.size) + (estimate.empty() ? "" : ", " + estimate),
            0x5e1ab823
        );
    }
}

void data_history_module_rules(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const RecordedModule *module = getListedModule(widgetCursor);
    if (operation == DATA_OPERATION_GET && module) {
        size_t count = module->rules.size();
        value = count == 0 ? Value("No rules") : makeText(std::to_string(count) + (count == 1 ? " rule" : " rules"), 0x5e1ab824);
    }
}

void action_show_history_module() {
    const RecordedModule *module = getListedModule(getFoundWidgetAtDown());
    if (module) {
        g_moduleKey = module->sourceKey;
        pushPage(PAGE_ID_SYS_SETTINGS_HISTORY_MODULE);
    }
}

static void restoreDefaultSettings() {
    change(history::restoreDefaultSettings);
}

void action_history_restore_default_settings() {
    ask("Default limits and rules replace yours. Data over the limits is deleted.", restoreDefaultSettings);
}

////////////////////////////////////////////////////////////////////////////////
// The protected time ranges

void data_history_num_protected(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        size_t count = g_settings.ranges.size();
        value = count == 0 ? Value("None") : makeText(std::to_string(count), 0x5e1ab825);
    }
}

void action_show_history_protected_ranges() {
    pushPage(PAGE_ID_SYS_SETTINGS_HISTORY_PROTECTED);
}

void data_history_protected_ranges(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataCount(g_settings.ranges.size(), operation, value);
}

// the newest first
static const ProtectedRange *getListedRange(const WidgetCursor &widgetCursor) {
    int i = (int)g_settings.ranges.size() - 1 - widgetCursor.cursor;
    return i >= 0 && i < (int)g_settings.ranges.size() ? &g_settings.ranges[i] : nullptr;
}

static std::string getRangeTitle(const ProtectedRange &range) {
    return range.text.empty() ? formatRange(range) : range.text;
}

static std::string getRangeInfo(const ProtectedRange &range) {
    return (range.text.empty() ? "" : formatRange(range) + ", ") + history::formatDuration(range.to - range.from);
}

void data_history_protected_range_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const ProtectedRange *range = getListedRange(widgetCursor);
    if (operation == DATA_OPERATION_GET && range) {
        value = makeText(getRangeTitle(*range), 0x5e1ab826);
    }
}

void data_history_protected_range_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const ProtectedRange *range = getListedRange(widgetCursor);
    if (operation == DATA_OPERATION_GET && range) {
        value = makeText(getRangeInfo(*range), 0x5e1ab827);
    }
}

void action_show_history_protected_range_menu() {
    const ProtectedRange *range = getListedRange(getFoundWidgetAtDown());
    if (range) {
        g_range = *range;
        pushPage(PAGE_ID_HISTORY_PROTECTED_RANGE_MENU);
    }
}

void data_history_menu_range_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(getRangeTitle(g_range), 0x5e1ab828);
    }
}

void data_history_menu_range_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(getRangeInfo(g_range), 0x5e1ab829);
    }
}

void action_history_show_protected_range() {
    popPage();
    showOnHistoryPage([] { history_view::showRange(g_range.from, g_range.to); });
}

void action_history_remove_protection() {
    popPage();
    ProtectedRange range = g_range;
    change([range]() { return history::deleteProtectedRange(range.from, range.to); });
}

////////////////////////////////////////////////////////////////////////////////
// The rule that is edited or shown. Its page is also the store of the page that only shows a
// rule (of a module that is not installed).

// a field (or a bit of it) a condition can depend on
struct ConditionField {
    std::string name;
    int bit = 0; // as Condition::Term
    std::string label;
    Unit unit = UNIT_NONE;
    bool isOnOff = false;
};

class HistoryRulePage : public SettingsPage {
public:
    std::string sourceKey;
    std::string ruleName; // empty: a new rule

    Rule rule;
    std::vector<Condition::Term> terms;
    bool isAny = false;
    std::vector<ConditionField> conditionFields;
    // the term whose field is chosen, terms.size(): a new one
    size_t selectedTerm = 0;

    bool isNew() const {
        return ruleName.empty();
    }

    void readSettings() override;
    int getDirty() override;
    void set() override;

private:
    Rule m_original;
};
static HistoryRulePage g_rulePage;

Page *getHistoryRulePage() {
    return &g_rulePage;
}

static const Rule *findRuleOfModule(const RecordedModule &module, const std::string &name) {
    for (const auto &rule : module.rules) {
        if (rule.name == name) {
            return &rule;
        }
    }
    return nullptr;
}

// "output_enable" -> "Output enable"
static std::string makeFieldLabel(std::string name) {
    std::replace(name.begin(), name.end(), '_', ' ');
    std::replace(name.begin(), name.end(), '.', ' ');
    if (!name.empty() && name[0] >= 'a' && name[0] <= 'z') {
        name[0] += 'A' - 'a';
    }
    return name;
}

// The recorded fields, then the other fields of the module that have a number.
static std::vector<ConditionField> getConditionFields(const RecordedModule &recorded) {
    std::vector<ConditionField> fields;
    for (const auto &field : recorded.fields) {
        if (field.info.bits <= 1) {
            fields.push_back({ field.info.name, 0, field.fieldLabel, (Unit)field.info.unit, field.info.bits == 1 });
        } else {
            for (int bit = 1; bit <= field.info.bits; bit++) {
                fields.push_back({ field.info.name, bit, field.fieldLabel + std::to_string(bit), UNIT_NONE, true });
            }
        }
    }

    Module *module = recorded.slotIndex >= 0 ? modules::getModule(recorded.slotIndex) : nullptr;
    modules::Metadata *metadata = module ? module->getMetadata() : nullptr;
    for (uint32_t i = 0; metadata && i < metadata->moduleFields.count; i++) {
        const modules::ModuleFieldMetadata *field = metadata->moduleFields[i];
        const char *name = (const char *)field->name;
        bool isNumber = field->valueType >= BB3_FIELD_TYPE_BOOL && field->valueType <= BB3_FIELD_TYPE_DOUBLE && field->tracePoints == 0;
        if (name && isNumber && !recorded.findField(name)) {
            Unit unit = field->unit == UNIT_UNKNOWN ? UNIT_NONE : (Unit)field->unit;
            fields.push_back({ name, 0, makeFieldLabel(name), unit, field->valueType == BB3_FIELD_TYPE_BOOL });
        }
    }
    return fields;
}

static ConditionField getConditionField(const Condition::Term &term) {
    for (const auto &field : g_rulePage.conditionFields) {
        if (field.name == term.field && field.bit == term.bit) {
            return field;
        }
    }
    // of a module that is not installed only the recorded ones are known
    ConditionField field;
    field.name = term.field;
    field.bit = term.bit;
    const RecordedModule *module = findModule(g_rulePage.sourceKey);
    const CatalogField *recorded = module ? module->findField(term.field) : nullptr;
    field.label = recorded ? recorded->fieldLabel : makeFieldLabel(term.field);
    if (term.bit > 0) {
        field.label += std::to_string(term.bit);
        field.isOnOff = true;
    }
    return field;
}

void HistoryRulePage::readSettings() {
    const RecordedModule *module = findModule(sourceKey);
    const Rule *found = module && !isNew() ? findRuleOfModule(*module, ruleName) : nullptr;
    if (!module || (!isNew() && !found)) {
        // deleted, what is shown stays
        return;
    }

    if (isNew()) {
        rule = Rule();
        for (int i = 1; rule.name.empty() || findRuleOfModule(*module, rule.name); i++) {
            rule.name = "rule" + std::to_string(i);
        }
    } else {
        rule = *found;
    }
    Condition condition;
    condition.parse(rule.condition);
    rule.condition = condition.format();
    terms = condition.getTerms();
    isAny = condition.isAny();
    conditionFields = getConditionFields(*module);
    m_original = rule;
}

static std::string getEditedCondition() {
    Condition condition;
    condition.set(g_rulePage.terms, g_rulePage.isAny);
    return condition.format();
}

int HistoryRulePage::getDirty() {
    return rule.name != m_original.name || rule.fields != m_original.fields || rule.period != m_original.period ||
        rule.before != m_original.before || rule.after != m_original.after || rule.keep != m_original.keep ||
        rule.maxSize != m_original.maxSize || getEditedCondition() != m_original.condition;
}

// of the page of the rule, or the one that only shows it
static void closeRulePage() {
    int pageId = getActivePageId();
    if (pageId == PAGE_ID_SYS_SETTINGS_HISTORY_RULE || pageId == PAGE_ID_SYS_SETTINGS_HISTORY_RULE_INFO) {
        popPage();
    }
}

void HistoryRulePage::set() {
    if (!getDirty()) {
        return;
    }
    if (rule.fields.empty()) {
        g_deviceAppContext.errorMessage("Choose the fields the rule records");
        return;
    }
    const RecordedModule *module = findModule(sourceKey);
    if (isNew() && module && findRuleOfModule(*module, rule.name)) {
        g_deviceAppContext.errorMessage("There is already a rule with this name");
        return;
    }
    Rule newRule = rule;
    newRule.condition = getEditedCondition();
    std::string key = sourceKey;
    change([key, newRule]() { return history::setRule(key, newRule); }, closeRulePage);
}

// The number at the end of the label is the next one: "AIN2" after "AIN1".
static bool isNextLabel(const std::string &label, const std::string &next) {
    auto getNumber = [](const std::string &text) { return text.find_last_not_of("0123456789") + 1; };
    size_t i = getNumber(label);
    size_t j = getNumber(next);
    return i < label.size() && j < next.size() && label.compare(0, i, next, 0, j) == 0 && atoi(label.c_str() + i) + 1 == atoi(next.c_str() + j);
}

// "U, I, P", more than two in a row are shorter: "DIN, AIN1-AIN8"
static std::string getFieldsText(const std::vector<std::string> &names) {
    const RecordedModule *module = findModule(g_moduleKey);
    std::vector<std::string> labels;
    for (const auto &name : names) {
        const CatalogField *field = module ? module->findField(name) : nullptr;
        labels.push_back(field ? field->fieldLabel : name);
    }
    std::string text;
    for (size_t i = 0; i < labels.size(); i++) {
        text += (text.empty() ? "" : ", ") + labels[i];
        size_t last = i;
        while (last + 1 < labels.size() && isNextLabel(labels[last], labels[last + 1])) {
            last++;
        }
        if (last - i > 1) {
            text += "-" + labels[last];
            i = last;
        }
    }
    return text;
}

// a number with its unit, only the digits it has
static std::string formatTermValue(float value, Unit unit) {
    char text[32];
    snprintf(text, sizeof(text), "%.7g", value);
    const char *unitName = getUnitName(unit);
    return *unitName ? std::string(text) + " " + unitName : text;
}

////////////////////////////////////////////////////////////////////////////////
// The numbers of a rule that are chosen from a list. A number of a rule made with SCPI that is
// not one of them is in the list too.

static const double DAY = 86400;
static const double GB = 1024.0 * 1024 * 1024;
static const double MB = 1024.0 * 1024;

static const std::vector<double> PERIODS = { 0, 1e-3, 2e-3, 5e-3, 1e-2, 2e-2, 5e-2, 0.1, 0.2, 0.5, 1 };
static const std::vector<double> KEEP_TIMES = { 3600, 6 * 3600, DAY, 3 * DAY, 7 * DAY, 14 * DAY, 30 * DAY, 90 * DAY, 365 * DAY, 0 };
static const std::vector<double> MAX_SIZES = { 100 * MB, 500 * MB, GB, 2 * GB, 5 * GB, 10 * GB, 20 * GB, 50 * GB, 100 * GB, 0 };

static std::string formatPeriod(double period) {
    return period == 0 ? "Every reading" : history::formatTimeStep(period);
}

static std::string formatKeepTime(double seconds) {
    if (seconds == 0) {
        return "No limit";
    }
    for (const auto &unit : { std::make_pair(DAY, " day"), std::make_pair(3600.0, " hour") }) {
        double count = seconds / unit.first;
        if (count >= 1 && count == floor(count)) {
            return std::to_string((int64_t)count) + unit.second + (count == 1 ? "" : "s");
        }
    }
    return history::formatDuration(seconds);
}

static std::string formatMaxSize(double size) {
    return size == 0 ? "No limit" : formatSize((uint64_t)size);
}

static std::vector<double> getChoices(const std::vector<double> &choices, double current) {
    std::vector<double> result = choices;
    if (std::find(result.begin(), result.end(), current) == result.end()) {
        // 0 is the first one or the last one
        auto position = std::find_if(result.begin(), result.end(), [=](double choice) { return choice > current; });
        result.insert(position == result.end() && result.back() == 0 ? result.end() - 1 : position, current);
    }
    return result;
}

// Returns the chosen number, NAN if the operation is not the choice.
static double dataChoice(const std::vector<double> &allChoices, double current, DataOperationEnum operation, Value &value) {
    std::vector<double> choices = getChoices(allChoices, current);
    if (operation == DATA_OPERATION_GET) {
        value = (int)(std::find(choices.begin(), choices.end(), current) - choices.begin());
    } else if (operation == DATA_OPERATION_SET) {
        int i = value.getInt();
        return i >= 0 && i < (int)choices.size() ? choices[i] : NAN;
    }
    return NAN;
}

static void dataChoiceOptions(const std::vector<double> &allChoices, double current, std::string (*format)(double),
                              DataOperationEnum operation, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        std::vector<double> choices = getChoices(allChoices, current);
        value = makeOptions((int)choices.size(), [&](int i) { return makeText(format(choices[i]), 0x5e1ab82a); });
    }
}

////////////////////////////////////////////////////////////////////////////////
// The page of a module: its rules and what is stored

void data_history_module_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const RecordedModule *module = getShownModule();
    if (operation == DATA_OPERATION_GET && module) {
        value = makeText(module->name, 0x5e1ab82b);
    }
}

// also 0 if the history of the module was deleted
void data_history_module_is_installed(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const RecordedModule *module = getShownModule();
        value = module && module->isInUse ? 1 : 0;
    }
}

void data_history_module_total(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const RecordedModule *module = getShownModule();
    if (operation == DATA_OPERATION_GET && module) {
        value = makeText(formatSize(module->size.size), 0x5e1ab82c);
    }
}

void data_history_module_since(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const RecordedModule *module = getShownModule();
    if (operation == DATA_OPERATION_GET && module) {
        value = module->firstTime == 0 ? Value("Nothing yet") : makeText(formatDateAndTime((double)module->firstTime), 0x5e1ab82d);
    }
}

void data_history_rules(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const RecordedModule *module = getShownModule();
    dataCount(module ? module->rules.size() : 0, operation, value);
}

void data_history_module_estimate(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const RecordedModule *module = getShownModule();
    if (operation == DATA_OPERATION_GET && module) {
        // the row of a single rule tells it
        value = makeText(module->rules.size() > 1 ? formatTotalEstimate(getEstimate(*module)) : "", 0x5e1ab83f);
    }
}

void data_history_module_has_star(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const RecordedModule *module = getShownModule();
        value = module && hasStar(getEstimate(*module)) ? 1 : 0;
    }
}

static const Rule *getListedRule(const WidgetCursor &widgetCursor) {
    const RecordedModule *module = getShownModule();
    int i = widgetCursor.cursor;
    return module && i >= 0 && i < (int)module->rules.size() ? &module->rules[i] : nullptr;
}

void data_history_listed_rule_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const Rule *rule = getListedRule(widgetCursor);
    if (operation == DATA_OPERATION_GET && rule) {
        value = makeText(rule->name, 0x5e1ab82e);
    }
}

// "U, I, P every 10 ms, 412 MB"
void data_history_listed_rule_info(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const Rule *rule = getListedRule(widgetCursor);
    if (operation == DATA_OPERATION_GET && rule) {
        const auto &sizes = getShownModule()->size.rules;
        auto size = sizes.find(rule->name);
        value = makeText(
            getFieldsText(rule->fields) + (rule->period == 0 ? ", every reading" : ", every " + formatPeriod(rule->period)) +
                ", " + (size == sizes.end() ? "nothing recorded yet" : formatSize(size->second)),
            0x5e1ab82f
        );
    }
}

void data_history_listed_rule_estimate(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const Rule *rule = getListedRule(widgetCursor);
    if (operation == DATA_OPERATION_GET && rule) {
        const auto &estimates = getShownModule()->size.estimates;
        auto estimate = estimates.find(rule->name);
        value = makeText(estimate == estimates.end() ? "" : formatEstimate(estimate->second), 0x5e1ab841);
    }
}

static void showRule(const std::string &name) {
    const RecordedModule *module = getShownModule();
    if (!module) {
        return;
    }
    g_rulePage.sourceKey = g_moduleKey;
    g_rulePage.ruleName = name;
    if (module->isInUse) {
        pushPage(PAGE_ID_SYS_SETTINGS_HISTORY_RULE);
    } else {
        g_rulePage.readSettings();
        pushPage(PAGE_ID_SYS_SETTINGS_HISTORY_RULE_INFO);
    }
}

void action_show_history_rule() {
    const Rule *rule = getListedRule(getFoundWidgetAtDown());
    if (rule) {
        showRule(rule->name);
    }
}

void action_history_add_rule() {
    showRule("");
}

static void restoreDefaultRules() {
    std::string key = g_moduleKey;
    change([key]() { return history::restoreDefaultRules(key); });
}

void action_history_restore_default_rules() {
    const RecordedModule *module = getShownModule();
    if (module) {
        ask("Only the default rules of " + module->name + " stay, your rules and changes are deleted.", restoreDefaultRules);
    }
}

static void onModuleHistoryDeleted() {
    // a module that isn't installed is gone, with its rules
    const RecordedModule *module = getShownModule();
    if (module && !module->isInUse && getActivePageId() == PAGE_ID_SYS_SETTINGS_HISTORY_MODULE) {
        popPage();
    }
    g_deviceAppContext.infoMessage("Deleted");
}

static void deleteModuleHistory() {
    std::string key = g_moduleKey;
    change([key]() {
        // the clock could have been ahead
        static const double MAX_TIME = 253402300800.0; // up to the year 9999
        return history::deleteRange(0, MAX_TIME, key);
    }, onModuleHistoryDeleted);
}

void action_history_delete_module() {
    const RecordedModule *module = getShownModule();
    if (module) {
        ask("Everything recorded of " + module->name + (module->isInUse ? " is deleted." : " is deleted, with its rules."), deleteModuleHistory);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The page of a rule

void data_history_rule_title(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const RecordedModule *module = getShownModule();
    if (operation == DATA_OPERATION_GET && module) {
        value = makeText(module->name + ": " + (g_rulePage.isNew() ? "new rule" : g_rulePage.ruleName), 0x5e1ab830);
    }
}

void data_history_rule_is_new(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_rulePage.isNew() ? 1 : 0;
    }
}

void data_history_rule_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(g_rulePage.rule.name, 0x5e1ab831);
    }
}

static void onRuleName(char *text) {
    std::string name = text;
    if (!history::isValidRuleName(name)) {
        g_deviceAppContext.errorMessage("Only letters, digits, - and _");
        return;
    }
    popPage();
    g_rulePage.rule.name = name;
}

void action_history_edit_rule_name() {
    startTextKeypad("Name: ", g_rulePage.rule.name.c_str(), 1, 32, false, onRuleName, popPage);
}

void data_history_rule_fields(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        const auto &fields = g_rulePage.rule.fields;
        value = fields.empty() ? Value("None") : makeText(getFieldsText(fields), 0x5e1ab832);
    }
}

void data_history_rule_period(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    double period = dataChoice(PERIODS, g_rulePage.rule.period, operation, value);
    if (!isnan(period)) {
        g_rulePage.rule.period = period;
    }
}

void data_history_rule_periods(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataChoiceOptions(PERIODS, g_rulePage.rule.period, formatPeriod, operation, value);
}

void data_history_rule_keep(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    double keep = dataChoice(KEEP_TIMES, g_rulePage.rule.keep, operation, value);
    if (!isnan(keep)) {
        g_rulePage.rule.keep = keep;
    }
}

void data_history_rule_keep_times(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataChoiceOptions(KEEP_TIMES, g_rulePage.rule.keep, formatKeepTime, operation, value);
}

void data_history_rule_max_size(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    double maxSize = dataChoice(MAX_SIZES, (double)g_rulePage.rule.maxSize, operation, value);
    if (!isnan(maxSize)) {
        g_rulePage.rule.maxSize = (int64_t)maxSize;
    }
}

void data_history_rule_max_sizes(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataChoiceOptions(MAX_SIZES, (double)g_rulePage.rule.maxSize, formatMaxSize, operation, value);
}

static void dataSeconds(double &seconds, const char *name, double max, DataOperationEnum operation, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = Value((float)seconds, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = name;
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = UNIT_SECOND;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value(0.0f, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value((float)max, UNIT_SECOND);
    } else if (operation == DATA_OPERATION_SET) {
        seconds = value.toFloat();
    }
}

void data_history_rule_before(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataSeconds(g_rulePage.rule.before, "Before", history::MAX_RULE_BEFORE, operation, value);
}

void data_history_rule_after(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataSeconds(g_rulePage.rule.after, "After", history::MAX_RULE_AFTER, operation, value);
}

static void deleteRule() {
    std::string key = g_rulePage.sourceKey;
    std::string name = g_rulePage.ruleName;
    change([key, name]() { return history::deleteRule(key, name); }, closeRulePage);
}

void action_history_delete_rule() {
    ask("Delete the rule " + g_rulePage.ruleName + "? What it has recorded stays until the space is needed.", deleteRule);
}

////////////////////////////////////////////////////////////////////////////////
// The fields the rule records

void action_history_select_rule_fields() {
    pushPage(PAGE_ID_HISTORY_RULE_FIELDS);
}

void data_history_recorded_fields(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const RecordedModule *module = getShownModule();
    dataCount(module ? module->fields.size() : 0, operation, value);
}

static const CatalogField *getListedField(const WidgetCursor &widgetCursor) {
    const RecordedModule *module = getShownModule();
    int i = widgetCursor.cursor;
    return module && i >= 0 && i < (int)module->fields.size() ? &module->fields[i] : nullptr;
}

void data_history_recorded_field_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const CatalogField *field = getListedField(widgetCursor);
    if (operation == DATA_OPERATION_GET && field) {
        value = makeText(field->fieldLabel, 0x5e1ab833);
    }
}

void data_history_recorded_field_unit(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const CatalogField *field = getListedField(widgetCursor);
    if (operation == DATA_OPERATION_GET && field) {
        int bits = field->info.bits;
        value = bits > 0 ? makeText(std::to_string(bits) + (bits == 1 ? " bit" : " bits"), 0x5e1ab834) : Value(getUnitName((Unit)field->info.unit));
    }
}

void data_history_recorded_field_is_checked(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const CatalogField *field = getListedField(widgetCursor);
    if (operation == DATA_OPERATION_GET && field) {
        const auto &fields = g_rulePage.rule.fields;
        value = std::find(fields.begin(), fields.end(), field->info.name) != fields.end() ? 1 : 0;
    }
}

void action_history_toggle_recorded_field() {
    const CatalogField *field = getListedField(getFoundWidgetAtDown());
    if (!field) {
        return;
    }
    auto &fields = g_rulePage.rule.fields;
    auto found = std::find(fields.begin(), fields.end(), field->info.name);
    if (found != fields.end()) {
        fields.erase(found);
        return;
    }
    fields.push_back(field->info.name);
    // in the order of the module; a field another firmware of the module had is the last one
    std::vector<std::string> sorted;
    for (const auto &other : getShownModule()->fields) {
        auto position = std::find(fields.begin(), fields.end(), other.info.name);
        if (position != fields.end()) {
            sorted.push_back(*position);
            fields.erase(position);
        }
    }
    fields.insert(fields.begin(), sorted.begin(), sorted.end());
}

////////////////////////////////////////////////////////////////////////////////
// The conditions

void data_history_conditions(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataCount(g_rulePage.terms.size(), operation, value);
}

void data_history_condition_join(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_rulePage.isAny ? 1 : 0;
    } else if (operation == DATA_OPERATION_SET) {
        g_rulePage.isAny = value.getInt() == 1;
    }
}

void data_history_can_add_condition(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = g_rulePage.terms.size() < MAX_TERMS ? 1 : 0;
    }
}

static Condition::Term *getTerm(const WidgetCursor &widgetCursor) {
    int i = widgetCursor.cursor;
    return i >= 0 && i < (int)g_rulePage.terms.size() ? &g_rulePage.terms[i] : nullptr;
}

static bool isEquality(const Condition::Term &term) {
    return term.op == Condition::Term::EQUAL || term.op == Condition::Term::NOT_EQUAL;
}

// a boolean field or a bit that is compared with 0 or 1
static bool isOnOff(const Condition::Term &term) {
    return isEquality(term) && (term.value == 0 || term.value == 1) && getConditionField(term).isOnOff;
}

// true if the term is true while the field is on
static bool isOn(const Condition::Term &term) {
    return (term.op == Condition::Term::EQUAL) == (term.value == 1);
}

// the second number is on the side where the term is false
static void limitOffValue(Condition::Term &term) {
    if (isEquality(term)) {
        term.offValue = term.value;
    } else if (term.op == Condition::Term::GREATER) {
        term.offValue = std::min(term.offValue, term.value);
    } else {
        term.offValue = std::max(term.offValue, term.value);
    }
}

// 0: a number, 1: a number and until which one it stays true, 2: on or off
void data_history_condition_kind(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const Condition::Term *term = getTerm(widgetCursor);
    if (operation == DATA_OPERATION_GET && term) {
        value = isOnOff(*term) ? 2 : isEquality(*term) ? 0 : 1;
    }
}

void data_history_condition_field(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const Condition::Term *term = getTerm(widgetCursor);
    if (operation == DATA_OPERATION_GET && term) {
        value = makeText(getConditionField(*term).label, 0x5e1ab835);
    }
}

void data_history_condition_operator(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    Condition::Term *term = getTerm(widgetCursor);
    if (!term) {
        return;
    }
    if (operation == DATA_OPERATION_GET) {
        value = (int)term->op;
    } else if (operation == DATA_OPERATION_SET) {
        term->op = (Condition::Term::Operator)value.getInt();
        limitOffValue(*term);
    }
}

void data_history_condition_is_on(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    Condition::Term *term = getTerm(widgetCursor);
    if (!term) {
        return;
    }
    if (operation == DATA_OPERATION_GET) {
        value = isOn(*term) ? 1 : 0;
    } else if (operation == DATA_OPERATION_SET) {
        term->op = Condition::Term::EQUAL;
        term->value = term->offValue = value.getInt() == 1 ? 1.0f : 0.0f;
    }
}

static void dataTermValue(bool isOff, DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    Condition::Term *term = getTerm(widgetCursor);
    if (!term) {
        return;
    }
    Unit unit = getConditionField(*term).unit;
    float number = isOff ? term->offValue : term->value;
    if (operation == DATA_OPERATION_GET) {
        value = makeText(formatTermValue(number, unit), isOff ? 0x5e1ab836 : 0x5e1ab837);
    } else if (operation == DATA_OPERATION_GET_EDIT_VALUE) {
        value = Value(number, unit);
    } else if (operation == DATA_OPERATION_GET_NAME) {
        value = isOff ? "Until" : "Value";
    } else if (operation == DATA_OPERATION_GET_UNIT) {
        value = unit;
    } else if (operation == DATA_OPERATION_GET_MIN) {
        value = Value(isOff && term->op == Condition::Term::LESS ? term->value : -MAX_TERM_VALUE, unit);
    } else if (operation == DATA_OPERATION_GET_MAX) {
        value = Value(isOff && term->op == Condition::Term::GREATER ? term->value : MAX_TERM_VALUE, unit);
    } else if (operation == DATA_OPERATION_SET) {
        if (isOff) {
            term->offValue = value.toFloat();
        } else {
            // one number stays one number
            bool isSame = term->offValue == term->value;
            term->value = value.toFloat();
            if (isSame) {
                term->offValue = term->value;
            }
        }
        limitOffValue(*term);
    }
}

void data_history_condition_value(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataTermValue(false, operation, widgetCursor, value);
}

void data_history_condition_until(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataTermValue(true, operation, widgetCursor, value);
}

void action_history_remove_condition() {
    int i = getFoundWidgetAtDown().cursor;
    if (i >= 0 && i < (int)g_rulePage.terms.size()) {
        g_rulePage.terms.erase(g_rulePage.terms.begin() + i);
    }
}

void action_history_add_condition() {
    g_rulePage.selectedTerm = g_rulePage.terms.size();
    pushPage(PAGE_ID_HISTORY_CONDITION_FIELDS);
}

void action_history_select_condition_field() {
    int i = getFoundWidgetAtDown().cursor;
    if (i >= 0 && i < (int)g_rulePage.terms.size()) {
        g_rulePage.selectedTerm = (size_t)i;
        pushPage(PAGE_ID_HISTORY_CONDITION_FIELDS);
    }
}

void data_history_condition_fields(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    dataCount(g_rulePage.conditionFields.size(), operation, value);
}

static const ConditionField *getListedConditionField(const WidgetCursor &widgetCursor) {
    int i = widgetCursor.cursor;
    return i >= 0 && i < (int)g_rulePage.conditionFields.size() ? &g_rulePage.conditionFields[i] : nullptr;
}

void data_history_condition_field_name(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const ConditionField *field = getListedConditionField(widgetCursor);
    if (operation == DATA_OPERATION_GET && field) {
        value = makeText(field->label, 0x5e1ab838);
    }
}

void data_history_condition_field_unit(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const ConditionField *field = getListedConditionField(widgetCursor);
    if (operation == DATA_OPERATION_GET && field) {
        value = field->isOnOff ? "on or off" : getUnitName(field->unit);
    }
}

void action_history_set_condition_field() {
    const ConditionField *listed = getListedConditionField(getFoundWidgetAtDown());
    if (!listed) {
        return;
    }
    // the page of the rule can read its settings again when it is shown, with new condition fields
    ConditionField field = *listed;
    popPage();
    auto &terms = g_rulePage.terms;
    size_t i = g_rulePage.selectedTerm;
    if (i < terms.size() && terms[i].field == field.name && terms[i].bit == field.bit) {
        return;
    }
    Condition::Term term;
    term.field = field.name;
    term.bit = field.bit;
    term.op = field.isOnOff ? Condition::Term::EQUAL : Condition::Term::GREATER;
    term.value = term.offValue = field.isOnOff ? 1.0f : 0.0f;
    if (i < terms.size()) {
        terms[i] = term;
    } else {
        terms.push_back(term);
    }
}

////////////////////////////////////////////////////////////////////////////////
// The page that only shows a rule

void data_history_rule_period_text(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(formatPeriod(g_rulePage.rule.period), 0x5e1ab839);
    }
}

void data_history_rule_keep_text(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(formatKeepTime(g_rulePage.rule.keep), 0x5e1ab83a);
    }
}

void data_history_rule_max_size_text(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    if (operation == DATA_OPERATION_GET) {
        value = makeText(formatMaxSize((double)g_rulePage.rule.maxSize), 0x5e1ab83b);
    }
}

// "Output enable = on", "I > 0.01 A until 0.008 A"
void data_history_condition_text(DataOperationEnum operation, const WidgetCursor &widgetCursor, Value &value) {
    const Condition::Term *term = getTerm(widgetCursor);
    if (operation != DATA_OPERATION_GET || !term) {
        return;
    }
    static const char *const OPERATORS[] = { ">", "<", "=", "\u2260" };
    ConditionField field = getConditionField(*term);
    std::string text = field.label;
    if (isOnOff(*term)) {
        text += isOn(*term) ? " = on" : " = off";
    } else {
        text += std::string(" ") + OPERATORS[term->op] + " " + formatTermValue(term->value, field.unit);
        if (term->offValue != term->value) {
            text += " until " + formatTermValue(term->offValue, field.unit);
        }
    }
    value = makeText(text, 0x5e1ab83c);
}

} // namespace gui
} // namespace eez
