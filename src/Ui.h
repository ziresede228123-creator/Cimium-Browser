#pragma once
#include "Common.h"
#include <functional>

namespace cimium {

// Small Win32 form helper used by the settings/proxy/account dialogs.
// It intentionally uses ordinary Win32 controls so the project does not need
// a UI framework or a resource compiler.
class ModalForm {
public:
    ModalForm(HWND parent, const wchar_t* title, int width, int height);
    ~ModalForm();
    ModalForm(const ModalForm&) = delete;
    ModalForm& operator=(const ModalForm&) = delete;

    HWND AddLabel(int x, int y, int width, const wchar_t* text);
    HWND AddEdit(int x, int y, int width, int height = 24, bool password = false);
    HWND AddButton(int x, int y, int width, int height, int id, const wchar_t* text);
    HWND AddCheck(int x, int y, int width, int id, const wchar_t* text, bool checked = false);
    HWND AddCombo(int x, int y, int width, int height, int id);
    HWND AddList(int x, int y, int width, int height, int id);

    void SetDefaultCommand(int id) { defaultCommand_ = id; }
    void Run(const std::function<bool(int)>& onCommand);
    void Close(int result = IDCANCEL);
    HWND Handle() const { return hwnd_; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT OnMessage(UINT message, WPARAM wParam, LPARAM lParam);

    HWND parent_ = nullptr;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    int defaultCommand_ = IDOK;
    int result_ = IDCANCEL;
    bool running_ = false;
    std::function<bool(int)> onCommand_;
};

std::wstring ControlText(HWND control);
void SetControlText(HWND control, const std::wstring& text);
void FillCombo(HWND combo, const std::vector<std::wstring>& items, int selected = -1);
int ComboSelection(HWND combo);
std::wstring CenteredDownloadPath(const std::wstring& filename);

} // namespace cimium
