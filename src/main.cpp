#include "win32_common.h"
#include "cli.h"
#include "gui.h"

#include <shellapi.h>

#include <string>

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    // 统一通过 CommandLineToArgvW 解析 Unicode 命令行，兼容 MSVC 与 MinGW
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        wt::CliOptions cli;
        std::wstring errMsg;
        bool ok = wt::ParseCli(argc, argv, cli, errMsg);
        LocalFree(argv);

        if (!ok) {
            bool attached = false;
            HANDLE hOut = wt::AcquireCliOutputHandle(attached);
            if (hOut) {
                wt::WriteConsoleLine(hOut, L"参数错误: " + errMsg);
                wt::PrintUsage(hOut);
            } else {
                MessageBoxW(nullptr, (L"参数错误: " + errMsg).c_str(),
                            L"WindowToggler", MB_OK | MB_ICONERROR);
            }
            return 1;
        }
        if (cli.hasArgs) {
            return wt::RunCli(cli);
        }
    }

    return wt::RunGui(hInstance, nCmdShow);
}
