#include "Ui.h"

#include <dwmapi.h>
#include <gdiplus.h>
#include <knownfolders.h>
#include <algorithm>
#include <cmath>

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif

namespace cimium {

using Gdiplus::REAL; // GDI+ typedef lives in the Gdiplus namespace

namespace {
const wchar_t* kFormClass = L"CimiumModalFormV1";

Gdiplus::Color GC(Rgb c, BYTE a = 255) { return Gdiplus::Color(a, c.r, c.g, c.b); }

void RoundedPath(Gdiplus::GraphicsPath& path, REAL x, REAL y, REAL w, REAL h, REAL r) {
    r = std::min(r, std::min(w, h) * 0.5f);
    if (r <= 0.5f) { path.AddRectangle(Gdiplus::RectF(x, y, w, h)); return; }
    path.AddArc(x, y, 2 * r, 2 * r, 180.0f, 90.0f);
    path.AddArc(x + w - 2 * r, y, 2 * r, 2 * r, 270.0f, 90.0f);
    path.AddArc(x + w - 2 * r, y + h - 2 * r, 2 * r, 2 * r, 0.0f, 90.0f);
    path.AddArc(x, y + h - 2 * r, 2 * r, 2 * r, 90.0f, 90.0f);
    path.CloseFigure();
}

void FillRound(Gdiplus::Graphics& g, const RECT& r, float radius, Gdiplus::Color fill,
               Gdiplus::Color stroke = Gdiplus::Color(0, 0, 0, 0), float strokeW = 1.0f) {
    Gdiplus::GraphicsPath path;
    RoundedPath(path, static_cast<REAL>(r.left), static_cast<REAL>(r.top),
                static_cast<REAL>(r.right - r.left), static_cast<REAL>(r.bottom - r.top), radius);
    if (fill.GetA() > 0) {
        Gdiplus::SolidBrush b(fill);
        g.FillPath(&b, &path);
    }
    if (stroke.GetA() > 0) {
        Gdiplus::Pen p(stroke, strokeW);
        g.DrawPath(&p, &path);
    }
}

void DrawUiText(Gdiplus::Graphics& g, const std::wstring& text, const RECT& r,
                Gdiplus::Color color, float sizePx, bool bold, bool centered = false) {
    if (text.empty() || r.right <= r.left) return;
    Gdiplus::FontFamily family(L"Segoe UI");
    Gdiplus::Font font(&family, sizePx, bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
                       Gdiplus::UnitPixel);
    Gdiplus::SolidBrush brush(color);
    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(centered ? Gdiplus::StringAlignmentCenter : Gdiplus::StringAlignmentNear);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    g.DrawString(text.c_str(), static_cast<INT>(text.size()), &font,
                 Gdiplus::RectF(static_cast<REAL>(r.left), static_cast<REAL>(r.top),
                                static_cast<REAL>(r.right - r.left), static_cast<REAL>(r.bottom - r.top)),
                 &fmt, &brush);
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
    wchar_t path[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, path)))
        return (std::filesystem::path(path) / filename).wstring();
    return (std::filesystem::temp_directory_path() / filename).wstring();
}

ModalForm::ModalForm(HWND parent, const wchar_t* title, int width, int height, const ThemePalette& theme)
    : parent_(parent), theme_(theme), width_(width), height_(height) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = &ModalForm::WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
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
    hwnd_ = CreateWindowExW(0, kFormClass, title, WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
                            x, y, rect.right - rect.left, rect.bottom - rect.top,
                            parent_, nullptr, GetModuleHandleW(nullptr), this);
    font_ = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    boldFont_ = CreateFontW(-15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    surfaceBrush_ = CreateSolidBrush(ToColorRef(theme_.surface));
    altBrush_ = CreateSolidBrush(ToColorRef(theme_.surfaceAlt));
    UpdateTheme();
}

ModalForm::~ModalForm() {
    for (const auto& [hwnd, proc] : oldProcs_) {
        if (IsWindow(hwnd)) SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(proc));
    }
    if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
    if (font_) DeleteObject(font_);
    if (boldFont_) DeleteObject(boldFont_);
    if (surfaceBrush_) DeleteObject(surfaceBrush_);
    if (altBrush_) DeleteObject(altBrush_);
}

void ModalForm::UpdateTheme() {
    if (!hwnd_) return;
    const COLORREF caption = ToColorRef(theme_.chrome);
    const COLORREF border = ToColorRef(theme_.border);
    DwmSetWindowAttribute(hwnd_, DWMWA_CAPTION_COLOR, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd_, DWMWA_BORDER_COLOR, &border, sizeof(border));
    const int corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    if (surfaceBrush_) DeleteObject(surfaceBrush_);
    if (altBrush_) DeleteObject(altBrush_);
    surfaceBrush_ = CreateSolidBrush(ToColorRef(theme_.surface));
    altBrush_ = CreateSolidBrush(ToColorRef(theme_.surfaceAlt));
    InvalidateRect(hwnd_, nullptr, TRUE);
}

HWND ModalForm::RegisterControl(HWND control, UiControlKind kind) {
    if (!control) return nullptr;
    states_[control] = State{kind, false, false, false};
    SetWindowLongPtrW(control, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    oldProcs_[control] = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
        control, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&ModalForm::ControlProc)));
    return control;
}

HWND ModalForm::AddLabel(int x, int y, int width, const wchar_t* text, bool bold, bool muted) {
    int lines = 1;
    if (text) for (const wchar_t* p = text; *p; ++p) if (*p == L'\n') ++lines;
    HWND control = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT,
                                   x, y, width, 19 * lines, hwnd_, nullptr, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(bold ? boldFont_ : font_), TRUE);
    if (muted) {
        // Muted labels are painted via WM_CTLCOLORSTATIC using a per-control map.
        states_[control] = State{UiControlKind::Button, false, false, false};
    }
    return control;
}

HWND ModalForm::AddEdit(int x, int y, int width, int height, bool password, int id) {
    DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL;
    if (password) style |= ES_PASSWORD;
    HWND control = CreateWindowExW(0, L"EDIT", L"", style,
                                   x, y, width, height, hwnd_,
                                   id ? reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)) : nullptr,
                                   GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    return control;
}

HWND ModalForm::AddButton(int x, int y, int width, int height, int id, const wchar_t* text) {
    HWND control = CreateWindowExW(0, L"BUTTON", text,
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                   x, y, width, height, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                   GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    return RegisterControl(control, UiControlKind::Button);
}

HWND ModalForm::AddPrimaryButton(int x, int y, int width, int height, int id, const wchar_t* text) {
    HWND control = AddButton(x, y, width, height, id, text);
    if (states_.count(control)) states_[control].kind = UiControlKind::Primary;
    return control;
}

HWND ModalForm::AddDangerButton(int x, int y, int width, int height, int id, const wchar_t* text) {
    HWND control = AddButton(x, y, width, height, id, text);
    if (states_.count(control)) states_[control].kind = UiControlKind::Danger;
    return control;
}

HWND ModalForm::AddToggle(int x, int y, int width, int id, const wchar_t* text, bool checked) {
    HWND control = CreateWindowExW(0, L"BUTTON", text,
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_OWNERDRAW,
                                   x, y, width, 28, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                   GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    return RegisterControl(control, UiControlKind::Toggle);
}

HWND ModalForm::AddCombo(int x, int y, int width, int height, int id) {
    HWND control = CreateWindowExW(0, L"COMBOBOX", L"",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                                   x, y, width, height, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                   GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    return control;
}

HWND ModalForm::AddList(int x, int y, int width, int height, int id) {
    HWND control = CreateWindowExW(0, L"LISTBOX", L"",
                                   WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY,
                                   x, y, width, height, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                   GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    return control;
}

HWND ModalForm::AddSidebar(int x, int y, int width, int height, int id) {
    HWND control = CreateWindowExW(0, L"LISTBOX", L"",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL |
                                   LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                                   x, y, width, height, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                   GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, LB_SETITEMHEIGHT, 0, 38);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    return RegisterControl(control, UiControlKind::Sidebar);
}

void ModalForm::Run(const std::function<bool(int, int)>& onCommand) {
    if (!hwnd_ || running_) return;
    onCommand_ = onCommand;
    running_ = true;
    if (parent_) EnableWindow(parent_, FALSE);
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);

    MSG msg{};
    while (running_ && IsWindow(hwnd_)) {
        const BOOL rc = GetMessageW(&msg, nullptr, 0, 0);
        if (rc == -1 || rc == 0) break;
        if ((msg.hwnd == hwnd_ || IsChild(hwnd_, msg.hwnd)) && msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE) {
                Close(IDCANCEL);
                continue;
            }
            if (msg.wParam == VK_RETURN && defaultCommand_ != 0) {
                wchar_t cls[64]{};
                GetClassNameW(msg.hwnd, cls, 64);
                if (wcscmp(cls, L"COMBOBOX") != 0) {
                    if (onCommand_ && onCommand_(defaultCommand_, 0)) Close(defaultCommand_);
                    continue;
                }
            }
        }
        // Dialog-style keyboard navigation (Tab / Shift+Tab / focus rects).
        if (IsDialogMessageW(hwnd_, &msg)) continue;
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

LRESULT CALLBACK ModalForm::ControlProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<ModalForm*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) return self->OnControlMessage(hwnd, message, wParam, lParam);
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT ModalForm::OnControlMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto it = states_.find(hwnd);
    const WNDPROC old = oldProcs_.count(hwnd) ? oldProcs_[hwnd] : nullptr;
    if (it != states_.end() && it->second.kind != UiControlKind::Sidebar) {
        switch (message) {
            case WM_MOUSEMOVE:
                if (!it->second.hover) {
                    it->second.hover = true;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                    TrackMouseEvent(&tme);
                }
                break;
            case WM_MOUSELEAVE:
                if (it->second.hover || it->second.pressed) {
                    it->second.hover = false;
                    it->second.pressed = false;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                break;
            case WM_LBUTTONDOWN:
                it->second.pressed = true;
                InvalidateRect(hwnd, nullptr, FALSE);
                break;
            case WM_LBUTTONUP:
                if (it->second.pressed) {
                    it->second.pressed = false;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                break;
            case WM_SETFOCUS:
                it->second.focus = true;
                InvalidateRect(hwnd, nullptr, FALSE);
                break;
            case WM_KILLFOCUS:
                it->second.focus = false;
                it->second.pressed = false;
                InvalidateRect(hwnd, nullptr, FALSE);
                break;
            default:
                break;
        }
    }
    return old ? CallWindowProcW(old, hwnd, message, wParam, lParam) : DefWindowProcW(hwnd, message, wParam, lParam);
}

void ModalForm::DrawItem(DRAWITEMSTRUCT* item) {
    if (!item) return;
    const auto it = states_.find(item->hwndItem);
    if (it == states_.end()) return;
    const State& st = it->second;
    Gdiplus::Graphics g(item->hDC);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    const RECT& r = item->rcItem;

    if (st.kind == UiControlKind::Sidebar) {
        if ((item->itemAction & (ODA_DRAWENTIRE | ODA_SELECT)) != 0) {
            Gdiplus::SolidBrush bg(GC(theme_.surface));
            g.FillRectangle(&bg, static_cast<REAL>(r.left), static_cast<REAL>(r.top),
                            static_cast<REAL>(r.right - r.left), static_cast<REAL>(r.bottom - r.top));
            const bool selected = (item->itemState & ODS_SELECTED) != 0;
            if (selected) {
                FillRound(g, RECT{r.left + 4, r.top + 2, r.right - 4, r.bottom - 2}, 7.0f,
                          GC(Mix(theme_.surfaceAlt, theme_.accent, 0.18f)));
                Gdiplus::SolidBrush bar(GC(theme_.accent));
                g.FillRectangle(&bar, static_cast<REAL>(r.left + 4), static_cast<REAL>(r.top + 8),
                                3.0f, static_cast<REAL>(r.bottom - r.top - 16));
            }
            wchar_t text[256]{};
            SendMessageW(item->hwndItem, LB_GETTEXT, item->itemID, reinterpret_cast<LPARAM>(text));
            DrawUiText(g, text, RECT{r.left + 16, r.top, r.right - 8, r.bottom},
                       selected ? GC(theme_.text) : GC(theme_.muted), 13.0f, selected);
        }
        return;
    }

    if (st.kind == UiControlKind::Toggle) {
        Gdiplus::SolidBrush bg(GC(theme_.surface));
        g.FillRectangle(&bg, static_cast<REAL>(r.left), static_cast<REAL>(r.top),
                        static_cast<REAL>(r.right - r.left), static_cast<REAL>(r.bottom - r.top));
        const bool checked = SendMessageW(item->hwndItem, BM_GETCHECK, 0, 0) == BST_CHECKED;
        const int trackW = 40, trackH = 22;
        const int ty = r.top + (r.bottom - r.top - trackH) / 2;
        const RECT track{r.left + 2, ty, r.left + 2 + trackW, ty + trackH};
        FillRound(g, track, 11.0f, checked ? GC(theme_.accent) : GC(theme_.border));
        const int knob = 16;
        const int kx = checked ? track.right - knob - 3 : track.left + 3;
        const int ky = ty + (trackH - knob) / 2;
        FillRound(g, RECT{kx, ky, kx + knob, ky + knob}, 8.0f, GC(Rgb(255, 255, 255)));
        wchar_t text[256]{};
        GetWindowTextW(item->hwndItem, text, 256);
        DrawUiText(g, text, RECT{track.right + 12, r.top, r.right, r.bottom}, GC(theme_.text), 13.0f, false);
        return;
    }

    // Push buttons.
    Gdiplus::Color fill;
    Gdiplus::Color border;
    Gdiplus::Color text;
    if (st.kind == UiControlKind::Primary) {
        fill = GC(st.pressed ? Mix(theme_.accent, Rgb(0, 0, 0), 0.18)
                             : st.hover ? Mix(theme_.accent, Rgb(255, 255, 255), 0.12) : theme_.accent);
        border = GC(theme_.accent);
        text = GC(theme_.accentText);
    } else if (st.kind == UiControlKind::Danger) {
        fill = GC(st.hover ? theme_.danger : Mix(theme_.surfaceAlt, theme_.danger, 0.18));
        border = GC(theme_.danger, 120);
        text = GC(st.hover ? theme_.accentText : theme_.danger);
    } else {
        fill = GC(st.pressed ? theme_.pressed : st.hover ? theme_.hover : theme_.surfaceAlt);
        border = GC(theme_.border);
        text = GC(theme_.text);
    }
    FillRound(g, r, 7.0f, fill, border, 1.0f);
    wchar_t caption[256]{};
    GetWindowTextW(item->hwndItem, caption, 256);
    DrawUiText(g, caption, r, text, 13.0f, st.kind == UiControlKind::Primary, true);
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
        case WM_ERASEBKGND: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            FillRect(dc, &rc, surfaceBrush_);
            return TRUE;
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            HWND control = reinterpret_cast<HWND>(lParam);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, ToColorRef(states_.count(control) ? theme_.muted : theme_.text));
            return reinterpret_cast<LRESULT>(surfaceBrush_);
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetBkMode(dc, OPAQUE);
            SetBkColor(dc, ToColorRef(theme_.surfaceAlt));
            SetTextColor(dc, ToColorRef(theme_.text));
            return reinterpret_cast<LRESULT>(altBrush_);
        }
        case WM_MEASUREITEM: {
            auto* mi = reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
            if (mi && mi->CtlType == ODT_LISTBOX) mi->itemHeight = 38;
            return TRUE;
        }
        case WM_DRAWITEM:
            DrawItem(reinterpret_cast<DRAWITEMSTRUCT*>(lParam));
            return TRUE;
        case WM_CLOSE:
            Close(IDCANCEL);
            return 0;
        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            const int notification = HIWORD(wParam);
            if (onCommand_ && onCommand_(id, notification)) Close(IDOK);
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
