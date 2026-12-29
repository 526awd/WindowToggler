#pragma once

#include "win32_common.h"

#include <string>

namespace wt {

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

HANDLE AcquireCliOutputHandle(bool& attachedConsole);
void WriteConsoleLine(HANDLE hOut, const std::wstring& line);
void PrintUsage(HANDLE hOut);
bool ParseCli(int argc, LPWSTR* argv, CliOptions& cli, std::wstring& errMsg);
int RunCli(const CliOptions& cli);

} // namespace wt
