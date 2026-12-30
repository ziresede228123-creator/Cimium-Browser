#include "Browser.h"

#include <memory>

namespace cimium {

namespace {

enum DialogCommand : int {
    ID_HOME_EDIT = 2001, ID_SEARCH_COMBO, ID_LANGUAGE_EDIT,
    ID_RESTORE_CHECK, ID_SUSPEND_CHECK, ID_DEVTOOLS_CHECK,
    ID_PERMISSIONS_CHECK, ID_TLS_CHECK, ID_CLEAR_HISTORY, ID_CLEAR_GOOGLE,

    ID_PROXY_LIST = 2101, ID_PROXY_NEW, ID_PROXY_SAVE, ID_PROXY_DELETE,
    ID_PROXY_TEST, ID_PROXY_ACTIVATE, ID_PROXY_DIRECT,
    ID_PROXY_NAME, ID_PROXY_SCHEME, ID_PROXY_HOST, ID_PROXY_PORT,
    ID_PROXY_USERNAME, ID_PROXY_PASSWORD, ID_PROXY_BYPASS,

    ID_ACCOUNT_LIST = 2201, ID_ACCOUNT_CHOOSER, ID_ACCOUNT_ADD,
    ID_ACCOUNT_REMOVE, ID_ACCOUNT_REFRESH,

    ID_BOOKMARK_LIST = 2301, ID_BOOKMARK_OPEN, ID_BOOKMARK_ADD, ID_BOOKMARK_REMOVE,
    ID_HISTORY_LIST = 2401, ID_HISTORY_OPEN, ID_HISTORY_CLEAR,
};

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

void BrowserWindow::ShowSettingsDialog() {
    ModalForm form(hwnd_, L"Настройки cimium", 650, 500);
    form.AddLabel(15, 12, 600, L"Домашняя страница");
    HWND home = form.AddEdit(15, 34, 615);
    SetEditText(home, homeUrl_);

    form.AddLabel(15, 72, 250, L"Поиск по умолчанию");
    HWND search = form.AddCombo(15, 94, 260, 180, ID_SEARCH_COMBO);
    FillCombo(search, {L"Google", L"DuckDuckGo", L"Bing", L"Yandex", L"Startpage"},
              static_cast<int>(searchEngine_));
    form.AddLabel(305, 72, 200, L"Язык WebView2");
    HWND language = form.AddEdit(305, 94, 325);
    SetEditText(language, language_);

    HWND restore = form.AddCheck(15, 137, 400, ID_RESTORE_CHECK,
                                 L"Восстанавливать вкладки при запуске", restoreSession_);
    HWND suspend = form.AddCheck(15, 166, 400, ID_SUSPEND_CHECK,
                                 L"Приостанавливать неактивные вкладки (TrySuspend)", suspendInactive_);
    HWND devtools = form.AddCheck(15, 195, 400, ID_DEVTOOLS_CHECK,
                                  L"Разрешить DevTools", devToolsEnabled_);
    HWND permissions = form.AddCheck(15, 224, 400, ID_PERMISSIONS_CHECK,
                                     L"Разрешать запросы(camera/microphone/геолокация)", allowPermissions_);
    HWND tls = form.AddCheck(15, 253, 500, ID_TLS_CHECK,
                             L"Игнорировать ошибки TLS (только для диагностики!)", ignoreTlsErrors_);

    form.AddButton(15, 302, 180, 30, ID_CLEAR_HISTORY, L"Очистить историю");
    form.AddButton(210, 302, 220, 30, ID_CLEAR_GOOGLE, L"Очистить cookies Google");
    form.AddLabel(15, 350, 610,
                  L"Изменение языка или TLS применяется после перезапуска движка.\n"
                  L"Пароли сайтов и cookies хранятся в локальном профиле WebView2.");
    form.AddButton(340, 445, 135, 32, IDOK, L"Сохранить");
    form.AddButton(485, 445, 135, 32, IDCANCEL, L"Отмена");
    form.SetDefaultCommand(IDOK);

    bool restart = false;
    form.Run([&](int id) -> bool {
        switch (id) {
            case IDOK: {
                std::string newHome = EditText(home);
                if (newHome.empty()) newHome = "https://www.google.com/";
                std::string newLanguage = EditText(language);
                if (newLanguage.empty()) newLanguage = "ru-RU";
                const int searchIndex = ComboSelection(search);
                if (searchIndex >= 0) searchEngine_ = static_cast<SearchEngine>(searchIndex);
                const bool newTls = Checked(tls);
                restart = newTls != ignoreTlsErrors_ || newLanguage != language_;

                homeUrl_ = newHome;
                language_ = newLanguage;
                restoreSession_ = Checked(restore);
                suspendInactive_ = Checked(suspend);
                devToolsEnabled_ = Checked(devtools);
                allowPermissions_ = Checked(permissions);
                ignoreTlsErrors_ = newTls;

                db_.SetSetting("homepage", homeUrl_);
                db_.SetSetting("search_engine", SearchEngineName(searchEngine_));
                db_.SetSetting("language", language_);
                db_.SetSettingBool("restore_session", restoreSession_);
                db_.SetSettingBool("suspend_inactive", suspendInactive_);
                db_.SetSettingBool("devtools", devToolsEnabled_);
                db_.SetSettingBool("allow_permissions", allowPermissions_);
                db_.SetSettingBool("ignore_tls_errors", ignoreTlsErrors_);

                for (auto& tab : tabs_) {
                    if (!tab->webview) continue;
                    ComPtr<ICoreWebView2Settings> settings;
                    if (SUCCEEDED(tab->webview->get_Settings(&settings)))
                        settings->put_AreDevToolsEnabled(devToolsEnabled_ ? TRUE : FALSE);
                }
                return true;
            }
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
            case IDCANCEL:
                form.Close(IDCANCEL);
                return false;
            default:
                return false;
        }
    });
    if (restart) RestartEngine();
}

void BrowserWindow::ShowProxyDialog() {
    ModalForm form(hwnd_, L"Менеджер прокси", 830, 550);
    HWND list = form.AddList(12, 12, 245, 345, ID_PROXY_LIST);
    form.AddLabel(12, 365, 245, L"Слева список профилей; справа параметры.");
    form.AddButton(12, 395, 115, 30, ID_PROXY_NEW, L"Новый");
    form.AddButton(137, 395, 115, 30, ID_PROXY_DELETE, L"Удалить");

    const int x = 280;
    form.AddLabel(x, 12, 500, L"Название профиля");
    HWND name = form.AddEdit(x, 34, 530);
    form.AddLabel(x, 72, 230, L"Тип прокси");
    HWND scheme = form.AddCombo(x, 94, 230, 180, ID_PROXY_SCHEME);
    FillCombo(scheme, {L"direct", L"system", L"http", L"https", L"socks5"}, 2);
    form.AddLabel(x + 250, 72, 100, L"Порт");
    HWND port = form.AddEdit(x + 250, 94, 120);
    SetEditText(port, "8080");
    form.AddLabel(x, 132, 500, L"Хост (без http://)");
    HWND host = form.AddEdit(x, 154, 530);
    form.AddLabel(x, 192, 250, L"Логин (необязательно)");
    HWND username = form.AddEdit(x, 214, 250);
    form.AddLabel(x + 270, 192, 250, L"Пароль (необязательно)");
    HWND password = form.AddEdit(x + 270, 214, 260, 24, true);
    form.AddLabel(x, 252, 530, L"Исключения proxy-bypass (через запятую)");
    HWND bypass = form.AddEdit(x, 274, 530);

    form.AddButton(x, 325, 120, 30, ID_PROXY_TEST, L"Проверить TCP");
    form.AddButton(x + 132, 325, 150, 30, ID_PROXY_SAVE, L"Сохранить");
    form.AddButton(x + 294, 325, 236, 30, ID_PROXY_ACTIVATE, L"Активировать и перезапустить");
    form.AddButton(x, 370, 180, 30, ID_PROXY_DIRECT, L"Прямое соединение");
    form.AddButton(x + 192, 370, 150, 30, IDOK, L"Сохранить и закрыть");
    form.AddButton(x + 354, 370, 176, 30, IDCANCEL, L"Отмена");
    form.AddLabel(x, 425, 530,
                  L"WebView2 читает proxy-флаги при создании окружения.\n"
                  L"Поэтому активация прокси перезапускает вкладки, сохраняя их URL.\n"
                  L"Пароль прокси хранится в локальной базе cimium.");
    form.SetDefaultCommand(IDOK);

    std::vector<Database::Proxy> items;
    std::vector<int> ids;
    int selectedId = 0;
    bool applyAndRestart = false;

    auto clearFields = [&]() {
        selectedId = 0;
        SendMessageW(list, LB_SETCURSEL, static_cast<WPARAM>(-1), 0);
        SetControlText(name, L"");
        SetControlText(host, L"");
        SetControlText(username, L"");
        SetControlText(password, L"");
        SetControlText(bypass, L"");
        SetEditText(port, "8080");
        SendMessageW(scheme, CB_SETCURSEL, 0, 0);
    };
    auto reload = [&]() {
        items = db_.Proxies();
        ids.clear();
        std::vector<std::wstring> labels;
        int select = -1;
        for (size_t i = 0; i < items.size(); ++i) {
            const auto& p = items[i];
            ids.push_back(p.id);
            labels.push_back(Utf8ToWide(p.name + "  ·  " +
                ProxyManager::Describe(std::optional<Database::Proxy>(p))));
            if (p.id == selectedId) select = static_cast<int>(i);
        }
        if (select < 0 && !ids.empty()) select = 0;
        FillList(list, labels, select);
    };
    auto load = [&]() {
        const int index = ListSelection(list);
        if (index < 0 || index >= static_cast<int>(ids.size())) { clearFields(); return; }
        selectedId = ids[static_cast<size_t>(index)];
        const auto& p = items[static_cast<size_t>(index)];
        SetEditText(name, p.name);
        SetEditText(host, p.host);
        SetEditText(username, p.username);
        SetEditText(password, p.password);
        SetEditText(bypass, p.bypass);
        SetEditText(port, std::to_string(p.port ? p.port : 8080));
        static const char* schemes[] = {"direct", "system", "http", "https", "socks5"};
        int schemeIndex = 2;
        for (int i = 0; i < 5; ++i) if (p.scheme == schemes[i]) schemeIndex = i;
        SendMessageW(scheme, CB_SETCURSEL, schemeIndex, 0);
    };
    auto read = [&]() {
        Database::Proxy p;
        p.id = selectedId;
        p.name = EditText(name);
        p.host = EditText(host);
        p.username = EditText(username);
        p.password = EditText(password);
        p.bypass = EditText(bypass);
        static const char* schemes[] = {"direct", "system", "http", "https", "socks5"};
        const int schemeIndex = ComboSelection(scheme);
        p.scheme = schemeIndex >= 0 && schemeIndex < 5 ? schemes[schemeIndex] : "http";
        try { p.port = std::stoi(EditText(port)); } catch (...) { p.port = 0; }
        for (const auto& old : items) if (old.id == selectedId) p.enabled = old.enabled;
        return p;
    };
    auto save = [&]() -> int {
        Database::Proxy p = read();
        const std::string error = ProxyManager::Validate(p);
        if (!error.empty()) { ShowMessage(Utf8ToWide(error), L"Проверьте прокси"); return 0; }
        int id = selectedId;
        if (id > 0) {
            db_.UpdateProxy(p);
        } else {
            id = db_.AddProxy(p);
            if (id <= 0) { ShowMessage(L"Не удалось сохранить профиль."); return 0; }
        }
        selectedId = id;
        reload();
        load();
        return id;
    };

    reload();
    load();
    form.Run([&](int id) -> bool {
        switch (id) {
            case ID_PROXY_LIST: load(); return false;
            case ID_PROXY_NEW: clearFields(); return false;
            case ID_PROXY_SAVE: save(); return false;
            case IDOK: return save() != 0;
            case ID_PROXY_DELETE: {
                if (selectedId <= 0) return false;
                if (MessageBoxW(form.Handle(), L"Удалить выбранный профиль прокси?", L"cimium",
                                MB_YESNO | MB_ICONQUESTION) != IDYES) return false;
                const bool wasActive = db_.ActiveProxy() && db_.ActiveProxy()->id == selectedId;
                db_.DeleteProxy(selectedId);
                if (wasActive) {
                    db_.SetActiveProxy(-1);
                    applyAndRestart = true;
                    form.Close(IDOK);
                } else {
                    selectedId = 0;
                    reload();
                    load();
                }
                return false;
            }
            case ID_PROXY_TEST: {
                Database::Proxy p = read();
                const std::string error = ProxyManager::Validate(p);
                if (!error.empty()) { ShowMessage(Utf8ToWide(error), L"Проверьте прокси"); return false; }
                std::string testError;
                const bool ok = ProxyManager::TestTcp(p, testError);
                ShowMessage(ok ? std::wstring(L"TCP-подключение к прокси успешно.") : Utf8ToWide(testError),
                            ok ? L"Прокси доступен" : L"Прокси недоступен");
                return false;
            }
            case ID_PROXY_ACTIVATE: {
                const int savedId = save();
                if (savedId <= 0) return false;
                db_.SetActiveProxy(savedId);
                applyAndRestart = true;
                form.Close(IDOK);
                return false;
            }
            case ID_PROXY_DIRECT:
                db_.SetActiveProxy(-1);
                applyAndRestart = true;
                form.Close(IDOK);
                return false;
            case IDCANCEL:
                form.Close(IDCANCEL);
                return false;
            default:
                return false;
        }
    });
    if (applyAndRestart) RestartEngine();
}

void BrowserWindow::ShowAccountsDialog() {
    ModalForm form(hwnd_, L"Google-аккаунты в cimium", 740, 470);
    HWND list = form.AddList(15, 15, 700, 245, ID_ACCOUNT_LIST);
    form.AddLabel(15, 275, 700,
                  L"Аккаунты запоминаются из Google-страниц и ACCOUNT_CHOOSER cookie.\n"
                  L"Для «Войти через Google» на стороннем сайте показывается выбор Google;\n"
                  L"cross-origin iframe cimium не читает и не подставляет пароли.");
    form.AddButton(15, 355, 210, 32, ID_ACCOUNT_CHOOSER, L"Выбрать аккаунт Google");
    form.AddButton(235, 355, 170, 32, ID_ACCOUNT_ADD, L"Добавить аккаунт");
    form.AddButton(415, 355, 130, 32, ID_ACCOUNT_REFRESH, L"Обновить");
    form.AddButton(555, 355, 160, 32, ID_ACCOUNT_REMOVE, L"Удалить из списка");
    form.AddButton(15, 415, 120, 30, IDOK, L"Закрыть");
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
    form.Run([&](int id) -> bool {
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
    ModalForm form(hwnd_, L"Закладки", 720, 430);
    HWND list = form.AddList(15, 15, 680, 250, ID_BOOKMARK_LIST);
    form.AddButton(15, 285, 150, 32, ID_BOOKMARK_OPEN, L"Открыть");
    form.AddButton(175, 285, 190, 32, ID_BOOKMARK_ADD, L"Добавить текущую");
    form.AddButton(375, 285, 150, 32, ID_BOOKMARK_REMOVE, L"Удалить");
    form.AddButton(15, 375, 120, 30, IDOK, L"Закрыть");
    form.SetDefaultCommand(IDOK);

    std::vector<Database::Bookmark> items;
    auto reload = [&]() {
        items = db_.Bookmarks();
        std::vector<std::wstring> labels;
        for (const auto& item : items)
            labels.push_back(Utf8ToWide(item.title + "  —  " + item.url));
        FillList(list, labels, items.empty() ? -1 : 0);
    };
    auto selected = [&]() -> std::optional<Database::Bookmark> {
        const int index = ListSelection(list);
        if (index < 0 || index >= static_cast<int>(items.size())) return std::nullopt;
        return items[static_cast<size_t>(index)];
    };
    reload();
    form.Run([&](int id) -> bool {
        switch (id) {
            case ID_BOOKMARK_OPEN: {
                const auto item = selected();
                if (item) { NavigateActive(item->url); form.Close(IDOK); }
                return false;
            }
            case ID_BOOKMARK_ADD: {
                if (Tab* tab = ActiveTab()) {
                    db_.AddBookmark(WideToUtf8(tab->title), tab->url);
                    reload();
                }
                return false;
            }
            case ID_BOOKMARK_REMOVE: {
                const auto item = selected();
                if (item) { db_.DeleteBookmark(item->id); reload(); }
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
    ModalForm form(hwnd_, L"История", 760, 450);
    HWND list = form.AddList(15, 15, 720, 270, ID_HISTORY_LIST);
    form.AddButton(15, 305, 150, 32, ID_HISTORY_OPEN, L"Открыть");
    form.AddButton(175, 305, 180, 32, ID_HISTORY_CLEAR, L"Очистить историю");
    form.AddButton(15, 395, 120, 30, IDOK, L"Закрыть");
    form.SetDefaultCommand(IDOK);

    std::vector<Database::HistoryEntry> items;
    auto reload = [&]() {
        items = db_.History(500);
        std::vector<std::wstring> labels;
        for (const auto& item : items) {
            labels.push_back(Utf8ToWide(item.title + "  —  " + item.url + "  (" +
                                        std::to_string(item.visits) + ")"));
        }
        FillList(list, labels, items.empty() ? -1 : 0);
    };
    reload();
    form.Run([&](int id) -> bool {
        switch (id) {
            case ID_HISTORY_OPEN: {
                const int index = ListSelection(list);
                if (index >= 0 && index < static_cast<int>(items.size())) {
                    NavigateActive(items[static_cast<size_t>(index)].url);
                    form.Close(IDOK);
                }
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
