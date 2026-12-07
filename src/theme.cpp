#include "theme.h"

#include <cwchar>

namespace {

D2D1_COLOR_F Hex(const wchar_t* s) {
    D2D1_COLOR_F c = D2D1::ColorF(0, 0, 0, 1.0f);
    ParseHexColor(s, &c);
    return c;
}

}  // namespace

bool ParseHexColor(const std::wstring& s, D2D1_COLOR_F* out) {
    std::wstring t = s;
    if (t.empty()) return false;
    if (t[0] == L'#') t.erase(0, 1);
    if (t.size() != 3 && t.size() != 6 && t.size() != 8) return false;
    for (wchar_t c : t) {
        if (!iswxdigit(c)) return false;
    }
    auto hexv = [](wchar_t c) -> unsigned {
        if (c >= L'0' && c <= L'9') return (unsigned)(c - L'0');
        if (c >= L'a' && c <= L'f') return (unsigned)(c - L'a' + 10);
        return (unsigned)(c - L'A' + 10);
    };
    unsigned r = 0, g = 0, b = 0, a = 255;
    if (t.size() == 3) {
        r = hexv(t[0]) * 17;
        g = hexv(t[1]) * 17;
        b = hexv(t[2]) * 17;
    } else if (t.size() == 6) {
        r = hexv(t[0]) * 16 + hexv(t[1]);
        g = hexv(t[2]) * 16 + hexv(t[3]);
        b = hexv(t[4]) * 16 + hexv(t[5]);
    } else {
        a = hexv(t[0]) * 16 + hexv(t[1]);
        r = hexv(t[2]) * 16 + hexv(t[3]);
        g = hexv(t[4]) * 16 + hexv(t[5]);
        b = hexv(t[6]) * 16 + hexv(t[7]);
    }
    out->r = r / 255.0f;
    out->g = g / 255.0f;
    out->b = b / 255.0f;
    out->a = a / 255.0f;
    return true;
}

COLORREF ColorRefFromD2D(const D2D1_COLOR_F& c) {
    auto q = [](float v) -> int {
        if (v <= 0.0f) return 0;
        if (v >= 1.0f) return 255;
        return (int)(v * 255.0f + 0.5f);
    };
    return RGB(q(c.r), q(c.g), q(c.b));
}

std::vector<ThemePresetInfo> ThemePresets() {
    return {
        {L"dark", L"深色"},
        {L"light", L"浅色"},
        {L"midnight", L"午夜蓝"},
        {L"graphite", L"石墨"},
    };
}

Theme MakeTheme(const std::wstring& id) {
    Theme t;
    t.id = id;
    t.shadow = D2D1::ColorF(0, 0, 0, 0.45f);
    t.cornerRadius = 14.0f;
    t.fontSize = 14.0f;

    if (id == L"light") {
        t.label = L"浅色";
        t.dark = false;
        t.bg = Hex(L"#F4F5F8");
        t.bgAlt = Hex(L"#EBEEF4");
        t.surface = Hex(L"#FFFFFF");
        t.surfaceHover = Hex(L"#EEF1F7");
        t.surfaceActive = Hex(L"#E2E9F8");
        t.accent = Hex(L"#2563EB");
        t.text = Hex(L"#171A21");
        t.textDim = Hex(L"#6B7280");
        t.border = Hex(L"#D9DFE8");
        t.shadow = D2D1::ColorF(0, 0, 0, 0.18f);
    } else if (id == L"midnight") {
        t.label = L"午夜蓝";
        t.dark = true;
        t.bg = Hex(L"#0C1424");
        t.bgAlt = Hex(L"#111B2E");
        t.surface = Hex(L"#16223A");
        t.surfaceHover = Hex(L"#1D2C49");
        t.surfaceActive = Hex(L"#243656");
        t.accent = Hex(L"#4D9CFF");
        t.text = Hex(L"#E4EDF9");
        t.textDim = Hex(L"#7C8DA6");
        t.border = Hex(L"#1F2E48");
    } else if (id == L"graphite") {
        t.label = L"石墨";
        t.dark = true;
        t.bg = Hex(L"#191A1C");
        t.bgAlt = Hex(L"#1E2022");
        t.surface = Hex(L"#25262A");
        t.surfaceHover = Hex(L"#2C2E33");
        t.surfaceActive = Hex(L"#34363C");
        t.accent = Hex(L"#D9A441");
        t.text = Hex(L"#ECECEE");
        t.textDim = Hex(L"#98989F");
        t.border = Hex(L"#313236");
    } else {
        t.label = L"深色";
        t.dark = true;
        t.bg = Hex(L"#14161B");
        t.bgAlt = Hex(L"#1A1D25");
        t.surface = Hex(L"#20242C");
        t.surfaceHover = Hex(L"#272C36");
        t.surfaceActive = Hex(L"#2F3542");
        t.accent = Hex(L"#5B8DEF");
        t.text = Hex(L"#E9ECF2");
        t.textDim = Hex(L"#8B93A3");
        t.border = Hex(L"#2A2F3A");
    }

    return t;
}

void ApplyThemeOverrides(Theme* t, const std::wstring& bg, const std::wstring& surface,
                         const std::wstring& accent, const std::wstring& text) {
    if (!t) return;
    D2D1_COLOR_F c;
    if (ParseHexColor(bg, &c)) t->bg = c;
    if (ParseHexColor(surface, &c)) t->surface = c;
    if (ParseHexColor(accent, &c)) t->accent = c;
    if (ParseHexColor(text, &c)) t->text = c;
}
