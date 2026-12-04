"""Live five-minute Windows release measurements. Run with Python 3 and psutil."""

import ctypes as c
from ctypes import wintypes as w
import json
from pathlib import Path
import subprocess
import sys
import time
import uuid

import psutil


user = c.WinDLL("user32", use_last_error=True)
kernel = c.WinDLL("kernel32", use_last_error=True)
long_ptr = c.c_ssize_t
proc_type = c.WINFUNCTYPE(long_ptr, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
hook_type = c.WINFUNCTYPE(long_ptr, c.c_int, w.WPARAM, w.LPARAM)


def api(dll, name, result, *arguments):
    function = getattr(dll, name)
    function.argtypes = arguments
    function.restype = result
    return function


find = api(user, "FindWindowW", w.HWND, w.LPCWSTR, w.LPCWSTR)
child = api(user, "GetDlgItem", w.HWND, w.HWND, c.c_int)
send = api(user, "SendMessageW", long_ptr, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
point_window = api(user, "WindowFromPhysicalPoint", w.HWND, w.POINT)
cursor_position = api(user, "GetPhysicalCursorPos", w.BOOL, c.POINTER(w.POINT))
set_dpi_context = api(user, "SetThreadDpiAwarenessContext", c.c_void_p, c.c_void_p)
extra = api(user, "GetMessageExtraInfo", long_ptr)
old_proc = api(user, "CallWindowProcW", long_ptr, long_ptr, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
subclass = api(user, "SetWindowLongPtrW", long_ptr, w.HWND, c.c_int, long_ptr)
set_hook = api(user, "SetWindowsHookExW", w.HANDLE, c.c_int, hook_type, w.HINSTANCE, w.DWORD)
next_hook = api(user, "CallNextHookEx", long_ptr, w.HANDLE, c.c_int, w.WPARAM, w.LPARAM)
module = api(kernel, "GetModuleHandleW", w.HINSTANCE, w.LPCWSTR)
create = api(user, "CreateWindowExW", w.HWND, w.DWORD, w.LPCWSTR, w.LPCWSTR, w.DWORD,
             c.c_int, c.c_int, c.c_int, c.c_int, w.HWND, w.HMENU, w.HINSTANCE, w.LPVOID)
position = api(user, "SetWindowPos", w.BOOL, w.HWND, w.HWND, c.c_int, c.c_int,
               c.c_int, c.c_int, w.UINT)
notify = api(user, "RegisterPowerSettingNotification", w.HANDLE, w.HANDLE, w.LPVOID, w.DWORD)
power = api(c.WinDLL("powrprof"), "CallNtPowerInformation", w.LONG, c.c_int, w.LPVOID,
            w.DWORD, w.LPVOID, w.DWORD)


class MouseEvent(c.Structure):
    _fields_ = [("point", w.POINT), ("data", w.DWORD), ("flags", w.DWORD),
                ("time", w.DWORD), ("extra", c.c_size_t)]


class LastInput(c.Structure):
    _fields_ = [("size", w.UINT), ("tick", w.DWORD)]


def idle_seconds():
    last = LastInput(c.sizeof(LastInput), 0)
    if not user.GetLastInputInfo(c.byref(last)):
        raise c.WinError(c.get_last_error())
    return ((kernel.GetTickCount() - last.tick) & 0xffffffff) / 1000


def execution_state():
    state = w.DWORD()
    if power(16, None, 0, c.byref(state), c.sizeof(state)) != 0:
        raise RuntimeError("Could not query SystemExecutionState")
    return state.value


def measure(exe):
    if find("StayAlive.Windows.Main", None):
        raise RuntimeError("Quit the existing Stay Alive before running this test.")
    if not set_dpi_context(-4):
        raise c.WinError(c.get_last_error())
    # A no-activate native button is a harmless target for real mouse messages.
    target = create(0x08000080, "BUTTON", "Stay Alive click test", 0x80000000,
                    0, 0, 160, 54, None, None, module(None), None)
    if not target:
        raise c.WinError(c.get_last_error())
    delivered = []
    display = []
    discarded = 0
    marker = 0x53544159

    @proc_type
    def recorder(hwnd, message, wp, lp):
        if message in (0x0202, 0x0205) and extra() == marker:
            p = w.POINT()
            cursor_position(c.byref(p))
            delivered.append((round(time.monotonic(), 2), p.x, p.y))
        if message == 0x0218 and wp == 0x8013:  # PBT_POWERSETTINGCHANGE
            display.append((round(time.monotonic(), 2), c.c_ubyte.from_address(lp + 20).value))
        return old_proc(original, hwnd, message, wp, lp)

    @hook_type
    def guard(code, wp, lp):
        nonlocal discarded
        if code >= 0:
            event = MouseEvent.from_address(lp)
            if event.extra == marker:
                # Windows can enter the hook in a different DPI context from its
                # installer. MSLLHOOKSTRUCT.pt is always in physical pixels.
                previous = set_dpi_context(-4)
                try:
                    if not previous or point_window(event.point) != target:
                        discarded += 1
                        return 1
                finally:
                    if previous:
                        set_dpi_context(previous)
        return next_hook(None, code, wp, lp)

    original = subclass(target, -4, c.cast(recorder, c.c_void_p).value)
    hook = set_hook(14, guard, module(None), 0)  # WH_MOUSE_LL
    if not original or not hook:
        raise c.WinError(c.get_last_error())
    guid = c.create_string_buffer(uuid.UUID("6fe69556-704a-47a0-8f24-c28d936fda47").bytes_le)
    registration = notify(target, guid, 0)
    process = None
    app = None
    owner = w.DWORD()
    results = {"exe_bytes": exe.stat().st_size, "system_flags_before": execution_state()}
    try:
        process = subprocess.Popen([str(exe)])
        until = time.monotonic() + 10
        while time.monotonic() < until and not app:
            app = find("StayAlive.Windows.Main", None)
            time.sleep(0.05)
        if app:
            user.GetWindowThreadProcessId(app, c.byref(owner))
        if owner.value != process.pid:
            raise RuntimeError("Could not find the test instance.")
        button = child(app, 1001)
        assert button
        frame, face = w.RECT(), w.RECT()
        assert user.GetWindowRect(app, c.byref(frame)) and user.GetWindowRect(button, c.byref(face))
        assert (face.left, face.top, face.right, face.bottom) == (frame.left, frame.top, frame.right, frame.bottom)
        results["window_pixels"] = [frame.right - frame.left, frame.bottom - frame.top]
        send(app, 0x0111, 1001, 0)  # WM_COMMAND from the power control or tray.
        send(app, 0x0010, 0, 0)  # Close to tray
        assert not user.IsWindowVisible(app)
        app_process = psutil.Process(process.pid)
        for optional in (False, True):
            if optional:
                send(app, 0x0111, 1003, 0)  # The checked mouse-activity menu item.
            state = execution_state()
            assert state & 3 == 3, f"Missing display/system request, flags={state}"
            cpu = app_process.cpu_times()
            started = time.monotonic()
            peak_private = 0
            longest_idle = 0
            message = w.MSG()
            while time.monotonic() - started < 300:
                while user.PeekMessageW(c.byref(message), None, 0, 0, 1):
                    user.TranslateMessage(c.byref(message))
                    user.DispatchMessageW(c.byref(message))
                idle = idle_seconds()
                longest_idle = max(longest_idle, idle)
                if optional and idle > 30:
                    point = w.POINT()
                    if cursor_position(c.byref(point)) and point_window(point) != target:
                        position(target, -1, point.x - 80, point.y - 27, 160, 54, 0x0050)
                if time.monotonic() - started >= 60:
                    peak_private = max(peak_private, app_process.memory_info().private)
                # Wake immediately for hook callbacks and window messages. The timeout
                # is only for sampling the app when the desktop is quiet.
                user.MsgWaitForMultipleObjectsEx(0, None, 50, 0x04ff, 0x0004)
            end_cpu = app_process.cpu_times()
            cpu_seconds = end_cpu.user + end_cpu.system - cpu.user - cpu.system
            elapsed = time.monotonic() - started
            sample = {"mouse_enabled": optional, "seconds": round(elapsed, 2),
                      "cpu_seconds": round(cpu_seconds, 6),
                      "one_core_percent": round(100 * cpu_seconds / elapsed, 6),
                      "peak_private_bytes_after_settle": peak_private,
                      "longest_input_idle_seconds": longest_idle, "system_flags": state,
                      "tagged_clicks_received": len(delivered), "guarded_events": discarded}
            results.setdefault("samples", []).append(sample)
            print(json.dumps(sample), flush=True)
        send(app, 0x0111, 1003, 0)
        send(app, 0x0111, 1001, 0)  # A hidden dialog's button ignores BM_CLICK.
        results["system_flags_after_off"] = execution_state()
        results["power_transition"] = ("verified" if not (results["system_flags_before"] & 3)
                                       and not (results["system_flags_after_off"] & 3)
                                       else "inconclusive: aggregate power flags include another request")
        results["display_events"] = display
        results["delivered"] = delivered
        results["idle_click"] = "observed" if delivered else "not observed during this sample"
    finally:
        if process and process.poll() is None:
            # Use the same command as the tray's Quit menu item.
            if app and owner.value == process.pid:
                user.PostMessageW(app, 0x0111, 12, 0)
            try:
                process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                process.terminate()
                process.wait(timeout=5)
        if registration:
            api(user, "UnregisterPowerSettingNotification", w.BOOL, w.HANDLE)(registration)
        api(user, "UnhookWindowsHookEx", w.BOOL, w.HANDLE)(hook)
        subclass(target, -4, original)
        user.DestroyWindow(target)
    print(json.dumps(results), flush=True)
    assert results["exe_bytes"] < 1024**2
    for sample in results["samples"]:
        assert sample["one_core_percent"] < 0.1
        assert 0 < sample["peak_private_bytes_after_settle"] < 15 * 1024**2
    assert not results["samples"][0]["tagged_clicks_received"] and not results["samples"][0]["guarded_events"]
    if discarded:
        assert delivered, "The guard saw input but no click reached the test target"
    if not results["system_flags_before"] & 3:
        assert not results["system_flags_after_off"] & 3, "Power flags remained set after switching off"


if __name__ == "__main__":
    if not __debug__:
        sys.exit("Run without -O so all acceptance checks are enabled.")
    measure(Path(__file__).resolve().parents[2] / "build" / "StayAlive.exe")
