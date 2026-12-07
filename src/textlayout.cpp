#include "textlayout.h"

#include <cstdint>

void TextLayoutCache::Clear() { cache_.clear(); }

IDWriteTextLayout* TextLayoutCache::Get(IDWriteFactory* factory, IDWriteTextFormat* fmt,
                                        const std::wstring& text, float maxW, float maxH,
                                        bool ellipsis, IDWriteInlineObject* ellipsisSign) {
    if (!factory || !fmt || text.empty()) return nullptr;

    std::wstring key = std::to_wstring(reinterpret_cast<uintptr_t>(fmt));
    key += L"|" + text + L"|" + std::to_wstring((int)maxW) + L"x" + std::to_wstring((int)maxH);
    key += ellipsis ? L"|e" : L"|n";
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second.Get();

    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (FAILED(factory->CreateTextLayout(text.c_str(), (UINT32)text.size(), fmt, maxW, maxH,
                                         &layout))) {
        return nullptr;
    }
    if (ellipsis && ellipsisSign) {
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        layout->SetTrimming(&trim, ellipsisSign);
    }
    IDWriteTextLayout* raw = layout.Get();
    cache_.emplace(std::move(key), std::move(layout));
    return raw;
}
