#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <string>
#include <vector>

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "kernel32.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif

namespace {

// 控件 ID 定义
enum ControlId {
    IDC_EDIT_FILTER     = 101,
    IDC_CHK_HIDDEN      = 102,
    IDC_CHK_VISIBLE     = 103,
    IDC_CHK_TITLED      = 104,
    IDC_BTN_REFRESH     = 105,
    IDC_LIST_WINDOWS    = 106,
    IDC_BTN_SHOW        = 107,
    IDC_BTN_RESTORE     = 108,
    IDC_BTN_HIDE        = 109,
    IDC_BTN_MOVE        = 110,
    IDC_STATUSBAR       = 111,
    IDC_LBL_FILTER      = 112,
    IDC_LBL_HINT        = 113
};

inline HMENU IdToHmenu(ControlId id) {
    return reinterpret_cast<HMENU>(static_cast<uintptr_t>(id));
}

struct WindowInfo {
    HWND hwnd = nullptr;
    DWORD pid = 0;
    bool visible = false;
    bool iconic = false;
    std::wstring procName;
    std::wstring title;
    std::wstring className;
    std::wstring hwndText;
};

struct FilterOptions {
    std::wstring keywordLower;
    bool includeHidden = true;
    bool includeVisible = true;
    bool onlyTitled = true;
    HWND selfHwnd = nullptr;
};

// 全局 UI 状态
HWND g_hMain = nullptr;
HWND g_hLblFilter = nullptr;
HWND g_hEditFilter = nullptr;
HWND g_hChkHidden = nullptr;
HWND g_hChkVisible = nullptr;
HWND g_hChkTitled = nullptr;
HWND g_hBtnRefresh = nullptr;
HWND g_hList = nullptr;
HWND g_hBtnShow = nullptr;
HWND g_hBtnRestore = nullptr;
HWND g_hBtnHide = nullptr;
HWND g_hBtnMove = nullptr;
HWND g_hLblHint = nullptr;
HWND g_hStatus = nullptr;
HFONT g_hFont = nullptr;

std::vector<WindowInfo> g_windows;

// 字符串工具
std::wstring ToLower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t ch) {
        return static_cast<wchar_t>(std::towlower(ch));
    });
    return s;
}

std::wstring FormatHwnd(HWND hwnd) {
    wchar_t buf[32]{};
    std::swprintf(buf, ARRAYSIZE(buf), L"0x%08llX",
                  static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(hwnd)));
    return buf;
}

std::wstring StripExeSuffix(std::wstring name) {
    if (name.size() > 4) {
        std::wstring tail = ToLower(name.substr(name.size() - 4));
        if (tail == L".exe") {
            name.resize(name.size() - 4);
        }
    }
    return name;
}

std::wstring GetWindowTextSafe(HWND hwnd) {
    wchar_t buf[512]{};
    int len = GetWindowTextW(hwnd, buf, ARRAYSIZE(buf));
    if (len <= 0) return L"";
    return std::wstring(buf, static_cast<size_t>(len));
}

std::wstring GetClassNameSafe(HWND hwnd) {
    wchar_t buf[256]{};
    int len = GetClassNameW(hwnd, buf, ARRAYSIZE(buf));
    if (len <= 0) return L"";
    return std::wstring(buf, static_cast<size_t>(len));
}

std::wstring GetProcessNameByPid(DWORD pid) {
    if (pid == 0) return L"<System Idle>";
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) {
        return L"<权限不足>";
    }
    wchar_t pathBuf[MAX_PATH * 2]{};
    DWORD size = ARRAYSIZE(pathBuf);
    std::wstring result = L"<未知>";
    if (QueryFullProcessImageNameW(hProc, 0, pathBuf, &size) && size > 0) {
        std::wstring full(pathBuf, size);
        size_t pos = full.find_last_of(L"\\/");
        result = (pos == std::wstring::npos) ? full : full.substr(pos + 1);
    }
    CloseHandle(hProc);
    return result;
}

std::wstring GetLastErrorMessage(DWORD err) {
    if (err == 0) return L"";
    wchar_t* msgBuf = nullptr;
    DWORD len = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&msgBuf), 0, nullptr);
    std::wstring msg;
    if (len > 0 && msgBuf) {
        msg.assign(msgBuf, len);
        while (!msg.empty() && (msg.back() == L'\r' || msg.back() == L'\n' || msg.back() == L' ')) {
            msg.pop_back();
        }
    }
    if (msgBuf) LocalFree(msgBuf);
    return msg;
}

// 枚举顶层窗口
struct EnumContext {
    const FilterOptions* opts = nullptr;
    std::vector<WindowInfo>* out = nullptr;
};

BOOL CALLBACK EnumTopWindowsProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<EnumContext*>(lParam);
    if (!ctx || !ctx->opts || !ctx->out) return FALSE;
    const FilterOptions& opts = *ctx->opts;

    if (opts.selfHwnd && hwnd == opts.selfHwnd) {
        return TRUE;
    }

    bool visible = (IsWindowVisible(hwnd) != FALSE);
    if (visible && !opts.includeVisible) return TRUE;
    if (!visible && !opts.includeHidden) return TRUE;

    std::wstring title = GetWindowTextSafe(hwnd);
    if (opts.onlyTitled && title.empty()) {
        return TRUE;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);

    std::wstring procName = GetProcessNameByPid(pid);
    std::wstring className = GetClassNameSafe(hwnd);
    std::wstring hwndText = FormatHwnd(hwnd);

    if (!opts.keywordLower.empty()) {
        std::wstring pidStr = std::to_wstring(pid);
        bool matched =
            ToLower(procName).find(opts.keywordLower) != std::wstring::npos ||
            ToLower(title).find(opts.keywordLower) != std::wstring::npos ||
            ToLower(className).find(opts.keywordLower) != std::wstring::npos ||
            ToLower(hwndText).find(opts.keywordLower) != std::wstring::npos ||
            pidStr.find(opts.keywordLower) != std::wstring::npos;
        if (!matched) return TRUE;
    }

    WindowInfo info;
    info.hwnd = hwnd;
    info.pid = pid;
    info.visible = visible;
    info.iconic = (IsIconic(hwnd) != FALSE);
    info.procName = std::move(procName);
    info.title = std::move(title);
    info.className = std::move(className);
    info.hwndText = std::move(hwndText);
    ctx->out->push_back(std::move(info));
    return TRUE;
}

std::vector<WindowInfo> CollectWindows(const FilterOptions& opts) {
    std::vector<WindowInfo> list;
    EnumContext ctx{&opts, &list};
    EnumWindows(EnumTopWindowsProc, reinterpret_cast<LPARAM>(&ctx));

    // 隐藏窗口优先排序，其次按进程名和标题排序
    std::sort(list.begin(), list.end(), [](const WindowInfo& a, const WindowInfo& b) {
        if (a.visible != b.visible) return !a.visible;
        int cmpProc = _wcsicmp(a.procName.c_str(), b.procName.c_str());
        if (cmpProc != 0) return cmpProc < 0;
        int cmpTitle = _wcsicmp(a.title.c_str(), b.title.c_str());
        if (cmpTitle != 0) return cmpTitle < 0;
        return a.hwnd < b.hwnd;
    });
    return list;
}

// 强行置顶辅助
void ForceForeground(HWND hwnd) {
    HWND hFore = GetForegroundWindow();
    DWORD curThread = GetCurrentThreadId();
    DWORD foreThread = hFore ? GetWindowThreadProcessId(hFore, nullptr) : 0;
    DWORD targetThread = GetWindowThreadProcessId(hwnd, nullptr);

    bool attachedFore = false;
    bool attachedTarget = false;
    if (foreThread && foreThread != curThread) {
        attachedFore = (AttachThreadInput(curThread, foreThread, TRUE) != FALSE);
    }
    if (targetThread && targetThread != curThread && targetThread != foreThread) {
        attachedTarget = (AttachThreadInput(curThread, targetThread, TRUE) != FALSE);
    }

    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);

    if (attachedTarget) {
        AttachThreadInput(curThread, targetThread, FALSE);
    }
    if (attachedFore) {
        AttachThreadInput(curThread, foreThread, FALSE);
    }
}

bool MoveWindowToPrimaryMonitor(HWND hwnd, std::wstring& statusMsg) {
    if (!IsWindow(hwnd)) {
        statusMsg = L"窗口句柄已失效。";
        return false;
    }
    if (IsWindowVisible(hwnd) && IsZoomed(hwnd)) {
        ShowWindow(hwnd, SW_RESTORE);
    }
    RECT wa{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) {
        statusMsg = L"获取主屏幕工作区失败。";
        return false;
    }
    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) {
        statusMsg = L"获取窗口坐标失败。";
        return false;
    }

    int waW = wa.right - wa.left;
    int waH = wa.bottom - wa.top;
    int winW = rc.right - rc.left;
    int winH = rc.bottom - rc.top;
    if (winW <= 0 || winH <= 0) {
        winW = 800;
        winH = 600;
    }
    if (winW > waW) winW = waW;
    if (winH > waH) winH = waH;

    int x = wa.left + (waW - winW) / 2;
    int y = wa.top + (waH - winH) / 2;

    SetLastError(0);
    if (!SetWindowPos(hwnd, nullptr, x, y, winW, winH, SWP_NOZORDER | SWP_NOACTIVATE)) {
        DWORD err = GetLastError();
        statusMsg = L"移回主屏失败（错误 " + std::to_wstring(err) + L"：" +
                    GetLastErrorMessage(err) + L"）。若目标为管理员进程，请以管理员身份运行本程序。";
        return false;
    }
    statusMsg = L"已将窗口移至主屏幕中央 (" + std::to_wstring(x) + L", " + std::to_wstring(y) + L")。";
    return true;
}

bool ApplyShowState(HWND hwnd, int cmdShow, bool bringToFront, std::wstring& statusMsg) {
    if (!IsWindow(hwnd)) {
        statusMsg = L"窗口句柄已失效，请刷新列表。";
        return false;
    }

    SetLastError(0);
    ShowWindow(hwnd, cmdShow);
    DWORD err = GetLastError();

    bool nowVisible = (IsWindowVisible(hwnd) != FALSE);
    bool wantVisible = (cmdShow != SW_HIDE);

    if (wantVisible && bringToFront && nowVisible) {
        ForceForeground(hwnd);
    }

    if (nowVisible != wantVisible) {
        statusMsg = L"操作未生效（目标仍处于" + std::wstring(nowVisible ? L"显示" : L"隐藏") + L"状态）";
        if (err == ERROR_ACCESS_DENIED) {
            statusMsg += L"：拒绝访问，请右键以管理员身份运行本程序。";
        } else if (err != 0) {
            statusMsg += L"：错误 " + std::to_wstring(err) + L" " + GetLastErrorMessage(err);
        } else {
            statusMsg += L"：可能因权限不足（UIPI）或窗口立即被目标进程重新隐藏/显示。";
        }
        return false;
    }

    if (cmdShow == SW_HIDE) {
        statusMsg = L"已隐藏窗口 " + FormatHwnd(hwnd);
    } else if (cmdShow == SW_RESTORE) {
        statusMsg = L"已还原并显示窗口 " + FormatHwnd(hwnd);
    } else {
        statusMsg = L"已显示窗口 " + FormatHwnd(hwnd);
    }
    return true;
}

// ============================================================================
// 命令行模式
// ============================================================================

struct CliOptions {
    bool hasArgs = false;
    bool showHelp = false;
    bool listOnly = false;
    bool includeAll = false;
    bool moveOnScreen = false;
    int action = -1; // -1 none, SW_SHOW, SW_RESTORE, SW_HIDE
    bool hasPid = false;
    DWORD pid = 0;
    bool hasHwnd = false;
    HWND hwnd = nullptr;
    std::wstring procFilter;
    std::wstring titleFilter;
};

bool ParseUnsigned(const wchar_t* s, unsigned long long& out) {
    if (!s || !*s) return false;
    wchar_t* end = nullptr;
    errno = 0;
    unsigned long long val = std::wcstoull(s, &end, 0);
    if (errno != 0 || end == s || *end != L'\0') return false;
    out = val;
    return true;
}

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

// ============================================================================
// GUI 模式
// ============================================================================

void SetStatusText(const std::wstring& text) {
    if (g_hStatus) {
        SendMessageW(g_hStatus, SB_SETTEXTW, 0, reinterpret_cast<LPARAM>(text.c_str()));
    }
}

void ApplyFont(HWND hwnd) {
    if (hwnd && g_hFont) {
        SendMessageW(hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(g_hFont), TRUE);
    }
}

void InsertListColumn(int index, const wchar_t* text, int width) {
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    col.iSubItem = index;
    col.pszText = const_cast<LPWSTR>(text);
    col.cx = width;
    SendMessageW(g_hList, LVM_INSERTCOLUMNW, static_cast<WPARAM>(index), reinterpret_cast<LPARAM>(&col));
}

void SetListItemText(int row, int col, const std::wstring& text) {
    LVITEMW lvi{};
    lvi.iSubItem = col;
    lvi.pszText = const_cast<LPWSTR>(text.c_str());
    SendMessageW(g_hList, LVM_SETITEMTEXTW, static_cast<WPARAM>(row), reinterpret_cast<LPARAM>(&lvi));
}

void RefreshList(bool keepStatus = false) {
    wchar_t filterBuf[256]{};
    GetWindowTextW(g_hEditFilter, filterBuf, ARRAYSIZE(filterBuf));

    FilterOptions opts;
    opts.keywordLower = ToLower(filterBuf);
    opts.includeHidden = (SendMessageW(g_hChkHidden, BM_GETCHECK, 0, 0) == BST_CHECKED);
    opts.includeVisible = (SendMessageW(g_hChkVisible, BM_GETCHECK, 0, 0) == BST_CHECKED);
    opts.onlyTitled = (SendMessageW(g_hChkTitled, BM_GETCHECK, 0, 0) == BST_CHECKED);
    opts.selfHwnd = g_hMain;

    g_windows = CollectWindows(opts);

    SendMessageW(g_hList, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_hList, LVM_DELETEALLITEMS, 0, 0);

    size_t hiddenCount = 0;
    for (size_t i = 0; i < g_windows.size(); ++i) {
        const auto& w = g_windows[i];
        if (!w.visible) ++hiddenCount;

        const wchar_t* stateText = w.visible ? (w.iconic ? L"最小化" : L"显示") : L"隐藏";

        LVITEMW lvi{};
        lvi.mask = LVIF_TEXT | LVIF_PARAM;
        lvi.iItem = static_cast<int>(i);
        lvi.iSubItem = 0;
        lvi.pszText = const_cast<LPWSTR>(stateText);
        lvi.lParam = static_cast<LPARAM>(i);
        SendMessageW(g_hList, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&lvi));

        SetListItemText(static_cast<int>(i), 1, w.hwndText);
        SetListItemText(static_cast<int>(i), 2, std::to_wstring(w.pid));
        SetListItemText(static_cast<int>(i), 3, w.procName);
        SetListItemText(static_cast<int>(i), 4, w.title.empty() ? L"<无标题>" : w.title);
        SetListItemText(static_cast<int>(i), 5, w.className);
    }

    SendMessageW(g_hList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_hList, nullptr, TRUE);

    if (!keepStatus) {
        SetStatusText(L"共列出 " + std::to_wstring(g_windows.size()) + L" 个窗口（其中隐藏 " +
                      std::to_wstring(hiddenCount) + L" 个）。提示：红色条目为隐藏窗口。");
    }
}

int GetSelectedIndex() {
    int idx = static_cast<int>(SendMessageW(g_hList, LVM_GETNEXTITEM, static_cast<WPARAM>(-1), LVNI_SELECTED));
    if (idx < 0 || static_cast<size_t>(idx) >= g_windows.size()) return -1;
    return idx;
}

void HandleSelectedAction(int mode) {
    int idx = GetSelectedIndex();
    if (idx < 0) {
        SetStatusText(L"请先在列表中选中一个窗口。");
        return;
    }

    HWND hwnd = g_windows[static_cast<size_t>(idx)].hwnd;
    std::wstring msg;
    switch (mode) {
    case IDC_BTN_SHOW:
        ApplyShowState(hwnd, SW_SHOW, true, msg);
        break;
    case IDC_BTN_RESTORE:
        ApplyShowState(hwnd, SW_RESTORE, true, msg);
        break;
    case IDC_BTN_HIDE:
        ApplyShowState(hwnd, SW_HIDE, false, msg);
        break;
    case IDC_BTN_MOVE:
        MoveWindowToPrimaryMonitor(hwnd, msg);
        break;
    default:
        return;
    }

    // 同步刷新当前行的可见状态
    if (IsWindow(hwnd)) {
        bool vis = (IsWindowVisible(hwnd) != FALSE);
        bool ico = (IsIconic(hwnd) != FALSE);
        g_windows[static_cast<size_t>(idx)].visible = vis;
        g_windows[static_cast<size_t>(idx)].iconic = ico;
        SetListItemText(idx, 0, vis ? (ico ? L"最小化" : L"显示") : L"隐藏");
        InvalidateRect(g_hList, nullptr, TRUE);
    } else {
        RefreshList(true);
    }
    SetStatusText(msg);
}

void LayoutControls(int cx, int cy) {
    if (!g_hStatus || !g_hList) return;
    if (cx <= 0 || cy <= 0) return;

    const int M = 10;
    const int topY = 10;
    const int topH = 26;

    SendMessageW(g_hStatus, WM_SIZE, 0, 0);
    RECT rcStatus{};
    GetWindowRect(g_hStatus, &rcStatus);
    int statusH = rcStatus.bottom - rcStatus.top;

    // 顶部筛选栏
    int right = cx - M;
    int wRefresh = 86;
    int wTitled = 108;
    int wVisible = 86;
    int wHidden = 86;

    int xRefresh = right - wRefresh; right -= (wRefresh + 8);
    int xTitled  = right - wTitled;  right -= (wTitled + 8);
    int xVisible = right - wVisible; right -= (wVisible + 8);
    int xHidden  = right - wHidden;  right -= (wHidden + 12);

    int editX = M + 44;
    int editW = std::max(120, right - editX);

    // 底部按钮栏
    int btnH = 30;
    int btnY = cy - statusH - M - btnH;
    int xShow    = M;
    int xRestore = xShow + 128;
    int xHide    = xRestore + 160;
    int xMove    = xHide + 128;
    int xHint    = xMove + 112;
    int hintW    = std::max(0, cx - M - xHint);

    // 中间列表视图
    int listY = topY + topH + 8;
    int listH = std::max(80, btnY - 8 - listY);
    int listW = std::max(100, cx - 2 * M);

    HDWP hdwp = BeginDeferWindowPos(12);
    if (hdwp) {
        auto defer = [&](HWND h, int x, int y, int w, int ht) {
            if (hdwp && h) {
                hdwp = DeferWindowPos(hdwp, h, nullptr, x, y, w, ht,
                                      SWP_NOZORDER | SWP_NOACTIVATE);
            }
        };
        defer(g_hBtnRefresh, xRefresh, topY, wRefresh, topH);
        defer(g_hChkTitled,  xTitled,  topY + 2, wTitled, 22);
        defer(g_hChkVisible, xVisible, topY + 2, wVisible, 22);
        defer(g_hChkHidden,  xHidden,  topY + 2, wHidden, 22);
        defer(g_hLblFilter,  M,        topY + 4, 42, 20);
        defer(g_hEditFilter, editX,    topY + 1, editW, 24);
        defer(g_hBtnShow,    xShow,    btnY, 120, btnH);
        defer(g_hBtnRestore, xRestore, btnY, 152, btnH);
        defer(g_hBtnHide,    xHide,    btnY, 120, btnH);
        defer(g_hBtnMove,    xMove,    btnY, 100, btnH);
        defer(g_hLblHint,    xHint,    btnY + 6, hintW, 20);
        defer(g_hList,       M,        listY, listW, listH);
        if (hdwp) EndDeferWindowPos(hdwp);
    }
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        g_hMain = hwnd;
        HINSTANCE hInst = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(hwnd, GWLP_HINSTANCE));

        NONCLIENTMETRICSW ncm{};
        ncm.cbSize = sizeof(ncm);
        if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
            g_hFont = CreateFontIndirectW(&ncm.lfMessageFont);
        }

        g_hLblFilter = CreateWindowExW(0, L"STATIC", L"筛选:", WS_CHILD | WS_VISIBLE | SS_LEFT,
                                       0, 0, 0, 0, hwnd, IdToHmenu(IDC_LBL_FILTER), hInst, nullptr);
        g_hEditFilter = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                        0, 0, 0, 0, hwnd, IdToHmenu(IDC_EDIT_FILTER), hInst, nullptr);
        g_hChkHidden = CreateWindowExW(0, L"BUTTON", L"包含隐藏",
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                       0, 0, 0, 0, hwnd, IdToHmenu(IDC_CHK_HIDDEN), hInst, nullptr);
        g_hChkVisible = CreateWindowExW(0, L"BUTTON", L"包含可见",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                        0, 0, 0, 0, hwnd, IdToHmenu(IDC_CHK_VISIBLE), hInst, nullptr);
        g_hChkTitled = CreateWindowExW(0, L"BUTTON", L"仅显示有标题",
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                       0, 0, 0, 0, hwnd, IdToHmenu(IDC_CHK_TITLED), hInst, nullptr);
        g_hBtnRefresh = CreateWindowExW(0, L"BUTTON", L"刷新 (F5)",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                        0, 0, 0, 0, hwnd, IdToHmenu(IDC_BTN_REFRESH), hInst, nullptr);

        g_hList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                                      LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                                  0, 0, 0, 0, hwnd, IdToHmenu(IDC_LIST_WINDOWS), hInst, nullptr);
        SendMessageW(g_hList, LVM_SETEXTENDEDLISTVIEWSTYLE,
                     LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER,
                     LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);

        InsertListColumn(0, L"状态", 70);
        InsertListColumn(1, L"HWND", 105);
        InsertListColumn(2, L"PID", 70);
        InsertListColumn(3, L"进程名", 160);
        InsertListColumn(4, L"窗口标题", 300);
        InsertListColumn(5, L"窗口类名", 220);

        g_hBtnShow = CreateWindowExW(0, L"BUTTON", L"显示 (SW_SHOW)",
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     0, 0, 0, 0, hwnd, IdToHmenu(IDC_BTN_SHOW), hInst, nullptr);
        g_hBtnRestore = CreateWindowExW(0, L"BUTTON", L"还原置顶 (RESTORE)",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                        0, 0, 0, 0, hwnd, IdToHmenu(IDC_BTN_RESTORE), hInst, nullptr);
        g_hBtnHide = CreateWindowExW(0, L"BUTTON", L"隐藏 (SW_HIDE)",
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     0, 0, 0, 0, hwnd, IdToHmenu(IDC_BTN_HIDE), hInst, nullptr);
        g_hBtnMove = CreateWindowExW(0, L"BUTTON", L"移回主屏",
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     0, 0, 0, 0, hwnd, IdToHmenu(IDC_BTN_MOVE), hInst, nullptr);
        g_hLblHint = CreateWindowExW(0, L"STATIC", L"双击条目可还原并置顶 | 管理员窗口需以管理员运行",
                                     WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS,
                                     0, 0, 0, 0, hwnd, IdToHmenu(IDC_LBL_HINT), hInst, nullptr);
        g_hStatus = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                                    0, 0, 0, 0, hwnd, IdToHmenu(IDC_STATUSBAR), hInst, nullptr);

        // 默认勾选全部状态 + 仅显示有标题（避免大量无标题消息窗口干扰）
        SendMessageW(g_hChkHidden, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_hChkVisible, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_hChkTitled, BM_SETCHECK, BST_CHECKED, 0);

        for (HWND ctrl : {g_hLblFilter, g_hEditFilter, g_hChkHidden, g_hChkVisible, g_hChkTitled,
                          g_hBtnRefresh, g_hList, g_hBtnShow, g_hBtnRestore, g_hBtnHide,
                          g_hBtnMove, g_hLblHint, g_hStatus}) {
            ApplyFont(ctrl);
        }

        // 输入框占位提示文本（Vista+ 支持）
        SendMessageW(g_hEditFilter, 0x1501 /* EM_SETCUEBANNER */, TRUE,
                     reinterpret_cast<LPARAM>(L"进程名 / 标题 / 类名 / PID / HWND，回车筛选"));

        RECT rc{};
        GetClientRect(hwnd, &rc);
        LayoutControls(rc.right - rc.left, rc.bottom - rc.top);
        RefreshList();
        return 0;
    }

    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED) {
            LayoutControls(LOWORD(lParam), HIWORD(lParam));
        }
        return 0;

    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
        mmi->ptMinTrackSize.x = 780;
        mmi->ptMinTrackSize.y = 420;
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        switch (id) {
        case IDC_BTN_REFRESH:
        case IDC_CHK_HIDDEN:
        case IDC_CHK_VISIBLE:
        case IDC_CHK_TITLED:
            RefreshList();
            return 0;
        case IDC_BTN_SHOW:
        case IDC_BTN_RESTORE:
        case IDC_BTN_HIDE:
        case IDC_BTN_MOVE:
            HandleSelectedAction(id);
            return 0;
        default:
            break;
        }
        break;
    }

    case WM_NOTIFY: {
        auto* hdr = reinterpret_cast<NMHDR*>(lParam);
        if (hdr->idFrom == IDC_LIST_WINDOWS) {
            if (hdr->code == NM_DBLCLK) {
                HandleSelectedAction(IDC_BTN_RESTORE);
                return 0;
            }
            if (hdr->code == NM_CUSTOMDRAW) {
                auto* cd = reinterpret_cast<LPNMLVCUSTOMDRAW>(lParam);
                if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
                    return CDRF_NOTIFYITEMDRAW;
                }
                if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                    size_t idx = static_cast<size_t>(cd->nmcd.dwItemSpec);
                    if (idx < g_windows.size() && !g_windows[idx].visible) {
                        cd->clrText = RGB(180, 35, 35);
                        return CDRF_NEWFONT;
                    }
                    return CDRF_DODEFAULT;
                }
            }
        }
        break;
    }

    case WM_DESTROY:
        if (g_hFont) {
            DeleteObject(g_hFont);
            g_hFont = nullptr;
        }
        PostQuitMessage(0);
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void TryEnableDpiAwareness() {
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (!hUser32) return;
    using SetDpiAwareFn = BOOL(WINAPI*)();
    auto fn = reinterpret_cast<SetDpiAwareFn>(GetProcAddress(hUser32, "SetProcessDPIAware"));
    if (fn) fn();
}

} // namespace

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    // 统一通过 CommandLineToArgvW 解析 Unicode 命令行，兼容 MSVC 与 MinGW
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        CliOptions cli;
        std::wstring errMsg;
        bool ok = ParseCli(argc, argv, cli, errMsg);
        LocalFree(argv);

        if (!ok) {
            bool attached = false;
            HANDLE hOut = AcquireCliOutputHandle(attached);
            if (hOut) {
                WriteConsoleLine(hOut, L"参数错误: " + errMsg);
                PrintUsage(hOut);
            } else {
                MessageBoxW(nullptr, (L"参数错误: " + errMsg).c_str(), L"WindowToggler", MB_OK | MB_ICONERROR);
            }
            return 1;
        }
        if (cli.hasArgs) {
            return RunCli(cli);
        }
    }

    TryEnableDpiAwareness();

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES;
    InitCommonControlsEx(&icc);

    const wchar_t* kClassName = L"WindowTogglerMainWnd";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = 0; // 避免改变窗口大小时触发整个客户区重绘闪烁
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kClassName;

    if (!RegisterClassExW(&wc)) {
        MessageBoxW(nullptr, L"注册窗口类失败。", L"错误", MB_OK | MB_ICONERROR);
        return 1;
    }

    HWND hwnd = CreateWindowExW(
        0, kClassName, L"WindowToggler - 隐藏窗口显示/管理工具",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 980, 580,
        nullptr, nullptr, hInstance, nullptr);
    if (!hwnd) {
        MessageBoxW(nullptr, L"创建主窗口失败。", L"错误", MB_OK | MB_ICONERROR);
        return 1;
    }

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_F5) {
                RefreshList();
                continue;
            }
            if (msg.wParam == VK_RETURN && GetFocus() == g_hEditFilter) {
                RefreshList();
                continue;
            }
        }
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    return static_cast<int>(msg.wParam);
}
