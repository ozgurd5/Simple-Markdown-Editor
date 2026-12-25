"""Drives the real program from outside: starts it with settings of its own, sends it commands, takes pictures of it."""
import ctypes, os, struct, subprocess, tempfile, time
from ctypes import wintypes as w
from pathlib import Path
import hidden

hidden.hide()  # first of all: from here on it runs where nobody sees it

root = Path(__file__).resolve().parent.parent
exe = Path(os.environ.get("SME_EXE", root / "build" / "SimpleMarkdownEditor.exe"))
user, gdi = ctypes.WinDLL("user32", use_last_error=True), ctypes.WinDLL("gdi32")
user.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
user.SendMessageTimeoutW.argtypes = [w.HWND, w.UINT, ctypes.c_size_t, ctypes.c_ssize_t, w.UINT, w.UINT, ctypes.POINTER(ctypes.c_size_t)]
user.PostMessageW.argtypes = [w.HWND, w.UINT, ctypes.c_size_t, ctypes.c_ssize_t]
user.FindWindowExW.argtypes = [w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR]
user.FindWindowExW.restype = user.FindWindowW.restype = user.GetFocus.restype = user.GetDlgItem.restype = w.HWND
user.FindWindowW.argtypes = [w.LPCWSTR, w.LPCWSTR]
user.EnumChildWindows.argtypes = [w.HWND, ctypes.c_void_p, w.LPARAM]
for f in ("GetWindowDC", "GetDC"): getattr(user, f).restype = w.HDC; getattr(user, f).argtypes = [w.HWND]
user.LoadIconW.restype, user.LoadIconW.argtypes = ctypes.c_ssize_t, [w.HINSTANCE, ctypes.c_void_p]
user.ReleaseDC.argtypes = [w.HWND, w.HDC]
user.PrintWindow.argtypes = [w.HWND, w.HDC, w.UINT]
gdi.CreateCompatibleDC.restype = w.HDC; gdi.CreateCompatibleDC.argtypes = [w.HDC]
gdi.CreateDIBSection.restype = w.HBITMAP
gdi.CreateDIBSection.argtypes = [w.HDC, ctypes.c_void_p, w.UINT, ctypes.POINTER(ctypes.c_void_p), w.HANDLE, w.DWORD]
gdi.SelectObject.argtypes = [w.HDC, w.HGDIOBJ]; gdi.DeleteObject.argtypes = [w.HGDIOBJ]; gdi.DeleteDC.argtypes = [w.HDC]

OPEN, SAVE, SAVE_AS, REFRESH, WRITE, SPLIT, PREVIEW, FIND, FIND_NEXT, FIND_BEFORE, FIND_CLOSE, BACK, FORWARD, MENU, ZOOM_IN, ZOOM_OUT, ZOOM_RESET, CHECK, \
    HEADINGS, BOLD, ITALIC, LINK, FEATURES, SHOW_IN_FOLDER = range(100, 124)
RECENT, RECENT_CLEAR = 300, 399
SCI_GETLENGTH, SCI_GOTOPOS, SCI_UNDO, SCI_GETFIRSTVISIBLELINE, SCI_LINESCROLL, SCI_GETMODIFY, SCI_GETLINECOUNT, SCI_GETCURRENTPOS = 2006, 2025, 2176, 2152, 2168, 2159, 2154, 2008


def until(test, seconds=5, what="condition"):
    end = time.time() + seconds
    while time.time() < end:
        got = test()
        if got: return got
        time.sleep(0.01)
    raise AssertionError(f"timed out: {what}")


class App:
    dpi, icon = 96, 32512
    running = []  # all that were started, for whoever has to clear up after a failure

    def __init__(self, *args, settings="", size=(1100, 900), show=0, program=None):
        """`show`: how whoever starts it wants the window (1: as Explorer does); without one it is left out of the way."""
        self.home, self.slowest = tempfile.TemporaryDirectory(), 0
        folder = Path(self.home.name) / "Simple Markdown Editor"
        folder.mkdir()
        self.settings = folder / "settings.ini"
        self.settings.write_text(settings + f"\nlast_place = 60 40 {size[0]} {size[1]}\n", encoding="utf8")
        self.told = tempfile.TemporaryFile()  # what Explorer would have been told
        self.process = subprocess.Popen([program or exe, *([] if show else ["--quiet"]), "--no-explorer", *map(str, args)] if not os.environ.get("SME_SHOW") else [program or exe, "--quiet", *map(str, args)], stdout=self.told, env={**os.environ, "APPDATA": self.home.name},
                                        startupinfo=None if not show else subprocess.STARTUPINFO(dwFlags=1, wShowWindow=show))
        App.running.append(self.process)
        self.window = until(self._find, what="window")
        until(lambda: user.IsWindowVisible(self.window), what="visible")
        self.send(self.window, 0)  # it answers once its first picture is drawn
        self.lift()

    def _windows(self):
        found = []
        @ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
        def each(h, _):
            pid = w.DWORD()
            user.GetWindowThreadProcessId(h, ctypes.byref(pid))
            if pid.value == self.process.pid: found.append((h, self.name(h)))
            return True
        user.EnumWindows(each, 0)
        return found

    def name(self, h):
        b = ctypes.create_unicode_buffer(100)
        user.GetClassNameW(h, b, 100)
        return b.value

    def _find(self): return next((h for h, c in self._windows() if c == "SimpleMarkdownEditor"), None)
    def dialog(self): return next((h for h, c in self._windows() if c == "#32770" and user.IsWindowVisible(h)), None)
    def child(self, name): return user.FindWindowExW(self.window, None, name, None)
    @property
    def editor(self): return self.child("Scintilla")
    @property
    def preview(self): return self.child("SimpleMarkdownPreview")
    @property
    def box(self): return user.GetDlgItem(w.HWND(self.window), 1)
    @property
    def features_window(self): return next((h for h, c in self._windows() if c == "SimpleMarkdownFeatures"), None)
    @property
    def headings(self): return self.child("SimpleMarkdownHeadings")
    def tip(self):
        """What the notes say that are on the screen: the one of a button, or a message without room in the bar."""
        said = []
        for h, c in self._windows():
            if c == "tooltips_class32" and user.IsWindowVisible(w.HWND(h)):
                b = ctypes.create_unicode_buffer(300); self.send(h, 0xD, 300, ctypes.addressof(b)); said.append(b.value)
        return said
    def tip_place(self):
        r = w.RECT(); user.GetWindowRect(w.HWND(next(h for h, c in self._windows() if c == "tooltips_class32" and user.IsWindowVisible(w.HWND(h)))), ctypes.byref(r)); return r
    def scale(self, dpi):
        """Moves its windows to a screen of another scale, as far as they can tell."""
        self.send(self.window, 0x8001, dpi); self.dpi = dpi; self.settle()
    def explorer(self):
        self.told.seek(0); return self.told.read().decode().split("\n")[:-1]
    def text(self):
        """What is in the editor, letter by letter: it takes no memory of ours."""
        n = self.sci(SCI_GETLENGTH)
        return bytes(self.sci(2007, i) & 0xff for i in range(n)).decode()

    def send(self, h, m, a=0, b=0):
        r, asked = ctypes.c_size_t(), time.perf_counter()
        # A save can take seconds on a computer that is busy. Whether that is a freeze is asked by answers().
        if not user.SendMessageTimeoutW(h, m, a, b, 0, 20000, ctypes.byref(r)): raise AssertionError("the program does not answer")
        self.slowest = max(self.slowest, time.perf_counter() - asked)
        return ctypes.c_ssize_t(r.value).value

    def sci(self, m, a=0, b=0): return self.send(self.editor, m, a, b)
    def command(self, c, wait=True):
        """Without `wait` it may ask something. With it the command is over when this comes back, however busy the computer is."""
        if not wait: user.PostMessageW(self.window, 0x111, c, 0); return
        self.send(self.window, 0x111, c); self.settle()
    def handled(self):
        """Waits until it has taken every message that was posted to it: what is sent overtakes those. An icon goes to the preview,
        which shows none, behind them, and is asked for until it is there; once more for what the first ones have posted."""
        for _ in range(2):
            self.icon = 65025 - self.icon; wanted = user.LoadIconW(None, ctypes.c_void_p(self.icon))
            user.PostMessageW(self.preview, 0x80, 1, wanted); until(lambda: self.process.poll() is not None or self.send(self.preview, 0x7F, 1) == wanted, 20, "it to take its messages")
    def settle(self, seconds=0.08):
        self.handled()
        time.sleep(seconds)
        self.send(self.window, 0)
    def focus(self):
        i = (ctypes.c_byte * 72)(); ctypes.c_uint.from_buffer(i).value = 72
        user.GetGUIThreadInfo(user.GetWindowThreadProcessId(w.HWND(self.window), None), ctypes.byref(i))
        return ctypes.c_void_p.from_buffer(i, 16).value
    def type(self, text):
        for c in text: self.send(self.editor, *((0x100, 0x0D) if c == "\r" else (0x102, ord(c))))
        self.settle()
    def lift(self):
        """What the user holds down while a program starts counts as held there, on a desktop of its own too, until it hears otherwise."""
        thread, mine = user.GetWindowThreadProcessId(w.HWND(self.window), None), ctypes.windll.kernel32.GetCurrentThreadId()
        assert user.AttachThreadInput(mine, thread, True)
        user.SetKeyboardState((ctypes.c_ubyte * 256)()); user.AttachThreadInput(mine, thread, False)
    def press(self, key, *held, to=None, settle=True, again=False):
        """A key with Ctrl (0x11), Shift (0x10) or Alt (0x12) held, for the program alone: the real keyboard is left out of it.
        `again`: what Windows sends while a key stays down."""
        thread, mine = user.GetWindowThreadProcessId(w.HWND(self.window), None), ctypes.windll.kernel32.GetCurrentThreadId()
        assert user.AttachThreadInput(mine, thread, True)
        try:
            state = (ctypes.c_ubyte * 256)()
            for k in held: state[k] = 0x80
            user.SetKeyboardState(state)
            user.PostMessageW(to or self.editor or self.preview, 0x104 if 0x12 in held or key == 0x79 else 0x100, key, (1 << 30 if again else 0) | user.MapVirtualKeyW(key, 0) << 16 | 1)
            self.handled()
            user.SetKeyboardState((ctypes.c_ubyte * 256)())
        finally: user.AttachThreadInput(mine, thread, False)
        if settle: self.settle()
    def title(self, h=None):
        b = ctypes.create_unicode_buffer(500)
        user.InternalGetWindowText(h or self.window, b, 500)
        return b.value
    def buttons(self):
        """The words on the buttons of the question or message on screen."""
        d, found = until(self.dialog, what="a question"), []
        @ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
        def each(h, _):
            if self.name(h) == "Button" and user.IsWindowVisible(h): found.append(self.title(h))
            return True
        time.sleep(.1); user.EnumChildWindows(d, each, 0); return found
    def answer(self, index, settle=True):
        """Presses a button of the question on screen; -1 leaves it."""
        d = until(self.dialog, what="a question")
        time.sleep(0.1)
        user.PostMessageW(d, 0x400 + 102, 2 if index < 0 else 1000 + index, 0)
        until(lambda: self.dialog() != d, what="the question to go")
        if settle: self.settle()
    def choose(self, path):
        """Types a path into Windows' own window for opening or saving, and presses its button."""
        d = until(self.dialog, what="a file window")
        def field():
            found = []
            @ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
            def each(h, _):
                if self.name(h) == "Edit" and user.IsWindowVisible(h): found.append(h)
                return True
            user.EnumChildWindows(d, each, 0)
            return found and found[0]
        h = until(field, what="its field for the name"); time.sleep(.3)
        b = ctypes.create_unicode_buffer(str(path))
        self.send(h, 0xC, 0, ctypes.addressof(b)); user.PostMessageW(d, 0x111, 1, 0)
        until(lambda: self.dialog() != d, what="the file window to go")
        self.settle()
    def close(self, answer=None):
        user.PostMessageW(self.window, 0x10, 0, 0)
        if answer is not None: self.answer(answer, settle=False)
        asked = time.perf_counter(); code = self.process.wait(20); self.slowest = max(self.slowest, time.perf_counter() - asked)
        self.told.close()
        text = self.settings.read_text(encoding="utf8") if self.settings.exists() else ""
        self.home.cleanup()
        return code, text
    def scroll(self):
        """Position and range of the preview's scroll bar."""
        i = (ctypes.c_uint * 7)(28, 7)
        user.GetScrollInfo(w.HWND(self.preview), 1, ctypes.byref(i))
        return i[5], i[3], i[4]
    def worked(self):
        """The seconds of processor time that it has had: unlike the time on the clock they are the same on a busy computer."""
        t = [w.FILETIME() for _ in range(4)]; ctypes.windll.kernel32.GetProcessTimes(w.HANDLE(int(self.process._handle)), *map(ctypes.byref, t))
        return sum((f.dwHighDateTime << 32 | f.dwLowDateTime) / 1e7 for f in t[2:])
    def answers(self):
        """Whether it has always answered before Windows would have called it "not responding", which is after five seconds."""
        return self.slowest < 5
    def exact(self):
        """Waits until the preview has measured all there is, which it does whenever nothing else is to be done."""
        since, was = time.time(), self.scroll()[1]
        while time.time() - since < .3:
            time.sleep(.02)
            if (now := self.scroll()[1]) != was: since, was = time.time(), now
    def picture(self, path=None, h=None):
        """The window as (width, height, bytes in BGRX), saved too when there is a path."""
        h = h or self.window
        r = w.RECT()
        user.GetWindowRect(w.HWND(h), ctypes.byref(r))
        width, height = r.right - r.left, r.bottom - r.top
        screen = user.GetDC(None)
        dc = gdi.CreateCompatibleDC(screen)
        info = struct.pack("IiiHHIIiiII", 40, width, -height, 1, 32, 0, 0, 0, 0, 0, 0)
        bits = ctypes.c_void_p()
        bitmap = gdi.CreateDIBSection(dc, info, 0, ctypes.byref(bits), None, 0)
        old = gdi.SelectObject(dc, bitmap)
        # Of a window that has only just appeared Windows may have no picture yet, or only that of its frame: what is inside is
        # black then. Nothing of ours is.
        c, o = w.RECT(), w.POINT(); user.GetClientRect(w.HWND(h), ctypes.byref(c)); user.ClientToScreen(w.HWND(h), ctypes.byref(o))
        left, rows = o.x - r.left, range(o.y - r.top, o.y - r.top + c.bottom)
        for _ in range(200):
            user.PrintWindow(h, dc, 2)
            gdi.GdiFlush()
            data = ctypes.string_at(bits, width * height * 4)
            if sum(data[(y * width + left) * 4:(y * width + left + c.right) * 4:4].count(0) for y in rows) <= c.right * c.bottom // 4: break
            time.sleep(0.02)
        else: raise AssertionError("the window stays black")
        gdi.SelectObject(dc, old); gdi.DeleteObject(bitmap); gdi.DeleteDC(dc); user.ReleaseDC(None, screen)
        if path:
            from PIL import Image
            Image.frombuffer("RGB", (width, height), data, "raw", "BGRX", 0, 1).save(path)
        return width, height, data
