#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include "ProxyManager.h"

namespace cimium {

std::wstring ProxyManager::BuildBrowserArguments(const std::optional<Database::Proxy>& proxy,
                                                 bool ignoreTlsErrors) {
    // Keep Chromium's normal background throttling enabled; cimium additionally
    // uses TrySuspend for inactive tabs instead of disabling power savings.
    std::wstring args;
    if (ignoreTlsErrors) {
        args += L" --ignore-certificate-errors";
    }

    if (!proxy) {
        args += L" --no-proxy-server";
        return args;
    }

    const std::string scheme = ToLowerAscii(proxy->scheme);
    if (scheme == "system") {
        args += L" --use-system-proxy-resolver";
        if (!proxy->bypass.empty()) {
            std::string bypass = proxy->bypass;
            for (char& c : bypass) if (c == ',') c = ';';
            args += L" --proxy-bypass-list=\"" + Utf8ToWide(bypass) + L"\"";
        }
        return args;
    }
    if (scheme == "direct" || proxy->host.empty()) {
        args += L" --no-proxy-server";
        return args;
    }

    // Do not put proxy credentials in AdditionalBrowserArguments: they would
    // be visible in process command lines. The authentication event supplies
    // them directly to WebView2 instead.
    std::string server = scheme + "://" + proxy->host;
    if (proxy->port > 0) server += ":" + std::to_string(proxy->port);

    args += L" --proxy-server=\"" + Utf8ToWide(server) + L"\"";
    if (!proxy->bypass.empty()) {
        std::string bypass = proxy->bypass;
        for (char& c : bypass) if (c == ',') c = ';';
        args += L" --proxy-bypass-list=\"" + Utf8ToWide(bypass) + L"\"";
    }
    return args;
}

std::string ProxyManager::Validate(Database::Proxy& p) {
    p.name = Trim(p.name);
    p.scheme = ToLowerAscii(Trim(p.scheme));
    p.host = Trim(p.host);
    p.username = Trim(p.username);
    p.bypass = Trim(p.bypass);
    if (p.name.empty()) p.name = p.host.empty() ? std::string("Без прокси") : p.host;
    if (p.scheme == "direct" || p.scheme == "system") {
        p.host.clear(); p.port = 0; p.username.clear(); p.password.clear();
        return {};
    }
    if (p.scheme != "http" && p.scheme != "https" && p.scheme != "socks5")
        return "Тип прокси должен быть direct, system, http, https или socks5";
    if (p.host.empty()) return "Укажите адрес прокси-сервера";
    if (Contains(p.host, "://")) return "Укажите только хост без схемы (схема выбирается отдельно)";
    if (p.host.find_first_of(" \t\r\n/@?#;\"\\") != std::string::npos)
        return "В адресе прокси не должно быть пробелов, слэшей, @, ; или кавычек";
    if (p.host.find(':') != std::string::npos)
        return "Укажите хост без порта; порт задаётся отдельным полем";
    if (p.port < 1 || p.port > 65535) return "Порт должен быть от 1 до 65535";
    if (p.bypass.find_first_of("\r\n\"\\") != std::string::npos)
        return "В bypass-списке не должно быть кавычек, слэшей или переводов строки";
    return {};
}

std::string ProxyManager::Describe(const std::optional<Database::Proxy>& proxy) {
    if (!proxy) return "Прямое соединение";
    if (proxy->scheme == "system") return "Системный прокси";
    if (proxy->scheme == "direct" || proxy->host.empty()) return "Прямое соединение";
    return proxy->scheme + "://" + proxy->host + ":" + std::to_string(proxy->port);
}

bool ProxyManager::ChallengeMatchesProxy(std::wstring_view challengeUri, const Database::Proxy& proxy) {
    if (proxy.host.empty()) return false;
    const std::string uri = WideToUtf8(challengeUri);
    const std::string host = ToLowerAscii(HostOf(uri));
    if (host.empty() || host != ToLowerAscii(proxy.host)) return false;
    if (proxy.port <= 0) return true;

    // Compare the authority's port, not an arbitrary occurrence of ":port" in
    // the path or query. This prevents credentials being sent to another
    // service on the same host.
    const size_t schemeEnd = uri.find("://");
    if (schemeEnd == std::string::npos) return false;
    std::string_view rest(uri.data() + schemeEnd + 3, uri.size() - schemeEnd - 3);
    const size_t authorityEnd = rest.find_first_of("/?#");
    std::string_view authority = rest.substr(0, authorityEnd);
    const size_t at = authority.rfind('@');
    if (at != std::string_view::npos) authority = authority.substr(at + 1);

    std::string_view portText;
    if (!authority.empty() && authority.front() == '[') {
        const size_t close = authority.find(']');
        if (close == std::string_view::npos) return false;
        if (close + 1 < authority.size()) {
            if (authority[close + 1] != ':') return false;
            portText = authority.substr(close + 2);
        }
    } else {
        const size_t colon = authority.rfind(':');
        if (colon != std::string_view::npos) portText = authority.substr(colon + 1);
    }

    auto parsePort = [](std::string_view text, int& value) {
        if (text.empty()) return false;
        value = 0;
        for (char c : text) {
            if (c < '0' || c > '9') return false;
            value = value * 10 + (c - '0');
            if (value > 65535) return false;
        }
        return value > 0;
    };
    int challengePort = 0;
    if (!portText.empty()) return parsePort(portText, challengePort) && challengePort == proxy.port;

    // An omitted port means the scheme's default port.
    const std::string scheme = ToLowerAscii(uri.substr(0, schemeEnd));
    return (scheme == "http" && proxy.port == 80) ||
           (scheme == "https" && proxy.port == 443);
}

bool ProxyManager::TestTcp(const Database::Proxy& proxy, std::string& error) {
    if (proxy.scheme == "direct" || proxy.scheme == "system" || proxy.host.empty()) {
        error = "Выберите прокси с адресом сервера";
        return false;
    }
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { error = "WSAStartup failed"; return false; }
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    const std::string port = std::to_string(proxy.port);
    int rc = getaddrinfo(proxy.host.c_str(), port.c_str(), &hints, &res);
    if (rc != 0) { error = gai_strerrorA(rc); WSACleanup(); return false; }
    bool ok = false;
    for (addrinfo* ai = res; ai; ai = ai->ai_next) {
        SOCKET s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s == INVALID_SOCKET) continue;
        u_long nonblock = 1;
        ioctlsocket(s, FIONBIO, &nonblock);
        rc = connect(s, ai->ai_addr, static_cast<int>(ai->ai_addrlen));
        if (rc == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) {
            fd_set wfds; FD_ZERO(&wfds); FD_SET(s, &wfds);
            timeval tv{3, 0}; // 3 seconds
            if (select(0, nullptr, &wfds, nullptr, &tv) > 0) {
                int so_err = 0; int len = sizeof(so_err);
                if (getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_err), &len) == 0 && so_err == 0)
                    ok = true;
            }
        } else if (rc == 0) {
            ok = true;
        }
        closesocket(s);
        if (ok) break;
    }
    freeaddrinfo(res);
    WSACleanup();
    if (!ok) error = "Не удалось подключиться к " + proxy.host + ":" + port + " за 3 сек";
    return ok;
}

} // namespace cimium
