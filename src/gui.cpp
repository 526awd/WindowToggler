#include "gui.h"
#include "elevation.h"
#include "string_utils.h"
#include "window_ops.h"

#include <commctrl.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#ifndef BCM_SETSHIELD
#define BCM_SETSHIELD 0x160C
#endif

namespace wt {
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
    IDC_LBL_HINT        = 113,
    IDC_BTN_ADMIN       = 114
};

inline HMENU IdToHmenu(ControlId id) {
    return reinterpret_cast<HMENU>(static_cast<uintptr_t>(id));
}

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
HWND g_hBtnAdmin = nullptr;
HWND g_hStatus = nullptr;
HFONT g_hFont = nullptr;
bool g_isAdmin = false;

std::vector<WindowInfo> g_windows;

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
    int wAdmin   = 140;
    int xAdmin   = std::max(xMove + 108, cx - M - wAdmin);
    int hintW    = std::max(0, xAdmin - 10 - xHint);

    // 中间列表视图
    int listY = topY + topH + 8;
    int listH = std::max(80, btnY - 8 - listY);
    int listW = std::max(100, cx - 2 * M);

    HDWP hdwp = BeginDeferWindowPos(13);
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
        defer(g_hBtnAdmin,   xAdmin,   btnY, wAdmin, btnH);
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
        g_hLblHint = CreateWindowExW(0, L"STATIC", L"双击条目可还原并置顶",
                                     WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS,
                                     0, 0, 0, 0, hwnd, IdToHmenu(IDC_LBL_HINT), hInst, nullptr);
        g_hBtnAdmin = CreateWindowExW(0, L"BUTTON",
                                      g_isAdmin ? L"已是管理员" : L"以管理员运行",
                                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                      0, 0, 0, 0, hwnd, IdToHmenu(IDC_BTN_ADMIN), hInst, nullptr);
        if (g_isAdmin) {
            EnableWindow(g_hBtnAdmin, FALSE);
        } else {
            SendMessageW(g_hBtnAdmin, BCM_SETSHIELD, 0, TRUE);
        }
        g_hStatus = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                                    0, 0, 0, 0, hwnd, IdToHmenu(IDC_STATUSBAR), hInst, nullptr);

        // 默认勾选全部状态 + 仅显示有标题（避免大量无标题消息窗口干扰）
        SendMessageW(g_hChkHidden, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_hChkVisible, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_hChkTitled, BM_SETCHECK, BST_CHECKED, 0);

        for (HWND ctrl : {g_hLblFilter, g_hEditFilter, g_hChkHidden, g_hChkVisible, g_hChkTitled,
                          g_hBtnRefresh, g_hList, g_hBtnShow, g_hBtnRestore, g_hBtnHide,
                          g_hBtnMove, g_hLblHint, g_hBtnAdmin, g_hStatus}) {
            ApplyFont(ctrl);
        }

        // 输入框占位提示文本（Vista+ / ComCtl32 v6 支持）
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
        case IDC_BTN_ADMIN:
            if (HIWORD(wParam) == BN_CLICKED) {
                if (g_isAdmin) {
                    SetStatusText(L"当前已处于管理员权限。");
                    return 0;
                }
                std::wstring errMsg;
                if (RelaunchAsAdmin(hwnd, errMsg)) {
                    DestroyWindow(hwnd);
                } else {
                    SetStatusText(errMsg);
                }
                return 0;
            }
            break;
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

int RunGui(HINSTANCE hInstance, int nCmdShow) {
    TryEnableDpiAwareness();

    g_isAdmin = IsRunningAsAdmin();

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

    const wchar_t* kTitle = g_isAdmin
        ? L"WindowToggler - 隐藏窗口显示/管理工具 [管理员]"
        : L"WindowToggler - 隐藏窗口显示/管理工具";

    HWND hwnd = CreateWindowExW(
        0, kClassName, kTitle,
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

} // namespace wt
