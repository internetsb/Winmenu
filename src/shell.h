// shell.h —— 菜单项执行层
#pragma once

#include <windows.h>

#include <string>

#include "config.h"

// 执行菜单项。失败返回 false 并填写 err（可用于提示）。
bool LaunchItem(const MenuItem& item, std::wstring* err = nullptr);

// 在文件资源管理器中选中目标路径，不打开目标本身。
bool RevealPath(const std::wstring& path, std::wstring* err = nullptr);

// 开机自启注册项（HKCU\...\Run）
bool SetAutoStart(bool enable, const std::wstring& exePath);
bool GetAutoStart(std::wstring* exePath);
