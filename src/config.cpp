#include "config.h"

#include <algorithm>
#include <cwctype>

#include "json.h"
#include "util.h"

namespace {

struct KeyName {
    const wchar_t* name;
    UINT vk;
};

const KeyName kKeyNames[] = {
    {L"SPACE", VK_SPACE},        {L"ENTER", VK_RETURN},      {L"RETURN", VK_RETURN},
    {L"TAB", VK_TAB},            {L"ESC", VK_ESCAPE},        {L"ESCAPE", VK_ESCAPE},
    {L"BACKSPACE", VK_BACK},     {L"DELETE", VK_DELETE},     {L"INSERT", VK_INSERT},
    {L"HOME", VK_HOME},          {L"END", VK_END},           {L"PGUP", VK_PRIOR},
    {L"PAGEDOWN", VK_NEXT},      {L"PGDN", VK_NEXT},         {L"UP", VK_UP},
    {L"DOWN", VK_DOWN},          {L"LEFT", VK_LEFT},         {L"RIGHT", VK_RIGHT},
    {L"MINUS", VK_OEM_MINUS},    {L"EQUAL", VK_OEM_PLUS},    {L"COMMA", VK_OEM_COMMA},
    {L"PERIOD", VK_OEM_PERIOD},  {L"SLASH", VK_OEM_2},       {L"BACKTICK", VK_OEM_3},
    {L"SEMICOLON", VK_OEM_1},    {L"QUOTE", VK_OEM_7},       {L"LBRACKET", VK_OEM_4},
    {L"RBRACKET", VK_OEM_6},     {L"BACKSLASH", VK_OEM_5},
};

MenuItem MakeItem(const wchar_t* name, const wchar_t* path, int type = kItemApp,
                  const wchar_t* args = L"") {
    MenuItem it;
    it.name = name;
    it.path = path;
    it.type = type;
    it.args = args;
    return it;
}

Json ItemToJson(const MenuItem& it) {
    Json o = Json::MakeObject();
    o.SetString(L"name", it.name);
    o.SetNumber(L"type", it.type);
    o.SetString(L"path", it.path);
    o.SetString(L"args", it.args);
    o.SetString(L"cwd", it.cwd);
    o.SetString(L"icon", it.icon);
    o.SetBool(L"admin", it.admin);
    return o;
}

MenuItem ItemFromJson(const Json& o) {
    MenuItem it;
    it.name = o.Str(L"name");
    it.path = o.Str(L"path");
    it.args = o.Str(L"args");
    it.cwd = o.Str(L"cwd");
    it.icon = o.Str(L"icon");
    it.type = (int)o.Num(L"type", kItemApp);
    it.admin = o.Bool(L"admin", false);
    if (it.type < kItemApp || it.type > kItemCmd) it.type = kItemApp;
    if (it.name.empty()) it.name = PathRemoveExt(PathFileName(it.path));
    return it;
}

}  // namespace

AppConfig DefaultConfig() {
    AppConfig c;
    c.hotkey = L"Ctrl+Alt+Space";
    c.theme = L"dark";
    c.opacity = 1.0f;

    Section common;
    common.title = L"常用";
    common.items.push_back(MakeItem(L"文件资源管理器", L"explorer.exe"));
    common.items.push_back(MakeItem(L"记事本", L"notepad.exe"));
    common.items.push_back(MakeItem(L"计算器", L"calc.exe"));
    common.items.push_back(MakeItem(L"命令提示符", L"cmd.exe"));
    common.items.push_back(MakeItem(L"PowerShell", L"powershell.exe"));

    Section sys;
    sys.title = L"系统工具";
    sys.items.push_back(MakeItem(L"任务管理器", L"taskmgr.exe"));
    sys.items.push_back(MakeItem(L"控制面板", L"control.exe"));
    sys.items.push_back(MakeItem(L"注册表编辑器", L"regedit.exe"));
    sys.items.push_back(MakeItem(L"服务", L"services.msc"));
    sys.items.push_back(MakeItem(L"设备管理器", L"devmgmt.msc"));
    sys.items.push_back(MakeItem(L"磁盘清理", L"cleanmgr.exe"));
    sys.items.push_back(MakeItem(L"系统信息", L"msinfo32.exe"));

    Section places;
    places.title = L"我的位置";
    places.items.push_back(MakeItem(L"桌面", L"%USERPROFILE%\\Desktop"));
    places.items.push_back(MakeItem(L"下载", L"%USERPROFILE%\\Downloads"));
    places.items.push_back(MakeItem(L"文档", L"%USERPROFILE%\\Documents"));
    places.items.push_back(MakeItem(L"图片", L"%USERPROFILE%\\Pictures"));

    Section web;
    web.title = L"网络";
    web.items.push_back(MakeItem(L"百度", L"https://www.baidu.com", kItemUrl));
    web.items.push_back(MakeItem(L"必应", L"https://cn.bing.com", kItemUrl));
    web.items.push_back(MakeItem(L"GitHub", L"https://github.com", kItemUrl));

    c.sections = {common, sys, places, web};
    return c;
}

bool LoadConfig(const std::wstring& path, AppConfig* cfg, std::wstring* err) {
    if (!cfg) {
        if (err) *err = L"配置目标为空";
        return false;
    }

    std::string raw;
    TextFileReadResult readResult = ReadTextFile(path, &raw);
    if (readResult == TextFileReadResult::NotFound) {
        *cfg = DefaultConfig();
        if (!SaveConfig(path, *cfg)) {
            if (err) *err = L"配置文件不存在，已载入默认配置，但无法写入配置文件";
            return false;
        }
        return true;
    }
    if (readResult != TextFileReadResult::Ok) {
        if (err) *err = L"读取配置文件失败或文件超过 64 MiB；原文件已保留，未写入默认配置";
        *cfg = DefaultConfig();
        return false;
    }

    std::wstring parseErr;
    Json root = Json::Parse(Utf8ToWide(raw), &parseErr);
    if (!root.IsObject()) {
        if (err) *err = parseErr.empty() ? L"配置文件根节点不是对象" : parseErr;
        *cfg = DefaultConfig();
        return false;
    }

    AppConfig c;
    c.hotkey = root.Str(L"hotkey", c.hotkey);
    c.theme = root.Str(L"theme", c.theme);
    c.fontFamily = root.Str(L"fontFamily", c.fontFamily);
    c.fontSize = (float)root.Num(L"fontSize", c.fontSize);
    c.width = (int)root.Num(L"width", c.width);
    c.height = (int)root.Num(L"height", c.height);
    c.sidebarWidth = (int)root.Num(L"sidebarWidth", c.sidebarWidth);
    c.startPosition = root.Str(L"startPosition", c.startPosition);
    c.startX = (int)root.Num(L"startX", c.startX);
    c.startY = (int)root.Num(L"startY", c.startY);
    c.opacity = (float)root.Num(L"opacity", c.opacity);
    c.showHint = root.Bool(L"showHint", c.showHint);

    if (const Json* custom = root.Find(L"themeCustom")) {
        c.themeBg = custom->Str(L"background");
        c.themeSurface = custom->Str(L"surface");
        c.themeAccent = custom->Str(L"accent");
        c.themeText = custom->Str(L"text");
    }

    if (const Json* secs = root.Array(L"sections")) {
        for (const Json& s : secs->Items()) {
            Section sec;
            sec.title = s.Str(L"title");
            if (const Json* items = s.Array(L"items")) {
                for (const Json& i : items->Items()) {
                    MenuItem it = ItemFromJson(i);
                    if (!it.path.empty() || !it.name.empty()) sec.items.push_back(it);
                }
            }
            if (sec.title.empty() && sec.items.empty()) continue;
            c.sections.push_back(sec);
        }
    }
    if (c.sections.empty()) c.sections = DefaultConfig().sections;

    // 数值合法性收敛
    if (c.width < 420) c.width = 420;
    if (c.width > 1600) c.width = 1600;
    if (c.height != 0) {
        if (c.height < 240) c.height = 240;
        if (c.height > 1400) c.height = 1400;
    }
    if (c.sidebarWidth < 120) c.sidebarWidth = 120;
    if (c.sidebarWidth > 360) c.sidebarWidth = 360;
    if (c.startPosition != L"cursor" && c.startPosition != L"custom" &&
        c.startPosition != L"right") {
        c.startPosition = L"center";
    }
    if (c.opacity < 0.4f) c.opacity = 0.4f;
    if (c.opacity > 1.0f) c.opacity = 1.0f;
    if (c.fontSize < 11.0f) c.fontSize = 11.0f;
    if (c.fontSize > 22.0f) c.fontSize = 22.0f;

    *cfg = c;
    return true;
}

bool SaveConfig(const std::wstring& path, const AppConfig& cfg) {
    Json root = Json::MakeObject();
    root.SetNumber(L"version", 1);
    root.SetString(L"hotkey", cfg.hotkey);
    root.SetString(L"theme", cfg.theme);
    root.SetString(L"fontFamily", cfg.fontFamily);
    root.SetNumber(L"fontSize", cfg.fontSize);
    root.SetNumber(L"width", cfg.width);
    root.SetNumber(L"height", cfg.height);
    root.SetNumber(L"sidebarWidth", cfg.sidebarWidth);
    root.SetString(L"startPosition", cfg.startPosition);
    root.SetNumber(L"startX", cfg.startX);
    root.SetNumber(L"startY", cfg.startY);
    root.SetNumber(L"opacity", cfg.opacity);
    root.SetBool(L"showHint", cfg.showHint);

    if (!cfg.themeBg.empty() || !cfg.themeSurface.empty() || !cfg.themeAccent.empty() ||
        !cfg.themeText.empty()) {
        Json custom = Json::MakeObject();
        if (!cfg.themeBg.empty()) custom.SetString(L"background", cfg.themeBg);
        if (!cfg.themeSurface.empty()) custom.SetString(L"surface", cfg.themeSurface);
        if (!cfg.themeAccent.empty()) custom.SetString(L"accent", cfg.themeAccent);
        if (!cfg.themeText.empty()) custom.SetString(L"text", cfg.themeText);
        root.Set(L"themeCustom", custom);
    }

    Json sections = Json::MakeArray();
    for (const Section& s : cfg.sections) {
        Json so = Json::MakeObject();
        so.SetString(L"title", s.title);
        Json items = Json::MakeArray();
        for (const MenuItem& it : s.items) items.Push(ItemToJson(it));
        so.Set(L"items", items);
        sections.Push(so);
    }
    root.Set(L"sections", sections);

    return WriteTextFile(path, WideToUtf8(root.Dump(2)) + "\r\n");
}

bool ParseHotkey(const std::wstring& text, UINT* mods, UINT* vk) {
    UINT m = 0;
    UINT key = 0;
    std::wstring token;
    std::vector<std::wstring> tokens;
    for (wchar_t c : text) {
        if (c == L'+') {
            tokens.push_back(Trim(token));
            token.clear();
        } else {
            token += c;
        }
    }
    tokens.push_back(Trim(token));

    for (const std::wstring& raw : tokens) {
        if (raw.empty()) return false;
        std::wstring t = ToLower(raw);
        if (t == L"ctrl" || t == L"control") { m |= MOD_CONTROL; continue; }
        if (t == L"alt") { m |= MOD_ALT; continue; }
        if (t == L"shift") { m |= MOD_SHIFT; continue; }
        if (t == L"win" || t == L"super" || t == L"cmd") { m |= MOD_WIN; continue; }

        UINT found = 0;
        if (t.size() == 1) {
            wchar_t c = t[0];
            if (c >= L'a' && c <= L'z') found = (UINT)(c - L'a' + 'A');
            else if (c >= L'0' && c <= L'9') found = (UINT)c;
        }
        if (!found && t.size() >= 2 && t[0] == L'f') {
            int n = _wtoi(t.c_str() + 1);
            if (n >= 1 && n <= 24) found = VK_F1 + (UINT)(n - 1);
        }
        if (!found) {
            for (const KeyName& kn : kKeyNames) {
                if (t == ToLower(kn.name)) { found = kn.vk; break; }
            }
        }
        if (!found) return false;
        if (key != 0) return false;  // 只允许一个主键
        key = found;
    }

    if (key == 0) return false;
    // 无修饰键时拒绝注册，避免吞掉系统按键
    if (m == 0) return false;
    *mods = m;
    *vk = key;
    return true;
}

namespace {
const wchar_t* KeyDisplayName(UINT vk) {
    switch (vk) {
        case VK_SPACE: return L"Space";
        case VK_RETURN: return L"Enter";
        case VK_TAB: return L"Tab";
        case VK_ESCAPE: return L"Esc";
        case VK_BACK: return L"Backspace";
        case VK_DELETE: return L"Delete";
        case VK_INSERT: return L"Insert";
        case VK_HOME: return L"Home";
        case VK_END: return L"End";
        case VK_PRIOR: return L"PgUp";
        case VK_NEXT: return L"PgDn";
        case VK_UP: return L"Up";
        case VK_DOWN: return L"Down";
        case VK_LEFT: return L"Left";
        case VK_RIGHT: return L"Right";
        case VK_OEM_MINUS: return L"-";
        case VK_OEM_PLUS: return L"=";
        case VK_OEM_COMMA: return L",";
        case VK_OEM_PERIOD: return L".";
        case VK_OEM_2: return L"/";
        default: return nullptr;
    }
}
}  // namespace

std::wstring FormatHotkey(UINT mods, UINT vk) {
    std::wstring s;
    if (mods & MOD_CONTROL) s += L"Ctrl+";
    if (mods & MOD_ALT) s += L"Alt+";
    if (mods & MOD_SHIFT) s += L"Shift+";
    if (mods & MOD_WIN) s += L"Win+";

    if (vk >= 'A' && vk <= 'Z') {
        s += (wchar_t)vk;
    } else if (vk >= '0' && vk <= '9') {
        s += (wchar_t)vk;
    } else if (vk >= VK_F1 && vk <= VK_F24) {
        s += L"F" + std::to_wstring(vk - VK_F1 + 1);
    } else if (const wchar_t* name = KeyDisplayName(vk)) {
        s += name;
    } else {
        for (const KeyName& kn : kKeyNames) {
            if (kn.vk == vk) {
                std::wstring n = kn.name;
                for (auto& ch : n) ch = (wchar_t)towupper(ch);
                s += n;
                break;
            }
        }
    }
    return s;
}

bool ConfigEquals(const AppConfig& a, const AppConfig& b) {
    auto itemEq = [](const MenuItem& x, const MenuItem& y) {
        return x.name == y.name && x.path == y.path && x.args == y.args && x.cwd == y.cwd &&
               x.icon == y.icon && x.type == y.type && x.admin == y.admin;
    };
    if (a.hotkey != b.hotkey || a.theme != b.theme || a.themeBg != b.themeBg ||
        a.themeSurface != b.themeSurface || a.themeAccent != b.themeAccent ||
        a.themeText != b.themeText || a.fontFamily != b.fontFamily ||
        a.fontSize != b.fontSize || a.width != b.width || a.height != b.height ||
        a.sidebarWidth != b.sidebarWidth || a.startPosition != b.startPosition ||
        a.startX != b.startX || a.startY != b.startY || a.opacity != b.opacity ||
        a.showHint != b.showHint || a.autoStart != b.autoStart) {
        return false;
    }
    if (a.sections.size() != b.sections.size()) return false;
    for (size_t i = 0; i < a.sections.size(); ++i) {
        if (a.sections[i].title != b.sections[i].title) return false;
        const auto& ia = a.sections[i].items;
        const auto& ib = b.sections[i].items;
        if (ia.size() != ib.size()) return false;
        for (size_t k = 0; k < ia.size(); ++k) {
            if (!itemEq(ia[k], ib[k])) return false;
        }
    }
    return true;
}

std::wstring ItemTypeName(int type) {
    switch (type) {
        case kItemUrl: return L"网址";
        case kItemCmd: return L"命令";
        default: return L"程序/文件";
    }
}
