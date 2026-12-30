#include "Ui.h"

#include <knownfolders.h>

namespace cimium {

namespace {
const wchar_t* kFormClass = L"CimiumModalForm";

void PrepareControl(HWND control, HFONT font) {
    if (font) SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
}
} // namespace

std::wstring ControlText(HWND control) {
    const int length = static_cast<int>(SendMessageW(control, WM_GETTEXTLENGTH, 0, 0));
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    SendMessageW(control, WM_GETTEXT, length + 1, reinterpret_cast<LPARAM>(text.data()));
    text.resize(length);
    return text;
}

void SetControlText(HWND control, const std::wstring& text) {
    SetWindowTextW(control, text.c_str());
}

void FillCombo(HWND combo, const std::vector<std::wstring>& items, int selected) {
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const auto& item : items)
        SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
    if (selected >= 0 && selected < static_cast<int>(items.size()))
        SendMessageW(combo, CB_SETCURSEL, selected, 0);
}

int ComboSelection(HWND combo) {
    return static_cast<int>(SendMessageW(combo, CB_GETCURSEL, 0, 0));
}

std::wstring CenteredDownloadPath(const std::wstring& filename) {
    PWSTR downloads = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, KF_FLAG_DEFAULT, nullptr, &downloads)) && downloads) {
        const std::wstring result = (std::filesystem::path(downloads) / filename).wstring();
        CoTaskMemFree(downloads);
        return result;
    }
    if (downloads) CoTaskMemFree(downloads);

    // Fallback for systems where the Downloads known folder is unavailable.
    wchar_t path[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, path)))
        return (std::filesystem::path(path) / filename).wstring();
    return (std::filesystem::temp_directory_path() / filename).wstring();
}

ModalForm::ModalForm(HWND parent, const wchar_t* title, int width, int height)
    : parent_(parent), width_(width), height_(height) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = &ModalForm::WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(LTGRAY_BRUSH));
    wc.lpszClassName = kFormClass;
    RegisterClassExW(&wc);

    RECT rect{0, 0, width_, height_};
    AdjustWindowRect(&rect, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE);
    int x = 0, y = 0;
    if (parent_) {
        RECT pr{};
        GetWindowRect(parent_, &pr);
        x = pr.left + (pr.right - pr.left - (rect.right - rect.left)) / 2;
        y = pr.top + (pr.bottom - pr.top - (rect.bottom - rect.top)) / 2;
    }
    hwnd_ = CreateWindowExW(0, kFormClass, title, WS_POPUP | WS_CAPTION | WS_SYSMENU,
                            x, y, rect.right - rect.left, rect.bottom - rect.top,
                            parent_, nullptr, GetModuleHandleW(nullptr), this);
    font_ = CreateFontW(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

ModalForm::~ModalForm() {
    if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
    if (font_) DeleteObject(font_);
}

HWND ModalForm::AddLabel(int x, int y, int width, const wchar_t* text) {
    int lines = 1;
    if (text) for (const wchar_t* p = text; *p; ++p) if (*p == L'\n') ++lines;
    HWND control = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT,
                                   x, y, width, 20 * lines, hwnd_, nullptr, GetModuleHandleW(nullptr), nullptr);
    PrepareControl(control, font_);
    return control;
}

HWND ModalForm::AddEdit(int x, int y, int width, int height, bool password) {
    DWORD style = WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL;
    if (password) style |= ES_PASSWORD;
    HWND control = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", style,
                                   x, y, width, height, hwnd_, nullptr, GetModuleHandleW(nullptr), nullptr);
    PrepareControl(control, font_);
    SendMessageW(control, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L""));
    return control;
}

HWND ModalForm::AddButton(int x, int y, int width, int height, int id, const wchar_t* text) {
    HWND control = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                   x, y, width, height, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                   GetModuleHandleW(nullptr), nullptr);
    PrepareControl(control, font_);
    return control;
}

HWND ModalForm::AddCheck(int x, int y, int width, int id, const wchar_t* text, bool checked) {
    HWND control = CreateWindowExW(0, L"BUTTON", text,
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                   x, y, width, 22, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                   GetModuleHandleW(nullptr), nullptr);
    PrepareControl(control, font_);
    if (checked) SendMessageW(control, BM_SETCHECK, BST_CHECKED, 0);
    return control;
}

HWND ModalForm::AddCombo(int x, int y, int width, int height, int id) {
    HWND control = CreateWindowExW(WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL |
                                   CBS_DROPDOWNLIST,
                                   x, y, width, height, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                   GetModuleHandleW(nullptr), nullptr);
    PrepareControl(control, font_);
    return control;
}

HWND ModalForm::AddList(int x, int y, int width, int height, int id) {
    HWND control = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                                   WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY,
                                   x, y, width, height, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                   GetModuleHandleW(nullptr), nullptr);
    PrepareControl(control, font_);
    return control;
}

void ModalForm::Run(const std::function<bool(int)>& onCommand) {
    if (!hwnd_ || running_) return;
    onCommand_ = onCommand;
    running_ = true;
    if (parent_) EnableWindow(parent_, FALSE);
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);

    MSG msg{};
    while (running_ && IsWindow(hwnd_)) {
        const BOOL rc = GetMessageW(&msg, nullptr, 0, 0);
        if (rc == -1) break;
        if (rc == 0) break;
        if ((msg.hwnd == hwnd_ || IsChild(hwnd_, msg.hwnd)) && msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE) { Close(IDCANCEL); continue; }
            if (msg.wParam == VK_RETURN && defaultCommand_ != 0) {
                if (onCommand_ && onCommand_(defaultCommand_)) { Close(IDOK); continue; }
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    running_ = false;
    if (parent_ && IsWindow(parent_)) {
        EnableWindow(parent_, TRUE);
        SetForegroundWindow(parent_);
    }
    onCommand_ = nullptr;
}

void ModalForm::Close(int result) {
    result_ = result;
    running_ = false;
    if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
}

LRESULT CALLBACK ModalForm::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    ModalForm* self = nullptr;
    if (message == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<ModalForm*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<ModalForm*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->OnMessage(message, wParam, lParam);
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT ModalForm::OnMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CLOSE:
            Close(IDCANCEL);
            return 0;
        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            if (onCommand_ && onCommand_(id)) Close(IDOK);
            return 0;
        }
        case WM_DESTROY:
            running_ = false;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

} // namespace cimium
