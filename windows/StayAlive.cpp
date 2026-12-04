#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <wtsapi32.h>
#include <cwchar>
#include "resource.h"

namespace {
constexpr wchar_t windowClass[] = L"StayAlive.Windows.Main";
constexpr UINT trayMessage = WM_APP + 1;
constexpr UINT reopenMessage = WM_APP + 2;
constexpr UINT_PTR mouseTimer = 1;
enum TrayCommand { openWindow = 10, quitApp = 12 };

HINSTANCE instance;
bool awake = false;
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
    if (trayInstalled && Shell_NotifyIconW(NIM_MODIFY, &icon)) return;
    trayInstalled = Shell_NotifyIconW(NIM_ADD, &icon) != FALSE;
    if (trayInstalled) {
        icon.uVersion = NOTIFYICON_VERSION_4;
        trayVersion4 = Shell_NotifyIconW(NIM_SETVERSION, &icon) != FALSE;
    } else if (!IsWindowVisible(window)) {
        ShowWindow(window, SW_SHOWNORMAL);
    }
}

void refreshButton(HWND window, UINT dpi) {
    SendDlgItemMessageW(window, IDC_POWER, BM_SETIMAGE, IMAGE_ICON,
                        reinterpret_cast<LPARAM>(powerIcon(awake, MulDiv(80, dpi, 96))));
    SetDlgItemTextW(window, IDC_POWER, awake ? L"Turn off" : L"Turn on");
    SetDlgItemTextW(window, IDC_STATUS, awake ? L"Screen stays on" : L"Off - normal sleep");
}

bool mouseEnabled(HWND window) {
    return awake && IsDlgButtonChecked(window, IDC_MOUSE) == BST_CHECKED;
}

void updateMouseTimer(HWND window) {
    SetDlgItemTextW(window, IDC_NOTICE, L"");
    if (!mouseEnabled(window)) {
        KillTimer(window, mouseTimer);
    } else if (!SetTimer(window, mouseTimer, 60000, nullptr)) {
        CheckDlgButton(window, IDC_MOUSE, BST_UNCHECKED);
        SetDlgItemTextW(window, IDC_NOTICE, L"Windows could not start mouse activity.");
    }
}

void toggle(HWND window) {
    const EXECUTION_STATE flags = awake ? ES_CONTINUOUS :
        ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED;
    if (!SetThreadExecutionState(flags)) {
        SetDlgItemTextW(window, IDC_NOTICE, L"Windows could not change the power request.");
        ShowWindow(window, SW_RESTORE);
        return;
    }
    awake = !awake;
    updateMouseTimer(window);
    refreshButton(window, GetDpiForWindow(window));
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
        L"ShellHost.exe", L"LockApp.exe"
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
    if (!mouseEnabled(window) || !idleForMouse() || !activeDesktop()) return;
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
    SetDlgItemTextW(window, IDC_NOTICE, sent == ARRAYSIZE(events) ? L"" :
                    L"Windows blocked mouse activity. Screen stays on.");
}

void showWindow(HWND window) {
    ShowWindow(window, SW_RESTORE);
    SetForegroundWindow(window);
}

void trayMenu(HWND window, POINT point) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, openWindow, L"Open");
    AppendMenuW(menu, MF_STRING, IDC_POWER, awake ? L"Turn off" : L"Turn on");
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
        SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(powerIcon(true, 48)));
        SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(powerIcon(true, 16)));
        refreshButton(window, GetDpiForWindow(window));
        updateTray(window);
        return TRUE;
    case WM_DPICHANGED:
        refreshButton(window, HIWORD(wParam));
        return FALSE; // Let the dialog manager scale the controls.
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case openWindow: showWindow(window); return TRUE;
        case quitApp: DestroyWindow(window); return TRUE;
        case IDC_POWER: toggle(window); return TRUE;
        case IDC_MOUSE: updateMouseTimer(window); return TRUE;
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
