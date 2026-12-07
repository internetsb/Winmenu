// icons.h —— 菜单项图标提取与缓存
// 支持的图标来源：.ico / .png / .bmp / .jpg / .exe / .dll / .cpl / .msc，
// 以及"路径,索引"形式指定可执行文件内的资源图标；其余情况回退到 Shell 文件图标。
#pragma once

#include <d2d1.h>
#include <wincodec.h>
#include <windows.h>
#include <wrl/client.h>

#include <map>
#include <string>

#include "config.h"

class IconCache {
public:
    IconCache() = default;
    ~IconCache();

    void SetWicFactory(IWICImagingFactory* wic) { wic_ = wic; }

    // 返回缓存位图；无可用图标时返回 nullptr（调用方自行绘制占位字形）
    ID2D1Bitmap* Get(ID2D1RenderTarget* rt, const MenuItem& item);

    // 按图标规格直接取图（用于程序自身图标等非菜单项场景）
    ID2D1Bitmap* GetBySpec(ID2D1RenderTarget* rt, const std::wstring& spec);

    void Clear();

private:
    ID2D1Bitmap* LoadBySpec(ID2D1RenderTarget* rt, const std::wstring& spec);
    ID2D1Bitmap* FromShell(ID2D1RenderTarget* rt, const std::wstring& path);
    ID2D1Bitmap* FromHIcon(ID2D1RenderTarget* rt, HICON icon);
    ID2D1Bitmap* FromImageFile(ID2D1RenderTarget* rt, const std::wstring& path);

    Microsoft::WRL::ComPtr<IWICImagingFactory> wic_;
    std::map<std::wstring, Microsoft::WRL::ComPtr<ID2D1Bitmap>> cache_;
};

// 图标统一以该像素尺寸提取，渲染时按 DPI 缩放
constexpr int kIconPixels = 48;
