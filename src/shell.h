// shell.h —— 菜单项执行层
#pragma once

#include <windows.h>

#include <string>

#include "config.h"

// 执行菜单项。失败返回 false 并填写 err（可用于提示）。
bool LaunchItem(const MenuItem& item, std::wstring* err = nullptr);

// 用资源管理器打开某个路径（文件选中/目录进入）
bool RevealPath(const std::wstring& path);

// 开机自启注册项（HKCU\...\Run）
bool SetAutoStart(bool enable, const std::wstring& exePath);
bool GetAutoStart(std::wstring* exePath);
