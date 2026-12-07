// main.cpp —— 进程入口：单实例、托盘、全局热键、配置热重载
#include <windows.h>

#include <commctrl.h>
#include <shellapi.h>

#include <memory>
#include <string>

#include "config.h"
#include "launcher.h"
#include "settings.h"
#include "shell.h"
#include "util.h"

namespace {

const wchar_t kHostClass[] = L"WinMenuHost";
const wchar_t kMutexName[] = L"WinMenu.SingleInstance.v1";
const UINT kTrayMsg = WM_APP + 100;
const UINT kActivateMsgId = 0;  // 运行时注册

enum : int {
    kTrayShow = 2001,
    kTraySettings = 2002,
    kTrayReload = 2003,
    kTrayOpenConfig = 2004,
    kTrayExit = 2005,
};

struct App {
    HINSTANCE inst = nullptr;
    AppConfig cfg;
    std::unique_ptr<Launcher> launcher;
    std::unique_ptr<SettingsWindow> settings;
    HWND host = nullptr;
    NOTIFYICONDATAW nid{};
    bool trayAdded = false;
    UINT activateMsg = 0;
};

App g_app;

void UpdateTrayTip() {
    if (!g_app.trayAdded) return;
    wcscpy_s(g_app.nid.szTip, L"WinMenu 快捷工具箱");
    Shell_NotifyIconW(NIM_MODIFY, &g_app.nid);
}

void ApplyHotkey() {
    UnregisterHotKey(g_app.host, 1);
    UINT mods = 0, vk = 0;
    if (!ParseHotkey(g_app.cfg.hotkey, &mods, &vk)) {
        MessageBoxW(nullptr,
                    L"配置中的热键格式无效，已回退为 Ctrl+Alt+Space。\n请在设置中修改。",
                    L"WinMenu", MB_ICONWARNING | MB_OK);
        g_app.cfg.hotkey = L"Ctrl+Alt+Space";
        mods = MOD_CONTROL | MOD_ALT;
        vk = VK_SPACE;
    }
    if (!RegisterHotKey(g_app.host, 1, mods | MOD_NOREPEAT, vk)) {
        std::wstring msg = L"无法注册全局热键 " + g_app.cfg.hotkey +
                           L"，可能已被其他程序占用。\n可通过托盘菜单打开工具箱。";
        MessageBoxW(nullptr, msg.c_str(), L"WinMenu", MB_ICONWARNING | MB_OK);
    }
}

void ReloadConfig() {
    std::wstring err;
    if (!LoadConfig(GetConfigPath(), &g_app.cfg, &err)) {
        std::wstring msg = L"配置文件解析失败：" + err + L"\n已临时使用默认配置。";
        MessageBoxW(nullptr, msg.c_str(), L"WinMenu", MB_ICONWARNING | MB_OK);
    }
    g_app.launcher->ApplyConfig();
    ApplyHotkey();
    UpdateTrayTip();
}

void ShowTrayMenu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, kTrayShow, L"打开工具箱");
    AppendMenuW(menu, MF_STRING, kTraySettings, L"设置…");
    AppendMenuW(menu, MF_STRING, kTrayReload, L"重载配置");
    AppendMenuW(menu, MF_STRING, kTrayOpenConfig, L"打开配置文件");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTrayExit, L"退出");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(g_app.host);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, g_app.host, nullptr);
    PostMessageW(g_app.host, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

void OpenSettings() {
    g_app.settings->Show(g_app.host);
}

LRESULT CALLBACK HostProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g_app.activateMsg && g_app.activateMsg != 0) {
        g_app.launcher->ShowMenu();
        return 0;
    }
    switch (msg) {
        case WM_HOTKEY:
            if (wp == 1) g_app.launcher->Toggle();
            return 0;

        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case kTrayShow: g_app.launcher->ShowMenu(); return 0;
                case kTraySettings: OpenSettings(); return 0;
                case kTrayReload:
                    if (g_app.settings && !g_app.settings->ConfirmClose()) return 0;
                    ReloadConfig();
                    return 0;
                case kTrayOpenConfig: {
                    std::wstring path = GetConfigPath();
                    if (!FileExists(path)) SaveConfig(path, g_app.cfg);
                    ShellExecuteW(nullptr, L"open", L"notepad.exe", path.c_str(), nullptr,
                                  SW_SHOWNORMAL);
                    return 0;
                }
                case kTrayExit:
                    if (g_app.settings && !g_app.settings->ConfirmClose()) return 0;
                    DestroyWindow(h);
                    return 0;
                default: break;
            }
            break;

        case kTrayMsg:
            switch (LOWORD(lp)) {
                case WM_LBUTTONUP:
                    g_app.launcher->ShowMenu();
                    return 0;
                case WM_RBUTTONUP:
                    ShowTrayMenu();
                    return 0;
                default: break;
            }
            return 0;

        case WM_DESTROY:
            if (g_app.trayAdded) {
                Shell_NotifyIconW(NIM_DELETE, &g_app.nid);
                g_app.trayAdded = false;
            }
            UnregisterHotKey(h, 1);
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

bool CreateHost(HINSTANCE inst) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = HostProc;
    wc.hInstance = inst;
    wc.lpszClassName = kHostClass;
    RegisterClassExW(&wc);
    g_app.host = CreateWindowExW(0, kHostClass, L"WinMenuHost", WS_POPUP, 0, 0, 0, 0, nullptr,
                                 nullptr, inst, nullptr);
    return g_app.host != nullptr;
}

bool CreateTray(HINSTANCE inst) {
    NOTIFYICONDATAW& nid = g_app.nid;
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_app.host;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = kTrayMsg;
    nid.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wcscpy_s(nid.szTip, L"WinMenu 快捷工具箱");
    g_app.trayAdded = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
    if (g_app.trayAdded) {
        nid.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid);
    }
    return g_app.trayAdded;
}

}  // namespace

int APIENTRY wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    // 单实例：已运行则广播消息唤起并退出
    HANDLE mutex = CreateMutexW(nullptr, TRUE, kMutexName);
    bool alreadyRunning = (mutex != nullptr && GetLastError() == ERROR_ALREADY_EXISTS);

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    InitCommonControlsEx(&(INITCOMMONCONTROLSEX{sizeof(INITCOMMONCONTROLSEX),
                                                 ICC_STANDARD_CLASSES | ICC_BAR_CLASSES}));

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring capturePath, action;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--capture" && i + 1 < argc) {
            capturePath = argv[++i];
            action = L"capture";
        } else if (a == L"--show") {
            action = L"show";
        } else if (a == L"--settings") {
            action = L"settings";
        } else if (a == L"--pinned") {
            action = L"pinned";
        }
    }
    if (argv) LocalFree(argv);

    g_app.activateMsg = RegisterWindowMessageW(L"WinMenu.Activate");
    if (alreadyRunning && action.empty()) {
        PostMessageW(HWND_BROADCAST, g_app.activateMsg, 0, 0);
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    g_app.inst = inst;
    std::wstring err;
    if (!LoadConfig(GetConfigPath(), &g_app.cfg, &err)) {
        Logf(L"Config load failed: %s", err.c_str());
        if (action != L"capture") {
            std::wstring msg = L"读取配置失败，已在内存中使用默认配置；原文件未修改。\n" + err;
            MessageBoxW(nullptr, msg.c_str(), L"WinMenu 配置", MB_ICONWARNING | MB_OK);
        }
    }

    g_app.launcher = std::make_unique<Launcher>();
    if (!g_app.launcher->Create(inst, &g_app.cfg)) {
        MessageBoxW(nullptr, L"Direct2D 初始化失败，无法启动界面。", L"WinMenu", MB_ICONERROR | MB_OK);
        return 1;
    }
    g_app.launcher->SetSettingsCallback([](int section, int item, bool focusTitle) {
        g_app.settings->ShowWithSelection(g_app.host, section, item, focusTitle);
    });

    if (action == L"capture") {
        bool ok = g_app.launcher->CaptureToPng(capturePath);
        g_app.launcher->Destroy();
        CoUninitialize();
        if (mutex) CloseHandle(mutex);
        return ok ? 0 : 2;
    }

    g_app.settings = std::make_unique<SettingsWindow>();
    g_app.settings->Create(inst, &g_app.cfg);
    g_app.settings->SetApplyCallback([] {
        g_app.launcher->ApplyConfig();
        ApplyHotkey();
    });

    if (!CreateHost(inst)) return 1;
    CreateTray(inst);
    ApplyHotkey();
    UpdateTrayTip();

    if (action == L"pinned") {
        g_app.launcher->SetPinned(true);
        g_app.launcher->ShowMenu();
    } else if (action == L"show") {
        g_app.launcher->ShowMenu();
    } else if (action == L"settings") {
        OpenSettings();
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (g_app.settings && g_app.settings->IsVisible() &&
            IsDialogMessageW(g_app.settings->Hwnd(), &msg)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_app.settings.reset();
    g_app.launcher.reset();
    CoUninitialize();
    if (mutex) CloseHandle(mutex);
    return 0;
}
