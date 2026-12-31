#include "Browser.h"

#include <shellapi.h>
#include <algorithm>
#include <memory>
#include <optional>

namespace cimium {

namespace {

enum DialogCommand : int {
    ID_NAV = 2500, ID_SAVE_SETTINGS,
    ID_HOME_EDIT, ID_NEWTAB_COMBO, ID_SEARCH_COMBO, ID_LANGUAGE_EDIT,
    ID_THEME_COMBO, ID_ACCENT_COMBO, ID_SITE_SCHEME_COMBO,
    ID_RESTORE_CHECK, ID_REMEMBER_WINDOW_CHECK, ID_COMPACT_CHECK,
    ID_ROUNDED_CHECK, ID_BOOKMARKS_BAR_CHECK,
    ID_MEMORY_SAVER_CHECK, ID_SUSPEND_CHECK, ID_SUSPEND_DELAY_COMBO,
    ID_DISABLE_EXTENSIONS_CHECK, ID_TRACKING_CHECK, ID_DEVTOOLS_CHECK,
    ID_PERMISSIONS_CHECK, ID_TLS_CHECK,
    ID_CLEAR_HISTORY, ID_CLEAR_GOOGLE, ID_CLEAR_CACHE,
    ID_OPEN_DATA_DIR, ID_OPEN_RELEASES, ID_RESET_SETTINGS,

    ID_PROXY_LIST = 2601, ID_PROXY_NEW, ID_PROXY_SAVE, ID_PROXY_DELETE,
    ID_PROXY_TEST, ID_PROXY_ACTIVATE, ID_PROXY_DIRECT,
    ID_PROXY_NAME, ID_PROXY_SCHEME, ID_PROXY_HOST, ID_PROXY_PORT,
    ID_PROXY_USERNAME, ID_PROXY_PASSWORD, ID_PROXY_BYPASS,

    ID_ACCOUNT_LIST = 2701, ID_ACCOUNT_CHOOSER, ID_ACCOUNT_ADD,
    ID_ACCOUNT_REMOVE, ID_ACCOUNT_REFRESH,

    ID_BOOKMARK_LIST = 2801, ID_BOOKMARK_OPEN, ID_BOOKMARK_ADD, ID_BOOKMARK_REMOVE,
    ID_BOOKMARK_SEARCH,

    ID_HISTORY_LIST = 2901, ID_HISTORY_OPEN, ID_HISTORY_CLEAR, ID_HISTORY_SEARCH,
};

enum SettingsPage { PageGeneral = 0, PageAppearance, PageProxy, PagePrivacy, PageAbout, PageCount };

bool Checked(HWND control) {
    return control && SendMessageW(control, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

int ListSelection(HWND list) {
    return list ? static_cast<int>(SendMessageW(list, LB_GETCURSEL, 0, 0)) : LB_ERR;
}

void FillList(HWND list, const std::vector<std::wstring>& items, int selected = -1) {
    if (!list) return;
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (const auto& item : items)
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
    if (selected >= 0 && selected < static_cast<int>(items.size()))
        SendMessageW(list, LB_SETCURSEL, selected, 0);
}

std::string EditText(HWND edit) { return WideToUtf8(ControlText(edit)); }
void SetEditText(HWND edit, const std::string& text) { SetControlText(edit, Utf8ToWide(text)); }

} // namespace

void BrowserWindow::ShowSettingsDialog(int initialPage) {
    initialPage = std::clamp(initialPage, 0, PageCount - 1);
    ModalForm form(hwnd_, L"Настройки cimium", 900, 620, palette_);
    HWND nav = form.AddSidebar(14, 14, 180, 546, ID_NAV);
    FillList(nav, {L"Общие", L"Внешний вид", L"Прокси", L"Приватность и память", L"О браузере"},
             initialPage);

    std::vector<std::vector<HWND>> pages(PageCount);
    auto add = [&](int page, HWND control) {
        if (control) pages[static_cast<size_t>(page)].push_back(control);
        return control;
    };
    auto label = [&](int page, int x, int y, int w, const wchar_t* text, bool bold = false, bool muted = false) {
        return add(page, form.AddLabel(x, y, w, text, bold, muted));
    };
    auto toggle = [&](int page, int y, int id, const wchar_t* text, bool value) {
        return add(page, form.AddToggle(220, y, 660, id, text, value));
    };

    // ---- General -----------------------------------------------------------
    constexpr int G = PageGeneral;
    label(G, 220, 18, 660, L"Домашняя страница");
    HWND home = add(G, form.AddEdit(220, 40, 660));
    SetEditText(home, homeUrl_);

    label(G, 220, 82, 310, L"Новая вкладка");
    HWND newTab = add(G, form.AddCombo(220, 104, 310, 180, ID_NEWTAB_COMBO));
    FillCombo(newTab, {NewTabModeName(NewTabMode::Home), NewTabModeName(NewTabMode::Blank),
                       NewTabModeName(NewTabMode::StartPage)}, static_cast<int>(newTabMode_));

    label(G, 550, 82, 330, L"Поиск по умолчанию");
    HWND search = add(G, form.AddCombo(550, 104, 330, 180, ID_SEARCH_COMBO));
    FillCombo(search, {L"Google", L"DuckDuckGo", L"Bing", L"Yandex", L"Startpage"},
              static_cast<int>(searchEngine_));

    label(G, 220, 148, 310, L"Язык WebView2 (например ru-RU)");
    HWND language = add(G, form.AddEdit(220, 170, 310));
    SetEditText(language, language_);

    HWND restore = toggle(G, 216, ID_RESTORE_CHECK, L"Восстанавливать вкладки при запуске", restoreSession_);
    HWND remember = toggle(G, 250, ID_REMEMBER_WINDOW_CHECK, L"Запоминать размер и положение окна", rememberWindow_);
    HWND bookmarksBar = toggle(G, 284, ID_BOOKMARKS_BAR_CHECK, L"Показывать панель закладок", showBookmarksBar_);
    label(G, 220, 336, 660, L"Язык WebView2 применяется после перезапуска движка.", false, true);

    // ---- Appearance --------------------------------------------------------
    constexpr int A = PageAppearance;
    label(A, 220, 18, 310, L"Тема оформления");
    HWND theme = add(A, form.AddCombo(220, 40, 310, 200, ID_THEME_COMBO));
    FillCombo(theme, {L"Тёмная", L"Светлая", L"Полночь (OLED)", L"Сланцевая", L"Песочная"},
              static_cast<int>(themeId_));

    label(A, 550, 18, 330, L"Акцентный цвет");
    HWND accent = add(A, form.AddCombo(550, 40, 330, 200, ID_ACCENT_COMBO));
    FillCombo(accent, {L"Синий", L"Фиолетовый", L"Изумрудный", L"Янтарный", L"Розовый", L"Бирюзовый"},
              static_cast<int>(accentId_));

    label(A, 220, 90, 310, L"Тема сайтов");
    HWND siteScheme = add(A, form.AddCombo(220, 112, 310, 180, ID_SITE_SCHEME_COMBO));
    FillCombo(siteScheme, {L"Авто (системная)", L"Светлая", L"Тёмная"}, static_cast<int>(siteScheme_));

    HWND compact = toggle(A, 168, ID_COMPACT_CHECK, L"Компактная панель инструментов", compactMode_);
    HWND rounded = toggle(A, 202, ID_ROUNDED_CHECK, L"Закруглённые углы окна", roundedCorners_);
    label(A, 220, 260, 660,
          L"Тема, акцент и компактность применяются сразу.\n"
          L"Тема сайтов передаётся WebView2 через PreferredColorScheme.", false, true);

    // ---- Proxy -------------------------------------------------------------
    constexpr int P = PageProxy;
    label(P, 220, 14, 280, L"Профили прокси", true);
    HWND proxyList = add(P, form.AddList(220, 38, 280, 264, ID_PROXY_LIST));
    HWND proxyNew = add(P, form.AddButton(220, 310, 88, 28, ID_PROXY_NEW, L"Новый"));
    HWND proxyDelete = add(P, form.AddButton(316, 310, 88, 28, ID_PROXY_DELETE, L"Удалить"));
    HWND proxyDirect = add(P, form.AddButton(412, 310, 88, 28, ID_PROXY_DIRECT, L"Прямое"));

    const int px = 520;
    label(P, px, 14, 200, L"Название профиля");
    HWND proxyName = add(P, form.AddEdit(px, 36, 360));
    label(P, px, 72, 170, L"Тип прокси");
    HWND proxyScheme = add(P, form.AddCombo(px, 94, 170, 180, ID_PROXY_SCHEME));
    FillCombo(proxyScheme, {L"direct", L"system", L"http", L"https", L"socks5"}, 2);
    label(P, px + 190, 72, 170, L"Порт");
    HWND proxyPort = add(P, form.AddEdit(px + 190, 94, 170));
    SetEditText(proxyPort, "8080");
    label(P, px, 130, 360, L"Хост (без http://)");
    HWND proxyHost = add(P, form.AddEdit(px, 152, 360));
    label(P, px, 188, 170, L"Логин");
    HWND proxyUser = add(P, form.AddEdit(px, 210, 170));
    label(P, px + 190, 188, 170, L"Пароль");
    HWND proxyPass = add(P, form.AddEdit(px + 190, 210, 170, 26, true));
    label(P, px, 246, 360, L"Исключения bypass (через запятую)");
    HWND proxyBypass = add(P, form.AddEdit(px, 268, 360));

    HWND proxyTest = add(P, form.AddButton(px, 306, 112, 28, ID_PROXY_TEST, L"Проверить TCP"));
    HWND proxySave = add(P, form.AddButton(px + 120, 306, 110, 28, ID_PROXY_SAVE, L"Сохранить"));
    HWND proxyActivate = add(P, form.AddPrimaryButton(px + 238, 306, 122, 28, ID_PROXY_ACTIVATE, L"Активировать"));
    HWND proxyStatus = label(P, 220, 360, 660, L"", false, true);

    // ---- Privacy & performance --------------------------------------------
    constexpr int R = PagePrivacy;
    label(R, 220, 14, 660, L"Экономия ресурсов", true);
    HWND memorySaver = toggle(R, 42, ID_MEMORY_SAVER_CHECK,
                              L"Экономия памяти WebView2 (низкий целевой уровень RAM)", memorySaver_);
    HWND suspend = toggle(R, 76, ID_SUSPEND_CHECK,
                          L"Приостанавливать неактивные вкладки (TrySuspend)", suspendInactive_);
    label(R, 220, 116, 310, L"Задержка приостановки");
    HWND suspendDelay = add(R, form.AddCombo(220, 138, 310, 160, ID_SUSPEND_DELAY_COMBO));
    FillCombo(suspendDelay, {L"Сразу", L"Через 1 минуту", L"Через 5 минут", L"Через 15 минут"},
              suspendDelayMin_ == 0 ? 0 : suspendDelayMin_ == 1 ? 1 : suspendDelayMin_ == 5 ? 2 : 3);
    HWND noExtensions = toggle(R, 182, ID_DISABLE_EXTENSIONS_CHECK,
                               L"Отключить расширения браузера (меньше RAM)", disableExtensions_);
    HWND tracking = toggle(R, 216, ID_TRACKING_CHECK, L"Блокировка трекеров WebView2", trackingPrevention_);
    HWND devtools = toggle(R, 250, ID_DEVTOOLS_CHECK, L"Разрешить DevTools", devToolsEnabled_);
    HWND permissions = toggle(R, 284, ID_PERMISSIONS_CHECK,
                              L"Разрешать камеру, микрофон и геолокацию", allowPermissions_);
    HWND tls = toggle(R, 318, ID_TLS_CHECK, L"Игнорировать ошибки TLS (только для диагностики)", ignoreTlsErrors_);

    label(R, 220, 368, 660, L"Очистка данных", true);
    HWND clearHistory = add(R, form.AddButton(220, 396, 180, 30, ID_CLEAR_HISTORY, L"Очистить историю"));
    HWND clearGoogle = add(R, form.AddButton(410, 396, 200, 30, ID_CLEAR_GOOGLE, L"Очистить cookies Google"));
    HWND clearCache = add(R, form.AddButton(620, 396, 180, 30, ID_CLEAR_CACHE, L"Очистить кэш сайтов"));
    label(R, 220, 442, 660,
          L"Расширения, трекеры и TLS применяются при перезапуске движка.\n"
          L"Экономия памяти и приостановка вкладок работают без перезапуска.", false, true);

    // ---- About -------------------------------------------------------------
    constexpr int B = PageAbout;
    label(B, 220, 22, 660, L"cimium v0.1.0", true);
    label(B, 220, 56, 660,
          L"Лёгкий нативный браузер для Windows.\n"
          L"Интерфейс: Win32 + GDI+ (без дополнительного WebView2 для UI).\n"
          L"Движок: Microsoft Edge WebView2 Evergreen Runtime.\n"
          L"Хранилище: SQLite (закладки, история, настройки, прокси).", false, false);
    label(B, 220, 160, 660, L"Горячие клавиши", true);
    label(B, 220, 190, 660,
          L"Ctrl+L — адрес · Ctrl+T — новая вкладка · Ctrl+W — закрыть вкладку\n"
          L"Ctrl+Tab / Ctrl+1..8 — переключение вкладок · Ctrl+R — обновить\n"
          L"Ctrl+D — закладка · Ctrl+F — поиск на странице · Ctrl+H — история\n"
          L"Ctrl+B — панель закладок · Ctrl+, — настройки · Ctrl+±/0 — масштаб\n"
          L"Alt+← / Alt+→ — назад/вперёд · F11 — на весь экран", false, false);
    label(B, 220, 330, 660, L"Папка данных и профиля", true);
    label(B, 220, 356, 660, Utf8ToWide(dataDir_.wstring()).c_str(), false, true);
    HWND openData = add(B, form.AddButton(220, 400, 200, 30, ID_OPEN_DATA_DIR, L"Открыть папку данных"));
    HWND openReleases = add(B, form.AddButton(430, 400, 190, 30, ID_OPEN_RELEASES, L"Релизы на GitHub"));

    // Footer.
    HWND resetBtn = form.AddButton(220, 570, 160, 32, ID_RESET_SETTINGS, L"Сбросить настройки");
    HWND saveBtn = form.AddPrimaryButton(640, 570, 115, 32, ID_SAVE_SETTINGS, L"Сохранить");
    HWND cancelBtn = form.AddButton(765, 570, 115, 32, IDCANCEL, L"Отмена");
    form.SetDefaultCommand(ID_SAVE_SETTINGS);

    auto showPage = [&](int page) {
        for (int p = 0; p < PageCount; ++p)
            for (HWND h : pages[static_cast<size_t>(p)])
                ShowWindow(h, p == page ? SW_SHOW : SW_HIDE);
    };
    showPage(initialPage);

    // Proxy manager state.
    std::vector<Database::Proxy> items;
    std::vector<int> ids;
    int selectedId = 0;

    auto clearProxyFields = [&]() {
        selectedId = 0;
        SendMessageW(proxyList, LB_SETCURSEL, static_cast<WPARAM>(-1), 0);
        SetControlText(proxyName, L"");
        SetControlText(proxyHost, L"");
        SetControlText(proxyUser, L"");
        SetControlText(proxyPass, L"");
        SetControlText(proxyBypass, L"");
        SetEditText(proxyPort, "8080");
        SendMessageW(proxyScheme, CB_SETCURSEL, 0, 0);
    };
    auto updateProxyStatus = [&]() {
        const auto active = db_.ActiveProxy();
        const std::wstring text = L"Активно: " + Utf8ToWide(ProxyManager::Describe(active)) +
            L"\nWebView2 читает прокси при создании окружения; активация перезапускает движок с сохранением URL вкладок.";
        SetControlText(proxyStatus, text.c_str());
    };
    auto reloadProxy = [&]() {
        items = db_.Proxies();
        ids.clear();
        std::vector<std::wstring> labels;
        int select = -1;
        for (size_t i = 0; i < items.size(); ++i) {
            const auto& p = items[i];
            ids.push_back(p.id);
            labels.push_back(Utf8ToWide(p.name + "  ·  " + ProxyManager::Describe(std::optional<Database::Proxy>(p))));
            if (p.id == selectedId) select = static_cast<int>(i);
        }
        if (select < 0 && !ids.empty()) select = 0;
        FillList(proxyList, labels, select);
        updateProxyStatus();
    };
    auto loadProxy = [&]() {
        const int index = ListSelection(proxyList);
        if (index < 0 || index >= static_cast<int>(ids.size())) { clearProxyFields(); return; }
        selectedId = ids[static_cast<size_t>(index)];
        const auto& p = items[static_cast<size_t>(index)];
        SetEditText(proxyName, p.name);
        SetEditText(proxyHost, p.host);
        SetEditText(proxyUser, p.username);
        SetEditText(proxyPass, p.password);
        SetEditText(proxyBypass, p.bypass);
        SetEditText(proxyPort, std::to_string(p.port ? p.port : 8080));
        static const char* schemes[] = {"direct", "system", "http", "https", "socks5"};
        int schemeIndex = 2;
        for (int i = 0; i < 5; ++i) if (p.scheme == schemes[i]) schemeIndex = i;
        SendMessageW(proxyScheme, CB_SETCURSEL, schemeIndex, 0);
    };
    auto readProxy = [&]() {
        Database::Proxy p;
        p.id = selectedId;
        p.name = EditText(proxyName);
        p.host = EditText(proxyHost);
        p.username = EditText(proxyUser);
        p.password = EditText(proxyPass);
        p.bypass = EditText(proxyBypass);
        static const char* schemes[] = {"direct", "system", "http", "https", "socks5"};
        const int schemeIndex = ComboSelection(proxyScheme);
        p.scheme = schemeIndex >= 0 && schemeIndex < 5 ? schemes[schemeIndex] : "http";
        try { p.port = std::stoi(EditText(proxyPort)); } catch (...) { p.port = 0; }
        for (const auto& old : items) if (old.id == selectedId) p.enabled = old.enabled;
        return p;
    };
    auto saveProxy = [&]() -> int {
        Database::Proxy p = readProxy();
        const std::string error = ProxyManager::Validate(p);
        if (!error.empty()) { ShowMessage(Utf8ToWide(error), L"Проверьте прокси"); return 0; }
        int id = selectedId;
        if (id > 0) db_.UpdateProxy(p);
        else {
            id = db_.AddProxy(p);
            if (id <= 0) { ShowMessage(L"Не удалось сохранить профиль."); return 0; }
        }
        selectedId = id;
        reloadProxy();
        loadProxy();
        return id;
    };
    reloadProxy();
    loadProxy();

    bool restartEngine = false;
    const int oldActiveProxyId = db_.ActiveProxy() ? db_.ActiveProxy()->id : -1;

    form.Run([&](int id, int notification) -> bool {
        switch (id) {
            case ID_NAV:
                if (notification == LBN_SELCHANGE) {
                    HideSuggestions();
                    showPage(ListSelection(nav));
                }
                return false;
            case ID_PROXY_LIST:
                if (notification == LBN_SELCHANGE) loadProxy();
                return false;
            case ID_PROXY_NEW: clearProxyFields(); return false;
            case ID_PROXY_SAVE: saveProxy(); return false;
            case ID_PROXY_TEST: {
                Database::Proxy p = readProxy();
                const std::string error = ProxyManager::Validate(p);
                if (!error.empty()) { ShowMessage(Utf8ToWide(error), L"Проверьте прокси"); return false; }
                std::string testError;
                const bool ok = ProxyManager::TestTcp(p, testError);
                ShowMessage(ok ? std::wstring(L"TCP-подключение к прокси успешно.") : Utf8ToWide(testError),
                            ok ? L"Прокси доступен" : L"Прокси недоступен");
                return false;
            }
            case ID_PROXY_DELETE: {
                if (selectedId <= 0) return false;
                if (MessageBoxW(form.Handle(), L"Удалить выбранный профиль прокси?", L"cimium",
                                MB_YESNO | MB_ICONQUESTION) != IDYES) return false;
                const bool wasActive = db_.ActiveProxy() && db_.ActiveProxy()->id == selectedId;
                db_.DeleteProxy(selectedId);
                if (wasActive) db_.SetActiveProxy(-1);
                selectedId = 0;
                reloadProxy();
                loadProxy();
                return false;
            }
            case ID_PROXY_ACTIVATE: {
                const int savedId = saveProxy();
                if (savedId <= 0) return false;
                db_.SetActiveProxy(savedId);
                restartEngine = true;
                updateProxyStatus();
                ShowMessage(L"Прокси активирован. Движок WebView2 будет перезапущен.");
                return false;
            }
            case ID_PROXY_DIRECT:
                db_.SetActiveProxy(-1);
                restartEngine = true;
                updateProxyStatus();
                ShowMessage(L"Установлено прямое соединение. Движок WebView2 будет перезапущен.");
                return false;
            case ID_CLEAR_HISTORY:
                db_.ClearHistory();
                ShowMessage(L"История очищена.");
                return false;
            case ID_CLEAR_GOOGLE:
                if (Tab* tab = ActiveTab(); tab && tab->webview) {
                    db_.ClearAccounts();
                    accounts_.ClearGoogleCookiesAsync(tab->webview.Get(), [this] {
                        if (closing_) return;
                        ShowMessage(L"Cookies Google очищены. Локальный список аккаунтов также очищен.");
                        RefreshAccountsFromActiveTab();
                    });
                } else {
                    ShowMessage(L"Откройте вкладку Google перед очисткой cookies.");
                }
                return false;
            case ID_CLEAR_CACHE:
                ClearWebData(static_cast<COREWEBVIEW2_BROWSING_DATA_KINDS>(
                                 COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE |
                                 COREWEBVIEW2_BROWSING_DATA_KINDS_CACHE_STORAGE |
                                 COREWEBVIEW2_BROWSING_DATA_KINDS_SERVICE_WORKERS),
                             L"Кэш и данные сайтов очищены.");
                return false;
            case ID_OPEN_DATA_DIR: {
                std::wstring path = dataDir_.wstring();
                ShellExecuteW(hwnd_, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                return false;
            }
            case ID_OPEN_RELEASES:
                NewTab("https://github.com/ziresede228123-creator/Cimium-Browser/releases", true);
                form.Close(IDOK);
                return false;
            case ID_RESET_SETTINGS:
                if (MessageBoxW(form.Handle(), L"Сбросить все настройки интерфейса и приватности?\n"
                                L"Закладки, история и прокси не будут удалены.", L"cimium",
                                MB_YESNO | MB_ICONQUESTION) != IDYES) return false;
                SetEditText(home, "https://www.google.com/");
                SendMessageW(newTab, CB_SETCURSEL, 0, 0);
                SendMessageW(search, CB_SETCURSEL, 0, 0);
                SetEditText(language, "ru-RU");
                SendMessageW(theme, CB_SETCURSEL, 0, 0);
                SendMessageW(accent, CB_SETCURSEL, 0, 0);
                SendMessageW(siteScheme, CB_SETCURSEL, 0, 0);
                SendMessageW(suspendDelay, CB_SETCURSEL, 0, 0);
                SendMessageW(restore, BM_SETCHECK, BST_CHECKED, 0);
                SendMessageW(remember, BM_SETCHECK, BST_CHECKED, 0);
                SendMessageW(bookmarksBar, BM_SETCHECK, BST_UNCHECKED, 0);
                SendMessageW(compact, BM_SETCHECK, BST_UNCHECKED, 0);
                SendMessageW(rounded, BM_SETCHECK, BST_CHECKED, 0);
                SendMessageW(memorySaver, BM_SETCHECK, BST_CHECKED, 0);
                SendMessageW(suspend, BM_SETCHECK, BST_CHECKED, 0);
                SendMessageW(noExtensions, BM_SETCHECK, BST_CHECKED, 0);
                SendMessageW(tracking, BM_SETCHECK, BST_UNCHECKED, 0);
                SendMessageW(devtools, BM_SETCHECK, BST_UNCHECKED, 0);
                SendMessageW(permissions, BM_SETCHECK, BST_UNCHECKED, 0);
                SendMessageW(tls, BM_SETCHECK, BST_UNCHECKED, 0);
                for (const auto& page : pages)
                    for (HWND h : page) InvalidateRect(h, nullptr, TRUE);
                ShowMessage(L"Настройки сброшены. Нажмите «Сохранить» для применения.");
                return false;
            case ID_SAVE_SETTINGS: {
                std::string newHome = EditText(home);
                if (newHome.empty()) newHome = "https://www.google.com/";
                std::string newLanguage = EditText(language);
                if (newLanguage.empty()) newLanguage = "ru-RU";
                const int searchIndex = ComboSelection(search);
                const int newTabIndex = ComboSelection(newTab);
                const int themeIndex = ComboSelection(theme);
                const int accentIndex = ComboSelection(accent);
                const int schemeIndex = ComboSelection(siteScheme);
                const int delayIndex = ComboSelection(suspendDelay);
                const int suspendMinutes = delayIndex <= 0 ? 0 : delayIndex == 1 ? 1 : delayIndex == 2 ? 5 : 15;

                const bool newTls = Checked(tls);
                const bool newExtensions = Checked(noExtensions);
                const bool newTracking = Checked(tracking);
                const SiteColorScheme newSiteScheme = schemeIndex >= 0 && schemeIndex < 3
                    ? static_cast<SiteColorScheme>(schemeIndex) : SiteColorScheme::Auto;
                restartEngine = restartEngine || newTls != ignoreTlsErrors_ ||
                    newLanguage != language_ || newExtensions != disableExtensions_ ||
                    newTracking != trackingPrevention_ || newSiteScheme != siteScheme_;

                homeUrl_ = newHome;
                language_ = newLanguage;
                if (searchIndex >= 0 && searchIndex < 5) searchEngine_ = static_cast<SearchEngine>(searchIndex);
                if (newTabIndex >= 0 && newTabIndex < 3) newTabMode_ = static_cast<NewTabMode>(newTabIndex);
                if (themeIndex >= 0 && themeIndex < 5) themeId_ = static_cast<ThemeId>(themeIndex);
                if (accentIndex >= 0 && accentIndex < 6) accentId_ = static_cast<AccentId>(accentIndex);
                siteScheme_ = newSiteScheme;
                suspendDelayMin_ = suspendMinutes;
                restoreSession_ = Checked(restore);
                rememberWindow_ = Checked(remember);
                showBookmarksBar_ = Checked(bookmarksBar);
                compactMode_ = Checked(compact);
                roundedCorners_ = Checked(rounded);
                memorySaver_ = Checked(memorySaver);
                suspendInactive_ = Checked(suspend);
                disableExtensions_ = newExtensions;
                trackingPrevention_ = newTracking;
                devToolsEnabled_ = Checked(devtools);
                allowPermissions_ = Checked(permissions);
                ignoreTlsErrors_ = newTls;

                db_.SetSetting("homepage", homeUrl_);
                db_.SetSetting("search_engine", SearchEngineName(searchEngine_));
                db_.SetSetting("new_tab_mode", NewTabModeName(newTabMode_));
                db_.SetSetting("language", language_);
                db_.SetSetting("site_color_scheme", siteScheme_ == SiteColorScheme::Dark ? "Dark" :
                               siteScheme_ == SiteColorScheme::Light ? "Light" : "Auto");
                db_.SetSettingInt("suspend_delay_min", suspendDelayMin_);
                db_.SetSettingBool("restore_session", restoreSession_);
                db_.SetSettingBool("remember_window", rememberWindow_);
                db_.SetSettingBool("show_bookmarks_bar", showBookmarksBar_);
                db_.SetSettingBool("compact_mode", compactMode_);
                db_.SetSettingBool("rounded_corners", roundedCorners_);
                db_.SetSettingBool("memory_saver", memorySaver_);
                db_.SetSettingBool("suspend_inactive", suspendInactive_);
                db_.SetSettingBool("disable_extensions", disableExtensions_);
                db_.SetSettingBool("tracking_prevention", trackingPrevention_);
                db_.SetSettingBool("devtools", devToolsEnabled_);
                db_.SetSettingBool("allow_permissions", allowPermissions_);
                db_.SetSettingBool("ignore_tls_errors", ignoreTlsErrors_);

                static const char* kThemes[] = {"Dark", "Light", "Midnight", "Slate", "Sand"};
                static const char* kAccents[] = {"Blue", "Violet", "Emerald", "Amber", "Rose", "Cyan"};
                if (themeIndex >= 0 && themeIndex < 5) db_.SetSetting("theme", kThemes[themeIndex]);
                if (accentIndex >= 0 && accentIndex < 6) db_.SetSetting("accent", kAccents[accentIndex]);
                db_.SetSetting("new_tab_mode", newTabMode_ == NewTabMode::Blank ? "Blank" :
                               newTabMode_ == NewTabMode::StartPage ? "StartPage" : "Home");

                const int newActiveProxyId = db_.ActiveProxy() ? db_.ActiveProxy()->id : -1;
                if (newActiveProxyId != oldActiveProxyId) restartEngine = true;

                ApplyTheme();
                for (auto& t : tabs_) ApplyWebViewSettings(*t);
                ResizeControls();
                UpdateAddress();
                SyncChrome();
                return true;
            }
            case IDCANCEL:
                form.Close(IDCANCEL);
                return false;
            default:
                return false;
        }
    });
    if (restartEngine && !closing_) RestartEngine();
}

void BrowserWindow::ShowAccountsDialog() {
    ModalForm form(hwnd_, L"Google-аккаунты в cimium", 760, 470, palette_);
    HWND list = form.AddList(15, 15, 720, 245, ID_ACCOUNT_LIST);
    form.AddLabel(15, 275, 720,
                  L"Аккаунты запоминаются из Google-страниц и ACCOUNT_CHOOSER cookie.\n"
                  L"Для «Войти через Google» на стороннем сайте показывается выбор Google;\n"
                  L"cross-origin iframe cimium не читает и не подставляет пароли.", false, true);
    form.AddButton(15, 355, 210, 32, ID_ACCOUNT_CHOOSER, L"Выбрать аккаунт Google");
    form.AddButton(235, 355, 170, 32, ID_ACCOUNT_ADD, L"Добавить аккаунт");
    form.AddButton(415, 355, 130, 32, ID_ACCOUNT_REFRESH, L"Обновить");
    form.AddButton(555, 355, 170, 32, ID_ACCOUNT_REMOVE, L"Удалить из списка");
    form.AddButton(615, 415, 120, 30, IDOK, L"Закрыть");
    form.SetDefaultCommand(IDOK);

    auto state = std::make_shared<std::vector<Database::Account>>();
    auto reload = [this, list, state]() {
        if (!IsWindow(list)) return;
        *state = db_.Accounts();
        std::vector<std::wstring> labels;
        for (const auto& account : *state)
            labels.push_back(Utf8ToWide(account.name + "  —  " + account.email));
        FillList(list, labels, state->empty() ? -1 : 0);
    };
    auto selected = [&]() -> std::optional<Database::Account> {
        const int index = ListSelection(list);
        if (index < 0 || index >= static_cast<int>(state->size())) return std::nullopt;
        return (*state)[static_cast<size_t>(index)];
    };
    reload();
    form.Run([&](int id, int) -> bool {
        switch (id) {
            case ID_ACCOUNT_CHOOSER: {
                const auto account = selected();
                if (!account) { ShowMessage(L"Сначала добавьте или войдите в аккаунт Google."); return false; }
                const std::string continueUrl = ActiveTab() ? ActiveTab()->url : homeUrl_;
                NavigateActive(AccountManager::AccountChooserUrl(account->email, continueUrl));
                form.Close(IDOK);
                return false;
            }
            case ID_ACCOUNT_ADD: {
                const std::string continueUrl = ActiveTab() ? ActiveTab()->url : homeUrl_;
                NavigateActive(AccountManager::AddAccountUrl(continueUrl));
                form.Close(IDOK);
                return false;
            }
            case ID_ACCOUNT_REFRESH:
                RefreshAccountsFromActiveTab([list, reload](size_t) {
                    if (IsWindow(list)) reload();
                });
                return false;
            case ID_ACCOUNT_REMOVE: {
                const auto account = selected();
                if (!account) return false;
                if (MessageBoxW(form.Handle(), L"Удалить аккаунт из локального списка cimium?\nGoogle-сессия не будет завершена.",
                                L"cimium", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                    db_.DeleteAccount(account->email);
                    reload();
                }
                return false;
            }
            case IDOK: case IDCANCEL:
                form.Close(id == IDOK ? IDOK : IDCANCEL);
                return false;
            default:
                return false;
        }
    });
}

void BrowserWindow::ShowBookmarksDialog() {
    ModalForm form(hwnd_, L"Закладки", 740, 450, palette_);
    HWND search = form.AddEdit(15, 12, 700, 26, false, ID_BOOKMARK_SEARCH);
    SendMessageW(search, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Фильтр по названию или адресу"));
    HWND list = form.AddList(15, 46, 700, 260, ID_BOOKMARK_LIST);
    form.AddButton(15, 320, 150, 32, ID_BOOKMARK_OPEN, L"Открыть");
    form.AddPrimaryButton(175, 320, 190, 32, ID_BOOKMARK_ADD, L"Добавить текущую");
    form.AddButton(375, 320, 150, 32, ID_BOOKMARK_REMOVE, L"Удалить");
    form.AddButton(605, 395, 110, 30, IDOK, L"Закрыть");
    form.SetDefaultCommand(IDOK);

    std::vector<Database::Bookmark> items;
    auto reload = [&]() {
        const std::string filter = ToLowerAscii(Trim(EditText(search)));
        items = db_.Bookmarks();
        std::vector<std::wstring> labels;
        for (const auto& item : items) {
            if (!filter.empty() && !Contains(ToLowerAscii(item.title + " " + item.url), filter)) continue;
            labels.push_back(Utf8ToWide(item.title + "  —  " + item.url));
        }
        FillList(list, labels, labels.empty() ? -1 : 0);
    };
    auto selected = [&]() -> std::optional<Database::Bookmark> {
        const std::vector<std::wstring> all;
        const std::string filter = ToLowerAscii(Trim(EditText(search)));
        std::vector<Database::Bookmark> filtered;
        for (const auto& item : items)
            if (filter.empty() || Contains(ToLowerAscii(item.title + " " + item.url), filter))
                filtered.push_back(item);
        const int index = ListSelection(list);
        if (index < 0 || index >= static_cast<int>(filtered.size())) return std::nullopt;
        return filtered[static_cast<size_t>(index)];
    };
    reload();
    form.Run([&](int id, int notification) -> bool {
        switch (id) {
            case ID_BOOKMARK_SEARCH:
                if (notification == EN_CHANGE) reload();
                return false;
            case ID_BOOKMARK_OPEN: {
                const auto item = selected();
                if (item) { NavigateActive(item->url); form.Close(IDOK); }
                return false;
            }
            case ID_BOOKMARK_ADD: {
                if (Tab* tab = ActiveTab(); tab && !tab->url.empty()) {
                    db_.AddBookmark(WideToUtf8(tab->title), tab->url);
                    reload();
                    SyncChrome();
                }
                return false;
            }
            case ID_BOOKMARK_REMOVE: {
                const auto item = selected();
                if (item) { db_.DeleteBookmark(item->id); reload(); SyncChrome(); }
                return false;
            }
            case IDOK: case IDCANCEL:
                form.Close(id == IDOK ? IDOK : IDCANCEL);
                return false;
            default:
                return false;
        }
    });
}

void BrowserWindow::ShowHistoryDialog() {
    ModalForm form(hwnd_, L"История", 760, 460, palette_);
    HWND search = form.AddEdit(15, 12, 720, 26, false, ID_HISTORY_SEARCH);
    SendMessageW(search, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Фильтр по названию или адресу"));
    HWND list = form.AddList(15, 46, 720, 275, ID_HISTORY_LIST);
    form.AddButton(15, 335, 150, 32, ID_HISTORY_OPEN, L"Открыть");
    form.AddDangerButton(175, 335, 180, 32, ID_HISTORY_CLEAR, L"Очистить историю");
    form.AddButton(625, 405, 110, 30, IDOK, L"Закрыть");
    form.SetDefaultCommand(IDOK);

    std::vector<Database::HistoryEntry> items;
    auto reload = [&]() {
        const std::string filter = ToLowerAscii(Trim(EditText(search)));
        items = db_.History(500);
        std::vector<std::wstring> labels;
        for (const auto& item : items) {
            if (!filter.empty() && !Contains(ToLowerAscii(item.title + " " + item.url), filter)) continue;
            labels.push_back(Utf8ToWide(item.title + "  —  " + item.url + "  (" +
                                        std::to_string(item.visits) + ")"));
        }
        FillList(list, labels, labels.empty() ? -1 : 0);
    };
    auto selected = [&]() -> std::optional<Database::HistoryEntry> {
        const std::string filter = ToLowerAscii(Trim(EditText(search)));
        std::vector<Database::HistoryEntry> filtered;
        for (const auto& item : items)
            if (filter.empty() || Contains(ToLowerAscii(item.title + " " + item.url), filter))
                filtered.push_back(item);
        const int index = ListSelection(list);
        if (index < 0 || index >= static_cast<int>(filtered.size())) return std::nullopt;
        return filtered[static_cast<size_t>(index)];
    };
    reload();
    form.Run([&](int id, int notification) -> bool {
        switch (id) {
            case ID_HISTORY_SEARCH:
                if (notification == EN_CHANGE) reload();
                return false;
            case ID_HISTORY_OPEN: {
                const auto item = selected();
                if (item) { NavigateActive(item->url); form.Close(IDOK); }
                return false;
            }
            case ID_HISTORY_CLEAR:
                db_.ClearHistory();
                reload();
                return false;
            case IDOK: case IDCANCEL:
                form.Close(id == IDOK ? IDOK : IDCANCEL);
                return false;
            default:
                return false;
        }
    });
}

} // namespace cimium
