#include "Theme.h"

namespace cimium {

Rgb AccentColor(AccentId accent) {
    switch (accent) {
        case AccentId::Violet:  return Rgb(138, 108, 240);
        case AccentId::Emerald: return Rgb(38, 176, 122);
        case AccentId::Amber:   return Rgb(226, 150, 46);
        case AccentId::Rose:    return Rgb(224, 92, 132);
        case AccentId::Cyan:    return Rgb(38, 165, 210);
        case AccentId::Blue:
        default:                return Rgb(74, 140, 245);
    }
}

ThemePalette GetTheme(ThemeId theme, AccentId accent) {
    ThemePalette p;
    const Rgb ac = AccentColor(accent);
    p.accent = ac;
    p.accentText = Rgb(255, 255, 255);

    switch (theme) {
        case ThemeId::Light: {
            p.dark = false;
            p.chrome      = Rgb(246, 247, 250);
            p.tabBar      = Rgb(232, 235, 241);
            p.surface     = Rgb(252, 253, 255);
            p.surfaceAlt  = Rgb(255, 255, 255);
            p.text        = Rgb(28, 33, 42);
            p.muted       = Rgb(110, 120, 136);
            p.border      = Rgb(212, 218, 228);
            p.hover       = Rgb(224, 229, 238);
            p.pressed     = Rgb(208, 215, 227);
            p.address     = Rgb(255, 255, 255);
            p.addressFocus= Rgb(255, 255, 255);
            p.danger      = Rgb(214, 64, 64);
            p.separator   = Rgb(222, 226, 234);
            p.tooltip     = Rgb(44, 50, 62);
            break;
        }
        case ThemeId::Midnight: {
            p.dark = true;
            p.chrome      = Rgb(12, 13, 18);
            p.tabBar      = Rgb(7, 8, 12);
            p.surface     = Rgb(18, 20, 27);
            p.surfaceAlt  = Rgb(26, 29, 38);
            p.text        = Rgb(238, 241, 247);
            p.muted       = Rgb(140, 148, 166);
            p.border      = Rgb(46, 50, 64);
            p.hover       = Rgb(34, 38, 50);
            p.pressed     = Rgb(44, 49, 64);
            p.address     = Rgb(28, 31, 41);
            p.addressFocus= Rgb(34, 38, 50);
            p.danger      = Rgb(232, 86, 86);
            p.separator   = Rgb(38, 42, 54);
            p.tooltip     = Rgb(34, 38, 50);
            break;
        }
        case ThemeId::Slate: {
            p.dark = true;
            p.chrome      = Rgb(35, 42, 54);
            p.tabBar      = Rgb(26, 32, 42);
            p.surface     = Rgb(40, 48, 61);
            p.surfaceAlt  = Rgb(48, 57, 72);
            p.text        = Rgb(233, 239, 248);
            p.muted       = Rgb(154, 168, 188);
            p.border      = Rgb(70, 82, 100);
            p.hover       = Rgb(56, 67, 84);
            p.pressed     = Rgb(66, 78, 97);
            p.address     = Rgb(27, 33, 43);
            p.addressFocus= Rgb(32, 39, 51);
            p.danger      = Rgb(236, 96, 100);
            p.separator   = Rgb(62, 73, 90);
            p.tooltip     = Rgb(28, 34, 44);
            break;
        }
        case ThemeId::Sand: {
            p.dark = false;
            p.chrome      = Rgb(247, 243, 236);
            p.tabBar      = Rgb(235, 229, 218);
            p.surface     = Rgb(252, 250, 246);
            p.surfaceAlt  = Rgb(255, 253, 250);
            p.text        = Rgb(48, 42, 35);
            p.muted       = Rgb(126, 115, 100);
            p.border      = Rgb(216, 206, 191);
            p.hover       = Rgb(228, 220, 207);
            p.pressed     = Rgb(216, 206, 190);
            p.address     = Rgb(255, 253, 250);
            p.addressFocus= Rgb(255, 253, 250);
            p.danger      = Rgb(204, 76, 66);
            p.separator   = Rgb(225, 216, 203);
            p.tooltip     = Rgb(62, 54, 45);
            break;
        }
        case ThemeId::Dark:
        default: {
            p.dark = true;
            p.chrome      = Rgb(32, 34, 41);
            p.tabBar      = Rgb(24, 26, 32);
            p.surface     = Rgb(36, 38, 46);
            p.surfaceAlt  = Rgb(44, 47, 57);
            p.text        = Rgb(235, 238, 244);
            p.muted       = Rgb(148, 156, 172);
            p.border      = Rgb(64, 68, 82);
            p.hover       = Rgb(52, 56, 68);
            p.pressed     = Rgb(62, 67, 81);
            p.address     = Rgb(24, 26, 32);
            p.addressFocus= Rgb(29, 32, 40);
            p.danger      = Rgb(232, 86, 86);
            p.separator   = Rgb(56, 60, 72);
            p.tooltip     = Rgb(22, 24, 30);
            break;
        }
    }
    return p;
}

std::wstring ThemeName(ThemeId id) {
    switch (id) {
        case ThemeId::Light:    return L"Светлая";
        case ThemeId::Midnight: return L"Полночь (OLED)";
        case ThemeId::Slate:    return L"Сланцевая";
        case ThemeId::Sand:     return L"Песочная";
        default:                return L"Тёмная";
    }
}

ThemeId ThemeFromName(std::string_view name, ThemeId fallback) {
    if (name == "Light") return ThemeId::Light;
    if (name == "Midnight") return ThemeId::Midnight;
    if (name == "Slate") return ThemeId::Slate;
    if (name == "Sand") return ThemeId::Sand;
    if (name == "Dark") return ThemeId::Dark;
    return fallback;
}

std::wstring AccentName(AccentId id) {
    switch (id) {
        case AccentId::Violet:  return L"Фиолетовый";
        case AccentId::Emerald: return L"Изумрудный";
        case AccentId::Amber:   return L"Янтарный";
        case AccentId::Rose:    return L"Розовый";
        case AccentId::Cyan:    return L"Бирюзовый";
        default:                return L"Синий";
    }
}

AccentId AccentFromName(std::string_view name, AccentId fallback) {
    if (name == "Violet") return AccentId::Violet;
    if (name == "Emerald") return AccentId::Emerald;
    if (name == "Amber") return AccentId::Amber;
    if (name == "Rose") return AccentId::Rose;
    if (name == "Cyan") return AccentId::Cyan;
    if (name == "Blue") return AccentId::Blue;
    return fallback;
}

std::wstring SiteColorSchemeName(SiteColorScheme id) {
    switch (id) {
        case SiteColorScheme::Light: return L"Светлая";
        case SiteColorScheme::Dark:  return L"Тёмная";
        default:                     return L"Авто (системная)";
    }
}

SiteColorScheme SiteColorSchemeFromName(std::string_view name) {
    if (name == "Light") return SiteColorScheme::Light;
    if (name == "Dark") return SiteColorScheme::Dark;
    return SiteColorScheme::Auto;
}

std::wstring NewTabModeName(NewTabMode id) {
    switch (id) {
        case NewTabMode::Blank:     return L"Пустая страница";
        case NewTabMode::StartPage: return L"Стартовая страница cimium";
        default:                    return L"Домашняя страница";
    }
}

NewTabMode NewTabModeFromName(std::string_view name) {
    if (name == "Blank") return NewTabMode::Blank;
    if (name == "StartPage") return NewTabMode::StartPage;
    return NewTabMode::Home;
}

} // namespace cimium
