#include "string_utils.h"

#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <cwctype>

namespace wt {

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

} // namespace wt
