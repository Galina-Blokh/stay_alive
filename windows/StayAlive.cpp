#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <wtsapi32.h>
#include <cwchar>
#include "resource.h"

namespace {
constexpr wchar_t windowClass[] = L"StayAlive.Windows.Main";
constexpr UINT trayMessage = WM_APP + 1;
constexpr UINT reopenMessage = WM_APP + 2;
constexpr UINT_PTR mouseTimer = 1;
enum TrayCommand { openWindow = 10, hideWindow = 11, quitApp = 12 };

HINSTANCE instance;
bool awake = false;
bool mouseRequested = false;
const wchar_t* lastNotice = nullptr;
HMONITOR sizedMonitor = nullptr;
bool resizing = false;
bool trayInstalled = false;
bool trayVersion4 = false;
UINT taskbarCreated;

HICON powerIcon(bool on, int size) {
    return static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(on ? IDI_ON : IDI_OFF),
                                          IMAGE_ICON, size, size, LR_SHARED));
}

void updateTray(HWND window) {
    NOTIFYICONDATAW icon{sizeof(icon)};
    icon.hWnd = window;
    icon.uID = 1;
    icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    icon.uCallbackMessage = trayMessage;
    icon.hIcon = powerIcon(awake, GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForWindow(window)));
    wcscpy_s(icon.szTip, awake ? L"Stay Alive - screen stays on" : L"Stay Alive - off");
    if (Shell_NotifyIconW(NIM_MODIFY, &icon)) {
        trayInstalled = true;
        return;
    }
    trayInstalled = Shell_NotifyIconW(NIM_ADD, &icon) != FALSE;
    if (trayInstalled) {
        icon.uVersion = NOTIFYICON_VERSION_4;
        trayVersion4 = Shell_NotifyIconW(NIM_SETVERSION, &icon) != FALSE;
    } else if (!IsWindowVisible(window)) {
        ShowWindow(window, SW_SHOWNORMAL);
    }
}

void refreshButton(HWND window) {
    SetDlgItemTextW(window, IDC_POWER, awake ? L"Turn off" : L"Turn on");
    InvalidateRect(GetDlgItem(window, IDC_POWER), nullptr, FALSE);
}

void sizeToMonitor(HWND window, bool force = false, const RECT* suggested = nullptr) {
    if (resizing) return;
    RECT r{};
    if (suggested) r = *suggested;
    else if (!GetWindowRect(window, &r)) return;
    POINT center{r.left + (r.right - r.left) / 2, r.top + (r.bottom - r.top) / 2};
    HMONITOR monitor = MonitorFromPoint(center, MONITOR_DEFAULTTONEAREST);
    if (!monitor || (!force && monitor == sizedMonitor)) return;
    sizedMonitor = monitor;
    UINT x = 0, y = 0;
    if (FAILED(GetDpiForMonitor(monitor, MDT_RAW_DPI, &x, &y)) || !x || !y) {
        x = y = GetDpiForWindow(window);
    }
    // 30 mm per side. Use the reported pixel density independently of UI scaling.
    const int width = MulDiv(x, 300, 254), height = MulDiv(y, 300, 254);
    // Preserve the center so resizing at a mixed-DPI seam doesn't change the
    // monitor used to pick the size. SetWindowPos also delivers messages inline.
    resizing = true;
    SetWindowPos(window, nullptr, center.x - width / 2, center.y - height / 2,
                 width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    resizing = false;
}

void drawPower(const DRAWITEMSTRUCT& item) {
    const RECT r = item.rcItem;
    const HDC dc = item.hDC;
    COLORREF color = awake ? RGB(29, 136, 66) : RGB(80, 87, 92);
    if (item.itemState & ODS_SELECTED) color = awake ? RGB(24, 108, 53) : RGB(62, 68, 73);
    SetDCBrushColor(dc, color);
    FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    const int width = r.right - r.left, height = r.bottom - r.top;
    const int size = (width < height ? width : height);
    const int cx = width / 2, cy = height / 2, radius = size * 29 / 100;
    HPEN pen = CreatePen(PS_SOLID, size / 14 + 1, RGB(255, 255, 255));
    HGDIOBJ old = SelectObject(dc, pen);
    Arc(dc, cx - radius, cy - radius, cx + radius, cy + radius,
        cx - radius / 2, cy - radius, cx + radius / 2, cy - radius);
    MoveToEx(dc, cx, cy - radius - size / 14, nullptr);
    LineTo(dc, cx, cy);
    SelectObject(dc, old);
    DeleteObject(pen);
    if ((item.itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS) {
        RECT focus = r;
        InflateRect(&focus, -3, -3);
        DrawFocusRect(dc, &focus);
    }
}

LRESULT CALLBACK buttonProc(HWND button, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    static POINT down{};
    if (msg == WM_LBUTTONDOWN) GetCursorPos(&down);
    if (msg == WM_MOUSEMOVE && (wp & MK_LBUTTON) && GetCapture() == button) {
        POINT p;
        if (GetCursorPos(&p) &&
            (abs(p.x - down.x) >= GetSystemMetrics(SM_CXDRAG) ||
             abs(p.y - down.y) >= GetSystemMetrics(SM_CYDRAG))) {
            SendMessageW(button, WM_CANCELMODE, 0, 0);
            SendMessageW(GetParent(button), WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(p.x, p.y));
            return 0;
        }
    }
    return DefSubclassProc(button, msg, wp, lp);
}

void reportNotice(HWND window, const wchar_t* message) {
    if (lastNotice && wcscmp(lastNotice, message) == 0) return;
    lastNotice = message;
    NOTIFYICONDATAW info{sizeof(info)};
    info.hWnd = window;
    info.uID = 1;
    info.uFlags = NIF_INFO;
    info.dwInfoFlags = NIIF_INFO;
    wcscpy_s(info.szInfoTitle, L"Stay Alive");
    wcscpy_s(info.szInfo, message);
    Shell_NotifyIconW(NIM_MODIFY, &info);
}

void updateMouseTimer(HWND window) {
    lastNotice = nullptr;
    if (!awake || !mouseRequested) {
        KillTimer(window, mouseTimer);
    } else if (!SetTimer(window, mouseTimer, 60000, nullptr)) {
        mouseRequested = false;
        reportNotice(window, L"Windows could not start mouse activity.");
    }
}

void toggle(HWND window) {
    const EXECUTION_STATE flags = awake ? ES_CONTINUOUS :
        ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED;
    if (!SetThreadExecutionState(flags)) {
        reportNotice(window, L"Windows could not change the power request.");
        ShowWindow(window, SW_RESTORE);
        return;
    }
    awake = !awake;
    updateMouseTimer(window);
    refreshButton(window);
    updateTray(window);
}

bool activeDesktop() {
    LPWSTR data = nullptr;
    DWORD bytes = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION,
                                     WTSSessionInfoEx, &data, &bytes)) return false;
    const auto* session = reinterpret_cast<const WTSINFOEXW*>(data);
    bool active = bytes >= sizeof(WTSINFOEXW) && session->Level == 1 &&
        session->Data.WTSInfoExLevel1.SessionState == WTSActive &&
        session->Data.WTSInfoExLevel1.SessionFlags == WTS_SESSIONSTATE_UNLOCK;
    WTSFreeMemory(data);
    if (!active) return false;

    HDESK desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!desktop) return false;
    wchar_t name[64]{};
    const bool normal = GetUserObjectInformationW(desktop, UOI_NAME, name, sizeof(name), &bytes)
                        && _wcsicmp(name, L"Default") == 0;
    CloseDesktop(desktop);
    return normal;
}

bool canClickWindow(HWND target) {
    if (!target) return false;
    HWND root = GetAncestor(target, GA_ROOT);
    DWORD pid = 0;
    GetWindowThreadProcessId(root, &pid);
    if (!pid || pid == GetCurrentProcessId()) return false;
    wchar_t className[128]{};
    if (!GetClassNameW(root, className, ARRAYSIZE(className))) return false;
    const wchar_t* shellClasses[] = {
        L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"NotifyIconOverflowWindow",
        L"TopLevelWindowForOverflowXamlIsland", L"ControlCenterWindow", L"#32768"
    };
    for (auto name : shellClasses) if (_wcsicmp(className, name) == 0) return false;

    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    wchar_t path[MAX_PATH];
    DWORD length = ARRAYSIZE(path);
    bool found = QueryFullProcessImageNameW(process, 0, path, &length) != FALSE;
    CloseHandle(process);
    if (!found) return false;
    const wchar_t* fileName = wcsrchr(path, L'\\');
    fileName = fileName ? fileName + 1 : path;
    const wchar_t* shellProcesses[] = {
        L"StartMenuExperienceHost.exe", L"SearchHost.exe", L"ShellExperienceHost.exe",
        L"ShellHost.exe", L"Widgets.exe", L"WidgetsBoard.exe", L"LockApp.exe"
    };
    for (auto name : shellProcesses) if (_wcsicmp(fileName, name) == 0) return false;
    return true;
}

bool idleForMouse() {
    LASTINPUTINFO last{sizeof(last)};
    if (!GetLastInputInfo(&last) || GetTickCount() - last.dwTime < 50000) return false;
    const int keys[] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2,
                        VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN};
    for (int key : keys) if (GetAsyncKeyState(key) & 0x8000) return false;
    return true;
}

LONG absolutePixel(int pixel, int origin, int extent) {
    // Use the center of the pixel's interval in SendInput's 16-bit coordinate space.
    return static_cast<LONG>(((static_cast<LONGLONG>(pixel) - origin) * 2 + 1) * 32768 / extent);
}

void simulateActivity(HWND window) {
    if (!awake || !mouseRequested || !idleForMouse() || !activeDesktop()) return;
    QUERY_USER_NOTIFICATION_STATE state{};
    BOOL saver = FALSE;
    GUITHREADINFO gui{sizeof(gui)};
    if (FAILED(SHQueryUserNotificationState(&state)) ||
        state == QUNS_NOT_PRESENT || state == QUNS_BUSY || state == QUNS_RUNNING_D3D_FULL_SCREEN ||
        state == QUNS_PRESENTATION_MODE ||
        !SystemParametersInfoW(SPI_GETSCREENSAVERRUNNING, 0, &saver, 0) || saver ||
        !GetGUIThreadInfo(0, &gui) || gui.hwndCapture ||
        (gui.flags & (GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_SYSTEMMENUMODE | GUI_INMOVESIZE))) return;
    POINT cursor;
    if (!GetCursorPos(&cursor) || !canClickWindow(WindowFromPoint(cursor))) return;
    const int left = GetSystemMetrics(SM_XVIRTUALSCREEN), top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int width = GetSystemMetrics(SM_CXVIRTUALSCREEN), height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (width < 2 || height < 1 || width > 65536 || height > 65536) return;
    POINT neighbor{cursor.x + 1, cursor.y};
    if (!MonitorFromPoint(neighbor, MONITOR_DEFAULTTONULL)) neighbor.x = cursor.x - 1;
    if (!MonitorFromPoint(neighbor, MONITOR_DEFAULTTONULL)) return;

    INPUT events[4]{};
    for (auto& event : events) {
        event.type = INPUT_MOUSE;
        // Identify our events so the live test can confine them to its click recorder.
        event.mi.dwExtraInfo = 0x53544159; // "STAY"
    }
    for (int i = 0; i < 2; ++i) {
        events[i].mi.dx = absolutePixel(i == 0 ? neighbor.x : cursor.x, left, width);
        events[i].mi.dy = absolutePixel(cursor.y, top, height);
        events[i].mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    }
    const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
    events[2].mi.dwFlags = swapped ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN;
    events[3].mi.dwFlags = swapped ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP;
    POINT current;
    if (!GetCursorPos(&current) || current.x != cursor.x || current.y != cursor.y || !idleForMouse()) return;
    const UINT sent = SendInput(ARRAYSIZE(events), events, sizeof(INPUT));
    if (sent == 3) SendInput(1, &events[3], sizeof(INPUT));
    if (sent == ARRAYSIZE(events)) lastNotice = nullptr;
    else reportNotice(window, L"Windows blocked mouse activity. Screen stays on.");
}

void showWindow(HWND window) {
    ShowWindow(window, SW_RESTORE);
    SetForegroundWindow(window);
}

void trayMenu(HWND window, POINT point) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    const bool visible = IsWindowVisible(window) && !IsIconic(window);
    AppendMenuW(menu, MF_STRING, openWindow, L"Open");
    if (visible) AppendMenuW(menu, MF_STRING, hideWindow, L"Hide to tray");
    AppendMenuW(menu, MF_STRING, IDC_POWER, awake ? L"Turn off" : L"Turn on");
    AppendMenuW(menu, MF_STRING | (mouseRequested ? MF_CHECKED : 0),
                IDC_MOUSE, L"Move and click the mouse when idle");
    if (lastNotice) AppendMenuW(menu, MF_DISABLED, 0, lastNotice);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, quitApp, L"Quit");
    if (point.x == -1 && point.y == -1) GetCursorPos(&point);
    SetForegroundWindow(window);
    const int choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                      point.x, point.y, 0, window, nullptr);
    DestroyMenu(menu);
    PostMessageW(window, WM_NULL, 0, 0);
    if (choice) SendMessageW(window, WM_COMMAND, MAKEWPARAM(choice, 0), 0);
}

INT_PTR CALLBACK dialogProc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == taskbarCreated && taskbarCreated != 0) {
        // DPI changes can also broadcast this message while the icon still exists.
        updateTray(window);
        return TRUE;
    }
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowTextW(window, L"Stay Alive");
        SetDialogDpiChangeBehavior(window, DDC_DISABLE_ALL, DDC_DISABLE_ALL);
        SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(powerIcon(true, 48)));
        SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(powerIcon(true, 16)));
        SetWindowSubclass(GetDlgItem(window, IDC_POWER), buttonProc, 1, 0);
        sizeToMonitor(window);
        refreshButton(window);
        updateTray(window);
        return TRUE;
    case WM_SIZE: {
        HWND button = GetDlgItem(window, IDC_POWER);
        if (button) MoveWindow(button, 0, 0, LOWORD(lParam), HIWORD(lParam), TRUE);
        return TRUE;
    }
    case WM_WINDOWPOSCHANGED:
        if (sizedMonitor) sizeToMonitor(window);
        return FALSE; // Default processing delivers WM_SIZE.
    case WM_DISPLAYCHANGE:
        if (sizedMonitor) sizeToMonitor(window, true);
        return TRUE;
    case WM_DPICHANGED: {
        const RECT* proposed = reinterpret_cast<RECT*>(lParam);
        sizeToMonitor(window, true, proposed);
        return TRUE;
    }
    case WM_DRAWITEM:
        if (wParam == IDC_POWER) {
            drawPower(*reinterpret_cast<DRAWITEMSTRUCT*>(lParam));
            return TRUE;
        }
        break;
    case WM_CONTEXTMENU: {
        POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (p.x == -1 && p.y == -1) {
            RECT r;
            GetWindowRect(window, &r);
            p = {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
        }
        trayMenu(window, p);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case openWindow: showWindow(window); return TRUE;
        case hideWindow: SendMessageW(window, WM_CLOSE, 0, 0); return TRUE;
        case quitApp: DestroyWindow(window); return TRUE;
        case IDOK: case IDC_POWER: toggle(window); return TRUE;
        case IDC_MOUSE: mouseRequested = !mouseRequested; updateMouseTimer(window); return TRUE;
        case IDCANCEL: SendMessageW(window, WM_CLOSE, 0, 0); return TRUE;
        }
        break;
    case WM_TIMER:
        if (wParam == mouseTimer) simulateActivity(window);
        return TRUE;
    case trayMessage:
        switch (LOWORD(lParam)) {
        case WM_LBUTTONUP: case NIN_SELECT: case NIN_KEYSELECT: showWindow(window); break;
        case WM_CONTEXTMENU: trayMenu(window, {GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)}); break;
        case WM_RBUTTONUP:
            if (!trayVersion4) trayMenu(window, {-1, -1});
            break;
        }
        return TRUE;
    case reopenMessage: showWindow(window); return TRUE;
    case WM_CLOSE:
        if (trayInstalled) ShowWindow(window, SW_HIDE);
        else DestroyWindow(window);
        return TRUE;
    case WM_ENDSESSION:
        if (wParam) DestroyWindow(window);
        return TRUE;
    case WM_DESTROY: {
        KillTimer(window, mouseTimer);
        if (awake) SetThreadExecutionState(ES_CONTINUOUS);
        NOTIFYICONDATAW icon{sizeof(icon)};
        icon.hWnd = window;
        icon.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &icon);
        PostQuitMessage(0);
        return TRUE;
    }
    }
    return FALSE;
}
} // namespace

int WINAPI wWinMain(HINSTANCE app, HINSTANCE, PWSTR, int) {
    instance = app;
    HANDLE singleton = CreateMutexW(nullptr, FALSE, L"Local\\StayAlive.Windows.Instance");
    if (!singleton) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // The first instance may still be creating its dialog.
        HWND existing = nullptr;
        for (int i = 0; i < 100 && !existing; ++i) {
            existing = FindWindowW(windowClass, nullptr);
            if (!existing) Sleep(30);
        }
        if (existing) {
            DWORD owner = 0;
            GetWindowThreadProcessId(existing, &owner);
            AllowSetForegroundWindow(owner);
            PostMessageW(existing, reopenMessage, 0, 0);
        }
        CloseHandle(singleton);
        return existing ? 0 : 1;
    }

    WNDCLASSW cls{};
    cls.lpfnWndProc = DefDlgProcW;
    cls.cbWndExtra = DLGWINDOWEXTRA;
    cls.hInstance = instance;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hIcon = powerIcon(true, 32);
    cls.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    cls.lpszClassName = windowClass;
    if (!RegisterClassW(&cls)) { CloseHandle(singleton); return 1; }
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    HWND window = CreateDialogW(instance, MAKEINTRESOURCEW(IDD_MAIN), nullptr, dialogProc);
    if (!window) { CloseHandle(singleton); return 1; }
    ShowWindow(window, SW_SHOWNORMAL);
    MSG msg{};
    BOOL result;
    while ((result = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        if (!IsDialogMessageW(window, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    CloseHandle(singleton);
    return result == -1 ? 1 : 0;
}
