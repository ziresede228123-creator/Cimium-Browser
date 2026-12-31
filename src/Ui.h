#pragma once
#include "Common.h"
#include "Theme.h"
#include <functional>
#include <unordered_map>

namespace cimium {

enum class UiControlKind { Button, Primary, Danger, Toggle, Sidebar };

// Themed Win32 modal dialog helper. Uses standard Win32 controls with
// owner-draw styling (rounded buttons, toggle switches, sidebar) so dialogs
// match the browser chrome without loading any UI framework or WebView2.
class ModalForm {
public:
    ModalForm(HWND parent, const wchar_t* title, int width, int height, const ThemePalette& theme);
    ~ModalForm();
    ModalForm(const ModalForm&) = delete;
    ModalForm& operator=(const ModalForm&) = delete;

    HWND AddLabel(int x, int y, int width, const wchar_t* text, bool bold = false, bool muted = false);
    HWND AddEdit(int x, int y, int width, int height = 26, bool password = false, int id = 0);
    HWND AddButton(int x, int y, int width, int height, int id, const wchar_t* text);
    HWND AddPrimaryButton(int x, int y, int width, int height, int id, const wchar_t* text);
    HWND AddDangerButton(int x, int y, int width, int height, int id, const wchar_t* text);
    HWND AddToggle(int x, int y, int width, int id, const wchar_t* text, bool checked = false);
    HWND AddCombo(int x, int y, int width, int height, int id);
    HWND AddList(int x, int y, int width, int height, int id);
    HWND AddSidebar(int x, int y, int width, int height, int id);

    void SetDefaultCommand(int id) { defaultCommand_ = id; }
    void Run(const std::function<bool(int, int)>& onCommand);
    void Close(int result = IDCANCEL);
    HWND Handle() const { return hwnd_; }
    const ThemePalette& Theme() const { return theme_; }

private:
    struct State {
        UiControlKind kind = UiControlKind::Button;
        bool hover = false;
        bool pressed = false;
        bool focus = false;
    };

    HWND RegisterControl(HWND control, UiControlKind kind);
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK ControlProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT OnMessage(UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT OnControlMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    void DrawItem(DRAWITEMSTRUCT* item);
    void UpdateTheme();

    HWND parent_ = nullptr;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    HFONT boldFont_ = nullptr;
    HBRUSH surfaceBrush_ = nullptr;
    HBRUSH altBrush_ = nullptr;
    ThemePalette theme_;
    int width_ = 0;
    int height_ = 0;
    int defaultCommand_ = IDOK;
    int result_ = IDCANCEL;
    bool running_ = false;
    bool bold_ = false;
    bool muted_ = false;
    std::function<bool(int, int)> onCommand_;
    std::unordered_map<HWND, State> states_;
    std::unordered_map<HWND, WNDPROC> oldProcs_;
};

std::wstring ControlText(HWND control);
void SetControlText(HWND control, const std::wstring& text);
void FillCombo(HWND combo, const std::vector<std::wstring>& items, int selected = -1);
int ComboSelection(HWND combo);
std::wstring CenteredDownloadPath(const std::wstring& filename);

} // namespace cimium
