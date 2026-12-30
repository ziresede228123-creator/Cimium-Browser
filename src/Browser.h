#pragma once
#include <functional>
#include <memory>
#include "Common.h"
#include "AccountManager.h"
#include "Database.h"
#include "ProxyManager.h"
#include "Ui.h"
#include "third_party/webview2/WebView2.h"
#include "third_party/webview2/WebView2EnvironmentOptions.h"

namespace cimium {

class BrowserWindow;

struct Tab {
    uint64_t id = 0;
    uint64_t generation = 0;
    BrowserWindow* owner = nullptr;
    std::wstring title = L"Новая вкладка";
    std::string url;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> webview;
    bool controllerPending = false;
    bool suspended = false;
};

class BrowserWindow {
public:
    explicit BrowserWindow(HWND hwnd);
    ~BrowserWindow();

    bool Initialize();
    void Shutdown();
    void ResizeControls();
    void OnCommand(int id, int notification, HWND control);
    void OnAddressEnter();

    static bool RegisterClass();
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

public:
    enum Command : int {
        ID_BACK = 1001, ID_FORWARD, ID_RELOAD, ID_HOME, ID_ADDRESS, ID_GO,
        ID_NEW_TAB, ID_CLOSE_TAB, ID_TABS, ID_BOOKMARKS, ID_HISTORY,
        ID_ACCOUNTS, ID_PROXY, ID_SETTINGS
    };

private:
    void CreateControls();
    void LoadSettings();
    void CreateEnvironment();
    void OnEnvironmentReady(uint64_t generation, HRESULT error, ICoreWebView2Environment* environment);
    void CreateController(Tab* tab);
    void SetupTab(Tab& tab);
    void NavigateActive(const std::string& rawUrl);
    void NewTab(const std::string& url = "", bool activate = true);
    void ActivateTab(size_t index);
    void CloseTab(size_t index);
    void UpdateTabUi();
    void UpdateAddress();
    void SaveSession();
    void RestartEngine();
    void SuspendTab(Tab& tab);
    void ResumeTab(Tab& tab);
    Tab* ActiveTab();
    Tab* FindTab(uint64_t id, uint64_t generation = 0);
    size_t ActiveIndex() const { return activeIndex_; }

    void OnNavigationStarting(Tab& tab, ICoreWebView2* sender, ICoreWebView2NavigationStartingEventArgs* args);
    void OnNavigationCompleted(Tab& tab, ICoreWebView2* sender, ICoreWebView2NavigationCompletedEventArgs* args);
    void OnWebMessage(Tab& tab, ICoreWebView2WebMessageReceivedEventArgs* args);
    void OnNewWindow(Tab& tab, ICoreWebView2NewWindowRequestedEventArgs* args);
    void OnPermissionRequested(ICoreWebView2PermissionRequestedEventArgs* args);
    void OnBasicAuthentication(ICoreWebView2BasicAuthenticationRequestedEventArgs* args);
    void RefreshAccountsFromActiveTab(std::function<void(size_t)> onDone = {});

    void ShowSettingsDialog();
    void ShowProxyDialog();
    void ShowAccountsDialog();
    void ShowBookmarksDialog();
    void ShowHistoryDialog();
    void ShowMessage(const std::wstring& text, const wchar_t* title = L"cimium");

    static LRESULT CALLBACK AddressEditProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    WNDPROC oldAddressProc_ = nullptr;
    HWND backButton_ = nullptr, forwardButton_ = nullptr, reloadButton_ = nullptr, homeButton_ = nullptr;
    HWND addressEdit_ = nullptr, goButton_ = nullptr, newTabButton_ = nullptr, closeTabButton_ = nullptr;
    HWND tabsCombo_ = nullptr, bookmarksButton_ = nullptr, historyButton_ = nullptr;
    HWND accountsButton_ = nullptr, proxyButton_ = nullptr, settingsButton_ = nullptr;

    Database db_;
    AccountManager accounts_;
    std::filesystem::path dataDir_;
    std::vector<std::unique_ptr<Tab>> tabs_;
    size_t activeIndex_ = 0;
    uint64_t nextTabId_ = 1;
    uint64_t engineGeneration_ = 1;
    ComPtr<ICoreWebView2Environment> environment_;
    bool engineStarting_ = false;
    bool restarting_ = false;
    bool closing_ = false;

    std::string homeUrl_ = "https://www.google.com/";
    SearchEngine searchEngine_ = SearchEngine::Google;
    bool restoreSession_ = true;
    bool suspendInactive_ = true;
    bool devToolsEnabled_ = false;
    bool allowPermissions_ = false;
    bool ignoreTlsErrors_ = false;
    std::string language_ = "ru-RU";
};

int RunBrowser();

} // namespace cimium
