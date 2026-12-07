// theme.h —— 主题模型与预设
// 主题由预设 id + 可选的颜色覆盖构成；颜色统一使用 D2D1_COLOR_F（线性存储的 sRGB 分量）。
#pragma once

#include <d2d1.h>
#include <windows.h>

#include <string>
#include <vector>

struct Theme {
    std::wstring id;
    std::wstring label;

    D2D1_COLOR_F bg;             // 窗口主背景
    D2D1_COLOR_F bgAlt;          // 背景渐变终点
    D2D1_COLOR_F surface;        // 卡片/搜索框/输入框底色
    D2D1_COLOR_F surfaceHover;   // 鼠标悬停
    D2D1_COLOR_F surfaceActive;  // 键盘选中
    D2D1_COLOR_F accent;         // 强调色
    D2D1_COLOR_F text;           // 主文字
    D2D1_COLOR_F textDim;        // 次要文字
    D2D1_COLOR_F border;         // 描边
    D2D1_COLOR_F shadow;         // 阴影

    float cornerRadius = 14.0f;  // DIP
    std::wstring fontFamily = L"Microsoft YaHei UI";
    float fontSize = 14.0f;      // DIP
    bool dark = true;
};

struct ThemePresetInfo {
    std::wstring id;
    std::wstring label;
};

std::vector<ThemePresetInfo> ThemePresets();

// 按 id 构造主题；未知 id 回退到 dark
Theme MakeTheme(const std::wstring& id);

// 解析 #RGB / #RRGGBB / #AARRGGBB，成功返回 true
bool ParseHexColor(const std::wstring& s, D2D1_COLOR_F* out);

// 主题色 -> GDI COLORREF（用于原生控件着色）
COLORREF ColorRefFromD2D(const D2D1_COLOR_F& c);

// 应用自定义颜色覆盖（空字符串表示不覆盖）
void ApplyThemeOverrides(Theme* t, const std::wstring& bg, const std::wstring& surface,
                         const std::wstring& accent, const std::wstring& text);
