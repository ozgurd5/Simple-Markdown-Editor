"""Runs a test on a desktop of its own that is never on screen: its windows neither show up nor take the keyboard.
Whatever uses driver.py goes there by itself; SME_SHOW=1 keeps it on the screen.
Anything else: python tests/hidden.py <program> [arguments...]
A clipboard belongs to all desktops of a window station, so a test that uses one asks for a station of its own too."""
import ctypes, msvcrt, os, subprocess, sys
from ctypes import wintypes as w

user, kernel = ctypes.WinDLL("user32", use_last_error=True), ctypes.WinDLL("kernel32", use_last_error=True)
user.CreateDesktopW.restype = user.GetThreadDesktop.restype = w.HANDLE
user.CreateDesktopW.argtypes = [w.LPCWSTR, ctypes.c_void_p, ctypes.c_void_p, w.DWORD, w.DWORD, ctypes.c_void_p]
user.CreateWindowStationW.restype = user.GetProcessWindowStation.restype = w.HANDLE
user.CreateWindowStationW.argtypes, user.SetProcessWindowStation.argtypes = [w.LPCWSTR, w.DWORD, w.DWORD, ctypes.c_void_p], [w.HANDLE]
user.GetUserObjectInformationW.argtypes = [w.HANDLE, ctypes.c_int, ctypes.c_void_p, w.DWORD, ctypes.c_void_p]
kernel.CreateJobObjectW.restype = w.HANDLE
kernel.CreateJobObjectW.argtypes = [ctypes.c_void_p, w.LPCWSTR]
kernel.SetInformationJobObject.argtypes = [w.HANDLE, ctypes.c_int, ctypes.c_void_p, w.DWORD]
kernel.AssignProcessToJobObject.argtypes = [w.HANDLE, w.HANDLE]
kernel.ResumeThread.argtypes = [w.HANDLE]
kernel.WaitForSingleObject.argtypes = [w.HANDLE, w.DWORD]
kernel.GetExitCodeProcess.argtypes = [w.HANDLE, ctypes.POINTER(w.DWORD)]
kernel.SetHandleInformation.argtypes = [w.HANDLE, w.DWORD, w.DWORD]
kernel.CreateProcessW.argtypes = [w.LPCWSTR, w.LPWSTR, ctypes.c_void_p, ctypes.c_void_p, w.BOOL, w.DWORD, ctypes.c_void_p, w.LPCWSTR, ctypes.c_void_p, ctypes.c_void_p]


class Startup(ctypes.Structure):
    _fields_ = [("size", w.DWORD), ("a", w.LPWSTR), ("desktop", w.LPWSTR), ("title", w.LPWSTR), ("b", w.DWORD * 7), ("flags", w.DWORD),
                ("show", w.WORD), ("c", w.WORD), ("d", ctypes.c_void_p), ("input", w.HANDLE), ("output", w.HANDLE), ("error", w.HANDLE)]


class Process(ctypes.Structure):
    _fields_ = [("process", w.HANDLE), ("thread", w.HANDLE), ("id", w.DWORD), ("thread_id", w.DWORD)]


def need(ok):
    if not ok: raise ctypes.WinError(ctypes.get_last_error())
    return ok


def name_of(thing):
    name = ctypes.create_unicode_buffer(200)
    need(user.GetUserObjectInformationW(thing, 2, name, 400, None))
    return name.value


def is_hidden(): return name_of(user.GetThreadDesktop(kernel.GetCurrentThreadId())).startswith("sme-tests-")
def has_own_clipboard(): return is_hidden() and name_of(user.GetProcessWindowStation()) != "WinSta0"


def run(words, own_clipboard=False):
    """Runs a program there and gives back its exit code. What it started ends with it, and all of it when this one is stopped."""
    name = f"sme-tests-{os.getpid()}"
    if own_clipboard:
        before, station = user.GetProcessWindowStation(), need(user.CreateWindowStationW(None, 0, 0x10000000, None))
        need(user.SetProcessWindowStation(station))
    desktop = need(user.CreateDesktopW(name, None, None, 0, 0x10000000, None))  # it lasts as long as somebody is on it
    if own_clipboard: name = f"{name_of(station)}\\{name}"; need(user.SetProcessWindowStation(before))
    job = need(kernel.CreateJobObjectW(None, None))
    limits = (ctypes.c_ubyte * 144)(); ctypes.c_uint.from_buffer(limits, 16).value = 0x2000  # it ends when its last handle closes
    need(kernel.SetInformationJobObject(job, 9, limits, 144))
    handles = [msvcrt.get_osfhandle(i) for i in range(3)]
    for h in handles: kernel.SetHandleInformation(h, 1, 1)
    start, process = Startup(desktop=name, flags=0x100, input=handles[0], output=handles[1], error=handles[2]), Process()
    start.size = ctypes.sizeof(start)
    line = ctypes.create_unicode_buffer(subprocess.list2cmdline(words))
    sys.stdout.flush()
    need(kernel.CreateProcessW(None, line, None, None, True, 4, None, None, ctypes.byref(start), ctypes.byref(process)))
    need(kernel.AssignProcessToJobObject(job, process.process))
    kernel.ResumeThread(process.thread)
    while kernel.WaitForSingleObject(process.process, 200) == 0x102: pass  # in pieces, for Ctrl+C
    code = w.DWORD(); kernel.GetExitCodeProcess(process.process, ctypes.byref(code))
    return code.value


def hide(own_clipboard=False):
    """Starts the running script again over there, unless that is where it is."""
    if has_own_clipboard() if own_clipboard else os.environ.get("SME_SHOW") or is_hidden(): return
    sys.stdout.flush()
    os._exit(run([sys.executable, *sys.orig_argv[1:]], own_clipboard))


if __name__ == "__main__": sys.exit(run(sys.argv[1:]))
