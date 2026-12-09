#include "shell.h"

#include <shellapi.h>
#include <shlwapi.h>

#include "util.h"

namespace {

const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t kRunValue[] = L"WinMenu";

bool RunShellExecute(const std::wstring& file, const std::wstring& params, const std::wstring& dir,
                     const wchar_t* verb, std::wstring* err) {
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = verb;
    sei.lpFile = file.c_str();
    sei.lpParameters = params.empty() ? nullptr : params.c_str();
    sei.lpDirectory = dir.empty() ? nullptr : dir.c_str();
    sei.nShow = SW_SHOWNORMAL;

    if (!ShellExecuteExW(&sei)) {
        DWORD ec = GetLastError();
        if (err) {
            wchar_t buf[256];
            swprintf_s(buf, L"ShellExecuteEx 失败，错误码 %lu", ec);
            *err = buf;
        }
        return false;
    }
    if (sei.hProcess) CloseHandle(sei.hProcess);
    return true;
}

}  // namespace

bool LaunchItem(const MenuItem& item, std::wstring* err) {
    std::wstring path = Trim(ExpandEnv(item.path));
    std::wstring args = ExpandEnv(item.args);
    std::wstring cwd = Trim(ExpandEnv(item.cwd));

    if (path.empty()) {
        if (err) *err = L"未配置目标路径";
        return false;
    }

    if (item.type == kItemCmd) {
        // 命令行：交由 cmd.exe 解释，保留窗口以便查看输出
        std::wstring cmdline;
        if (!path.empty() && path.front() != L'"' && path.find(L' ') != std::wstring::npos) {
            cmdline = L"cmd.exe /c \"" + path + L"\"";
        } else {
            cmdline = L"cmd.exe /c " + path;
        }
        if (!args.empty()) cmdline += L" " + args;
        std::wstring mutableCmd = cmdline;
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        DWORD flags = CREATE_NEW_CONSOLE;
        if (!CreateProcessW(nullptr, &mutableCmd[0], nullptr, nullptr, FALSE, flags, nullptr,
                            cwd.empty() ? nullptr : cwd.c_str(), &si, &pi)) {
            if (err) *err = L"创建命令行进程失败";
            return false;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }

    const wchar_t* verb = item.admin ? L"runas" : L"open";
    if (item.type == kItemUrl) {
        return RunShellExecute(path, args, cwd, verb, err);
    }

    // 程序/文件/文件夹：交给 Shell 解析（支持 App Paths、.lnk、协议）
    return RunShellExecute(path, args, cwd, verb, err);
}

// 在文件资源管理器中选中目标，而不是打开目标本身。
// explorer /select 同时接受存在与不存在的路径，便于定位快捷方式失效的场景。
bool RevealPath(const std::wstring& path, std::wstring* err) {
    std::wstring p = Trim(ExpandEnv(path));
    if (p.empty()) {
        if (err) *err = L"该条目没有可定位的路径";
        return false;
    }

    // PathQuoteSpacesW 需要可写缓冲区；按路径长度动态分配，避免长路径截断。
    std::vector<wchar_t> quoted(p.size() + 4, L'\0');
    std::copy(p.begin(), p.end(), quoted.begin());
    PathQuoteSpacesW(quoted.data());
    return RunShellExecute(L"explorer.exe", L"/select," + std::wstring(quoted.data()), L"",
                           L"open", err);
}

bool SetAutoStart(bool enable, const std::wstring& exePath) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS) {
        return false;
    }
    LONG r;
    if (enable) {
        std::wstring quoted = L"\"" + exePath + L"\"";
        r = RegSetValueExW(key, kRunValue, 0, REG_SZ, (const BYTE*)quoted.c_str(),
                           (DWORD)((quoted.size() + 1) * sizeof(wchar_t)));
    } else {
        r = RegDeleteValueW(key, kRunValue);
        if (r == ERROR_FILE_NOT_FOUND) r = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return r == ERROR_SUCCESS;
}

bool GetAutoStart(std::wstring* exePath) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t buf[MAX_PATH * 2]{};
    DWORD size = sizeof(buf);
    DWORD type = 0;
    LONG r = RegQueryValueExW(key, kRunValue, nullptr, &type, (BYTE*)buf, &size);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS || type != REG_SZ) return false;
    std::wstring v = buf;
    if (v.size() >= 2 && v.front() == L'"' && v.back() == L'"') v = v.substr(1, v.size() - 2);
    if (exePath) *exePath = v;
    return true;
}
