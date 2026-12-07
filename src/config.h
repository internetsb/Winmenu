// config.h —— 配置数据模型与持久化
// 存储位置：exe 同目录 config.json（绿色版优先），否则 %APPDATA%\WinMenu\config.json
#pragma once

#include <windows.h>

#include <string>
#include <vector>

enum MenuItemType {
    kItemApp = 0,  // 程序 / 文件 / 文件夹
    kItemUrl = 1,  // 网址
    kItemCmd = 2,  // 命令行
};

struct MenuItem {
    std::wstring name;   // 显示名称
    std::wstring path;   // 目标路径 / 网址 / 命令行
    std::wstring args;   // 启动参数
    std::wstring cwd;    // 工作目录
    std::wstring icon;   // 图标来源（.ico/.exe/.dll/.png，可带 ,索引），空表示自动推断
    int type = kItemApp;
    bool admin = false;  // 以管理员身份运行
};

struct Section {
    std::wstring title;
    std::vector<MenuItem> items;
};

struct AppConfig {
    std::wstring hotkey = L"Ctrl+Alt+Space";
    std::wstring theme = L"dark";
    std::wstring themeBg;       // 覆盖色，空串表示不覆盖
    std::wstring themeSurface;
    std::wstring themeAccent;
    std::wstring themeText;
    std::wstring fontFamily = L"Microsoft YaHei UI";
    float fontSize = 14.0f;
    int width = 660;            // 窗口宽度（DIP）
    int height = 0;             // 窗口高度（DIP）；0 表示按内容自适应
    int sidebarWidth = 172;     // 分栏侧栏宽度（DIP），可拖拽调整
    std::wstring startPosition = L"center";  // center | cursor | right | custom
    int startX = 0;             // 启动左上角 X（DIP），仅 custom 生效
    int startY = 0;             // 启动左上角 Y（DIP），仅 custom 生效
    float opacity = 1.0f;       // 窗口不透明度（1.0 为完全不透明）
    bool showHint = true;       // 条目右侧显示路径提示
    bool autoStart = false;     // 按用户 Run 注册项状态同步，仅用于设置脏状态比较
    std::vector<Section> sections;
};

AppConfig DefaultConfig();

// 逐字段比较（含分栏与菜单项），用于判断设置窗口是否有未保存的修改
bool ConfigEquals(const AppConfig& a, const AppConfig& b);

// 读取配置；文件不存在时写入默认配置并返回 true
bool LoadConfig(const std::wstring& path, AppConfig* cfg, std::wstring* err);
bool SaveConfig(const std::wstring& path, const AppConfig& cfg);

// 热键字符串 <-> 修饰键/虚拟键（"Ctrl+Alt+Space" 形式）
bool ParseHotkey(const std::wstring& text, UINT* mods, UINT* vk);
std::wstring FormatHotkey(UINT mods, UINT vk);
std::wstring ItemTypeName(int type);
