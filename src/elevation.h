#pragma once

#include "win32_common.h"

#include <string>

namespace wt {

bool IsRunningAsAdmin();
bool RelaunchAsAdmin(HWND ownerHwnd, std::wstring& errMsg);

} // namespace wt
