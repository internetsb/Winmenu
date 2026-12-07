// settings.h —— 可视化配置编辑器
// 使用原生控件（EDIT 保证输入法可用），按主题着色；所有修改先落在内存副本，点“保存并应用”才写盘。
#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "config.h"
#include "theme.h"

class SettingsWindow {
public:
    SettingsWindow() = default;
    ~SettingsWindow();

    bool Create(HINSTANCE inst, AppConfig* cfg);
    void Destroy();

    void Show(HWND owner);
    // 打开并定位到指定分栏/菜单项；focusTitle 为真时聚焦分栏名称输入框
    void ShowWithSelection(HWND owner, int section, int item, bool focusTitle);
    void Hide();
    bool IsVisible() const;
    bool ConfirmClose();
    HWND Hwnd() const { return hwnd_; }

    // 保存后回调：宿主据此重新注册热键、刷新启动器
    void SetApplyCallback(std::function<void()> cb) { onApply_ = std::move(cb); }

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK ButtonProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    LRESULT HandleMessage(UINT, WPARAM, LPARAM);

    // 按钮悬停/按下的过渡动画状态
    struct ButtonAnim {
        HWND hwnd = nullptr;
        bool hover = false;
        bool pressed = false;
        float t = 0.0f;
    };
    ButtonAnim* FindAnim(HWND h);
    void EnsureAnimTimer();

    void Layout();
    void ApplyFonts();
    void ApplyThemeColors();
    void RefreshSections();
    void RefreshItems();
    void LoadItemToForm();
    void CommitForm();
    void UpdateItemListText();
    void CaptureControlsToDraft();
    bool Save();
    void RequestClose();
    void BrowseFile(HWND target, const wchar_t* filter);
    void BrowseFolder(HWND target);
    int CurrentSection() const;
    int CurrentItem() const;

    HINSTANCE inst_ = nullptr;
    HWND hwnd_ = nullptr;
    AppConfig* cfg_ = nullptr;
    AppConfig draft_;
    Theme theme_;
    UINT dpi_ = 96;
    float layoutScale_ = 1.0f;  // 客户区实际尺寸相对 900x660 DIP 基准的等比缩放
    bool loading_ = false;
    int sectionIdx_ = 0;
    int itemIdx_ = -1;
    int pendingSection_ = -1;  // ShowWithSelection 传入的定位目标
    int pendingItem_ = -1;
    bool pendingFocusTitle_ = false;

    HFONT font_ = nullptr;
    HFONT fontSmall_ = nullptr;
    HBRUSH brushBg_ = nullptr;
    HBRUSH brushSurface_ = nullptr;
    HBRUSH brushAccent_ = nullptr;

    std::function<void()> onApply_;

    // 控件
    HWND hSectionList_ = nullptr;
    HWND hSectionTitle_ = nullptr;
    HWND hItemList_ = nullptr;
    HWND hName_ = nullptr;
    HWND hType_ = nullptr;
    HWND hPath_ = nullptr;
    HWND hArgs_ = nullptr;
    HWND hCwd_ = nullptr;
    HWND hIcon_ = nullptr;
    HWND hAdmin_ = nullptr;
    HWND hHotkey_ = nullptr;
    HWND hTheme_ = nullptr;
    HWND hAutoStart_ = nullptr;
    HWND hStartPos_ = nullptr;
    HWND hWinW_ = nullptr;
    HWND hWinH_ = nullptr;
    HWND hHint_ = nullptr;
    std::vector<HWND> buttons_;
    std::vector<ButtonAnim> btnAnim_;
    UINT_PTR animTimer_ = 0;
};
