#include "Browser.h"

#include <shellapi.h>
#include <cstddef>
#include <sstream>
#include <system_error>
#include <utility>

namespace cimium {

namespace {
const wchar_t* kBrowserClass = L"CimiumBrowserWindow";
constexpr int kContentTop = 76;

std::wstring ToWide(const char* utf8) { return Utf8ToWide(utf8); }

void SetFont(HWND control, HFONT font) {
    if (control && font) SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
}

void Move(HWND control, int x, int y, int width, int height) {
    if (control) MoveWindow(control, x, y, width, height, TRUE);
}

std::wstring HResultText(HRESULT hr) {
    std::wostringstream out;
    out << L"0x" << std::hex << std::uppercase << static_cast<unsigned long>(hr);
    return out.str();
}
} // namespace

BrowserWindow::BrowserWindow(HWND hwnd) : hwnd_(hwnd), accounts_(db_) {}

BrowserWindow::~BrowserWindow() {
    Shutdown();
    if (font_) { DeleteObject(font_); font_ = nullptr; }
}

bool BrowserWindow::RegisterClass() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = &BrowserWindow::WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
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
    font_ = CreateFontW(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    CreateControls();

    std::vector<std::string> urls;
    if (restoreSession_) urls = db_.SessionUrls();
    if (urls.empty()) urls.push_back(homeUrl_);
    for (size_t i = 0; i < urls.size(); ++i) NewTab(urls[i], false);
    if (tabs_.empty()) NewTab(homeUrl_, false);
    activeIndex_ = 0;
    UpdateTabUi();
    ResizeControls();
    CreateEnvironment();
    return true;
}

void BrowserWindow::LoadSettings() {
    homeUrl_ = db_.GetSetting("homepage", homeUrl_);
    searchEngine_ = SearchEngineFromName(db_.GetSetting("search_engine", "Google"));
    restoreSession_ = db_.GetSettingBool("restore_session", true);
    suspendInactive_ = db_.GetSettingBool("suspend_inactive", true);
    devToolsEnabled_ = db_.GetSettingBool("devtools", false);
    allowPermissions_ = db_.GetSettingBool("allow_permissions", false);
    ignoreTlsErrors_ = db_.GetSettingBool("ignore_tls_errors", false);
    language_ = db_.GetSetting("language", "ru-RU");
    if (homeUrl_.empty()) homeUrl_ = "https://www.google.com/";
    if (language_.empty()) language_ = "ru-RU";
}

void BrowserWindow::CreateControls() {
    auto makeButton = [this](HWND& target, int id, const char* text) {
        const std::wstring label = ToWide(text);
        target = CreateWindowExW(0, L"BUTTON", label.c_str(),
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                 0, 0, 34, 28, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                 GetModuleHandleW(nullptr), nullptr);
        SetFont(target, font_);
    };
    makeButton(backButton_, ID_BACK, "←");
    makeButton(forwardButton_, ID_FORWARD, "→");
    makeButton(reloadButton_, ID_RELOAD, "↻");
    makeButton(homeButton_, ID_HOME, "⌂");
    makeButton(goButton_, ID_GO, "Перейти");
    makeButton(newTabButton_, ID_NEW_TAB, "+");
    makeButton(closeTabButton_, ID_CLOSE_TAB, "×");
    makeButton(bookmarksButton_, ID_BOOKMARKS, "Закладки");
    makeButton(historyButton_, ID_HISTORY, "История");
    makeButton(accountsButton_, ID_ACCOUNTS, "Google");
    makeButton(proxyButton_, ID_PROXY, "Прокси");
    makeButton(settingsButton_, ID_SETTINGS, "Настройки");

    addressEdit_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                   WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
                                   0, 0, 500, 28, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_ADDRESS)),
                                   GetModuleHandleW(nullptr), nullptr);
    SetFont(addressEdit_, font_);
    SendMessageW(addressEdit_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Адрес сайта или поисковый запрос"));
    oldAddressProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
        addressEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&BrowserWindow::AddressEditProc)));
    SetWindowLongPtrW(addressEdit_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    tabsCombo_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                                 0, 0, 300, 180, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TABS)),
                                 GetModuleHandleW(nullptr), nullptr);
    SetFont(tabsCombo_, font_);
}

void BrowserWindow::CreateEnvironment() {
    if (closing_ || engineStarting_ || environment_) return;
    engineStarting_ = true;
    const uint64_t generation = engineGeneration_;

    auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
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
        ShowMessage(L"WebView2 Runtime недоступен или не смог запуститься.\n" +
                    HResultText(error) +
                    L"\nУстановите WebView2 Evergreen Runtime и перезапустите cimium.",
                    L"Ошибка WebView2");
        return;
    }
    environment_ = environment;
    // Restore session metadata for every tab, but create a WebView2 controller
    // only for the visible tab. Other tabs are initialized by ActivateTab.
    if (Tab* active = ActiveTab()) {
        if (!active->webview && !active->controllerPending) CreateController(active);
    }
    UpdateTabUi();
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
                bounds.top = kContentTop;
                tab->controller->put_Bounds(bounds);
                tab->controller->put_IsVisible(ActiveTab() == tab ? TRUE : FALSE);
                ComPtr<ICoreWebView2> webview;
                if (SUCCEEDED(tab->controller->get_CoreWebView2(&webview))) {
                    tab->webview = webview;
                    SetupTab(*tab);
                    if (!tab->url.empty())
                        tab->webview->Navigate(Utf8ToWide(tab->url).c_str());
                }
                UpdateTabUi();
                return S_OK;
            }).Get());
    if (FAILED(hr)) {
        tab->controllerPending = false;
        ShowMessage(L"CreateCoreWebView2Controller: " + HResultText(hr));
    }
}

void BrowserWindow::SetupTab(Tab& tab) {
    if (!tab.webview) return;
    ComPtr<ICoreWebView2Settings> settings;
    if (SUCCEEDED(tab.webview->get_Settings(&settings)) && settings) {
        settings->put_IsWebMessageEnabled(TRUE);
        settings->put_AreDefaultScriptDialogsEnabled(TRUE);
        settings->put_AreDevToolsEnabled(devToolsEnabled_ ? TRUE : FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_AreDefaultContextMenusEnabled(TRUE);
        settings->put_IsZoomControlEnabled(TRUE);
        ComPtr<ICoreWebView2Settings3> settings3;
        if (SUCCEEDED(settings->QueryInterface(IID_PPV_ARGS(&settings3))))
            settings3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
    }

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
                    if (ActiveTab() == t) UpdateTabUi();
                }
                return S_OK;
            }).Get(), &token);

    tab.webview->add_SourceChanged(
        Callback<ICoreWebView2SourceChangedEventHandler>(
            [this, id, generation](ICoreWebView2* sender, ICoreWebView2SourceChangedEventArgs*) -> HRESULT {
                if (Tab* t = FindTab(id, generation)) {
                    CoString source;
                    if (SUCCEEDED(sender->get_Source(source.addr())) && source) {
                        t->url = WideToUtf8(source.str());
                        if (ActiveTab() == t) UpdateAddress();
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

    ComPtr<ICoreWebView2_10> webview10;
    if (SUCCEEDED(tab.webview->QueryInterface(IID_PPV_ARGS(&webview10)))) {
        webview10->add_BasicAuthenticationRequested(
            Callback<ICoreWebView2BasicAuthenticationRequestedEventHandler>(
                [this](ICoreWebView2*, ICoreWebView2BasicAuthenticationRequestedEventArgs* args) -> HRESULT {
                    if (!closing_) OnBasicAuthentication(args);
                    return S_OK;
                }).Get(), &token);
    }
}

void BrowserWindow::OnNavigationStarting(Tab& tab, ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) {
    if (!args) return;
    CoString uri;
    if (SUCCEEDED(args->get_Uri(uri.addr())) && uri) tab.url = WideToUtf8(uri.str());
    if (ActiveTab() == &tab) UpdateAddress();
}

void BrowserWindow::OnNavigationCompleted(Tab& tab, ICoreWebView2* sender, ICoreWebView2NavigationCompletedEventArgs*) {
    if (!sender) return;
    CoString source, title;
    if (SUCCEEDED(sender->get_Source(source.addr())) && source) tab.url = WideToUtf8(source.str());
    if (SUCCEEDED(sender->get_DocumentTitle(title.addr())) && title && !title.str().empty()) tab.title = title.str();
    if (tab.title.empty()) tab.title = Utf8ToWide(tab.url);
    db_.AddHistory(WideToUtf8(tab.title), tab.url);

    // All tabs use the same environment/profile. Read the account chooser
    // after every completed navigation: a third-party OAuth flow can return
    // to a non-Google top-level URL while the Google cookie has changed.
    {
        ComPtr<ICoreWebView2_2> webview2;
        if (SUCCEEDED(sender->QueryInterface(IID_PPV_ARGS(&webview2)))) {
            ComPtr<ICoreWebView2CookieManager> manager;
            if (SUCCEEDED(webview2->get_CookieManager(&manager)))
                accounts_.RefreshFromCookiesAsync(manager.Get(), [this](size_t) {
                    if (!closing_) UpdateTabUi();
                });
        }
    }
    if (ActiveTab() == &tab) UpdateTabUi();
    SaveSession();
    if (suspendInactive_ && ActiveTab() != &tab && !restarting_) SuspendTab(tab);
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
    // For origin 401 responses and for proxies without saved credentials,
    // leave the response untouched so WebView2 can show its default dialog.
}

void BrowserWindow::NavigateActive(const std::string& rawUrl) {
    Tab* tab = ActiveTab();
    if (!tab) return;
    std::string url = NormalizeUrl(rawUrl, searchEngine_);
    if (url.empty()) url = homeUrl_;
    tab->url = url;
    tab->title = Utf8ToWide(url);
    if (tab->webview) {
        tab->webview->Navigate(Utf8ToWide(url).c_str());
    } else if (environment_ && !restarting_) {
        // The controller may not have been created yet (lazy tab or a retry
        // after a failed creation). Its callback navigates to tab->url.
        CreateController(tab);
    }
    UpdateAddress();
}

void BrowserWindow::NewTab(const std::string& url, bool activate) {
    if (closing_) return;
    const bool hadTabs = !tabs_.empty();
    const size_t previousIndex = activeIndex_;
    auto tab = std::make_unique<Tab>();
    tab->id = nextTabId_++;
    tab->generation = engineGeneration_;
    tab->owner = this;
    tab->url = url.empty() ? homeUrl_ : NormalizeUrl(url, searchEngine_);
    if (tab->url.empty()) tab->url = homeUrl_;
    tab->title = Utf8ToWide(tab->url);
    Tab* raw = tab.get();
    tabs_.push_back(std::move(tab));

    if (activate && hadTabs) {
        // Keep activeIndex_ on the old tab until ActivateTab so that it can
        // suspend/hide the previous page and then activate the new one.
        activeIndex_ = previousIndex;
        if (environment_ && !restarting_) CreateController(raw);
        ActivateTab(tabs_.size() - 1);
        return;
    }

    if (activate || tabs_.size() == 1) activeIndex_ = tabs_.size() - 1;
    if ((activate || tabs_.size() == 1) && environment_ && !restarting_) CreateController(raw);
    UpdateTabUi();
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
    if (previous && index != activeIndex_ && suspendInactive_ && !restarting_) SuspendTab(*previous);
    activeIndex_ = index;
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (tabs_[i]->controller)
            tabs_[i]->controller->put_IsVisible(i == activeIndex_ ? TRUE : FALSE);
    }
    Tab* current = ActiveTab();
    if (current) {
        ResumeTab(*current);
        if (environment_ && !restarting_) CreateController(current);
        if (current->controller) {
            RECT bounds{};
            GetClientRect(hwnd_, &bounds);
            bounds.top = kContentTop;
            current->controller->put_Bounds(bounds);
            current->controller->put_IsVisible(TRUE);
        }
    }
    UpdateTabUi();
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
        NewTab(homeUrl_, true);
        return;
    }
    if (wasActive) activeIndex_ = std::min(index, tabs_.size() - 1);
    else if (index < activeIndex_) --activeIndex_;
    ActivateTab(activeIndex_);
    UpdateTabUi();
}

void BrowserWindow::SuspendTab(Tab& tab) {
    if (!tab.webview || tab.suspended || closing_) return;
    ComPtr<ICoreWebView2_3> webview3;
    if (FAILED(tab.webview->QueryInterface(IID_PPV_ARGS(&webview3)))) return;
    const uint64_t id = tab.id, generation = tab.generation;
    webview3->TrySuspend(Callback<ICoreWebView2TrySuspendCompletedHandler>(
        [this, id, generation, webview3](HRESULT error, BOOL result) -> HRESULT {
            if (Tab* t = FindTab(id, generation)) {
                t->suspended = SUCCEEDED(error) && result == TRUE;
                // The user may have reactivated the tab while TrySuspend was
                // pending. Never leave the visible tab suspended.
                if (t->suspended && ActiveTab() == t) {
                    webview3->Resume();
                    t->suspended = false;
                }
            }
            return S_OK;
        }).Get());
}

void BrowserWindow::ResumeTab(Tab& tab) {
    if (!tab.webview) return;
    ComPtr<ICoreWebView2_3> webview3;
    if (SUCCEEDED(tab.webview->QueryInterface(IID_PPV_ARGS(&webview3)))) {
        if (tab.suspended) webview3->Resume();
        tab.suspended = false;
    }
}

void BrowserWindow::UpdateTabUi() {
    if (!tabsCombo_) return;
    std::vector<std::wstring> titles;
    titles.reserve(tabs_.size());
    for (const auto& tab : tabs_) titles.push_back(tab->title.empty() ? std::wstring(L"Новая вкладка") : tab->title);
    FillCombo(tabsCombo_, titles, tabs_.empty() ? -1 : static_cast<int>(activeIndex_));
    UpdateAddress();
    const std::wstring title = ActiveTab() && !ActiveTab()->title.empty()
        ? ActiveTab()->title + L" — cimium" : std::wstring(L"cimium");
    SetWindowTextW(hwnd_, title.c_str());
}

void BrowserWindow::UpdateAddress() {
    if (!addressEdit_ || GetFocus() == addressEdit_) return;
    Tab* tab = ActiveTab();
    SetControlText(addressEdit_, tab ? Utf8ToWide(tab->url) : std::wstring());
}

void BrowserWindow::ResizeControls() {
    if (!hwnd_) return;
    RECT client{};
    GetClientRect(hwnd_, &client);
    const int w = client.right, h = client.bottom;
    Move(backButton_, 8, 8, 34, 28);
    Move(forwardButton_, 46, 8, 34, 28);
    Move(reloadButton_, 84, 8, 34, 28);
    Move(homeButton_, 122, 8, 34, 28);

    const int addressX = 160;
    const int addressWidth = std::max(160, w - addressX - 136);
    Move(addressEdit_, addressX, 8, addressWidth, 28);
    const int goX = addressX + addressWidth + 8;
    Move(goButton_, goX, 8, 44, 28);
    Move(newTabButton_, goX + 52, 8, 34, 28);
    Move(closeTabButton_, goX + 94, 8, 34, 28);

    const int buttonY = 42;
    const int settingsW = 82, proxyW = 72, accountsW = 76, historyW = 76, bookmarksW = 84;
    int x = w - 8 - settingsW;
    Move(settingsButton_, x, buttonY, settingsW, 26); x -= settingsW + 6;
    Move(proxyButton_, x - proxyW, buttonY, proxyW, 26); x -= proxyW + 6;
    Move(accountsButton_, x - accountsW, buttonY, accountsW, 26); x -= accountsW + 6;
    Move(historyButton_, x - historyW, buttonY, historyW, 26); x -= historyW + 6;
    Move(bookmarksButton_, x - bookmarksW, buttonY, bookmarksW, 26);
    const int tabsWidth = std::max(160, x - bookmarksW - 16);
    Move(tabsCombo_, 8, buttonY, tabsWidth, 100);

    if (Tab* tab = ActiveTab(); tab && tab->controller) {
        RECT bounds{0, kContentTop, w, h};
        tab->controller->put_Bounds(bounds);
    }
}

void BrowserWindow::OnCommand(int id, int notification, HWND) {
    if (id == ID_ADDRESS && notification == EN_KILLFOCUS) {
        if (Tab* tab = ActiveTab()) SetControlText(addressEdit_, Utf8ToWide(tab->url));
        return;
    }
    Tab* tab = ActiveTab();
    switch (id) {
        case ID_BACK: if (tab && tab->webview) tab->webview->GoBack(); break;
        case ID_FORWARD: if (tab && tab->webview) tab->webview->GoForward(); break;
        case ID_RELOAD: if (tab && tab->webview) tab->webview->Reload(); break;
        case ID_HOME: NavigateActive(homeUrl_); break;
        case ID_GO: OnAddressEnter(); break;
        case ID_ADDRESS:
            // Edit notifications (EN_CHANGE, EN_SETFOCUS, ...) are not the
            // accelerator command. Only notification==0 means Ctrl+L.
            if (notification != 0) break;
            if (addressEdit_) {
                SetFocus(addressEdit_);
                SendMessageW(addressEdit_, EM_SETSEL, 0, static_cast<LPARAM>(-1));
            }
            break;
        case ID_NEW_TAB: NewTab(homeUrl_, true); break;
        case ID_CLOSE_TAB: CloseTab(activeIndex_); break;
        case ID_TABS:
            if (notification == CBN_SELCHANGE) ActivateTab(static_cast<size_t>(ComboSelection(tabsCombo_)));
            break;
        case ID_BOOKMARKS: ShowBookmarksDialog(); break;
        case ID_HISTORY: ShowHistoryDialog(); break;
        case ID_ACCOUNTS: ShowAccountsDialog(); break;
        case ID_PROXY: ShowProxyDialog(); break;
        case ID_SETTINGS: ShowSettingsDialog(); break;
        default: break;
    }
}

void BrowserWindow::OnAddressEnter() {
    if (addressEdit_) NavigateActive(WideToUtf8(ControlText(addressEdit_)));
}

LRESULT CALLBACK BrowserWindow::AddressEditProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<BrowserWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self && message == WM_KEYDOWN) {
        if (wParam == VK_RETURN) { self->OnAddressEnter(); return 0; }
        if (wParam == VK_ESCAPE) {
            if (Tab* tab = self->ActiveTab()) SetControlText(hwnd, Utf8ToWide(tab->url));
            return 0;
        }
    }
    if (self && self->oldAddressProc_)
        return CallWindowProcW(self->oldAddressProc_, hwnd, message, wParam, lParam);
    return DefWindowProcW(hwnd, message, wParam, lParam);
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
    if (tabs_.empty()) NewTab(homeUrl_, false);
    activeIndex_ = std::min(oldActive, tabs_.size() - 1);
    restarting_ = false;
    UpdateTabUi();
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
        UpdateTabUi();
        if (onDone) onDone(count);
    });
}

void BrowserWindow::ShowMessage(const std::wstring& text, const wchar_t* title) {
    MessageBoxW(hwnd_, text.c_str(), title, MB_OK | MB_ICONINFORMATION);
}

void BrowserWindow::Shutdown() {
    if (closing_) return;
    closing_ = true;
    SaveSession();
    for (auto& tab : tabs_) if (tab->controller) tab->controller->Close();
    tabs_.clear();
    environment_.Reset();
    if (addressEdit_ && oldAddressProc_) {
        SetWindowLongPtrW(addressEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(oldAddressProc_));
        oldAddressProc_ = nullptr;
    }
}

LRESULT CALLBACK BrowserWindow::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    BrowserWindow* self = reinterpret_cast<BrowserWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        // The window has no native object yet, so allocate it here. Passing a
        // partially constructed object through lpCreateParams is unnecessary.
        if (!self) {
            self = new BrowserWindow(hwnd);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);

    switch (message) {
        case WM_CREATE: {
            if (!self->Initialize()) return -1;
            return 0;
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
            self->ResizeControls();
            return 0;
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
            if (info) {
                info->ptMinTrackSize.x = 900;
                info->ptMinTrackSize.y = 500;
            }
            return 0;
        }
        case WM_COMMAND:
            self->OnCommand(LOWORD(wParam), HIWORD(wParam), reinterpret_cast<HWND>(lParam));
            return 0;
        case WM_QUERYENDSESSION:
            self->SaveSession();
            return TRUE;
        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

int RunBrowser() {
    const HRESULT coResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool uninitializeCom = SUCCEEDED(coResult);
    int result = 1;
    if (!BrowserWindow::RegisterClass()) {
        MessageBoxW(nullptr, L"Не удалось зарегистрировать окно cimium.", L"cimium", MB_OK | MB_ICONERROR);
        if (uninitializeCom) CoUninitialize();
        return result;
    }

    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, kBrowserClass, L"cimium",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, 1100, 720,
                                nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) {
        if (uninitializeCom) CoUninitialize();
        return result;
    }
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    ACCEL accelerators[] = {
        {FVIRTKEY | FCONTROL, 'L', BrowserWindow::ID_ADDRESS},
        {FVIRTKEY | FCONTROL, 'T', BrowserWindow::ID_NEW_TAB},
        {FVIRTKEY | FCONTROL, 'W', BrowserWindow::ID_CLOSE_TAB},
        {FVIRTKEY | FCONTROL, 'R', BrowserWindow::ID_RELOAD},
        {FVIRTKEY | FALT, VK_LEFT, BrowserWindow::ID_BACK},
        {FVIRTKEY | FALT, VK_RIGHT, BrowserWindow::ID_FORWARD},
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
    return result;
}

} // namespace cimium
