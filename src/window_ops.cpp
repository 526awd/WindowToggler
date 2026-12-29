#include "window_ops.h"
#include "string_utils.h"

#include <algorithm>

namespace wt {
namespace {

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

} // namespace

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

} // namespace wt
