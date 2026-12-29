#pragma once

#include "win32_common.h"

#include <string>
#include <vector>

namespace wt {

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

std::wstring GetWindowTextSafe(HWND hwnd);
std::wstring GetClassNameSafe(HWND hwnd);
std::wstring GetProcessNameByPid(DWORD pid);

std::vector<WindowInfo> CollectWindows(const FilterOptions& opts);

void ForceForeground(HWND hwnd);
bool MoveWindowToPrimaryMonitor(HWND hwnd, std::wstring& statusMsg);
bool ApplyShowState(HWND hwnd, int cmdShow, bool bringToFront, std::wstring& statusMsg);

} // namespace wt
