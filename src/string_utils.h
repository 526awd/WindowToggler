#pragma once

#include "win32_common.h"

#include <string>

namespace wt {

std::wstring ToLower(std::wstring s);
std::wstring FormatHwnd(HWND hwnd);
std::wstring StripExeSuffix(std::wstring name);
std::wstring GetLastErrorMessage(DWORD err);

} // namespace wt
