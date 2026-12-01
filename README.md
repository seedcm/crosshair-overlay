# 准星助手 · Crosshair Overlay

一个专为 Windows 制作的轻量级屏幕准星。原生 Win32 / C++17 实现，单文件、无安装、无网络访问、不注入游戏进程。

- 托盘后台运行
- 右键托盘图标即可设置或退出
- 准星始终置顶、鼠标点击穿透、不抢占游戏焦点
- 6 种形状，颜色、大小、粗细、间隙、描边和透明度均可调整
- 支持多显示器，设置自动保存

## 下载

- [GitHub Releases](https://github.com/seedcm/crosshair-overlay/releases/latest)
- [Gitee 发行版](https://gitee.com/seedcm/crosshair-overlay/releases)
- 两个发布页都提供 Windows x64 压缩包和单文件 exe。
- 源码同时镜像在 [GitHub](https://github.com/seedcm/crosshair-overlay) 和 [Gitee](https://gitee.com/seedcm/crosshair-overlay)。

## 快速开始

1. 解压 `Crosshair-Windows-x64.zip`。
2. 双击 `Crosshair.exe`。
   - 准星会出现在主显示器正中；
   - 程序不会显示主窗口，而是驻留在任务栏通知区（托盘）。
3. 右键托盘图标：
   - **设置(&S)...**：打开设置窗口。
   - **显示准星(&V)**：临时显示 / 隐藏准星，状态会保存。
   - **退出(&X)**：完全退出程序。
4. 在设置窗口中调整后点 **确定** 保存；点 **取消** 会恢复打开设置前的状态。

> Windows 11 默认会折叠新的托盘图标。点击任务栏右下角的 `^`，把绿色的准星图标拖到常驻区域即可。

## 设置说明

| 项目 | 说明 |
| --- | --- |
| 形状 | 十字、圆点、圆环、T 形、十字 + 圆点、斜十字 |
| 大小 | 准星半径范围 4–80 px；圆点/圆环对应半径 |
| 粗细 | 线条粗细 1–12 px（圆点不需要粗细） |
| 中心间隙 | 十字/斜十字/十字+圆点的中心留空比例 0–80% |
| 不透明度 | 10–100%；100% 为完全不透明，10% 为淡淡的一层 |
| 准星颜色 | 任意 RGB 颜色 |
| 启用描边 | 为准星加深色边缘，便于在亮背景上看清 |
| 描边色 | 描边颜色，默认黑色 |
| 显示器 | 指定准星显示在哪一块显示器中央 |

设置会保存到：

`%APPDATA%\CrosshairOverlay\settings.ini`

如果写入失败，程序会在设置窗口弹出提示；当前运行中的设置仍然有效。

## 游戏内使用

- 游戏请使用 **无边框窗口（Borderless / Windowed Fullscreen）** 或 **窗口化全屏** 模式。
- Windows 的“独占全屏（Exclusive Fullscreen）”会把整个桌面排除在画面之外，任何普通桌面叠加层都无法显示。这不是本程序的限制。
- 准星窗口是鼠标穿透、不可激活的，不会影响瞄准和输入。
- 本程序不读写游戏内存、不注入 DLL、不模拟键鼠，但不同游戏的反作弊策略不同。请在允许使用屏幕准星的游戏中使用。

## 兼容性

- Windows 10 / Windows 11，64 位。
- 面向 x64 构建，不依赖 .NET Framework 或额外的 VC++ 运行库。
- 支持系统显示缩放（100%、125%、150%、200%）。
- 单文件绿色版；卸载时退出程序并删除 `Crosshair.exe` 与上面的配置文件即可。
- 可执行文件未做数字签名。首次运行时如果出现 SmartScreen 提示，选择“更多信息 → 仍要运行”。

## 从源码构建

### Windows（MinGW-w64）

在 Windows 的 MSYS2 MinGW64 环境安装编译器：

```bash
pacman -S mingw-w64-x86_64-gcc
```

在项目根目录打开 cmd 或 PowerShell（确保 `g++`、`windres` 在 PATH 中），执行：

```bat
build.bat
```

输出：`dist\Crosshair.exe`。

### Linux 交叉编译

安装 MinGW-w64 后：

```bash
./build.sh
```

或者使用便携版 LLVM-MinGW：

```bash
MINGW_BIN=/path/to/llvm-mingw/bin ./build.sh
```

需要 `windres`。构建脚本默认输出到 `dist/Crosshair.exe`。

### 目录结构

```text
app.ico / app.manifest / app.rc    Windows 图标、清单和版本资源
src/main.cpp                       Win32 主程序、覆盖层、托盘和设置窗口
src/renderer.cpp                   准星几何渲染与逐像素 alpha
src/config.cpp                     INI 设置持久化
tests/render_test.cpp              渲染器自测（可在 Linux 原生编译）
build.bat / build.sh               构建脚本
```

## 实现简述

- 覆盖层是 `WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE` 的无边框窗口。
- 每帧使用一个自顶向下的 32 位 DIB（预乘 BGRA）和 `UpdateLayeredWindow` 实现逐像素透明，因此背景完全透明，只有准星本身可见。
- 激活置顶状态由 1.5 秒定时器反复确认，避免被后来创建的置顶窗口压住。
- 托盘图标使用 `Shell_NotifyIcon`；资源管理器重启后通过 `TaskbarCreated` 重新注册。
- 配置使用 Windows `GetPrivateProfileStringW` / `WritePrivateProfileStringW`。

## 测试说明

渲染器有独立自测（形状覆盖、画布大小、预乘 alpha 上限等）：

```bash
mkdir -p build
clang++ -std=c++17 -O2 -Isrc tests/render_test.cpp src/renderer.cpp -o build/render_test
./build/render_test
```

程序本身已在 Linux 下用 LLVM-MinGW 交叉编译，并通过 Wine 10 完成启动、单实例、设置读写、默认值、取消回滚、显示隐藏和 Tab/Esc 键盘导航的冒烟测试。

> 注意：Wine 对 `UpdateLayeredWindow` 逐像素透明的支持并不完整，Wine 中透明区域可能被画成黑色；这是测试环境的限制，原生 Windows 不受影响。

## 许可

源码可自由使用、修改和分发。
