// cimium v0.1.0 — lightweight custom-drawn browser chrome (GDI+ on Win32).
// No WebView2 instance and no heavy UI framework is used for the browser UI,
// keeping resident memory close to a single WebView2 renderer.
#pragma once
#include "Common.h"
#include "Theme.h"
#include <gdiplus.h>
#include <vector>

namespace cimium {

class Chrome {
public:
    struct Hit {
        enum Kind {
            None, Caption, Minimize, Maximize, Close,
            Back, Forward, Reload, Home,
            AddressStar, AddressProxy,
            NewTab, Tab, TabClose,
            ActionBookmarks, ActionHistory, ActionAccounts, ActionSettings,
            BookmarkChip, FindPrev, FindNext, FindClose
        };
        Kind kind = None;
        int index = -1;
        bool operator==(const Hit& other) const { return kind == other.kind && index == other.index; }
        bool operator!=(const Hit& other) const { return !(*this == other); }
    };

    struct TabView {
        std::wstring title;
        std::string url;
        bool active = false;
        bool suspended = false;
        bool loading = false;
        Gdiplus::Bitmap* favicon = nullptr;
    };

    struct Chip {
        std::wstring title;
        std::string url;
    };

    void Configure(const ThemePalette& theme, bool compact, bool rounded, bool maximized, bool active);
    void SetState(bool canBack, bool canForward, bool loading, bool bookmarked,
                  bool proxyActive, bool findVisible, const std::wstring& findStatus,
                  bool showBookmarks, bool addressFocused, bool secure, bool isSearch);
    void SetTabs(std::vector<TabView> tabs, size_t activeIndex);
    void SetChips(std::vector<Chip> chips);
    void SetHover(const Hit& hit, bool pressed = false);
    void SetTooltip(const std::wstring& text) { tooltip_ = text; }

    void Resize(int width, int height, float scale);
    int ContentTop() const { return contentTop_; }
    RECT AddressEditRect() const { return addressEdit_; }
    RECT FindEditRect() const { return findEdit_; }
    Hit HitTest(int x, int y) const;
    const wchar_t* TooltipFor(const Hit& hit) const;
    void Paint(HDC dc);

private:
    struct Region {
        RECT rc{};
        Hit::Kind kind = Hit::None;
        int index = -1;
    };

    void Layout();
    void AddRegion(Hit::Kind kind, RECT rc, int index = -1);
    bool IsHovered(Hit::Kind kind, int index = -1) const;
    bool IsPressed(Hit::Kind kind, int index = -1) const;

    void DrawRoundRect(Gdiplus::Graphics& g, const RECT& r, float radius,
                       Gdiplus::Color fill, Gdiplus::Color stroke = Gdiplus::Color(0, 0, 0, 0),
                       float strokeW = 1.0f);
    void DrawIcon(Gdiplus::Graphics& g, Hit::Kind kind, const RECT& r, Gdiplus::Color color);
    void DrawText(Gdiplus::Graphics& g, const std::wstring& text, const RECT& r,
                  Gdiplus::Color color, float size, bool bold, bool centered = false);

    ThemePalette theme_;
    bool compact_ = false, rounded_ = true, maximized_ = false, active_ = true;
    bool canBack_ = false, canForward_ = false, loading_ = false, bookmarked_ = false;
    bool proxyActive_ = false, findVisible_ = false, showBookmarks_ = false;
    bool addressFocused_ = false, secure_ = false, isSearch_ = false;
    std::wstring findStatus_, tooltip_;
    std::vector<TabView> tabs_;
    size_t activeTab_ = 0;
    std::vector<Chip> chips_;
    Hit hover_, pressed_;

    int width_ = 0, height_ = 0;
    float scale_ = 1.0f;
    int titleH_ = 38, toolbarH_ = 48, bookmarksH_ = 32, findH_ = 40, contentTop_ = 86;
    RECT addressEdit_{}, findEdit_{};
    std::vector<Region> regions_;
};

} // namespace cimium
