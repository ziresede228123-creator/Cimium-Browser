#include "Browser.h"

#include <dwmapi.h>
#include <windowsx.h>
#include <shellapi.h>
#include <algorithm>
#include <cstddef>
#include <sstream>
#include <system_error>
#include <utility>

#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef DWMWCP_DONOTROUND
#define DWMWCP_DONOTROUND 1
#endif

namespace cimium {

namespace {
const wchar_t* kBrowserClass = L"CimiumBrowserWindowV1";
constexpr UINT kSuspendTimer = 1;
constexpr UINT kHoverTimer = 2;
constexpr int kHoverDelayMs = 450;
constexpr int kSuggestListId = 1800;

std::wstring HResultText(HRESULT hr) {
    std::wostringstream out;
    out << L"0x" << std::hex << std::uppercase << static_cast<unsigned long>(hr);
    return out.str();
}

void Move(HWND control, int x, int y, int width, int height, bool show = true) {
    if (control) {
        MoveWindow(control, x, y, width, height, TRUE);
        if (show) ShowWindow(control, SW_SHOWNOACTIVATE);
    }
}
} // namespace

BrowserWindow::BrowserWindow(HWND hwnd) : hwnd_(hwnd), accounts_(db_) {}

BrowserWindow::~BrowserWindow() {
    Shutdown();
}

bool BrowserWindow::RegisterClass() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = &BrowserWindow::WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(NULL_BRUSH));
    wc.lpszClassName = kBrowserClass;
    if (RegisterClassExW(&wc) != 0) return true;
    return GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

bool BrowserWindow::Initialize() {
    dataDir_ = DataDir();
    std::error_code ec;
    std::filesystem::create_directories(dataDir_, ec);
    if (!db_.Open(dataDir_ / L"cimium.sqlite3")) {
        ShowMessage(L"Не удалось открыть локальную базу cimium.", L"Ошибка запуска");
        return false;
    }
    LoadSettings();
    RestoreWindowPlacement();
    ApplyTheme();
    CreateControls();

    std::vector<std::string> urls;
    if (restoreSession_) urls = db_.SessionUrls();
    if (urls.empty()) urls.push_back(newTabMode_ == NewTabMode::StartPage ? "cimium://newtab" : homeUrl_);
    for (const auto& url : urls) NewTab(url, false);
    if (tabs_.empty()) NewTab(homeUrl_, false);
    activeIndex_ = 0;
    UpdateAddress();
    SyncChrome();
    ResizeControls();
    CreateEnvironment();
    SetTimer(hwnd_, kSuspendTimer, 5000, nullptr);
    return true;
}

void BrowserWindow::LoadSettings() {
    homeUrl_ = db_.GetSetting("homepage", homeUrl_);
    searchEngine_ = SearchEngineFromName(db_.GetSetting("search_engine", "Google"));
    newTabMode_ = NewTabModeFromName(db_.GetSetting("new_tab_mode", "Home"));
    language_ = db_.GetSetting("language", "ru-RU");
    themeId_ = ThemeFromName(db_.GetSetting("theme", "Dark"));
    accentId_ = AccentFromName(db_.GetSetting("accent", "Blue"));
    siteScheme_ = SiteColorSchemeFromName(db_.GetSetting("site_color_scheme", "Auto"));
    compactMode_ = db_.GetSettingBool("compact_mode", false);
    roundedCorners_ = db_.GetSettingBool("rounded_corners", true);
    showBookmarksBar_ = db_.GetSettingBool("show_bookmarks_bar", false);
    restoreSession_ = db_.GetSettingBool("restore_session", true);
    rememberWindow_ = db_.GetSettingBool("remember_window", true);
    suspendInactive_ = db_.GetSettingBool("suspend_inactive", true);
    suspendDelayMin_ = std::clamp(db_.GetSettingInt("suspend_delay_min", 0), 0, 60);
    memorySaver_ = db_.GetSettingBool("memory_saver", true);
    disableExtensions_ = db_.GetSettingBool("disable_extensions", true);
    trackingPrevention_ = db_.GetSettingBool("tracking_prevention", false);
    devToolsEnabled_ = db_.GetSettingBool("devtools", false);
    allowPermissions_ = db_.GetSettingBool("allow_permissions", false);
    ignoreTlsErrors_ = db_.GetSettingBool("ignore_tls_errors", false);
    if (homeUrl_.empty()) homeUrl_ = "https://www.google.com/";
    if (language_.empty()) language_ = "ru-RU";
}

void BrowserWindow::ApplyTheme() {
    palette_ = GetTheme(themeId_, accentId_);
    chrome_.Configure(palette_, compactMode_, roundedCorners_, IsZoomed(hwnd_), true);
    if (addressBrush_) DeleteObject(addressBrush_);
    if (findBrush_) DeleteObject(findBrush_);
    if (listBrush_) DeleteObject(listBrush_);
    addressBrush_ = CreateSolidBrush(ToColorRef(palette_.address));
    findBrush_ = CreateSolidBrush(ToColorRef(Mix(palette_.chrome, palette_.surfaceAlt, 0.5)));
    listBrush_ = CreateSolidBrush(ToColorRef(palette_.surfaceAlt));
    ApplyWindowAttributes();
    InvalidateRect(hwnd_, nullptr, TRUE);
}

void BrowserWindow::ApplyWindowAttributes() {
    const COLORREF border = ToColorRef(palette_.border);
    const int corner = (roundedCorners_ && !IsZoomed(hwnd_)) ? DWMWCP_ROUND : DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(hwnd_, DWMWA_BORDER_COLOR, &border, sizeof(border));
    DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
}

void BrowserWindow::RestoreWindowPlacement() {
    if (!rememberWindow_) return;
    const int x = db_.GetSettingInt("window_x", -1);
    const int y = db_.GetSettingInt("window_y", -1);
    const int w = db_.GetSettingInt("window_w", 0);
    const int h = db_.GetSettingInt("window_h", 0);
    if (db_.GetSettingBool("window_maximized", false)) {
        ShowWindow(hwnd_, SW_MAXIMIZE);
    } else if (w >= 640 && h >= 420) {
        const int screenW = GetSystemMetrics(SM_CXSCREEN);
        const int screenH = GetSystemMetrics(SM_CYSCREEN);
        if (x >= -w + 120 && x < screenW - 120 && y >= 0 && y < screenH - 120 && w <= screenW && h <= screenH) {
            SetWindowPos(hwnd_, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
}

void BrowserWindow::SaveWindowState() {
    if (!db_.Handle() || !rememberWindow_) return;
    const bool max = IsZoomed(hwnd_) != FALSE;
    RECT rc{};
    if (!GetWindowRect(hwnd_, &rc)) return;
    db_.SetSettingInt("window_x", rc.left);
    db_.SetSettingInt("window_y", rc.top);
    db_.SetSettingInt("window_w", rc.right - rc.left);
    db_.SetSettingInt("window_h", rc.bottom - rc.top);
    db_.SetSettingBool("window_maximized", max);
}

void BrowserWindow::CreateControls() {
    addressEdit_ = CreateWindowExW(0, L"EDIT", L"",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                   0, 0, 400, 28, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_ADDRESS)),
                                   GetModuleHandleW(nullptr), nullptr);
    SendMessageW(addressEdit_, WM_SETFONT,
                 reinterpret_cast<WPARAM>(CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                     CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI")), TRUE);
    SendMessageW(addressEdit_, EM_SETCUEBANNER, TRUE,
                 reinterpret_cast<LPARAM>(L"Адрес сайта или поисковый запрос"));
    oldAddressProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
        addressEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&BrowserWindow::AddressEditProc)));
    SetWindowLongPtrW(addressEdit_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    findEdit_ = CreateWindowExW(0, L"EDIT", L"",
                                WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL,
                                0, 0, 200, 26, hwnd_, nullptr, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(findEdit_, WM_SETFONT,
                 reinterpret_cast<WPARAM>(CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                     CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI")), TRUE);
    SendMessageW(findEdit_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Найти на странице"));
    oldFindProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
        findEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&BrowserWindow::FindEditProc)));
    SetWindowLongPtrW(findEdit_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    suggestList_ = CreateWindowExW(WS_EX_TOPMOST, L"LISTBOX", L"",
                                   WS_POPUP | WS_BORDER | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_HASSTRINGS,
                                   0, 0, 200, 100, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kSuggestListId)),
                                   GetModuleHandleW(nullptr), nullptr);
    SendMessageW(suggestList_, WM_SETFONT,
                 reinterpret_cast<WPARAM>(CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                     CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI")), TRUE);
    ShowWindow(suggestList_, SW_HIDE);
}

void BrowserWindow::SyncChrome() {
    std::vector<Chrome::TabView> views;
    views.reserve(tabs_.size());
    for (const auto& tab : tabs_) {
        Chrome::TabView v;
        v.title = tab->title;
        v.url = tab->url;
        v.active = (tab.get() == ActiveTab());
        v.suspended = tab->suspended;
        v.loading = tab->loading;
        v.favicon = tab->favicon.get();
        views.push_back(std::move(v));
    }
    std::vector<Chrome::Chip> chips;
    if (showBookmarksBar_) {
        for (const auto& b : db_.Bookmarks()) {
            if (chips.size() >= 12) break;
            chips.push_back(Chrome::Chip{Utf8ToWide(b.title.empty() ? b.url : b.title), b.url});
        }
    }
    chrome_.SetTabs(std::move(views), activeIndex_);
    chrome_.SetChips(std::move(chips));

    Tab* tab = ActiveTab();
    const std::string url = tab ? ToLowerAscii(tab->url) : std::string();
    const bool isSearch = !url.empty() && !StartsWith(url, "http://") && !StartsWith(url, "https://") &&
                          !StartsWith(url, "file:///") && !StartsWith(url, "about:") &&
                          !StartsWith(url, "data:") && !StartsWith(url, "cimium:");
    const bool secure = StartsWith(url, "https://") || StartsWith(url, "cimium:");
    const bool bookmarked = tab && !tab->url.empty() && db_.IsBookmarked(tab->url);
    chrome_.SetState(tab && tab->canGoBack, tab && tab->canGoForward, tab && tab->loading,
                     bookmarked, db_.ActiveProxy().has_value(), findVisible_, findStatus_,
                     showBookmarksBar_, addressFocused_, secure, isSearch);
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void BrowserWindow::UpdateAddress() {
    if (!addressEdit_ || GetFocus() == addressEdit_) return;
    Tab* tab = ActiveTab();
    const std::wstring text = (tab && tab->url != "cimium://newtab") ? Utf8ToWide(tab->url) : std::wstring();
    SetControlText(addressEdit_, text);
    SyncChrome();
}

void BrowserWindow::CreateEnvironment() {
    if (closing_ || engineStarting_ || environment_) return;
    engineStarting_ = true;
    const uint64_t generation = engineGeneration_;

    ComPtr<CoreWebView2EnvironmentOptions> options;
    options.Attach(Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>().Detach());
    if (!options) {
        engineStarting_ = false;
        ShowMessage(L"Не удалось создать настройки WebView2.");
        return;
    }
    const auto proxy = db_.ActiveProxy();
    const std::wstring args = ProxyManager::BuildBrowserArguments(proxy, ignoreTlsErrors_);
    options->put_AdditionalBrowserArguments(args.c_str());
    const std::wstring language = Utf8ToWide(language_);
    options->put_Language(language.c_str());
    options->put_AllowSingleSignOnUsingOSPrimaryAccount(FALSE);
    if (ComPtr<ICoreWebView2EnvironmentOptions5> opt5; SUCCEEDED(options.As(&opt5)) && opt5)
        opt5->put_EnableTrackingPrevention(trackingPrevention_ ? TRUE : FALSE);
    if (ComPtr<ICoreWebView2EnvironmentOptions6> opt6; SUCCEEDED(options.As(&opt6)) && opt6)
        opt6->put_AreBrowserExtensionsEnabled(disableExtensions_ ? FALSE : TRUE);

    const std::wstring userData = (dataDir_ / L"WebView2").wstring();
    const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, userData.c_str(), options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this, generation](HRESULT error, ICoreWebView2Environment* environment) -> HRESULT {
                OnEnvironmentReady(generation, error, environment);
                return S_OK;
            }).Get());
    if (FAILED(hr)) {
        engineStarting_ = false;
        ShowMessage(L"Не удалось запустить WebView2: " + HResultText(hr) +
                    L"\nУстановите Microsoft Edge WebView2 Runtime.");
    }
}

void BrowserWindow::OnEnvironmentReady(uint64_t generation, HRESULT error, ICoreWebView2Environment* environment) {
    if (closing_ || generation != engineGeneration_) return;
    engineStarting_ = false;
    if (FAILED(error) || !environment) {
        ShowMessage(L"WebView2 Runtime недоступен или не смог запуститься.\n" + HResultText(error) +
                    L"\nУстановите WebView2 Evergreen Runtime и перезапустите cimium.",
                    L"Ошибка WebView2");
        return;
    }
    environment_ = environment;
    if (Tab* active = ActiveTab()) {
        if (!active->webview && !active->controllerPending) CreateController(active);
    }
    SyncChrome();
}

void BrowserWindow::LoadTabUrl(Tab& tab) {
    if (!tab.webview) return;
    if (tab.url == "cimium://newtab") {
        tab.title = L"Новая вкладка";
        tab.webview->NavigateToString(Utf8ToWide(StartPageHtml()).c_str());
    } else if (!tab.url.empty()) {
        tab.webview->Navigate(Utf8ToWide(tab.url).c_str());
    }
}

void BrowserWindow::CreateController(Tab* tab) {
    if (!tab || !environment_ || tab->controller || tab->controllerPending || closing_ || restarting_) return;
    tab->controllerPending = true;
    const uint64_t id = tab->id;
    const uint64_t generation = tab->generation;
    const HRESULT hr = environment_->CreateCoreWebView2Controller(
        hwnd_,
        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [this, id, generation](HRESULT error, ICoreWebView2Controller* controller) -> HRESULT {
                Tab* tab = FindTab(id, generation);
                if (!tab || closing_) {
                    if (controller) controller->Close();
                    return S_OK;
                }
                tab->controllerPending = false;
                if (FAILED(error) || !controller) {
                    if (controller) controller->Close();
                    ShowMessage(L"Не удалось создать веб-вкладку: " + HResultText(error));
                    return S_OK;
                }
                tab->controller = controller;
                RECT bounds{};
                GetClientRect(hwnd_, &bounds);
                bounds.top = chrome_.ContentTop();
                tab->controller->put_Bounds(bounds);
                tab->controller->put_IsVisible(ActiveTab() == tab ? TRUE : FALSE);
                ComPtr<ICoreWebView2> webview;
                if (SUCCEEDED(tab->controller->get_CoreWebView2(&webview))) {
                    tab->webview = webview;
                    SetupTab(*tab);
                    ApplyWebViewSettings(*tab);
                    LoadTabUrl(*tab);
                }
                SyncChrome();
                return S_OK;
            }).Get());
    if (FAILED(hr)) {
        tab->controllerPending = false;
        ShowMessage(L"CreateCoreWebView2Controller: " + HResultText(hr));
    }
}

void BrowserWindow::ApplyWebViewSettings(Tab& tab) {
    if (!tab.webview) return;
    ComPtr<ICoreWebView2Settings> settings;
    if (SUCCEEDED(tab.webview->get_Settings(&settings)) && settings) {
        settings->put_IsWebMessageEnabled(TRUE);
        settings->put_AreDefaultScriptDialogsEnabled(TRUE);
        settings->put_AreDevToolsEnabled(devToolsEnabled_ ? TRUE : FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_AreDefaultContextMenusEnabled(TRUE);
        settings->put_IsZoomControlEnabled(TRUE);
        if (ComPtr<ICoreWebView2Settings3> s3; SUCCEEDED(settings.As(&s3)) && s3)
            s3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
    }
    if (ComPtr<ICoreWebView2_19> wv19; SUCCEEDED(tab.webview->QueryInterface(IID_PPV_ARGS(&wv19))) && wv19) {
        wv19->put_MemoryUsageTargetLevel(memorySaver_ ? COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW
                                                     : COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_NORMAL);
    }
    if (ComPtr<ICoreWebView2_13> wv13; SUCCEEDED(tab.webview->QueryInterface(IID_PPV_ARGS(&wv13))) && wv13) {
        ComPtr<ICoreWebView2Profile> profile;
        if (SUCCEEDED(wv13->get_Profile(&profile)) && profile) {
            const COREWEBVIEW2_PREFERRED_COLOR_SCHEME scheme =
                siteScheme_ == SiteColorScheme::Dark ? COREWEBVIEW2_PREFERRED_COLOR_SCHEME_DARK :
                siteScheme_ == SiteColorScheme::Light ? COREWEBVIEW2_PREFERRED_COLOR_SCHEME_LIGHT :
                                                        COREWEBVIEW2_PREFERRED_COLOR_SCHEME_AUTO;
            profile->put_PreferredColorScheme(scheme);
        }
    }
}

void BrowserWindow::SetupTab(Tab& tab) {
    if (!tab.webview) return;
    const std::wstring discovery = AccountManager::DiscoveryScript();
    tab.webview->AddScriptToExecuteOnDocumentCreated(
        discovery.c_str(),
        Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
            [](HRESULT, LPCWSTR) -> HRESULT { return S_OK; }).Get());

    const uint64_t id = tab.id;
    const uint64_t generation = tab.generation;
    EventRegistrationToken token{};

    tab.webview->add_NavigationStarting(
        Callback<ICoreWebView2NavigationStartingEventHandler>(
            [this, id, generation](ICoreWebView2* sender, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                if (Tab* t = FindTab(id, generation)) OnNavigationStarting(*t, sender, args);
                return S_OK;
            }).Get(), &token);

    tab.webview->add_NavigationCompleted(
        Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [this, id, generation](ICoreWebView2* sender, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                if (Tab* t = FindTab(id, generation)) OnNavigationCompleted(*t, sender, args);
                return S_OK;
            }).Get(), &token);

    tab.webview->add_DocumentTitleChanged(
        Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
            [this, id, generation](ICoreWebView2* sender, IUnknown*) -> HRESULT {
                if (Tab* t = FindTab(id, generation)) {
                    CoString title;
                    if (SUCCEEDED(sender->get_DocumentTitle(title.addr())) && title) t->title = title.str();
                    SyncChrome();
                }
                return S_OK;
            }).Get(), &token);

    tab.webview->add_SourceChanged(
        Callback<ICoreWebView2SourceChangedEventHandler>(
            [this, id, generation](ICoreWebView2* sender, ICoreWebView2SourceChangedEventArgs*) -> HRESULT {
                if (Tab* t = FindTab(id, generation)) {
                    CoString source;
                    if (SUCCEEDED(sender->get_Source(source.addr())) && source) {
                        // NavigateToString (start page) reports about:blank; keep our virtual URL.
                        if (!(t->url == "cimium://newtab" && source.str() == L"about:blank")) {
                            t->url = WideToUtf8(source.str());
                            if (ActiveTab() == t) UpdateAddress();
                        }
                    }
                }
                return S_OK;
            }).Get(), &token);

    tab.webview->add_WebMessageReceived(
        Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [this, id, generation](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                if (Tab* t = FindTab(id, generation)) OnWebMessage(*t, args);
                return S_OK;
            }).Get(), &token);

    tab.webview->add_NewWindowRequested(
        Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [this, id, generation](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                if (Tab* t = FindTab(id, generation)) OnNewWindow(*t, args);
                return S_OK;
            }).Get(), &token);

    tab.webview->add_PermissionRequested(
        Callback<ICoreWebView2PermissionRequestedEventHandler>(
            [this](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) -> HRESULT {
                if (!closing_) OnPermissionRequested(args);
                return S_OK;
            }).Get(), &token);

    if (ComPtr<ICoreWebView2_10> wv10; SUCCEEDED(tab.webview->QueryInterface(IID_PPV_ARGS(&wv10))) && wv10) {
        wv10->add_BasicAuthenticationRequested(
            Callback<ICoreWebView2BasicAuthenticationRequestedEventHandler>(
                [this](ICoreWebView2*, ICoreWebView2BasicAuthenticationRequestedEventArgs* args) -> HRESULT {
                    if (!closing_) OnBasicAuthentication(args);
                    return S_OK;
                }).Get(), &token);
    }

    // Favicons for tabs (optional; ignored on older WebView2 runtimes).
    if (ComPtr<ICoreWebView2_15> wv15; SUCCEEDED(tab.webview->QueryInterface(IID_PPV_ARGS(&wv15))) && wv15) {
        wv15->add_FaviconChanged(
            Callback<ICoreWebView2FaviconChangedEventHandler>(
                [this, id, generation](ICoreWebView2* sender, IUnknown*) -> HRESULT {
                    Tab* t = FindTab(id, generation);
                    if (!t || closing_) return S_OK;
                    ComPtr<ICoreWebView2_15> w15;
                    if (FAILED(sender->QueryInterface(IID_PPV_ARGS(&w15)))) return S_OK;
                    return w15->GetFavicon(COREWEBVIEW2_FAVICON_IMAGE_FORMAT_PNG,
                        Callback<ICoreWebView2GetFaviconCompletedHandler>(
                            [this, id, generation](HRESULT err, IStream* stream) -> HRESULT {
                                Tab* target = FindTab(id, generation);
                                if (FAILED(err) || !stream || !target || closing_) return S_OK;
                                std::shared_ptr<Gdiplus::Bitmap> bmp(Gdiplus::Bitmap::FromStream(stream));
                                if (bmp && bmp->GetLastStatus() == Gdiplus::Ok) {
                                    target->favicon = std::move(bmp);
                                    SyncChrome();
                                }
                                return S_OK;
                            }).Get());
                }).Get(), &token);
    }
}

void BrowserWindow::OnNavigationStarting(Tab& tab, ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) {
    if (!args) return;
    CoString uri;
    if (SUCCEEDED(args->get_Uri(uri.addr())) && uri) tab.url = WideToUtf8(uri.str());
    tab.loading = true;
    tab.suspended = false;
    HideSuggestions();
    if (ActiveTab() == &tab) UpdateAddress();
    SyncChrome();
}

void BrowserWindow::OnNavigationCompleted(Tab& tab, ICoreWebView2* sender, ICoreWebView2NavigationCompletedEventArgs*) {
    if (!sender) return;
    tab.loading = false;
    BOOL canBack = FALSE, canForward = FALSE;
    if (SUCCEEDED(sender->get_CanGoBack(&canBack))) tab.canGoBack = canBack != FALSE;
    if (SUCCEEDED(sender->get_CanGoForward(&canForward))) tab.canGoForward = canForward != FALSE;
    CoString source, title;
    if (SUCCEEDED(sender->get_Source(source.addr())) && source &&
        !(tab.url == "cimium://newtab" && source.str() == L"about:blank"))
        tab.url = WideToUtf8(source.str());
    if (SUCCEEDED(sender->get_DocumentTitle(title.addr())) && title && !title.str().empty())
        tab.title = title.str();
    if (tab.url == "cimium://newtab") tab.title = L"Новая вкладка";
    if (tab.title.empty()) tab.title = Utf8ToWide(tab.url);
    if (tab.url != "cimium://newtab" && !tab.url.empty())
        db_.AddHistory(WideToUtf8(tab.title), tab.url);

    {
        ComPtr<ICoreWebView2_2> webview2;
        if (SUCCEEDED(sender->QueryInterface(IID_PPV_ARGS(&webview2)))) {
            ComPtr<ICoreWebView2CookieManager> manager;
            if (SUCCEEDED(webview2->get_CookieManager(&manager)))
                accounts_.RefreshFromCookiesAsync(manager.Get(), [this](size_t) {
                    if (!closing_) SyncChrome();
                });
        }
    }
    if (ActiveTab() == &tab) {
        UpdateAddress();
        UpdateFindStatus();
    }
    SyncChrome();
    SaveSession();
    if (suspendInactive_ && suspendDelayMin_ == 0 && ActiveTab() != &tab && !restarting_) SuspendTab(tab);
}

void BrowserWindow::OnWebMessage(Tab&, ICoreWebView2WebMessageReceivedEventArgs* args) {
    if (!args) return;
    CoString source, json;
    if (FAILED(args->get_Source(source.addr())) || FAILED(args->get_WebMessageAsJson(json.addr()))) return;
    accounts_.HandleWebMessage(source.str(), json.str());
}

void BrowserWindow::OnNewWindow(Tab&, ICoreWebView2NewWindowRequestedEventArgs* args) {
    if (!args) return;
    CoString uri;
    args->get_Uri(uri.addr());
    args->put_Handled(TRUE);
    if (uri) NewTab(WideToUtf8(uri.str()), true);
}

void BrowserWindow::OnPermissionRequested(ICoreWebView2PermissionRequestedEventArgs* args) {
    if (args) args->put_State(allowPermissions_ ? COREWEBVIEW2_PERMISSION_STATE_ALLOW : COREWEBVIEW2_PERMISSION_STATE_DENY);
}

void BrowserWindow::OnBasicAuthentication(ICoreWebView2BasicAuthenticationRequestedEventArgs* args) {
    if (!args) return;
    CoString uri;
    args->get_Uri(uri.addr());
    const auto proxy = db_.ActiveProxy();
    ComPtr<ICoreWebView2BasicAuthenticationResponse> response;
    args->get_Response(&response);
    if (proxy && response && ProxyManager::ChallengeMatchesProxy(uri.str(), *proxy) && !proxy->username.empty()) {
        const std::wstring username = Utf8ToWide(proxy->username);
        const std::wstring password = Utf8ToWide(proxy->password);
        response->put_UserName(username.c_str());
        response->put_Password(password.c_str());
    }
}

std::string BrowserWindow::StartPageHtml() const {
    const bool dark = palette_.dark;
    const auto hex = [](Rgb c) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", c.r, c.g, c.b);
        return std::string(buf);
    };
    const std::string bg = hex(palette_.surface);
    const std::string fg = hex(palette_.text);
    const std::string muted = hex(palette_.muted);
    const std::string card = hex(palette_.surfaceAlt);
    const std::string ac = hex(palette_.accent);
    const std::string border = hex(palette_.border);
    const std::string q = SearchEngineName(searchEngine_);
    const std::string base =
        searchEngine_ == SearchEngine::DuckDuckGo ? "https://duckduckgo.com/?q=" :
        searchEngine_ == SearchEngine::Bing ? "https://www.bing.com/search?q=" :
        searchEngine_ == SearchEngine::Yandex ? "https://yandex.ru/search/?text=" :
        searchEngine_ == SearchEngine::Startpage ? "https://www.startpage.com/sp/search?query=" :
                                                   "https://www.google.com/search?q=";
    return R"HTML(<!doctype html><html lang="ru"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Новая вкладка — cimium</title>
<style>
:root{color-scheme:)" + std::string(dark ? "dark" : "light") + R"HTML(}
*{box-sizing:border-box}
body{margin:0;min-height:100vh;display:flex;flex-direction:column;align-items:center;
justify-content:center;background:)" + bg + R"HTML(;color:)" + fg +
           R"HTML(;font:15px "Segoe UI",system-ui,sans-serif}
.clock{font-size:64px;font-weight:600;letter-spacing:-2px;line-height:1}
.date{color:)" + muted + R"HTML(;font-size:15px;margin-top:8px}
.logo{font-size:22px;font-weight:700;margin-bottom:26px;color:)" + ac + R"HTML(}
.logo span{color:)" + muted + R"HTML(;font-weight:400;font-size:13px;margin-left:10px}
form{margin-top:32px;width:min(620px,88vw)}
input{width:100%;padding:15px 20px;border-radius:28px;border:1px solid )" + border +
           R"HTML(;background:)" + card + R"HTML(;color:)" + fg +
           R"HTML(;font:15px "Segoe UI",sans-serif;outline:none}
input:focus{border-color:)" + ac + R"HTML(;box-shadow:0 0 0 3px )" + ac + R"HTML(33}
.hint{text-align:center;color:)" + muted + R"HTML(;font-size:12px;margin-top:10px}
.links{display:flex;gap:10px;margin-top:28px;flex-wrap:wrap;justify-content:center}
a{color:)" + fg + R"HTML(;text-decoration:none;background:)" + card +
           R"HTML(;border:1px solid )" + border + R"HTML(;padding:9px 18px;border-radius:20px;font-size:13px}
a:hover{border-color:)" + ac + R"HTML(;color:)" + ac + R"HTML(}
</style>
<div class="logo">cimium <span>v0.1.0</span></div>
<div class="clock" id="clock"></div><div class="date" id="date"></div>
<form onsubmit="event.preventDefault();location.href=')" + base +
           R"HTML('+encodeURIComponent(document.getElementById('q').value)">
<input id="q" autocomplete="off" placeholder="Поиск через )" + q + R"HTML( или введите адрес">
</form>
<div class="hint">Enter — перейти · Ctrl+L — адресная строка · Ctrl+, — настройки</div>
<div class="links">
<a href="https://www.google.com/">Google</a>
<a href="https://www.youtube.com/">YouTube</a>
<a href="https://duckduckgo.com/">DuckDuckGo</a>
<a href="https://github.com/">GitHub</a>
</div>
<script>
function tick(){const d=new Date();
document.getElementById('clock').textContent=d.toLocaleTimeString('ru-RU',{hour:'2-digit',minute:'2-digit'});
document.getElementById('date').textContent=d.toLocaleDateString('ru-RU',{weekday:'long',day:'numeric',month:'long'});}
tick();setInterval(tick,15000);document.getElementById('q').focus();
</script></html>)HTML";
}

void BrowserWindow::NavigateActive(const std::string& rawUrl) {
    Tab* tab = ActiveTab();
    if (!tab) return;
    const std::string trimmed = Trim(rawUrl);
    std::string url = trimmed == "cimium://newtab" ? trimmed : NormalizeUrl(trimmed, searchEngine_);
    if (url.empty()) url = homeUrl_;
    tab->url = url;
    tab->title = url == "cimium://newtab" ? L"Новая вкладка" : Utf8ToWide(url);
    tab->suspended = false;
    if (tab->webview) {
        LoadTabUrl(*tab);
    } else if (environment_ && !restarting_) {
        CreateController(tab);
    }
    UpdateAddress();
    SyncChrome();
}

std::string BrowserWindow::NewTabUrl() const {
    switch (newTabMode_) {
        case NewTabMode::Blank: return "about:blank";
        case NewTabMode::StartPage: return "cimium://newtab";
        default: return homeUrl_;
    }
}

void BrowserWindow::NewTab(const std::string& url, bool activate) {
    if (closing_) return;
    const bool hadTabs = !tabs_.empty();
    const size_t previousIndex = activeIndex_;
    auto tab = std::make_unique<Tab>();
    tab->id = nextTabId_++;
    tab->generation = engineGeneration_;
    tab->owner = this;
    const std::string target = url.empty() ? NewTabUrl() : url;
    tab->url = (target == "cimium://newtab" || target == "about:blank") ? target : NormalizeUrl(target, searchEngine_);
    if (tab->url.empty()) tab->url = homeUrl_;
    tab->title = tab->url == "cimium://newtab" ? L"Новая вкладка" : Utf8ToWide(tab->url);
    tab->lastActive = NowEpoch();
    Tab* raw = tab.get();
    tabs_.push_back(std::move(tab));

    if (activate && hadTabs) {
        activeIndex_ = previousIndex;
        if (environment_ && !restarting_) CreateController(raw);
        ActivateTab(tabs_.size() - 1);
        return;
    }
    if (activate || tabs_.size() == 1) {
        activeIndex_ = tabs_.size() - 1;
        if (environment_ && !restarting_) CreateController(raw);
    }
    UpdateAddress();
    SyncChrome();
    ResizeControls();
}

Tab* BrowserWindow::ActiveTab() {
    if (activeIndex_ >= tabs_.size()) return nullptr;
    return tabs_[activeIndex_].get();
}

Tab* BrowserWindow::FindTab(uint64_t id, uint64_t generation) {
    for (auto& tab : tabs_) {
        if (tab->id == id && (generation == 0 || tab->generation == generation)) return tab.get();
    }
    return nullptr;
}

void BrowserWindow::ActivateTab(size_t index) {
    if (index >= tabs_.size() || closing_) return;
    Tab* previous = ActiveTab();
    if (previous && index != activeIndex_ && suspendInactive_ && suspendDelayMin_ == 0 && !restarting_)
        SuspendTab(*previous);
    activeIndex_ = index;
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (tabs_[i]->controller)
            tabs_[i]->controller->put_IsVisible(i == activeIndex_ ? TRUE : FALSE);
    }
    Tab* current = ActiveTab();
    if (current) {
        current->lastActive = NowEpoch();
        ResumeTab(*current);
        if (environment_ && !restarting_) CreateController(current);
        if (current->controller) {
            RECT bounds{};
            GetClientRect(hwnd_, &bounds);
            bounds.top = chrome_.ContentTop();
            current->controller->put_Bounds(bounds);
            current->controller->put_IsVisible(TRUE);
        }
    }
    HideSuggestions();
    UpdateAddress();
    SyncChrome();
    ResizeControls();
}

void BrowserWindow::CloseTab(size_t index) {
    if (closing_ || index >= tabs_.size()) return;
    const bool wasActive = index == activeIndex_;
    Tab* tab = tabs_[index].get();
    if (tab->controller) tab->controller->Close();
    tabs_.erase(tabs_.begin() + static_cast<std::ptrdiff_t>(index));

    if (tabs_.empty()) {
        activeIndex_ = 0;
        NewTab(NewTabUrl(), true);
        return;
    }
    if (wasActive) activeIndex_ = std::min(index, tabs_.size() - 1);
    else if (index < activeIndex_) --activeIndex_;
    ActivateTab(activeIndex_);
    SyncChrome();
}

void BrowserWindow::NextTab(int delta) {
    if (tabs_.empty()) return;
    const int n = static_cast<int>(tabs_.size());
    const int next = (static_cast<int>(activeIndex_) + delta % n + n) % n;
    ActivateTab(static_cast<size_t>(next));
}

void BrowserWindow::SuspendTab(Tab& tab) {
    if (!tab.webview || tab.suspended || tab.loading || closing_) return;
    ComPtr<ICoreWebView2_3> webview3;
    if (FAILED(tab.webview->QueryInterface(IID_PPV_ARGS(&webview3)))) return;
    const uint64_t id = tab.id, generation = tab.generation;
    webview3->TrySuspend(Callback<ICoreWebView2TrySuspendCompletedHandler>(
        [this, id, generation, webview3](HRESULT error, BOOL result) -> HRESULT {
            if (Tab* t = FindTab(id, generation)) {
                t->suspended = SUCCEEDED(error) && result == TRUE;
                if (t->suspended && ActiveTab() == t) {
                    webview3->Resume();
                    t->suspended = false;
                }
                SyncChrome();
            }
            return S_OK;
        }).Get());
}

void BrowserWindow::ResumeTab(Tab& tab) {
    if (!tab.webview) return;
    if (ComPtr<ICoreWebView2_3> webview3; SUCCEEDED(tab.webview->QueryInterface(IID_PPV_ARGS(&webview3)))) {
        if (tab.suspended) webview3->Resume();
        tab.suspended = false;
    }
}

void BrowserWindow::SaveSession() {
    if (!db_.Handle()) return;
    std::vector<std::string> urls;
    urls.reserve(tabs_.size());
    for (const auto& tab : tabs_) if (!tab->url.empty()) urls.push_back(tab->url);
    db_.SaveSessionUrls(urls);
}

void BrowserWindow::RestartEngine() {
    if (closing_ || restarting_) return;
    restarting_ = true;
    SaveSession();
    std::vector<std::string> urls;
    for (const auto& tab : tabs_) if (!tab->url.empty()) urls.push_back(tab->url);
    const size_t oldActive = activeIndex_;
    ++engineGeneration_;
    for (auto& tab : tabs_) if (tab->controller) tab->controller->Close();
    tabs_.clear();
    environment_.Reset();
    engineStarting_ = false;

    for (const auto& url : urls) NewTab(url, false);
    if (tabs_.empty()) NewTab(NewTabUrl(), false);
    activeIndex_ = std::min(oldActive, tabs_.size() - 1);
    restarting_ = false;
    UpdateAddress();
    SyncChrome();
    ResizeControls();
    CreateEnvironment();
}

void BrowserWindow::RefreshAccountsFromActiveTab(std::function<void(size_t)> onDone) {
    Tab* tab = ActiveTab();
    if (!tab || !tab->webview) {
        if (onDone) onDone(0);
        ShowMessage(L"Сначала откройте страницу Google.");
        return;
    }
    ComPtr<ICoreWebView2_2> webview2;
    if (FAILED(tab->webview->QueryInterface(IID_PPV_ARGS(&webview2)))) {
        if (onDone) onDone(0);
        return;
    }
    ComPtr<ICoreWebView2CookieManager> manager;
    if (FAILED(webview2->get_CookieManager(&manager))) {
        if (onDone) onDone(0);
        return;
    }
    accounts_.RefreshFromCookiesAsync(manager.Get(), [this, onDone = std::move(onDone)](size_t count) mutable {
        if (closing_) return;
        SyncChrome();
        if (onDone) onDone(count);
    });
}

void BrowserWindow::ClearWebData(COREWEBVIEW2_BROWSING_DATA_KINDS kinds, const std::wstring& doneMessage) {
    Tab* tab = ActiveTab();
    if (!tab || !tab->webview) { ShowMessage(L"Откройте любую вкладку перед очисткой данных."); return; }
    ComPtr<ICoreWebView2_13> wv13;
    if (FAILED(tab->webview->QueryInterface(IID_PPV_ARGS(&wv13)))) {
        ShowMessage(L"Эта версия WebView2 не поддерживает очистку данных.");
        return;
    }
    ComPtr<ICoreWebView2Profile> profile;
    if (FAILED(wv13->get_Profile(&profile))) return;
    ComPtr<ICoreWebView2Profile2> profile2;
    if (FAILED(profile.As(&profile2))) {
        ShowMessage(L"Эта версия WebView2 не поддерживает очистку данных.");
        return;
    }
    // The ComPtr must outlive the two calls below: WebView2 add-refs the handler
    // only when the call is made, so a raw .Get() in a local would dangle.
    const auto handler = Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>(
        [this, doneMessage](HRESULT error) -> HRESULT {
            if (!closing_)
                ShowMessage(SUCCEEDED(error) ? doneMessage : L"Ошибка очистки данных: " + HResultText(error));
            return S_OK;
        });
    const HRESULT hr = kinds == static_cast<COREWEBVIEW2_BROWSING_DATA_KINDS>(0)
        ? profile2->ClearBrowsingDataAll(handler.Get())
        : profile2->ClearBrowsingData(kinds, handler.Get());
    if (FAILED(hr)) ShowMessage(L"Не удалось запустить очистку: " + HResultText(hr));
}

void BrowserWindow::UpdateSuggestions() {
    if (!suggestList_ || !addressEdit_) return;
    const std::string typed = ToLowerAscii(Trim(WideToUtf8(ControlText(addressEdit_))));
    if (typed.size() < 2) { HideSuggestions(); return; }
    std::vector<std::string> matches;
    auto consider = [&](const std::string& url) {
        if (url.empty() || url == "cimium://newtab") return;
        if (Contains(ToLowerAscii(url), typed) && std::find(matches.begin(), matches.end(), url) == matches.end())
            matches.push_back(url);
    };
    for (const auto& b : db_.Bookmarks()) consider(b.url);
    for (const auto& h : db_.History(300)) consider(h.url);
    if (matches.empty()) { HideSuggestions(); return; }
    SendMessageW(suggestList_, LB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < matches.size() && i < 6; ++i)
        SendMessageW(suggestList_, LB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(Utf8ToWide(matches[i]).c_str()));
    RECT editRect{};
    if (!GetWindowRect(addressEdit_, &editRect)) {
        HideSuggestions();
        return;
    }
    const int count = static_cast<int>(std::min<size_t>(matches.size(), 6));
    const int width = std::max(240, static_cast<int>(editRect.right - editRect.left));
    // suggestList_ is a popup window, so its position is in screen coordinates.
    MoveWindow(suggestList_, editRect.left, editRect.bottom + 2, width, count * 26 + 6, TRUE);
    ShowWindow(suggestList_, SW_SHOWNOACTIVATE);
}

void BrowserWindow::HideSuggestions() {
    if (suggestList_ && IsWindowVisible(suggestList_)) ShowWindow(suggestList_, SW_HIDE);
}

void BrowserWindow::ShowFindBar(bool show) {
    findVisible_ = show;
    if (show && findEdit_) {
        SetWindowTextW(findEdit_, L"");
        SetFocus(findEdit_);
    } else if (!show && addressEdit_) {
        Tab* tab = ActiveTab();
        if (tab && tab->webview) {
            if (ComPtr<ICoreWebView2_28> wv28; SUCCEEDED(tab->webview->QueryInterface(IID_PPV_ARGS(&wv28)))) {
                ComPtr<ICoreWebView2Find> find;
                if (SUCCEEDED(wv28->get_Find(&find)) && find) find->Stop();
            }
        }
        findStatus_.clear();
        SetFocus(hwnd_);
    }
    ResizeControls();
    SyncChrome();
}

void BrowserWindow::UpdateFindStatus() {
    if (!findVisible_) return;
    Tab* tab = ActiveTab();
    if (!tab || !tab->webview) { findStatus_.clear(); SyncChrome(); return; }
    ComPtr<ICoreWebView2_28> wv28;
    if (FAILED(tab->webview->QueryInterface(IID_PPV_ARGS(&wv28)))) {
        findStatus_ = L"Обновите WebView2";
        SyncChrome();
        return;
    }
    ComPtr<ICoreWebView2Find> find;
    if (FAILED(wv28->get_Find(&find)) || !find) { findStatus_.clear(); SyncChrome(); return; }
    INT32 count = 0, active = 0;
    find->get_MatchCount(&count);
    find->get_ActiveMatchIndex(&active);
    findStatus_ = count > 0 ? std::to_wstring(active + 1) + L" / " + std::to_wstring(count)
                            : (ControlText(findEdit_).empty() ? L"" : L"Нет совпадений");
    SyncChrome();
}

void BrowserWindow::DoFind(bool next) {
    if (!findVisible_ || !findEdit_) return;
    Tab* tab = ActiveTab();
    if (!tab || !tab->webview) return;
    ComPtr<ICoreWebView2_28> wv28;
    if (FAILED(tab->webview->QueryInterface(IID_PPV_ARGS(&wv28)))) return;
    ComPtr<ICoreWebView2Find> find;
    if (FAILED(wv28->get_Find(&find)) || !find) return;
    const std::wstring term = ControlText(findEdit_);
    if (next || term.empty()) {
        ComPtr<ICoreWebView2Environment15> env15;
        ComPtr<ICoreWebView2FindOptions> options;
        if (environment_ && SUCCEEDED(environment_.As(&env15)) && env15 &&
            SUCCEEDED(env15->CreateFindOptions(&options)) && options)
            options->put_FindTerm(term.c_str());
        if (options) {
            find->Start(options.Get(), Callback<ICoreWebView2FindStartCompletedHandler>(
                [this](HRESULT) -> HRESULT { UpdateFindStatus(); return S_OK; }).Get());
        }
    } else {
        find->FindNext();
        UpdateFindStatus();
    }
}

void BrowserWindow::AdjustZoom(double delta) {
    Tab* tab = ActiveTab();
    if (!tab || !tab->controller) return;
    double zoom = 1.0;
    tab->controller->get_ZoomFactor(&zoom);
    zoom = std::clamp(zoom + delta, 0.5, 3.0);
    tab->controller->put_ZoomFactor(zoom);
}

void BrowserWindow::ToggleFullscreen() {
    if (!fullscreen_) {
        GetWindowRect(hwnd_, &savedWindowRect_);
        fullscreen_ = true;
        SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
                     SWP_SHOWWINDOW);
    } else {
        fullscreen_ = false;
        SetWindowPos(hwnd_, HWND_NOTOPMOST, savedWindowRect_.left, savedWindowRect_.top,
                     savedWindowRect_.right - savedWindowRect_.left,
                     savedWindowRect_.bottom - savedWindowRect_.top, SWP_SHOWWINDOW);
    }
    ResizeControls();
}

void BrowserWindow::ResizeControls() {
    if (!hwnd_) return;
    RECT client{};
    GetClientRect(hwnd_, &client);
    const int w = client.right, h = client.bottom;
    const UINT dpi = GetDpiForWindow(hwnd_);
    chrome_.Resize(w, h, dpi > 0 ? static_cast<float>(dpi) / 96.0f : 1.0f);
    const RECT er = chrome_.AddressEditRect();
    Move(addressEdit_, er.left, er.top, er.right - er.left, er.bottom - er.top, true);
    const RECT fr = chrome_.FindEditRect();
    if (findVisible_) {
        Move(findEdit_, fr.left, fr.top, std::max<int>(40, static_cast<int>(fr.right - fr.left)),
         fr.bottom - fr.top, true);
    } else if (findEdit_) {
        ShowWindow(findEdit_, SW_HIDE);
    }
    if (Tab* tab = ActiveTab(); tab && tab->controller) {
        RECT bounds{0, chrome_.ContentTop(), w, h};
        tab->controller->put_Bounds(bounds);
    }
}

void BrowserWindow::OnChromeMouseMove(int x, int y) {
    Chrome::Hit hit = chrome_.HitTest(x, y);
    if (hit != hover_) {
        hover_ = hit;
        chrome_.SetHover(hit, false);
        chrome_.SetTooltip(std::wstring());
        tooltipShown_ = false;
        hoverSince_ = GetTickCount64();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    {
        TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
        TrackMouseEvent(&tme);
    }
    if (hit.kind != Chrome::Hit::None && !tooltipShown_ && GetTickCount64() - hoverSince_ > kHoverDelayMs) {
        if (const wchar_t* text = chrome_.TooltipFor(hit)) {
            chrome_.SetTooltip(text);
            tooltipShown_ = true;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
    HCURSOR cursor = LoadCursorW(nullptr, IDC_ARROW);
    if (hit.kind == Chrome::Hit::Caption) cursor = LoadCursorW(nullptr, IDC_ARROW);
    SetCursor(cursor);
}

void BrowserWindow::OnChromeMouseLeave() {
    hover_ = Chrome::Hit{};
    chrome_.SetHover(Chrome::Hit{}, false);
    chrome_.SetTooltip(std::wstring());
    tooltipShown_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void BrowserWindow::OnChromeDoubleClick(const Chrome::Hit& hit) {
    if (hit.kind == Chrome::Hit::Caption) {
        ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
    }
}

void BrowserWindow::OnChromeMiddleClick(const Chrome::Hit& hit) {
    if (hit.kind == Chrome::Hit::Tab || hit.kind == Chrome::Hit::TabClose) {
        if (hit.index >= 0) CloseTab(static_cast<size_t>(hit.index));
    } else if (hit.kind == Chrome::Hit::NewTab) {
        NewTab(NewTabUrl(), true);
    }
}

void BrowserWindow::OnChromeClick(const Chrome::Hit& hit, int, int) {
    HideSuggestions();
    Tab* tab = ActiveTab();
    switch (hit.kind) {
        case Chrome::Hit::Caption:
            SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            break;
        case Chrome::Hit::Minimize: ShowWindow(hwnd_, SW_MINIMIZE); break;
        case Chrome::Hit::Maximize: ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE); break;
        case Chrome::Hit::Close: PostMessageW(hwnd_, WM_CLOSE, 0, 0); break;
        case Chrome::Hit::Back: if (tab && tab->webview) tab->webview->GoBack(); break;
        case Chrome::Hit::Forward: if (tab && tab->webview) tab->webview->GoForward(); break;
        case Chrome::Hit::Reload: if (tab && tab->webview) tab->webview->Reload(); break;
        case Chrome::Hit::Home: NavigateActive(homeUrl_); break;
        case Chrome::Hit::AddressStar: {
            if (!tab || tab->url.empty()) break;
            if (const int existing = db_.BookmarkId(tab->url); existing > 0)
                db_.DeleteBookmark(existing);
            else
                db_.AddBookmark(WideToUtf8(tab->title), tab->url);
            SyncChrome();
            break;
        }
        case Chrome::Hit::AddressProxy: ShowSettingsDialog(2); break;
        case Chrome::Hit::NewTab: NewTab(NewTabUrl(), true); break;
        case Chrome::Hit::Tab:
            if (hit.index >= 0) ActivateTab(static_cast<size_t>(hit.index));
            break;
        case Chrome::Hit::TabClose:
            if (hit.index >= 0) CloseTab(static_cast<size_t>(hit.index));
            break;
        case Chrome::Hit::ActionBookmarks: ShowBookmarksDialog(); break;
        case Chrome::Hit::ActionHistory: ShowHistoryDialog(); break;
        case Chrome::Hit::ActionAccounts: ShowAccountsDialog(); break;
        case Chrome::Hit::ActionSettings: ShowSettingsDialog(0); break;
        case Chrome::Hit::BookmarkChip: {
            if (hit.index >= 0) {
                const auto bookmarks = db_.Bookmarks();
                if (static_cast<size_t>(hit.index) < bookmarks.size())
                    NavigateActive(bookmarks[static_cast<size_t>(hit.index)].url);
            }
            break;
        }
        case Chrome::Hit::FindPrev: DoFind(false); break;
        case Chrome::Hit::FindNext: DoFind(true); break;
        case Chrome::Hit::FindClose: ShowFindBar(false); break;
        default: break;
    }
}

void BrowserWindow::OnCommand(int id, int notification, HWND control) {
    if (id == ID_ADDRESS && notification == EN_KILLFOCUS) {
        addressFocused_ = false;
        SyncChrome();
        return;
    }
    if (id == ID_ADDRESS && notification == EN_CHANGE) {
        UpdateSuggestions();
        return;
    }
    if (control == findEdit_ && notification == EN_CHANGE) {
        DoFind(true);
        return;
    }
    if (control == suggestList_ && notification == LBN_SELCHANGE) {
        const int sel = static_cast<int>(SendMessageW(suggestList_, LB_GETCURSEL, 0, 0));
        if (sel >= 0) {
            wchar_t buf[2048]{};
            SendMessageW(suggestList_, LB_GETTEXT, sel, reinterpret_cast<LPARAM>(buf));
            SetControlText(addressEdit_, buf);
            SendMessageW(addressEdit_, EM_SETSEL, 0, -1);
        }
        return;
    }
    if (control == suggestList_ && notification == LBN_DBLCLK) {
        HideSuggestions();
        OnAddressEnter();
        return;
    }
    if (notification != 0) return; // accelerator / menu command only

    switch (id) {
        case ID_BACK: if (Tab* t = ActiveTab(); t && t->webview) t->webview->GoBack(); break;
        case ID_FORWARD: if (Tab* t = ActiveTab(); t && t->webview) t->webview->GoForward(); break;
        case ID_RELOAD: if (Tab* t = ActiveTab(); t && t->webview) t->webview->Reload(); break;
        case ID_HOME: NavigateActive(homeUrl_); break;
        case ID_ADDRESS:
            if (addressEdit_) {
                SetFocus(addressEdit_);
                SendMessageW(addressEdit_, EM_SETSEL, 0, -1);
            }
            break;
        case ID_NEW_TAB: NewTab(NewTabUrl(), true); break;
        case ID_CLOSE_TAB: CloseTab(activeIndex_); break;
        case ID_BOOKMARK_CURRENT: OnChromeClick(Chrome::Hit{Chrome::Hit::AddressStar, -1}, 0, 0); break;
        case ID_BOOKMARKS: ShowBookmarksDialog(); break;
        case ID_HISTORY: ShowHistoryDialog(); break;
        case ID_ACCOUNTS: ShowAccountsDialog(); break;
        case ID_SETTINGS: ShowSettingsDialog(0); break;
        case ID_FIND: ShowFindBar(!findVisible_); break;
        case ID_FIND_NEXT:
            if (findVisible_) DoFind(true); else { ShowFindBar(true); }
            break;
        case ID_FIND_PREV:
            if (findVisible_) DoFind(false); else { ShowFindBar(true); }
            break;
        case ID_TOGGLE_BOOKMARKS_BAR:
            showBookmarksBar_ = !showBookmarksBar_;
            db_.SetSettingBool("show_bookmarks_bar", showBookmarksBar_);
            ResizeControls();
            SyncChrome();
            break;
        case ID_ZOOM_IN: AdjustZoom(0.1); break;
        case ID_ZOOM_OUT: AdjustZoom(-0.1); break;
        case ID_ZOOM_RESET:
            if (Tab* t = ActiveTab(); t && t->controller) t->controller->put_ZoomFactor(1.0);
            break;
        case ID_FULLSCREEN: ToggleFullscreen(); break;
        case ID_NEXT_TAB: NextTab(1); break;
        case ID_PREV_TAB: NextTab(-1); break;
        default:
            if (id >= ID_TAB_1 && id < ID_TAB_1 + 8) {
                const size_t index = static_cast<size_t>(id - ID_TAB_1);
                if (index < tabs_.size()) ActivateTab(index);
            }
            break;
    }
}

void BrowserWindow::OnAddressEnter() {
    if (!addressEdit_) return;
    HideSuggestions();
    NavigateActive(WideToUtf8(ControlText(addressEdit_)));
    SetFocus(hwnd_);
}

LRESULT CALLBACK BrowserWindow::AddressEditProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<BrowserWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) {
        if (message == WM_SETFOCUS) {
            self->addressFocused_ = true;
            self->SyncChrome();
        } else if (message == WM_KEYDOWN) {
            if (wParam == VK_RETURN) { self->OnAddressEnter(); return 0; }
            if (wParam == VK_ESCAPE) {
                self->HideSuggestions();
                if (Tab* tab = self->ActiveTab())
                    SetControlText(hwnd, tab->url == "cimium://newtab" ? L"" : Utf8ToWide(tab->url));
                SetFocus(self->hwnd_);
                return 0;
            }
        }
        if (self->oldAddressProc_)
            return CallWindowProcW(self->oldAddressProc_, hwnd, message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT CALLBACK BrowserWindow::FindEditProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<BrowserWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self && message == WM_KEYDOWN) {
        if (wParam == VK_RETURN) { self->DoFind(true); return 0; }
        if (wParam == VK_ESCAPE) { self->ShowFindBar(false); return 0; }
    }
    if (self && self->oldFindProc_)
        return CallWindowProcW(self->oldFindProc_, hwnd, message, wParam, lParam);
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

void BrowserWindow::ShowMessage(const std::wstring& text, const wchar_t* title, HWND parent) {
    HWND target = parent ? parent : hwnd_;
    if (!parent && !IsWindowEnabled(hwnd_)) {
        const HWND popup = GetLastActivePopup(hwnd_);
        if (popup && popup != hwnd_ && IsWindow(popup)) target = popup;
    }
    MessageBoxW(target, text.c_str(), title, MB_OK | MB_ICONINFORMATION);
}

void BrowserWindow::Shutdown() {
    if (closing_) return;
    closing_ = true;
    KillTimer(hwnd_, kSuspendTimer);
    KillTimer(hwnd_, kHoverTimer);
    SaveSession();
    SaveWindowState();
    for (auto& tab : tabs_) if (tab->controller) tab->controller->Close();
    tabs_.clear();
    environment_.Reset();
    if (addressEdit_ && oldAddressProc_) {
        SetWindowLongPtrW(addressEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(oldAddressProc_));
        oldAddressProc_ = nullptr;
    }
    if (findEdit_ && oldFindProc_) {
        SetWindowLongPtrW(findEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(oldFindProc_));
        oldFindProc_ = nullptr;
    }
    if (addressEdit_) { DeleteObject(reinterpret_cast<HFONT>(SendMessageW(addressEdit_, WM_GETFONT, 0, 0))); }
    if (findEdit_) { DeleteObject(reinterpret_cast<HFONT>(SendMessageW(findEdit_, WM_GETFONT, 0, 0))); }
    if (suggestList_) { DeleteObject(reinterpret_cast<HFONT>(SendMessageW(suggestList_, WM_GETFONT, 0, 0))); }
    if (addressBrush_) { DeleteObject(addressBrush_); addressBrush_ = nullptr; }
    if (findBrush_) { DeleteObject(findBrush_); findBrush_ = nullptr; }
    if (listBrush_) { DeleteObject(listBrush_); listBrush_ = nullptr; }
}

LRESULT CALLBACK BrowserWindow::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    BrowserWindow* self = reinterpret_cast<BrowserWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        if (!self) {
            self = new BrowserWindow(hwnd);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);

    switch (message) {
        case WM_CREATE:
            if (!self->Initialize()) return -1;
            return 0;
        case WM_NCCALCSIZE:
            if (wParam != FALSE) {
                // Frameless: the whole window is client area, but a maximized
                // window must stay inside the monitor work area.
                if (IsZoomed(hwnd)) {
                    auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
                    MONITORINFO mi{};
                    mi.cbSize = sizeof(mi);
                    if (params && GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi))
                        params->rgrc[0] = mi.rcWork;
                }
                return 0;
            }
            break;
        case WM_NCHITTEST: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd, &pt);
            const Chrome::Hit hit = self->chrome_.HitTest(pt.x, pt.y);
            if (hit.kind != Chrome::Hit::None && hit.kind != Chrome::Hit::Caption) return HTCLIENT;
            RECT rc{};
            GetClientRect(hwnd, &rc);
            const int border = 8;
            if (!IsZoomed(hwnd)) {
                if (pt.x < border) {
                    if (pt.y < border) return HTTOPLEFT;
                    if (pt.y >= rc.bottom - border) return HTBOTTOMLEFT;
                    return HTLEFT;
                }
                if (pt.x >= rc.right - border) {
                    if (pt.y < border) return HTTOPRIGHT;
                    if (pt.y >= rc.bottom - border) return HTBOTTOMRIGHT;
                    return HTRIGHT;
                }
                if (pt.y >= rc.bottom - border) return HTBOTTOM;
            }
            if (hit.kind == Chrome::Hit::Caption) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_CLOSE:
            self->Shutdown();
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        case WM_NCDESTROY: {
            BrowserWindow* dead = reinterpret_cast<BrowserWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            delete dead;
            return DefWindowProcW(hwnd, message, wParam, lParam);
        }
        case WM_SIZE:
            self->ApplyWindowAttributes();
            self->chrome_.Configure(self->palette_, self->compactMode_, self->roundedCorners_,
                                    IsZoomed(hwnd) != FALSE, true);
            self->ResizeControls();
            return 0;
        case WM_DPICHANGED: {
            auto* suggested = reinterpret_cast<RECT*>(lParam);
            if (suggested) {
                SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                             suggested->right - suggested->left, suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            self->ResizeControls();
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
            if (info) {
                info->ptMinTrackSize.x = 820;
                info->ptMinTrackSize.y = 520;
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            self->chrome_.Paint(dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return TRUE;
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            HWND control = reinterpret_cast<HWND>(lParam);
            HBRUSH brush = self->addressBrush_;
            if (control == self->findEdit_) brush = self->findBrush_;
            else if (control == self->suggestList_ || message == WM_CTLCOLORLISTBOX) brush = self->listBrush_;
            SetBkMode(dc, OPAQUE);
            SetTextColor(dc, ToColorRef(self->palette_.text));
            return reinterpret_cast<LRESULT>(brush ? brush : GetStockObject(WHITE_BRUSH));
        }
        case WM_MOUSEMOVE: {
            self->OnChromeMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            break; // let DefWindowProc handle WM_MOUSELEAVE tracking if needed
        }
        case WM_MOUSELEAVE:
            self->OnChromeMouseLeave();
            return 0;
        case WM_LBUTTONDOWN: {
            const Chrome::Hit hit = self->chrome_.HitTest(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            self->chrome_.SetHover(hit, true);
            self->hover_ = hit;
            self->chrome_.SetTooltip(std::wstring());
            self->tooltipShown_ = false;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONUP: {
            const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            const Chrome::Hit hit = self->chrome_.HitTest(x, y);
            self->chrome_.SetHover(hit, false);
            if (hit.kind != Chrome::Hit::None) self->OnChromeClick(hit, x, y);
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            const Chrome::Hit hit = self->chrome_.HitTest(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            self->OnChromeDoubleClick(hit);
            return 0;
        }
        case WM_MBUTTONUP: {
            const Chrome::Hit hit = self->chrome_.HitTest(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            self->OnChromeMiddleClick(hit);
            return 0;
        }
        case WM_RBUTTONUP:
        case WM_NCRBUTTONUP: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const bool onCaption = (message == WM_NCRBUTTONUP)
                ? (wParam == HTCAPTION)
                : (self->chrome_.HitTest(pt.x, pt.y).kind == Chrome::Hit::Caption);
            if (onCaption) {
                HMENU menu = GetSystemMenu(hwnd, FALSE);
                if (menu) {
                    if (message == WM_RBUTTONUP) ClientToScreen(hwnd, &pt);
                    const INT_PTR cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY,
                                                       pt.x, pt.y, 0, hwnd, nullptr);
                    if (cmd) SendMessageW(hwnd, WM_SYSCOMMAND, static_cast<WPARAM>(cmd), 0);
                }
                return 0;
            }
            break;
        }
        case WM_ACTIVATE:
            self->chrome_.Configure(self->palette_, self->compactMode_, self->roundedCorners_,
                                    IsZoomed(hwnd) != FALSE, LOWORD(wParam) != WA_INACTIVE);
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE && self->findVisible_) { self->ShowFindBar(false); return 0; }
            if ((GetKeyState(VK_CONTROL) & 0x8000) && wParam == VK_TAB) {
                self->NextTab((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1);
                return 0;
            }
            break;
        case WM_COMMAND:
            self->OnCommand(LOWORD(wParam), HIWORD(wParam), reinterpret_cast<HWND>(lParam));
            return 0;
        case WM_TIMER:
            if (wParam == kSuspendTimer) {
                const int64_t now = NowEpoch();
                for (auto& tab : self->tabs_) {
                    if (tab.get() == self->ActiveTab() || tab->suspended || !tab->webview || tab->loading) continue;
                    const int64_t delay = std::max<int64_t>(5, self->suspendDelayMin_ * 60);
                    if (self->suspendInactive_ && now - tab->lastActive >= delay) self->SuspendTab(*tab);
                }
            }
            return 0;
        case WM_QUERYENDSESSION:
            self->SaveSession();
            self->SaveWindowState();
            return TRUE;
        default:
            break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

int RunBrowser() {
    // Per-monitor DPI awareness (Windows 10 1703+), graceful fallback.
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        using SetDpiCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
        if (auto fn = reinterpret_cast<SetDpiCtxFn>(GetProcAddress(user32, "SetProcessDpiAwarenessContext")))
            fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        else
            SetProcessDPIAware();
    }

    Gdiplus::GdiplusStartupInput gdiplusInput{};
    ULONG_PTR gdiplusToken = 0;
    if (Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusInput, nullptr) != Gdiplus::Ok) {
        MessageBoxW(nullptr, L"Не удалось инициализировать GDI+.", L"cimium", MB_OK | MB_ICONERROR);
        return 1;
    }

    const HRESULT coResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool uninitializeCom = SUCCEEDED(coResult);
    int result = 1;
    if (!BrowserWindow::RegisterClass()) {
        MessageBoxW(nullptr, L"Не удалось зарегистрировать окно cimium.", L"cimium", MB_OK | MB_ICONERROR);
        if (uninitializeCom) CoUninitialize();
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return result;
    }

    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, kBrowserClass, L"cimium",
                                WS_POPUP | WS_THICKFRAME | WS_CAPTION | WS_SYSMENU |
                                WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, 1180, 760,
                                nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) {
        if (uninitializeCom) CoUninitialize();
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return result;
    }
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    ACCEL accelerators[] = {
        {FVIRTKEY | FCONTROL, 'L', BrowserWindow::ID_ADDRESS},
        {FVIRTKEY | FCONTROL, 'T', BrowserWindow::ID_NEW_TAB},
        {FVIRTKEY | FCONTROL, 'W', BrowserWindow::ID_CLOSE_TAB},
        {FVIRTKEY | FCONTROL, 'R', BrowserWindow::ID_RELOAD},
        {FVIRTKEY | FCONTROL, 'D', BrowserWindow::ID_BOOKMARK_CURRENT},
        {FVIRTKEY | FCONTROL, 'F', BrowserWindow::ID_FIND},
        {FVIRTKEY | FCONTROL, 'H', BrowserWindow::ID_HISTORY},
        {FVIRTKEY | FCONTROL, 'B', BrowserWindow::ID_TOGGLE_BOOKMARKS_BAR},
        {FVIRTKEY | FCONTROL, VK_OEM_COMMA, BrowserWindow::ID_SETTINGS},
        {FVIRTKEY | FCONTROL, VK_OEM_PLUS, BrowserWindow::ID_ZOOM_IN},
        {FVIRTKEY | FCONTROL, VK_OEM_MINUS, BrowserWindow::ID_ZOOM_OUT},
        {FVIRTKEY | FCONTROL, '0', BrowserWindow::ID_ZOOM_RESET},
        {FVIRTKEY | FCONTROL, VK_ADD, BrowserWindow::ID_ZOOM_IN},
        {FVIRTKEY | FCONTROL, VK_SUBTRACT, BrowserWindow::ID_ZOOM_OUT},
        {FVIRTKEY | FCONTROL, '1', BrowserWindow::ID_TAB_1},
        {FVIRTKEY | FCONTROL, '2', BrowserWindow::ID_TAB_2},
        {FVIRTKEY | FCONTROL, '3', BrowserWindow::ID_TAB_3},
        {FVIRTKEY | FCONTROL, '4', BrowserWindow::ID_TAB_4},
        {FVIRTKEY | FCONTROL, '5', BrowserWindow::ID_TAB_5},
        {FVIRTKEY | FCONTROL, '6', BrowserWindow::ID_TAB_6},
        {FVIRTKEY | FCONTROL, '7', BrowserWindow::ID_TAB_7},
        {FVIRTKEY | FCONTROL, '8', BrowserWindow::ID_TAB_8},
        {FVIRTKEY | FALT, VK_LEFT, BrowserWindow::ID_BACK},
        {FVIRTKEY | FALT, VK_RIGHT, BrowserWindow::ID_FORWARD},
        {FVIRTKEY, VK_F3, BrowserWindow::ID_FIND_NEXT},
        {FVIRTKEY | FSHIFT, VK_F3, BrowserWindow::ID_FIND_PREV},
        {FVIRTKEY, VK_F11, BrowserWindow::ID_FULLSCREEN},
    };
    const HACCEL acceleratorTable = CreateAcceleratorTableW(
        accelerators, static_cast<int>(sizeof(accelerators) / sizeof(accelerators[0])));
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!acceleratorTable || !TranslateAcceleratorW(hwnd, acceleratorTable, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (acceleratorTable) DestroyAcceleratorTable(acceleratorTable);
    result = static_cast<int>(msg.wParam);
    if (uninitializeCom) CoUninitialize();
    Gdiplus::GdiplusShutdown(gdiplusToken);
    return result;
}

} // namespace cimium
