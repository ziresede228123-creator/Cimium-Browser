#pragma once
#include <functional>
#include <memory>
#include "Common.h"
#include <gdiplus.h>
#include "AccountManager.h"
#include "Chrome.h"
#include "Database.h"
#include "ProxyManager.h"
#include "Theme.h"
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
    bool loading = false;
    bool canGoBack = false;
    bool canGoForward = false;
    int64_t lastActive = 0;
    std::shared_ptr<Gdiplus::Bitmap> favicon;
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
    void OnChromeClick(const Chrome::Hit& hit, int x, int y);
    void OnChromeMouseMove(int x, int y);
    void OnChromeMouseLeave();
    void OnChromeDoubleClick(const Chrome::Hit& hit);
    void OnChromeMiddleClick(const Chrome::Hit& hit);

    static bool RegisterClass();
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

public:
    enum Command : int {
        ID_BACK = 1001, ID_FORWARD, ID_RELOAD, ID_HOME, ID_ADDRESS,
        ID_NEW_TAB, ID_CLOSE_TAB, ID_BOOKMARKS, ID_HISTORY,
        ID_ACCOUNTS, ID_SETTINGS, ID_BOOKMARK_CURRENT,
        ID_FIND, ID_FIND_NEXT, ID_FIND_PREV, ID_TOGGLE_BOOKMARKS_BAR,
        ID_ZOOM_IN, ID_ZOOM_OUT, ID_ZOOM_RESET, ID_FULLSCREEN,
        ID_NEXT_TAB, ID_PREV_TAB,
        ID_TAB_1 = 1100, ID_TAB_2, ID_TAB_3, ID_TAB_4, ID_TAB_5, ID_TAB_6, ID_TAB_7, ID_TAB_8
    };

private:
    void CreateControls();
    void LoadSettings();
    void ApplyTheme();
    void ApplyWindowAttributes();
    void RestoreWindowPlacement();
    void SaveWindowState();
    void SyncChrome();
    void CreateEnvironment();
    void OnEnvironmentReady(uint64_t generation, HRESULT error, ICoreWebView2Environment* environment);
    void CreateController(Tab* tab);
    void LoadTabUrl(Tab& tab);
    void SetupTab(Tab& tab);
    void ApplyWebViewSettings(Tab& tab);
    void NavigateActive(const std::string& rawUrl);
    std::string NewTabUrl() const;
    void NewTab(const std::string& url = "", bool activate = true);
    void ActivateTab(size_t index);
    void CloseTab(size_t index);
    void NextTab(int delta);
    void UpdateAddress();
    void SaveSession();
    void RestartEngine();
    void SuspendTab(Tab& tab);
    void ResumeTab(Tab& tab);
    Tab* ActiveTab();
    Tab* FindTab(uint64_t id, uint64_t generation = 0);
    size_t ActiveIndex() const { return activeIndex_; }

    void UpdateSuggestions();
    void HideSuggestions();
    void ShowFindBar(bool show);
    void DoFind(bool next);
    void UpdateFindStatus();
    std::string StartPageHtml() const;
    void ToggleFullscreen();
    void AdjustZoom(double delta);

    void OnNavigationStarting(Tab& tab, ICoreWebView2* sender, ICoreWebView2NavigationStartingEventArgs* args);
    void OnNavigationCompleted(Tab& tab, ICoreWebView2* sender, ICoreWebView2NavigationCompletedEventArgs* args);
    void OnWebMessage(Tab& tab, ICoreWebView2WebMessageReceivedEventArgs* args);
    void OnNewWindow(Tab& tab, ICoreWebView2NewWindowRequestedEventArgs* args);
    void OnPermissionRequested(ICoreWebView2PermissionRequestedEventArgs* args);
    void OnBasicAuthentication(ICoreWebView2BasicAuthenticationRequestedEventArgs* args);
    void RefreshAccountsFromActiveTab(std::function<void(size_t)> onDone = {});
    void ClearWebData(COREWEBVIEW2_BROWSING_DATA_KINDS kinds, const std::wstring& doneMessage);

    void ShowSettingsDialog(int page = 0);
    void ShowAccountsDialog();
    void ShowBookmarksDialog();
    void ShowHistoryDialog();
    void ShowMessage(const std::wstring& text, const wchar_t* title = L"cimium", HWND parent = nullptr);

    static LRESULT CALLBACK AddressEditProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK FindEditProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

    HWND hwnd_ = nullptr;
    Chrome chrome_;
    ThemePalette palette_;
    WNDPROC oldAddressProc_ = nullptr;
    WNDPROC oldFindProc_ = nullptr;
    HWND addressEdit_ = nullptr, findEdit_ = nullptr, suggestList_ = nullptr;
    HBRUSH addressBrush_ = nullptr, findBrush_ = nullptr, listBrush_ = nullptr;
    bool addressFocused_ = false;
    Chrome::Hit hover_{};
    int64_t hoverSince_ = 0;
    bool tooltipShown_ = false;
    bool findVisible_ = false;
    std::wstring findStatus_;
    bool fullscreen_ = false;
    RECT savedWindowRect_{};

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

    // Settings
    std::string homeUrl_ = "https://www.google.com/";
    SearchEngine searchEngine_ = SearchEngine::Google;
    NewTabMode newTabMode_ = NewTabMode::Home;
    std::string language_ = "ru-RU";
    ThemeId themeId_ = ThemeId::Dark;
    AccentId accentId_ = AccentId::Blue;
    SiteColorScheme siteScheme_ = SiteColorScheme::Auto;
    bool compactMode_ = false;
    bool roundedCorners_ = true;
    bool showBookmarksBar_ = false;
    bool restoreSession_ = true;
    bool rememberWindow_ = true;
    bool suspendInactive_ = true;
    int suspendDelayMin_ = 0;
    bool memorySaver_ = true;
    bool disableExtensions_ = true;
    bool trackingPrevention_ = false;
    bool devToolsEnabled_ = false;
    bool allowPermissions_ = false;
    bool ignoreTlsErrors_ = false;
};

int RunBrowser();

} // namespace cimium
