#include "cli.h"
#include "string_utils.h"
#include "window_ops.h"

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <vector>

namespace wt {
namespace {

bool ParseUnsigned(const wchar_t* s, unsigned long long& out) {
    if (!s || !*s) return false;
    wchar_t* end = nullptr;
    errno = 0;
    unsigned long long val = std::wcstoull(s, &end, 0);
    if (errno != 0 || end == s || *end != L'\0') return false;
    out = val;
    return true;
}

} // namespace

void WriteConsoleLine(HANDLE hOut, const std::wstring& line) {
    std::wstring text = line + L"\r\n";
    DWORD mode = 0;
    if (GetConsoleMode(hOut, &mode)) {
        DWORD written = 0;
        WriteConsoleW(hOut, text.c_str(), static_cast<DWORD>(text.size()), &written, nullptr);
    } else {
        int needed = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
        if (needed > 0) {
            std::string utf8(static_cast<size_t>(needed), '\0');
            WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                utf8.data(), needed, nullptr, nullptr);
            DWORD written = 0;
            WriteFile(hOut, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
        }
    }
}

void PrintUsage(HANDLE hOut) {
    WriteConsoleLine(hOut, L"WindowToggler - 显示/隐藏指定 Win32 窗口（支持 SW_HIDE）");
    WriteConsoleLine(hOut, L"用法（无参数启动图形界面）:");
    WriteConsoleLine(hOut, L"  WindowToggler.exe [--show | --restore | --hide | --list] [筛选条件] [选项]");
    WriteConsoleLine(hOut, L"筛选条件:");
    WriteConsoleLine(hOut, L"  --hwnd <句柄>     指定窗口句柄（支持 0x1234 或十进制）");
    WriteConsoleLine(hOut, L"  --pid <PID>       指定进程 ID");
    WriteConsoleLine(hOut, L"  --proc <进程名>   按进程名匹配（如 notepad 或 notepad.exe，不区分大小写）");
    WriteConsoleLine(hOut, L"  --title <关键字>  按窗口标题子串匹配（不区分大小写）");
    WriteConsoleLine(hOut, L"选项:");
    WriteConsoleLine(hOut, L"  --all             包含无标题窗口（默认仅匹配有标题窗口）");
    WriteConsoleLine(hOut, L"  --move-onscreen   同时将窗口移回主屏幕中央");
    WriteConsoleLine(hOut, L"  -h, --help        显示此帮助");
    WriteConsoleLine(hOut, L"示例:");
    WriteConsoleLine(hOut, L"  WindowToggler.exe --list --proc notepad");
    WriteConsoleLine(hOut, L"  WindowToggler.exe --restore --proc notepad");
    WriteConsoleLine(hOut, L"  WindowToggler.exe --show --hwnd 0x001A0B2C --move-onscreen");
}

bool ParseCli(int argc, LPWSTR* argv, CliOptions& cli, std::wstring& errMsg) {
    if (argc <= 1) {
        cli.hasArgs = false;
        return true;
    }
    cli.hasArgs = true;
    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        std::wstring lower = ToLower(arg);
        if (lower == L"-h" || lower == L"--help" || lower == L"/?") {
            cli.showHelp = true;
        } else if (lower == L"--list") {
            cli.listOnly = true;
        } else if (lower == L"--show") {
            cli.action = SW_SHOW;
        } else if (lower == L"--restore") {
            cli.action = SW_RESTORE;
        } else if (lower == L"--hide") {
            cli.action = SW_HIDE;
        } else if (lower == L"--all") {
            cli.includeAll = true;
        } else if (lower == L"--move-onscreen") {
            cli.moveOnScreen = true;
        } else if (lower == L"--pid" && i + 1 < argc) {
            unsigned long long val = 0;
            if (!ParseUnsigned(argv[++i], val) || val == 0 || val > 0xFFFFFFFFULL) {
                errMsg = L"无效的 --pid 参数。";
                return false;
            }
            cli.hasPid = true;
            cli.pid = static_cast<DWORD>(val);
        } else if (lower == L"--hwnd" && i + 1 < argc) {
            unsigned long long val = 0;
            if (!ParseUnsigned(argv[++i], val) || val == 0) {
                errMsg = L"无效的 --hwnd 参数。";
                return false;
            }
            cli.hasHwnd = true;
            cli.hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(val));
        } else if (lower == L"--proc" && i + 1 < argc) {
            cli.procFilter = StripExeSuffix(ToLower(argv[++i]));
        } else if (lower == L"--title" && i + 1 < argc) {
            cli.titleFilter = ToLower(argv[++i]);
        } else {
            errMsg = L"未知参数或缺少值: " + arg;
            return false;
        }
    }
    return true;
}

HANDLE AcquireCliOutputHandle(bool& attachedConsole) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut != nullptr && hOut != INVALID_HANDLE_VALUE) {
        DWORD ftype = GetFileType(hOut);
        if (ftype == FILE_TYPE_PIPE || ftype == FILE_TYPE_DISK) {
            return hOut; // 保持重定向输出句柄
        }
    }
    attachedConsole = (AttachConsole(ATTACH_PARENT_PROCESS) != FALSE);
    hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (attachedConsole && (hOut == nullptr || hOut == INVALID_HANDLE_VALUE)) {
        hOut = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    }
    return (hOut == INVALID_HANDLE_VALUE) ? nullptr : hOut;
}

int RunCli(const CliOptions& cli) {
    bool attached = false;
    HANDLE hOut = AcquireCliOutputHandle(attached);
    if (!attached && !hOut) {
        // 没有父控制台且未重定向时，仅在帮助时弹窗提示
        if (cli.showHelp) {
            MessageBoxW(nullptr,
                        L"用法:\nWindowToggler.exe [--show|--restore|--hide|--list] "
                        L"[--hwnd X | --pid N | --proc NAME | --title TEXT] [--all] [--move-onscreen]",
                        L"WindowToggler 参数说明", MB_OK | MB_ICONINFORMATION);
            return 0;
        }
    }

    if (cli.showHelp) {
        if (hOut) PrintUsage(hOut);
        return 0;
    }

    if (!cli.listOnly && cli.action == -1 && !cli.moveOnScreen) {
        if (hOut) {
            WriteConsoleLine(hOut, L"错误: 请至少指定 --list、--show、--restore、--hide 或 --move-onscreen。");
            PrintUsage(hOut);
        }
        return 1;
    }

    if (!cli.listOnly && !cli.hasHwnd && !cli.hasPid && cli.procFilter.empty() && cli.titleFilter.empty()) {
        if (hOut) {
            WriteConsoleLine(hOut, L"错误: 为避免误操作所有窗口，请指定 --hwnd、--pid、--proc 或 --title。");
        }
        return 1;
    }

    std::vector<WindowInfo> matched;
    if (cli.hasHwnd) {
        if (!IsWindow(cli.hwnd)) {
            if (hOut) {
                WriteConsoleLine(hOut, L"未找到有效窗口句柄: " + FormatHwnd(cli.hwnd));
            }
            return 2;
        }
        WindowInfo info;
        info.hwnd = cli.hwnd;
        GetWindowThreadProcessId(cli.hwnd, &info.pid);
        info.visible = (IsWindowVisible(cli.hwnd) != FALSE);
        info.iconic = (IsIconic(cli.hwnd) != FALSE);
        info.procName = GetProcessNameByPid(info.pid);
        info.title = GetWindowTextSafe(cli.hwnd);
        info.className = GetClassNameSafe(cli.hwnd);
        info.hwndText = FormatHwnd(cli.hwnd);
        matched.push_back(std::move(info));
    } else {
        FilterOptions opts;
        opts.includeHidden = true;
        opts.includeVisible = true;
        opts.onlyTitled = !cli.includeAll;
        auto all = CollectWindows(opts);
        for (auto& w : all) {
            if (cli.hasPid && w.pid != cli.pid) continue;
            if (!cli.procFilter.empty()) {
                std::wstring p = StripExeSuffix(ToLower(w.procName));
                if (p != cli.procFilter) continue;
            }
            if (!cli.titleFilter.empty()) {
                if (ToLower(w.title).find(cli.titleFilter) == std::wstring::npos) continue;
            }
            matched.push_back(std::move(w));
        }
    }

    if (matched.empty()) {
        if (hOut) {
            WriteConsoleLine(hOut, L"没有匹配的窗口。提示: 若目标无标题，请加上 --all 参数。");
        }
        return 2;
    }

    int failures = 0;
    for (const auto& w : matched) {
        if (cli.listOnly) {
            if (hOut) {
                wchar_t line[1024]{};
                std::swprintf(line, ARRAYSIZE(line), L"[%s] %s  PID=%-6lu  %-24s  %s  (%s)",
                              w.visible ? (w.iconic ? L"最小化" : L"显示") : L"隐藏",
                              w.hwndText.c_str(), static_cast<unsigned long>(w.pid),
                              w.procName.c_str(), w.title.c_str(), w.className.c_str());
                WriteConsoleLine(hOut, line);
            }
            continue;
        }
        std::wstring msg;
        if (cli.moveOnScreen) {
            if (!MoveWindowToPrimaryMonitor(w.hwnd, msg)) ++failures;
            if (hOut) WriteConsoleLine(hOut, w.hwndText + L" " + msg);
        }
        if (cli.action != -1) {
            bool bringFront = (cli.action != SW_HIDE);
            if (!ApplyShowState(w.hwnd, cli.action, bringFront, msg)) ++failures;
            if (hOut) WriteConsoleLine(hOut, w.hwndText + L" " + msg);
        }
    }
    return failures == 0 ? 0 : 3;
}

} // namespace wt
