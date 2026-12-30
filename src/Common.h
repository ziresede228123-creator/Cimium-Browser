// cimium — lightweight C++ browser for Windows
// Common utilities: UTF-8/UTF-16 conversion, URL handling, small helpers.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <wrl.h>
#include <wrl/client.h>
#include <wrl/event.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace cimium {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Callback;

// RAII owner for CoTaskMem-allocated LPWSTR returned by WebView2 APIs.
struct CoString {
    LPWSTR ptr = nullptr;
    CoString() = default;
    ~CoString() { if (ptr) CoTaskMemFree(ptr); }
    CoString(const CoString&) = delete;
    CoString& operator=(const CoString&) = delete;
    LPWSTR* addr() { return &ptr; }
    const wchar_t* get() const { return ptr ? ptr : L""; }
    std::wstring str() const { return ptr ? std::wstring(ptr) : std::wstring(); }
    explicit operator bool() const { return ptr != nullptr; }
};

inline std::wstring Utf8ToWide(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

inline std::string WideToUtf8(std::wstring_view s) {
    if (s.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

inline std::string Trim(std::string_view s) {
    const auto asciiSpace = [](char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
    };
    size_t a = 0, b = s.size();
    while (a < b && asciiSpace(s[a])) ++a;
    while (b > a && asciiSpace(s[b - 1])) --b;
    return std::string(s.substr(a, b - a));
}

inline std::wstring Trim(std::wstring_view s) {
    const auto asciiSpace = [](wchar_t c) {
        return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == L'\v' || c == L'\f';
    };
    size_t a = 0, b = s.size();
    while (a < b && asciiSpace(s[a])) ++a;
    while (b > a && asciiSpace(s[b - 1])) --b;
    return std::wstring(s.substr(a, b - a));
}

inline std::string ToLowerAscii(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

inline std::wstring ToLowerAscii(std::wstring s) {
    for (wchar_t& c : s) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    return s;
}

inline bool StartsWith(std::string_view s, std::string_view p) { return s.size() >= p.size() && s.substr(0, p.size()) == p; }
inline bool StartsWith(std::wstring_view s, std::wstring_view p) { return s.size() >= p.size() && s.substr(0, p.size()) == p; }
inline bool Contains(std::string_view s, std::string_view p) { return s.find(p) != std::string_view::npos; }
inline bool Contains(std::wstring_view s, std::wstring_view p) { return s.find(p) != std::wstring_view::npos; }

inline std::vector<std::string> Split(std::string_view s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) { out.push_back(cur); cur.clear(); }
        else cur.push_back(c);
    }
    out.push_back(cur);
    return out;
}

inline std::string UrlEncode(std::string_view s) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 3);
    for (unsigned char c : s) {
        const bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                                (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
        if (unreserved) out.push_back(static_cast<char>(c));
        else { out.push_back('%'); out.push_back(kHex[c >> 4]); out.push_back(kHex[c & 0xF]); }
    }
    return out;
}

inline std::string JsonEscape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) { char buf[8]; std::snprintf(buf, sizeof(buf), "\\u%04x", c); out += buf; }
                else out.push_back(static_cast<char>(c));
        }
    }
    return out;
}

inline std::string HostOf(std::string_view url) {
    size_t p = url.find("://");
    if (p == std::string_view::npos) return {};
    std::string_view rest = url.substr(p + 3);
    size_t slash = rest.find_first_of("/?#");
    if (slash != std::string_view::npos) rest = rest.substr(0, slash);
    // Strip userinfo
    size_t at = rest.rfind('@');
    if (at != std::string_view::npos) rest = rest.substr(at + 1);
    // Strip port
    if (rest.size() > 0 && rest[0] == '[') {
        size_t close = rest.find(']');
        return close == std::string_view::npos ? std::string(rest) : std::string(rest.substr(0, close + 1));
    }
    size_t colon = rest.find(':');
    return std::string(colon == std::string_view::npos ? rest : rest.substr(0, colon));
}

inline bool IsGoogleOrigin(std::string_view url) {
    std::string h = ToLowerAscii(HostOf(url));
    return h == "accounts.google.com" || h == "google.com" || h.ends_with(".google.com") ||
           h == "youtube.com" || h.ends_with(".youtube.com") || h == "googleusercontent.com" ||
           h.ends_with(".googleusercontent.com") || h == "youtu.be";
}

enum class SearchEngine { Google, DuckDuckGo, Bing, Yandex, Startpage };

inline std::string SearchUrl(SearchEngine engine, std::string_view query) {
    std::string q = UrlEncode(query);
    switch (engine) {
        case SearchEngine::DuckDuckGo: return "https://duckduckgo.com/?q=" + q;
        case SearchEngine::Bing:       return "https://www.bing.com/search?q=" + q;
        case SearchEngine::Yandex:     return "https://yandex.ru/search/?text=" + q;
        case SearchEngine::Startpage:  return "https://www.startpage.com/sp/search?query=" + q;
        case SearchEngine::Google:
        default:                       return "https://www.google.com/search?q=" + q;
    }
}

inline std::string SearchEngineName(SearchEngine e) {
    switch (e) {
        case SearchEngine::DuckDuckGo: return "DuckDuckGo";
        case SearchEngine::Bing: return "Bing";
        case SearchEngine::Yandex: return "Yandex";
        case SearchEngine::Startpage: return "Startpage";
        default: return "Google";
    }
}

inline SearchEngine SearchEngineFromName(std::string_view name) {
    if (name == "DuckDuckGo") return SearchEngine::DuckDuckGo;
    if (name == "Bing") return SearchEngine::Bing;
    if (name == "Yandex") return SearchEngine::Yandex;
    if (name == "Startpage") return SearchEngine::Startpage;
    return SearchEngine::Google;
}

inline std::string NormalizeUrl(std::string_view raw, SearchEngine engine) {
    std::string s = Trim(raw);
    if (s.empty()) return "https://www.google.com/";
    const std::string low = ToLowerAscii(s);
    if (StartsWith(low, "http://") || StartsWith(low, "https://") ||
        StartsWith(low, "file:///") || StartsWith(low, "about:") ||
        StartsWith(low, "data:") || StartsWith(low, "cimium:"))
        return s;
    // Domain-like input: example.com, example.com/path?q=1, localhost:8080.
    // A query string is allowed here; spaces still mean a search query.
    if (s.find_first_of(" \t") == std::string::npos && !StartsWith(low, "mailto:")) {
        const size_t slash = s.find('/');
        std::string hostpart = slash == std::string::npos ? s : s.substr(0, slash);
        const size_t question = hostpart.find('?');
        if (question != std::string::npos) hostpart = hostpart.substr(0, question);
        std::string hostOnly = hostpart;
        if (!hostOnly.empty() && hostOnly.front() == '[') {
            const size_t close = hostOnly.find(']');
            hostOnly = close == std::string::npos ? hostOnly : hostOnly.substr(0, close + 1);
        } else {
            const size_t colon = hostOnly.find(':');
            if (colon != std::string::npos) hostOnly = hostOnly.substr(0, colon);
        }
        const bool localhost = low == "localhost" || StartsWith(low, "localhost:");
        const bool dotted = Contains(hostOnly, ".") && hostOnly.find('.') != 0 &&
                            hostOnly.find('.') != hostOnly.size() - 1;
        if ((dotted || localhost) && !hostOnly.empty() &&
            std::isalnum(static_cast<unsigned char>(hostOnly.front())) &&
            hostOnly.find_first_of(":@") == std::string::npos) {
            return (localhost ? "http://" : "https://") + s;
        }
    }
    return SearchUrl(engine, s);
}

inline std::filesystem::path DataDir() {
    wchar_t buf[MAX_PATH]{};
    if (SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, buf) == S_OK)
        return std::filesystem::path(buf) / L"Cimium";
    return std::filesystem::temp_directory_path() / L"Cimium";
}

inline std::string NowIso() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    std::ostringstream o;
    o << std::put_time(&tm, "%Y-%m-%d %H:%M");
    return o.str();
}

inline int64_t NowEpoch() { return static_cast<int64_t>(std::time(nullptr)); }

inline bool Ok(HRESULT hr) { return SUCCEEDED(hr); }

} // namespace cimium
