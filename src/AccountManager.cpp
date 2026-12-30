#include "AccountManager.h"

#include <cmath>
#include <functional>
#include <memory>
#include <regex>
#include <set>
#include <utility>

namespace cimium {

namespace {

// A deliberately small JSON reader. Google messages are trusted only after the
// origin check in HandleWebMessage; this parser is not intended to be a general
// JSON library, but it correctly handles escaped strings and nested values.
class JsonReader {
public:
    struct Value {
        enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
        std::string text;
        std::vector<Value> items;
        std::vector<std::pair<std::string, Value>> fields;

        const Value* Get(std::string_view key) const {
            if (type != Type::Object) return nullptr;
            for (const auto& [name, value] : fields)
                if (std::string_view(name) == key) return &value;
            return nullptr;
        }
        std::string String() const { return type == Type::String ? text : std::string(); }
    };

    explicit JsonReader(std::string_view input) : s_(input) {}

    bool Parse(Value& out) {
        pos_ = 0;
        valid_ = true;
        out = ReadValue(0);
        SkipSpace();
        return valid_ && pos_ == s_.size();
    }

private:
    std::string_view s_;
    size_t pos_ = 0;
    bool valid_ = true;

    void SkipSpace() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' ||
               s_[pos_] == '\r' || s_[pos_] == '\n')) ++pos_;
    }
    bool Take(char c) {
        SkipSpace();
        if (pos_ < s_.size() && s_[pos_] == c) { ++pos_; return true; }
        valid_ = false;
        return false;
    }
    static void AppendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) out.push_back(static_cast<char>(cp));
        else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    uint32_t Hex4() {
        if (pos_ + 4 > s_.size()) { valid_ = false; return 0; }
        uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s_[pos_++];
            value <<= 4;
            if (c >= '0' && c <= '9') value += c - '0';
            else if (c >= 'a' && c <= 'f') value += c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') value += c - 'A' + 10;
            else valid_ = false;
        }
        return value;
    }
    std::string ReadString() {
        SkipSpace();
        if (pos_ >= s_.size() || s_[pos_] != '"') { valid_ = false; return {}; }
        ++pos_;
        std::string out;
        while (pos_ < s_.size()) {
            const unsigned char c = static_cast<unsigned char>(s_[pos_++]);
            if (c == '"') return out;
            if (c < 0x20) { valid_ = false; return {}; }
            if (c != '\\') { out.push_back(static_cast<char>(c)); continue; }
            if (pos_ >= s_.size()) { valid_ = false; return {}; }
            const char esc = s_[pos_++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = Hex4();
                    if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 6 <= s_.size() &&
                        s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
                        pos_ += 2;
                        const uint32_t low = Hex4();
                        if (low >= 0xDC00 && low <= 0xDFFF)
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                        else valid_ = false;
                    } else if (cp >= 0xD800 && cp <= 0xDFFF) valid_ = false;
                    AppendUtf8(out, cp);
                    break;
                }
                default: valid_ = false; return {};
            }
        }
        valid_ = false;
        return {};
    }
    Value ReadValue(int depth) {
        Value value;
        if (depth > 64) { valid_ = false; return value; }
        SkipSpace();
        if (pos_ >= s_.size()) { valid_ = false; return value; }
        const char c = s_[pos_];
        if (c == '"') { value.type = Value::Type::String; value.text = ReadString(); return value; }
        if (c == '{') {
            ++pos_;
            value.type = Value::Type::Object;
            SkipSpace();
            if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; return value; }
            while (valid_) {
                std::string key = ReadString();
                if (!Take(':')) return value;
                value.fields.emplace_back(std::move(key), ReadValue(depth + 1));
                SkipSpace();
                if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; return value; }
                if (!Take(',')) return value;
            }
            return value;
        }
        if (c == '[') {
            ++pos_;
            value.type = Value::Type::Array;
            SkipSpace();
            if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; return value; }
            while (valid_) {
                value.items.push_back(ReadValue(depth + 1));
                SkipSpace();
                if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; return value; }
                if (!Take(',')) return value;
            }
            return value;
        }
        if (s_.substr(pos_, 4) == "true") { pos_ += 4; value.type = Value::Type::Bool; value.text = "true"; return value; }
        if (s_.substr(pos_, 5) == "false") { pos_ += 5; value.type = Value::Type::Bool; value.text = "false"; return value; }
        if (s_.substr(pos_, 4) == "null") { pos_ += 4; return value; }
        const size_t begin = pos_;
        if (s_[pos_] == '-') ++pos_;
        while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        }
        if (begin == pos_) { valid_ = false; return value; }
        value.type = Value::Type::Number;
        value.text = std::string(s_.substr(begin, pos_ - begin));
        return value;
    }
};

std::string UrlDecode(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '%' && i + 2 < input.size()) {
            const int a = hex(input[i + 1]), b = hex(input[i + 2]);
            if (a >= 0 && b >= 0) {
                out.push_back(static_cast<char>((a << 4) | b));
                i += 2;
                continue;
            }
        }
        out.push_back(input[i]);
    }
    return out;
}

std::string Base64Decode(std::string_view input) {
    std::string clean;
    clean.reserve(input.size());
    for (char c : input) {
        if (c == '-' ) clean.push_back('+');
        else if (c == '_') clean.push_back('/');
        else if (!std::isspace(static_cast<unsigned char>(c))) clean.push_back(c);
    }
    std::string out;
    uint32_t accumulator = 0;
    int bits = 0;
    for (char c : clean) {
        if (c == '=') break;
        int value = -1;
        if (c >= 'A' && c <= 'Z') value = c - 'A';
        else if (c >= 'a' && c <= 'z') value = c - 'a' + 26;
        else if (c >= '0' && c <= '9') value = c - '0' + 52;
        else if (c == '+') value = 62;
        else if (c == '/') value = 63;
        else return {};
        accumulator = (accumulator << 6) | static_cast<uint32_t>(value);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<char>((accumulator >> bits) & 0xFF));
            accumulator = bits == 0 ? 0 : accumulator & ((1u << bits) - 1u);
        }
    }
    return out;
}

std::vector<std::string> EmailsIn(std::string_view text) {
    std::vector<std::string> result;
    std::set<std::string> seen;
    // Google account identifiers are ASCII in the account chooser. Keep the
    // expression conservative so arbitrary prose on a page is not imported.
    const std::regex re(R"([A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,})");
    const std::string input(text);
    for (std::sregex_iterator it(input.begin(), input.end(), re), end; it != end; ++it) {
        std::string email = ToLowerAscii(it->str());
        while (!email.empty() && (email.back() == '.' || email.back() == ',')) email.pop_back();
        if (email.find("..") == std::string::npos && seen.insert(email).second)
            result.push_back(std::move(email));
    }
    return result;
}

struct ClearCookiesState {
    ComPtr<ICoreWebView2CookieManager> manager;
    std::vector<ComPtr<ICoreWebView2Cookie>> cookies;
    size_t index = 0;
    std::function<void()> done;
};

} // namespace

std::wstring AccountManager::DiscoveryScript() {
    // Injected into every document, but it does nothing outside Google origins.
    // It reads only same-origin frames; cross-origin OAuth iframes are never
    // inspected. The host application offers the saved account list separately.
    const char* script = R"JS(
(() => {
  if (!window.chrome || !window.chrome.webview || !window.chrome.webview.postMessage) return;
  // Do not inspect a Google OAuth iframe embedded in a third-party page.
  if (window.top !== window) return;
  const host = location.hostname.toLowerCase();
  const google = host === 'google.com' || host.endsWith('.google.com') ||
                 host === 'youtube.com' || host.endsWith('.youtube.com') ||
                 host === 'googleusercontent.com' || host.endsWith('.googleusercontent.com');
  if (!google) return;
  const emails = new Map();
  const emailRe = /[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}/g;
  const emailOnlyRe = /^[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}$/;
  const add = (email, name, picture) => {
    email = String(email || '').trim().toLowerCase();
    if (!emailOnlyRe.test(email) || emails.has(email)) return;
    emails.set(email, {email, name: String(name || email), avatarUrl: String(picture || '')});
  };
  const walk = (root) => {
    if (!root) return;
    let text = '';
    try { text = root.body ? root.body.innerText : ''; } catch (_) {}
    let match;
    while ((match = emailRe.exec(text)) !== null) add(match[0], match[0], '');
    emailRe.lastIndex = 0;
    const nodes = root.querySelectorAll ? root.querySelectorAll('[data-email],[data-identifier],[data-account],[aria-label],[title]') : [];
    for (const node of nodes) {
      const attrs = [node.getAttribute('data-email'), node.getAttribute('data-identifier'),
                     node.getAttribute('data-account'), node.getAttribute('aria-label'), node.getAttribute('title')];
      for (const attr of attrs) {
        if (!attr) continue;
        let m; emailRe.lastIndex = 0;
        while ((m = emailRe.exec(attr)) !== null) {
          const image = node.querySelector && node.querySelector('img');
          add(m[0], node.getAttribute('data-name') || node.textContent || m[0], image ? image.src : '');
        }
      }
    }
    if (root.frames) for (const frame of root.frames) {
      try { walk(frame.document); } catch (_) { /* cross-origin frame */ }
    }
  };
  const send = () => {
    try {
      walk(document);
      if (!emails.size) return;
      const accounts = Array.from(emails.values()).slice(0, 20);
      // Post an object, not JSON.stringify(...): WebMessageAsJson then returns
      // the object directly instead of a JSON-encoded string containing JSON.
      window.chrome.webview.postMessage({
        type: 'cimium:accounts', source: location.href, accounts
      });
    } catch (_) {}
  };
  if (document.readyState === 'loading')
    document.addEventListener('DOMContentLoaded', () => setTimeout(send, 800), {once: true});
  else setTimeout(send, 800);
  setTimeout(send, 3500);
})();
)JS";
    return Utf8ToWide(script);
}

bool AccountManager::IsTrustedOrigin(std::wstring_view source) {
    return IsGoogleOrigin(WideToUtf8(source));
}

bool AccountManager::ParseJsonString(std::string_view json, std::string_view key, std::string& out) {
    JsonReader::Value root;
    JsonReader reader(json);
    if (!reader.Parse(root)) return false;
    const auto* value = root.Get(key);
    if (!value || value->type != JsonReader::Value::Type::String) return false;
    out = value->text;
    return true;
}

std::vector<Database::Account> AccountManager::ParseAccountsMessage(std::string_view json) {
    std::vector<Database::Account> result;
    JsonReader::Value root;
    JsonReader reader(json);
    if (!reader.Parse(root)) return result;
    // Accept the older string payload as well as the current object payload.
    // Keep the nested input alive until parsing has finished: root.text may be
    // replaced by the parsed value below.
    if (root.type == JsonReader::Value::Type::String) {
        const std::string nestedJson = root.text;
        JsonReader nestedReader(nestedJson);
        JsonReader::Value nestedRoot;
        if (!nestedReader.Parse(nestedRoot)) return result;
        root = std::move(nestedRoot);
    }
    if (root.type != JsonReader::Value::Type::Object) return result;
    const auto* type = root.Get("type");
    if (type && type->type == JsonReader::Value::Type::String && type->text != "cimium:accounts")
        return result;
    const auto* list = root.Get("accounts");
    if (!list || list->type != JsonReader::Value::Type::Array) {
        const auto* email = root.Get("email");
        if (email && email->type == JsonReader::Value::Type::String) {
            Database::Account a;
            a.email = email->text;
            if (const auto* name = root.Get("name")) a.name = name->String();
            result.push_back(std::move(a));
        }
        return result;
    }
    for (const auto& item : list->items) {
        if (result.size() >= 20) break;
        if (item.type != JsonReader::Value::Type::Object) continue;
        const auto* email = item.Get("email");
        if (!email || email->type != JsonReader::Value::Type::String) continue;
        Database::Account a;
        a.email = email->text;
        if (const auto* name = item.Get("name")) a.name = name->String();
        if (a.name.empty()) if (const auto* name = item.Get("displayName")) a.name = name->String();
        if (const auto* picture = item.Get("avatarUrl")) a.avatar_url = picture->String();
        if (a.avatar_url.empty()) if (const auto* picture = item.Get("avatar_url")) a.avatar_url = picture->String();
        if (a.avatar_url.empty()) if (const auto* picture = item.Get("picture")) a.avatar_url = picture->String();
        if (const auto* source = item.Get("source")) a.source = source->String();
        result.push_back(std::move(a));
    }
    return result;
}

size_t AccountManager::HandleWebMessage(std::wstring_view source, std::wstring_view json) {
    if (!IsTrustedOrigin(source)) return 0;
    auto parsed = ParseAccountsMessage(WideToUtf8(json));
    size_t stored = 0;
    for (auto& account : parsed) {
        account.email = ToLowerAscii(Trim(account.email));
        if (account.email.empty() || account.email.find('@') == std::string::npos ||
            account.email.find(' ') != std::string::npos)
            continue;
        if (account.name.empty()) account.name = account.email;
        if (account.source.empty()) account.source = "google";
        db_.UpsertAccount(account);
        ++stored;
    }
    return stored;
}

std::vector<std::string> AccountManager::DecodeChooserCookie(std::string_view value) {
    std::vector<std::string> candidates{std::string(value), UrlDecode(value)};
    candidates.push_back(Base64Decode(value));
    candidates.push_back(Base64Decode(UrlDecode(value)));
    std::vector<std::string> result;
    std::set<std::string> seen;
    for (const auto& candidate : candidates) {
        for (auto& email : EmailsIn(candidate)) {
            if (seen.insert(email).second) result.push_back(std::move(email));
            if (result.size() >= 20) return result;
        }
    }
    return result;
}

void AccountManager::RefreshFromCookiesAsync(ICoreWebView2CookieManager* cookieManager,
                                             std::function<void(size_t)> onDone) {
    if (!cookieManager) { if (onDone) onDone(0); return; }
    ComPtr<ICoreWebView2CookieManager> manager(cookieManager);
    manager->GetCookies(L"https://accounts.google.com",
        Callback<ICoreWebView2GetCookiesCompletedHandler>(
            [this, manager, onDone](HRESULT errorCode, ICoreWebView2CookieList* result) -> HRESULT {
                size_t stored = 0;
                if (SUCCEEDED(errorCode) && result) {
                    UINT32 count = 0;
                    result->get_Count(&count);
                    for (UINT32 i = 0; i < count; ++i) {
                        ComPtr<ICoreWebView2Cookie> cookie;
                        if (FAILED(result->GetValueAtIndex(i, &cookie))) continue;
                        CoString name, value;
                        if (FAILED(cookie->get_Name(name.addr())) || name.str() != L"ACCOUNT_CHOOSER") continue;
                        if (FAILED(cookie->get_Value(value.addr()))) continue;
                        for (auto& email : DecodeChooserCookie(WideToUtf8(value.str()))) {
                            Database::Account account;
                            account.email = std::move(email);
                            account.name = account.email;
                            account.source = "ACCOUNT_CHOOSER cookie";
                            db_.UpsertAccount(account);
                            ++stored;
                        }
                    }
                }
                if (onDone) onDone(stored);
                return S_OK;
            }).Get());
}

std::string AccountManager::AccountChooserUrl(const std::string& email, const std::string& continueUrl) {
    std::string url = "https://accounts.google.com/AccountChooser?continue=" + UrlEncode(continueUrl);
    if (!email.empty()) url += "&email=" + UrlEncode(email);
    return url;
}

std::string AccountManager::AddAccountUrl(const std::string& continueUrl) {
    return "https://accounts.google.com/ServiceLogin?continue=" + UrlEncode(continueUrl) +
           "&flowName=GlifWebSignIn&flowEntry=AddSession";
}

std::string AccountManager::SignOutUrl() {
    return "https://accounts.google.com/Logout";
}

void AccountManager::ClearGoogleCookiesAsync(ICoreWebView2* webview, std::function<void()> onDone) {
    if (!webview) { if (onDone) onDone(); return; }
    ComPtr<ICoreWebView2_2> webview2;
    if (FAILED(webview->QueryInterface(IID_PPV_ARGS(&webview2)))) { if (onDone) onDone(); return; }
    auto state = std::make_shared<ClearCookiesState>();
    ComPtr<ICoreWebView2CookieManager> manager;
    if (FAILED(webview2->get_CookieManager(&manager))) { if (onDone) onDone(); return; }
    state->manager = manager;
    state->done = std::move(onDone);

    auto deleteNext = std::make_shared<std::function<void()>>();
    std::weak_ptr<std::function<void()>> weakDeleteNext = deleteNext;
    *deleteNext = [state, weakDeleteNext]() {
        const auto self = weakDeleteNext.lock();
        if (!self) return;
        if (state->index >= state->cookies.size()) {
            if (state->done) state->done();
            return;
        }
        ComPtr<ICoreWebView2Cookie> cookie = state->cookies[state->index++];
        state->manager->DeleteCookie(cookie.Get());
        (*self)();
    };

    const std::vector<std::wstring> domains{
        L"https://accounts.google.com", L"https://www.google.com",
        L"https://www.youtube.com", L"https://www.googleusercontent.com"};
    auto loadDomain = std::make_shared<std::function<void(size_t)>>();
    std::weak_ptr<std::function<void(size_t)>> weakLoadDomain = loadDomain;
    *loadDomain = [state, domains, deleteNext, weakLoadDomain](size_t domainIndex) mutable {
        const auto self = weakLoadDomain.lock();
        if (!self) return;
        if (domainIndex >= domains.size()) { (*deleteNext)(); return; }
        state->manager->GetCookies(domains[domainIndex].c_str(),
            Callback<ICoreWebView2GetCookiesCompletedHandler>(
                [state, deleteNext, loadDomain, domainIndex](HRESULT errorCode, ICoreWebView2CookieList* result) -> HRESULT {
                    if (SUCCEEDED(errorCode) && result) {
                        UINT32 count = 0;
                        result->get_Count(&count);
                        for (UINT32 i = 0; i < count; ++i) {
                            ComPtr<ICoreWebView2Cookie> cookie;
                            if (SUCCEEDED(result->GetValueAtIndex(i, &cookie))) state->cookies.push_back(cookie);
                        }
                    }
                    (*loadDomain)(domainIndex + 1);
                    return S_OK;
                }).Get());
    };
    (*loadDomain)(0);
}

} // namespace cimium
