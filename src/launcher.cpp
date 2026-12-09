#include "launcher.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>

#include "shell.h"
#include "util.h"

namespace {

const wchar_t kClassName[] = L"WinMenuLauncher";
const int kEditId = 1001;
const int kAnimTimer = 1;
const int kToastTimer = 2;
const int kRenameId = 1002;
const UINT WM_EDIT_NAVKEY = WM_APP + 21;

// 布局常量（DIP）
const float kPad = 12.0f;
const float kSearchH = 46.0f;
const float kGap = 10.0f;
const float kSidebarW = 172.0f;
const float kRowH = 46.0f;
const float kRowGap = 2.0f;
const float kFooterH = 28.0f;
const float kSidebarItemH = 34.0f;
const float kSidebarItemGap = 2.0f;
const float kMaxListH = 392.0f;
const float kMinListH = 88.0f;
const float kRadius = 12.0f;
const float kIconSize = 26.0f;

D2D1_COLOR_F Alpha(const D2D1_COLOR_F& c, float a) {
    D2D1_COLOR_F r = c;
    r.a = a;
    return r;
}

float Clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

std::wstring HostOf(const std::wstring& url) {
    size_t p = url.find(L"://");
    std::wstring rest = (p == std::wstring::npos) ? url : url.substr(p + 3);
    size_t slash = rest.find_first_of(L"/?#");
    return slash == std::wstring::npos ? rest : rest.substr(0, slash);
}

Launcher* SelfOf(HWND h) {
    return reinterpret_cast<Launcher*>(GetWindowLongPtrW(h, GWLP_USERDATA));
}

}  // namespace

Launcher::~Launcher() { Destroy(); }

bool Launcher::Create(HINSTANCE inst, AppConfig* cfg) {
    inst_ = inst;
    cfg_ = cfg;
    theme_ = MakeTheme(cfg->theme);
    ApplyThemeOverrides(&theme_, cfg->themeBg, cfg->themeSurface, cfg->themeAccent, cfg->themeText);
    theme_.fontSize = cfg->fontSize;

    HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HRESULT hrD2D = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_.GetAddressOf());
    HRESULT hrDW = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf()));
    HRESULT hrWIC = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                     IID_PPV_ARGS(&wic_));
    Logf(L"init Co=%08lX D2D=%08lX DWrite=%08lX WIC=%08lX", hrCo, hrD2D, hrDW, hrWIC);
    if (FAILED(hrD2D) || FAILED(hrDW)) return false;
    icons_.SetWicFactory(wic_.Get());
    CreateTextFormats();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED, kClassName, L"WinMenu",
                            WS_POPUP, 0, 0, 600, 400, nullptr, nullptr, inst, this);
    if (!hwnd_) {
        Logf(L"CreateWindowExW failed, err=%lu", GetLastError());
        return false;
    }
    Logf(L"window created hwnd=%p dpi=%u", (void*)hwnd_, GetDpiForWindow(hwnd_));

    SetLayeredWindowAttributes(hwnd_, 0, 0, LWA_ALPHA);

    // 接收从资源管理器拖入的文件
    DragAcceptFiles(hwnd_, TRUE);
    {
        wchar_t exe[MAX_PATH * 2]{};
        GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
        exePath_ = exe;
    }

    // Win11：请求系统圆角；旧系统退化为圆角窗口区域
    DWORD corner = 2;  // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd_, 33, &corner, sizeof(corner));

    dpi_ = GetDpiForWindow(hwnd_);

    hEdit_ = CreateWindowExW(
        0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_LEFT | ES_AUTOHSCROLL | ES_NOHIDESEL, 0, 0, 100,
        24, hwnd_, (HMENU)(INT_PTR)kEditId, inst, nullptr);
    SendMessageW(hEdit_, EM_SETCUEBANNER, TRUE, (LPARAM)L"搜索菜单项…");
    SendMessageW(hEdit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(0, 0));
    SetWindowSubclass(hEdit_, EditProc, 1, (DWORD_PTR)this);
    editFont_ = CreateUiFont(theme_.fontFamily, (int)(theme_.fontSize * 1.05f * dpi_ / 96.0f), false);
    SendMessageW(hEdit_, WM_SETFONT, (WPARAM)editFont_, TRUE);

    // 分栏标题内联编辑框（默认隐藏，右键菜单重命名时临时显示）
    hRename_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_LEFT | ES_AUTOHSCROLL, 0, 0, 10, 24,
                               hwnd_, (HMENU)(INT_PTR)kRenameId, inst, nullptr);
    SendMessageW(hRename_, WM_SETFONT, (WPARAM)editFont_, TRUE);
    SetWindowSubclass(hRename_, RenameProc, 2, (DWORD_PTR)this);

    editBrush_ = CreateSolidBrushFromColor(ColorRefFromD2D(theme_.surface));
    return true;
}

void Launcher::Destroy() {
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (editFont_) { DeleteObject(editFont_); editFont_ = nullptr; }
    if (editBrush_) { DeleteObject(editBrush_); editBrush_ = nullptr; }
    icons_.Clear();
    textLayouts_.Clear();
    fmtItem_.Reset();
    fmtItemBold_.Reset();
    fmtSection_.Reset();
    fmtHint_.Reset();
    fmtFooter_.Reset();
    fmtGlyph_.Reset();
    fmtIcon_.Reset();
    ellipsis_.Reset();
    rt_.Reset();
    brush_.Reset();
    grad_.Reset();
    resRt_ = nullptr;
    d2d_.Reset();
    dwrite_.Reset();
    wic_.Reset();
}

void Launcher::ApplyConfig() {
    theme_ = MakeTheme(cfg_->theme);
    ApplyThemeOverrides(&theme_, cfg_->themeBg, cfg_->themeSurface, cfg_->themeAccent, cfg_->themeText);
    theme_.fontSize = cfg_->fontSize;
    themeDirty_ = true;
    CreateTextFormats();
    if (editFont_) DeleteObject(editFont_);
    editFont_ = CreateUiFont(theme_.fontFamily, (int)(theme_.fontSize * 1.05f * dpi_ / 96.0f), false);
    SendMessageW(hEdit_, WM_SETFONT, (WPARAM)editFont_, TRUE);
    if (hRename_) SendMessageW(hRename_, WM_SETFONT, (WPARAM)editFont_, TRUE);
    if (editBrush_) DeleteObject(editBrush_);
    editBrush_ = CreateSolidBrushFromColor(ColorRefFromD2D(theme_.surface));
    if (hwnd_) {
        BuildRows();
        ResizeToContent();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void Launcher::CreateTextFormats() {
    textLayouts_.Clear();
    auto make = [&](float size, DWRITE_FONT_WEIGHT weight) {
        Microsoft::WRL::ComPtr<IDWriteTextFormat> f;
        const wchar_t* families[] = {theme_.fontFamily.c_str(), L"Microsoft YaHei UI", L"Segoe UI"};
        for (const wchar_t* fam : families) {
            if (!fam || !*fam) continue;
            if (SUCCEEDED(dwrite_->CreateTextFormat(fam, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                                    DWRITE_FONT_STRETCH_NORMAL, size, L"zh-cn", &f))) {
                break;
            }
        }
        if (f) {
            f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            f->SetTrimming(&trim, nullptr);
        }
        return f;
    };

    float base = theme_.fontSize;
    fmtItem_ = make(base, DWRITE_FONT_WEIGHT_NORMAL);
    fmtItemBold_ = make(base, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    fmtSection_ = make(base - 1.0f, DWRITE_FONT_WEIGHT_NORMAL);
    fmtHint_ = make(base - 2.5f, DWRITE_FONT_WEIGHT_NORMAL);
    fmtFooter_ = make(base - 2.5f, DWRITE_FONT_WEIGHT_NORMAL);
    fmtGlyph_ = make(base - 2.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);

    ellipsis_.Reset();
    if (fmtItem_ && dwrite_) dwrite_->CreateEllipsisTrimmingSign(fmtItem_.Get(), &ellipsis_);

    // 图标字体（Segoe MDL2 Assets）用于齿轮等界面符号
    Microsoft::WRL::ComPtr<IDWriteTextFormat> iconFmt;
    if (SUCCEEDED(dwrite_->CreateTextFormat(L"Segoe MDL2 Assets", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                            base + 2.0f, L"", &iconFmt))) {
        iconFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        iconFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        iconFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    fmtIcon_ = iconFmt;
}

void Launcher::EnsureResources(ID2D1RenderTarget* rt) {
    if (!rt) return;
    if (resRt_ != rt) {
        brush_.Reset();
        grad_.Reset();
        icons_.Clear();  // 位图与具体渲染设备绑定
        resRt_ = rt;
    }
    if (themeDirty_) {
        brush_.Reset();
        grad_.Reset();
        themeDirty_ = false;
    }
    if (!brush_) rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush_);
    if (!grad_) {
        D2D1_GRADIENT_STOP stops[2];
        stops[0].position = 0.0f;
        stops[0].color = theme_.bgAlt;
        stops[1].position = 1.0f;
        stops[1].color = Alpha(theme_.bgAlt, 0.0f);
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> coll;
        if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 2, D2D1_GAMMA_2_2,
                                                       D2D1_EXTEND_MODE_CLAMP, &coll))) {
            rt->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 400)),
                coll.Get(), &grad_);
        }
    }
}

void Launcher::BuildRows() {
    rows_.clear();
    if (!cfg_) return;
    if (query_.empty()) {
        if (cfg_->sections.empty()) { curSection_ = 0; return; }
        curSection_ = std::max(0, std::min(curSection_, (int)cfg_->sections.size() - 1));
        const Section& s = cfg_->sections[curSection_];
        for (int i = 0; i < (int)s.items.size(); ++i) rows_.push_back(Row{curSection_, i, {}});
    } else {
        for (int si = 0; si < (int)cfg_->sections.size(); ++si) {
            const Section& s = cfg_->sections[si];
            for (int ii = 0; ii < (int)s.items.size(); ++ii) {
                const MenuItem& it = s.items[ii];
                if (ContainsNoCase(it.name, query_) || ContainsNoCase(it.path, query_) ||
                    ContainsNoCase(it.args, query_)) {
                    rows_.push_back(Row{si, ii, {}});
                }
            }
        }
    }
    if (rows_.empty()) {
        sel_ = 0;
    } else {
        sel_ = std::max(0, std::min(sel_, (int)rows_.size() - 1));
    }
}

void Launcher::ComputeMetrics(float w, float h) {
    m_.w = w;
    m_.h = h;
    m_.search = D2D1::RectF(kPad, kPad, w - kPad, kPad + kSearchH);
    {
        const float gearSize = 24.0f;
        float gearRight = m_.search.right - 10.0f;
        float cy = (m_.search.top + m_.search.bottom) / 2.0f;
        m_.gear = D2D1::RectF(gearRight - gearSize, cy - gearSize / 2.0f, gearRight,
                              cy + gearSize / 2.0f);
        // 窗口较窄时隐藏热键提示，避免挤压搜索框
        m_.hotkeyW = 0.0f;
        if (cfg_ && !cfg_->hotkey.empty() && w >= 560.0f && fmtHint_) {
            float measured = MeasureTextWidth(cfg_->hotkey, fmtHint_.Get()) + 14.0f;
            m_.hotkeyW = Clampf(measured, 60.0f, 180.0f);
        }
    }
    float bodyTop = kPad + kSearchH + kGap;
    float bodyBottom = h - kPad - kFooterH - kGap;

    // 侧栏宽度：来自配置，并保证条目区至少 260 DIP
    float sideW = (float)(cfg_ ? cfg_->sidebarWidth : (int)kSidebarW);
    sideW = Clampf(sideW, 120.0f, 360.0f);
    const float listMin = 260.0f;
    float maxSide = w - kPad * 2 - kGap - listMin;
    if (maxSide < 120.0f) maxSide = 120.0f;
    if (sideW > maxSide) sideW = maxSide;

    m_.sidebar = D2D1::RectF(kPad, bodyTop, kPad + sideW, bodyBottom);
    m_.splitter = D2D1::RectF(kPad + sideW - 3.0f, bodyTop, kPad + sideW + kGap + 3.0f, bodyBottom);
    m_.list = D2D1::RectF(kPad + sideW + kGap, bodyTop, w - kPad, bodyBottom);
    m_.footer = D2D1::RectF(kPad, h - kPad - kFooterH, w - kPad, h - kPad);
    m_.rowH = kRowH + kRowGap;
    m_.viewH = bodyBottom - bodyTop;
    m_.contentH = rows_.size() * m_.rowH;
    m_.visibleRows = m_.rowH > 0 ? (int)(m_.viewH / m_.rowH) : 0;

    for (int i = 0; i < (int)rows_.size(); ++i) {
        float top = m_.list.top + i * m_.rowH;
        rows_[i].rect = D2D1::RectF(m_.list.left, top, m_.list.right, top + kRowH);
    }
}

float Launcher::AutoHeightDip() const {
    int sectionCount = cfg_ ? (int)cfg_->sections.size() : 0;
    float contentRowsH = rows_.size() * (kRowH + kRowGap);
    float sidebarH = sectionCount * (kSidebarItemH + kSidebarItemGap);
    float bodyH = std::max(contentRowsH, sidebarH);
    bodyH = Clampf(bodyH, kMinListH, kMaxListH);
    return kPad + kSearchH + kGap + bodyH + kGap + kFooterH + kPad;
}

void Launcher::ResizeToContent() {
    if (!hwnd_) return;
    float wDip = (float)std::max(420, std::min(1600, cfg_ ? cfg_->width : 660));
    float hDip = (cfg_ && cfg_->height > 0) ? (float)std::max(240, std::min(1400, cfg_->height))
                                            : AutoHeightDip();

    if (!visible_) {
        // 未显示时仅记录尺寸，等 ShowMenu 定位
        ComputeMetrics(wDip, hDip);
        return;
    }

    int wPx = (int)DipToPx(wDip, dpi_);
    int hPx = (int)DipToPx(hDip, dpi_);
    SetWindowPos(hwnd_, HWND_TOPMOST, anchorX_ - wPx / 2, anchorY_, wPx, hPx, SWP_NOACTIVATE);
    SyncMetricsFromWindow();
}

void Launcher::SyncMetricsFromWindow() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    ComputeMetrics(rc.right * 96.0f / dpi_, rc.bottom * 96.0f / dpi_);
    PositionChildControls();

    // 内容超出可视区域时限制滚动范围
    float maxScroll = std::max(0.0f, m_.contentH - m_.viewH);
    if (scroll_ > maxScroll) scroll_ = maxScroll;
    if (scroll_ < 0) scroll_ = 0;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::PositionChildControls() {
    if (!hwnd_) return;

    // 搜索框：左侧留出程序图标，右侧留出热键提示与设置按钮
    float editLeft = m_.search.left + 46.0f;
    float editRight = m_.gear.left - 12.0f - (m_.hotkeyW > 0 ? m_.hotkeyW + 8.0f : 0.0f);
    if (editRight < editLeft + 80.0f) editRight = m_.gear.left - 12.0f;
    float editTop = (m_.search.top + m_.search.bottom) / 2.0f - 11.0f;
    if (hEdit_) {
        SetWindowPos(hEdit_, nullptr, (int)DipToPx(editLeft, dpi_), (int)DipToPx(editTop, dpi_),
                     (int)DipToPx(editRight - editLeft, dpi_), (int)DipToPx(22.0f, dpi_),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }

    // 内联重命名框：覆盖当前分栏标题所在行
    if (hRename_ && renameSection_ >= 0) {
        float y = m_.sidebar.top + renameSection_ * (kSidebarItemH + kSidebarItemGap);
        SetWindowPos(hRename_, nullptr, (int)DipToPx(m_.sidebar.left + 8.0f, dpi_),
                     (int)DipToPx(y + 3.0f, dpi_), (int)DipToPx(m_.sidebar.right - m_.sidebar.left - 16.0f, dpi_),
                     (int)DipToPx(kSidebarItemH - 6.0f, dpi_), SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void Launcher::PersistWindowGeometry() {
    if (!cfg_ || !hwnd_) return;
    RECT rc{};
    GetWindowRect(hwnd_, &rc);
    int wPx = rc.right - rc.left;
    int hPx = rc.bottom - rc.top;
    float widthDip = wPx * 96.0f / dpi_;
    float heightDip = hPx * 96.0f / dpi_;
    float expectedHeightDip = cfg_->height > 0 ? (float)cfg_->height : AutoHeightDip();
    bool sizeChanged = std::fabs(widthDip - (float)cfg_->width) > 1.0f ||
                       std::fabs(heightDip - expectedHeightDip) > 1.0f;
    if (interactiveResize_ || sizeChanged) {
        cfg_->width = (int)(widthDip + 0.5f);
        cfg_->height = (int)(heightDip + 0.5f);
    }
    anchorX_ = rc.left + wPx / 2;
    anchorY_ = rc.top;
    if (interactiveMove_) {
        cfg_->startPosition = L"custom";
        cfg_->startX = (int)(rc.left * 96.0f / dpi_);
        cfg_->startY = (int)(rc.top * 96.0f / dpi_);
    }
    interactiveMove_ = false;
    interactiveResize_ = false;
    SaveConfig(GetConfigPath(), *cfg_);
}

void Launcher::ShowMenu() {
    if (!hwnd_) return;
    if (visible_) return;

    CommitSectionRename(false);
    query_.clear();
    SetWindowTextW(hEdit_, L"");
    sel_ = 0;
    hoverRow_ = -1;
    hoverSection_ = -1;
    scroll_ = 0.0f;
    BuildRows();

    // 定位：以光标所在显示器的工作区为基准
    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    int workW = mi.rcWork.right - mi.rcWork.left;
    int workH = mi.rcWork.bottom - mi.rcWork.top;

    float wDip = (float)std::max(420, std::min(1600, cfg_ ? cfg_->width : 660));
    float hDip = (cfg_ && cfg_->height > 0) ? (float)std::max(240, std::min(1400, cfg_->height))
                                            : AutoHeightDip();
    int wPx = (int)DipToPx(wDip, dpi_);
    int hPx = (int)DipToPx(hDip, dpi_);

    if (cfg_ && cfg_->startPosition == L"custom") {
        anchorX_ = (int)DipToPx((float)cfg_->startX, dpi_) + wPx / 2;
        anchorY_ = (int)DipToPx((float)cfg_->startY, dpi_);
    } else if (cfg_ && cfg_->startPosition == L"cursor") {
        anchorX_ = pt.x;
        anchorY_ = pt.y;
    } else if (cfg_ && cfg_->startPosition == L"right") {
        int margin = (int)DipToPx(24.0f, dpi_);
        anchorX_ = mi.rcWork.right - margin - wPx / 2;
        anchorY_ = mi.rcWork.top + (workH - hPx) / 2;
    } else {
        anchorX_ = mi.rcWork.left + workW / 2;
        anchorY_ = mi.rcWork.top + std::max(40, (workH - hPx) / 2 - 40);
    }

    // 约束到工作区内
    int x = anchorX_ - wPx / 2;
    int y = anchorY_;
    if (x < mi.rcWork.left) x = mi.rcWork.left;
    if (x + wPx > mi.rcWork.right) x = mi.rcWork.right - wPx;
    if (y < mi.rcWork.top) y = mi.rcWork.top;
    if (y + hPx > mi.rcWork.bottom) y = mi.rcWork.bottom - hPx;
    anchorX_ = x + wPx / 2;
    anchorY_ = y;

    visible_ = true;
    ResizeToContent();

    showTick_ = GetTickCount();
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hEdit_);
    StartAnimation(true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::HideMenu() {
    if (!visible_ || closing_) return;
    CommitSectionRename(false);
    StartAnimation(false);
}

bool Launcher::IsVisible() const { return visible_; }

void Launcher::Toggle() {
    if (visible_) {
        HideMenu();
    } else {
        ShowMenu();
    }
}

void Launcher::StartAnimation(bool show) {
    animating_ = true;
    closing_ = !show;
    animStart_ = GetTickCount();
    animDuration_ = show ? 140 : 90;
    if (show) {
        animT_ = 0.0f;
    } else {
        animT_ = 1.0f;
    }
    SetTimer(hwnd_, kAnimTimer, 15, nullptr);
}

void Launcher::OnAnimTick() {
    DWORD elapsed = GetTickCount() - animStart_;
    float t = std::min(1.0f, (float)elapsed / (float)animDuration_);
    float eased = 1.0f - std::pow(1.0f - t, 3.0f);
    animT_ = closing_ ? 1.0f - eased : eased;

    float opacity = cfg_ ? cfg_->opacity : 1.0f;
    BYTE a = (BYTE)(Clampf(animT_ * opacity, 0.0f, 1.0f) * 255.0f);
    SetLayeredWindowAttributes(hwnd_, 0, a, LWA_ALPHA);

    if (!closing_) {
        int wPx = (int)DipToPx(m_.w, dpi_);
        int hPx = (int)DipToPx(m_.h, dpi_);
        int y = anchorY_ + (int)((1.0f - animT_) * 10.0f);
        SetWindowPos(hwnd_, HWND_TOPMOST, anchorX_ - wPx / 2, y, 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE);
    }

    if (t >= 1.0f) {
        animating_ = false;
        KillTimer(hwnd_, kAnimTimer);
        if (closing_) {
            ShowWindow(hwnd_, SW_HIDE);
            visible_ = false;
            closing_ = false;
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::EnsureSelectionVisible() {
    if (rows_.empty()) return;
    float top = sel_ * m_.rowH;
    float bottom = top + m_.rowH;
    if (top < scroll_) scroll_ = top;
    if (bottom > scroll_ + m_.viewH) scroll_ = bottom - m_.viewH;
    float maxScroll = std::max(0.0f, m_.contentH - m_.viewH);
    scroll_ = Clampf(scroll_, 0.0f, maxScroll);
}

int Launcher::HitTestRow(float x, float y) const {
    if (x < m_.list.left || x > m_.list.right) return -1;
    if (y < m_.list.top || y > m_.list.bottom) return -1;
    for (int i = 0; i < (int)rows_.size(); ++i) {
        D2D1_RECT_F r = rows_[i].rect;
        r.top -= scroll_;
        r.bottom -= scroll_;
        if (y >= r.top && y <= r.bottom) return i;
    }
    return -1;
}

bool Launcher::HitTestSplitter(float x, float y) const {
    if (y < m_.splitter.top || y > m_.splitter.bottom) return false;
    return x >= m_.splitter.left && x <= m_.splitter.right;
}

int Launcher::HitTestSection(float x, float y) const {
    if (!cfg_) return -1;
    if (x < m_.sidebar.left || x > m_.sidebar.right) return -1;
    if (y < m_.sidebar.top) return -1;
    int idx = (int)((y - m_.sidebar.top) / (kSidebarItemH + kSidebarItemGap));
    if (idx < 0 || idx >= (int)cfg_->sections.size()) return -1;
    return idx;
}

void Launcher::HandleKey(UINT vk) {
    if (!cfg_) return;
    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;

    switch (vk) {
        case VK_ESCAPE:
            HideMenu();
            return;
        case VK_RETURN:
            ExecuteRow(sel_);
            return;
        case VK_UP:
            if (!rows_.empty()) sel_ = (sel_ - 1 + (int)rows_.size()) % (int)rows_.size();
            EnsureSelectionVisible();
            break;
        case VK_DOWN:
            if (!rows_.empty()) sel_ = (sel_ + 1) % (int)rows_.size();
            EnsureSelectionVisible();
            break;
        case VK_PRIOR:
            if (!rows_.empty()) sel_ = std::max(0, sel_ - 5);
            EnsureSelectionVisible();
            break;
        case VK_NEXT:
            if (!rows_.empty()) sel_ = std::min((int)rows_.size() - 1, sel_ + 5);
            EnsureSelectionVisible();
            break;
        case VK_HOME:
            sel_ = 0;
            EnsureSelectionVisible();
            break;
        case VK_END:
            if (!rows_.empty()) sel_ = (int)rows_.size() - 1;
            EnsureSelectionVisible();
            break;
        case VK_LEFT:
        case VK_RIGHT: {
            if (!query_.empty() || cfg_->sections.empty()) break;
            int n = (int)cfg_->sections.size();
            curSection_ = (curSection_ + (vk == VK_RIGHT ? 1 : n - 1)) % n;
            sel_ = 0;
            scroll_ = 0;
            BuildRows();
            ResizeToContent();
            break;
        }
        case VK_F2:
            BeginSectionRename(curSection_);
            return;
        case VK_OEM_COMMA:
            if (ctrl) {
                OpenSettings(-1, -1, false);
                return;
            }
            break;
        default:
            break;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::ExecuteRow(int index) {
    if (!cfg_ || index < 0 || index >= (int)rows_.size()) return;
    const Row& r = rows_[index];
    if (r.section >= (int)cfg_->sections.size()) return;
    const Section& s = cfg_->sections[r.section];
    if (r.item >= (int)s.items.size()) return;

    std::wstring err;
    if (!LaunchItem(s.items[r.item], &err)) {
        MessageBoxW(hwnd_, err.c_str(), L"WinMenu 无法执行该菜单项", MB_ICONWARNING | MB_OK);
    }
    HideMenu();
}

LRESULT CALLBACK Launcher::EditProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR,
                                    DWORD_PTR ref) {
    Launcher* self = reinterpret_cast<Launcher*>(ref);
    if (msg == WM_KEYDOWN && self) {
        bool empty = self->query_.empty();
        switch (wp) {
            case VK_ESCAPE:
            case VK_RETURN:
            case VK_UP:
            case VK_DOWN:
            case VK_PRIOR:
            case VK_NEXT:
                self->HandleKey((UINT)wp);
                return 0;
            case VK_LEFT:
            case VK_RIGHT:
            case VK_HOME:
            case VK_END:
                // 输入框中已有内容时保留光标移动语义
                if (empty) {
                    self->HandleKey((UINT)wp);
                    return 0;
                }
                break;
            case VK_TAB:
                self->HandleKey(VK_DOWN);
                return 0;
            case VK_F2:
                self->HandleKey(VK_F2);
                return 0;
            case VK_OEM_COMMA:
                if (GetKeyState(VK_CONTROL) & 0x8000) {
                    self->HandleKey(VK_OEM_COMMA);
                    return 0;
                }
                break;
            default:
                break;
        }
    } else if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(h, EditProc, 1);
    }
    return DefSubclassProc(h, msg, wp, lp);
}

LRESULT CALLBACK Launcher::WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        auto* self = reinterpret_cast<Launcher*>(cs->lpCreateParams);
        if (!self) return FALSE;
        // WM_NCCREATE 期间必须先记录窗口句柄，否则 DefWindowProc 会收到空句柄而创建失败
        self->hwnd_ = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
        return DefWindowProcW(h, msg, wp, lp);
    }
    Launcher* self = SelfOf(h);
    if (!self) return DefWindowProcW(h, msg, wp, lp);
    return self->HandleMessage(msg, wp, lp);
}

LRESULT Launcher::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd_, &ps);
            (void)dc;
            Paint();
            EndPaint(hwnd_, &ps);
            return 0;
        }

        case WM_SIZE:
            if (rt_) rt_->Resize(D2D1::SizeU(LOWORD(lp), HIWORD(lp)));
            SyncMetricsFromWindow();
            return 0;

        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
            mmi->ptMinTrackSize.x = (LONG)DipToPx(420.0f, dpi_);
            mmi->ptMinTrackSize.y = (LONG)DipToPx(240.0f, dpi_);
            return 0;
        }

        case WM_NCHITTEST: {
            // 无边框窗口自行处理缩放与拖动热区
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            POINT c = p;
            ScreenToClient(hwnd_, &c);
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            int b = (int)DipToPx(6.0f, dpi_);
            bool left = c.x < b;
            bool right = c.x >= rc.right - b;
            bool top = c.y < b;
            bool bottom = c.y >= rc.bottom - b;
            if (top && left) return HTTOPLEFT;
            if (top && right) return HTTOPRIGHT;
            if (bottom && left) return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
            if (top) return HTTOP;
            if (bottom) return HTBOTTOM;

            // 搜索栏的空白区域可拖动窗口
            float x = c.x * 96.0f / dpi_;
            float y = c.y * 96.0f / dpi_;
            if (y >= m_.search.top && y <= m_.search.bottom) {
                if (x < m_.search.left + 44.0f) return HTCAPTION;
                if (m_.hotkeyW > 0 && x > m_.gear.left - 12.0f - m_.hotkeyW && x < m_.gear.left) {
                    return HTCAPTION;
                }
            }
            return HTCLIENT;
        }

        case WM_MOVING:
            interactiveMove_ = true;
            break;

        case WM_SIZING:
            interactiveResize_ = true;
            break;

        case WM_EXITSIZEMOVE:
            PersistWindowGeometry();
            SyncMetricsFromWindow();
            return 0;

        case WM_DPICHANGED: {
            dpi_ = HIWORD(wp);
            RECT* r = reinterpret_cast<RECT*>(lp);
            SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);

            // 更新像素锚点，避免 ResizeToContent 再用旧 DPI 下的位置把窗口拉回原处
            anchorX_ = r->left + (r->right - r->left) / 2;
            anchorY_ = r->top;

            if (editFont_) DeleteObject(editFont_);
            editFont_ = CreateUiFont(theme_.fontFamily,
                                     (int)(theme_.fontSize * 1.05f * dpi_ / 96.0f), false);
            SendMessageW(hEdit_, WM_SETFONT, (WPARAM)editFont_, TRUE);
            if (hRename_) SendMessageW(hRename_, WM_SETFONT, (WPARAM)editFont_, TRUE);
            SyncMetricsFromWindow();
            return 0;
        }

        case WM_TIMER:
            if (wp == kAnimTimer) {
                OnAnimTick();
                return 0;
            }
            if (wp == kToastTimer) {
                if (GetTickCount() >= toastUntil_) {
                    KillTimer(hwnd_, kToastTimer);
                    toast_.clear();
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            break;

        case WM_ACTIVATE:
            // 设计约定：面板失焦后保持显示，仅通过 Esc、热键或托盘菜单收起
            return 0;

        case WM_COMMAND:
            if (LOWORD(wp) == kEditId && HIWORD(wp) == EN_CHANGE) {
                wchar_t buf[512]{};
                GetWindowTextW(hEdit_, buf, 512);
                query_ = Trim(buf);
                BuildRows();
                ResizeToContent();
                sel_ = 0;
                scroll_ = 0;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            break;

        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)wp;
            SetTextColor(dc, ColorRefFromD2D(theme_.text));
            SetBkColor(dc, ColorRefFromD2D(theme_.surface));
            SetBkMode(dc, OPAQUE);
            return (LRESULT)editBrush_;
        }

        case WM_MOUSEMOVE: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            float x = p.x * 96.0f / dpi_;
            float y = p.y * 96.0f / dpi_;
            if (draggingSplitter_) {
                float sideW = Clampf(x - kPad, 120.0f, 360.0f);
                if (cfg_) cfg_->sidebarWidth = (int)sideW;
                SyncMetricsFromWindow();
                return 0;
            }
            int row = HitTestRow(x, y);
            int sec = HitTestSection(x, y);
            bool gear = (x >= m_.gear.left && x <= m_.gear.right && y >= m_.gear.top &&
                         y <= m_.gear.bottom);
            bool split = HitTestSplitter(x, y);
            if (split != splitterHover_) {
                splitterHover_ = split;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            if (row != hoverRow_ || sec != hoverSection_ || gear != hoverGear_) {
                hoverRow_ = row;
                hoverSection_ = sec;
                hoverGear_ = gear;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
            TrackMouseEvent(&tme);
            return 0;
        }

        case WM_MOUSELEAVE:
            hoverRow_ = -1;
            hoverSection_ = -1;
            hoverGear_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                POINT p{};
                GetCursorPos(&p);
                ScreenToClient(hwnd_, &p);
                float x = p.x * 96.0f / dpi_;
                float y = p.y * 96.0f / dpi_;
                if (HitTestSplitter(x, y)) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
                    return TRUE;
                }
                bool gear = (x >= m_.gear.left && x <= m_.gear.right && y >= m_.gear.top &&
                             y <= m_.gear.bottom);
                if (gear || HitTestRow(x, y) >= 0 || HitTestSection(x, y) >= 0) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
            }
            break;

        case WM_LBUTTONDOWN: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            float x = p.x * 96.0f / dpi_;
            float y = p.y * 96.0f / dpi_;
            if (HitTestSplitter(x, y)) {
                draggingSplitter_ = true;
                SetCapture(hwnd_);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            break;
        }

        case WM_LBUTTONUP: {
            if (draggingSplitter_) {
                draggingSplitter_ = false;
                ReleaseCapture();
                if (cfg_) SaveConfig(GetConfigPath(), *cfg_);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            // 弹出瞬间的鼠标释放不应触发执行，避免误启动
            if (GetTickCount() - showTick_ < 250) return 0;
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            float x = p.x * 96.0f / dpi_;
            float y = p.y * 96.0f / dpi_;
            if (x >= m_.gear.left && x <= m_.gear.right && y >= m_.gear.top && y <= m_.gear.bottom) {
                OpenSettings(-1, -1, false);
                return 0;
            }
            int sec = HitTestSection(x, y);
            if (sec >= 0) {
                curSection_ = sec;
                sel_ = 0;
                scroll_ = 0;
                BuildRows();
                ResizeToContent();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            int row = HitTestRow(x, y);
            if (row >= 0) {
                sel_ = row;
                ExecuteRow(row);
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            float x = p.x * 96.0f / dpi_;
            float y = p.y * 96.0f / dpi_;
            int row = HitTestRow(x, y);
            int sec = HitTestSection(x, y);
            if (row >= 0) {
                sel_ = row;
                InvalidateRect(hwnd_, nullptr, FALSE);
                ShowContextMenu(row, rows_[row].section);
            } else {
                ShowContextMenu(-1, sec >= 0 ? sec : curSection_);
            }
            return 0;
        }

        case WM_DROPFILES:
            HandleDrop((HDROP)wp);
            return 0;

        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            float maxScroll = std::max(0.0f, m_.contentH - m_.viewH);
            scroll_ = Clampf(scroll_ - delta / 120.0f * m_.rowH * 1.5f, 0.0f, maxScroll);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }

        case WM_EDIT_NAVKEY:
            HandleKey((UINT)wp);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

float Launcher::MeasureTextWidth(const std::wstring& text, IDWriteTextFormat* fmt) {
    if (!dwrite_ || !fmt || text.empty()) return 0.0f;
    IDWriteTextLayout* layout = textLayouts_.Get(dwrite_.Get(), fmt, text, 1000.0f, 100.0f, false, nullptr);
    if (!layout) return 0.0f;
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(layout->GetMetrics(&metrics))) return 0.0f;
    return metrics.widthIncludingTrailingWhitespace;
}

void Launcher::DrawTextEllipsis(const std::wstring& text, IDWriteTextFormat* fmt,
                                const D2D1_RECT_F& rect, const D2D1_COLOR_F& color) {
    if (!resRt_ || !brush_ || !fmt || text.empty()) return;
    float w = rect.right - rect.left;
    float h = rect.bottom - rect.top;
    if (w < 2.0f || h < 2.0f) return;

    fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    IDWriteTextLayout* layout =
        textLayouts_.Get(dwrite_.Get(), fmt, text, w, h, ellipsis_ != nullptr, ellipsis_.Get());
    if (!layout) {
        DrawText(text, fmt, rect, color);
        return;
    }
    brush_->SetColor(color);
    resRt_->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), layout, brush_.Get(),
                           D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Launcher::FillRoundRect(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& color) {
    if (!brush_) return;
    brush_->SetColor(color);
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, radius, radius);
    resRt_->FillRoundedRectangle(rr, brush_.Get());
}

void Launcher::StrokeRoundRect(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& color,
                               float width) {
    if (!brush_) return;
    brush_->SetColor(color);
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, radius, radius);
    resRt_->DrawRoundedRectangle(rr, brush_.Get(), width);
}

void Launcher::DrawText(const std::wstring& text, IDWriteTextFormat* fmt, const D2D1_RECT_F& rect,
                        const D2D1_COLOR_F& color, DWRITE_TEXT_ALIGNMENT align) {
    if (!fmt || text.empty() || !brush_) return;
    fmt->SetTextAlignment(align);
    brush_->SetColor(color);
    resRt_->DrawTextW(text.c_str(), (UINT32)text.size(), fmt, rect, brush_.Get(),
                      D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Launcher::Paint() {
    if (!rt_) {
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_UNKNOWN), (float)dpi_,
            (float)dpi_);
        D2D1_HWND_RENDER_TARGET_PROPERTIES hprops =
            D2D1::HwndRenderTargetProperties(hwnd_, D2D1::SizeU(rc.right - rc.left, rc.bottom - rc.top),
                                             D2D1_PRESENT_OPTIONS_NONE);
        if (FAILED(d2d_->CreateHwndRenderTarget(props, hprops, &rt_))) return;
        rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    }

    EnsureResources(rt_.Get());
    rt_->BeginDraw();
    Draw(rt_.Get(), m_.w, m_.h);
    HRESULT hr = rt_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        rt_.Reset();
        resRt_ = nullptr;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void Launcher::Draw(ID2D1RenderTarget* rt, float w, float h) {
    EnsureResources(rt);
    if (!rt || !brush_) return;

    rt->Clear(theme_.bg);
    if (grad_) {
        grad_->SetStartPoint(D2D1::Point2F(0, 0));
        grad_->SetEndPoint(D2D1::Point2F(0, h));
        rt->FillRectangle(D2D1::RectF(0, 0, w, h), grad_.Get());
    }

    // ---- 搜索栏 ----
    FillRoundRect(m_.search, 10.0f, theme_.surface);
    {
        // 程序自身图标作为品牌标识
        const float ls = 20.0f;
        float ly = (m_.search.top + m_.search.bottom) / 2.0f - ls / 2.0f;
        D2D1_RECT_F lr = D2D1::RectF(m_.search.left + 14.0f, ly, m_.search.left + 14.0f + ls, ly + ls);
        if (ID2D1Bitmap* logo = icons_.GetBySpec(rt, exePath_)) {
            rt->DrawBitmap(logo, lr, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        }
    }
    if (cfg_ && !cfg_->hotkey.empty() && m_.hotkeyW > 0) {
        DrawText(cfg_->hotkey, fmtHint_.Get(),
                 D2D1::RectF(m_.gear.left - 12.0f - m_.hotkeyW, m_.search.top, m_.gear.left - 12.0f,
                             m_.search.bottom),
                 Alpha(theme_.textDim, 0.8f), DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    // 设置入口（齿轮）
    if (hoverGear_) FillRoundRect(m_.gear, 7.0f, theme_.surfaceHover);
    DrawText(L"\uE713", fmtIcon_.Get(), m_.gear, hoverGear_ ? theme_.text : Alpha(theme_.textDim, 0.95f),
             DWRITE_TEXT_ALIGNMENT_CENTER);

    // ---- 分栏侧栏 ----
    if (cfg_) {
        float y = m_.sidebar.top;
        for (int i = 0; i < (int)cfg_->sections.size(); ++i) {
            D2D1_RECT_F r = D2D1::RectF(m_.sidebar.left, y, m_.sidebar.right, y + kSidebarItemH);
            bool selected = (i == curSection_);
            if (selected) {
                FillRoundRect(r, 8.0f, Alpha(theme_.accent, 0.16f));
                FillRoundRect(D2D1::RectF(r.left, r.top + 9.0f, r.left + 3.0f, r.bottom - 9.0f),
                              1.5f, theme_.accent);
            } else if (i == hoverSection_) {
                FillRoundRect(r, 8.0f, theme_.surfaceHover);
            }
            if (i != renameSection_) {
                DrawText(cfg_->sections[i].title, fmtSection_.Get(),
                         D2D1::RectF(r.left + 14.0f, r.top, r.right - 8.0f, r.bottom),
                         selected ? theme_.text : theme_.textDim);
            }
            y += kSidebarItemH + kSidebarItemGap;
        }
        // 侧栏与列表之间的分隔条（可拖拽调整宽度）
        float splitX = m_.sidebar.right + kGap / 2.0f;
        bool active = splitterHover_ || draggingSplitter_;
        if (active) {
            FillRoundRect(D2D1::RectF(splitX - 1.5f, m_.sidebar.top + 2.0f, splitX + 1.5f,
                                      m_.sidebar.bottom - 2.0f),
                          1.5f, Alpha(theme_.accent, 0.85f));
        } else {
            brush_->SetColor(Alpha(theme_.border, 0.7f));
            rt->DrawLine(D2D1::Point2F(splitX, m_.sidebar.top + 4.0f),
                         D2D1::Point2F(splitX, m_.sidebar.bottom - 4.0f), brush_.Get(), 1.0f);
        }
    }

    // ---- 条目列表 ----
    rt->PushAxisAlignedClip(m_.list, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    if (rows_.empty()) {
        DrawText(query_.empty() ? L"该分栏暂无菜单项" : L"没有匹配的菜单项", fmtItem_.Get(), m_.list,
                 theme_.textDim, DWRITE_TEXT_ALIGNMENT_CENTER);
    } else {
        for (int i = 0; i < (int)rows_.size(); ++i) {
            const Row& row = rows_[i];
            D2D1_RECT_F r = row.rect;
            r.top -= scroll_;
            r.bottom -= scroll_;
            if (r.bottom < m_.list.top - 4.0f || r.top > m_.list.bottom + 4.0f) continue;

            bool selected = (i == sel_);
            if (selected) {
                FillRoundRect(r, 10.0f, theme_.surfaceActive);
                StrokeRoundRect(r, 10.0f, Alpha(theme_.accent, 0.45f), 1.0f);
            } else if (i == hoverRow_) {
                FillRoundRect(r, 10.0f, theme_.surfaceHover);
            }

            const Section& sec = cfg_->sections[row.section];
            const MenuItem& item = sec.items[row.item];

            // 图标
            D2D1_RECT_F ir = D2D1::RectF(r.left + 12.0f, (r.top + r.bottom) / 2.0f - kIconSize / 2.0f,
                                         r.left + 12.0f + kIconSize,
                                         (r.top + r.bottom) / 2.0f + kIconSize / 2.0f);
            ID2D1Bitmap* bmp = icons_.Get(rt, item);
            if (bmp) {
                rt->DrawBitmap(bmp, ir, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            } else {
                D2D1_RECT_F tile = D2D1::RectF(ir.left + 1.0f, ir.top + 1.0f, ir.right - 1.0f,
                                               ir.bottom - 1.0f);
                FillRoundRect(tile, 7.0f, Alpha(theme_.accent, 0.18f));
                std::wstring glyph = item.name.empty() ? L"?" : item.name.substr(0, 1);
                DrawText(glyph, fmtGlyph_.Get(), tile, theme_.accent, DWRITE_TEXT_ALIGNMENT_CENTER);
            }

            // 右侧提示
            std::wstring hint;
            if (cfg_->showHint) {
                if (!query_.empty()) {
                    hint = sec.title;
                } else if (item.type == kItemUrl) {
                    hint = HostOf(item.path);
                } else if (item.type == kItemCmd) {
                    hint = L"命令";
                } else if (!item.args.empty()) {
                    hint = item.args;
                } else {
                    hint = PathFileName(item.path);
                }
            }
            float textLeft = ir.right + 12.0f;
            float textRight = r.right - 14.0f;
            float availW = textRight - textLeft;

            // 提示宽度按实际文字测量并限制占比，窗口变窄时自动让位给名称
            float hintW = 0.0f;
            if (!hint.empty() && availW > 200.0f) {
                hintW = MeasureTextWidth(hint, fmtHint_.Get()) + 8.0f;
                float cap = availW * 0.42f;
                if (hintW > cap) hintW = cap;
            }
            float nameRight = textRight - (hintW > 0 ? hintW + 10.0f : 0.0f);
            if (nameRight < textLeft + 40.0f) nameRight = textRight;
            DrawTextEllipsis(item.name, selected ? fmtItemBold_.Get() : fmtItem_.Get(),
                             D2D1::RectF(textLeft, r.top, nameRight, r.bottom), theme_.text);
            if (hintW > 0.0f) {
                DrawText(hint, fmtHint_.Get(), D2D1::RectF(textRight - hintW, r.top, textRight, r.bottom),
                         Alpha(theme_.textDim, selected ? 0.95f : 0.8f),
                         DWRITE_TEXT_ALIGNMENT_TRAILING);
            }
        }
    }
    rt->PopAxisAlignedClip();

    // ---- 底部提示 ----
    if (!toast_.empty() && GetTickCount() < toastUntil_) {
        DrawText(toast_, fmtFooter_.Get(), m_.footer, theme_.accent);
    } else {
        wchar_t left[64];
        swprintf_s(left, L"共 %d 项", (int)rows_.size());
        DrawText(left, fmtFooter_.Get(), m_.footer, Alpha(theme_.textDim, 0.75f));
    }
    DrawText(L"↑↓ 选择 · ←→ 切栏 · Enter 运行 · Esc 关闭 · 右键更多", fmtFooter_.Get(), m_.footer,
             Alpha(theme_.textDim, 0.75f), DWRITE_TEXT_ALIGNMENT_TRAILING);
}

LRESULT CALLBACK Launcher::RenameProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR,
                                      DWORD_PTR ref) {
    Launcher* self = reinterpret_cast<Launcher*>(ref);
    if (!self) return DefSubclassProc(h, msg, wp, lp);
    if (msg == WM_KEYDOWN) {
        if (wp == VK_RETURN) {
            self->CommitSectionRename(false);
            return 0;
        }
        if (wp == VK_ESCAPE) {
            self->CommitSectionRename(true);
            return 0;
        }
    } else if (msg == WM_KILLFOCUS) {
        self->CommitSectionRename(false);
    } else if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(h, RenameProc, 2);
    }
    return DefSubclassProc(h, msg, wp, lp);
}

void Launcher::BeginSectionRename(int index) {
    if (!cfg_ || !hRename_) return;
    if (index < 0 || index >= (int)cfg_->sections.size()) return;
    CommitSectionRename(false);

    renameSection_ = index;
    SetWindowTextW(hRename_, cfg_->sections[index].title.c_str());
    PositionChildControls();
    ShowWindow(hRename_, SW_SHOW);
    SetFocus(hRename_);
    SendMessageW(hRename_, EM_SETSEL, 0, -1);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::CommitSectionRename(bool cancel) {
    if (renameSection_ < 0 || committingRename_ || !hRename_) return;
    committingRename_ = true;
    int idx = renameSection_;
    renameSection_ = -1;

    if (!cancel && cfg_ && idx >= 0 && idx < (int)cfg_->sections.size()) {
        wchar_t buf[256]{};
        GetWindowTextW(hRename_, buf, 256);
        std::wstring title = Trim(buf);
        if (!title.empty() && title != cfg_->sections[idx].title) {
            cfg_->sections[idx].title = title;
            SaveConfig(GetConfigPath(), *cfg_);
        }
    }
    ShowWindow(hRename_, SW_HIDE);
    if (visible_) SetFocus(hEdit_);
    committingRename_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::OpenSettings(int section, int item, bool focusTitle) {
    if (!onSettings_) return;
    HideMenu();
    onSettings_(section, item, focusTitle);
}

void Launcher::ShowToast(const std::wstring& text) {
    toast_ = text;
    toastUntil_ = GetTickCount() + 2500;
    SetTimer(hwnd_, kToastTimer, 300, nullptr);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::PersistAndRefresh() {
    if (!cfg_) return;
    SaveConfig(GetConfigPath(), *cfg_);
    BuildRows();
    ResizeToContent();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::ShowContextMenu(int rowIndex, int sectionIndex) {
    if (!cfg_) return;
    const bool hasRow = rowIndex >= 0 && rowIndex < (int)rows_.size();

    // 菜单文本中的 & 定义助记符：菜单弹出后直接按对应字母即可执行该项。
    // 同一菜单内字母互不重复；显示时 & 不出现，字母带下划线。
    HMENU menu = CreatePopupMenu();
    if (hasRow) {
        AppendMenuW(menu, MF_STRING, 1, L"运行(&R)");
        AppendMenuW(menu, MF_STRING, 2, L"编辑运行参数(&E)…");
        AppendMenuW(menu, MF_STRING, 11, L"打开文件位置(&L)");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 3, L"上移(&U)");
        AppendMenuW(menu, MF_STRING, 4, L"下移(&D)");
        AppendMenuW(menu, MF_STRING, 5, L"删除该项(&X)");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 6, L"新增菜单项(&N)…");
        AppendMenuW(menu, MF_STRING, 7, L"新增分栏(&C)…");
    } else {
        AppendMenuW(menu, MF_STRING, 6, L"新增菜单项(&N)…");
        AppendMenuW(menu, MF_STRING, 7, L"新增分栏(&C)…");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 8, L"重命名当前分栏(&M)…");
        AppendMenuW(menu, MF_STRING, 9, L"删除当前分栏(&X)");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 10, L"设置(&S)…");
    }

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    int cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd_,
                                  nullptr);
    DestroyMenu(menu);
    if (cmd == 0) return;

    int sec = sectionIndex;
    if (sec < 0 || sec >= (int)cfg_->sections.size()) return;
    Section& s = cfg_->sections[sec];
    int itm = hasRow ? rows_[rowIndex].item : -1;

    switch (cmd) {
        case 1:
            ExecuteRow(rowIndex);
            return;
        case 2:
            OpenSettings(sec, itm, false);
            return;
        case 11: {
            if (itm < 0) return;
            const MenuItem& item = s.items[itm];
            if (item.type != kItemApp) {
                ShowToast(L"网址和命令没有对应的文件位置");
                return;
            }
            std::wstring err;
            if (!RevealPath(item.path, &err)) {
                ShowToast(L"无法打开文件位置：" + err);
            } else {
                ShowToast(L"已在文件资源管理器中定位");
            }
            return;
        }
        case 3:
        case 4: {
            if (itm < 0) return;
            int t = (cmd == 3) ? itm - 1 : itm + 1;
            if (t < 0 || t >= (int)s.items.size()) return;
            std::swap(s.items[itm], s.items[t]);
            sel_ = std::max(0, rowIndex + (cmd == 3 ? -1 : 1));
            PersistAndRefresh();
            return;
        }
        case 5: {
            if (itm < 0) return;
            s.items.erase(s.items.begin() + itm);
            sel_ = std::max(0, std::min(rowIndex, (int)s.items.size() - 1));
            PersistAndRefresh();
            ShowToast(L"已删除该菜单项");
            return;
        }
        case 6: {
            MenuItem item;
            item.name = L"新菜单项";
            int insertAt = (itm >= 0) ? itm + 1 : (int)s.items.size();
            s.items.insert(s.items.begin() + insertAt, item);
            PersistAndRefresh();
            OpenSettings(sec, insertAt, false);
            return;
        }
        case 7: {
            Section ns;
            ns.title = L"新分栏";
            cfg_->sections.push_back(ns);
            curSection_ = (int)cfg_->sections.size() - 1;
            sel_ = 0;
            PersistAndRefresh();
            BeginSectionRename(curSection_);  // 直接在面板内命名
            return;
        }
        case 8:
            BeginSectionRename(sec);
            return;
        case 9: {
            cfg_->sections.erase(cfg_->sections.begin() + sec);
            if (cfg_->sections.empty()) {
                Section ns;
                ns.title = L"常用";
                cfg_->sections.push_back(ns);
            }
            curSection_ = std::max(0, sec - 1);
            sel_ = 0;
            PersistAndRefresh();
            ShowToast(L"已删除该分栏");
            return;
        }
        case 10:
            OpenSettings(-1, -1, false);
            return;
        default:
            return;
    }
}

void Launcher::HandleDrop(HDROP drop) {
    if (!cfg_ || !drop) return;
    UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    if (count == 0) {
        DragFinish(drop);
        return;
    }

    if (cfg_->sections.empty()) {
        Section ns;
        ns.title = L"常用";
        cfg_->sections.push_back(ns);
        curSection_ = 0;
    }
    if (curSection_ < 0 || curSection_ >= (int)cfg_->sections.size()) curSection_ = 0;
    Section& s = cfg_->sections[curSection_];

    UINT added = 0;
    for (UINT i = 0; i < count; ++i) {
        UINT len = DragQueryFileW(drop, i, nullptr, 0);
        if (len == 0) continue;
        std::wstring path((size_t)len + 1, L'\0');
        DragQueryFileW(drop, i, &path[0], len + 1);
        path.resize(len);
        if (path.empty()) continue;

        MenuItem item;
        item.name = PathRemoveExt(PathFileName(path));
        item.path = path;
        std::wstring lower = ToLower(path);
        bool isUrl = lower.rfind(L"http", 0) == 0 ||
                     (lower.size() > 4 && lower.substr(lower.size() - 4) == L".url");
        item.type = isUrl ? kItemUrl : kItemApp;
        s.items.push_back(item);
        ++added;
    }
    DragFinish(drop);
    if (added == 0) return;

    sel_ = (int)s.items.size() - 1;
    PersistAndRefresh();
    EnsureSelectionVisible();
    ShowToast(L"已添加 " + std::to_wstring(added) + L" 个菜单项");
}

bool Launcher::CaptureToPng(const std::wstring& file, int widthDip) {
    if (!wic_ || !d2d_) return false;
    if (widthDip <= 0) widthDip = cfg_ ? cfg_->width : 660;

    BuildRows();
    int sectionCount = cfg_ ? (int)cfg_->sections.size() : 0;
    float contentRowsH = rows_.size() * (kRowH + kRowGap);
    float sidebarH = sectionCount * (kSidebarItemH + kSidebarItemGap);
    float bodyH = Clampf(std::max(contentRowsH, sidebarH), kMinListH, kMaxListH);
    float wDip = (float)widthDip;
    float hDip = kPad + kSearchH + kGap + bodyH + kGap + kFooterH + kPad;

    UINT w = (UINT)wDip, h = (UINT)hDip;
    Microsoft::WRL::ComPtr<IWICBitmap> bmp;
    if (FAILED(wic_->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp))) {
        return false;
    }
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(d2d_->CreateWicBitmapRenderTarget(bmp.Get(), props, &rt))) return false;
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    ComputeMetrics(wDip, hDip);
    rt->BeginDraw();
    Draw(rt.Get(), wDip, hDip);
    HRESULT hrDraw = rt->EndDraw();
    if (FAILED(hrDraw)) {
        Logf(L"capture EndDraw failed hr=%08lX", hrDraw);
        return false;
    }

    Microsoft::WRL::ComPtr<IWICStream> stream;
    if (FAILED(wic_->CreateStream(&stream))) return false;
    if (FAILED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE))) return false;
    Microsoft::WRL::ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(wic_->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))) return false;
    if (FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;
    Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> frame;
    Microsoft::WRL::ComPtr<IPropertyBag2> bag;
    if (FAILED(encoder->CreateNewFrame(&frame, &bag))) return false;
    if (FAILED(frame->Initialize(bag.Get()))) return false;
    frame->SetSize(w, h);
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppPBGRA;
    frame->SetPixelFormat(&fmt);
    if (FAILED(frame->WriteSource(bmp.Get(), nullptr))) return false;
    frame->Commit();
    encoder->Commit();
    return true;
}
