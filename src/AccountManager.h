#pragma once
#include <functional>
#include "Common.h"
#include "Database.h"
#include "third_party/webview2/WebView2.h"

namespace cimium {

class AccountManager {
public:
    explicit AccountManager(Database& db) : db_(db) {}

    // JavaScript injected into every Google/YouTube document to discover accounts
    // shown in Google's own account chooser and account menu.
    static std::wstring DiscoveryScript();

    // True if a postMessage payload came from a Google/YouTube origin.
    static bool IsTrustedOrigin(std::wstring_view source);

    // Parses a JSON message {"type":"cimium:accounts","accounts":[...]} and stores accounts.
    size_t HandleWebMessage(std::wstring_view source, std::wstring_view json);

    // Reads the ACCOUNT_CHOOSER cookie (base64-encoded Google account list) asynchronously.
    void RefreshFromCookiesAsync(ICoreWebView2CookieManager* cookieManager,
                                 std::function<void(size_t)> onDone);

    // URLs that let Google itself present/switch/add accounts in the shared session.
    static std::string AccountChooserUrl(const std::string& email, const std::string& continueUrl);
    static std::string AddAccountUrl(const std::string& continueUrl);
    static std::string SignOutUrl();

    // Clears cookies returned for Google-family domains, leaving other sites intact.
    static void ClearGoogleCookiesAsync(ICoreWebView2* webview, std::function<void()> onDone);

private:
    Database& db_;
    static bool ParseJsonString(std::string_view json, std::string_view key, std::string& out);
    static std::vector<Database::Account> ParseAccountsMessage(std::string_view json);
    static std::vector<std::string> DecodeChooserCookie(std::string_view value);
};

} // namespace cimium
