#pragma once
#include "Common.h"
#include "third_party/sqlite3/sqlite3.h"
#include <optional>

namespace cimium {

class Database {
public:
    struct Account {
        std::string email;
        std::string name;
        std::string avatar_url;
        std::string source;
        int64_t first_seen = 0;
        int64_t last_seen = 0;
    };

    struct Proxy {
        int id = 0;
        std::string name;
        std::string scheme = "direct"; // direct | system | http | https | socks5
        std::string host;
        int port = 0;
        std::string username;
        std::string password;
        std::string bypass;
        bool enabled = false;
    };

    struct Bookmark {
        int id = 0;
        std::string title;
        std::string url;
        int64_t created = 0;
    };

    struct HistoryEntry {
        int id = 0;
        std::string title;
        std::string url;
        int64_t visited = 0;
        int visits = 0;
    };

    Database() = default;
    ~Database();
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    bool Open(const std::filesystem::path& path);
    sqlite3* Handle() const { return db_; }

    // Settings
    std::string GetSetting(const std::string& key, const std::string& fallback = "") const;
    void SetSetting(const std::string& key, const std::string& value);
    int GetSettingInt(const std::string& key, int fallback = 0) const;
    void SetSettingInt(const std::string& key, int value);
    bool GetSettingBool(const std::string& key, bool fallback = false) const;
    void SetSettingBool(const std::string& key, bool value);

    // Google accounts discovered from the shared WebView2 profile
    std::vector<Account> Accounts() const;
    void UpsertAccount(const Account& a);
    void DeleteAccount(const std::string& email);
    void ClearAccounts();

    // Proxy profiles
    std::vector<Proxy> Proxies() const;
    int AddProxy(const Proxy& p);
    void UpdateProxy(const Proxy& p);
    void DeleteProxy(int id);
    std::optional<Proxy> ActiveProxy() const;
    void SetActiveProxy(int id); // -1 => direct / system, no custom proxy active

    // Bookmarks
    std::vector<Bookmark> Bookmarks() const;
    void AddBookmark(const std::string& title, const std::string& url);
    void DeleteBookmark(int id);
    bool IsBookmarked(const std::string& url) const;
    int BookmarkId(const std::string& url) const;

    // History
    std::vector<HistoryEntry> History(int limit = 200) const;
    void AddHistory(const std::string& title, const std::string& url);
    void ClearHistory();

    // Session tabs (for "restore last session")
    std::vector<std::string> SessionUrls() const;
    void SaveSessionUrls(const std::vector<std::string>& urls);

private:
    sqlite3* db_ = nullptr;
    bool Exec(const char* sql) const;
};

} // namespace cimium
