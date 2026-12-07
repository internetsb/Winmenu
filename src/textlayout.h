// textlayout.h —— DirectWrite 文本布局缓存
// 避免逐帧为每个可见行创建 IDWriteTextLayout；字体/主题变化时调用 Clear()。
#pragma once

#include <dwrite.h>

#include <string>
#include <unordered_map>

#include <wrl/client.h>

class TextLayoutCache {
public:
    void Clear();

    // 返回可复用的布局；失败返回 nullptr。fmt 指针参与缓存键。
    IDWriteTextLayout* Get(IDWriteFactory* factory, IDWriteTextFormat* fmt,
                           const std::wstring& text, float maxW, float maxH, bool ellipsis,
                           IDWriteInlineObject* ellipsisSign);

private:
    std::unordered_map<std::wstring, Microsoft::WRL::ComPtr<IDWriteTextLayout>> cache_;
};
