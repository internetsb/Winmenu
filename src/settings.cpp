#include "settings.h"

#include <commdlg.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>

#include <algorithm>
#include <cstdlib>

#include "shell.h"
#include "util.h"

namespace {

enum : int {
    kIdSectionList = 1001,
    kIdSectionTitle = 1002,
    kIdSectionAdd = 1003,
    kIdSectionDel = 1004,
    kIdSectionUp = 1005,
    kIdSectionDown = 1006,

    kIdItemList = 1010,
    kIdItemAdd = 1011,
    kIdItemDel = 1012,
    kIdItemUp = 1013,
    kIdItemDown = 1014,

    kIdName = 1020,
    kIdType = 1021,
    kIdPath = 1022,
    kIdPathBrowse = 1023,
    kIdArgs = 1024,
    kIdCwd = 1025,
    kIdCwdBrowse = 1026,
    kIdIcon = 1027,
    kIdIconBrowse = 1028,
    kIdAdmin = 1029,

    kIdHotkey = 1030,
    kIdTheme = 1031,
    kIdAutoStart = 1032,
    kIdSave = 1033,
    kIdClose = 1034,
    kIdOpenConfig = 1035,
    kIdHint = 1036,
    kIdAdminLabel = 1037,
    kIdAutoLabel = 1038,

    kIdStartPos = 1040,
    kIdWinW = 1041,
    kIdWinH = 1042,
    kIdWinHint = 1043,
};

const wchar_t kClassName[] = L"WinMenuSettings";
const UINT_PTR kBtnTimer = 3;
const wchar_t kHintText[] =
    L"路径与参数支持环境变量（如 %USERPROFILE%）。图标可填 .ico / .png / .exe / .dll 路径，"
    L"或用“程序路径,索引”指定资源图标；留空则按目标路径自动推断。";

// ---------- 热键捕获控件 ----------
// 只读显示当前热键；获得焦点后直接按键即可录制组合键，无需手工输入文本。
const wchar_t kHotkeyClass[] = L"WinMenuHotkeyBox";

struct HotkeyBoxState {
    std::wstring text;
    bool focused = false;
    bool hint = false;  // 显示临时提示（例如缺少修饰键）
    HFONT font = nullptr;
    COLORREF bg = 0, fg = 0, dim = 0, accent = 0, border = 0;
};

HotkeyBoxState* HotkeyState(HWND h) {
    return reinterpret_cast<HotkeyBoxState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
}

void HotkeyBoxSetStyle(HWND h, HFONT font, COLORREF bg, COLORREF fg, COLORREF dim, COLORREF accent,
                       COLORREF border) {
    HotkeyBoxState* st = HotkeyState(h);
    if (!st) return;
    st->font = font;
    st->bg = bg;
    st->fg = fg;
    st->dim = dim;
    st->accent = accent;
    st->border = border;
    InvalidateRect(h, nullptr, TRUE);
}

bool IsModifierKey(UINT vk) {
    return vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN ||
           vk == VK_LCONTROL || vk == VK_RCONTROL || vk == VK_LSHIFT || vk == VK_RSHIFT ||
           vk == VK_LMENU || vk == VK_RMENU;
}

std::wstring ModifierPreview() {
    std::wstring s;
    if (GetKeyState(VK_CONTROL) & 0x8000) s += L"Ctrl+";
    if (GetKeyState(VK_MENU) & 0x8000) s += L"Alt+";
    if (GetKeyState(VK_SHIFT) & 0x8000) s += L"Shift+";
    if ((GetKeyState(VK_LWIN) & 0x8000) || (GetKeyState(VK_RWIN) & 0x8000)) s += L"Win+";
    s += L"…";
    return s;
}

LRESULT CALLBACK HotkeyBoxProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    HotkeyBoxState* st = HotkeyState(h);
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            auto* state = new HotkeyBoxState();
            SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)state);
            (void)cs;
            return TRUE;
        }
        case WM_NCDESTROY: {
            delete st;
            SetWindowLongPtrW(h, GWLP_USERDATA, 0);
            return 0;
        }
        case WM_SETFONT:
            if (st) {
                st->font = (HFONT)wp;
                InvalidateRect(h, nullptr, TRUE);
            }
            return 0;
        case WM_GETTEXT: {
            if (!st) return 0;
            size_t n = (size_t)wp;
            if (n == 0) return 0;
            wcsncpy_s(reinterpret_cast<wchar_t*>(lp), n, st->text.c_str(), _TRUNCATE);
            return (LRESULT)wcslen(reinterpret_cast<wchar_t*>(lp));
        }
        case WM_GETTEXTLENGTH:
            return st ? (LRESULT)st->text.size() : 0;
        case WM_SETTEXT: {
            if (!st) return FALSE;
            st->text = lp ? reinterpret_cast<const wchar_t*>(lp) : L"";
            st->hint = false;
            InvalidateRect(h, nullptr, TRUE);
            return TRUE;
        }
        case WM_LBUTTONDOWN:
            SetFocus(h);
            return 0;
        case WM_SETFOCUS:
            if (st) {
                st->focused = true;
                st->hint = false;
                InvalidateRect(h, nullptr, TRUE);
            }
            return 0;
        case WM_KILLFOCUS:
            if (st) {
                st->focused = false;
                st->hint = false;
                InvalidateRect(h, nullptr, TRUE);
            }
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            if (!st) break;
            UINT vk = (UINT)wp;
            if (IsModifierKey(vk)) {
                st->hint = true;
                InvalidateRect(h, nullptr, TRUE);
                return 0;
            }
            UINT mods = 0;
            if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
            if (GetKeyState(VK_MENU) & 0x8000) mods |= MOD_ALT;
            if (GetKeyState(VK_SHIFT) & 0x8000) mods |= MOD_SHIFT;
            if ((GetKeyState(VK_LWIN) & 0x8000) || (GetKeyState(VK_RWIN) & 0x8000)) mods |= MOD_WIN;
            if (mods == 0) {
                st->hint = true;  // 仅提示，不覆盖已有热键
                InvalidateRect(h, nullptr, TRUE);
                return 0;
            }
            st->text = FormatHotkey(mods, vk);
            st->hint = false;
            InvalidateRect(h, nullptr, TRUE);
            SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(h), EN_CHANGE), (LPARAM)h);
            return 0;
        }
        case WM_CHAR:
        case WM_SYSCHAR:
            return 0;  // 吞掉字符消息，避免提示音
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT rc{};
            GetClientRect(h, &rc);

            COLORREF bg = st ? st->bg : GetSysColor(COLOR_WINDOW);
            COLORREF border = (st && st->focused) ? st->accent : (st ? st->border : GetSysColor(COLOR_3DSHADOW));
            HBRUSH b = CreateSolidBrush(bg);
            HPEN pen = CreatePen(PS_SOLID, st && st->focused ? 2 : 1, border);
            HGDIOBJ ob = SelectObject(dc, b);
            HGDIOBJ op = SelectObject(dc, pen);
            RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, 6, 6);
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(b);
            DeleteObject(pen);

            std::wstring text;
            COLORREF color;
            if (st && st->hint) {
                text = L"需包含 Ctrl / Alt / Shift / Win";
                color = st->accent;
            } else if (st && st->focused) {
                text = st->text.empty() ? L"按下组合键…" : st->text;
                color = st->text.empty() ? st->dim : st->accent;
            } else {
                text = st ? st->text : L"";
                color = st ? st->fg : GetSysColor(COLOR_WINDOWTEXT);
            }

            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, color);
            HFONT old = (HFONT)SelectObject(dc, st && st->font ? st->font : GetStockObject(DEFAULT_GUI_FONT));
            RECT tr = rc;
            tr.left += 10;
            tr.right -= 8;
            DrawTextW(dc, text.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            SelectObject(dc, old);

            EndPaint(h, &ps);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

COLORREF BlendColor(COLORREF a, COLORREF b, float t) {
    auto mix = [t](int x, int y) { return (int)(x + (y - x) * t + 0.5f); };
    return RGB(mix(GetRValue(a), GetRValue(b)), mix(GetGValue(a), GetGValue(b)),
               mix(GetBValue(a), GetBValue(b)));
}

COLORREF ShadeColor(COLORREF c, float f) {
    auto s = [f](int v) { return (int)std::max(0.0f, std::min(255.0f, v * f)); };
    return RGB(s(GetRValue(c)), s(GetGValue(c)), s(GetBValue(c)));
}

std::wstring GetText(HWND h) {
    int n = GetWindowTextLengthW(h);
    if (n <= 0) return std::wstring();
    std::wstring s((size_t)n + 1, L'\0');
    GetWindowTextW(h, &s[0], n + 1);
    s.resize((size_t)n);
    return s;
}

void SetText(HWND h, const std::wstring& s) { SetWindowTextW(h, s.c_str()); }

std::wstring MakeItemText(const MenuItem& it) {
    std::wstring path = it.path.empty() ? L"(未设置)" : it.path;
    if (it.type == kItemCmd) return it.name + L"   ·   " + path;
    return it.name + L"   ·   " + path;
}

}  // namespace

SettingsWindow::~SettingsWindow() { Destroy(); }

bool SettingsWindow::Create(HINSTANCE inst, AppConfig* cfg) {
    inst_ = inst;
    cfg_ = cfg;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    constexpr DWORD kWinStyle = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_THICKFRAME |
                                WS_MAXIMIZEBOX;
    RECT rc{0, 0, 900, 660};
    AdjustWindowRectEx(&rc, kWinStyle, FALSE, 0);
    hwnd_ = CreateWindowExW(0, kClassName, L"WinMenu 设置", kWinStyle, CW_USEDEFAULT, CW_USEDEFAULT,
                            rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr, inst, this);
    if (!hwnd_) return false;

    dpi_ = GetDpiForWindow(hwnd_);

    // 按实际 DPI 调整客户区尺寸，并限制在当前显示器工作区内
    {
        float scale = dpi_ / 96.0f;
        int w = (int)(900.0f * scale);
        int h = (int)(660.0f * scale);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
        int maxW = mi.rcWork.right - mi.rcWork.left - 40;
        int maxH = mi.rcWork.bottom - mi.rcWork.top - 40;
        if (maxW > 320 && w > maxW) w = maxW;
        if (maxH > 240 && h > maxH) h = maxH;
        RECT r{0, 0, w, h};
        AdjustWindowRectEx(&r, kWinStyle, FALSE, 0);
        SetWindowPos(hwnd_, nullptr, 0, 0, r.right - r.left, r.bottom - r.top,
                     SWP_NOMOVE | SWP_NOZORDER);
    }
    theme_ = MakeTheme(cfg->theme);

    font_ = CreateUiFont(L"Microsoft YaHei UI", (int)(13.0f * dpi_ / 96.0f), false);
    fontSmall_ = CreateUiFont(L"Microsoft YaHei UI", (int)(11.5f * dpi_ / 96.0f), false);

    auto mkEdit = [&](int id, DWORD extra = 0) {
        return CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | extra, 0, 0,
                               10, 10, hwnd_, (HMENU)(INT_PTR)id, inst, nullptr);
    };
    auto mkButton = [&](int id, const wchar_t* text) {
        HWND h = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 10,
                                 10, hwnd_, (HMENU)(INT_PTR)id, inst, nullptr);
        buttons_.push_back(h);
        return h;
    };

    hSectionTitle_ = mkEdit(kIdSectionTitle);
    hSectionList_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                                    WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY, 0, 0, 10, 10,
                                    hwnd_, (HMENU)(INT_PTR)kIdSectionList, inst, nullptr);
    mkButton(kIdSectionAdd, L"新建");
    mkButton(kIdSectionDel, L"删除");
    mkButton(kIdSectionUp, L"上移");
    mkButton(kIdSectionDown, L"下移");

    hItemList_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                                 WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY, 0, 0, 10, 10, hwnd_,
                                 (HMENU)(INT_PTR)kIdItemList, inst, nullptr);
    mkButton(kIdItemAdd, L"新增菜单项");
    mkButton(kIdItemDel, L"删除");
    mkButton(kIdItemUp, L"上移");
    mkButton(kIdItemDown, L"下移");

    hName_ = mkEdit(kIdName);
    hType_ = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                             0, 0, 10, 200, hwnd_, (HMENU)(INT_PTR)kIdType, inst, nullptr);
    SendMessageW(hType_, CB_ADDSTRING, 0, (LPARAM)L"程序 / 文件 / 文件夹");
    SendMessageW(hType_, CB_ADDSTRING, 0, (LPARAM)L"网址");
    SendMessageW(hType_, CB_ADDSTRING, 0, (LPARAM)L"命令（cmd）");

    hPath_ = mkEdit(kIdPath);
    mkButton(kIdPathBrowse, L"浏览…");
    hArgs_ = mkEdit(kIdArgs);
    hCwd_ = mkEdit(kIdCwd);
    mkButton(kIdCwdBrowse, L"浏览…");
    hIcon_ = mkEdit(kIdIcon);
    mkButton(kIdIconBrowse, L"浏览…");
    hAdmin_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0, 10,
                              10, hwnd_, (HMENU)(INT_PTR)kIdAdmin, inst, nullptr);
    CreateWindowExW(0, L"STATIC", L"以管理员身份运行", WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 10,
                    10, hwnd_, (HMENU)(INT_PTR)kIdAdminLabel, inst, nullptr);

    WNDCLASSEXW hwc{};
    hwc.cbSize = sizeof(hwc);
    hwc.lpfnWndProc = HotkeyBoxProc;
    hwc.hInstance = inst;
    hwc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    hwc.lpszClassName = kHotkeyClass;
    RegisterClassExW(&hwc);
    hHotkey_ = CreateWindowExW(0, kHotkeyClass, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 26,
                               hwnd_, (HMENU)(INT_PTR)kIdHotkey, inst, nullptr);
    (void)0;
    hTheme_ = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                              0, 0, 10, 200, hwnd_, (HMENU)(INT_PTR)kIdTheme, inst, nullptr);
    for (const auto& p : ThemePresets()) {
        SendMessageW(hTheme_, CB_ADDSTRING, 0, (LPARAM)p.label.c_str());
    }
    hAutoStart_ = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0,
                                  10, 10, hwnd_, (HMENU)(INT_PTR)kIdAutoStart, inst, nullptr);
    CreateWindowExW(0, L"STATIC", L"开机自动启动", WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 10, 10,
                    hwnd_, (HMENU)(INT_PTR)kIdAutoLabel, inst, nullptr);
    mkButton(kIdOpenConfig, L"打开配置文件");
    mkButton(kIdSave, L"保存并应用");
    mkButton(kIdClose, L"关闭");

    hStartPos_ = CreateWindowExW(0, L"COMBOBOX", L"",
                                 WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 10, 200,
                                 hwnd_, (HMENU)(INT_PTR)kIdStartPos, inst, nullptr);
    SendMessageW(hStartPos_, CB_ADDSTRING, 0, (LPARAM)L"屏幕居中");
    SendMessageW(hStartPos_, CB_ADDSTRING, 0, (LPARAM)L"光标位置");
    SendMessageW(hStartPos_, CB_ADDSTRING, 0, (LPARAM)L"屏幕右侧居中");
    SendMessageW(hStartPos_, CB_ADDSTRING, 0, (LPARAM)L"上次关闭位置");
    hWinW_ = mkEdit(kIdWinW);
    hWinH_ = mkEdit(kIdWinH);
    CreateWindowExW(0, L"STATIC", L"0 = 自适应", WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 10, 10,
                    hwnd_, (HMENU)(INT_PTR)kIdWinHint, inst, nullptr);

    hHint_ = CreateWindowExW(0, L"STATIC", kHintText, WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 10, 10,
                             hwnd_, (HMENU)(INT_PTR)kIdHint, inst, nullptr);

    ApplyFonts();

    // 为所有按钮挂接悬停/按下状态跟踪
    animTimer_ = 0;
    btnAnim_.clear();
    for (HWND h : buttons_) {
        SetWindowSubclass(h, ButtonProc, 3, (DWORD_PTR)this);
        ButtonAnim st;
        st.hwnd = h;
        btnAnim_.push_back(st);
    }

    ApplyThemeColors();
    Layout();
    return true;
}

void SettingsWindow::ApplyFonts() {
    if (!hwnd_) return;
    for (HWND h : {hSectionTitle_, hSectionList_, hItemList_, hName_, hPath_, hArgs_, hCwd_, hIcon_,
                   hHotkey_, hHint_, GetDlgItem(hwnd_, kIdAdminLabel),
                   GetDlgItem(hwnd_, kIdAutoLabel)}) {
        if (h) SendMessageW(h, WM_SETFONT, (WPARAM)font_, TRUE);
    }
    for (HWND h : {hType_, hTheme_, hStartPos_, hWinW_, hWinH_}) {
        if (h) SendMessageW(h, WM_SETFONT, (WPARAM)font_, TRUE);
    }
    for (HWND h : buttons_) {
        if (h) SendMessageW(h, WM_SETFONT, (WPARAM)font_, TRUE);
    }
    HWND hint = GetDlgItem(hwnd_, kIdWinHint);
    if (hint) SendMessageW(hint, WM_SETFONT, (WPARAM)fontSmall_, TRUE);
    if (hAdmin_) SendMessageW(hAdmin_, WM_SETFONT, (WPARAM)fontSmall_, TRUE);
    if (hAutoStart_) SendMessageW(hAutoStart_, WM_SETFONT, (WPARAM)fontSmall_, TRUE);
}

SettingsWindow::ButtonAnim* SettingsWindow::FindAnim(HWND h) {
    for (auto& b : btnAnim_) {
        if (b.hwnd == h) return &b;
    }
    return nullptr;
}

void SettingsWindow::EnsureAnimTimer() {
    if (animTimer_ == 0 && hwnd_) animTimer_ = SetTimer(hwnd_, kBtnTimer, 15, nullptr);
}

LRESULT CALLBACK SettingsWindow::ButtonProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR,
                                            DWORD_PTR ref) {
    auto* self = reinterpret_cast<SettingsWindow*>(ref);
    if (self) {
        ButtonAnim* st = self->FindAnim(h);
        if (st) {
            switch (msg) {
                case WM_MOUSEMOVE: {
                    if (!st->hover) {
                        st->hover = true;
                        self->EnsureAnimTimer();
                    }
                    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, h, 0};
                    TrackMouseEvent(&tme);
                    break;
                }
                case WM_MOUSELEAVE:
                    if (st->hover) {
                        st->hover = false;
                        self->EnsureAnimTimer();
                    }
                    break;
                case WM_LBUTTONDOWN:
                    st->pressed = true;
                    InvalidateRect(h, nullptr, TRUE);
                    break;
                case WM_LBUTTONUP:
                    st->pressed = false;
                    InvalidateRect(h, nullptr, TRUE);
                    break;
                case WM_NCDESTROY:
                    RemoveWindowSubclass(h, ButtonProc, 3);
                    break;
                default:
                    break;
            }
        }
    }
    return DefSubclassProc(h, msg, wp, lp);
}

void SettingsWindow::Destroy() {
    if (hwnd_) {
        if (animTimer_) KillTimer(hwnd_, animTimer_);
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    animTimer_ = 0;
    btnAnim_.clear();
    if (font_) { DeleteObject(font_); font_ = nullptr; }
    if (fontSmall_) { DeleteObject(fontSmall_); fontSmall_ = nullptr; }
    if (brushBg_) { DeleteObject(brushBg_); brushBg_ = nullptr; }
    if (brushSurface_) { DeleteObject(brushSurface_); brushSurface_ = nullptr; }
    if (brushAccent_) { DeleteObject(brushAccent_); brushAccent_ = nullptr; }
}

void SettingsWindow::ApplyThemeColors() {
    if (brushBg_) DeleteObject(brushBg_);
    if (brushSurface_) DeleteObject(brushSurface_);
    if (brushAccent_) DeleteObject(brushAccent_);
    brushBg_ = CreateSolidBrushFromColor(ColorRefFromD2D(theme_.bg));
    brushSurface_ = CreateSolidBrushFromColor(ColorRefFromD2D(theme_.surface));
    brushAccent_ = CreateSolidBrushFromColor(ColorRefFromD2D(theme_.accent));

    BOOL dark = theme_.dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof(dark));  // DWMWA_USE_IMMERSIVE_DARK_MODE
    if (theme_.dark) {
        SetWindowTheme(hSectionList_, L"DarkMode_Explorer", nullptr);
        SetWindowTheme(hItemList_, L"DarkMode_Explorer", nullptr);
    } else {
        SetWindowTheme(hSectionList_, L"Explorer", nullptr);
        SetWindowTheme(hItemList_, L"Explorer", nullptr);
    }
    if (hHotkey_) {
        HotkeyBoxSetStyle(hHotkey_, font_, ColorRefFromD2D(theme_.surface), ColorRefFromD2D(theme_.text),
                          ColorRefFromD2D(theme_.textDim), ColorRefFromD2D(theme_.accent),
                          ColorRefFromD2D(theme_.border));
    }
    InvalidateRect(hwnd_, nullptr, TRUE);
}

void SettingsWindow::Layout() {
    if (!hwnd_) return;
    RECT client{};
    GetClientRect(hwnd_, &client);
    float baseW = 900.0f * dpi_ / 96.0f;
    float baseH = 660.0f * dpi_ / 96.0f;
    if (client.right > 0 && client.bottom > 0) {
        layoutScale_ = std::min((float)client.right / baseW, (float)client.bottom / baseH);
    }
    if (layoutScale_ <= 0.0f) layoutScale_ = 1.0f;
    auto S = [&](float v) { return (int)(v * dpi_ / 96.0f * layoutScale_); };

    const int M = S(16);
    const int rowH = S(26);
    const int btnH = S(28);

    // ---- 顶部工具条 ----
    int hy = S(15);
    SetWindowPos(hHotkey_, nullptr, S(54), hy, S(150), rowH, SWP_NOZORDER);
    SetWindowPos(hTheme_, nullptr, S(256), hy, S(112), S(200), SWP_NOZORDER);
    SetWindowPos(hAutoStart_, nullptr, S(382), hy + S(2), S(20), S(22), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd_, kIdAutoLabel), nullptr, S(406), hy + S(2), S(96), S(22),
                 SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd_, kIdOpenConfig), nullptr, S(494), S(14), S(116), btnH,
                 SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd_, kIdSave), nullptr, S(620), S(14), S(124), btnH, SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd_, kIdClose), nullptr, S(752), S(14), S(132), btnH, SWP_NOZORDER);

    // ---- 左：分栏 ----
    SetWindowPos(hSectionTitle_, nullptr, M, S(78), S(250), rowH, SWP_NOZORDER);
    SetWindowPos(hSectionList_, nullptr, M, S(112), S(250), S(430), SWP_NOZORDER);
    int sx = M;
    for (int id : {kIdSectionAdd, kIdSectionDel, kIdSectionUp, kIdSectionDown}) {
        SetWindowPos(GetDlgItem(hwnd_, id), nullptr, sx, S(550), S(58), S(30), SWP_NOZORDER);
        sx += S(64);
    }

    // ---- 右：菜单项 ----
    const int RX = S(282);
    const int RW = S(602);
    SetWindowPos(hItemList_, nullptr, RX, S(78), RW, S(210), SWP_NOZORDER);
    int ix = RX;
    int widths[] = {S(72), S(72), S(72), S(72)};
    int ids[] = {kIdItemAdd, kIdItemDel, kIdItemUp, kIdItemDown};
    for (int i = 0; i < 4; ++i) {
        SetWindowPos(GetDlgItem(hwnd_, ids[i]), nullptr, ix, S(294), widths[i], S(30), SWP_NOZORDER);
        ix += widths[i] + S(6);
    }

    const int LX = RX + S(68);   // 字段左边界
    const int FW = RW - S(68);   // 字段可用宽度
    const int bw = S(88);
    SetWindowPos(hName_, nullptr, LX, S(336), FW, rowH, SWP_NOZORDER);
    SetWindowPos(hType_, nullptr, LX, S(372), S(180), S(200), SWP_NOZORDER);
    SetWindowPos(hAdmin_, nullptr, LX + S(196), S(374), S(20), S(22), SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd_, kIdAdminLabel), nullptr, LX + S(220), S(374), S(180), S(22),
                 SWP_NOZORDER);
    SetWindowPos(hPath_, nullptr, LX, S(408), FW - bw - S(8), rowH, SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd_, kIdPathBrowse), nullptr, LX + FW - bw, S(408), bw, rowH, SWP_NOZORDER);
    SetWindowPos(hArgs_, nullptr, LX, S(444), FW, rowH, SWP_NOZORDER);
    SetWindowPos(hCwd_, nullptr, LX, S(480), FW - bw - S(8), rowH, SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd_, kIdCwdBrowse), nullptr, LX + FW - bw, S(480), bw, rowH, SWP_NOZORDER);
    SetWindowPos(hIcon_, nullptr, LX, S(516), FW - bw - S(8), rowH, SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd_, kIdIconBrowse), nullptr, LX + FW - bw, S(516), bw, rowH,
                 SWP_NOZORDER);
    // 启动尺寸与位置
    SetWindowPos(hStartPos_, nullptr, S(350), S(552), S(150), S(200), SWP_NOZORDER);
    SetWindowPos(hWinW_, nullptr, S(556), S(552), S(70), rowH, SWP_NOZORDER);
    SetWindowPos(hWinH_, nullptr, S(680), S(552), S(70), rowH, SWP_NOZORDER);
    SetWindowPos(GetDlgItem(hwnd_, kIdWinHint), nullptr, S(758), S(554), S(120), S(22), SWP_NOZORDER);
    SetWindowPos(hHint_, nullptr, RX, S(590), RW, S(56), SWP_NOZORDER);
}

void SettingsWindow::Show(HWND owner) {
    if (IsVisible()) {
        // 已打开时保留当前草稿，不从全局配置重新覆盖。
        bool focusTitle = pendingFocusTitle_;
        if (pendingSection_ >= 0 && pendingSection_ < (int)draft_.sections.size()) {
            CommitForm();
            sectionIdx_ = pendingSection_;
            itemIdx_ = pendingItem_;
            RefreshSections();
        }
        pendingSection_ = -1;
        pendingItem_ = -1;
        pendingFocusTitle_ = false;
        SetForegroundWindow(hwnd_);
        if (focusTitle) {
            SetFocus(hSectionTitle_);
            SendMessageW(hSectionTitle_, EM_SETSEL, 0, -1);
        }
        return;
    }

    draft_ = *cfg_;
    theme_ = MakeTheme(draft_.theme);
    ApplyThemeColors();
    Layout();

    sectionIdx_ = draft_.sections.empty() ? 0 : std::min(sectionIdx_, (int)draft_.sections.size() - 1);
    itemIdx_ = -1;

    // 应用外部请求的定位目标
    bool focusTitle = pendingFocusTitle_;
    if (pendingSection_ >= 0 && !draft_.sections.empty()) {
        sectionIdx_ = std::max(0, std::min(pendingSection_, (int)draft_.sections.size() - 1));
        itemIdx_ = pendingItem_;
    }
    pendingSection_ = -1;
    pendingItem_ = -1;
    pendingFocusTitle_ = false;

    loading_ = true;
    SetText(hHotkey_, draft_.hotkey);
    for (int i = 0; i < (int)ThemePresets().size(); ++i) {
        if (ThemePresets()[i].id == draft_.theme) SendMessageW(hTheme_, CB_SETCURSEL, i, 0);
    }
    std::wstring autoExe;
    bool autoStart = GetAutoStart(&autoExe);
    cfg_->autoStart = autoStart;
    draft_.autoStart = autoStart;
    CheckDlgButton(hwnd_, kIdAutoStart, autoStart ? BST_CHECKED : BST_UNCHECKED);
    int posIdx = draft_.startPosition == L"cursor"
                     ? 1
                     : (draft_.startPosition == L"right"
                            ? 2
                            : (draft_.startPosition == L"custom" ? 3 : 0));
    SendMessageW(hStartPos_, CB_SETCURSEL, posIdx, 0);
    SetText(hWinW_, std::to_wstring(draft_.width));
    SetText(hWinH_, std::to_wstring(draft_.height));
    loading_ = false;

    SetWindowTextW(hwnd_, L"WinMenu 设置");
    RefreshSections();
    if (itemIdx_ < 0) {
        int s = CurrentSection();
        if (s >= 0 && !draft_.sections[s].items.empty()) {
            itemIdx_ = 0;
            RefreshItems();
        }
    }
    ShowWindow(hwnd_, SW_SHOWNORMAL);
    SetForegroundWindow(hwnd_);

    if (focusTitle) {
        SetFocus(hSectionTitle_);
        SendMessageW(hSectionTitle_, EM_SETSEL, 0, -1);
    }
}

void SettingsWindow::ShowWithSelection(HWND owner, int section, int item, bool focusTitle) {
    pendingSection_ = section;
    pendingItem_ = item;
    pendingFocusTitle_ = focusTitle;
    Show(owner);
}

void SettingsWindow::Hide() {
    if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
}

bool SettingsWindow::IsVisible() const { return hwnd_ && IsWindowVisible(hwnd_); }

int SettingsWindow::CurrentSection() const {
    if (draft_.sections.empty()) return -1;
    return std::max(0, std::min(sectionIdx_, (int)draft_.sections.size() - 1));
}

int SettingsWindow::CurrentItem() const {
    int s = CurrentSection();
    if (s < 0) return -1;
    int n = (int)draft_.sections[s].items.size();
    if (n == 0 || itemIdx_ < 0 || itemIdx_ >= n) return -1;
    return itemIdx_;
}

void SettingsWindow::RefreshSections() {
    loading_ = true;
    SendMessageW(hSectionList_, LB_RESETCONTENT, 0, 0);
    for (const Section& s : draft_.sections) {
        SendMessageW(hSectionList_, LB_ADDSTRING, 0, (LPARAM)s.title.c_str());
    }
    int idx = CurrentSection();
    if (idx >= 0) {
        SendMessageW(hSectionList_, LB_SETCURSEL, idx, 0);
        SetText(hSectionTitle_, draft_.sections[idx].title);
    } else {
        SetText(hSectionTitle_, L"");
    }
    loading_ = false;
    RefreshItems();
}

void SettingsWindow::RefreshItems() {
    loading_ = true;
    SendMessageW(hItemList_, LB_RESETCONTENT, 0, 0);
    int s = CurrentSection();
    if (s >= 0) {
        for (const MenuItem& it : draft_.sections[s].items) {
            std::wstring text = MakeItemText(it);
            SendMessageW(hItemList_, LB_ADDSTRING, 0, (LPARAM)text.c_str());
        }
    }
    if (itemIdx_ >= 0) {
        SendMessageW(hItemList_, LB_SETCURSEL, itemIdx_, 0);
    }
    loading_ = false;
    LoadItemToForm();
}

void SettingsWindow::LoadItemToForm() {
    loading_ = true;
    int s = CurrentSection();
    int i = CurrentItem();
    bool has = (s >= 0 && i >= 0);
    if (has) {
        const MenuItem& it = draft_.sections[s].items[i];
        SetText(hName_, it.name);
        SetText(hPath_, it.path);
        SetText(hArgs_, it.args);
        SetText(hCwd_, it.cwd);
        SetText(hIcon_, it.icon);
        SendMessageW(hType_, CB_SETCURSEL, it.type, 0);
        CheckDlgButton(hwnd_, kIdAdmin, it.admin ? BST_CHECKED : BST_UNCHECKED);
    } else {
        SetText(hName_, L"");
        SetText(hPath_, L"");
        SetText(hArgs_, L"");
        SetText(hCwd_, L"");
        SetText(hIcon_, L"");
        SendMessageW(hType_, CB_SETCURSEL, 0, 0);
        CheckDlgButton(hwnd_, kIdAdmin, BST_UNCHECKED);
    }
    EnableWindow(hName_, has);
    EnableWindow(hPath_, has);
    EnableWindow(hArgs_, has);
    EnableWindow(hCwd_, has);
    EnableWindow(hIcon_, has);
    EnableWindow(hType_, has);
    EnableWindow(hAdmin_, has);
    EnableWindow(GetDlgItem(hwnd_, kIdPathBrowse), has);
    EnableWindow(GetDlgItem(hwnd_, kIdCwdBrowse), has);
    EnableWindow(GetDlgItem(hwnd_, kIdIconBrowse), has);
    loading_ = false;
}

void SettingsWindow::CommitForm() {
    if (loading_) return;
    int s = CurrentSection();
    int i = CurrentItem();
    if (s < 0 || i < 0) return;
    MenuItem& it = draft_.sections[s].items[i];
    it.name = Trim(GetText(hName_));
    it.path = Trim(GetText(hPath_));
    it.args = GetText(hArgs_);
    it.cwd = Trim(GetText(hCwd_));
    it.icon = Trim(GetText(hIcon_));
    int t = (int)SendMessageW(hType_, CB_GETCURSEL, 0, 0);
    it.type = (t >= 0 && t <= 2) ? t : 0;
    it.admin = IsDlgButtonChecked(hwnd_, kIdAdmin) == BST_CHECKED;
    if (it.name.empty()) it.name = PathRemoveExt(PathFileName(it.path));
}

void SettingsWindow::UpdateItemListText() {
    int i = CurrentItem();
    int s = CurrentSection();
    if (s < 0 || i < 0) return;
    std::wstring text = MakeItemText(draft_.sections[s].items[i]);
    SendMessageW(hItemList_, LB_DELETESTRING, (WPARAM)i, 0);
    SendMessageW(hItemList_, LB_INSERTSTRING, (WPARAM)i, (LPARAM)text.c_str());
    SendMessageW(hItemList_, LB_SETCURSEL, (WPARAM)i, 0);
}

void SettingsWindow::BrowseFile(HWND target, const wchar_t* filter) {
    wchar_t buf[MAX_PATH * 2]{};
    GetWindowTextW(target, buf, MAX_PATH * 2);

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH * 2;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) {
        SetText(target, buf);
        SendMessageW(hwnd_, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(target), EN_CHANGE),
                     (LPARAM)target);
    }
}

void SettingsWindow::BrowseFolder(HWND target) {
    BROWSEINFOW bi{};
    bi.hwndOwner = hwnd_;
    bi.lpszTitle = L"选择工作目录";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return;
    wchar_t path[MAX_PATH]{};
    if (SHGetPathFromIDListW(pidl, path)) {
        SetText(target, path);
        SendMessageW(hwnd_, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(target), EN_CHANGE),
                     (LPARAM)target);
    }
    CoTaskMemFree(pidl);
}

void SettingsWindow::CaptureControlsToDraft() {
    CommitForm();

    int s = CurrentSection();
    if (s >= 0) draft_.sections[s].title = Trim(GetText(hSectionTitle_));
    draft_.hotkey = Trim(GetText(hHotkey_));

    int ti = (int)SendMessageW(hTheme_, CB_GETCURSEL, 0, 0);
    auto presets = ThemePresets();
    if (ti >= 0 && ti < (int)presets.size()) draft_.theme = presets[ti].id;

    int posSel = (int)SendMessageW(hStartPos_, CB_GETCURSEL, 0, 0);
    draft_.startPosition = posSel == 1 ? L"cursor"
                           : posSel == 2 ? L"right"
                                         : (posSel == 3 ? L"custom" : L"center");
    draft_.width = _wtoi(GetText(hWinW_).c_str());
    draft_.height = _wtoi(GetText(hWinH_).c_str());
    draft_.autoStart = IsDlgButtonChecked(hwnd_, kIdAutoStart) == BST_CHECKED;
}

bool SettingsWindow::Save() {
    CaptureControlsToDraft();

    // 标题为空时使用可读的默认名称
    int s = CurrentSection();
    if (s >= 0 && draft_.sections[s].title.empty()) draft_.sections[s].title = L"未命名分栏";
    UINT mods = 0, vk = 0;
    if (!ParseHotkey(draft_.hotkey, &mods, &vk)) {
        MessageBoxW(hwnd_, L"热键格式无效。示例：Ctrl+Alt+Space、Ctrl+Shift+F1。\n必须包含至少一个修饰键。",
                    L"WinMenu", MB_ICONWARNING | MB_OK);
        SetFocus(hHotkey_);
        return false;
    }
    draft_.hotkey = FormatHotkey(mods, vk);

    int w = draft_.width;
    int h = draft_.height;
    if (w < 420) w = 420;
    if (w > 1600) w = 1600;
    if (h != 0) {
        if (h < 240) h = 240;
        if (h > 1400) h = 1400;
    }
    draft_.width = w;
    draft_.height = h;

    std::wstring exePath = GetModulePath();
    bool autoStartChanged = draft_.autoStart != cfg_->autoStart;
    if (autoStartChanged && (exePath.empty() || !SetAutoStart(draft_.autoStart, exePath))) {
        MessageBoxW(hwnd_, L"更新开机启动注册项失败，配置未保存。", L"WinMenu",
                    MB_ICONERROR | MB_OK);
        return false;
    }

    std::wstring path = GetConfigPath();
    if (!SaveConfig(path, draft_)) {
        if (autoStartChanged) SetAutoStart(cfg_->autoStart, exePath);  // 回滚注册项
        MessageBoxW(hwnd_, L"写入配置文件失败，请检查目录权限。", L"WinMenu", MB_ICONERROR | MB_OK);
        return false;
    }
    *cfg_ = draft_;
    theme_ = MakeTheme(draft_.theme);
    ApplyThemeColors();
    SetWindowTextW(hwnd_, L"WinMenu 设置 — 已保存并应用");
    if (onApply_) onApply_();
    return true;
}

void SettingsWindow::RequestClose() {
    if (!hwnd_) return;
    CaptureControlsToDraft();
    if (!ConfigEquals(draft_, *cfg_)) {
        int r = MessageBoxW(hwnd_,
                            L"设置已修改，是否保存？\n\n"
                            L"是：保存并应用\n否：放弃本次修改\n取消：返回继续编辑",
                            L"WinMenu 设置", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (r == IDCANCEL) return;
        if (r == IDYES && !Save()) return;
    }
    Hide();
}

bool SettingsWindow::ConfirmClose() {
    if (!IsVisible()) return true;
    RequestClose();
    return !IsVisible();
}

LRESULT CALLBACK SettingsWindow::WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        auto* self = reinterpret_cast<SettingsWindow*>(cs->lpCreateParams);
        if (!self) return FALSE;
        self->hwnd_ = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
        return DefWindowProcW(h, msg, wp, lp);
    }
    auto* self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!self) return DefWindowProcW(h, msg, wp, lp);
    return self->HandleMessage(msg, wp, lp);
}

LRESULT SettingsWindow::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND: {
            RECT rc;
            GetClientRect(hwnd_, &rc);
            FillRect((HDC)wp, &rc, brushBg_);
            return 1;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd_, &ps);
            RECT rc;
            GetClientRect(hwnd_, &rc);
            FillRect(dc, &rc, brushBg_);

            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, ColorRefFromD2D(theme_.textDim));
            SelectObject(dc, fontSmall_);
            auto S = [&](float v) { return (int)(v * dpi_ / 96.0f * layoutScale_); };
            auto drawLabel = [&](const wchar_t* text, int x, int y) {
                RECT r{x, y, x + S(120), y + S(20)};
                DrawTextW(dc, text, -1, &r, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            };
            drawLabel(L"热键", S(16), S(19));
            drawLabel(L"主题", S(222), S(19));
            drawLabel(L"分栏名称", S(16), S(56));
            drawLabel(L"菜单项", S(282), S(56));
            drawLabel(L"显示名称", S(282), S(340));
            drawLabel(L"类型", S(282), S(376));
            drawLabel(L"目标路径", S(282), S(412));
            drawLabel(L"启动参数", S(282), S(448));
            drawLabel(L"工作目录", S(282), S(484));
            drawLabel(L"图标", S(282), S(520));
            drawLabel(L"面板位置", S(282), S(556));
            drawLabel(L"宽度", S(516), S(556));
            drawLabel(L"高度", S(640), S(556));

            // 分组分隔线
            HPEN pen = CreatePen(PS_SOLID, 1, ColorRefFromD2D(theme_.border));
            HGDIOBJ old = SelectObject(dc, pen);
            MoveToEx(dc, S(16), S(46), nullptr);
            LineTo(dc, S(884), S(46));
            SelectObject(dc, old);
            DeleteObject(pen);

            EndPaint(hwnd_, &ps);
            return 0;
        }

        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)wp;
            HWND ctl = (HWND)lp;
            bool isField = ctl && (ctl == hName_ || ctl == hPath_ || ctl == hArgs_ || ctl == hCwd_ ||
                                   ctl == hIcon_);
            if (isField) {
                // 禁用的 EDIT 会走 STATIC 着色，这里保持输入框外观
                SetTextColor(dc, ColorRefFromD2D(theme_.textDim));
                SetBkColor(dc, ColorRefFromD2D(theme_.surface));
                return (LRESULT)brushSurface_;
            }
            SetTextColor(dc, ColorRefFromD2D(theme_.textDim));
            SetBkColor(dc, ColorRefFromD2D(theme_.bg));
            return (LRESULT)brushBg_;
        }

        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)wp;
            SetTextColor(dc, ColorRefFromD2D(theme_.text));
            SetBkColor(dc, ColorRefFromD2D(theme_.surface));
            return (LRESULT)brushSurface_;
        }

        case WM_CTLCOLORLISTBOX: {
            HDC dc = (HDC)wp;
            SetTextColor(dc, ColorRefFromD2D(theme_.text));
            SetBkColor(dc, ColorRefFromD2D(theme_.surface));
            return (LRESULT)brushSurface_;
        }

        case WM_CTLCOLORBTN: {
            HDC dc = (HDC)wp;
            SetTextColor(dc, ColorRefFromD2D(theme_.text));
            SetBkColor(dc, ColorRefFromD2D(theme_.bg));
            return (LRESULT)brushBg_;
        }

        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (dis->CtlType != ODT_BUTTON) break;
            bool primary = (dis->CtlID == kIdSave);
            bool pressed = (dis->itemState & ODS_SELECTED) != 0;
            bool disabled = (dis->itemState & ODS_DISABLED) != 0;

            HDC dc = dis->hDC;
            RECT rc = dis->rcItem;

            float anim = 0.0f;
            for (const auto& b : btnAnim_) {
                if (b.hwnd == dis->hwndItem) anim = b.t;
            }

            COLORREF accent = ColorRefFromD2D(theme_.accent);
            COLORREF surface = ColorRefFromD2D(theme_.surface);
            COLORREF bg = primary ? accent : surface;
            COLORREF hoverBg = primary ? ShadeColor(accent, 1.18f) : ColorRefFromD2D(theme_.surfaceHover);
            bg = BlendColor(bg, hoverBg, anim);
            COLORREF fg = primary ? RGB(255, 255, 255) : ColorRefFromD2D(theme_.text);
            if (disabled) {
                bg = ColorRefFromD2D(theme_.bg);
                fg = ColorRefFromD2D(theme_.textDim);
            } else if (pressed) {
                bg = ShadeColor(bg, 0.86f);
            }

            HBRUSH b = CreateSolidBrush(bg);
            COLORREF borderCol = primary ? ShadeColor(accent, 1.0f + anim * 0.12f)
                                         : BlendColor(ColorRefFromD2D(theme_.border),
                                                      ColorRefFromD2D(theme_.accent), anim * 0.55f);
            HPEN pen = CreatePen(PS_SOLID, 1, borderCol);
            HGDIOBJ ob = SelectObject(dc, b);
            HGDIOBJ op = SelectObject(dc, pen);
            RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, 8, 8);
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(b);
            DeleteObject(pen);

            wchar_t text[128]{};
            GetWindowTextW(dis->hwndItem, text, 128);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, fg);
            HGDIOBJ of = SelectObject(dc, font_);
            DrawTextW(dc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, of);
            return TRUE;
        }

        case WM_COMMAND: {
            int id = LOWORD(wp);
            int code = HIWORD(wp);
            switch (id) {
                case kIdSectionList:
                    if (code == LBN_SELCHANGE) {
                        CommitForm();
                        int sel = (int)SendMessageW(hSectionList_, LB_GETCURSEL, 0, 0);
                        if (sel >= 0) {
                            sectionIdx_ = sel;
                            itemIdx_ = draft_.sections[sel].items.empty() ? -1 : 0;
                            loading_ = true;
                            SetText(hSectionTitle_, draft_.sections[sel].title);
                            loading_ = false;
                            RefreshItems();
                        }
                    }
                    return 0;

                case kIdSectionTitle:
                    if (code == EN_CHANGE && !loading_) {
                        int s = CurrentSection();
                        if (s >= 0) {
                            std::wstring t = GetText(hSectionTitle_);
                            draft_.sections[s].title = t;
                            SendMessageW(hSectionList_, LB_DELETESTRING, (WPARAM)s, 0);
                            SendMessageW(hSectionList_, LB_INSERTSTRING, (WPARAM)s,
                                         (LPARAM)t.c_str());
                            SendMessageW(hSectionList_, LB_SETCURSEL, (WPARAM)s, 0);
                        }
                    }
                    return 0;

                case kIdSectionAdd: {
                    CommitForm();
                    Section sec;
                    sec.title = L"新分栏";
                    draft_.sections.push_back(sec);
                    sectionIdx_ = (int)draft_.sections.size() - 1;
                    itemIdx_ = -1;
                    RefreshSections();
                    SetFocus(hSectionTitle_);
                    SendMessageW(hSectionTitle_, EM_SETSEL, 0, -1);
                    return 0;
                }

                case kIdSectionDel: {
                    int s = CurrentSection();
                    if (s < 0) return 0;
                    if (MessageBoxW(hwnd_, L"确定删除该分栏及其全部菜单项？", L"WinMenu",
                                    MB_ICONQUESTION | MB_YESNO) != IDYES) {
                        return 0;
                    }
                    draft_.sections.erase(draft_.sections.begin() + s);
                    sectionIdx_ = std::max(0, s - 1);
                    itemIdx_ = -1;
                    RefreshSections();
                    return 0;
                }

                case kIdSectionUp:
                case kIdSectionDown: {
                    int s = CurrentSection();
                    int t = (id == kIdSectionUp) ? s - 1 : s + 1;
                    if (s < 0 || t < 0 || t >= (int)draft_.sections.size()) return 0;
                    CommitForm();
                    std::swap(draft_.sections[s], draft_.sections[t]);
                    sectionIdx_ = t;
                    RefreshSections();
                    return 0;
                }

                case kIdItemList:
                    if (code == LBN_SELCHANGE) {
                        CommitForm();
                        int sel = (int)SendMessageW(hItemList_, LB_GETCURSEL, 0, 0);
                        itemIdx_ = sel;
                        LoadItemToForm();
                    }
                    return 0;

                case kIdItemAdd: {
                    int s = CurrentSection();
                    if (s < 0) {
                        Section sec;
                        sec.title = L"常用";
                        draft_.sections.push_back(sec);
                        sectionIdx_ = 0;
                        s = 0;
                    }
                    CommitForm();
                    MenuItem it;
                    it.name = L"新菜单项";
                    draft_.sections[s].items.push_back(it);
                    itemIdx_ = (int)draft_.sections[s].items.size() - 1;
                    RefreshItems();
                    SetFocus(hName_);
                    SendMessageW(hName_, EM_SETSEL, 0, -1);
                    return 0;
                }

                case kIdItemDel: {
                    int s = CurrentSection();
                    int i = CurrentItem();
                    if (s < 0 || i < 0) return 0;
                    draft_.sections[s].items.erase(draft_.sections[s].items.begin() + i);
                    itemIdx_ = std::min(i, (int)draft_.sections[s].items.size() - 1);
                    RefreshItems();
                    return 0;
                }

                case kIdItemUp:
                case kIdItemDown: {
                    int s = CurrentSection();
                    int i = CurrentItem();
                    int t = (id == kIdItemUp) ? i - 1 : i + 1;
                    if (s < 0 || i < 0 || t < 0 || t >= (int)draft_.sections[s].items.size()) return 0;
                    CommitForm();
                    std::swap(draft_.sections[s].items[i], draft_.sections[s].items[t]);
                    itemIdx_ = t;
                    RefreshItems();
                    return 0;
                }

                case kIdName:
                case kIdPath:
                case kIdArgs:
                case kIdCwd:
                case kIdIcon:
                    if (code == EN_CHANGE && !loading_) {
                        CommitForm();
                        if (id == kIdName) UpdateItemListText();
                    }
                    return 0;

                case kIdType:
                    if (code == CBN_SELCHANGE && !loading_) CommitForm();
                    return 0;

                case kIdAdmin:
                    if (code == BN_CLICKED && !loading_) CommitForm();
                    return 0;

                case kIdPathBrowse:
                    BrowseFile(hPath_, L"所有文件\0*.*\0可执行文件\0*.exe;*.bat;*.cmd;*.lnk\0\0");
                    return 0;
                case kIdCwdBrowse:
                    BrowseFolder(hCwd_);
                    return 0;
                case kIdIconBrowse:
                    BrowseFile(hIcon_,
                               L"图标与图片\0*.ico;*.png;*.bmp;*.jpg\0程序\0*.exe;*.dll\0所有文件\0*.*\0\0");
                    return 0;

                case kIdSave:
                    Save();
                    return 0;
                case kIdClose:
                    RequestClose();
                    return 0;
                case kIdOpenConfig: {
                    std::wstring path = GetConfigPath();
                    if (!FileExists(path)) SaveConfig(path, *cfg_);
                    ShellExecuteW(hwnd_, L"open", L"notepad.exe", path.c_str(), nullptr, SW_SHOWNORMAL);
                    return 0;
                }

                case kIdTheme:
                    if (code == CBN_SELCHANGE && !loading_) {
                        int ti = (int)SendMessageW(hTheme_, CB_GETCURSEL, 0, 0);
                        auto presets = ThemePresets();
                        if (ti >= 0 && ti < (int)presets.size()) {
                            draft_.theme = presets[ti].id;
                            theme_ = MakeTheme(draft_.theme);
                            ApplyThemeColors();
                        }
                    }
                    return 0;

                default:
                    break;
            }
            break;
        }

        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
            mmi->ptMinTrackSize.x = (LONG)DipToPx(600.0f, dpi_);
            mmi->ptMinTrackSize.y = (LONG)DipToPx(420.0f, dpi_);
            return 0;
        }

        case WM_SIZE:
            Layout();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;

        case WM_DPICHANGED: {
            dpi_ = HIWORD(wp);
            RECT* r = reinterpret_cast<RECT*>(lp);
            SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            if (font_) DeleteObject(font_);
            if (fontSmall_) DeleteObject(fontSmall_);
            font_ = CreateUiFont(L"Microsoft YaHei UI", (int)(13.0f * dpi_ / 96.0f), false);
            fontSmall_ = CreateUiFont(L"Microsoft YaHei UI", (int)(11.5f * dpi_ / 96.0f), false);
            ApplyFonts();
            ApplyThemeColors();
            Layout();
            InvalidateRect(hwnd_, nullptr, TRUE);
            return 0;
        }

        case WM_TIMER:
            if (wp == kBtnTimer) {
                bool active = false;
                for (auto& b : btnAnim_) {
                    float target = b.hover ? 1.0f : 0.0f;
                    if (b.t != target) {
                        const float step = 0.18f;
                        b.t = (b.t < target) ? std::min(target, b.t + step)
                                             : std::max(target, b.t - step);
                        InvalidateRect(b.hwnd, nullptr, FALSE);
                        active = true;
                    }
                }
                if (!active) {
                    KillTimer(hwnd_, kBtnTimer);
                    animTimer_ = 0;
                }
                return 0;
            }
            break;

        case WM_CLOSE:
            RequestClose();
            return 0;

        case WM_DESTROY:
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}
