#include "util.h"

#include <shlobj.h>
#include <cstdarg>
#include <cstdio>

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string WideToUtf8(const std::wstring& s) {
    if (s.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string a((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &a[0], n, nullptr, nullptr);
    return a;
}

TextFileReadResult ReadTextFile(const std::wstring& path, std::string* out) {
    if (!out) return TextFileReadResult::Error;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD ec = GetLastError();
        return ec == ERROR_FILE_NOT_FOUND || ec == ERROR_PATH_NOT_FOUND
                   ? TextFileReadResult::NotFound
                   : TextFileReadResult::Error;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size) || size.QuadPart < 0 || size.QuadPart > (64LL << 20)) {
        CloseHandle(h);
        return TextFileReadResult::Error;
    }
    std::string data((size_t)size.QuadPart, '\0');
    DWORD read = 0;
    if (!data.empty()) {
        if (!ReadFile(h, &data[0], (DWORD)data.size(), &read, nullptr) || read != data.size()) {
            CloseHandle(h);
            return TextFileReadResult::Error;
        }
    }
    CloseHandle(h);
    data.resize(read);
    // 去掉 UTF-8 BOM
    if (data.size() >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB &&
        (unsigned char)data[2] == 0xBF) {
        data.erase(0, 3);
    }
    *out = std::move(data);
    return TextFileReadResult::Ok;
}

bool WriteTextFile(const std::wstring& path, const std::string& data) {
    // 确保目标目录存在（首次运行 %APPDATA%\WinMenu 可能尚未创建）
    size_t sep = path.find_last_of(L"\\/");
    if (sep != std::wstring::npos) {
        std::wstring dir = path.substr(0, sep);
        if (!dir.empty() && GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES) {
            SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
        }
    }

    // 先写临时文件再替换，避免写入中断导致配置损坏
    std::wstring tmp = path + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = WriteFile(h, data.data(), (DWORD)data.size(), &written, nullptr);
    CloseHandle(h);
    if (!ok || written != data.size()) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

bool FileExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES;
}

std::wstring GetModulePath() {
    std::wstring path(32768, L'\0');
    DWORD n = GetModuleFileNameW(nullptr, &path[0], (DWORD)path.size());
    if (n == 0 || n >= path.size()) return std::wstring();
    path.resize(n);
    return path;
}

std::wstring GetModuleDir() {
    std::wstring p = GetModulePath();
    size_t pos = p.find_last_of(L"\\/");
    return pos == std::wstring::npos ? p : p.substr(0, pos);
}

std::wstring GetAppDataDir() {
    PWSTR roaming = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming))) {
        dir = roaming;
        CoTaskMemFree(roaming);
    }
    if (dir.empty()) dir = GetModuleDir();
    dir += L"\\WinMenu";
    return dir;
}

std::wstring GetConfigPath() {
    // 显式路径覆盖用于受控部署/隔离测试；其次支持绿色版 exe 同目录配置。
    wchar_t overridePath[32768]{};
    DWORD n = GetEnvironmentVariableW(L"WINMENU_CONFIG_PATH", overridePath,
                                      (DWORD)(sizeof(overridePath) / sizeof(overridePath[0])));
    if (n > 0 && n < sizeof(overridePath) / sizeof(overridePath[0])) return overridePath;

    std::wstring portable = GetModuleDir() + L"\\config.json";
    if (FileExists(portable)) return portable;
    return GetAppDataDir() + L"\\config.json";
}

std::wstring PathFileName(const std::wstring& p) {
    size_t pos = p.find_last_of(L"\\/");
    return pos == std::wstring::npos ? p : p.substr(pos + 1);
}

std::wstring PathRemoveExt(const std::wstring& p) {
    size_t dot = p.find_last_of(L'.');
    size_t sep = p.find_last_of(L"\\/");
    if (dot == std::wstring::npos || (sep != std::wstring::npos && dot < sep)) return p;
    return p.substr(0, dot);
}

std::wstring ExpandEnv(const std::wstring& s) {
    if (s.find(L'%') == std::wstring::npos) return s;
    wchar_t buf[4096]{};
    DWORD n = ExpandEnvironmentStringsW(s.c_str(), buf, 4096);
    if (n == 0 || n > 4096) return s;
    return buf;
}

std::wstring Trim(const std::wstring& s) {
    size_t b = s.find_first_not_of(L" \t\r\n");
    if (b == std::wstring::npos) return std::wstring();
    size_t e = s.find_last_not_of(L" \t\r\n");
    return s.substr(b, e - b + 1);
}

std::wstring ToLower(const std::wstring& s) {
    std::wstring r = s;
    if (!r.empty()) CharLowerBuffW(&r[0], (DWORD)r.size());
    return r;
}

bool ContainsNoCase(const std::wstring& haystack, const std::wstring& needle) {
    if (needle.empty()) return true;
    return ToLower(haystack).find(ToLower(needle)) != std::wstring::npos;
}

HBRUSH CreateSolidBrushFromColor(COLORREF c) { return CreateSolidBrush(c); }

HFONT CreateUiFont(const std::wstring& family, int px, bool bold) {
    LOGFONTW lf{};
    lf.lfHeight = -px;
    lf.lfWeight = bold ? FW_SEMIBOLD : FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcscpy_s(lf.lfFaceName, family.c_str());
    return CreateFontIndirectW(&lf);
}

void Logf(const wchar_t* fmt, ...) {
    wchar_t buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vswprintf_s(buf, 1024, fmt, ap);
    va_end(ap);

    wchar_t dir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, dir);
    std::wstring path = std::wstring(dir) + L"WinMenu.log";
    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        wchar_t line[1200];
        int n = swprintf_s(line, 1200, L"[%02d:%02d:%02d.%03d] %s\r\n", st.wHour, st.wMinute,
                           st.wSecond, st.wMilliseconds, buf);
        DWORD written = 0;
        if (n > 0) WriteFile(h, line, (DWORD)n * sizeof(wchar_t), &written, nullptr);
        CloseHandle(h);
    }
}
