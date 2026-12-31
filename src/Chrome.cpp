#include "Chrome.h"

#include <algorithm>
#include <cmath>

namespace cimium {

using Gdiplus::REAL; // GDI+ typedef lives in the Gdiplus namespace

namespace {

Gdiplus::Color GC(Rgb c, BYTE alpha = 255) {
    return Gdiplus::Color(alpha, c.r, c.g, c.b);
}

void RoundedPath(Gdiplus::GraphicsPath& path, REAL x, REAL y, REAL w, REAL h, REAL r) {
    r = std::min(r, std::min(w, h) * 0.5f);
    if (r <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, 2 * r, 2 * r, 180.0f, 90.0f);
    path.AddArc(x + w - 2 * r, y, 2 * r, 2 * r, 270.0f, 90.0f);
    path.AddArc(x + w - 2 * r, y + h - 2 * r, 2 * r, 2 * r, 0.0f, 90.0f);
    path.AddArc(x, y + h - 2 * r, 2 * r, 2 * r, 90.0f, 90.0f);
    path.CloseFigure();
}

void StylePen(Gdiplus::Pen& pen) {
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
}

void DrawStar(Gdiplus::Graphics& g, REAL cx, REAL cy, REAL outer, Gdiplus::Color color, bool filled) {
    Gdiplus::PointF pts[10];
    const REAL inner = outer * 0.45f;
    for (int i = 0; i < 10; ++i) {
        const REAL angle = -3.14159265f / 2.0f + i * 3.14159265f / 5.0f;
        const REAL rad = (i % 2 == 0) ? outer : inner;
        pts[i] = Gdiplus::PointF(cx + std::cos(angle) * rad, cy + std::sin(angle) * rad);
    }
    if (filled) {
        Gdiplus::SolidBrush brush(color);
        g.FillPolygon(&brush, pts, 10);
    } else {
        Gdiplus::Pen pen(color, 1.5f);
        StylePen(pen);
        g.DrawPolygon(&pen, pts, 10);
    }
}

inline bool InRect(const RECT& r, int x, int y) {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

} // namespace

void Chrome::Configure(const ThemePalette& theme, bool compact, bool rounded, bool maximized, bool active) {
    theme_ = theme;
    compact_ = compact;
    rounded_ = rounded;
    maximized_ = maximized;
    active_ = active;
    if (width_ > 0) Layout();
}

void Chrome::SetState(bool canBack, bool canForward, bool loading, bool bookmarked,
                      bool proxyActive, bool findVisible, const std::wstring& findStatus,
                      bool showBookmarks, bool addressFocused, bool secure, bool isSearch) {
    canBack_ = canBack;
    canForward_ = canForward;
    loading_ = loading;
    bookmarked_ = bookmarked;
    proxyActive_ = proxyActive;
    findVisible_ = findVisible;
    findStatus_ = findStatus;
    showBookmarks_ = showBookmarks;
    addressFocused_ = addressFocused;
    secure_ = secure;
    isSearch_ = isSearch;
    if (width_ > 0) Layout();
}

void Chrome::SetTabs(std::vector<TabView> tabs, size_t activeIndex) {
    tabs_ = std::move(tabs);
    activeTab_ = activeIndex;
    if (width_ > 0) Layout();
}

void Chrome::SetChips(std::vector<Chip> chips) {
    chips_ = std::move(chips);
    if (width_ > 0) Layout();
}

void Chrome::SetHover(const Hit& hit, bool pressed) {
    hover_ = hit;
    pressed_ = pressed ? hit : Hit{};
}

void Chrome::Resize(int width, int height, float scale) {
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    scale_ = std::clamp(scale, 0.8f, 2.5f);
    Layout();
}

void Chrome::AddRegion(Hit::Kind kind, RECT rc, int index) {
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    regions_.push_back(Region{rc, kind, index});
}

void Chrome::Layout() {
    regions_.clear();
    const auto s = [this](float v) { return static_cast<int>(std::lround(v * scale_)); };

    titleH_ = s(compact_ ? 32.0f : 38.0f);
    toolbarH_ = s(compact_ ? 42.0f : 48.0f);
    bookmarksH_ = showBookmarks_ && !chips_.empty() ? s(30.0f) : 0;
    findH_ = findVisible_ ? s(38.0f) : 0;
    contentTop_ = titleH_ + toolbarH_ + bookmarksH_ + findH_;

    const int wbW = s(46.0f);
    const int captionRight = width_ - 3 * wbW;
    AddRegion(Hit::Minimize, RECT{captionRight, 0, captionRight + wbW, titleH_});
    AddRegion(Hit::Maximize, RECT{captionRight + wbW, 0, captionRight + 2 * wbW, titleH_});
    AddRegion(Hit::Close, RECT{captionRight + 2 * wbW, 0, width_, titleH_});

    const int tabLeft = s(42.0f);
    const int newTabW = s(30.0f);
    const int tabRight = captionRight - newTabW - s(4.0f);
    AddRegion(Hit::NewTab, RECT{tabRight, s(4.0f), tabRight + newTabW, titleH_ - s(4.0f)});

    const int avail = std::max(s(60.0f), tabRight - tabLeft - s(4.0f));
    const size_t n = std::max<size_t>(1, tabs_.size());
    const int tabW = std::min(s(210.0f), std::max(s(64.0f), avail / static_cast<int>(n)));
    const int tabY = s(2.0f);
    const int tabH = titleH_ - tabY;
    for (size_t i = 0; i < tabs_.size(); ++i) {
        const int x = tabLeft + static_cast<int>(i) * tabW;
        if (x + tabW > tabRight) break;
        const int closeW = s(22.0f);
        AddRegion(Hit::Tab, RECT{x, tabY, x + tabW, tabY + tabH}, static_cast<int>(i));
        AddRegion(Hit::TabClose,
                  RECT{x + tabW - closeW - s(3.0f), tabY + s(3.0f), x + tabW - s(3.0f), tabY + tabH - s(3.0f)},
                  static_cast<int>(i));
    }

    // Toolbar row.
    const int toolbarY = titleH_;
    const int btn = s(34.0f);
    const int btnY = toolbarY + (toolbarH_ - btn) / 2;
    int x = s(8.0f);
    AddRegion(Hit::Back, RECT{x, btnY, x + btn, btnY + btn}); x += btn + s(2.0f);
    AddRegion(Hit::Forward, RECT{x, btnY, x + btn, btnY + btn}); x += btn + s(2.0f);
    AddRegion(Hit::Reload, RECT{x, btnY, x + btn, btnY + btn}); x += btn + s(2.0f);
    AddRegion(Hit::Home, RECT{x, btnY, x + btn, btnY + btn}); x += btn + s(8.0f);

    const int rightBtn = s(34.0f);
    int rx = width_ - s(8.0f);
    AddRegion(Hit::ActionSettings, RECT{rx - rightBtn, btnY, rx, btnY + rightBtn}); rx -= rightBtn + s(2.0f);
    AddRegion(Hit::ActionAccounts, RECT{rx - rightBtn, btnY, rx, btnY + rightBtn}); rx -= rightBtn + s(2.0f);
    AddRegion(Hit::ActionHistory, RECT{rx - rightBtn, btnY, rx, btnY + rightBtn}); rx -= rightBtn + s(2.0f);
    AddRegion(Hit::ActionBookmarks, RECT{rx - rightBtn, btnY, rx, btnY + rightBtn}); rx -= rightBtn + s(10.0f);

    const int pillH = s(32.0f);
    const int pillY = toolbarY + (toolbarH_ - pillH) / 2;
    const int pillLeft = x;
    const int pillRight = rx;
    const int starW = s(30.0f), proxyW = s(30.0f);
    const int iconW = s(30.0f);
    AddRegion(Hit::AddressProxy, RECT{pillRight - proxyW, pillY, pillRight, pillY + pillH});
    AddRegion(Hit::AddressStar, RECT{pillRight - proxyW - starW, pillY, pillRight - proxyW, pillY + pillH});
    addressEdit_ = RECT{pillLeft + iconW, pillY + s(2.0f),
                        pillRight - proxyW - starW, pillY + pillH - s(2.0f)};

    // Bookmarks bar.
    if (bookmarksH_ > 0) {
        const int y = titleH_ + toolbarH_;
        int cx = s(10.0f);
        const int chipH = bookmarksH_ - s(8.0f);
        const int chipY = y + s(4.0f);
        for (size_t i = 0; i < chips_.size(); ++i) {
            const int cw = s(150.0f);
            if (cx + cw > width_ - s(10.0f)) break;
            AddRegion(Hit::BookmarkChip, RECT{cx, chipY, cx + cw, chipY + chipH}, static_cast<int>(i));
            cx += cw + s(4.0f);
        }
    }

    // Find bar.
    findEdit_ = RECT{};
    if (findH_ > 0) {
        const int y = contentTop_ - findH_;
        const int fbtn = s(30.0f);
        const int fy = y + (findH_ - fbtn) / 2;
        int fx = width_ - s(8.0f);
        AddRegion(Hit::FindClose, RECT{fx - fbtn, fy, fx, fy + fbtn}); fx -= fbtn + s(2.0f);
        AddRegion(Hit::FindNext, RECT{fx - fbtn, fy, fx, fy + fbtn}); fx -= fbtn + s(2.0f);
        AddRegion(Hit::FindPrev, RECT{fx - fbtn, fy, fx, fy + fbtn}); fx -= fbtn + s(8.0f);
        findEdit_ = RECT{s(12.0f), y + s(4.0f), fx - s(60.0f), y + findH_ - s(4.0f)};
    }
}

bool Chrome::IsHovered(Hit::Kind kind, int index) const {
    return hover_.kind == kind && (index < 0 || hover_.index == index);
}

bool Chrome::IsPressed(Hit::Kind kind, int index) const {
    return pressed_.kind == kind && (index < 0 || pressed_.index == index);
}

Chrome::Hit Chrome::HitTest(int x, int y) const {
    for (const auto& r : regions_) {
        if (InRect(r.rc, x, y)) return Hit{r.kind, r.index};
    }
    if (y >= 0 && y < titleH_) return Hit{Hit::Caption, -1};
    return Hit{};
}

const wchar_t* Chrome::TooltipFor(const Hit& hit) const {
    switch (hit.kind) {
        case Hit::Back: return L"Назад (Alt+←)";
        case Hit::Forward: return L"Вперёд (Alt+→)";
        case Hit::Reload: return L"Обновить (Ctrl+R)";
        case Hit::Home: return L"Домашняя страница";
        case Hit::NewTab: return L"Новая вкладка (Ctrl+T)";
        case Hit::ActionBookmarks: return L"Закладки (Ctrl+D — добавить)";
        case Hit::ActionHistory: return L"История (Ctrl+H)";
        case Hit::ActionAccounts: return L"Google-аккаунты";
        case Hit::ActionSettings: return L"Настройки (Ctrl+,)";
        case Hit::AddressStar: return L"Добавить/убрать закладку";
        case Hit::AddressProxy: return L"Прокси (открыть настройки)";
        case Hit::FindPrev: return L"Предыдущее совпадение";
        case Hit::FindNext: return L"Следующее совпадение";
        case Hit::FindClose: return L"Закрыть поиск (Esc)";
        case Hit::Minimize: return L"Свернуть";
        case Hit::Maximize: return L"Развернуть / восстановить";
        case Hit::Close: return L"Закрыть окно";
        default: return nullptr;
    }
}

void Chrome::DrawRoundRect(Gdiplus::Graphics& g, const RECT& r, float radius,
                           Gdiplus::Color fill, Gdiplus::Color stroke, float strokeW) {
    Gdiplus::GraphicsPath path;
    RoundedPath(path, static_cast<REAL>(r.left), static_cast<REAL>(r.top),
                static_cast<REAL>(r.right - r.left), static_cast<REAL>(r.bottom - r.top), radius);
    if (fill.GetA() > 0) {
        Gdiplus::SolidBrush brush(fill);
        g.FillPath(&brush, &path);
    }
    if (stroke.GetA() > 0) {
        Gdiplus::Pen pen(stroke, strokeW);
        g.DrawPath(&pen, &path);
    }
}

void Chrome::DrawText(Gdiplus::Graphics& g, const std::wstring& text, const RECT& r,
                      Gdiplus::Color color, float size, bool bold, bool centered) {
    if (text.empty() || r.right <= r.left || r.bottom <= r.top) return;
    Gdiplus::FontFamily family(L"Segoe UI");
    Gdiplus::Font font(&family, size * scale_, bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
                       Gdiplus::UnitPixel);
    Gdiplus::SolidBrush brush(color);
    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(centered ? Gdiplus::StringAlignmentCenter : Gdiplus::StringAlignmentNear);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    const Gdiplus::RectF rf(static_cast<REAL>(r.left), static_cast<REAL>(r.top),
                            static_cast<REAL>(r.right - r.left), static_cast<REAL>(r.bottom - r.top));
    g.DrawString(text.c_str(), static_cast<INT>(text.size()), &font, rf, &fmt, &brush);
}

void Chrome::DrawIcon(Gdiplus::Graphics& g, Hit::Kind kind, const RECT& r, Gdiplus::Color color) {
    const REAL cx = (r.left + r.right) * 0.5f;
    const REAL cy = (r.top + r.bottom) * 0.5f;
    const REAL m = std::min(r.right - r.left, r.bottom - r.top) * 0.24f;
    Gdiplus::Pen pen(color, std::max(1.3f, 1.6f * scale_));
    StylePen(pen);

    switch (kind) {
        case Hit::Minimize:
            g.DrawLine(&pen, cx - m, cy + m * 0.25f, cx + m, cy + m * 0.25f);
            break;
        case Hit::Maximize:
            if (maximized_) {
                g.DrawRectangle(&pen, cx - m, cy - m * 0.6f, m * 1.45f, m * 1.45f);
                g.DrawRectangle(&pen, cx - m * 0.45f, cy - m, m * 1.45f, m * 1.45f);
            } else {
                g.DrawRectangle(&pen, cx - m, cy - m, m * 2, m * 2);
            }
            break;
        case Hit::Close:
        case Hit::TabClose:
        case Hit::FindClose: {
            const REAL d = (kind == Hit::Close) ? m * 0.85f : m * 0.65f;
            g.DrawLine(&pen, cx - d, cy - d, cx + d, cy + d);
            g.DrawLine(&pen, cx + d, cy - d, cx - d, cy + d);
            break;
        }
        case Hit::NewTab:
            g.DrawLine(&pen, cx - m * 0.8f, cy, cx + m * 0.8f, cy);
            g.DrawLine(&pen, cx, cy - m * 0.8f, cx, cy + m * 0.8f);
            break;
        case Hit::Back:
        case Hit::Forward: {
            const float dir = (kind == Hit::Back) ? -1.0f : 1.0f;
            g.DrawLine(&pen, cx + dir * m * 0.85f, cy, cx - dir * m * 0.85f, cy);
            g.DrawLine(&pen, cx - dir * m * 0.25f, cy - m * 0.65f, cx - dir * m * 0.9f, cy);
            g.DrawLine(&pen, cx - dir * m * 0.25f, cy + m * 0.65f, cx - dir * m * 0.9f, cy);
            break;
        }
        case Hit::Reload:
            g.DrawArc(&pen, cx - m, cy - m, m * 2, m * 2, 35.0f, 285.0f);
            g.DrawLine(&pen, cx + m * 0.35f, cy - m * 1.05f, cx + m * 0.95f, cy - m * 0.85f);
            g.DrawLine(&pen, cx + m * 0.35f, cy - m * 1.05f, cx + m * 0.45f, cy - m * 0.4f);
            break;
        case Hit::Home: {
            Gdiplus::PointF roof[3] = {
                {cx - m * 1.05f, cy + m * 0.05f}, {cx, cy - m * 0.95f}, {cx + m * 1.05f, cy + m * 0.05f}};
            g.DrawLines(&pen, roof, 3);
            g.DrawLine(&pen, cx - m * 0.72f, cy - m * 0.05f, cx - m * 0.72f, cy + m * 0.9f);
            g.DrawLine(&pen, cx + m * 0.72f, cy - m * 0.05f, cx + m * 0.72f, cy + m * 0.9f);
            g.DrawLine(&pen, cx - m * 0.72f, cy + m * 0.9f, cx + m * 0.72f, cy + m * 0.9f);
            break;
        }
        case Hit::ActionBookmarks:
            DrawStar(g, cx, cy, m * 1.05f, color, false);
            break;
        case Hit::AddressStar:
            DrawStar(g, cx, cy, m * 0.95f, color, bookmarked_);
            break;
        case Hit::AddressProxy: {
            // Shield outline + status dot.
            Gdiplus::PointF shape[5] = {
                {cx, cy - m * 1.0f}, {cx + m * 0.85f, cy - m * 0.6f},
                {cx + m * 0.7f, cy + m * 0.45f}, {cx, cy + m * 1.0f},
                {cx - m * 0.7f, cy + m * 0.45f}};
            g.DrawPolygon(&pen, shape, 5);
            Gdiplus::SolidBrush dot(proxyActive_ ? GC(theme_.accent) : color);
            g.FillEllipse(&dot, cx - m * 0.22f, cy - m * 0.22f, m * 0.44f, m * 0.44f);
            break;
        }
        case Hit::ActionHistory:
            g.DrawEllipse(&pen, cx - m, cy - m, m * 2, m * 2);
            g.DrawLine(&pen, cx, cy - m * 0.55f, cx, cy);
            g.DrawLine(&pen, cx, cy, cx + m * 0.6f, cy + m * 0.3f);
            break;
        case Hit::ActionAccounts:
            g.DrawEllipse(&pen, cx - m * 0.42f, cy - m * 0.95f, m * 0.84f, m * 0.84f);
            g.DrawArc(&pen, cx - m, cy - m * 0.05f, m * 2, m * 1.8f, 200.0f, 140.0f);
            break;
        case Hit::ActionSettings:
            g.DrawEllipse(&pen, cx - m * 0.45f, cy - m * 0.45f, m * 0.9f, m * 0.9f);
            for (int i = 0; i < 8; ++i) {
                const float a = i * 3.14159265f / 4.0f;
                g.DrawLine(&pen, cx + std::cos(a) * m * 0.65f, cy + std::sin(a) * m * 0.65f,
                           cx + std::cos(a) * m * 1.05f, cy + std::sin(a) * m * 1.05f);
            }
            break;
        case Hit::FindPrev:
            g.DrawLine(&pen, cx - m * 0.7f, cy + m * 0.35f, cx, cy - m * 0.45f);
            g.DrawLine(&pen, cx, cy - m * 0.45f, cx + m * 0.7f, cy + m * 0.35f);
            break;
        case Hit::FindNext:
            g.DrawLine(&pen, cx - m * 0.7f, cy - m * 0.35f, cx, cy + m * 0.45f);
            g.DrawLine(&pen, cx, cy + m * 0.45f, cx + m * 0.7f, cy - m * 0.35f);
            break;
        case Hit::Tab: {
            // Generic globe fallback (used when no site favicon is available).
            g.DrawEllipse(&pen, cx - m * 0.95f, cy - m * 0.95f, m * 1.9f, m * 1.9f);
            g.DrawEllipse(&pen, cx - m * 0.4f, cy - m * 0.95f, m * 0.8f, m * 1.9f);
            g.DrawLine(&pen, cx - m * 0.95f, cy, cx + m * 0.95f, cy);
            break;
        }
        default:
            break;
    }
}

void Chrome::Paint(HDC dc) {
    if (!dc || width_ <= 0) return;
    // Only the chrome strip is double-buffered: the page area is covered by the
    // WebView2 child window, so allocating a full-window bitmap would waste RAM.
    const int chromeH = std::max(1, std::min(height_, contentTop_));
    const HDC mem = CreateCompatibleDC(dc);
    const HBITMAP bmp = CreateCompatibleBitmap(dc, width_, chromeH);
    const HBITMAP old = static_cast<HBITMAP>(SelectObject(mem, bmp));

    {
        Gdiplus::Graphics g(mem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

        Gdiplus::SolidBrush bg(GC(theme_.chrome));
        g.FillRectangle(&bg, REAL(0), REAL(0), static_cast<REAL>(width_), static_cast<REAL>(height_));

        // Title / tab strip.
        Gdiplus::SolidBrush tabBarBg(GC(theme_.tabBar));
        g.FillRectangle(&tabBarBg, REAL(0), REAL(0), static_cast<REAL>(width_), static_cast<REAL>(titleH_));

        const auto s = [this](float v) { return static_cast<int>(std::lround(v * scale_)); };
        const Gdiplus::Color textCol = GC(theme_.text);
        const Gdiplus::Color mutedCol = GC(theme_.muted);
        const Gdiplus::Color borderCol = GC(theme_.border);
        const Gdiplus::Color accentCol = GC(theme_.accent);

        // App badge.
        const int badge = s(22.0f);
        const RECT badgeRc{s(10.0f), (titleH_ - badge) / 2, s(10.0f) + badge, (titleH_ + badge) / 2};
        DrawRoundRect(g, badgeRc, s(6.0f), accentCol);
        DrawText(g, L"C", badgeRc, GC(theme_.accentText), 13.0f, true, true);

        // Tabs.
        const int wbW = s(46.0f);
        const int captionRight = width_ - 3 * wbW;
        const int newTabW = s(30.0f);
        const int tabRight = captionRight - newTabW - s(4.0f);
        const int tabLeft = s(42.0f);
        const int avail = std::max(s(60.0f), tabRight - tabLeft - s(4.0f));
        const size_t n = std::max<size_t>(1, tabs_.size());
        const int tabW = std::min(s(210.0f), std::max(s(64.0f), avail / static_cast<int>(n)));
        const int tabY = s(2.0f);
        const int tabH = titleH_ - tabY;

        for (size_t i = 0; i < tabs_.size(); ++i) {
            const int x = tabLeft + static_cast<int>(i) * tabW;
            if (x + tabW > tabRight) break;
            const RECT rc{x, tabY, x + tabW, tabY + tabH};
            const bool isActive = (i == activeTab_);
            const bool isHover = IsHovered(Hit::Tab, static_cast<int>(i));
            Gdiplus::Color fill = isActive ? GC(theme_.chrome)
                                : isHover ? GC(Mix(theme_.tabBar, theme_.hover, 0.55f))
                                          : GC(Mix(theme_.tabBar, theme_.chrome, 0.30f));
            DrawRoundRect(g, rc, s(8.0f), fill);
            if (isActive) {
                Gdiplus::SolidBrush ac(accentCol);
                g.FillRectangle(&ac, static_cast<REAL>(x + s(8.0f)), static_cast<REAL>(tabY),
                                static_cast<REAL>(tabW - s(16.0f)), static_cast<REAL>(s(2.0f)));
            } else if (i + 1 < tabs_.size()) {
                Gdiplus::Pen sep(GC(theme_.separator, 140), 1.0f);
                g.DrawLine(&sep, static_cast<REAL>(x + tabW), static_cast<REAL>(tabY + s(8.0f)),
                           static_cast<REAL>(x + tabW), static_cast<REAL>(tabY + tabH - s(8.0f)));
            }

            const RECT iconRc{x + s(8.0f), tabY + s(4.0f), x + s(8.0f) + s(16.0f), tabY + tabH - s(4.0f)};
            const auto& tab = tabs_[i];
            Gdiplus::Color iconColor = tab.suspended ? GC(theme_.muted) : accentCol;
            if (tab.loading) iconColor = mutedCol;
            if (tab.favicon && tab.favicon->GetLastStatus() == Gdiplus::Ok) {
                g.DrawImage(tab.favicon, static_cast<REAL>(iconRc.left), static_cast<REAL>(iconRc.top),
                            static_cast<REAL>(iconRc.right - iconRc.left),
                            static_cast<REAL>(iconRc.bottom - iconRc.top));
            } else {
                DrawIcon(g, Hit::Tab, iconRc, iconColor);
            }

            const int closeW = s(22.0f);
            const RECT titleRc{x + s(28.0f), tabY, x + tabW - closeW - s(6.0f), tabY + tabH};
            DrawText(g, tab.title.empty() ? std::wstring(L"Новая вкладка") : tab.title,
                     titleRc, isActive ? textCol : mutedCol, 11.5f, isActive);

            const RECT closeRc{x + tabW - closeW - s(3.0f), tabY + s(4.0f),
                               x + tabW - s(3.0f), tabY + tabH - s(4.0f)};
            if (isActive || IsHovered(Hit::Tab, static_cast<int>(i)) ||
                IsHovered(Hit::TabClose, static_cast<int>(i))) {
                if (IsHovered(Hit::TabClose, static_cast<int>(i)))
                    DrawRoundRect(g, closeRc, s(5.0f), GC(theme_.hover));
                DrawIcon(g, Hit::TabClose, closeRc, mutedCol);
            }
        }

        // New tab button.
        const RECT newTabRc{tabRight, s(4.0f), tabRight + newTabW, titleH_ - s(4.0f)};
        if (IsHovered(Hit::NewTab))
            DrawRoundRect(g, newTabRc, s(6.0f), IsPressed(Hit::NewTab) ? GC(theme_.pressed) : GC(theme_.hover));
        DrawIcon(g, Hit::NewTab, newTabRc, IsHovered(Hit::NewTab) ? textCol : mutedCol);

        // Window controls.
        for (int i = 0; i < 3; ++i) {
            const Hit::Kind kind = (i == 0) ? Hit::Minimize : (i == 1) ? Hit::Maximize : Hit::Close;
            const RECT rc{captionRight + i * wbW, 0, captionRight + (i + 1) * wbW, titleH_};
            if (IsHovered(kind)) {
                const Gdiplus::Color hoverFill = (kind == Hit::Close)
                    ? GC(Rgb(225, 62, 62)) : (IsPressed(kind) ? GC(theme_.pressed) : GC(theme_.hover));
                DrawRoundRect(g, rc, 0.0f, hoverFill);
                DrawIcon(g, kind, rc, (kind == Hit::Close) ? GC(Rgb(255, 255, 255)) : textCol);
            } else {
                DrawIcon(g, kind, rc, active_ ? textCol : mutedCol);
            }
        }

        // Toolbar buttons helper.
        const int btn = s(34.0f);
        const int btnY = titleH_ + (toolbarH_ - btn) / 2;
        auto paintButton = [&](Hit::Kind kind, int x, bool enabled) {
            const RECT rc{x, btnY, x + btn, btnY + btn};
            const bool hov = enabled && IsHovered(kind);
            if (hov)
                DrawRoundRect(g, rc, s(7.0f), IsPressed(kind) ? GC(theme_.pressed) : GC(theme_.hover));
            DrawIcon(g, kind, rc, enabled ? (hov ? textCol : mutedCol) : GC(theme_.muted, 95));
        };
        int x = s(8.0f);
        paintButton(Hit::Back, x, canBack_); x += btn + s(2.0f);
        paintButton(Hit::Forward, x, canForward_); x += btn + s(2.0f);
        paintButton(Hit::Reload, x, true); x += btn + s(2.0f);
        paintButton(Hit::Home, x, true); x += btn + s(8.0f);

        const int rightBtn = s(34.0f);
        int rx = width_ - s(8.0f);
        paintButton(Hit::ActionSettings, rx - rightBtn, true); rx -= rightBtn + s(2.0f);
        paintButton(Hit::ActionAccounts, rx - rightBtn, true); rx -= rightBtn + s(2.0f);
        paintButton(Hit::ActionHistory, rx - rightBtn, true); rx -= rightBtn + s(2.0f);
        paintButton(Hit::ActionBookmarks, rx - rightBtn, true); rx -= rightBtn + s(10.0f);

        // Address pill.
        const int pillH = s(32.0f);
        const int pillY = titleH_ + (toolbarH_ - pillH) / 2;
        const RECT pill{x, pillY, rx, pillY + pillH};
        const Gdiplus::Color pillFill = GC(addressFocused_ ? theme_.addressFocus : theme_.address);
        DrawRoundRect(g, pill, pillH * 0.5f, pillFill,
                      addressFocused_ ? accentCol : borderCol, addressFocused_ ? 1.5f * scale_ : 1.0f * scale_);

        // Security / search indicator.
        const RECT secRc{x + s(7.0f), pillY, x + s(7.0f) + s(22.0f), pillY + pillH};
        if (isSearch_) {
            Gdiplus::Pen p(mutedCol, 1.4f * scale_);
            StylePen(p);
            const REAL scx = (secRc.left + secRc.right) * 0.5f;
            const REAL scy = (secRc.top + secRc.bottom) * 0.5f;
            g.DrawEllipse(&p, scx - s(5.0f), scy - s(5.0f), static_cast<REAL>(s(10.0f)), static_cast<REAL>(s(10.0f)));
            g.DrawLine(&p, scx + s(3.5f), scy + s(3.5f), scx + s(7.0f), scy + s(7.0f));
        } else {
            Gdiplus::Pen p(secure_ ? GC(Rgb(64, 186, 128)) : GC(theme_.muted), 1.4f * scale_);
            StylePen(p);
            const REAL lx = (secRc.left + secRc.right) * 0.5f - s(4.5f);
            const REAL ly = (secRc.top + secRc.bottom) * 0.5f - s(2.0f);
            g.DrawRectangle(&p, lx, ly, static_cast<REAL>(s(9.0f)), static_cast<REAL>(s(7.0f)));
            g.DrawArc(&p, lx + s(2.0f), ly - s(4.0f), static_cast<REAL>(s(5.0f)), static_cast<REAL>(s(6.0f)), 180.0f, 180.0f);
        }

        const int proxyW = s(30.0f), starW = s(30.0f);
        const RECT starRc{rx - proxyW - starW, pillY, rx - proxyW, pillY + pillH};
        const RECT proxyRc{rx - proxyW, pillY, rx, pillY + pillH};
        if (IsHovered(Hit::AddressStar))
            DrawRoundRect(g, starRc, s(6.0f), GC(theme_.hover));
        DrawIcon(g, Hit::AddressStar, starRc, bookmarked_ ? accentCol : mutedCol);
        if (IsHovered(Hit::AddressProxy))
            DrawRoundRect(g, proxyRc, s(6.0f), GC(theme_.hover));
        DrawIcon(g, Hit::AddressProxy, proxyRc, proxyActive_ ? accentCol : mutedCol);

        // Bookmarks bar.
        if (bookmarksH_ > 0) {
            const int by = titleH_ + toolbarH_;
            Gdiplus::SolidBrush barBg(GC(Mix(theme_.chrome, theme_.tabBar, 0.35f)));
            g.FillRectangle(&barBg, REAL(0), static_cast<REAL>(by), static_cast<REAL>(width_),
                            static_cast<REAL>(bookmarksH_));
            int cx = s(10.0f);
            const int chipH = bookmarksH_ - s(8.0f);
            const int chipY = by + s(4.0f);
            for (size_t i = 0; i < chips_.size(); ++i) {
                const int cw = s(150.0f);
                if (cx + cw > width_ - s(10.0f)) break;
                const RECT rc{cx, chipY, cx + cw, chipY + chipH};
                if (IsHovered(Hit::BookmarkChip, static_cast<int>(i)))
                    DrawRoundRect(g, rc, s(5.0f), GC(theme_.hover));
                DrawText(g, chips_[i].title, RECT{cx + s(6.0f), chipY, cx + cw - s(6.0f), chipY + chipH},
                         textCol, 11.0f, false);
                cx += cw + s(4.0f);
            }
        }

        // Find bar.
        if (findH_ > 0) {
            const int fy = contentTop_ - findH_;
            Gdiplus::SolidBrush findBg(GC(Mix(theme_.chrome, theme_.surfaceAlt, 0.5f)));
            g.FillRectangle(&findBg, REAL(0), static_cast<REAL>(fy), static_cast<REAL>(width_),
                            static_cast<REAL>(findH_));
            Gdiplus::Pen sep(borderCol, 1.0f);
            g.DrawLine(&sep, 0.0f, static_cast<REAL>(fy), static_cast<REAL>(width_), static_cast<REAL>(fy));
            const RECT findPill{findEdit_.left - s(4.0f), findEdit_.top - s(2.0f),
                                findEdit_.right + s(4.0f), findEdit_.bottom + s(2.0f)};
            DrawRoundRect(g, findPill, s(6.0f), GC(theme_.address), borderCol, 1.0f);
            DrawText(g, findStatus_, RECT{findEdit_.right + s(10.0f), fy, width_ - 3 * s(32.0f) - s(18.0f), fy + findH_},
                     mutedCol, 11.0f, false);
            for (const auto kind : {Hit::FindPrev, Hit::FindNext, Hit::FindClose}) {
                for (const auto& r : regions_) {
                    if (r.kind != kind) continue;
                    if (IsHovered(kind))
                        DrawRoundRect(g, r.rc, s(6.0f), GC(theme_.hover));
                    DrawIcon(g, kind, r.rc, kind == Hit::FindClose ? mutedCol : textCol);
                }
            }
        }

        // Bottom chrome separator.
        {
            Gdiplus::Pen sep(borderCol, 1.0f);
            g.DrawLine(&sep, 0.0f, static_cast<REAL>(contentTop_) - 0.5f,
                       static_cast<REAL>(width_), static_cast<REAL>(contentTop_) - 0.5f);
        }

        // Simple tooltip for hovered chrome buttons.
        if (!tooltip_.empty()) {
            Gdiplus::FontFamily family(L"Segoe UI");
            Gdiplus::Font font(&family, 11.0f * scale_, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::StringFormat fmt;
            fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
            fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            Gdiplus::RectF bounds;
            g.MeasureString(tooltip_.c_str(), static_cast<INT>(tooltip_.size()), &font,
                            Gdiplus::RectF(0, 0, 10000, 1000), &fmt, &bounds);
            const int tw = static_cast<int>(bounds.Width) + s(20.0f);
            const int th = s(26.0f);
            int tx = s(10.0f);
            for (const auto& r : regions_) {
                if (r.kind == hover_.kind && r.index == hover_.index) {
                    tx = (r.rc.left + r.rc.right) / 2 - tw / 2;
                    break;
                }
            }
            tx = std::clamp(tx, 4, std::max(4, width_ - tw - 4));
            // Keep the tooltip inside the painted chrome strip, otherwise the
            // WebView2 child window would cover it.
            int ty = contentTop_ - th - s(4.0f);
            for (const auto& r : regions_) {
                if (r.kind == hover_.kind && r.index == hover_.index) {
                    ty = r.rc.bottom + s(4.0f);
                    break;
                }
            }
            ty = std::clamp(ty, s(4.0f), std::max(s(4.0f), chromeH - th - s(4.0f)));
            const RECT tip{tx, ty, tx + tw, ty + th};
            DrawRoundRect(g, tip, s(6.0f), GC(theme_.tooltip));
            Gdiplus::SolidBrush tipBrush(GC(Rgb(245, 247, 250)));
            const Gdiplus::RectF tr(static_cast<REAL>(tip.left), static_cast<REAL>(tip.top),
                                    static_cast<REAL>(tip.right - tip.left), static_cast<REAL>(tip.bottom - tip.top));
            g.DrawString(tooltip_.c_str(), static_cast<INT>(tooltip_.size()), &font, tr, &fmt, &tipBrush);
        }
    }

    BitBlt(dc, 0, 0, width_, chromeH, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);

    // Area below the chrome (visible only before the first tab paints).
    if (chromeH < height_) {
        Gdiplus::Graphics g(dc);
        Gdiplus::SolidBrush fill(GC(theme_.chrome));
        g.FillRectangle(&fill, 0, chromeH, width_, height_ - chromeH);
    }
}

} // namespace cimium
