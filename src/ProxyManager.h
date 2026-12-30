#pragma once
#include "Common.h"
#include "Database.h"

namespace cimium {

class ProxyManager {
public:
    // Builds WebView2 AdditionalBrowserArguments for the chosen proxy profile.
    // Note: WebView2 reads proxy flags at environment creation time, so changing
    // the proxy requires recreating the WebView2 environment (cimium does this
    // automatically while keeping the same persistent user data folder).
    static std::wstring BuildBrowserArguments(const std::optional<Database::Proxy>& proxy,
                                              bool ignoreTlsErrors);

    static std::string Validate(Database::Proxy& p); // returns empty string on success
    static std::string Describe(const std::optional<Database::Proxy>& proxy);
    static bool ChallengeMatchesProxy(std::wstring_view challengeUri, const Database::Proxy& proxy);
    static bool TestTcp(const Database::Proxy& proxy, std::string& error);
};

} // namespace cimium
