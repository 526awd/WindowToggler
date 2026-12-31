#include "elevation.h"
#include "string_utils.h"

#include <objbase.h>
#include <shellapi.h>

#include <string>

namespace wt {
namespace {

std::wstring GetCurrentExecutablePath() {
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        SetLastError(0);
        DWORD len = GetModuleFileNameW(nullptr, &buf[0], static_cast<DWORD>(buf.size()));
        if (len == 0) {
            return L"";
        }
        if (len < buf.size()) {
            buf.resize(len);
            return buf;
        }
        if (buf.size() >= 32768) {
            return L"";
        }
        buf.resize(buf.size() * 2);
    }
}

} // namespace

bool IsRunningAsAdmin() {
    HANDLE hToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken)) {
        return false;
    }

    TOKEN_ELEVATION elevation{};
    DWORD retLen = 0;
    bool elevated = false;
    if (GetTokenInformation(hToken, TokenElevation, &elevation, sizeof(elevation), &retLen)) {
        elevated = (elevation.TokenIsElevated != 0);
    }
    CloseHandle(hToken);
    return elevated;
}

bool RelaunchAsAdmin(HWND ownerHwnd, std::wstring& errMsg) {
    std::wstring exePath = GetCurrentExecutablePath();
    if (exePath.empty()) {
        DWORD err = GetLastError();
        errMsg = L"获取当前程序路径失败（错误 " + std::to_wstring(err) + L"：" +
                 GetLastErrorMessage(err) + L"）。";
        return false;
    }

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool comInited = SUCCEEDED(hr);

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.hwnd = ownerHwnd;
    sei.lpVerb = L"runas";
    sei.lpFile = exePath.c_str();
    sei.lpParameters = nullptr;
    sei.nShow = SW_SHOWNORMAL;

    SetLastError(0);
    BOOL ok = ShellExecuteExW(&sei);
    DWORD err = ok ? 0 : GetLastError();

    if (comInited) {
        CoUninitialize();
    }

    if (!ok) {
        if (err == ERROR_CANCELLED) {
            errMsg = L"已取消以管理员权限重启。";
        } else {
            errMsg = L"以管理员权限启动失败（错误 " + std::to_wstring(err) + L"：" +
                     GetLastErrorMessage(err) + L"）。";
        }
        return false;
    }
    return true;
}

} // namespace wt
