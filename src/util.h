// util.h —— 通用工具：字符串编码、文件读写、路径与环境变量、DPI 换算
#pragma once

#include <windows.h>
#include <string>
#include <vector>

// 编码转换
std::wstring Utf8ToWide(const std::string& s);
std::string WideToUtf8(const std::wstring& s);

// 文件读写（UTF-8，不带 BOM）
enum class TextFileReadResult { Ok, NotFound, Error };
TextFileReadResult ReadTextFile(const std::wstring& path, std::string* out);
bool WriteTextFile(const std::wstring& path, const std::string& data);
bool FileExists(const std::wstring& path);

// 目录与路径
std::wstring GetModuleDir();                       // 可执行文件所在目录（不带尾部反斜杠）
std::wstring GetModulePath();                      // 当前可执行文件完整路径
std::wstring GetAppDataDir();                      // %APPDATA%\WinMenu
std::wstring GetConfigPath();                      // WINMENU_CONFIG_PATH 优先，其次绿色版 exe 同目录，再用 APPDATA
std::wstring PathFileName(const std::wstring& p);  // 取文件名部分
std::wstring PathRemoveExt(const std::wstring& p);
std::wstring ExpandEnv(const std::wstring& s);     // 展开 %VAR% 形式的环境变量

// 字符串处理（按 Unicode 码点安全的简单实现即可满足需求）
std::wstring Trim(const std::wstring& s);
std::wstring ToLower(const std::wstring& s);
bool ContainsNoCase(const std::wstring& haystack, const std::wstring& needle);

// DPI：DIP -> 物理像素
inline float DipToPx(float dip, UINT dpi) { return dip * (float)dpi / 96.0f; }

// 创建/销毁 GDI 画刷与字体的小工具
HBRUSH CreateSolidBrushFromColor(COLORREF c);
HFONT CreateUiFont(const std::wstring& family, int px, bool bold);

// 简易诊断日志：写入 %TEMP%\WinMenu.log，用于排查初始化失败
void Logf(const wchar_t* fmt, ...);
