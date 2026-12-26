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

#include <algorithm>
#include <math.h>

#include <chrono>
#include <filesystem>
#include <system_error>

#include <bb3/history/database.h>
#include <bb3/libs/sqlite/sqlite3.h>

namespace eez {
namespace history {

namespace fs = std::filesystem;

const Database::Migrations Database::MIGRATIONS = {
    // 1
    "CREATE TABLE sources ("
    " id INTEGER PRIMARY KEY,"
    " key TEXT NOT NULL UNIQUE,"
    " module_name TEXT NOT NULL,"
    " serial_number TEXT NOT NULL"
    ");"
    "CREATE TABLE fields ("
    " id INTEGER PRIMARY KEY,"
    " source_id INTEGER NOT NULL REFERENCES sources(id),"
    " name TEXT NOT NULL,"
    " unit INTEGER NOT NULL,"
    " bits INTEGER NOT NULL,"
    " channel INTEGER NOT NULL,"
    " label TEXT NOT NULL,"
    " color TEXT NOT NULL,"
    " first_time INTEGER NOT NULL DEFAULT 0,"
    " last_time INTEGER NOT NULL DEFAULT 0,"
    " UNIQUE (source_id, name, unit, bits)"
    ");"
    "CREATE TABLE events ("
    " id INTEGER PRIMARY KEY,"
    " time REAL NOT NULL,"
    " source_id INTEGER REFERENCES sources(id),"
    " slot INTEGER NOT NULL,"
    " channel INTEGER NOT NULL,"
    " type TEXT NOT NULL,"
    " text TEXT NOT NULL"
    ");"
    "CREATE INDEX events_time ON events (time);",
    // 2: the detail
    "CREATE TABLE rules ("
    " id INTEGER PRIMARY KEY,"
    " source_id INTEGER NOT NULL REFERENCES sources(id),"
    " name TEXT NOT NULL,"
    " fields TEXT NOT NULL,"
    " condition TEXT NOT NULL,"
    " period REAL NOT NULL,"
    " before REAL NOT NULL,"
    " after REAL NOT NULL,"
    " keep REAL NOT NULL,"
    " max_size INTEGER NOT NULL,"
    " UNIQUE (source_id, name)"
    ");"
    "CREATE TABLE files ("
    " path TEXT PRIMARY KEY,"
    " source_id INTEGER NOT NULL REFERENCES sources(id),"
    " rule TEXT NOT NULL,"
    " from_time REAL NOT NULL,"
    " to_time REAL NOT NULL,"
    " size INTEGER NOT NULL"
    ");"
    "CREATE INDEX files_time ON files (source_id, from_time);"
    "CREATE TABLE protected ("
    " id INTEGER PRIMARY KEY,"
    " from_time REAL NOT NULL,"
    " to_time REAL NOT NULL,"
    " text TEXT NOT NULL,"
    " UNIQUE (from_time, to_time)"
    ");"
    "CREATE TABLE settings ("
    " name TEXT PRIMARY KEY,"
    " value REAL NOT NULL"
    ");",
    // 3: the values of the events, the rules of the modules
    "ALTER TABLE events ADD COLUMN field TEXT NOT NULL DEFAULT '';"
    "ALTER TABLE events ADD COLUMN value REAL;"
    "CREATE INDEX events_field ON events (source_id, field) WHERE field <> '';"
    "CREATE TABLE default_rules ("
    " id INTEGER PRIMARY KEY,"
    " source_id INTEGER NOT NULL REFERENCES sources(id),"
    " name TEXT NOT NULL,"
    " fields TEXT NOT NULL,"
    " condition TEXT NOT NULL,"
    " period REAL NOT NULL,"
    " before REAL NOT NULL,"
    " after REAL NOT NULL,"
    " keep REAL NOT NULL,"
    " max_size INTEGER NOT NULL,"
    " UNIQUE (source_id, name)"
    ");",
    // 4: the recordings (an id is never used again)
    "CREATE TABLE recordings ("
    " id INTEGER PRIMARY KEY AUTOINCREMENT,"
    " name TEXT NOT NULL,"
    " comment TEXT NOT NULL,"
    " state INTEGER NOT NULL,"
    " from_time REAL NOT NULL,"
    " to_time REAL NOT NULL,"
    " trigger_time REAL NOT NULL,"
    " period REAL NOT NULL"
    ");"
    "CREATE TABLE recording_columns ("
    " recording_id INTEGER NOT NULL REFERENCES recordings(id) ON DELETE CASCADE,"
    " position INTEGER NOT NULL,"
    " field_id INTEGER NOT NULL REFERENCES fields(id),"
    " bit INTEGER NOT NULL,"
    " PRIMARY KEY (recording_id, position)"
    ");"
    "ALTER TABLE files ADD COLUMN recording_id INTEGER NOT NULL DEFAULT 0;"
    "CREATE INDEX files_recording ON files (recording_id) WHERE recording_id <> 0;",
    // 5: the DLOG file of a recording
    "ALTER TABLE recordings ADD COLUMN dlog_file TEXT NOT NULL DEFAULT '';",
    // 6: when the rules recorded
    "CREATE INDEX events_detail ON events (source_id, time) WHERE type IN ('DETAIL_STARTED', 'DETAIL_STOPPED');",
    // 7: how the recordings are shown, and the DLOG files that are not of a recording
    "ALTER TABLE recordings ADD COLUMN view TEXT NOT NULL DEFAULT '';"
    "CREATE TABLE file_views ("
    " path TEXT PRIMARY KEY,"
    " view TEXT NOT NULL"
    ");",
    // 8: how the history of a module is shown
    "ALTER TABLE sources ADD COLUMN view TEXT NOT NULL DEFAULT '';",
    // 9: how a DLOG file is shown is in the file
    "DROP TABLE file_views;",
    // 10: the fields of each file
    "CREATE TABLE file_fields ("
    " path TEXT NOT NULL REFERENCES files(path) ON DELETE CASCADE,"
    " field_id INTEGER NOT NULL REFERENCES fields(id),"
    " from_time REAL NOT NULL,"
    " to_time REAL NOT NULL,"
    " period REAL NOT NULL,"
    " has_ranges INTEGER NOT NULL,"
    " PRIMARY KEY (path, field_id)"
    ") WITHOUT ROWID;"
    "CREATE INDEX file_fields_from ON file_fields (field_id, from_time);"
    "CREATE INDEX file_fields_to ON file_fields (field_id, to_time);"
    "ALTER TABLE fields DROP COLUMN first_time;"
    "ALTER TABLE fields DROP COLUMN last_time;"
};

////////////////////////////////////////////////////////////////////////////////

static bool fileExists(const std::string &path) {
    std::error_code ec;
    return fs::exists(fs::u8path(path), ec);
}

static void removeFile(const std::string &path) {
    std::error_code ec;
    fs::remove(fs::u8path(path), ec);
}

static bool renameFile(const std::string &from, const std::string &to) {
    std::error_code ec;
    fs::rename(fs::u8path(from), fs::u8path(to), ec);
    return !ec;
}

static std::string getColumnText(sqlite3_stmt *statement, int column) {
    const char *text = (const char *)sqlite3_column_text(statement, column);
    return text ? text : "";
}

static void bindText(sqlite3_stmt *statement, int index, const std::string &text) {
    sqlite3_bind_text(statement, index, text.data(), (int)text.size(), SQLITE_TRANSIENT);
}

// name, unit, bits, channel, label, color
static void getFieldInfo(sqlite3_stmt *statement, int column, FieldInfo &info) {
    info.name = getColumnText(statement, column);
    info.unit = (uint16_t)sqlite3_column_int(statement, column + 1);
    info.bits = (uint8_t)sqlite3_column_int(statement, column + 2);
    info.channel = (uint8_t)sqlite3_column_int(statement, column + 3);
    info.label = getColumnText(statement, column + 4);
    info.color = getColumnText(statement, column + 5);
}

static void bindRecording(sqlite3_stmt *statement, const Recording &recording) {
    sqlite3_bind_int64(statement, 1, recording.id);
    bindText(statement, 2, recording.name);
    bindText(statement, 3, recording.comment);
    sqlite3_bind_int(statement, 4, recording.state);
    sqlite3_bind_double(statement, 5, recording.from);
    sqlite3_bind_double(statement, 6, recording.to);
    sqlite3_bind_double(statement, 7, recording.triggerTime);
    sqlite3_bind_double(statement, 8, recording.period);
    bindText(statement, 9, recording.filePath);
}

////////////////////////////////////////////////////////////////////////////////

Database::~Database() {
    close();
}

void Database::close() {
    for (auto &entry : m_statements) {
        sqlite3_finalize(entry.second);
    }
    m_statements.clear();
    if (m_db) {
        sqlite3_close(m_db);
        m_db = nullptr;
    }
}

bool Database::setError() {
    m_error = m_db ? sqlite3_errmsg(m_db) : "not open";
    return false;
}

bool Database::exec(const char *sql) {
    return sqlite3_exec(m_db, sql, nullptr, nullptr, nullptr) == SQLITE_OK || setError();
}

Database::CheckResult Database::openFile(const std::string &path, int &version) {
    close();

    auto check = [this](int err) {
        if (err == SQLITE_OK || err == SQLITE_ROW || err == SQLITE_DONE) {
            return CHECK_OK;
        }
        setError();
        err &= 0xFF;
        return err == SQLITE_CORRUPT || err == SQLITE_NOTADB ? CHECK_DAMAGED : CHECK_FAILED;
    };

    CheckResult result = check(sqlite3_open_v2(path.c_str(), &m_db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr));

    // Exclusive: only the history thread uses the database, and another BB3+
    // with the same data folder must not. It is set before the WAL mode, which
    // then needs no shared memory.
    static const char *const SETTINGS[] = {
        "PRAGMA locking_mode = EXCLUSIVE",
        "PRAGMA journal_mode = WAL",
        "PRAGMA synchronous = FULL",
        "PRAGMA foreign_keys = ON",
        "BEGIN IMMEDIATE",
        "COMMIT"
    };
    for (const char *sql : SETTINGS) {
        if (result == CHECK_OK) {
            result = check(sqlite3_exec(m_db, sql, nullptr, nullptr, nullptr));
        }
    }

    sqlite3_stmt *statement = nullptr;
    if (result == CHECK_OK) {
        result = check(sqlite3_prepare_v2(m_db, "PRAGMA quick_check(1)", -1, &statement, nullptr));
    }
    if (result == CHECK_OK) {
        result = check(sqlite3_step(statement));
        if (result == CHECK_OK && getColumnText(statement, 0) != "ok") {
            m_error = getColumnText(statement, 0);
            result = CHECK_DAMAGED;
        }
    }
    sqlite3_finalize(statement);

    statement = nullptr;
    if (result == CHECK_OK) {
        result = check(sqlite3_prepare_v2(m_db, "PRAGMA user_version", -1, &statement, nullptr));
    }
    if (result == CHECK_OK) {
        result = check(sqlite3_step(statement));
        version = sqlite3_column_int(statement, 0);
    }
    sqlite3_finalize(statement);

    if (result != CHECK_OK) {
        close();
    }
    return result;
}

bool Database::migrate(int version, const Migrations &migrations) {
    if (version == (int)migrations.size()) {
        return true;
    }
    if (version > 0 && !copyTo(m_path + ".v" + std::to_string(version))) {
        return false;
    }
    bool ok = exec("BEGIN IMMEDIATE");
    for (size_t i = version; ok && i < migrations.size(); i++) {
        ok = exec(migrations[i]);
    }
    ok = ok && exec(("PRAGMA user_version = " + std::to_string(migrations.size())).c_str()) && exec("COMMIT");
    if (!ok) {
        rollback();
    }
    return ok;
}

Database::OpenResult Database::open(const std::string &path, const Migrations &migrations) {
    m_path = path;

    std::error_code ec;
    fs::create_directories(fs::u8path(path).parent_path(), ec);

    OpenResult result = fileExists(path) ? OPEN_OK : OPEN_NEW;
    int version = 0;
    CheckResult check = openFile(path, version);

    if (check == CHECK_DAMAGED) {
        std::string error = m_error;

        removeFile(path + ".damaged");
        if (!renameFile(path, path + ".damaged")) {
            m_error = error;
            return OPEN_FAILED;
        }
        removeFile(path + "-wal");
        removeFile(path + "-shm");

        result = OPEN_NEW;
        if (fileExists(path + ".copy")) {
            fs::copy_file(fs::u8path(path + ".copy"), fs::u8path(path), ec);
            check = ec ? CHECK_DAMAGED : openFile(path, version);
            if (check == CHECK_OK) {
                result = OPEN_RESTORED;
            } else {
                // the copy is damaged too
                removeFile(path);
                removeFile(path + "-wal");
            }
        }
        if (result == OPEN_NEW) {
            version = 0;
            check = openFile(path, version);
        }
    }

    if (check != CHECK_OK) {
        return OPEN_FAILED;
    }
    if (version > (int)migrations.size()) {
        close();
        m_error = "made by a newer version of BB3+";
        return OPEN_NEWER;
    }
    if (version == 0) {
        // e.g. BB3+ ended before it made the tables
        result = OPEN_NEW;
    }
    if (!migrate(version, migrations)) {
        std::string error = m_error;
        close();
        m_error = error;
        return OPEN_FAILED;
    }
    return result;
}

////////////////////////////////////////////////////////////////////////////////

bool Database::copyTo(const std::string &path) {
    if (!m_db) {
        return setError();
    }
    std::string newPath = path + ".new";
    removeFile(newPath);

    sqlite3 *copy = nullptr;
    bool ok = sqlite3_open_v2(newPath.c_str(), &copy, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) == SQLITE_OK;
    if (ok) {
        sqlite3_backup *backup = sqlite3_backup_init(copy, "main", m_db, "main");
        ok = backup && sqlite3_backup_step(backup, -1) == SQLITE_DONE;
        ok = sqlite3_backup_finish(backup) == SQLITE_OK && ok;
    }
    if (!ok) {
        m_error = copy ? sqlite3_errmsg(copy) : "out of memory";
    }
    sqlite3_close(copy);

    if (ok && !renameFile(newPath, path)) {
        m_error = "can't rename " + newPath;
        ok = false;
    }
    if (!ok) {
        removeFile(newPath);
    }
    return ok;
}

bool Database::makeCopy() {
    return copyTo(m_path + ".copy");
}

int64_t Database::getCopyAge() {
    std::error_code ec;
    auto time = fs::last_write_time(fs::u8path(m_path + ".copy"), ec);
    if (ec) {
        return -1;
    }
    auto age = std::chrono::duration_cast<std::chrono::seconds>(fs::file_time_type::clock::now() - time).count();
    return std::max<int64_t>(age, 0);
}

////////////////////////////////////////////////////////////////////////////////

sqlite3_stmt *Database::prepare(const char *sql) {
    if (!m_db) {
        setError();
        return nullptr;
    }
    sqlite3_stmt *&statement = m_statements[sql];
    if (!statement && sqlite3_prepare_v3(m_db, sql, -1, SQLITE_PREPARE_PERSISTENT, &statement, nullptr) != SQLITE_OK) {
        setError();
        return nullptr;
    }
    sqlite3_reset(statement);
    sqlite3_clear_bindings(statement);
    return statement;
}

// runs a statement without a result
bool Database::step(sqlite3_stmt *statement) {
    bool ok = sqlite3_step(statement) == SQLITE_DONE || setError();
    sqlite3_reset(statement);
    return ok;
}

bool Database::begin() {
    return m_db ? exec("BEGIN IMMEDIATE") : setError();
}

bool Database::commit() {
    return m_db ? exec("COMMIT") : setError();
}

void Database::rollback() {
    if (m_db) {
        // without setError: the error before it is the interesting one
        sqlite3_exec(m_db, "ROLLBACK", nullptr, nullptr, nullptr);
    }
}

bool Database::addSource(Source &source) {
    sqlite3_stmt *statement = prepare(
        "INSERT INTO sources (key, module_name, serial_number) VALUES (?1, ?2, ?3)"
        " ON CONFLICT (key) DO UPDATE SET module_name = ?2, serial_number = ?3 RETURNING id");
    if (!statement) {
        return false;
    }
    bindText(statement, 1, source.key);
    bindText(statement, 2, source.info.moduleName);
    bindText(statement, 3, source.info.serialNumber);
    if (sqlite3_step(statement) != SQLITE_ROW) {
        setError();
        sqlite3_reset(statement);
        return false;
    }
    source.id = sqlite3_column_int64(statement, 0);
    return step(statement);
}

bool Database::getSourceView(const std::string &key, std::string &view) {
    view.clear();
    sqlite3_stmt *statement = prepare("SELECT view FROM sources WHERE key = ?1");
    if (!statement) {
        return false;
    }
    bindText(statement, 1, key);
    int err = sqlite3_step(statement);
    if (err == SQLITE_ROW) {
        view = getColumnText(statement, 0);
    }
    bool ok = err == SQLITE_ROW || err == SQLITE_DONE || setError();
    sqlite3_reset(statement);
    return ok;
}

bool Database::setSourceView(const std::string &key, const std::string &view) {
    sqlite3_stmt *statement = prepare("UPDATE sources SET view = ?2 WHERE key = ?1");
    if (!statement) {
        return false;
    }
    bindText(statement, 1, key);
    bindText(statement, 2, view);
    return step(statement);
}

bool Database::addField(Field &field) {
    sqlite3_stmt *statement = prepare(
        "INSERT INTO fields (source_id, name, unit, bits, channel, label, color) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)"
        " ON CONFLICT (source_id, name, unit, bits) DO UPDATE SET channel = ?5, label = ?6, color = ?7"
        " RETURNING id");
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, field.sourceId);
    bindText(statement, 2, field.info.name);
    sqlite3_bind_int(statement, 3, field.info.unit);
    sqlite3_bind_int(statement, 4, field.info.bits);
    sqlite3_bind_int(statement, 5, field.info.channel);
    bindText(statement, 6, field.info.label);
    bindText(statement, 7, field.info.color);
    if (sqlite3_step(statement) != SQLITE_ROW) {
        setError();
        sqlite3_reset(statement);
        return false;
    }
    field.id = sqlite3_column_int64(statement, 0);
    return step(statement);
}

bool Database::addEvent(const Event &event) {
    sqlite3_stmt *statement =
        prepare("INSERT INTO events (time, source_id, slot, channel, type, text, field, value) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8)");
    if (!statement) {
        return false;
    }
    sqlite3_bind_double(statement, 1, event.time);
    if (event.sourceId) {
        sqlite3_bind_int64(statement, 2, event.sourceId);
    }
    sqlite3_bind_int(statement, 3, event.slotIndex);
    sqlite3_bind_int(statement, 4, event.channelIndex);
    bindText(statement, 5, event.type);
    bindText(statement, 6, event.text);
    bindText(statement, 7, event.field);
    // NAN is stored as NULL
    sqlite3_bind_double(statement, 8, event.value);
    return step(statement);
}

bool Database::getSources(std::vector<Source> &sources) {
    sqlite3_stmt *statement = prepare("SELECT id, key, module_name, serial_number FROM sources ORDER BY id");
    if (!statement) {
        return false;
    }
    int err;
    while ((err = sqlite3_step(statement)) == SQLITE_ROW) {
        Source source;
        source.id = sqlite3_column_int64(statement, 0);
        source.key = getColumnText(statement, 1);
        source.info.moduleName = getColumnText(statement, 2);
        source.info.serialNumber = getColumnText(statement, 3);
        sources.push_back(source);
    }
    bool ok = err == SQLITE_DONE || setError();
    sqlite3_reset(statement);
    return ok;
}

bool Database::getFields(int64_t sourceId, std::vector<Field> &fields) {
    sqlite3_stmt *statement = prepare(
        "WITH f AS (SELECT id, name, unit, bits, channel, label, color,"
        " (SELECT min(from_time) FROM file_fields WHERE field_id = fields.id) AS first_time,"
        " coalesce((SELECT max(to_time) FROM file_fields WHERE field_id = fields.id), 0) AS last_time FROM fields"
        " WHERE source_id = ?1)"
        " SELECT id, name, unit, bits, channel, label, color, first_time, last_time FROM f"
        " ORDER BY EXISTS (SELECT 1 FROM f AS other WHERE other.name = f.name AND other.last_time > f.last_time), id");
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, sourceId);
    int err;
    while ((err = sqlite3_step(statement)) == SQLITE_ROW) {
        Field field;
        field.id = sqlite3_column_int64(statement, 0);
        field.sourceId = sourceId;
        getFieldInfo(statement, 1, field.info);
        field.firstTime = (int64_t)floor(sqlite3_column_double(statement, 7));
        field.lastTime = (int64_t)ceil(sqlite3_column_double(statement, 8));
        fields.push_back(field);
    }
    bool ok = err == SQLITE_DONE || setError();
    sqlite3_reset(statement);
    return ok;
}

static void getEvent(sqlite3_stmt *statement, Event &event) {
    event.time = sqlite3_column_double(statement, 0);
    event.sourceId = sqlite3_column_int64(statement, 1);
    event.sourceKey = getColumnText(statement, 2);
    event.slotIndex = sqlite3_column_int(statement, 3);
    event.channelIndex = sqlite3_column_int(statement, 4);
    event.type = getColumnText(statement, 5);
    event.text = getColumnText(statement, 6);
    event.field = getColumnText(statement, 7);
    event.value = sqlite3_column_type(statement, 8) == SQLITE_NULL ? NAN : sqlite3_column_double(statement, 8);
}

bool Database::getEvents(double from, double to, uint32_t count, uint32_t offset, std::vector<Event> &events,
                         const std::vector<std::string> &types) {
    bool newestFirst = from > to;
    sqlite3_stmt *statement = prepare(newestFirst ?
        "SELECT time, source_id, key, slot, channel, type, text, field, value FROM events LEFT JOIN sources ON sources.id = source_id"
        " WHERE time >= ?1 AND time < ?2 AND (?5 = '' OR instr(?5, ',' || type || ','))"
        " ORDER BY time DESC, events.id DESC LIMIT ?3 OFFSET ?4" :
        "SELECT time, source_id, key, slot, channel, type, text, field, value FROM events LEFT JOIN sources ON sources.id = source_id"
        " WHERE time >= ?1 AND time < ?2 AND (?5 = '' OR instr(?5, ',' || type || ','))"
        " ORDER BY time, events.id LIMIT ?3 OFFSET ?4");
    if (!statement) {
        return false;
    }
    sqlite3_bind_double(statement, 1, newestFirst ? to : from);
    sqlite3_bind_double(statement, 2, newestFirst ? from : to);
    sqlite3_bind_int64(statement, 3, count);
    sqlite3_bind_int64(statement, 4, offset);
    // ",TYPE1,TYPE2,", empty: all
    std::string list;
    for (const auto &type : types) {
        list += (list.empty() ? "," : "") + type + ",";
    }
    bindText(statement, 5, list);
    int err;
    while ((err = sqlite3_step(statement)) == SQLITE_ROW) {
        events.emplace_back();
        getEvent(statement, events.back());
    }
    bool ok = err == SQLITE_DONE || setError();
    sqlite3_reset(statement);
    return ok;
}

bool Database::getRuleEvents(int64_t sourceId, const std::string &rule, double from, double to, std::vector<Event> &events) {
    // the types as in the index events_detail, the text can have a reason after the name
#define RULE_EVENTS \
    " FROM events WHERE source_id = ?1 AND type IN ('DETAIL_STARTED', 'DETAIL_STOPPED')" \
    " AND (text = ?2 OR substr(text, 1, length(?2) + 2) = ?2 || ': ')"
    sqlite3_stmt *statement = prepare(
        "SELECT time, type" RULE_EVENTS
        " AND time >= coalesce((SELECT time" RULE_EVENTS " AND time <= ?3 ORDER BY time DESC LIMIT 1), ?3)"
        " AND time <= coalesce((SELECT time" RULE_EVENTS " AND time >= ?4 ORDER BY time LIMIT 1), ?4)"
        " ORDER BY time, id");
#undef RULE_EVENTS
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, sourceId);
    bindText(statement, 2, rule);
    sqlite3_bind_double(statement, 3, from);
    sqlite3_bind_double(statement, 4, to);
    int err;
    while ((err = sqlite3_step(statement)) == SQLITE_ROW) {
        events.emplace_back();
        events.back().time = sqlite3_column_double(statement, 0);
        events.back().type = (const char *)sqlite3_column_text(statement, 1);
        events.back().sourceId = sourceId;
    }
    bool ok = err == SQLITE_DONE || setError();
    sqlite3_reset(statement);
    return ok;
}

bool Database::getLastEvent(const char *type1, const char *type2, Event &event) {
    sqlite3_stmt *statement = prepare(
        "SELECT time, source_id, key, slot, channel, type, text, field, value FROM events LEFT JOIN sources ON sources.id = source_id"
        " WHERE type IN (?1, ?2) ORDER BY events.id DESC LIMIT 1");
    if (!statement) {
        return false;
    }
    bindText(statement, 1, type1);
    bindText(statement, 2, type2);
    bool found = sqlite3_step(statement) == SQLITE_ROW;
    if (found) {
        getEvent(statement, event);
    }
    sqlite3_reset(statement);
    return found;
}

double Database::getLastValue(int64_t sourceId, const char *type, const std::string &field) {
    sqlite3_stmt *statement =
        prepare("SELECT value FROM events WHERE source_id = ?1 AND field = ?2 AND field <> '' AND type = ?3 ORDER BY id DESC LIMIT 1");
    if (!statement) {
        return NAN;
    }
    sqlite3_bind_int64(statement, 1, sourceId);
    bindText(statement, 2, field);
    bindText(statement, 3, type);
    double value = NAN;
    if (sqlite3_step(statement) == SQLITE_ROW && sqlite3_column_type(statement, 0) != SQLITE_NULL) {
        value = sqlite3_column_double(statement, 0);
    }
    sqlite3_reset(statement);
    return value;
}

bool Database::run(const char *sql, int64_t id) {
    sqlite3_stmt *statement = prepare(sql);
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, id);
    return step(statement);
}

bool Database::deleteEvents(double from, double to, int64_t sourceId) {
    sqlite3_stmt *statement = prepare("DELETE FROM events WHERE time >= ?1 AND time < ?2 AND (?3 = 0 OR source_id = ?3)");
    if (!statement) {
        return false;
    }
    sqlite3_bind_double(statement, 1, from);
    sqlite3_bind_double(statement, 2, to);
    sqlite3_bind_int64(statement, 3, sourceId);
    return step(statement);
}

bool Database::deleteSource(int64_t sourceId) {
    return run("DELETE FROM files WHERE source_id = ?1", sourceId) && run("DELETE FROM rules WHERE source_id = ?1", sourceId) &&
        run("DELETE FROM default_rules WHERE source_id = ?1", sourceId) &&
        run("DELETE FROM events WHERE source_id = ?1", sourceId) && run("DELETE FROM fields WHERE source_id = ?1", sourceId) &&
        run("DELETE FROM sources WHERE id = ?1", sourceId);
}

////////////////////////////////////////////////////////////////////////////////

static const char *const GET_RULES =
    "SELECT name, fields, condition, period, before, after, keep, max_size FROM rules WHERE source_id = ?1 ORDER BY id";
static const char *const GET_DEFAULT_RULES =
    "SELECT name, fields, condition, period, before, after, keep, max_size FROM default_rules WHERE source_id = ?1 ORDER BY id";
static const char *const SET_RULE =
    "INSERT INTO rules (source_id, name, fields, condition, period, before, after, keep, max_size)"
    " VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9)"
    " ON CONFLICT (source_id, name) DO UPDATE SET fields = ?3, condition = ?4, period = ?5, before = ?6, after = ?7,"
    " keep = ?8, max_size = ?9";
static const char *const ADD_DEFAULT_RULE =
    "INSERT OR REPLACE INTO default_rules (source_id, name, fields, condition, period, before, after, keep, max_size)"
    " VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9)";

static std::vector<Rule>::iterator findRuleByName(std::vector<Rule> &rules, const std::string &name) {
    return std::find_if(rules.begin(), rules.end(), [&](const Rule &rule) { return rule.name == name; });
}

bool Database::getRules(int64_t sourceId, std::vector<Rule> &rules) {
    std::vector<Rule> changed;
    if (!readRules(GET_DEFAULT_RULES, sourceId, rules) || !readRules(GET_RULES, sourceId, changed)) {
        return false;
    }
    for (const auto &rule : changed) {
        auto found = findRuleByName(rules, rule.name);
        if (rule.fields.empty()) {
            // a deleted rule of the module
            if (found != rules.end()) {
                rules.erase(found);
            }
        } else if (found != rules.end()) {
            *found = rule;
        } else {
            rules.push_back(rule);
        }
    }
    return true;
}

bool Database::readRules(const char *sql, int64_t sourceId, std::vector<Rule> &rules) {
    sqlite3_stmt *statement = prepare(sql);
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, sourceId);
    int err;
    while ((err = sqlite3_step(statement)) == SQLITE_ROW) {
        Rule rule;
        rule.name = getColumnText(statement, 0);
        rule.fields = splitFields(getColumnText(statement, 1));
        rule.condition = getColumnText(statement, 2);
        rule.period = sqlite3_column_double(statement, 3);
        rule.before = sqlite3_column_double(statement, 4);
        rule.after = sqlite3_column_double(statement, 5);
        rule.keep = sqlite3_column_double(statement, 6);
        rule.maxSize = sqlite3_column_int64(statement, 7);
        rules.push_back(rule);
    }
    bool ok = err == SQLITE_DONE || setError();
    sqlite3_reset(statement);
    return ok;
}

bool Database::setRule(int64_t sourceId, const Rule &rule) {
    return writeRule(SET_RULE, sourceId, rule);
}

bool Database::setDefaultRules(int64_t sourceId, const std::vector<Rule> &rules) {
    bool ok = run("DELETE FROM default_rules WHERE source_id = ?1", sourceId);
    for (const auto &rule : rules) {
        ok = ok && writeRule(ADD_DEFAULT_RULE, sourceId, rule);
    }
    return ok;
}

bool Database::restoreDefaultRules(int64_t sourceId, bool &isChanged) {
    bool ok = run("DELETE FROM rules WHERE source_id = ?1", sourceId);
    isChanged = ok && sqlite3_changes(m_db) > 0;
    return ok;
}

bool Database::writeRule(const char *sql, int64_t sourceId, const Rule &rule) {
    sqlite3_stmt *statement = prepare(sql);
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, sourceId);
    bindText(statement, 2, rule.name);
    bindText(statement, 3, joinFields(rule.fields));
    bindText(statement, 4, rule.condition);
    sqlite3_bind_double(statement, 5, rule.period);
    sqlite3_bind_double(statement, 6, rule.before);
    sqlite3_bind_double(statement, 7, rule.after);
    sqlite3_bind_double(statement, 8, rule.keep);
    sqlite3_bind_int64(statement, 9, rule.maxSize);
    return step(statement);
}

bool Database::deleteRule(int64_t sourceId, const std::string &name) {
    std::vector<Rule> rules;
    std::vector<Rule> defaults;
    if (!getRules(sourceId, rules) || findRuleByName(rules, name) == rules.end() ||
        !readRules(GET_DEFAULT_RULES, sourceId, defaults)) {
        return false;
    }
    if (findRuleByName(defaults, name) != defaults.end()) {
        // the module has it again at the next start: marked, without fields
        Rule deleted;
        deleted.name = name;
        return setRule(sourceId, deleted);
    }

    sqlite3_stmt *statement = prepare("DELETE FROM rules WHERE source_id = ?1 AND name = ?2");
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, sourceId);
    bindText(statement, 2, name);
    return step(statement) && sqlite3_changes(m_db) > 0;
}

////////////////////////////////////////////////////////////////////////////////

bool Database::setFile(const DetailFile &file) {
    if (!m_db || !sqlite3_get_autocommit(m_db)) {
        // in a transaction of the caller
        return writeFile(file);
    }
    if (begin() && writeFile(file) && commit()) {
        return true;
    }
    rollback();
    return false;
}

bool Database::writeFile(const DetailFile &file) {
    sqlite3_stmt *statement = prepare(
        "INSERT INTO files (path, source_id, rule, from_time, to_time, size, recording_id) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)"
        " ON CONFLICT (path) DO UPDATE SET source_id = ?2, rule = ?3, from_time = ?4, to_time = ?5, size = ?6, recording_id = ?7");
    if (!statement) {
        return false;
    }
    bindText(statement, 1, file.path);
    sqlite3_bind_int64(statement, 2, file.sourceId);
    bindText(statement, 3, file.rule);
    sqlite3_bind_double(statement, 4, file.from);
    sqlite3_bind_double(statement, 5, file.to);
    sqlite3_bind_int64(statement, 6, (int64_t)file.size);
    sqlite3_bind_int64(statement, 7, file.recordingId);
    if (!step(statement)) {
        return false;
    }

    statement = prepare("DELETE FROM file_fields WHERE path = ?1");
    if (!statement) {
        return false;
    }
    bindText(statement, 1, file.path);
    bool ok = step(statement);
    for (const auto &fileField : file.fields) {
        Field field;
        field.sourceId = file.sourceId;
        field.info = fileField.info;
        ok = ok && addField(field);
        statement = ok ? prepare("INSERT INTO file_fields (path, field_id, from_time, to_time, period, has_ranges) VALUES (?1, ?2, ?3, ?4, ?5, ?6)") :
                         nullptr;
        if (!statement) {
            return false;
        }
        bindText(statement, 1, file.path);
        sqlite3_bind_int64(statement, 2, field.id);
        sqlite3_bind_double(statement, 3, fileField.from);
        sqlite3_bind_double(statement, 4, fileField.to);
        sqlite3_bind_double(statement, 5, fileField.period);
        sqlite3_bind_int(statement, 6, fileField.hasRanges);
        ok = step(statement);
    }
    return ok;
}

bool Database::deleteFile(const std::string &path) {
    sqlite3_stmt *statement = prepare("DELETE FROM files WHERE path = ?1");
    if (!statement) {
        return false;
    }
    bindText(statement, 1, path);
    return step(statement);
}

bool Database::getFiles(int64_t sourceId, double from, double to, std::vector<DetailFile> &files) {
    sqlite3_stmt *statement = prepare(
        "SELECT source_id, rule, path, from_time, to_time, size, recording_id,"
        " EXISTS (SELECT 1 FROM file_fields WHERE file_fields.path = files.path) FROM files"
        " WHERE (?1 = 0 OR source_id = ?1) AND to_time > ?2 AND from_time < ?3 ORDER BY from_time");
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, sourceId);
    sqlite3_bind_double(statement, 2, from);
    sqlite3_bind_double(statement, 3, to);
    return readFiles(statement, files);
}

bool Database::getFieldFiles(int64_t sourceId, const FieldInfo &info, double from, double to, std::vector<DetailFile> &files) {
    sqlite3_stmt *statement = prepare(
        "SELECT source_id, rule, files.path, files.from_time, files.to_time, size, recording_id, 1,"
        " file_fields.from_time, file_fields.to_time, period, has_ranges"
        " FROM file_fields JOIN files ON files.path = file_fields.path"
        " WHERE field_id = (SELECT id FROM fields WHERE source_id = ?1 AND name = ?2 AND unit = ?3 AND bits = ?4)"
        " AND file_fields.to_time > ?5 AND file_fields.from_time < ?6 ORDER BY file_fields.from_time");
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, sourceId);
    bindText(statement, 2, info.name);
    sqlite3_bind_int(statement, 3, info.unit);
    sqlite3_bind_int(statement, 4, info.bits);
    sqlite3_bind_double(statement, 5, from);
    sqlite3_bind_double(statement, 6, to);
    size_t first = files.size();
    if (!readFiles(statement, files)) {
        return false;
    }
    for (size_t i = first; i < files.size(); i++) {
        files[i].fields[0].info = info;
    }
    return true;
}

bool Database::getRecordingFiles(int64_t recordingId, std::vector<DetailFile> &files) {
    sqlite3_stmt *statement = prepare(
        "SELECT source_id, rule, path, from_time, to_time, size, recording_id,"
        " EXISTS (SELECT 1 FROM file_fields WHERE file_fields.path = files.path) FROM files"
        " WHERE recording_id = ?1 AND recording_id <> 0 ORDER BY from_time");
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, recordingId);
    return readFiles(statement, files);
}

bool Database::readFiles(sqlite3_stmt *statement, std::vector<DetailFile> &files) {
    int err;
    while ((err = sqlite3_step(statement)) == SQLITE_ROW) {
        DetailFile file;
        file.sourceId = sqlite3_column_int64(statement, 0);
        file.rule = getColumnText(statement, 1);
        file.path = getColumnText(statement, 2);
        file.from = sqlite3_column_double(statement, 3);
        file.to = sqlite3_column_double(statement, 4);
        file.size = (uint64_t)sqlite3_column_int64(statement, 5);
        file.recordingId = sqlite3_column_int64(statement, 6);
        file.areFieldsKnown = sqlite3_column_int(statement, 7) != 0;
        if (sqlite3_column_count(statement) > 8) {
            file.fields.push_back({ {}, sqlite3_column_double(statement, 8), sqlite3_column_double(statement, 9), sqlite3_column_double(statement, 10),
                                    sqlite3_column_int(statement, 11) != 0 });
        }
        files.push_back(file);
    }
    bool ok = err == SQLITE_DONE || setError();
    sqlite3_reset(statement);
    return ok;
}

////////////////////////////////////////////////////////////////////////////////

bool Database::addRecording(Recording &recording) {
    sqlite3_stmt *statement = prepare(
        "INSERT INTO recordings (id, name, comment, state, from_time, to_time, trigger_time, period, dlog_file)"
        " VALUES (nullif(?1, 0), ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9)");
    if (!statement) {
        return false;
    }
    bindRecording(statement, recording);
    if (!step(statement)) {
        return false;
    }
    recording.id = sqlite3_last_insert_rowid(m_db);

    for (size_t i = 0; i < recording.columns.size(); i++) {
        statement = prepare("INSERT INTO recording_columns (recording_id, position, field_id, bit) VALUES (?1, ?2, ?3, ?4)");
        if (!statement) {
            return false;
        }
        sqlite3_bind_int64(statement, 1, recording.id);
        sqlite3_bind_int64(statement, 2, (int64_t)i);
        sqlite3_bind_int64(statement, 3, recording.columns[i].fieldId);
        sqlite3_bind_int(statement, 4, recording.columns[i].bit);
        if (!step(statement)) {
            return false;
        }
    }
    return true;
}

bool Database::setRecording(const Recording &recording) {
    sqlite3_stmt *statement = prepare(
        "UPDATE recordings SET name = ?2, comment = ?3, state = ?4, from_time = ?5, to_time = ?6, trigger_time = ?7, period = ?8,"
        " dlog_file = ?9"
        " WHERE id = ?1");
    if (!statement) {
        return false;
    }
    bindRecording(statement, recording);
    return step(statement);
}

bool Database::deleteRecording(int64_t id) {
    // (the columns: ON DELETE CASCADE)
    return run("DELETE FROM files WHERE recording_id = ?1 AND recording_id <> 0", id) &&
        run("DELETE FROM recordings WHERE id = ?1", id) && sqlite3_changes(m_db) > 0;
}

bool Database::clearRecordingFile(const std::string &filePath) {
    sqlite3_stmt *statement = prepare("UPDATE recordings SET dlog_file = '' WHERE dlog_file = ?1");
    if (!statement) {
        return false;
    }
    bindText(statement, 1, filePath);
    return step(statement);
}

bool Database::moveRecordingFiles(const std::string &from, const std::string &to) {
    sqlite3_stmt *statement = prepare(
        "UPDATE recordings SET dlog_file = ?2 || substr(dlog_file, length(?1) + 1)"
        " WHERE dlog_file = ?1 OR substr(dlog_file, 1, length(?1) + 1) = ?1 || '/'");
    if (!statement) {
        return false;
    }
    bindText(statement, 1, from);
    bindText(statement, 2, to);
    return step(statement);
}

bool Database::getRecordingView(int64_t id, std::string &view) {
    view.clear();
    sqlite3_stmt *statement = prepare("SELECT view FROM recordings WHERE id = ?1");
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, id);
    int err = sqlite3_step(statement);
    if (err == SQLITE_ROW) {
        view = getColumnText(statement, 0);
    }
    bool ok = err == SQLITE_ROW || err == SQLITE_DONE || setError();
    sqlite3_reset(statement);
    return ok;
}

bool Database::setRecordingView(int64_t id, const std::string &view) {
    sqlite3_stmt *statement = prepare("UPDATE recordings SET view = ?2 WHERE id = ?1");
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, id);
    bindText(statement, 2, view);
    return step(statement);
}

bool Database::getRecordings(std::vector<Recording> &recordings, int64_t id) {
    sqlite3_stmt *statement = prepare(
        "SELECT id, name, comment, state, from_time, to_time, trigger_time, period,"
        " (SELECT total(size) FROM files WHERE recording_id = recordings.id AND recording_id <> 0), dlog_file"
        " FROM recordings WHERE ?1 = 0 OR id = ?1 ORDER BY id DESC");
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, id);
    int err;
    while ((err = sqlite3_step(statement)) == SQLITE_ROW) {
        Recording recording;
        recording.id = sqlite3_column_int64(statement, 0);
        recording.name = getColumnText(statement, 1);
        recording.comment = getColumnText(statement, 2);
        recording.state = (RecordingState)sqlite3_column_int(statement, 3);
        recording.from = sqlite3_column_double(statement, 4);
        recording.to = sqlite3_column_double(statement, 5);
        recording.triggerTime = sqlite3_column_double(statement, 6);
        recording.period = sqlite3_column_double(statement, 7);
        recording.size = (uint64_t)sqlite3_column_double(statement, 8);
        recording.filePath = getColumnText(statement, 9);
        recordings.push_back(recording);
    }
    bool ok = err == SQLITE_DONE || setError();
    sqlite3_reset(statement);
    for (auto &recording : recordings) {
        ok = ok && readColumns(recording);
    }
    return ok;
}

bool Database::readColumns(Recording &recording) {
    sqlite3_stmt *statement = prepare(
        "SELECT field_id, bit, key, module_name, serial_number, name, unit, bits, channel, label, color FROM recording_columns"
        " JOIN fields ON fields.id = field_id JOIN sources ON sources.id = source_id WHERE recording_id = ?1 ORDER BY position");
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, recording.id);
    int err;
    while ((err = sqlite3_step(statement)) == SQLITE_ROW) {
        RecordingColumn column;
        column.fieldId = sqlite3_column_int64(statement, 0);
        column.bit = sqlite3_column_int(statement, 1);
        column.sourceKey = getColumnText(statement, 2);
        column.source.moduleName = getColumnText(statement, 3);
        column.source.serialNumber = getColumnText(statement, 4);
        getFieldInfo(statement, 5, column.info);
        recording.columns.push_back(column);
    }
    bool ok = err == SQLITE_DONE || setError();
    sqlite3_reset(statement);
    return ok;
}

bool Database::hasRecordings(int64_t sourceId) {
    sqlite3_stmt *statement = prepare(
        "SELECT 1 FROM recording_columns JOIN fields ON fields.id = field_id WHERE source_id = ?1 LIMIT 1");
    if (!statement) {
        return false;
    }
    sqlite3_bind_int64(statement, 1, sourceId);
    bool found = sqlite3_step(statement) == SQLITE_ROW;
    sqlite3_reset(statement);
    return found;
}

////////////////////////////////////////////////////////////////////////////////

bool Database::getProtectedRanges(std::vector<ProtectedRange> &ranges) {
    sqlite3_stmt *statement = prepare("SELECT from_time, to_time, text FROM protected ORDER BY from_time");
    if (!statement) {
        return false;
    }
    int err;
    while ((err = sqlite3_step(statement)) == SQLITE_ROW) {
        ranges.push_back({ sqlite3_column_double(statement, 0), sqlite3_column_double(statement, 1), getColumnText(statement, 2) });
    }
    bool ok = err == SQLITE_DONE || setError();
    sqlite3_reset(statement);
    return ok;
}

bool Database::addProtectedRange(const ProtectedRange &range) {
    sqlite3_stmt *statement = prepare(
        "INSERT INTO protected (from_time, to_time, text) VALUES (?1, ?2, ?3)"
        " ON CONFLICT (from_time, to_time) DO UPDATE SET text = ?3");
    if (!statement) {
        return false;
    }
    sqlite3_bind_double(statement, 1, range.from);
    sqlite3_bind_double(statement, 2, range.to);
    bindText(statement, 3, range.text);
    return step(statement);
}

bool Database::deleteProtectedRange(double from, double to) {
    sqlite3_stmt *statement = prepare("DELETE FROM protected WHERE from_time = ?1 AND to_time = ?2");
    if (!statement) {
        return false;
    }
    sqlite3_bind_double(statement, 1, from);
    sqlite3_bind_double(statement, 2, to);
    return step(statement) && sqlite3_changes(m_db) > 0;
}

double Database::getSetting(const char *name, double defaultValue) {
    sqlite3_stmt *statement = prepare("SELECT value FROM settings WHERE name = ?1");
    if (!statement) {
        return defaultValue;
    }
    bindText(statement, 1, name);
    double value = sqlite3_step(statement) == SQLITE_ROW ? sqlite3_column_double(statement, 0) : defaultValue;
    sqlite3_reset(statement);
    return value;
}

bool Database::setSetting(const char *name, double value) {
    sqlite3_stmt *statement = prepare("INSERT OR REPLACE INTO settings (name, value) VALUES (?1, ?2)");
    if (!statement) {
        return false;
    }
    bindText(statement, 1, name);
    sqlite3_bind_double(statement, 2, value);
    return step(statement);
}

} // namespace history
} // namespace eez
