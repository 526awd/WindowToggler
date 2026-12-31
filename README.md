# WindowToggler

零外部依赖的 Win32 C++ 工具，用于枚举、筛选并强行显示/隐藏被 `SW_HIDE` 彻底隐藏的 Windows 顶层窗口。同时支持**图形界面（GUI）**与**命令行（CLI）**两种模式。

## 目录结构

```text
src/
├── win32_common.h       # 统一 Win32 宏配置（Unicode / Vista+ / WIN32_LEAN_AND_MEAN / NOMINMAX）
├── string_utils.h/.cpp  # 字符串大小写、HWND 格式化、.exe 后缀去除、错误文本格式化
├── window_ops.h/.cpp    # 顶层窗口枚举、进程名读取、置顶激活、移回主屏、显示/隐藏控制
├── elevation.h/.cpp     # 管理员权限检测与 UAC 提权重启
├── cli.h/.cpp           # 命令行参数解析、控制台/重定向输出与批处理执行
├── gui.h/.cpp           # 主窗口、ListView、DeferWindowPos 无闪烁布局与消息循环
└── main.cpp             # WinMain 入口（分发 CLI / GUI）及 MSVC 链接与 ComCtl32 v6 manifest
```

## 功能特性

### GUI 模式（无参数启动）
- 枚举所有顶层窗口（隐藏窗口排在前面并标红显示）
- 按**进程名 / 窗口标题 / 类名 / PID / HWND** 关键字筛选（回车或 `F5` 刷新）
- 支持过滤：**包含隐藏**、**包含可见**、**仅显示有标题**
- 操作按钮：
  - **显示 (`SW_SHOW`)**：取消隐藏并尝试置顶
  - **还原置顶 (`RESTORE`)**：取消隐藏 + 还原最小化 + 强制置顶（双击列表项默认执行）
  - **隐藏 (`SW_HIDE`)**：重新隐藏指定窗口
  - **移回主屏**：将移出屏幕外的窗口居中移回主显示器工作区
  - **以管理员运行**：带系统原生 UAC 盾牌图标，点击后通过 UAC 提权重启；已提权时窗口标题显示 `[管理员]`，按钮显示“已是管理员”并禁用
- 操作后自动校验 `IsWindowVisible` 状态，若因 UIPI / 权限不足未生效会在状态栏提示原因

### CLI 模式（带参数启动）
```text
WindowToggler.exe [--show | --restore | --hide | --list] [筛选条件] [选项]
```

筛选条件：
- `--hwnd <句柄>`：指定窗口句柄（支持 `0x1234` 十六进制或十进制）
- `--pid <PID>`：指定进程 ID
- `--proc <进程名>`：按进程名匹配（如 `notepad` 或 `notepad.exe`，不区分大小写）
- `--title <关键字>`：按窗口标题子串匹配（不区分大小写）

选项：
- `--all`：包含无标题窗口（默认仅匹配有标题窗口）
- `--move-onscreen`：同时将窗口移回主屏幕中央
- `-h`, `--help`：显示帮助

示例：
```bat
:: 列出某个进程的所有窗口（含隐藏与无标题窗口）
WindowToggler.exe --list --proc notepad --all

:: 强行还原并置顶指定进程的隐藏窗口
WindowToggler.exe --restore --proc notepad

:: 通过句柄精确显示并移回主屏幕
WindowToggler.exe --show --hwnd 0x001A0B2C --move-onscreen
```

## 编译方法（Windows）

### MSVC（Developer Command Prompt for VS）
```bat
if not exist build mkdir build
cl /EHsc /std:c++17 /utf-8 /O2 /MT /Isrc /Fe:build\WindowToggler.exe /Fo:build\ src\*.cpp /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED
```
> 请务必加上 `/utf-8`，避免中文字符串在默认代码页下编译异常或乱码。

### MinGW-w64（g++）
```bash
g++ -std=c++17 -O2 -mwindows -finput-charset=UTF-8 -Isrc src/*.cpp -o WindowToggler.exe -lcomctl32 -lgdi32 -luser32 -lshell32 -ladvapi32 -lole32
```

## 注意事项
- 若目标窗口属于**管理员权限**进程，需右键**以管理员身份运行** `WindowToggler.exe`，否则受 Windows UIPI 限制，`ShowWindow` / `SetForegroundWindow` 可能无法生效。
- 本工具只能操作已创建顶层窗口的进程；纯后台无界面程序或 Windows 服务没有可显示的窗口。
