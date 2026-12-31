// cimium v0.1.0 — color themes and accents.
// Pure value types; no heavy frameworks, no per-window allocations.
#pragma once
#include "Common.h"

namespace cimium {

inline constexpr const char* kAppVersion = "0.1.0";

enum class ThemeId { Dark = 0, Light = 1, Midnight = 2, Slate = 3, Sand = 4 };
enum class AccentId { Blue = 0, Violet = 1, Emerald = 2, Amber = 3, Rose = 4, Cyan = 5 };
enum class SiteColorScheme { Auto = 0, Light = 1, Dark = 2 };
enum class NewTabMode { Home = 0, Blank = 1, StartPage = 2 };

struct Rgb {
    unsigned char r = 0, g = 0, b = 0;
    constexpr Rgb() = default;
    constexpr Rgb(unsigned char rr, unsigned char gg, unsigned char bb) : r(rr), g(gg), b(bb) {}
};

inline constexpr COLORREF ToColorRef(Rgb c) { return RGB(c.r, c.g, c.b); }

inline Rgb Mix(Rgb a, Rgb b, double t) {
    const double u = 1.0 - t;
    return Rgb(static_cast<unsigned char>(a.r * u + b.r * t),
               static_cast<unsigned char>(a.g * u + b.g * t),
               static_cast<unsigned char>(a.b * u + b.b * t));
}

struct ThemePalette {
    bool dark = true;
    Rgb chrome;          // main toolbar / active tab background
    Rgb tabBar;          // inactive tab strip background
    Rgb surface;         // dialogs / panels
    Rgb surfaceAlt;      // inputs / cards
    Rgb text;
    Rgb muted;
    Rgb border;
    Rgb hover;
    Rgb pressed;
    Rgb address;
    Rgb addressFocus;
    Rgb accent;
    Rgb accentText;
    Rgb danger;
    Rgb separator;
    Rgb tooltip;
};

ThemePalette GetTheme(ThemeId theme, AccentId accent);
Rgb AccentColor(AccentId accent);

std::wstring ThemeName(ThemeId id);
ThemeId ThemeFromName(std::string_view name, ThemeId fallback = ThemeId::Dark);
std::wstring AccentName(AccentId id);
AccentId AccentFromName(std::string_view name, AccentId fallback = AccentId::Blue);
std::wstring SiteColorSchemeName(SiteColorScheme id);
SiteColorScheme SiteColorSchemeFromName(std::string_view name);
std::wstring NewTabModeName(NewTabMode id);
NewTabMode NewTabModeFromName(std::string_view name);

} // namespace cimium
