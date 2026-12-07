// launcher.h —— 主界面（快捷菜单）
// 分层弹出窗口 + Direct2D/DirectWrite 自绘；搜索框为原生 EDIT 子窗口以保证输入法可用。
#pragma once

#include <d2d1.h>
#include <dwrite.h>
#include <shellapi.h>
#include <wincodec.h>
#include <windows.h>
#include <wrl/client.h>

#include <functional>
#include <string>
#include <vector>

#include "config.h"
#include "icons.h"
#include "theme.h"
#include "textlayout.h"

class Launcher {
public:
    Launcher() = default;
    ~Launcher();

    bool Create(HINSTANCE inst, AppConfig* cfg);
    void Destroy();

    // 配置或主题变更后调用：重建主题与文本格式，刷新布局
    void ApplyConfig();

    void Toggle();
    void ShowMenu();
    void HideMenu();
    bool IsVisible() const;

    HWND Hwnd() const { return hwnd_; }

    // 请求打开设置：section/item 为需要定位的分栏与菜单项（-1 表示不指定）
    void SetSettingsCallback(std::function<void(int section, int item, bool focusTitle)> cb) {
        onSettings_ = std::move(cb);
    }

    // 调试用：显示后不因失焦自动隐藏（便于截图核对）
    void SetPinned(bool pinned) { pinned_ = pinned; }

    // 将当前界面渲染为 PNG（调试与验证用，不依赖窗口可见）
    bool CaptureToPng(const std::wstring& file, int widthDip = 0);

private:
    struct Row {
        int section = 0;
        int item = 0;
        D2D1_RECT_F rect{};
    };

    struct Metrics {
        float w = 0;
        float h = 0;
        D2D1_RECT_F search{};
        D2D1_RECT_F sidebar{};
        D2D1_RECT_F list{};
        D2D1_RECT_F footer{};
        D2D1_RECT_F gear{};
        D2D1_RECT_F splitter{};
        float hotkeyW = 0;
        float rowH = 46.0f;
        float contentH = 0;
        float viewH = 0;
        int visibleRows = 0;
    };

    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK EditProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp);
    void HandleKey(UINT vk);

    void BuildRows();
    void ComputeMetrics(float w, float h);
    void ResizeToContent();
    void SyncMetricsFromWindow();
    void PositionChildControls();
    float AutoHeightDip() const;
    void PersistWindowGeometry();

    void EnsureResources(ID2D1RenderTarget* rt);
    void CreateTextFormats();
    void Paint();
    void Draw(ID2D1RenderTarget* rt, float w, float h);

    void DrawText(const std::wstring& text, IDWriteTextFormat* fmt, const D2D1_RECT_F& rect,
                  const D2D1_COLOR_F& color,
                  DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING);
    void DrawTextEllipsis(const std::wstring& text, IDWriteTextFormat* fmt, const D2D1_RECT_F& rect,
                          const D2D1_COLOR_F& color);
    float MeasureTextWidth(const std::wstring& text, IDWriteTextFormat* fmt);
    void FillRoundRect(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& color);
    void StrokeRoundRect(const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& color, float width);

    void ExecuteRow(int index);
    int HitTestRow(float x, float y) const;
    int HitTestSection(float x, float y) const;
    bool HitTestSplitter(float x, float y) const;
    void EnsureSelectionVisible();
    void StartAnimation(bool show);
    void OnAnimTick();

    void ShowContextMenu(int rowIndex, int sectionIndex);
    void HandleDrop(HDROP drop);
    void PersistAndRefresh();
    void OpenSettings(int section, int item, bool focusTitle);
    void ShowToast(const std::wstring& text);

    // 分栏标题内联编辑
    void BeginSectionRename(int index);
    void CommitSectionRename(bool cancel);
    static LRESULT CALLBACK RenameProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    // 状态
    HINSTANCE inst_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND hEdit_ = nullptr;
    HWND hRename_ = nullptr;      // 分栏标题内联编辑框
    int renameSection_ = -1;
    bool committingRename_ = false;
    HFONT editFont_ = nullptr;
    HBRUSH editBrush_ = nullptr;
    AppConfig* cfg_ = nullptr;
    Theme theme_;
    UINT dpi_ = 96;
    std::wstring exePath_;

    std::function<void(int, int, bool)> onSettings_;

    Microsoft::WRL::ComPtr<ID2D1Factory> d2d_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IWICImagingFactory> wic_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> grad_;
    ID2D1RenderTarget* resRt_ = nullptr;
    bool themeDirty_ = true;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtItem_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtItemBold_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtSection_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtHint_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtFooter_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtGlyph_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtIcon_;
    Microsoft::WRL::ComPtr<IDWriteInlineObject> ellipsis_;
    TextLayoutCache textLayouts_;

    IconCache icons_;

    std::vector<Row> rows_;
    Metrics m_;
    int curSection_ = 0;
    int sel_ = 0;
    int hoverRow_ = -1;
    int hoverSection_ = -1;
    bool hoverGear_ = false;
    bool splitterHover_ = false;
    bool draggingSplitter_ = false;
    float scroll_ = 0.0f;
    std::wstring query_;

    std::wstring toast_;
    DWORD toastUntil_ = 0;

    bool visible_ = false;
    bool pinned_ = false;
    bool animating_ = false;
    bool closing_ = false;
    float animT_ = 0.0f;
    DWORD animStart_ = 0;
    DWORD animDuration_ = 130;

    int anchorX_ = 0;  // 窗口中心 X（像素）
    int anchorY_ = 0;  // 窗口顶部 Y（像素）
    bool interactiveMove_ = false;    // 本次拖拽是移动
    bool interactiveResize_ = false;  // 本次拖拽是缩放
    DWORD showTick_ = 0;  // 显示时刻，用于屏蔽刚弹出时的误点击
};
