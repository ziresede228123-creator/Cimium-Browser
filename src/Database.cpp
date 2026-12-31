#include "Database.h"

#include <utility>

namespace cimium {

namespace {
struct Stmt {
    sqlite3_stmt* s = nullptr;
    Stmt(sqlite3* db, const char* sql) { sqlite3_prepare_v2(db, sql, -1, &s, nullptr); }
    ~Stmt() { if (s) sqlite3_finalize(s); }
    explicit operator bool() const { return s != nullptr; }
};

void BindText(sqlite3_stmt* s, int idx, const std::string& v) {
    sqlite3_bind_text(s, idx, v.data(), static_cast<int>(v.size()), SQLITE_TRANSIENT);
}
std::string ColText(sqlite3_stmt* s, int idx) {
    const unsigned char* p = sqlite3_column_text(s, idx);
    return p ? reinterpret_cast<const char*>(p) : "";
}
} // namespace

Database::~Database() { if (db_) sqlite3_close(db_); }

bool Database::Exec(const char* sql) const {
    if (!db_) return false;
    char* err = nullptr;
    if (sqlite3_exec(db_, sql, nullptr, nullptr, &err) != SQLITE_OK) {
        if (err) sqlite3_free(err);
        return false;
    }
    return true;
}

bool Database::Open(const std::filesystem::path& path) {
    std::filesystem::create_directories(path.parent_path());
    const std::string utf8Path = WideToUtf8(path.wstring());
    if (sqlite3_open(utf8Path.c_str(), &db_) != SQLITE_OK) {
        if (db_) { sqlite3_close(db_); db_ = nullptr; }
        return false;
    }
    sqlite3_busy_timeout(db_, 3000);
    const bool schemaOk = Exec(R"SQL(
        PRAGMA journal_mode = WAL;
        CREATE TABLE IF NOT EXISTS settings (key TEXT PRIMARY KEY, value TEXT NOT NULL);
        CREATE TABLE IF NOT EXISTS accounts (
            email TEXT PRIMARY KEY, name TEXT, avatar_url TEXT, source TEXT,
            first_seen INTEGER, last_seen INTEGER);
        CREATE TABLE IF NOT EXISTS proxies (
            id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT, scheme TEXT,
            host TEXT, port INTEGER, username TEXT, password TEXT,
            bypass TEXT, enabled INTEGER DEFAULT 0);
        CREATE TABLE IF NOT EXISTS bookmarks (
            id INTEGER PRIMARY KEY AUTOINCREMENT, title TEXT, url TEXT UNIQUE, created INTEGER);
        CREATE TABLE IF NOT EXISTS history (
            id INTEGER PRIMARY KEY AUTOINCREMENT, title TEXT, url TEXT UNIQUE,
            visited INTEGER, visits INTEGER DEFAULT 1);
        CREATE TABLE IF NOT EXISTS session (pos INTEGER PRIMARY KEY, url TEXT NOT NULL);
    )SQL");
    if (!schemaOk) {
        sqlite3_close(db_);
        db_ = nullptr;
        return false;
    }
    return true;
}

std::string Database::GetSetting(const std::string& key, const std::string& fallback) const {
    Stmt st(db_, "SELECT value FROM settings WHERE key = ?1;");
    if (!st) return fallback;
    BindText(st.s, 1, key);
    if (sqlite3_step(st.s) == SQLITE_ROW) return ColText(st.s, 0);
    return fallback;
}

void Database::SetSetting(const std::string& key, const std::string& value) {
    Stmt st(db_, "INSERT INTO settings(key,value) VALUES(?1,?2) ON CONFLICT(key) DO UPDATE SET value=excluded.value;");
    if (!st) return;
    BindText(st.s, 1, key);
    BindText(st.s, 2, value);
    sqlite3_step(st.s);
}

int Database::GetSettingInt(const std::string& key, int fallback) const {
    try { return std::stoi(GetSetting(key, std::to_string(fallback))); }
    catch (...) { return fallback; }
}

void Database::SetSettingInt(const std::string& key, int value) { SetSetting(key, std::to_string(value)); }

bool Database::GetSettingBool(const std::string& key, bool fallback) const {
    return GetSettingInt(key, fallback ? 1 : 0) != 0;
}

void Database::SetSettingBool(const std::string& key, bool value) { SetSettingInt(key, value ? 1 : 0); }

std::vector<Database::Account> Database::Accounts() const {
    std::vector<Account> out;
    Stmt st(db_, "SELECT email,name,avatar_url,source,first_seen,last_seen FROM accounts ORDER BY last_seen DESC;");
    if (!st) return out;
    while (sqlite3_step(st.s) == SQLITE_ROW) {
        Account a;
        a.email = ColText(st.s, 0);
        a.name = ColText(st.s, 1);
        a.avatar_url = ColText(st.s, 2);
        a.source = ColText(st.s, 3);
        a.first_seen = sqlite3_column_int64(st.s, 4);
        a.last_seen = sqlite3_column_int64(st.s, 5);
        out.push_back(std::move(a));
    }
    return out;
}

void Database::UpsertAccount(const Account& a) {
    if (a.email.empty() || !Contains(a.email, "@")) return;
    const int64_t now = NowEpoch();
    Stmt st(db_, R"SQL(
        INSERT INTO accounts(email,name,avatar_url,source,first_seen,last_seen)
        VALUES(?1,?2,?3,?4,?5,?6)
        ON CONFLICT(email) DO UPDATE SET
            name = CASE WHEN excluded.name <> '' THEN excluded.name ELSE accounts.name END,
            avatar_url = CASE WHEN excluded.avatar_url <> '' THEN excluded.avatar_url ELSE accounts.avatar_url END,
            source = excluded.source, last_seen = excluded.last_seen;
    )SQL");
    if (!st) return;
    BindText(st.s, 1, ToLowerAscii(a.email));
    BindText(st.s, 2, a.name);
    BindText(st.s, 3, a.avatar_url);
    BindText(st.s, 4, a.source);
    sqlite3_bind_int64(st.s, 5, a.first_seen ? a.first_seen : now);
    sqlite3_bind_int64(st.s, 6, now);
    sqlite3_step(st.s);
}

void Database::DeleteAccount(const std::string& email) {
    Stmt st(db_, "DELETE FROM accounts WHERE email = ?1;");
    if (!st) return;
    BindText(st.s, 1, ToLowerAscii(email));
    sqlite3_step(st.s);
}

void Database::ClearAccounts() { Exec("DELETE FROM accounts;"); }

std::vector<Database::Proxy> Database::Proxies() const {
    std::vector<Proxy> out;
    Stmt st(db_, "SELECT id,name,scheme,host,port,username,password,bypass,enabled FROM proxies ORDER BY id;");
    if (!st) return out;
    while (sqlite3_step(st.s) == SQLITE_ROW) {
        Proxy p;
        p.id = sqlite3_column_int(st.s, 0);
        p.name = ColText(st.s, 1);
        p.scheme = ColText(st.s, 2);
        p.host = ColText(st.s, 3);
        p.port = sqlite3_column_int(st.s, 4);
        p.username = ColText(st.s, 5);
        p.password = ColText(st.s, 6);
        p.bypass = ColText(st.s, 7);
        p.enabled = sqlite3_column_int(st.s, 8) != 0;
        out.push_back(std::move(p));
    }
    return out;
}

int Database::AddProxy(const Proxy& p) {
    Stmt st(db_, "INSERT INTO proxies(name,scheme,host,port,username,password,bypass,enabled) VALUES(?1,?2,?3,?4,?5,?6,?7,?8);");
    if (!st) return 0;
    BindText(st.s, 1, p.name);
    BindText(st.s, 2, p.scheme);
    BindText(st.s, 3, p.host);
    sqlite3_bind_int(st.s, 4, p.port);
    BindText(st.s, 5, p.username);
    BindText(st.s, 6, p.password);
    BindText(st.s, 7, p.bypass);
    sqlite3_bind_int(st.s, 8, p.enabled ? 1 : 0);
    if (sqlite3_step(st.s) != SQLITE_DONE) return 0;
    return static_cast<int>(sqlite3_last_insert_rowid(db_));
}

void Database::UpdateProxy(const Proxy& p) {
    Stmt st(db_, "UPDATE proxies SET name=?2,scheme=?3,host=?4,port=?5,username=?6,password=?7,bypass=?8,enabled=?9 WHERE id=?1;");
    if (!st) return;
    sqlite3_bind_int(st.s, 1, p.id);
    BindText(st.s, 2, p.name);
    BindText(st.s, 3, p.scheme);
    BindText(st.s, 4, p.host);
    sqlite3_bind_int(st.s, 5, p.port);
    BindText(st.s, 6, p.username);
    BindText(st.s, 7, p.password);
    BindText(st.s, 8, p.bypass);
    sqlite3_bind_int(st.s, 9, p.enabled ? 1 : 0);
    sqlite3_step(st.s);
}

void Database::DeleteProxy(int id) {
    Stmt st(db_, "DELETE FROM proxies WHERE id = ?1;");
    if (!st) return;
    sqlite3_bind_int(st.s, 1, id);
    sqlite3_step(st.s);
}

std::optional<Database::Proxy> Database::ActiveProxy() const {
    for (auto& p : Proxies()) if (p.enabled) return p;
    return std::nullopt;
}

void Database::SetActiveProxy(int id) {
    Exec("UPDATE proxies SET enabled = 0;");
    if (id > 0) {
        Stmt st(db_, "UPDATE proxies SET enabled = 1 WHERE id = ?1;");
        if (st) { sqlite3_bind_int(st.s, 1, id); sqlite3_step(st.s); }
    }
}

std::vector<Database::Bookmark> Database::Bookmarks() const {
    std::vector<Bookmark> out;
    Stmt st(db_, "SELECT id,title,url,created FROM bookmarks ORDER BY id DESC;");
    if (!st) return out;
    while (sqlite3_step(st.s) == SQLITE_ROW) {
        out.push_back({sqlite3_column_int(st.s, 0), ColText(st.s, 1), ColText(st.s, 2), sqlite3_column_int64(st.s, 3)});
    }
    return out;
}

void Database::AddBookmark(const std::string& title, const std::string& url) {
    Stmt st(db_, "INSERT INTO bookmarks(title,url,created) VALUES(?1,?2,?3) ON CONFLICT(url) DO UPDATE SET title=excluded.title;");
    if (!st) return;
    BindText(st.s, 1, title.empty() ? url : title);
    BindText(st.s, 2, url);
    sqlite3_bind_int64(st.s, 3, NowEpoch());
    sqlite3_step(st.s);
}

void Database::DeleteBookmark(int id) {
    Stmt st(db_, "DELETE FROM bookmarks WHERE id = ?1;");
    if (!st) return;
    sqlite3_bind_int(st.s, 1, id);
    sqlite3_step(st.s);
}

bool Database::IsBookmarked(const std::string& url) const {
    Stmt st(db_, "SELECT 1 FROM bookmarks WHERE url = ?1;");
    if (!st) return false;
    BindText(st.s, 1, url);
    return sqlite3_step(st.s) == SQLITE_ROW;
}

int Database::BookmarkId(const std::string& url) const {
    Stmt st(db_, "SELECT id FROM bookmarks WHERE url = ?1;");
    if (!st) return 0;
    BindText(st.s, 1, url);
    return sqlite3_step(st.s) == SQLITE_ROW ? sqlite3_column_int(st.s, 0) : 0;
}

std::vector<Database::HistoryEntry> Database::History(int limit) const {
    std::vector<HistoryEntry> out;
    Stmt st(db_, "SELECT id,title,url,visited,visits FROM history ORDER BY visited DESC LIMIT ?1;");
    if (!st) return out;
    sqlite3_bind_int(st.s, 1, limit);
    while (sqlite3_step(st.s) == SQLITE_ROW) {
        out.push_back({sqlite3_column_int(st.s, 0), ColText(st.s, 1), ColText(st.s, 2),
                       sqlite3_column_int64(st.s, 3), sqlite3_column_int(st.s, 4)});
    }
    return out;
}

void Database::AddHistory(const std::string& title, const std::string& url) {
    if (StartsWith(url, "about:") || Contains(url, "accounts.google.com") || url.empty()) return;
    Stmt st(db_, R"SQL(
        INSERT INTO history(title,url,visited,visits) VALUES(?1,?2,?3,1)
        ON CONFLICT(url) DO UPDATE SET title=excluded.title, visited=excluded.visited, visits=history.visits+1;
    )SQL");
    if (!st) return;
    BindText(st.s, 1, title.empty() ? url : title);
    BindText(st.s, 2, url);
    sqlite3_bind_int64(st.s, 3, NowEpoch());
    sqlite3_step(st.s);
}

void Database::ClearHistory() { Exec("DELETE FROM history;"); }

std::vector<std::string> Database::SessionUrls() const {
    std::vector<std::string> out;
    Stmt st(db_, "SELECT url FROM session ORDER BY pos;");
    if (!st) return out;
    while (sqlite3_step(st.s) == SQLITE_ROW) out.push_back(ColText(st.s, 0));
    return out;
}

void Database::SaveSessionUrls(const std::vector<std::string>& urls) {
    Exec("DELETE FROM session;");
    Stmt st(db_, "INSERT INTO session(pos,url) VALUES(?1,?2);");
    if (!st) return;
    int pos = 0;
    for (const auto& u : urls) {
        sqlite3_bind_int(st.s, 1, pos++);
        BindText(st.s, 2, u);
        sqlite3_step(st.s);
        sqlite3_reset(st.s);
        sqlite3_clear_bindings(st.s);
    }
}

} // namespace cimium
