#include "icons.h"

#include <commctrl.h>
#include <commoncontrols.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstring>

#include "util.h"

namespace {

std::wstring LowerExt(const std::wstring& path) {
    size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos) return L"";
    return ToLower(path.substr(dot));
}

}  // namespace

IconCache::~IconCache() { Clear(); }

void IconCache::Clear() { cache_.clear(); }

ID2D1Bitmap* IconCache::FromHIcon(ID2D1RenderTarget* rt, HICON icon) {
    if (!icon || !rt) return nullptr;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = kIconPixels;
    bmi.bmiHeader.biHeight = -kIconPixels;  // 自上而下
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return nullptr;
    HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib) {
        DeleteDC(dc);
        return nullptr;
    }
    HGDIOBJ old = SelectObject(dc, dib);
    std::memset(bits, 0, (size_t)kIconPixels * kIconPixels * 4);
    DrawIconEx(dc, 0, 0, icon, kIconPixels, kIconPixels, 0, nullptr, DI_NORMAL);
    SelectObject(dc, old);
    DeleteDC(dc);

    // DrawIconEx 输出为直通 alpha，Direct2D 预乘格式需要手动预乘
    BYTE* p = static_cast<BYTE*>(bits);
    for (int i = 0; i < kIconPixels * kIconPixels; ++i) {
        BYTE a = p[i * 4 + 3];
        if (a == 0) {
            p[i * 4 + 0] = p[i * 4 + 1] = p[i * 4 + 2] = 0;
        } else if (a != 255) {
            p[i * 4 + 0] = (BYTE)(p[i * 4 + 0] * a / 255);
            p[i * 4 + 1] = (BYTE)(p[i * 4 + 1] * a / 255);
            p[i * 4 + 2] = (BYTE)(p[i * 4 + 2] * a / 255);
        }
    }

    D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    Microsoft::WRL::ComPtr<ID2D1Bitmap> bmp;
    HRESULT hr = rt->CreateBitmap(D2D1::SizeU(kIconPixels, kIconPixels), bits,
                                  (UINT32)(kIconPixels * 4), &props, &bmp);
    DeleteObject(dib);
    if (FAILED(hr)) return nullptr;
    return bmp.Detach();
}

ID2D1Bitmap* IconCache::FromImageFile(ID2D1RenderTarget* rt, const std::wstring& path) {
    if (!wic_ || !rt) return nullptr;
    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wic_->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                               WICDecodeMetadataCacheOnDemand, &decoder))) {
        return nullptr;
    }
    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return nullptr;

    Microsoft::WRL::ComPtr<IWICFormatConverter> conv;
    if (FAILED(wic_->CreateFormatConverter(&conv))) return nullptr;
    if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        return nullptr;
    }

    Microsoft::WRL::ComPtr<IWICBitmapScaler> scaler;
    if (SUCCEEDED(wic_->CreateBitmapScaler(&scaler)) &&
        SUCCEEDED(scaler->Initialize(conv.Get(), kIconPixels, kIconPixels,
                                     WICBitmapInterpolationModeHighQualityCubic))) {
        Microsoft::WRL::ComPtr<ID2D1Bitmap> bmp;
        if (SUCCEEDED(rt->CreateBitmapFromWicBitmap(scaler.Get(), nullptr, &bmp))) {
            return bmp.Detach();
        }
    }
    Microsoft::WRL::ComPtr<ID2D1Bitmap> bmp;
    if (SUCCEEDED(rt->CreateBitmapFromWicBitmap(conv.Get(), nullptr, &bmp))) return bmp.Detach();
    return nullptr;
}

ID2D1Bitmap* IconCache::FromShell(ID2D1RenderTarget* rt, const std::wstring& path) {
    if (path.empty()) return nullptr;

    SHFILEINFOW sfi{};
    const bool exists = FileExists(path);
    UINT flags = SHGFI_SYSICONINDEX | (exists ? 0 : SHGFI_USEFILEATTRIBUTES);
    if (!SHGetFileInfoW(path.c_str(), FILE_ATTRIBUTE_NORMAL, &sfi, sizeof(sfi), flags)) return nullptr;

    IImageList* list = nullptr;
    if (SUCCEEDED(SHGetImageList(SHIL_EXTRALARGE, IID_IImageList, (void**)&list)) && list) {
        HICON icon = nullptr;
        if (SUCCEEDED(list->GetIcon(sfi.iIcon, ILD_TRANSPARENT, &icon)) && icon) {
            ID2D1Bitmap* bmp = FromHIcon(rt, icon);
            DestroyIcon(icon);
            list->Release();
            return bmp;
        }
        list->Release();
    }

    // 退化路径：直接取 32x32 大图标
    sfi = {};
    if (SHGetFileInfoW(path.c_str(), FILE_ATTRIBUTE_NORMAL, &sfi, sizeof(sfi),
                       SHGFI_ICON | SHGFI_LARGEICON | (exists ? 0 : SHGFI_USEFILEATTRIBUTES))) {
        ID2D1Bitmap* bmp = FromHIcon(rt, sfi.hIcon);
        if (sfi.hIcon) DestroyIcon(sfi.hIcon);
        return bmp;
    }
    return nullptr;
}

ID2D1Bitmap* IconCache::LoadBySpec(ID2D1RenderTarget* rt, const std::wstring& spec) {
    std::wstring file = spec;
    int index = 0;

    // 支持 "C:\path\app.exe,2" 形式
    size_t comma = spec.find_last_of(L',');
    if (comma != std::wstring::npos && comma + 1 < spec.size()) {
        bool numeric = true;
        for (size_t i = comma + 1; i < spec.size(); ++i) {
            if (!iswdigit(spec[i])) { numeric = false; break; }
        }
        if (numeric) {
            file = spec.substr(0, comma);
            index = _wtoi(spec.c_str() + comma + 1);
        }
    }

    file = Trim(ExpandEnv(file));
    if (file.empty()) return nullptr;
    std::wstring ext = LowerExt(file);

    if (ext == L".ico") {
        HICON icon = (HICON)LoadImageW(nullptr, file.c_str(), IMAGE_ICON, kIconPixels, kIconPixels,
                                       LR_LOADFROMFILE);
        if (icon) {
            ID2D1Bitmap* bmp = FromHIcon(rt, icon);
            DestroyIcon(icon);
            if (bmp) return bmp;
        }
    } else if (ext == L".png" || ext == L".bmp" || ext == L".jpg" || ext == L".jpeg" ||
               ext == L".gif") {
        if (ID2D1Bitmap* bmp = FromImageFile(rt, file)) return bmp;
    } else if (ext == L".exe" || ext == L".dll" || ext == L".cpl" || ext == L".msc") {
        HICON large = nullptr;
        if (ExtractIconExW(file.c_str(), index, &large, nullptr, 1) > 0 && large) {
            ID2D1Bitmap* bmp = FromHIcon(rt, large);
            DestroyIcon(large);
            if (bmp) return bmp;
        }
    }

    return FromShell(rt, file);
}

ID2D1Bitmap* IconCache::GetBySpec(ID2D1RenderTarget* rt, const std::wstring& spec) {
    if (!rt || spec.empty()) return nullptr;
    std::wstring key = L"spec|" + spec;
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second.Get();
    ID2D1Bitmap* bmp = LoadBySpec(rt, spec);
    cache_[key] = bmp;
    return bmp;
}

ID2D1Bitmap* IconCache::Get(ID2D1RenderTarget* rt, const MenuItem& item) {
    if (!rt) return nullptr;

    std::wstring spec = Trim(item.icon);
    if (spec.empty()) {
        // 未显式配置图标时：程序类用目标路径推断，网址/命令不推断
        if (item.type == kItemApp) spec = Trim(item.path);
    }
    if (spec.empty()) return nullptr;

    std::wstring key = spec + L"|" + std::to_wstring(item.type);
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second.Get();

    ID2D1Bitmap* bmp = LoadBySpec(rt, spec);
    if (!bmp && item.type == kItemApp && spec != item.path) {
        bmp = FromShell(rt, ExpandEnv(item.path));
    }
    cache_[key] = bmp;  // 允许缓存空结果，避免反复访问磁盘
    return bmp;
}
