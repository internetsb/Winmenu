# WinMenu 快捷工具箱

Windows 快捷菜单程序。支持程序、文件、文件夹、网址、命令的快速启动，支持分栏管理、拖放添加、热键唤起、开机自启。

## 运行环境

Windows 10 1607 及以上（x64） 

## 快速开始

1. 双击 `WinMenu.exe`，程序常驻托盘，默认热键 **Ctrl+Alt+Space** 唤起工具箱。
2. 首次运行会在 `%APPDATA%\WinMenu\config.json` 生成默认配置（含四个示例分栏）。
3. 单击界面右上角齿轮按钮打开设置窗口。

### 界面截图

![截图](ui.jpg)

## 构建脚本

依赖：Visual Studio 2019 / 2022 或更高版本，安装「使用 C++ 的桌面开发」工作负载（含 MSVC x64 工具集与 Windows SDK）。

压缩加壳为可选步骤：需要 [UPX](https://upx.github.io/) 3.9 以上版本。

```bat
build.bat          :: 编译 -> UPX 压缩 -> 输出 dist\WinMenu.exe
build.bat nopack   :: 跳过 UPX 压缩
build.bat clean    :: 清理 build 与 dist
```

构建流程共四步：资源编译 → 编译链接 → UPX 加壳（可选） → 输出。

`vcvars64.bat` 通过 `vswhere.exe` 或 `VCINSTALLDIR` 环境变量定位

`upx` 通过 PATH 或项目内 `tools\upx\upx.exe` 定位，命令为 `upx --best --lzma`

构建使用 `/MT` 静态 CRT、`/O2` 优化、`/utf-8` 源字符集，链接 `d2d1 / dwrite / windowscodecs / dwmapi / comctl32` 等系统库。

## 目录结构

```
Winmenu/
├── build.bat            构建脚本（MSVC）
├── src/
│   ├── main.cpp         进程入口、单实例、托盘、全局热键
│   ├── launcher.*       主面板：Direct2D 渲染、布局、输入、动画
│   ├── settings.*       设置窗口：分栏/菜单项可视化编辑
│   ├── textlayout.*     DirectWrite 文本布局缓存（逐帧复用）
│   ├── config.*         配置模型、默认值、读写、热键解析
│   ├── json.*           轻量 JSON DOM（解析 + 序列化）
│   ├── theme.*          主题预设与颜色解析
│   ├── icons.*          图标提取与缓存（ICO/PNG/EXE/DLL/Shell）
│   ├── shell.*          菜单项执行、开机自启注册
│   ├── util.*           字符串/路径/文件/日志工具
│   ├── app.rc/.manifest 资源、DPI 与控件版本声明
│   └── app.ico          应用图标
├── build/               构建中间产物               
└── dist/WinMenu.exe     最终exe
```