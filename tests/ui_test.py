"""Tests of the real window. Each test has a program and a folder of its own, so several run at once.
Usage: python tests/ui_test.py [names...]"""
import re, shutil, sys, threading, traceback, winreg
from concurrent.futures import ThreadPoolExecutor

from driver import *

tests = {}
def test(f): tests[f.__name__] = f; return f
def on_screen(f): f.only = "SME_SHOW=1"; return f    # Windows' own Explorer shows its folder there, wherever it was asked from
def out_of_sight(f): f.only = "no SME_SHOW"; return f  # it asks the program what it would have told Explorer, which it says only there

def body(app, h):
    """The picture of one side without the scroll bar, which fades in and out on its own."""
    width, height, data = app.picture(h=h)
    cut = (width - 20) * 4
    return b"".join(data[y * width * 4: y * width * 4 + cut] for y in range(height))

def page(app, down=True): app.send(app.preview, 0x115, 3 if down else 2); app.settle()
def wheel(app, h, notches, keys=0): app.send(h, 0x20A, ((notches * 120) & 0xffff) << 16 | keys); app.settle()
def click(app, h, x, y):
    at = y << 16 | x
    user.PostMessageW(h, 0x201, 1, at); user.PostMessageW(h, 0x202, 0, at); app.settle(.2)
def find_text(app, text):
    b = ctypes.create_unicode_buffer(text)
    app.send(app.box, 0xC, 0, ctypes.addressof(b)); app.settle()
user.GetMenuStringW.argtypes = [w.HMENU, w.UINT, w.LPWSTR, ctypes.c_int, w.UINT]; user.GetMenuState.argtypes = [w.HMENU, w.UINT, w.UINT]
user.GetSubMenu.argtypes, user.GetSubMenu.restype, user.GetMenuItemCount.argtypes = [w.HMENU, ctypes.c_int], w.HMENU, [w.HMENU]
def menu_window(app): return next((h for h, c in app._windows() if c == "#32768" and user.IsWindowVisible(w.HWND(h))), None)
def open_menu(app): user.PostMessageW(app.window, 0x111, MENU, 0); return app.send(until(lambda: menu_window(app), what="the menu"), 0x1E1)
def close_menu(app): user.PostMessageW(app.window, 0x1F, 0, 0); until(lambda: not menu_window(app), what="the menu to go"); app.settle()
def menu_line(menu, i): b = ctypes.create_unicode_buffer(400); user.GetMenuStringW(menu, i, b, 400, 0x400); return b.value
def open_recent(app, index):
    """The menu knows the files that it shows, so it has to be opened first."""
    open_menu(app); close_menu(app); app.command(RECENT + index)
def place(h): r = w.RECT(); user.GetWindowRect(w.HWND(h), ctypes.byref(r)); return r
def bar_of(h): i = (ctypes.c_uint * 7)(28, 7); user.GetScrollInfo(w.HWND(h), 1, ctypes.byref(i)); return i[5], i[3], i[4]  # where a scroll bar is, how much there is and how much of it is seen
def draw_bar(app, h, by):
    """The mouse takes the bar near its upper end, draws it down and lets it go. Windows looks whether its button is down."""
    o, c, i, thread, mine = w.POINT(), w.RECT(), (ctypes.c_byte * 72)(), user.GetWindowThreadProcessId(w.HWND(h), None), ctypes.windll.kernel32.GetCurrentThreadId()
    user.ClientToScreen(w.HWND(h), ctypes.byref(o)); user.GetClientRect(w.HWND(h), ctypes.byref(c)); ctypes.c_uint.from_buffer(i).value = 72
    def held(): user.GetGUIThreadInfo(thread, ctypes.byref(i)); return ctypes.c_void_p.from_buffer(i, 24).value == h
    assert user.AttachThreadInput(mine, thread, True)
    try:
        state = (ctypes.c_ubyte * 256)(); state[1] = 0x80; user.SetKeyboardState(state)
        user.PostMessageW(h, 0xA1, 7, o.y + 30 << 16 | o.x + c.right + 8); until(held, what="the bar to be taken")
        for m in (0x200, 0x202): user.PostMessageW(h, m, m == 0x200, 30 + by << 16 | c.right + 8); time.sleep(.1)
        until(lambda: not held(), what="the bar to be let go")
    finally: user.SetKeyboardState((ctypes.c_ubyte * 256)()); user.AttachThreadInput(mine, thread, False)
    app.settle()
def go_to_heading(app, index):
    """With the wheel and a click. A line is 22 high here."""
    h = app.headings; lines = lambda: (bar_of(h)[0] // 22, (bar_of(h)[0] + bar_of(h)[2]) // 22 - 1)
    while not lines()[0] <= index <= lines()[1]: before = lines(); wheel(app, h, 1 if index < before[0] else -1); assert lines() != before
    click(app, h, 60, index * 22 + 11 - bar_of(h)[0]); app.send(h, 0x2A3); assert app.headings == h
def marked(app):
    """What the panel says the reader is at, and the lines in sight that have its color."""
    h = app.headings; width, height, d = app.picture(h=h); at = bar_of(h)[0]; ground = {(208, 214, 221), (75, 79, 86)}; high = 22 * app.dpi // 96
    return app.title(h), sorted({(y + at) // high for y in range(2, height) if tuple(d[(y * width + 4) * 4:][:3][::-1]) in ground})
def link_at(app):
    """Where the first pixel of a link's blue in the preview is: a place to click on."""
    width, height, d = app.picture(h=app.preview)
    for y in range(height):
        for x in range(width - 20):
            at = (y * width + x) * 4
            if d[at] > 190 and 85 < d[at + 1] < 160 and d[at + 2] < 45: return x + 2, y + 4  # not the edge of a black letter
    raise AssertionError("no link in sight")

LONG = "\n\n".join(f"## Part {i}\n\n" + f"Words of part {i}, enough of them to fill more than one line in a narrow window. " * (i % 4 + 1) +
                   (f"\n\n| a | b |\n|---|--:|\n| {i} | **{i * 7}** |" if i % 3 == 0 else f"\n\n- one\n- two `{i}`\n\n```\ncode {i}\n```") for i in range(60)) + "\n"

@test
def saves_what_is_typed(t):
    f = t / "a.md"; f.write_bytes(b"one\r\ntwo\r\n")
    a = App(f, settings="mode = write")
    a.type("X\r")
    assert a.title().startswith("\u25cf a.md"), a.title()
    a.command(SAVE)
    until(lambda: f.read_bytes() == b"X\r\none\r\ntwo\r\n" and a.title().startswith("a.md"), what="it to be saved")
    a.sci(SCI_UNDO); a.sci(SCI_UNDO); a.settle()
    assert a.title().startswith("\u25cf")
    assert [p.name for p in t.iterdir()] == ["a.md"]
    code, _ = a.close(1)
    assert code == 0 and f.read_bytes() == b"X\r\none\r\ntwo\r\n"

@test
def keeps_the_files_spelling(t):
    f = t / "u16.md"; f.write_bytes("# ş\n".encode("utf-16"))
    a = App(f, settings="mode = write")
    a.type("ğ\r"); a.command(SAVE); a.close()
    assert f.read_bytes() == "ğ\n# ş\n".encode("utf-16")

@test
def closing_asks_about_changes(t):
    f = t / "a.md"; f.write_text(newline="", data="one")
    a = App(f, settings="mode = write"); a.type("2")
    user.PostMessageW(a.window, 0x10, 0, 0); a.answer(-1)
    assert a.process.poll() is None and a.title().startswith("\u25cf")
    a.close(0)
    assert f.read_text() == "2one"

@test
def setup_can_close_it_but_not_lose_text(t):
    """What Setup sends before it replaces the program: WM_QUERYENDSESSION and WM_ENDSESSION with ENDSESSION_CLOSEAPP."""
    f = t / "a.md"; f.write_text(newline="", data="one")
    a = App(f, settings="mode = write"); a.type("2")
    assert a.send(a.window, 0x11, 0, 1) == 0 and not a.dialog()
    a.send(a.window, 0x16, 0, 1); a.settle()  # Windows' word that it goes on after all
    a.send(a.window, 0x16, 1, 1); a.settle(); assert a.process.poll() is None and a.text() == "2one", "typed after the answer was given"
    assert a.process.poll() is None and a.title().startswith("\u25cf")
    a.command(SAVE)
    a.command(SPLIT)
    assert a.send(a.window, 0x11, 0, 1) == 1
    a.send(a.window, 0x16, 1, 1)
    assert a.process.wait(20) == 0 and f.read_text() == "2one" and "mode = split" in a.settings.read_text()

@test
def refresh_reads_the_disk(t):
    f = t / "a.md"; f.write_text(newline="", data="first\n" * 5)
    a = App(f, settings="mode = split")
    f.write_text(newline="", data="second line\n" * 7)
    a.command(CHECK)
    a.command(REFRESH)
    assert not a.dialog() and a.sci(SCI_GETLENGTH) == f.stat().st_size and a.title().startswith("a.md")
    seen = body(a, a.preview)
    b = App(f, settings="mode = split"); b.settle(.2)
    assert body(b, b.preview) == seen
    b.close(); a.close()

@test
def refresh_in_the_preview_alone(t):
    f = t / "a.md"; f.write_text(newline="", data="first")
    a = App(f); before = body(a, a.preview)
    assert not a.editor, "the preview alone needs no editor"
    f.write_text(newline="", data="# second"); a.command(REFRESH)
    assert body(a, a.preview) != before
    a.close()

@test
def refresh_asks_and_undo_brings_back(t):
    f = t / "a.md"; f.write_text(newline="", data="disk")
    a = App(f, settings="mode = write"); a.type("mine ")
    f.write_text(newline="", data="newer disk")
    a.command(REFRESH, wait=False); a.answer(-1)
    assert a.sci(SCI_GETLENGTH) == 9
    a.command(REFRESH, wait=False); a.answer(0)
    assert a.sci(SCI_GETLENGTH) == 10 and a.title().startswith("a.md")
    a.sci(SCI_UNDO); a.settle()
    assert a.sci(SCI_GETLENGTH) == 9 and a.title().startswith("\u25cf")
    a.close(1); assert f.read_text() == "newer disk"

@test
def saving_over_a_changed_file_asks(t):
    f = t / "a.md"; f.write_text(newline="", data="disk")
    a = App(f, settings="mode = write"); a.type("mine ")
    f.write_text(newline="", data="theirs")
    a.command(SAVE, wait=False); a.answer(-1)
    assert f.read_text() == "theirs" and a.title().startswith("\u25cf")
    a.command(SAVE, wait=False); a.answer(0)
    assert f.read_text() == "mine disk" and a.title().startswith("a.md")
    a.type("!"); f.write_text(newline="", data="theirs again")
    a.command(SAVE, wait=False); a.answer(1)
    assert f.read_text() == "theirs again" and a.sci(SCI_GETLENGTH) == 12 and a.title().startswith("a.md")
    # Closing goes through the same question, and leaving that one keeps the window.
    a.type("?"); f.write_text(newline="", data="once more")
    user.PostMessageW(a.window, 0x10, 0, 0); a.answer(0); a.answer(-1)
    assert a.process.poll() is None and f.read_text() == "once more"
    a.close(1)

@test
def marks_refresh_when_the_disk_changed(t):
    f = t / "a.md"; f.write_text(newline="", data="one")
    a = App("--light", f)
    def marked():
        width, _, d = a.picture()
        return bytes((128, 213, 255)) in {d[(50 * width + x) * 4:(50 * width + x) * 4 + 3] for x in range(120, 185)}
    assert not marked()
    os.utime(f, (1, 1)); a.command(CHECK); assert not marked(), "only touched"
    f.write_text(newline="", data="two"); a.send(a.window, 6, 1); a.settle(); assert marked()
    a.command(REFRESH); assert not marked()
    f.unlink(); a.command(CHECK); assert not marked()
    a.command(REFRESH); assert a.dialog() is None  # it is not there
    a.close(1)

@test
def save_and_refresh_wait_until_they_have_something_to_do(t):
    f = t / "a.md"; f.write_text(newline="", data="one")
    a = App("--light", f, settings="mode = split")
    def on(left, right):
        """Whether the words of a button are dark: the ones of a button that cannot be pressed are pale."""
        width, _, d = a.picture()
        return min(sum(d[(y * width + x) * 4:(y * width + x) * 4 + 3]) for y in range(40, 58) for x in range(left, right)) < 270
    save, refresh = lambda: on(74, 116), lambda: on(128, 192)
    def press(x): click(a, a.window, x, 18)
    SAVE_AT, REFRESH_AT = 87, 152
    assert not save() and not refresh()
    before = os.stat(f).st_mtime_ns; press(SAVE_AT); press(REFRESH_AT); assert a.dialog() is None and os.stat(f).st_mtime_ns == before
    # Changes of one's own: Save alone. Undone they are none.
    a.type("x"); assert save() and not refresh()
    a.command(REFRESH); assert a.dialog() is None and a.text() == "xone", "nothing new on disk: what is written stays"
    a.sci(SCI_UNDO); a.settle(); assert not save()
    a.type("x"); press(SAVE_AT); assert f.read_text() == "xone" and not save()
    # Changes on disk show by themselves while the window is in front.
    a.send(a.window, 6, 1); f.write_text(newline="", data="theirs"); until(refresh, 3, "Refresh to wake up"); assert not save()
    a.command(SAVE); assert a.dialog() is None and f.read_text() == "theirs", "nothing of one's own to save"
    f.write_text(newline="", data="xone"); until(lambda: not refresh(), 3, "Refresh to rest: it is the same again")
    f.write_text(newline="", data="theirs"); until(refresh, 3); press(REFRESH_AT); assert a.text() == "theirs" and not refresh() and not save()
    # Behind other windows it does not look, but a click finds out.
    a.send(a.window, 6, 0); f.write_text(newline="", data="later"); time.sleep(1.6); assert not refresh()
    press(REFRESH_AT); assert a.text() == "later"
    # Gone from the disk, the text is only here.
    a.send(a.window, 6, 1); f.unlink(); until(save, 3, "Save to wake up"); assert not refresh()
    press(SAVE_AT); assert f.read_text() == "later" and not save()
    a.close()
    # Without a file there is nothing to save before something is written.
    a = App("--light", settings="mode = write"); assert not save() and not refresh()
    a.command(SAVE); a.command(REFRESH); assert a.dialog() is None
    a.type("x"); assert save(); a.close(1)

@test
def what_goes_wrong_on_disk_loses_no_text(t):
    folder = t / "in"; folder.mkdir(); f = folder / "a.md"; f.write_text(newline="", data="one")
    a = App(f, settings="mode = write"); a.type("my ")
    def still(): return a.text() == "my one" and a.title().startswith("\u25cf")
    # It is no text any more: Refresh asks for the changes, then says so.
    f.write_bytes(bytes(range(256))); a.command(REFRESH, wait=False); a.answer(0); assert a.dialog() is None and still()
    # Another program holds it.
    f.write_text(newline="", data="theirs"); k = ctypes.WinDLL("kernel32"); k.CreateFileW.restype = w.HANDLE
    held = k.CreateFileW(str(f), 0x80000000, 0, None, 3, 0, None); assert held not in (None, ctypes.c_void_p(-1).value)
    a.command(REFRESH, wait=False); a.answer(0); assert a.dialog() is None and still()
    a.command(SAVE, wait=False); a.answer(0, settle=False); a.answer(-1); assert still()
    k.CloseHandle(w.HANDLE(held)); assert f.read_text() == "theirs"
    # The file is gone, then its folder too.
    f.unlink(); a.command(REFRESH); assert a.dialog() is None and still()
    folder.rmdir(); a.command(SAVE, wait=False); a.answer(-1); assert still()
    folder.mkdir(); a.command(SAVE); assert f.read_text() == "my one" and a.title().startswith("a.md")
    a.close()

@test
def a_file_that_is_only_held_has_not_changed(t):
    f = t / "a.md"; f.write_text(newline="", data="one"); k = ctypes.WinDLL("kernel32"); k.CreateFileW.restype = w.HANDLE
    a = App(f, settings="mode = write"); a.type("my ")
    def hold(): h = k.CreateFileW(str(f), 0x80000000, 0, None, 3, 0, None); assert h not in (None, ctypes.c_void_p(-1).value); return w.HANDLE(h)
    # What is said then is that it cannot be saved, not that it has changed, which would ask whether to write over it.
    held = hold(); a.command(REFRESH); assert a.dialog() is None and a.text() == "my one"
    a.command(SAVE, wait=False); assert len(a.buttons()) == 1, a.buttons(); a.answer(-1); k.CloseHandle(held); assert f.read_text() == "one" and a.text() == "my one"
    # For a moment, as a virus scanner does: nobody hears of it.
    held = hold(); threading.Timer(.05, k.CloseHandle, [held]).start(); a.command(SAVE); assert a.dialog() is None and f.read_text() == "my one"; a.close()

@test
def the_list_of_features_opens(t):
    a = App("--light", settings="mode = write"); assert a.features_window is None
    a.press(0x70); h = a.features_window; assert h and user.IsWindowVisible(w.HWND(h)) and a.title(h) == "Features"
    def top(): i = (ctypes.c_uint * 7)(28, 7); user.GetScrollInfo(w.HWND(h), 1, ctypes.byref(i)); return i[5], i[3], i[4]
    first = a.picture(h=h)[2]
    a.press(0x23, to=h); y, end, page = top(); assert y > 0 and y + page >= end
    a.press(0x24, to=h); assert top()[0] == 0
    a.send(h, 0x20A, (-120 & 0xffff) << 16); assert top()[0] > 0; a.press(0x24, to=h); assert a.picture(h=h)[2] == first
    # Space, and a key together with Ctrl or Shift, do nothing here, and neither do the commands.
    for key, *held in ((0x20,), (0x20, 0x10), (0x22, 0x10), (0x23, 0x11), (0x28, 0x11), (0x70, 0x10), (0x70, 0x11), (ord("O"), 0x11), (ord("2"), 0x11), (0x0D,)):
        a.press(key, *held, to=h); assert top()[0] == 0 and a.features_window == h and a.dialog() is None and "mode = write" in a.settings.read_text(), (key, held)
    a.press(0x22, to=h); assert top()[0] > page // 2; a.press(0x21, to=h); assert top()[0] == 0; a.press(0x28, to=h); assert 0 < top()[0] < 40; a.press(0x26, to=h); assert top()[0] == 0
    a.press(0x1B, to=h); assert a.features_window is None
    a.press(0x70); h = a.features_window; assert h; a.press(0x70, to=h); assert a.features_window is None
    a.close()

@test
def deleted_file_can_be_saved_again(t):
    f = t / "a.md"; f.write_text(newline="", data="one")
    a = App(f, settings="mode = write"); f.unlink()
    a.command(SAVE); assert f.read_text() == "one"
    a.close()

@test
def text_whose_file_is_gone_is_not_lost(t):
    f, other = t / "a.md", t / "b.md"; other.write_text(newline="", data="other")
    for mode in ("write", "preview"):  # in the preview alone there is no editor
        def start(text="one"): f.write_text(newline="", data=text); return App(f, settings=f"mode = {mode}\nrecent_1 = {f}\nrecent_2 = {other}")
        # Nobody has told the program: it looks at that moment.
        a = start(); f.unlink(); user.PostMessageW(a.window, 0x10, 0, 0); assert a.buttons() == ["Save", "Don't save", "Cancel"]; a.answer(-1)
        assert a.process.poll() is None and not f.exists() and a.title().startswith("a.md")
        open_menu(a); close_menu(a); a.command(RECENT + 1, wait=False); a.answer(-1); assert a.title().startswith("a.md") and a.dialog() is None
        # The setup gets its answer at once, also when the file went after it had asked. Windows itself waits for the person.
        assert a.send(a.window, 0x11, 0, 1) == 0 and not a.dialog(); a.send(a.window, 0x16, 1, 1); a.settle(); assert a.process.poll() is None
        user.PostMessageW(a.window, 0x11, 0, 0); a.answer(-1); assert a.process.poll() is None
        a.close(0); assert f.read_text() == "one"
        a = start(); f.unlink(); open_menu(a); close_menu(a); a.command(RECENT + 1, wait=False); a.answer(0); assert f.read_text() == "one" and a.title().startswith("b.md"); a.close()
        a = start(); f.unlink(); assert a.close(1)[0] == 0 and not f.exists()
        # Nothing would be lost: the file is there again, or there was no text in it.
        a = start(); f.unlink(); a.command(CHECK); f.write_text(newline="", data="one"); assert a.send(a.window, 0x11, 0, 1) == 1; a.close()
        a = start(""); f.unlink(); assert a.send(a.window, 0x11, 0, 1) == 1; a.close()

@test
@out_of_sight
def a_file_with_another_name_is_still_the_same(t):
    def start(text="one", **more): f = t / "a.md"; f.write_text(newline="", data=text); return f, App("--light", f, settings=f"mode = write\nrecent_1 = {f}", **more)
    def ends(a): code, text = a.close(); assert code == 0; return [l.split(" = ")[1] for l in text.splitlines() if l.startswith("recent_")]
    def empty():
        for p in t.iterdir(): shutil.rmtree(p) if p.is_dir() else p.unlink()
    # Nobody has told the program: it looks at that moment, and asks nothing.
    f, a = start(); f.rename(t / "b.md"); assert ends(a) == [str(t / "b.md")]; empty()
    f, a = start(); f.rename(t / "b.md"); a.command(CHECK); assert a.title().startswith("b.md") and a.tip() == []; a.command(SAVE); assert not f.exists()
    a.type("X"); a.command(SAVE); assert [p.name for p in t.iterdir()] == ["b.md"] and (t / "b.md").read_text() == "Xone"; ends(a); empty()
    f, a = start(); a.type("X"); f.rename(t / "b.md"); a.command(SAVE); assert [p.name for p in t.iterdir()] == ["b.md"] and (t / "b.md").read_text() == "Xone" and not a.dialog()
    (t / "b.md").rename(t / "c.md"); a.command(SHOW_IN_FOLDER); assert a.explorer() == [f'/select,"{t / "c.md"}"']; ends(a); empty()  # also after it was written here
    # Into another folder, or with the folder it is in: pictures and links are looked for there.
    f, a = start("[x](other.md)"); (t / "new").mkdir(); (t / "new" / "other.md").write_text("x"); a.command(PREVIEW); f.rename(t / "new" / "a.md"); a.command(CHECK); a.settle(.2); x, y = link_at(a); click(a, a.preview, x, y); assert a.title().startswith("other.md")
    a.command(BACK); assert a.title().startswith("a.md"); (t / "new").rename(t / "newer"); a.command(CHECK); assert ends(a)[0] == str(t / "newer" / "a.md"); empty()
    # Changed as well: that is seen under the new name.
    f, a = start(); f.rename(t / "b.md"); (t / "b.md").write_text("theirs"); a.command(REFRESH); assert a.text() == "theirs" and a.title().startswith("b.md"); ends(a); empty()
    # Programs that keep the old text under another name and write a new file: the name counts, not the old file.
    f, a = start(); f.rename(t / "a.bak"); f.write_text("theirs"); a.command(REFRESH); assert a.text() == "theirs" and a.title().startswith("a.md"); ends(a); empty()
    f, a = start(); f.rename(t / "a.bak"); threading.Timer(.05, lambda: f.write_text("theirs")).start(); a.command(CHECK); assert a.title().startswith("a.md"); a.command(REFRESH); assert a.text() == "theirs"; ends(a); empty()
    # In the Recycle Bin it is gone, although it is only somewhere else on the drive. It lies there for a moment, without the note by which Windows would list it.
    f, a = start(); sid = subprocess.run(["whoami", "/user", "/fo", "csv", "/nh"], capture_output=True, text=True).stdout.strip().split('"')[-2]; thrown = Path(f"{t.resolve().drive}\\$Recycle.Bin\\{sid}\\sme-{os.getpid()}.md"); f.rename(thrown)
    try: a.command(CHECK); assert a.title().startswith("a.md"); user.PostMessageW(a.window, 0x10, 0, 0); assert a.buttons() == ["Save", "Don't save", "Cancel"]; a.answer(0, settle=False); a.process.wait(20); assert f.read_text() == "one" and thrown.exists()
    finally: thrown.unlink()
    a.told.close(); a.home.cleanup(); empty()
    # A copy is not the file.
    f, a = start(); shutil.copy2(f, t / "b.md"); f.unlink(); a.command(CHECK); assert a.title().startswith("a.md"); a.close(1)

@test
def a_file_moved_out_of_reach_does_not_stop_it(t):
    """Windows leaves paths of more than 260 letters out unless it was told otherwise. This computer may have been told: a program that does
    not say that it can take them never sees them."""
    import driver
    data = driver.exe.read_bytes(); line = re.search(rb"<longPathAware .*?</longPathAware>", data).group(); assert data.count(line) == 1
    short = t / "x.exe"; short.write_bytes(data.replace(line, b"<!--" + b" " * (len(line) - 7) + b"-->"))
    top = "\\\\?\\" + str(t.resolve() / "deep"); far = "\\".join([top] + ["d" * 60] * 5); os.makedirs(far); f = t / "a.md"
    try:
        # It really is one of those: it does not find a file there.
        Path(far + "\\b.md").write_text("x"); a = App(far[4:] + "\\b.md", settings="mode = write", program=short); assert a.title().startswith("Untitled"); a.close()
        for mode, look in (("write", CHECK), ("preview", SHOW_IN_FOLDER), ("write", REFRESH)):
            f.write_text(newline="", data="one"); a = App(f, settings=f"mode = {mode}", program=short)
            if mode == "write": a.type("X")
            os.rename(f, far + "\\a.md"); a.command(look); a.settle(1.2); assert a.title().replace("\u25cf ", "").startswith("a.md") and a.explorer() == [] and a.answers(), (look, a.slowest)
            user.PostMessageW(a.window, 0x10, 0, 0); assert a.buttons() == ["Save", "Don't save", "Cancel"]; a.close(0); assert f.read_text() == ("Xone" if mode == "write" else "one") and Path(far + "\\a.md").read_text() == "one"; os.remove(far + "\\a.md")
    finally: a.process.kill(); a.process.wait(); shutil.rmtree(top)

@test
def failing_to_save_keeps_the_text(t):
    f = t / "a.md"; f.write_text(newline="", data="one"); f.chmod(0o444)
    a = App(f, settings="mode = write"); a.type("2")
    a.command(SAVE, wait=False); a.answer(-1)
    assert a.title().startswith("\u25cf") and f.read_text() == "one"
    f.chmod(0o666); a.command(SAVE); assert f.read_text() == "2one"
    a.close()

@test
def what_cannot_be_opened_is_said_in_the_window(t):
    bad = t / "bad.md"; bad.write_bytes(bytes(range(256))); good = t / "a.md"; good.write_text(newline="", data="x"); gone = t / "none.md"
    a = App(settings="mode = split"); hint = body(a, a.preview); a.close()
    # In an empty window it stays in the preview, until something else is there.
    a = App(bad, settings="mode = split"); seen = body(a, a.preview); assert a.dialog() is None and a.title().startswith("Untitled") and seen != hint; a.close()
    a = App(gone, settings=f"mode = split\nrecent_1 = {gone}\nrecent_2 = {bad}\nrecent_3 = {good}"); missing = body(a, a.preview); assert a.dialog() is None and missing not in (hint, seen)
    time.sleep(4.5); assert body(a, a.preview) == missing
    a.type("x"); a.sci(SCI_UNDO); until(lambda: body(a, a.preview) == hint, what="the plain hint"); a.close()
    # With a file open that one stays, and it is said like everything else. Without a preview as well.
    long = t / ("a long name without an end " * 5 + ".md")
    for file, mode in ((good, "split"), (good, "preview"), (None, "write")):
        a = App(*([file] if file else []), settings=f"mode = {mode}\nrecent_1 = {good}\nrecent_2 = {gone}\nrecent_3 = {long}", size=(100, 400)); title = a.title()
        open_recent(a, 1); assert a.dialog() is None and a.title() == title and a.tip() == ["\"none.md\" is not there"], (a.tip(), a.title())
        assert str(gone) not in ini(a).values()
        open_recent(a, 1); r, q = a.tip_place(), w.RECT(); user.GetWindowRect(w.HWND(a.window), ctypes.byref(q))
        assert "a long name" in a.tip()[0] and "\u2026" in a.tip()[0] and q.left < r.left and r.right <= q.right, (a.tip(), r.right, q.right); a.close()

@test
def scrolling_draws_the_same_as_drawing_anew(t):
    f = t / "a.md"; f.write_text(newline="", data=LONG)
    a = App(f, size=(900, 800)); a.settle(.4)
    for step in (lambda: page(a), lambda: wheel(a, a.preview, -1), lambda: page(a), lambda: wheel(a, a.preview, 2), lambda: page(a, False)):
        step()
        seen = body(a, a.preview)
        user.InvalidateRect(w.HWND(a.preview), None, False); a.settle()
        assert body(a, a.preview) == seen
    a.close()

@test
def the_scroll_bar_is_nearly_right_from_the_start(t):
    """Before the preview has measured everything it guesses, by the width that it really has."""
    f = t / "a.md"; f.write_text(newline="", data=LONG * 20)
    a = App(f, size=(1200, 800)); first = a.scroll()[1]; a.exact(); last = a.scroll()[1]; assert abs(first - last) < last / 10, (first, last); a.close()

@test
def scroll_bar_is_exact_and_steady(t):
    f = t / "a.md"; f.write_text(newline="", data=LONG)
    a = App(f, size=(900, 800)); a.exact()
    top, end, size = a.scroll()
    a.send(a.preview, 0x100, 0x23); a.settle()  # End
    at, end2, _ = a.scroll()
    assert end2 == end and at + size == end + 1, (at, size, end, end2)
    for _ in range(400):
        a.send(a.preview, 0x115, 2)
        if a.scroll()[0] == 0: break
    assert a.scroll() == (0, end, size)
    a.close()

@test
def typing_updates_the_preview_like_opening(t):
    f, g = t / "a.md", t / "b.md"; f.write_text(newline="", data=LONG); g.write_text(newline="", data=LONG)
    a = App(f, settings="mode = split", size=(1200, 800)); a.settle(.3)
    middle = LONG.index("## Part 9")
    a.sci(SCI_GOTOPOS, middle); a.settle(.2)
    a.type("new *words* here\r\r| x | y |\r|---|---|\r| long long long | 1 |\r\r"); a.settle(.6)
    a.command(SAVE); a.command(PREVIEW); a.send(a.preview, 0x100, 0x24); a.exact()
    b = App(f, size=(1200, 800)); b.exact(); until(lambda: a.scroll() == b.scroll(), 20, "both to have measured everything")
    for _ in range(12):
        assert body(a, a.preview) == body(b, b.preview)
        assert a.scroll() == b.scroll()
        page(a); page(b)
    a.close(); b.close()

@test
def sides_scroll_together(t):
    f = t / "a.md"; f.write_text(newline="", data=LONG)
    a = App(f, settings="mode = split", size=(1200, 800)); a.settle(.5)
    a.sci(SCI_LINESCROLL, 0, 150); a.settle(.2)
    at = a.scroll(); line = a.sci(SCI_GETFIRSTVISIBLELINE)
    assert at[0] > 1000 and line == 150, (at, line)
    wheel(a, a.preview, -5)
    moved = a.sci(SCI_GETFIRSTVISIBLELINE)
    assert moved > line and a.scroll()[0] > at[0]
    place = a.scroll()[0]; a.settle(.3)
    assert a.scroll()[0] == place, "the preview was pushed by its own scrolling"
    a.sci(SCI_LINESCROLL, 0, 5000); a.settle(.2)
    at, end, size = a.scroll(); assert at + size == end + 1
    a.send(a.preview, 0x100, 0x24); a.settle(.2)
    assert a.sci(SCI_GETFIRSTVISIBLELINE) == 0
    a.close()

@test
def typing_out_of_sight_brings_both_sides_back(t):
    f = t / "a.md"; f.write_text(newline="", data=LONG)
    a = App(f, settings="mode = split", size=(1200, 800)); a.settle(.4)
    a.sci(SCI_LINESCROLL, 0, 100); a.settle(.2); assert a.scroll()[0] > 500
    a.type("x"); a.settle(.6)
    assert a.sci(SCI_GETFIRSTVISIBLELINE) == 0 and a.scroll()[0] == 0, a.scroll()
    a.close(1)

@test
def keys(t):
    CTRL, SHIFT, ALT = 0x11, 0x10, 0x12
    f = t / "a.md"; f.write_text(newline="", data="one")
    a = App(f)
    a.press(ord("1"), CTRL); assert user.IsWindowVisible(w.HWND(a.editor)) and not user.IsWindowVisible(w.HWND(a.preview))
    a.press(ord("2"), CTRL); assert user.IsWindowVisible(w.HWND(a.editor)) and user.IsWindowVisible(w.HWND(a.preview))
    a.type("X"); a.press(ord("S"), CTRL); assert f.read_text() == "Xone"
    a.press(ord("Z"), CTRL); assert a.sci(SCI_GETLENGTH) == 3
    a.press(ord("Y"), CTRL); assert a.sci(SCI_GETLENGTH) == 4 and a.title().startswith("a.md")
    f.write_text("from disk"); a.press(0x74); assert a.sci(SCI_GETLENGTH) == 9
    f.write_text("disk"); a.press(0x74); assert a.sci(SCI_GETLENGTH) == 4
    a.press(ord("F"), CTRL); assert user.IsWindowVisible(w.HWND(a.box)); find_text(a, "s")
    a.press(0x0D, to=a.box); assert a.sci(SCI_GETCURRENTPOS) == 3 and a.sci(SCI_GETLENGTH) == 4
    a.press(0x1B, to=a.box); assert not user.IsWindowVisible(w.HWND(a.box))
    # Plus wherever this keyboard has it, and on the number pad.
    plus = user.VkKeyScanW(ord("+")); sign = [plus & 0xFF, CTRL] + ([SHIFT] if plus >> 8 & 1 else [])
    a.press(*sign); assert a.sci(2374) == 1; a.press(0x6B, CTRL); assert a.sci(2374) == 2; a.press(0xBB, CTRL); assert a.sci(2374) == 3
    a.press(0x6D, CTRL); a.press(0xBD, CTRL); assert a.sci(2374) == 1; a.press(0x60, CTRL); assert a.sci(2374) == 0; a.press(*sign)
    a.press(ord("0"), CTRL); assert a.sci(2374) == 0
    a.press(ord("3"), CTRL); assert not user.IsWindowVisible(w.HWND(a.editor))
    a.close()

@test
def a_key_that_is_not_in_the_list_does_nothing(t):
    """Keys that other programs use for the same, and those of the list with Shift as well. The ones for the clipboard are in clipboard_test.py."""
    CTRL, SHIFT, ALT, ENTER, SPACE, F1, F3, F5, F11, COMMA, LEFT = 0x11, 0x10, 0x12, 0x0D, 0x20, 0x70, 0x72, 0x74, 0x7A, 0xBC, 0x25
    f = t / "a.md"; f.write_text(newline="", data=LONG); at = LONG.index("Words of part 2")
    a = App(f, settings="mode = split", size=(1000, 700)); a.settle(.5); a.sci(2076, 0); a.sci(SCI_GOTOPOS, at); a.type("Q"); a.sci(SCI_UNDO); a.sci(2160, at, at + 5); f.write_text(newline="", data=LONG + "more"); a.command(CHECK); a.settle(.4)
    def state():
        r = place(a.window)
        return (a.sci(SCI_GETLENGTH), a.sci(SCI_GETCURRENTPOS), a.sci(2009), a.sci(2374), a.scroll(), a.title(), a.focus(), (r.left, r.top, r.right, r.bottom), user.GetWindowLongW(w.HWND(a.window), -16),
                bool(user.IsWindowVisible(w.HWND(a.box))), a.tip(), sorted(h for h, _ in a._windows() if user.IsWindowVisible(w.HWND(h))), a.process.poll())
    everywhere = [(ord("W"), CTRL), (ord("R"), CTRL), (F3,), (F3, SHIFT), (F11,), (ENTER, ALT), (COMMA, CTRL), (F1, SHIFT), (F5, SHIFT), (F1, CTRL), (F5, CTRL), (LEFT, ALT, SHIFT),
                  *((ord(k), CTRL, SHIFT) for k in "OFGBIKWR123"), (0x08, ALT), (ENTER, CTRL), (ENTER, CTRL, SHIFT)]
    usual, seen = state(), body(a, a.editor) + body(a, a.preview)
    for target, more in ((a.editor, ()), (a.preview, ((SPACE,), (SPACE, SHIFT), (0x22, SHIFT), (0x22, CTRL), (0x23, CTRL), (0x28, CTRL)))):
        for key, *held in (*everywhere, *more):
            a.press(key, *held, to=target); assert state() == usual and body(a, a.editor) + body(a, a.preview) == seen, (hex(key), held, target == a.editor, usual, state())
    # While words are looked for F3 does nothing either.
    a.command(FIND); find_text(a, "part 7"); a.settle(.2); found = state()
    for target in (a.box, a.editor):
        for held in ((), (SHIFT,)): a.press(F3, *held, to=target); assert state() == found, held
    # And what has been pressed did not stay anywhere: letters still arrive.
    a.command(FIND_CLOSE); a.sci(SCI_GOTOPOS, 0); a.type("x"); assert a.text().startswith("x## Part 0"); a.close(1)

def every_key(app, target, text, shift, leave=()):
    """Presses every key there is with Ctrl while nothing is selected, and gives back what the text was after those that changed it."""
    # Not the keys that are held or switched on themselves, and none that wakes, starts or turns up something on the computer.
    codes = [k for k in range(8, 0xFF) if k not in (0x10, 0x11, 0x12, 0x14, 0x5B, 0x5C, 0x5D, 0x5F, 0x90, 0x91, *leave) and not 0xA0 <= k <= 0xB7]
    thread, mine, found, b = user.GetWindowThreadProcessId(w.HWND(app.window), None), ctypes.windll.kernel32.GetCurrentThreadId(), {}, ctypes.create_unicode_buffer(200)
    assert user.AttachThreadInput(mine, thread, True)
    try:
        for k in codes:
            state = (ctypes.c_ubyte * 256)(); state[0x11] = 0x80; state[0x10] = 0x80 if shift else 0
            if target == app.editor: app.sci(2160, 4, 4)
            else: b.value = text; app.send(target, 0xC, 0, ctypes.addressof(b)); app.send(target, 0xB1, 4, 4)
            user.SetKeyboardState(state); user.PostMessageW(target, 0x100, k, 1 | user.MapVirtualKeyW(k, 0) << 16); time.sleep(.012); app.send(app.window, 0)
            if target == app.editor: before, text = text, app.text(); now = text
            else: app.send(target, 0xD, 200, ctypes.addressof(b)); now, before = b.value, text
            if now != before: found[k] = now
    finally: user.SetKeyboardState((ctypes.c_ubyte * 256)()); user.AttachThreadInput(mine, thread, False)
    # The digits of the number pad wait for Alt to go up and make a letter then, in whatever program that is: it is made here.
    for m, l in ((0x104, 1), (0x105, 3 << 30 | 1)): user.PostMessageW(app.window, m, 0x12, l)
    app.settle(); return found

def nothing_unseen(t, shift):
    """Windows makes signs below 32 of Ctrl and many keys. Each key that is no command is tried in the text and in the field for finding.
    Only V and Insert are not: what is on the clipboard is nobody's business here."""
    f, wrong = t / "a.md", []; f.write_text(newline="", data="one two three four five six seven\r\n")
    a = App(f, settings="mode = write"); a.command(FIND); plus = user.VkKeyScanW(ord("+"))
    commands = [*map(ord, "SE" if shift else "OSGFBIK0123"), *(() if shift else (0xBB, 0xBD, 0x6B, 0x6D, 0x60, 0x61, 0x62, 0x63)), *([plus & 0xFF] if (plus >> 8 & 1) == shift else [])]
    unseen = lambda text: [c for c in text.replace("\r\n", "") if ord(c) < 32 or ord(c) == 0x7F]
    for where, target in (("the text", a.editor), ("find", a.box)):
        wrong += [(where, hex(k), now) for k, now in every_key(a, target, a.text() if target == a.editor else "one two", shift, leave=(0x56, 0x2D, *commands)).items() if unseen(now)]
    a.command(SAVE); saved = f.read_bytes(); assert not wrong and not unseen(saved.decode()) and saved.count(b"\n") == saved.count(b"\r\n") > 0, (wrong, saved); a.close()
@test
def ctrl_and_any_key_write_nothing_unseen(t): nothing_unseen(t, shift=False)
@test
def ctrl_shift_and_any_key_write_nothing_unseen(t): nothing_unseen(t, shift=True)

@test
def ctrl_shift_and_a_key_of_the_text_do_nothing(t):
    """Ctrl+Shift+Z does not bring back what was undone either: that is Ctrl+Y."""
    CTRL, SHIFT = 0x11, 0x10; f = t / "a.md"; f.write_text(newline="", data="one\r\n")
    a = App(f, settings="mode = write"); a.type("x"); a.press(ord("Z"), CTRL); assert a.text() == "one\r\n"
    for key in (*map(ord, "ZYACVX6"), 0xE2): a.press(key, CTRL, SHIFT); assert a.text() == "one\r\n" and a.sci(SCI_GETCURRENTPOS) == a.sci(2009), (chr(key), a.text())
    a.press(ord("Y"), CTRL); assert a.text() == "xone\r\n"; a.sci(SCI_GOTOPOS, 4)
    for held in ((), (CTRL,), (SHIFT,), (CTRL, SHIFT)): a.press(0x0D, *held)
    a.command(SAVE); assert f.read_bytes() == b"xone" + b"\r\n" * 3, "a new line by Enter and by Shift+Enter, which ends like the others"; a.close()

@test
def copies_from_the_preview(t):
    """Checks what is marked by its color; the clipboard is the user's and stays as it is."""
    f = t / "a.md"; f.write_text(newline="", data="hello world\n\nsecond\n")
    a = App("--light", f); a.settle(.2); blue = bytes((255, 214, 173))
    assert a.picture(h=a.preview)[2].count(blue) == 0
    a.send(a.preview, 0x203, 1, 30 << 16 | 40); a.settle()
    one = a.picture(h=a.preview)[2].count(blue); assert one > 300, one
    a.send(a.preview, 0x201, 1, 25 << 16 | 30); a.send(a.preview, 0x200, 1, 70 << 16 | 400); a.send(a.preview, 0x202, 0, 70 << 16 | 400); a.settle()
    assert a.picture(h=a.preview)[2].count(blue) > one * 2
    a.close()

@test
def modes_keep_the_place(t):
    f = t / "a.md"; f.write_text(newline="", data=LONG)
    a = App(f, size=(1100, 800)); a.settle(.4)
    for _ in range(4): page(a)
    before = a.scroll()[0]
    a.command(WRITE); line = a.sci(SCI_GETFIRSTVISIBLELINE)
    assert line > 20 and not user.IsWindowVisible(w.HWND(a.preview))
    a.command(PREVIEW)
    assert abs(a.scroll()[0] - before) < 60, (before, a.scroll())
    a.command(SPLIT)
    assert user.IsWindowVisible(w.HWND(a.preview)) and user.IsWindowVisible(w.HWND(a.editor))
    code, text = a.close(); assert "mode = split" in text

@test
def the_preview_cannot_be_written_in(t):
    f = t / "a.md"; f.write_text(newline="", data="text")
    a = App(f, settings="mode = split"); before = a.sci(SCI_GETLENGTH)
    for c in "abc\r\b": a.send(a.preview, 0x100, ord(c.upper())); a.send(a.preview, 0x102, ord(c))
    a.settle(); assert a.sci(SCI_GETLENGTH) == before and not a.sci(SCI_GETMODIFY)
    a.close()

@test
def the_first_enter_goes_to_the_nearest(t):
    f = t / "a.md"; f.write_text(newline="", data="".join(f"word {i}\n\n" + "line\n\n" * 40 for i in range(4))); step = len("word 0\n\n" + "line\n\n" * 40)
    ENTER, SHIFT = 0x0D, 0x10
    for mode, away in (("write", lambda a: a.sci(SCI_GOTOPOS, 3 * step - 1)), ("preview", lambda a: a.send(a.preview, 0x100, 0x24))):
        a = App(f, settings=f"mode = {mode}"); at = lambda: a.sci(2143) // step if mode == "write" else a.scroll()[0]
        a.command(FIND); find_text(a, "word"); first = at(); places = [first]
        for _ in range(3): a.press(ENTER, to=a.box); places.append(at())
        assert places == sorted(set(places)), places; a.press(ENTER, to=a.box); assert at() == first
        # The word is still in the field when it opens again, and nothing of it is shown yet.
        a.press(0x1B, to=a.box); away(a); a.command(FIND); a.press(ENTER, to=a.box); assert at() == places[3 if mode == "write" else 0], (mode, at(), places)
        a.press(ENTER, to=a.box); assert at() == places[0 if mode == "write" else 1], (mode, at(), places)
        if mode == "write": a.press(0x1B, to=a.box); a.sci(SCI_GOTOPOS, step + 1); a.command(FIND); a.press(ENTER, SHIFT, to=a.box); assert at() == 1; a.press(ENTER, to=a.box); assert at() == 2
        a.close()

@test
def finds_on_both_sides(t):
    f = t / "a.md"; f.write_text(newline="", data="x\n\nİstanbul\n\n" + "line\n\n" * 200 + "ISTANBUL **istanbul**\n", encoding="utf8")
    a = App(f, settings="mode = write"); a.command(FIND); find_text(a, "istanbul")
    first = a.sci(SCI_GETCURRENTPOS); assert first == 3 + 9, first
    a.command(FIND_NEXT); second = a.sci(SCI_GETCURRENTPOS); assert second > 1000
    a.command(FIND_NEXT); a.command(FIND_NEXT); assert a.sci(SCI_GETCURRENTPOS) == first
    a.command(FIND_CLOSE); a.command(PREVIEW); a.settle(.3)
    a.send(a.preview, 0x100, 0x24); a.command(FIND); find_text(a, "istanbul"); assert a.scroll()[0] == 0
    a.command(FIND_NEXT); assert a.scroll()[0] > 1000
    a.command(FIND_NEXT); a.command(FIND_NEXT); assert a.scroll()[0] < 100
    a.close()

@test
def links_lead_to_files_and_back(t):
    (t / "one.md").write_text(newline="", data="[go](two.md#deep)\n" + "\nline\n" * 100)
    (t / "two.md").write_text(newline="", data="start\n" + "\nline\n" * 100 + "\n# Deep\n" + "\nend\n" * 100)
    a = App("--light", t / "one.md"); a.settle(.2)
    x, y = link_at(a); click(a, a.preview, x, y)
    assert a.title().startswith("two.md") and a.scroll()[0] > 1000, (a.title(), a.scroll())
    a.command(BACK); assert a.title().startswith("one.md") and a.scroll()[0] == 0
    a.command(FORWARD); assert a.title().startswith("two.md") and a.scroll()[0] > 1000
    a.close()

@test
def what_is_typed_after_going_back_stands_where_one_is(t):
    far = "\nline\n" * 100; (t / "one.md").write_text(newline="", data=f"start\n{far}\n[go](two.md)\n{far}"); (t / "two.md").write_text(newline="", data="two")
    a = App("--light", t / "one.md", settings="mode = split"); a.settle(.3); a.sci(SCI_GOTOPOS, a.text().index("[go]")); a.settle(.3)
    x, y = link_at(a); click(a, a.preview, x, y); assert a.title().startswith("two.md")
    a.command(BACK); a.command(WRITE); top = a.sci(SCI_GETFIRSTVISIBLELINE); assert top > 100
    a.type("Q"); assert a.sci(SCI_GETFIRSTVISIBLELINE) == top and abs(a.sci(2166, a.text().index("Q")) - top) < 3; a.close(1)
    # So does what is typed after a link within the text.
    (t / "one.md").write_text(newline="", data=f"[go](#deep)\n{far}\n# Deep\n{far}"); a = App("--light", t / "one.md", settings="mode = split"); a.settle(.3); x, y = link_at(a); click(a, a.preview, x, y)
    top = a.sci(SCI_GETFIRSTVISIBLELINE); assert top > 100; a.type("Q"); assert abs(a.sci(SCI_GETFIRSTVISIBLELINE) - top) < 3 and abs(a.sci(2166, a.text().index("Q")) - top) < 3; a.close(1)

@test
def links_that_lead_nowhere_say_so(t):
    """In a window so narrow that the message has a place of its own, where it can be read."""
    far = "\nline\n" * 30; (t / "b.md").write_text(newline="", data="# There\n" + far)
    def after(target, text="[x]({})", end=True):
        f = t / "a.md"; f.write_text(newline="", data=f"# Head\n{far}\n{text.format(target)}\n"); a = App("--light", f, size=(100, 500)); a.press(0x23, to=a.preview); a.exact(); a.press(0x23, to=a.preview); before = a.scroll()[0]
        x, y = link_at(a); click(a, a.preview, x, y); a.send(a.window, 0x2A3); got = a.title().split(" - ")[0], "top" if a.scroll()[0] < 30 else "same" if a.scroll()[0] == before else "else", a.tip(); a.close(); return got
    for target in ("#", "#top", "#Top", "#head", "a.md", "a.md#head"): assert after(target) == ("a.md", "top", []), (target, after(target))
    for target, said in (("#no%20place", '"no place" is not there'), ("", "This link leads nowhere"), ("ftp://example.invalid/x", '"ftp://example.invalid/x" cannot be opened'), ("tel:+123", '"tel:+123" cannot be opened'), ("//server/share/a.md", '"//server/share/a.md" cannot be opened'),
                         ("c.md", '"c.md" is not there')): assert after(target) == ("a.md", "same", [said]), (target, after(target))
    assert after("b.md#there") == ("b.md", "top", []) and after("b.md#gone") == ("b.md", "top", ['"gone" is not there']) and after("b.md#top") == ("b.md", "top", [])

@test
def links_do_not_lose_changes(t):
    (t / "one.md").write_text(newline="", data="[go](two.md)\n"); (t / "two.md").write_text(newline="", data="two")
    a = App("--light", t / "one.md", settings="mode = split"); a.type("x "); a.settle(.2)
    x, y = link_at(a); click(a, a.preview, x, y); a.answer(-1)
    assert a.title().startswith("\u25cf one.md")
    click(a, a.preview, x, y); a.answer(0)
    assert a.title().startswith("two.md") and (t / "one.md").read_text() == "x [go](two.md)\n"
    a.close()

@test
def zoom_keeps_both_sides_in_step(t):
    f = t / "a.md"; f.write_text(newline="", data=LONG)
    a = App(f, settings="mode = split"); a.settle(.4); end = a.scroll()[1]
    wheel(a, a.preview, 1, 8); wheel(a, a.preview, 1, 8); a.settle(.4)
    assert a.sci(2374) == 2 and a.scroll()[1] > end
    a.command(ZOOM_RESET); a.settle(.4); assert a.sci(2374) == 0 and a.scroll()[1] == end
    a.close()

@test
def odd_documents_do_no_harm(t):
    for i, text in enumerate(["", "\n\n\n", "- ", "| a |\n|---|\n", "```\n" + "x" * 20000 + "\n```", "word" * 20000, "> " * 60 + "deep", "- " * 60 + "x",
                              "|" + "a|" * 60 + "\n|" + "-|" * 60 + "\n|" + "wide words|" * 60, "![x](//server/share/a.png) ![y](https://example.invalid/b.png)"]):
        f = t / f"{i}.md"; f.write_text(newline="", data=text)
        a = App(f, settings="mode = split", size=(700, 500)); a.settle(.1); page(a)
        user.SetWindowPos(w.HWND(a.window), None, 0, 0, 1500, 900, 0x16); a.settle(.1); a.command(PREVIEW); a.command(WRITE)
        assert a.close()[0] == 0, i

@test
def opens_and_saves_through_windows_own_windows(t):
    (t / "a.md").write_text(newline="", data="# A\n"); (t / "sub").mkdir()
    a = App(settings="mode = split"); assert a.title().startswith("Untitled")
    a.command(OPEN, wait=False); a.choose(t / "a.md"); until(lambda: a.title().startswith("a.md"))
    a.type("x"); a.command(SAVE_AS, wait=False); a.choose(t / "sub" / "b")
    until(lambda: a.title().startswith("b.md"))
    assert (t / "sub" / "b.md").read_text() == "x# A\n" and (t / "a.md").read_text() == "# A\n"
    a.command(SAVE_AS, wait=False); d = until(a.dialog); time.sleep(.5); user.PostMessageW(d, 0x111, 2, 0); until(lambda: not a.dialog())
    assert a.title().startswith("b.md"); a.close()
    # The first save of a new text, and closing with it.
    a = App(settings="mode = write"); a.type("new"); a.command(SAVE, wait=False); a.choose(t / "new.md"); until(lambda: a.title().startswith("new.md")); assert (t / "new.md").read_text() == "new"
    a.type("er "); user.PostMessageW(a.window, 0x10, 0, 0); a.answer(0, settle=False); assert a.process.wait(20) == 0 and (t / "new.md").read_text() == "newer "

@test
def saving_elsewhere_keeps_the_place(t):
    f = t / "a.md"; f.write_text(newline="", data=LONG); (t / "sub").mkdir()
    a = App(f, settings="mode = split"); a.settle(.4)
    for _ in range(4): page(a)
    a.settle(.3); at, line = a.scroll()[0], a.sci(SCI_GETFIRSTVISIBLELINE); assert at > 1000
    a.command(SAVE_AS, wait=False); a.choose(t / "sub" / "a.md"); a.settle(.3)
    assert a.scroll()[0] == at and a.sci(SCI_GETFIRSTVISIBLELINE) == line; a.close()

@test
def a_dropped_file_opens(t):
    f = t / "şğ ı.md"; f.write_text(newline="", data="x")
    a = App(settings="mode = split")
    # The drop itself belongs to Windows: it looks for a window that takes files, from the one under the mouse outwards.
    for h in (a.editor, a.preview): assert not user.GetPropW(w.HWND(h), "OleDropTargetInterface") and not user.GetWindowLongW(w.HWND(h), -20) & 0x10
    assert user.GetWindowLongW(w.HWND(a.window), -20) & 0x10
    k = ctypes.WinDLL("kernel32"); k.GlobalAlloc.restype = k.GlobalLock.restype = ctypes.c_void_p
    k.GlobalLock.argtypes = k.GlobalUnlock.argtypes = [ctypes.c_void_p]
    data = struct.pack("IiiII", 20, 0, 0, 0, 1) + (str(f) + "\0\0").encode("utf-16-le")
    g = k.GlobalAlloc(0x2042, len(data)); ctypes.memmove(k.GlobalLock(g), data, len(data)); k.GlobalUnlock(g)
    user.PostMessageW(a.window, 0x233, g, 0); a.settle(.3)
    assert a.title().startswith("şğ ı.md"), a.title(); a.close()

@test
@on_screen
def a_document_starts_no_program(t):
    folder = t / f"sme folder {os.getpid()}"; folder.mkdir()
    (folder / "a.md").write_text(newline="", data="[x](a.exe)"); (folder / "a.exe").write_bytes(b"MZ")
    # Beside the document lies what must not be taken for Windows' own Explorer.
    shutil.copy(os.path.join(os.environ["SystemRoot"], "System32", "hostname.exe"), folder / "explorer.exe")
    before = os.getcwd(); os.chdir(folder)
    try: a = App("--light", "a.md")
    finally: os.chdir(before)
    x, y = link_at(a); click(a, a.preview, x, y)
    shown = until(lambda: explorer(folder.name), seconds=10, what="the folder in Explorer")
    user.PostMessageW(shown, 0x10, 0, 0); until(lambda: not user.IsWindow(w.HWND(shown)))
    until(lambda: not rename(folder, t / "other"), seconds=8, what="the folder to be free while the program is open")
    a.close()
def explorer(name):
    """The Explorer window of a folder. Its title is the name or the whole path, as the user has set it."""
    found, b = [], ctypes.create_unicode_buffer(500)
    @ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
    def each(h, _):
        user.GetClassNameW(w.HWND(h), b, 500); cabinet = b.value == "CabinetWClass"; user.InternalGetWindowText(w.HWND(h), b, 500)
        if cabinet and b.value.split("\\")[-1] == name: found.append(h)
        return True
    user.EnumWindows(each, 0)
    return found and found[0]
def rename(a, b):
    try: a.rename(b)
    except OSError as e: return e

@test
def the_keyboard_stays_where_it_was(t):
    f = t / "a.md"; f.write_text(newline="", data="one two")
    for mode in ("write", "split", "preview"):
        a = App(f, settings=f"mode = {mode}"); a.send(a.window, 6, 1, 0); assert a.focus() == (a.preview if mode == "preview" else a.editor)
        a.command(FIND); a.send(a.window, 6, 1, 0); assert a.focus() == a.box  # another test's window may have come to the front
        a.send(a.window, 6, 0, 0); user.AttachThreadInput(ctypes.windll.kernel32.GetCurrentThreadId(), user.GetWindowThreadProcessId(w.HWND(a.window), None), True)
        user.SetFocus(None); user.AttachThreadInput(ctypes.windll.kernel32.GetCurrentThreadId(), user.GetWindowThreadProcessId(w.HWND(a.window), None), False)
        assert a.focus() is None
        a.send(a.window, 6, 1, 0); assert a.focus() == a.box, "typing must not go into the text"
        a.close()

@test
def starting_without_a_file_keeps_the_mode(t):
    f = t / "a.md"; f.write_text(newline="", data="x")
    a = App(settings="mode = preview"); assert a.editor; assert "mode = preview" in a.close()[1]
    a = App(settings="mode = preview"); a.command(ZOOM_IN); until(lambda: ini(a).get("zoom") == "1"); assert ini(a)["mode"] == "preview"; a.command(SPLIT); assert "mode = split" in a.close()[1]
    a = App(settings="mode = preview"); a.command(WRITE); assert "mode = write" in a.close()[1]
    # As soon as there is something to look at it is the user's own again.
    shown = lambda a: tuple(bool(h and user.IsWindowVisible(w.HWND(h))) for h in (a.editor, a.preview))
    a = App(settings=f"mode = preview\nrecent_1 = {f}"); assert shown(a) == (True, True); open_recent(a, 0); assert shown(a) == (False, True) and a.focus() == a.preview and a.title().startswith("a.md"); assert "mode = preview" in a.close()[1]
    a = App(settings=f"mode = preview\nrecent_1 = {f}"); a.command(SPLIT); open_recent(a, 0); assert shown(a) == (True, True); assert "mode = split" in a.close()[1]

@test
def a_tables_new_alignment_is_shown(t):
    f = t / "a.md"; f.write_text(newline="", data="| wide heading |\n|---|\n| x |\n")
    a = App(f, settings="mode = split"); a.sci(SCI_GOTOPOS, len("| wide heading |\n|---")); a.type(":"); a.settle(.3); seen = body(a, a.preview)
    a.command(SAVE); b = App(f, settings="mode = split"); b.settle(.3); assert body(b, b.preview) == seen; b.close(); a.close()

@test
def finding_counts_the_side_in_use(t):
    f = t / "a.md"; f.write_text(newline="", data="[word](word) word\n\nmore\n")
    a = App(f, settings="mode = split"); a.command(FIND); find_text(a, "word"); three = body(a, a.window)
    click(a, a.preview, 300, 400); two = body(a, a.window); assert two != three
    click(a, a.editor, 300, 300); a.sci(SCI_GOTOPOS, 0); a.command(FIND_NEXT)
    a.sci(SCI_GOTOPOS, 0); a.type("word "); a.settle(.5)
    a.command(FIND_NEXT); assert a.sci(2006) == 29 and a.sci(2507, 8, 0) and a.sci(2507, 8, 6)
    a.close(1)

@test
def links_to_headings_of_any_letters(t):
    f = t / "a.md"; f.write_text(newline="", encoding="utf8", data="[x](#ba%C5%9Fl%C4%B1k)\n" + "\nline\n" * 100 + "\n# Başlık\n" + "\nend\n" * 100)
    a = App("--light", f); a.settle(.3); x, y = link_at(a); click(a, a.preview, x, y); assert a.scroll()[0] > 1000; a.close()

@test
def links_to_places_named_in_html(t):
    f = t / "a.md"; far = "\nline\n" * 100
    for name, there in (("my-name", "<div>\n<h1>\n My Name\n</h1>\n</div>"), ("top", '<a name="top"></a>'), ("Here", '<h2 id="here">Other</h2>')):
        f.write_text(newline="", data=f"[x](#{name})\n{far}\n{there}\n{far}"); a = App("--light", f); a.exact(); x, y = link_at(a); click(a, a.preview, x, y); assert 1000 < a.scroll()[0] < a.scroll()[1] - 2000, (name, a.scroll()); a.close()

@test
def links_from_a_new_text_have_a_way_back(t):
    (t / "one.md").write_text(newline="", data="[x](two.md)"); (t / "two.md").write_text(newline="", data="x")
    a = App("--light", settings="mode = split"); a.type(f"[x]({(t / 'one.md').as_posix()})"); a.settle(.3)
    x, y = link_at(a); click(a, a.preview, x, y); a.answer(1); assert a.title().startswith("one.md"), a.title()
    a.settle(.3); x, y = link_at(a); click(a, a.preview, x, y); assert a.title().startswith("two.md"), a.title()
    a.command(BACK); assert a.title().startswith("one.md"); a.close()

@test
def small_turns_of_the_wheel_add_up(t):
    f = t / "a.md"; f.write_text(newline="", data="x")
    for turns, steps in ((11, 0), (12, 1), (25, 2)):
        a = App(f)
        for _ in range(turns): a.send(a.preview, 0x20A, 10 << 16 | 8)
        text = a.close()[1]; assert f"zoom = {steps}\n" in text if steps else "zoom = " not in text.replace("zoom = 0", ""), text

@test
def old_macs_line_ends_stay(t):
    f = t / "a.md"; f.write_bytes(b"# one\rtwo\r" + b"\rline\r" * 200)
    a = App(f, settings="mode = split"); a.settle(.3); a.sci(SCI_LINESCROLL, 0, 100); a.settle(.3); at, last, seen = a.scroll(); assert 500 < at < last - seen - 200, a.scroll()
    a.sci(SCI_GOTOPOS, 0); a.type("x\r"); a.command(SAVE); a.close(); assert f.read_bytes().startswith(b"x\r# one\rtwo\r") and b"\n" not in f.read_bytes()

@test
def pictures_stand_upright(t):
    """A camera writes how it was held into the file: every way there is, and the picture always looks the same."""
    from PIL import Image
    T = Image.Transpose; upright = Image.new("RGB", (240, 120), (0, 0, 255)); upright.paste((255, 0, 0), (0, 0, 120, 120)); upright.paste((0, 200, 0), (0, 0, 240, 30))
    def seen(name, text="![x]({})"):
        f = t / "a.md"; f.write_text(newline="", data=text.format(name)); a = App("--light", f, size=(700, 500)); a.settle(.2); width, height, d = a.picture(h=a.preview); a.close()
        shot = Image.frombuffer("RGB", (width, height), d, "raw", "BGRX", 0, 1).crop((0, 0, width - 20, height)); left, top, right, foot = shot.convert("HSV").getchannel("S").point(lambda v: 255 * (v > 150)).getbbox()
        def kind(x, y): r, g, b = shot.getpixel((x, y)); return "red" if r > 200 and g < 80 else "blue" if b > 200 and r < 80 else "green" if g > 150 and r < 80 else ""
        return right - left, foot - top, kind((left + right) // 2, top + 6), kind(left + 10, foot - 10), kind(right - 10, foot - 10)
    wanted = 240, 120, "green", "red", "blue"
    for way, how in enumerate((None, T.FLIP_LEFT_RIGHT, T.ROTATE_180, T.FLIP_TOP_BOTTOM, T.TRANSPOSE, T.ROTATE_90, T.TRANSVERSE, T.ROTATE_270), 1):
        for kind in ("jpg", "tif"):
            lying = upright.transpose(how) if how is not None else upright; facts = Image.Exif(); facts[274] = way; lying.save(t / f"p.{kind}", exif=facts, **({"quality": 95} if kind == "jpg" else {}))
            assert seen(f"p.{kind}") == wanted, (kind, way, seen(f"p.{kind}"))
    small = seen("p.jpg", '<img src="{}" width="120">'); assert small[:2] == (120, 60) and small[2:] == wanted[2:], small

@test
def large_documents_do_not_freeze_it(t):
    """A long book and a photo of today's cameras: it goes on answering, whatever is done with them."""
    from PIL import Image
    Image.new("RGB", (6000, 4000), (90, 120, 40)).save(t / "photo.jpg"); f = t / "a.md"; f.write_text(newline="", data="![x](photo.jpg)\n\n" + LONG * 80); assert f.stat().st_size > 1_000_000
    a = App(f, settings="mode = split\nheadings = yes"); a.type("x"); page(a); a.command(FIND); find_text(a, "e"); a.command(FIND_NEXT); a.command(FIND_CLOSE); a.press(0x23, to=a.preview); a.command(WRITE); a.type("y"); a.command(PREVIEW); a.scale(192)
    for _ in range(3): page(a, False)
    a.command(SAVE); a.command(REFRESH); assert a.close()[0] == 0 and a.answers(), a.slowest

@test
def the_whole_window_follows_windows_colors(t):
    """It starts in the other colors than Windows has and hears that they have changed."""
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize") as k: light = winreg.QueryValueEx(k, "AppsUseLightTheme")[0]
    word = ctypes.create_unicode_buffer("ImmersiveColorSet")
    a = App("--dark" if light else "--light", settings="mode = split", size=(900, 500)); a.settle(.3)
    def brightness():
        width, height, d = a.picture()  # the title, the bar, the text and the preview
        return [d[(y * width + x) * 4 + 1] > 128 for x, y in ((width // 2, 14), (width - 200, 48), (width // 4, height - 60), (width - 100, height - 60))]
    assert brightness() == [not light] * 4, brightness()
    a.send(a.window, 0x1A, 0, ctypes.addressof(word)); a.settle(.3); assert brightness() == [bool(light)] * 4, brightness()
    a.close()

def ini(app):
    def text():
        # The program may be putting a new one in its place just now.
        try: return app.settings.read_text(encoding="utf8") or " "
        except PermissionError: return None
    return dict(l.split(" = ", 1) for l in until(text, what="the settings to be readable").splitlines() if " = " in l)

@test
def choices_outlive_a_crash(t):
    f = t / "a.md"; f.write_text(newline="", data="x")
    a = App(f, settings="mode = preview"); a.command(SPLIT); wheel(a, a.window, 2, 8)
    width = a.picture()[0] - 16
    a.send(a.window, 0x201, 1, 400 << 16 | width // 2 + 2); a.send(a.window, 0x200, 1, 400 << 16 | width * 30 // 100 + 3); a.send(a.window, 0x202, 0, 400 << 16 | width * 30 // 100 + 3)
    until(lambda: ini(a).get("split_percent") == "30" and ini(a).get("zoom") == "2", what="the choices to be written without closing"); a.process.kill(); a.process.wait(); a.told.close(); now = ini(a); a.home.cleanup()
    assert (now["mode"], now["zoom"], now["split_percent"]) == ("split", "2", "30"), now

@test
def choices_outlive_another_program_that_reads_them(t):
    """A virus scanner or a backup has the settings open for a moment, just when the window closes."""
    one, two = t / "one.md", t / "two.md"; one.write_text(newline="", data="x"); two.write_text(newline="", data="y")
    for held in (0, .06, .15):
        a = App(one, settings="mode = preview"); until(lambda: ini(a).get("recent_1") == str(one), what="the file to be among the recent ones")
        other = open(a.settings, "rb"); wheel(a, a.window, 2, 8); timer = threading.Timer(held, other.close); timer.start()
        user.PostMessageW(a.window, 0x10, 0, 0); code = a.process.wait(20); timer.join(); now = ini(a); a.told.close(); a.home.cleanup(); assert code == 0 and now.get("zoom") == "2", (held, now)
    # Held for longer while another file is opened: that one is written at closing.
    a = App(one, settings=f"mode = preview\nrecent_1 = {one}\nrecent_2 = {two}"); a.settle(.2)
    with open(a.settings, "rb"): open_recent(a, 1); a.settle(.6); assert a.title().startswith(two.name) and ini(a)["recent_1"] == str(one)
    code, text = a.close(); assert code == 0 and f"recent_1 = {two}" in text and f"recent_2 = {one}" in text, text
    # And a list that was cleared stays empty.
    a = App(settings=f"mode = write\nrecent_1 = {one}\nrecent_2 = {two}"); a.settle(.2)
    with open(a.settings, "rb"): a.command(RECENT_CLEAR); a.settle(.5); assert ini(a)["recent_1"] == str(one)
    code, text = a.close(); assert code == 0 and "recent_" not in text, text

@test
def every_message_is_seen_in_the_narrowest_window(t):
    f = t / "a.md"
    f.write_bytes(b"caf\xe9"); a = App("--light", f, settings="mode = split", size=(100, 400)); assert a.picture()[0] < 720
    def top(): r = w.RECT(); user.GetWindowRect(w.HWND(a.editor), ctypes.byref(r)); return r.top
    assert a.tip() == [] and (usual := top())
    a.command(SAVE); assert a.tip() == ["Nothing to save"]; a.command(REFRESH); assert a.tip() == ["Nothing new on disk"]
    a.command(ZOOM_IN); assert a.tip() == ["12 pt"]; until(lambda: a.tip() == [], 2.5, "a size to go")
    a.sci(SCI_GOTOPOS, 0); a.type("\u015f"); a.command(SAVE); assert a.tip() == ["Saved as UTF-8"]
    # What stays true gets a line of its own.
    before = a.picture()[2]; f.write_text(newline="", encoding="utf8", data="theirs"); a.command(CHECK); assert top() > usual and a.picture()[2] != before, "changed on disk"
    a.command(REFRESH); assert top() == usual; f.unlink(); a.command(CHECK); assert top() > usual, "no longer on disk"
    a.command(FIND); assert user.IsWindowVisible(w.HWND(a.box)); a.command(FIND_CLOSE); a.command(SAVE); assert top() == usual; a.close()
    # With room it stays in the bar.
    a = App("--light", f, settings="mode = write"); before = a.picture()[2]; a.command(SAVE); assert a.tip() == [] and a.picture()[2] != before; a.close()

@test
def buttons_tell_their_name_and_key(t):
    f = t / "a.md"; f.write_text(newline="", data="# x")
    a = App(f, settings="mode = split"); a.command(FIND)
    def all_tips():
        found, x = [], 0
        for y in (20, 57):
            for x in range(4, 1080, 8):
                a.send(a.window, 0x2A1, 0, y << 16 | x); now = a.tip()
                if now and now[0] not in found: found += now
                a.send(a.window, 0x2A3); assert a.tip() == []
        return found
    assert all_tips() == ["Open (Ctrl+O)", "Save (Ctrl+S)", "Refresh (F5)", "Write (Ctrl+1)", "Side by side (Ctrl+2)", "Preview (Ctrl+3)", "Headings (Ctrl+G)", "Find (Ctrl+F)",
                          "Features (F1)", "Menu", "Find previous (Shift+Enter)", "Find next (Enter)", "Close (Esc)"]
    a.send(a.window, 0x2A1, 0, 20 << 16 | 20); assert a.tip(); click(a, a.window, 87, 20); assert a.tip() == [], "a click ends it"
    a.close()

@test
def the_menu_has_its_order(t):
    f = t / "a.md"; f.write_text(newline="", data="x")
    def lines(a):
        menu, found = open_menu(a), []
        for i in range(user.GetMenuItemCount(menu)):
            line, state = menu_line(menu, i), user.GetMenuState(menu, i, 0x400) & 0xff
            found.append(line + (" (grey)" if line and state & 3 and not state & 0x10 else ""))
        close_menu(a); return found
    a = App(f, settings="mode = preview"); got = lines(a)
    assert got == ["Open\tCtrl+O", "Recent files", "Show in folder\tCtrl+Shift+E", "", "Save\tCtrl+S (grey)", "Save as...\tCtrl+Shift+S", "Refresh\tF5 (grey)", "",
                   "Write\tCtrl+1", "Side by side\tCtrl+2", "Preview\tCtrl+3", "", "Find\tCtrl+F", "Headings\tCtrl+G", "Back\tAlt+\u2190 (grey)", "Forward\tAlt+\u2192 (grey)", "", "Features\tF1"], got
    a.command(SPLIT); got = lines(a); assert got[-6:] == ["", "Bold\tCtrl+B", "Italic\tCtrl+I", "Link\tCtrl+K", "", "Features\tF1"], got; a.close()
    a = App(settings="mode = write"); assert "Show in folder\tCtrl+Shift+E (grey)" in lines(a); a.close()

@test
@out_of_sight
def shows_the_file_in_its_folder(t):
    folder = t / "\u011f \u015f, a"; folder.mkdir(); f = folder / "a b.md"; f.write_text(newline="", data="x")
    a = App(settings="mode = write"); a.press(ord("E"), 0x11, 0x10); assert a.explorer() == [] and a.dialog() is None; a.close()
    a = App(f, settings="mode = write"); a.press(ord("E"), 0x11, 0x10); assert a.explorer() == [f'/select,"{f}"']
    f.unlink(); a.command(SHOW_IN_FOLDER); assert a.dialog() is None and len(a.explorer()) == 1
    a.close(1)

@test
@out_of_sight
def links_to_the_web_go_to_the_browser(t):
    f = t / "a.md"; addresses = ["https://example.invalid/a?b=c&d#e", "http://example.invalid/", "mailto:a@example.invalid"]
    (t / "a.exe").write_bytes(b"MZ")  # a document starts no program: it is only shown in its folder
    for text, wanted in [(f"[x]({u})", u) for u in addresses] + [("https://example.invalid/bare", "https://example.invalid/bare"), ("[x](a.exe)", f'/select,"{t / "a.exe"}"'), ("[x](.)", f'"{t}"'), ("[x](file://server/share/a.md)", None), ("[x](//server/share/a.md)", None), ("[x](javascript:1)", None), ("[x](calc:)", None)]:
        f.write_text(newline="", data=text + "\n"); a = App("--light", f); a.settle(.1); x, y = link_at(a); click(a, a.preview, x, y)
        assert a.explorer() == ([wanted] if wanted else []) and a.dialog() is None and a.title().startswith("a.md"), (text, a.explorer()); a.close()

@test
def one_press_does_one_thing(t):
    CTRL, F1, F10 = 0x11, 0x70, 0x79
    f = t / "a.md"; f.write_text(newline="", data="one")
    a = App(f, settings="mode = write")
    def stays(what, key, *held):
        a.press(key, *held); assert what()
        for _ in range(3): a.press(key, *held, to=a.features_window, again=True); assert what(), (key, held)
    stays(lambda: a.features_window, F1); stays(lambda: not a.features_window, F1); stays(lambda: user.IsWindowVisible(w.HWND(a.box)), ord("F"), CTRL); a.press(0x1B, to=a.box)
    a.press(0xBB, CTRL); a.press(0xBB, CTRL, again=True); assert a.sci(2374) == 2, "the size goes on"
    # Alt or F10 alone goes nowhere: what is typed next is not lost.
    for h in (a.editor, a.window):
        for down, up, key in ((0x104, 0x105, 0x12), (0x104, 0x105, F10)): user.PostMessageW(h, down, key, 1); user.PostMessageW(h, up, key, 3 << 30 | 1); a.settle()
        a.send(a.window, 0x112, 0xF100, 0)
        i = (ctypes.c_byte * 72)(); ctypes.c_uint.from_buffer(i).value = 72; user.GetGUIThreadInfo(user.GetWindowThreadProcessId(w.HWND(a.window), None), ctypes.byref(i))
        assert not ctypes.c_uint.from_buffer(i, 4).value & 6, "no menu is open"
    user.PostMessageW(a.editor, 0x102, ord("x"), 0); until(lambda: a.text() == "xone", what="the letter"); a.close(1)

@test
def buttons_look_pressed_and_can_be_left(t):
    f = t / "a.md"; f.write_text(newline="", data="# x")
    a = App("--dark", f, settings="mode = write"); width = a.picture()[0]; c = w.RECT(); user.GetClientRect(w.HWND(a.window), ctypes.byref(c)); edge = (width - c.right) // 2
    off = a.picture()[1] - c.bottom - edge
    def back(x, y=7): d = a.picture()[2]; at = ((y + off) * width + x + edge) * 4; return tuple(d[at:at + 3][::-1])
    def blue(x):
        """Whether a sign is blue as a whole: the edges of a white one have a little of every color."""
        d = a.picture()[2]; ink = [p for y in range(10, 30) for u in range(x - 9, x + 9) if max(p := d[((y + off) * width + u + edge) * 4:][:3]) > 120]
        return sum(p[0] - p[2] for p in ink) > 40 * len(ink)
    # A word in the bar that is not chosen is dimmer, but not on the lighter ground of a button that is pressed.
    def under(x): a.send(a.window, 0x2A1, 0, 20 << 16 | x); name = a.tip(); a.send(a.window, 0x2A3); return name == ["Preview (Ctrl+3)"]
    its = [x for x in range(400, 800, 4) if under(x)]
    def brightest(): d = a.picture()[2]; return max(d[((y + off) * width + x + edge) * 4 + 1] for y in range(8, 32) for x in range(its[0], its[-1]))
    dim = brightest(); a.send(a.window, 0x201, 1, 20 << 16 | its[3]); over = brightest(); a.send(a.window, 0x200, 1, 20 << 16 | 300); a.send(a.window, 0x202, 0, 20 << 16 | 300); assert dim < 170 and over > 200 and brightest() == dim, (dim, over)
    BAR, ON = (43, 45, 49), (75, 79, 86); menu, info, find, heads = (c.right - 22 - 34 * i for i in range(4))
    # The ground of a sign is 32 by 30.
    a.command(FEATURES); row = [back(x, 20) == ON for x in range(info - 20, info + 21)]; assert row.count(True) >= 32 - 16 and row.index(True) == 4 and row[::-1].index(True) == 5, row
    column = [back(info - 15, y) == ON for y in range(0, 40)]; assert column == [5 <= y < 35 for y in range(40)], column
    assert blue(info) and not blue(find); a.command(FEATURES); assert not blue(info) and back(info - 14) == BAR
    at = 20 << 16 | info
    a.send(a.window, 0x201, 1, at); assert back(info - 14) == ON; a.send(a.window, 0x200, 1, 20 << 16 | 400); assert back(info - 14) == BAR
    a.send(a.window, 0x200, 1, at); a.send(a.window, 0x202, 0, 20 << 16 | 400); assert not a.features_window
    # Something else takes the mouse: it is not pressed any more.
    a.send(a.window, 0x201, 1, at); a.send(a.window, 0x215, 0, 0); assert back(info - 14) == BAR; a.send(a.window, 0x202, 0, at); a.settle(); assert not a.features_window
    click(a, a.window, info, 20); assert a.features_window; a.command(FEATURES)
    # A menu marks its button, and a second click on it closes the menu for good.
    shown = lambda: menu_window(a); leave = lambda: user.PostMessageW(a.window, 0x1F, 0, 0); at = 20 << 16 | menu
    user.PostMessageW(a.window, 0x201, 1, at); until(shown, what="the menu"); time.sleep(.1); assert back(menu - 14) == ON and blue(menu)
    leave(); user.PostMessageW(a.window, 0x201, 1, at); user.PostMessageW(a.window, 0x202, 0, at)
    until(lambda: not shown()); time.sleep(.2); assert not shown() and back(menu - 14) == BAR
    user.PostMessageW(a.window, 0x201, 1, at); until(shown, what="the menu again"); leave(); until(lambda: not shown())
    # The headings mark theirs as long as they are open.
    click(a, a.window, heads, 20); assert a.headings and back(heads - 14) == ON and blue(heads); click(a, a.window, heads, 20); assert not a.headings and back(heads - 14) == BAR and not blue(heads); a.close()

@test
def tips_are_below_the_middle_of_their_button(t):
    for x in (0, 1, 2):  # each the first one of its window
        a = App(settings="mode = write"); c, o = w.RECT(), w.POINT(); user.GetClientRect(w.HWND(a.window), ctypes.byref(c)); user.ClientToScreen(w.HWND(a.window), ctypes.byref(o)); middle = c.right - 22 - 34 * x
        for _ in range(2):
            a.send(a.window, 0x2A1, 0, 20 << 16 | middle); r = a.tip_place()
            assert abs((r.left + r.right) / 2 - o.x - middle) <= 1 and r.top == o.y + 35 + 4 and r.right - r.left > 20, (r.left, r.right, r.top, o.x + middle, o.y)
            a.send(a.window, 0x2A3)
        a.close()

@test
def the_list_of_features_stays_whole_on_every_screen(t):
    """The screen here keeps its size: the window goes to where it would be too far out, and hears that the screen has changed."""
    f = t / "a.md"; f.write_text(newline="", data="x"); work = w.RECT(); user.SystemParametersInfoW(48, 0, ctypes.byref(work), 0)
    whole = lambda r: work.left <= r.left and work.top <= r.top and r.right <= work.right and r.bottom <= work.bottom
    for dpi, first in ((96, True), (120, True), (120, False), (168, True), (192, True), (192, False), (288, False)):
        a = App(f, settings="mode = write"); [do() for do in (lambda: a.scale(dpi), lambda: a.command(FEATURES))[::1 if first else -1]]; r = place(a.features_window); assert whole(r), (dpi, first, r.top, r.bottom); a.close()
    a = App(f, settings="mode = write"); a.command(FEATURES); h = a.features_window
    for x, y in ((work.right - 100, work.bottom - 100), (work.left - 300, work.top - 200)):
        user.SetWindowPos(w.HWND(h), None, x, y, work.right + 500, work.bottom + 500, 0x14); a.send(h, 0x7E, 32, work.bottom << 16 | work.right); a.settle(); r = place(h)
        assert whole(r) and (r.right - r.left, r.bottom - r.top) == (work.right - work.left, work.bottom - work.top), (r.left, r.top, r.right, r.bottom)
    user.SetWindowPos(w.HWND(h), None, work.left + 30, work.top + 20, 720, 620, 0x14); a.send(h, 0x7E, 32, work.bottom << 16 | work.right); r = place(h); assert (r.left, r.top) == (work.left + 30, work.top + 20), "it stays where there is room"
    a.close()

@test
def the_list_of_features_waits_for_an_answer(t):
    """While a question or a window for choosing a file is open nothing else can be done, there either."""
    f = t / "a.md"; f.write_text(newline="", data="x")
    a = App(f, settings="mode = write"); a.type("y"); a.command(FEATURES); h = w.HWND(a.features_window); assert user.IsWindowEnabled(h)
    for message, c in ((0x111, OPEN), (0x111, SAVE_AS), (0x10, 0)):
        user.PostMessageW(a.window, message, c, 0); d = until(a.dialog, what="a window that asks"); time.sleep(.2)
        assert not user.IsWindowEnabled(h) and not user.IsWindowEnabled(w.HWND(a.window)), c
        user.PostMessageW(d, 0x111 if c else 0x400 + 102, 2, 0)
        until(lambda: a.dialog() is None, what="it to go"); until(lambda: user.IsWindowEnabled(h) and user.IsWindowEnabled(w.HWND(a.window)), what=f"the windows to be free again after {c}"); assert a.features_window, c
    assert a.text() == "yx"; a.close(1)

@test
def a_tip_goes_when_the_scale_changes(t):
    a = App(settings="mode = write"); a.send(a.window, 0x2A1, 0, 20 << 16 | 20); assert a.tip() == ["Open (Ctrl+O)"]
    a.send(a.window, 0x8001, 144); assert a.tip() == [], "it would stay where the button was"
    a.send(a.window, 0x2A1, 0, 30 << 16 | 30); assert a.tip() == ["Open (Ctrl+O)"]; a.close()

@test
def it_starts_as_large_as_it_was_left(t):
    """However it is started: by Explorer (1), by a command line that says nothing about it (10), or minimized (7, 2)."""
    f = t / "a.md"; f.write_text(newline="", data="x")
    for show in (1, 10, 7, 2):
        for large in (True, False):
            a = App(f, settings="mode = write\nlast_maximized = " + ("yes" if large else "no"), show=show)
            if show in (7, 2): assert user.IsIconic(w.HWND(a.window)), show; user.ShowWindow(w.HWND(a.window), 9); a.settle()
            assert bool(user.IsZoomed(w.HWND(a.window))) == large and not user.IsIconic(w.HWND(a.window)), (show, large)
            saved = dict(l.split(" = ", 1) for l in a.close()[1].splitlines() if l); assert saved["last_place"] == "60 40 1100 900" and saved.get("last_maximized", "no") == ("yes" if large else "no"), (show, saved)

@test
def words_can_be_read_in_both_colors(t):
    """The titles of the notes have a contrast of 4.5 at least."""
    def light(c): return sum(k * (v / 12.92 if v <= .03928 else ((v + .055) / 1.055) ** 2.4) for k, v in zip((.2126, .7152, .0722), (x / 255 for x in c)))
    def contrast(a_, b_): x, y = sorted((light(a_), light(b_))); return (y + .05) / (x + .05)
    kinds = {"NOTE": lambda r, g, b_: b_ > r + 60 and b_ > g + 30, "TIP": lambda r, g, b_: g > r + 50 and g > b_ + 30, "IMPORTANT": lambda r, g, b_: b_ > g + 60 and r > g + 25,
             "WARNING": lambda r, g, b_: r > b_ + 60 and g > b_ + 40, "CAUTION": lambda r, g, b_: r > g + 90 and r > b_ + 90}
    for theme, back in (("--light", (255, 255, 255)), ("--dark", (30, 31, 34))):
        for kind, wanted in kinds.items():
            f = t / "a.md"; f.write_text(newline="", data=f"> [!{kind}]\n> x\n"); a = App(theme, f, settings="mode = preview", size=(700, 300)); a.settle(.1); width, height, d = a.picture(h=a.preview)
            # The bar on the left has a color of its own; only words are to be read. The color that most of a word has is its ink.
            bar = next(x for x in range(width) if d[(30 * width + x) * 4:][:3] != d[:3]); ink = {}
            for y in range(min(height, 60)):
                for x in range(bar + 12, width - 20):
                    p = tuple(d[(y * width + x) * 4:][:3][::-1])
                    if p != back and wanted(*p): ink[p] = ink.get(p, 0) + 1
            most = max(ink, key=ink.get); assert contrast(most, back) >= 4.5, (theme, kind, most, contrast(most, back)); a.close()

@test
def what_is_selected_or_found_has_the_color_of_the_text(t):
    """On those grounds a link, a quote or colored code could hardly be read. Afterwards everything has its own color again."""
    texts = {"a link": "[MMword](a.md)\n", "a quote": "> MMword\n", "code": "```cpp\nreturn\n```\n", "a small heading": "###### MMword\n", "a picture": "![MMword](none.png)\n"}
    sources = {"a link": "https://a.bc/MMword", "a heading": "# MMword", "a sign": "---", "code": "`MMword`"}
    for theme in ("--light", "--dark"):
        f = t / "a.md"; f.write_text(newline="", data="x"); a = App(theme, f, settings="mode = split", size=(1000, 500)); a.settle(.2)
        def ink(h):
            """How dark the darkest place of its words is, or how light the lightest one: 765 is all the way."""
            width, height, d = a.picture(h=h); left = 60 if h == a.editor else 40  # neither the numbers of the lines nor the bar of a quote
            rows = b"".join(d[(y * width + left) * 4:(y * width + 330) * 4] for y in range(min(height, 90))); sums = set(map(sum, zip(rows[0::4], rows[1::4], rows[2::4]))); return 765 - min(sums) if theme == "--light" else max(sums)
        plain = 590
        for kind, text in texts.items():
            f.write_text(newline="", data=text); a.command(REFRESH); a.settle(.1); before, first = ink(a.preview), body(a, a.preview); assert before < plain, (theme, kind, before)
            a.press(ord("A"), 0x11, to=a.preview); after = ink(a.preview); click(a, a.preview, 300, 300)
            assert after > plain and body(a, a.preview) == first, (theme, kind, "selected in the preview", before, after)
            if kind == "a picture": continue
            a.command(FIND); find_text(a, "return" if kind == "code" else "word"); a.settle(.3); after = ink(a.preview); a.command(FIND_CLOSE); a.settle(.1)
            assert after > plain and body(a, a.preview) == first, (theme, kind, "found in the preview", before, after)
        for kind, text in sources.items():
            f.write_text(newline="", data=text + "\n"); a.command(REFRESH); a.press(ord("A"), 0x11, to=a.preview); a.sci(SCI_GOTOPOS, 0); before = ink(a.editor); assert before < plain, (theme, kind, before)
            a.sci(2160, 0, len(text)); a.settle(.1); after = ink(a.editor); a.sci(SCI_GOTOPOS, 0); a.settle(.1); assert after > plain > ink(a.editor), (theme, kind, "selected in the editor", before, after)
        a.close()
    # Thousands of such places in one paragraph do not hold it up.
    f.write_text(newline="", data="Some words here that are quite even. " * 550); a = App(f, settings="mode = preview"); a.command(FIND); find_text(a, "e"); a.settle(.5)
    start = a.worked(); [(user.RedrawWindow(w.HWND(a.preview), None, None, 0x101), a.send(a.preview, 0)) for _ in range(3)]; assert a.worked() - start < 1.5 and a.answers(), (a.worked() - start, a.slowest); a.close()

@test
def a_click_on_the_empty_preview_opens(t):
    f = t / "a.md"; f.write_text(newline="", data="x")
    a = App(settings="mode = split"); user.PostMessageW(a.preview, 0x201, 1, 100 << 16 | 100); a.settle(.2); assert a.dialog() is None, "not before the button is let go"
    user.PostMessageW(a.preview, 0x202, 0, 9000 << 16 | 100); a.settle(.2); assert a.dialog() is None, "it was drawn away"
    click(a, a.editor, 100, 100); assert a.dialog() is None and a.focus() == a.editor
    user.PostMessageW(a.preview, 0x201, 1, 100 << 16 | 100); user.PostMessageW(a.preview, 0x202, 0, 100 << 16 | 100); a.choose(f); until(lambda: a.title().startswith("a.md"))
    click(a, a.preview, 100, 300); assert a.dialog() is None; a.close()

@test
def an_empty_window_says_what_to_do(t):
    f = t / "a.md"; f.write_text(newline="", data="")
    a = App(f, settings="mode = split"); nothing = body(a, a.preview); a.close()
    a = App(settings="mode = split"); hint = body(a, a.preview); assert hint != nothing
    def shows(what, why): until(lambda: what(body(a, a.preview)), what=why)  # however long a busy computer takes
    a.type(" "); shows(lambda now: now == nothing, "the hint to go once something is written")
    a.sci(SCI_UNDO); shows(lambda now: now == hint, "the hint to come back")
    a.close()

@test
def the_wheel_changes_the_size_everywhere(t):
    f = t / "a.md"; f.write_text(newline="", data="x")
    a = App(f, settings="mode = split"); wheel(a, a.editor, 1, 8); assert a.sci(2374) == 1
    wheel(a, a.preview, 1, 8); assert a.sci(2374) == 2
    wheel(a, a.window, 1, 8); assert a.sci(2374) == 3
    wheel(a, a.editor, -1, 8); assert a.sci(2374) == 2; assert "zoom = 2" in a.close()[1]

@test
def headings_can_be_jumped_to(t):
    f = t / "a.md"; f.write_text(newline="", data=LONG)
    a = App(f, settings="headings = yes", size=(1100, 700)); a.settle(.4); assert marked(a) == ("Part 0", [0])
    go_to_heading(a, 30); at = a.scroll()[0]; assert at > 1000 and not a.editor and marked(a) == ("Part 30", [30]) and a.focus() in (a.preview, None)
    go_to_heading(a, 0); assert a.scroll()[0] < at; a.command(SPLIT)
    go_to_heading(a, 30); a.settle(.3); assert abs(a.scroll()[0] - at) < 2500 and LONG[a.sci(SCI_GETCURRENTPOS):].startswith("## Part 30") and marked(a) == ("Part 30", [30])
    a.command(WRITE); go_to_heading(a, 59); assert LONG[a.sci(SCI_GETCURRENTPOS):].startswith("## Part 59") and marked(a) == ("Part 59", [59])
    # The last ones cannot come to the top of the preview, and are marked all the same.
    a.command(PREVIEW); go_to_heading(a, 0); go_to_heading(a, 59); assert marked(a) == ("Part 59", [59]); a.close()

@test
def the_headings_open_and_close_and_are_remembered(t):
    f = t / "a.md"; f.write_text(newline="", data=LONG); CTRL = 0x11
    for mode, theme, size in (("preview", "--dark", (1100, 700)), ("write", "--light", (100, 100)), ("split", "--dark", (100, 100))):
        a = App(theme, f, settings=f"mode = {mode}\nsplit_percent = 40", size=size); c = w.RECT(); user.GetClientRect(w.HWND(a.window), ctypes.byref(c)); assert not a.headings
        def inside(h): r, o = place(h), w.POINT(); user.ClientToScreen(w.HWND(a.window), ctypes.byref(o)); return r.left - o.x, r.top - o.y, r.right - o.x, r.bottom - o.y
        def words(): width, height, d = a.picture(h=a.preview); return next(x for x in range(width) if any(abs(d[(y * width + x) * 4 + 1] - d[1]) > 60 for y in range(20, 60)))
        text = a.preview if mode == "preview" else a.editor; before = inside(text); left = words() if mode == "preview" else 0
        button = c.right - 22 - 34 * 3; click(a, a.window, button, 20); h = a.headings; assert h and inside(h) == (c.right - 240, 40, c.right, c.bottom), (inside(h), c.right)
        room = c.right - 240; now = inside(text); assert now[:2] == before[:2] and now[2] == (room if mode != "split" else room * 40 // 100) and now[3] == c.bottom, now
        if mode == "split": assert inside(a.preview) == (now[2] + 5, 40, room, c.bottom)
        if mode == "preview": assert words() == left
        if mode == "split":  # the line between them can be drawn, within what is left
            a.send(a.window, 0x201, 1, 200 << 16 | now[2] + 2); a.send(a.window, 0x200, 1, 200 << 16 | room // 2); a.send(a.window, 0x202, 0, 200 << 16 | room // 2); assert abs(inside(a.preview)[0] - room // 2 - 5) <= room // 100 + 1
        click(a, a.window, button, 20); assert not a.headings and inside(text)[0] == before[0]
        a.press(ord("G"), CTRL); assert a.headings; a.press(ord("G"), CTRL, to=a.headings, again=True); assert a.headings
        code, kept = a.close(); assert "headings = yes" in kept
        a = App(f, settings=kept); assert a.headings and marked(a)[0] == "Part 0"; a.command(HEADINGS); assert not a.headings; code, kept = a.close(); assert "headings = no" in kept

@test
def many_headings_scroll(t):
    f = t / "a.md"; f.write_text(newline="", data="".join(f"{'#' * (2 + i % 3)} Heading {i}\n\ntext\n\n" for i in range(300)))
    turn = w.UINT(); user.SystemParametersInfoW(104, 0, ctypes.byref(turn), 0)
    for theme, dpi, mode, size in (("--light", 96, "preview", (1100, 700)), ("--dark", 192, "write", (1500, 900)), ("--dark", 96, "split", (100, 100))):
        a = App(theme, f, settings=f"mode = {mode}\nheadings = yes", size=size)
        if dpi != 96: a.scale(dpi)
        high = 22 * dpi // 96; h = a.headings; at, all_, seen = bar_of(h); step = min(turn.value * high, seen); r = place(h)
        assert r.right - r.left == 240 * dpi // 96 and all_ == 300 * high - 1 and at == 0 and user.GetWindowLongW(w.HWND(h), -16) & 0x200000 and marked(a) == ("Heading 0", [0]), (at, all_, marked(a))
        # The wheel in whole turns and in the small ones of a touchpad. The text stays where it is.
        text = a.scroll()[0], a.editor and a.sci(SCI_GETFIRSTVISIBLELINE)
        user.PostMessageW(h, 0x20A, (-120 & 0xffff) << 16, 0); until(lambda: bar_of(h)[0] == step, what="a turn")
        for _ in range(10): user.PostMessageW(h, 0x20A, (-12 & 0xffff) << 16, 0)
        until(lambda: bar_of(h)[0] == 2 * step, what="ten small ones to make a turn")
        wheel(a, h, 200); assert bar_of(h)[0] == 0; wheel(a, h, -200); assert bar_of(h)[0] == 300 * high - seen
        # The bar, drawn by the mouse.
        wheel(a, h, 200); top = a.picture(h=h)[2]; draw_bar(a, h, 100); at = bar_of(h)[0]; track = seen - 34; want = 100 * (all_ - seen) / (track - max(17, track * seen // all_)); assert abs(at - want) < want / 8 and a.picture(h=h)[2] != top, (at, want)
        assert text == (a.scroll()[0], a.editor and a.sci(SCI_GETFIRSTVISIBLELINE))
        # With Ctrl it changes the size of the text, as everywhere.
        wheel(a, h, 1, 8); assert bar_of(h)[0] == at and (a.tip() or mode != "split"); a.command(ZOOM_RESET)
        # What is clicked is marked, and only that.
        y = 3 * high + high // 2; index = (at + y) // high; click(a, h, 60, y); a.send(h, 0x2A3); a.settle(.2); assert marked(a) == (f"Heading {index}", [index]), (marked(a), index)
        assert bar_of(h)[0] == at; a.close()

@test
def the_heading_at_hand_is_marked(t):
    f = t / "a.md"; f.write_text(newline="", data="before\n\n" + LONG)
    at = lambda a, i: a.text().index(f"## Part {i}\n")
    def follows(a):
        """Its line is in sight and is the only one that is marked."""
        name, lines = marked(a); assert lines == [int(name.split()[1])], (name, lines); return lines[0]
    a = App(f, settings="mode = write\nheadings = yes", size=(1100, 500)); assert marked(a) == ("", [])
    for i in (0, 40, 59, 7): a.sci(SCI_GOTOPOS, at(a, i) + 12); a.settle(); assert follows(a) == i
    a.sci(SCI_GOTOPOS, at(a, 8) - 1); a.settle(); assert follows(a) == 7; a.sci(SCI_GOTOPOS, 0); a.settle(); assert marked(a) == ("", []); a.command(PREVIEW)
    last = -1
    for _ in range(12): wheel(a, a.preview, -3); now = follows(a); assert now >= last; last = now
    assert last > 5; wheel(a, a.preview, 200); assert marked(a) == ("", []); a.press(0x23, to=a.preview); assert follows(a) > 50
    # Side by side: the side that was moved last.
    a.command(SPLIT); a.sci(SCI_GOTOPOS, at(a, 20)); a.settle(.2); assert follows(a) == 20; wheel(a, a.preview, 200); a.settle(.2); assert marked(a) == ("", []); wheel(a, a.preview, -20); seen = follows(a); assert 0 < seen < 60 and seen != 20
    a.sci(SCI_GOTOPOS, at(a, 50)); a.settle(.2); assert follows(a) == 50; a.close()

@test
def the_headings_are_those_of_the_text(t):
    f, g, none = t / "a.md", t / "three.md", t / "none.md"; f.write_text(newline="", data=LONG); g.write_text(newline="", data="## One & more\n\n### Two\n\n#### Three\n"); none.write_text(newline="", data="x")
    for mode in ("write", "split", "preview"):
        a = App("--light", f, settings=f"mode = {mode}\nheadings = yes\nrecent_2 = {g}\nrecent_3 = {none}"); h = a.headings; go_to_heading(a, 50)
        ink = lambda: {(y // 22, min(x for x in range(4, 200) if sum(d[(y * width + x) * 4:][:3]) < 500)) for width, height, d in [a.picture(h=h)] for y in range(height) if any(sum(d[(y * width + x) * 4:][:3]) < 500 for x in range(4, 200))}
        open_recent(a, 1); a.settle(.2); r = place(h); assert marked(a) == ("One & more", [0]) and {l for l, _ in ink()} == {0, 1, 2} and not user.GetWindowLongW(w.HWND(h), -16) & 0x200000, (marked(a), ink())
        left = [min(x for l, x in ink() if l == n) for n in range(3)]; assert left[0] < left[1] < left[2]
        open_recent(a, 2); a.settle(.2); assert marked(a) == ("", [])
        width, height, d = a.picture(h=h); grey = [d[(y * width + x) * 4] for y in range(22) for x in range(12, 100)]; assert 150 < min(grey) < 220, "it says so in grey"
        click(a, h, 40, 10); a.press(0x0D, to=h); a.press(0x28, to=h); assert a.headings
        # Changed on disk.
        none.write_text(newline="", data="# New\n\nx"); a.command(CHECK); a.command(REFRESH); a.settle(.2); assert marked(a) == ("New", [0]), mode; none.write_text(newline="", data="x"); a.close()

@test
def headings_of_one_html_block_have_their_own_lines(t):
    f = t / "a.md"; f.write_text(newline="", data='<div align="center">\n<h1>\n  Name\n</h1>\n<h2>What it is</h2>\n<p>some words</p>\n<h3>Left</h3> <h3>Right</h3>\n</div>\n\n## Next\n\n' + "Words.\n\n" * 60)
    names, lines = ["Name", "What it is", "Left", "Right", "Next"], [1, 4, 6, 6, 9]
    for mode in ("write", "split", "preview"):
        a = App(f, settings=f"mode = {mode}\nheadings = yes", size=(1100, 500)); a.settle(.2)
        for i in (0, 1, 2, 3, 2, 4, 3):
            go_to_heading(a, i); a.settle(.2); assert marked(a) == (names[i], [i]), (mode, i, marked(a))
            if a.editor: assert a.sci(2166, a.sci(SCI_GETCURRENTPOS)) == lines[i], (mode, i)
        if mode == "write":
            for line, name in enumerate(["", "Name", "Name", "Name", "What it is", "What it is", "Right", "Right", "Right", "Next"]): a.sci(2024, line); a.settle(); assert marked(a)[0] == name, line
        if mode == "preview":
            wheel(a, a.preview, 200); seen = [marked(a)[0]]
            for _ in range(60):
                a.send(a.preview, 0x20A, (-24 & 0xffff) << 16)
                if a.title(a.headings) != seen[-1]: seen.append(a.title(a.headings))
            assert [n for n in seen if n] == names, seen
        a.close()

@test
def headings_follow_what_is_written(t):
    f = t / "a.md"; f.write_text(newline="", data="text\n\n" + LONG)
    for mode in ("write", "split"):
        a = App(f, settings=f"mode = {mode}\nheadings = yes"); h = a.headings; a.sci(SCI_GOTOPOS, 0); lines = lambda: (bar_of(h)[1] + 1) // 22; assert lines() == 60
        a.type("# New\r"); until(lambda: lines() == 61 and marked(a) == ("New", [0]), what="the new one"); a.type("\r"); go_to_heading(a, 31); assert a.text()[a.sci(SCI_GETCURRENTPOS):].startswith("## Part 30\n")
        # Lines that were added or taken away above count at once.
        a.sci(SCI_GOTOPOS, 0)
        for c in "\r\r\r": a.send(a.editor, 0x100, 0x0D)
        click(a, h, 60, 31 * 22 + 11 - bar_of(h)[0]); assert a.text()[a.sci(SCI_GETCURRENTPOS):].startswith("## Part 30\n"); a.sci(2160, 0, a.text().index("# New")); a.sci(2180); click(a, h, 60, 31 * 22 + 11 - bar_of(h)[0]); assert a.text()[a.sci(SCI_GETCURRENTPOS):].startswith("## Part 30\n")
        a.sci(SCI_UNDO); a.settle(.5); a.sci(2004); until(lambda: lines() <= 1 and marked(a) == ("", []), what="none to be left"); a.sci(SCI_UNDO); until(lambda: lines() == 61, what="all to be back"); a.close(1)
    # A large text: the letters go on while its headings are read.
    big = t / "big.md"; big.write_text(newline="", data="text\n\n" + LONG * 150); a = App(big, settings="mode = write\nheadings = yes"); h = a.headings; until(lambda: bar_of(h)[1] + 1 == 9000 * 22, 9, "all of them")
    a.sci(SCI_GOTOPOS, 0); a.type("# New\r"); until(lambda: bar_of(h)[1] + 1 == 9001 * 22, 9, "the new one"); a.close(1)

@test
def the_headings_go_by_keyboard(t):
    ENTER, ESC, PAGE_UP, PAGE_DOWN, END, HOME, UP, DOWN, CTRL, SHIFT = 0x0D, 0x1B, 0x21, 0x22, 0x23, 0x24, 0x26, 0x28, 0x11, 0x10
    f = t / "a.md"; f.write_text(newline="", data="before\n\n" + "".join(f"# Heading {i}\n\n" for i in range(300)))
    a = App(f, settings="mode = write"); a.send(a.window, 6, 1, 0); a.press(ord("G"), CTRL); h = a.headings; on = lambda: a.title(h); page = bar_of(h)[2] // 22 - 1; assert a.focus() == h and on() == "Heading 0"
    for key, want in ((UP, 0), (DOWN, 1), (PAGE_DOWN, 1 + page), (PAGE_DOWN, 1 + 2 * page), (PAGE_UP, 1 + page), (END, 299), (DOWN, 299), (UP, 298), (HOME, 0), (END, 299)):
        a.press(key, to=h); assert on() == f"Heading {want}", (key, on()); at, _, seen = bar_of(h); assert at <= want * 22 <= at + seen - 22
    for key, *held in ((UP, SHIFT), (HOME, CTRL), (ord("X"),), (0x08,)): a.press(key, *held, to=h); assert on() == "Heading 299"
    assert not a.sci(SCI_GETMODIFY); a.press(ENTER, to=h); assert a.focus() == a.editor and a.sci(SCI_GETCURRENTPOS) == a.text().index("# Heading 299") and marked(a) == ("Heading 299", [299])
    # Esc goes back to the text and leaves everything as it is.
    a.press(ord("G"), CTRL); assert not a.headings and a.focus() == a.editor; a.press(ord("G"), CTRL); h = a.headings; a.press(HOME, to=h); a.press(ESC, to=h); assert a.headings == h and a.focus() == a.editor and on() == "Heading 299" and a.sci(SCI_GETCURRENTPOS) == a.text().index("# Heading 299")
    a.press(ord("G"), CTRL); a.press(ord("G"), CTRL); assert a.focus() == a.headings; a.press(ord("G"), CTRL, to=a.headings); assert not a.headings and a.focus() == a.editor
    # With the button the keyboard stays with the text.
    a.command(HEADINGS); assert a.headings and a.focus() == a.editor; a.type("x"); assert "x# Heading 299" in a.text(); a.close(1)

@test
def a_heading_that_is_cut_is_shown_whole(t):
    long = "A heading with far more words than the narrow panel has room for"; f = t / "a.md"; f.write_text(newline="", data=f"# {long}\n\n# Short\n"); a = App(f, settings="headings = yes"); h = a.headings
    def rest(line): a.send(h, 0x2A1, 0, line * 22 + 9 << 16 | 60); return a.tip()
    assert rest(0) == [long] and rest(1) == [] and rest(0) == [long]; a.send(h, 0x2A3); assert a.tip() == []
    rest(0); a.send(a.window, 6, 0, 0); assert a.tip() == []; rest(0); a.command(HEADINGS); assert a.tip() == []; a.command(HEADINGS); h = a.headings; assert rest(0) == [long]; a.close()

@test
def recent_files_are_kept(t):
    one, two = t / "bir & iki ş.md", t / "two.md"
    for f in (one, two): f.write_text(newline="", data=f.name, encoding="utf8")
    a = App(one); a.settle(.2); assert ini(a)["recent_1"] == str(one)
    b = App(two); b.close(); open_recent(a, 0); assert a.title().startswith(one.name)
    a.send(a.window, 0)
    c = App(settings=f"recent_1 = {two}\nrecent_2 = {one}\nrecent_3 = {t / 'gone.md'}\nfuture = stays"); open_recent(c, 1); assert c.title().startswith(one.name) and ini(c)["recent_1"] == str(one) and ini(c)["recent_2"] == str(two)
    open_recent(c, 2); assert c.dialog() is None and "recent_3" not in ini(c); open_recent(c, 7)
    c.command(RECENT_CLEAR); assert not [k for k in ini(c) if k.startswith("recent")] and ini(c)["future"] == "stays"; c.close(); a.close()

@test
def a_file_that_is_gone_leaves_the_list_once_it_was_said(t):
    f, gone = t / "a.md", t / "gone.md"; f.write_text(newline="", data="x")
    a = App(f, settings=f"mode = write\nrecent_1 = {f}\nrecent_2 = {gone}"); a.type("y"); open_menu(a); close_menu(a)
    a.command(RECENT + 1, wait=False); a.answer(-1); assert ini(a).get("recent_2") == str(gone) and a.tip() == [] and a.text() == "yx", "it was left before anything was said"
    a.command(RECENT + 1, wait=False); a.answer(1); assert "recent_2" not in ini(a) and a.text() == "yx"; a.close(1)

@test
def the_menu_opens_what_it_shows(t):
    one, two, three = (t / n for n in ("one.md", "two.md", "three.md"))
    for f in (one, two, three): f.write_text(newline="", data=f.name)
    a = App(settings=f"mode = write\nrecent_1 = {one}\nrecent_2 = {two}"); menu = user.GetSubMenu(open_menu(a), 1); shown = menu_line(menu, 0)
    b = a.settings.read_text(encoding="utf8"); a.settings.write_text(b.replace(str(two), str(one)).replace(f"recent_1 = {one}", f"recent_1 = {three}"), encoding="utf8")  # another window opened a third one
    close_menu(a); a.command(RECENT); assert shown.startswith("one.md\t") and a.title().startswith("one.md"), a.title(); a.close()

@test
def lines_of_a_menu_are_cut_in_the_right_place(t):
    smile = "\U0001F600"; units = lambda text: len(text.encode("utf-16-le")) // 2
    def seen(line): assert "\ufffd" not in line and not any(0xD800 <= ord(c) < 0xE000 for c in line), ascii(line); return line.replace("&&", "&")
    # In a line of 160 the sign to be cut is a & once and the first half of a smile once.
    files = ["C:\\" + "&" * 200 + ".md", "C:\\" + "b" * 158 + smile * 10 + ".md", "C:\\" + "c" * 157 + smile * 10 + ".md", "C:\\R&D.md"]
    heads = ["&" * 310, "d" * 298 + smile * 5, "e" * 297 + smile * 5]
    f = t / "a.md"; f.write_text(newline="", encoding="utf8", data="".join(f"# {h}\n\n" for h in heads))
    a = App(f, settings="mode = write\n" + "".join(f"recent_{i + 2} = {p}\n" for i, p in enumerate(files)))
    menu = user.GetSubMenu(open_menu(a), 1); lines = [menu_line(menu, i) for i in range(1, 5)]; close_menu(a)
    assert lines[0].count("&") == 2 * 159, "half of a doubled & would underline the next letter"
    assert [seen(l) for l in lines] == ["&" * 159 + "\u2026", "b" * 158 + "\u2026", "c" * 157 + smile + "\u2026", "R&D.md\tC:\\"], lines
    a.press(ord("G"), 0x11); h = a.headings; lines = [a.title(h)]
    for _ in range(2): a.press(0x28, to=h); lines.append(a.title(h))
    assert lines == ["&" * 299 + "\u2026", "d" * 298 + "\u2026", "e" * 297 + smile + "\u2026"], lines
    # And in a message, which shows 60.
    name = "g" * 43 + smile * 20 + ".md"; a.close(); a = App(settings=f"mode = write\nrecent_1 = {t / name}"); open_recent(a, 0); said = seen(a.tip()[0]); assert said == '"' + "g" * 43 + "\u2026" + smile * 6 + '.md" is not there', (said, units(said)); a.close()

def pixel(app, color):
    width, height, d = app.picture(h=app.preview); at = -1
    while True:
        at = d.index(bytes(color), at + 1)
        if at % 4 == 0: return at // 4 % width, at // 4 // width
@test
def a_click_ticks_a_task(t):
    f = t / "a.md"; start = "---\na: b\n---\r\nş\n\n- [ ] one\n\n  > - [x] two\n"; f.write_text(newline="", data=start, encoding="utf8")
    a = App("--light", f); a.settle(.2); assert not a.editor
    x, y = pixel(a, (118, 109, 101)); click(a, a.preview, x + 6, y + 6); a.settle(.2)
    assert a.title().startswith("\u25cf") and f.read_text(encoding="utf8", newline="") == start, "it is a change, and saved like one"
    a.press(ord("Z"), 0x11, to=a.preview); assert a.title().startswith("a.md")
    a.press(ord("Y"), 0x11, to=a.preview); a.command(SAVE); assert f.read_bytes().decode() == start.replace("[ ]", "[x]")
    a.command(SPLIT); a.settle(.2); a.sci(SCI_GOTOPOS, 3); x, y = pixel(a, (218, 105, 9)); click(a, a.preview, x + 6, y + 6); assert a.text() == start and a.sci(SCI_GETCURRENTPOS) == 3
    click(a, a.preview, x + 60, y + 6); assert a.text() == start, "beside the box nothing happens"; a.close(1)

@test
def keys_for_writing(t):
    CTRL = 0x11
    f = t / "a.md"; f.write_text(newline="", data="- [x] one\r\n9. nine\r\n")
    a = App(f, settings="mode = write"); a.sci(SCI_GOTOPOS, 9); a.press(0x0D); a.type("two"); assert a.text().startswith("- [x] one\r\n- [ ] two\r\n9.")
    a.press(0x0D); a.press(0x0D); assert a.text().startswith("- [x] one\r\n- [ ] two\r\n\r\n9."), a.text()
    a.sci(SCI_GOTOPOS, a.text().index("nine") + 4); a.press(0x0D); assert a.text().endswith("9. nine\r\n10. \r\n")
    a.sci(2160, 6, 9); a.press(ord("B"), CTRL); a.press(ord("I"), CTRL); assert a.text().startswith("- [x] ***one***\r"); a.press(ord("B"), CTRL); a.press(ord("I"), CTRL); assert a.text().startswith("- [x] one\r")
    a.press(ord("K"), CTRL); a.type("u"); assert a.text().startswith("- [x] [one](u)\r"); a.close(1)
    f.write_text(newline="", data="```\n- x\n```\n"); a = App(f, settings="mode = write"); a.sci(SCI_GOTOPOS, 7); a.press(0x0D); assert a.text() == "```\n- x\n\n```\n", "code is no list"; a.close(1)
    a = App(f); a.press(ord("B"), CTRL); a.command(BOLD); assert not a.editor and a.title().startswith("a.md"); a.close()

@test
def every_letter_is_as_wide_as_the_others(t):
    """In the text and in the preview, for words, titles, code and what is bold or slanted: the font is there in all its styles."""
    f = t / "a.md"
    for around in ("{}", "# {}", "`{}`", "**{}**", "*{}*", "```\n{}\n```"):
        ends = []
        for letter in "iM":
            f.write_text(newline="", data=around.format(f"|{letter * 20}|") + "\n"); a = App("--light", f, settings="mode = split", size=(1200, 400)); a.settle(.1); a.sci(2076, 0)
            for h in (a.editor, a.preview):
                width, height, d = a.picture(h=h); ends.append(max(x for y in range(min(height, 110)) for x in range(60, width - 24) if d[(y * width + x) * 4 + 1] < 130))
            a.close()
        assert ends[0] > 180 and ends[1] > 180 and abs(ends[0] - ends[2]) <= 1 and abs(ends[1] - ends[3]) <= 1, (around, ends)

@test
def code_has_colors(t):
    f = t / "a.md"; f.write_text(newline="", data="```js\nreturn return return\n```\n"); plain = t / "b.md"; plain.write_text(newline="", data="```\nreturn return return\n```\n")
    def red(app): d = app.picture(h=app.preview)[2]; return sum(1 for i in range(0, len(d), 4) if d[i + 2] > d[i] + 90 and d[i + 2] > d[i + 1] + 90)
    a, b = App("--light", f), App("--light", plain); a.settle(.2); assert red(a) > 60 and red(b) == 0, (red(a), red(b)); a.close(); b.close()

@test
def the_font_comes_from_its_folder_where_windows_lacks_it(t):
    """As on a computer without it: from its folder it looks the same, bold and slanted too, and without the folder everything can still be read."""
    import driver
    alone = t / "alone"; alone.mkdir(); shutil.copy(driver.exe, alone / "x.exe"); f = t / "a.md"; f.write_text(newline="", data="# Title\n\nWords **bold** *slanted* `code`\n"); looks = {}
    for where in ("Windows", "folder", "nowhere"):
        if where == "folder": shutil.copytree(root / "third_party" / "fonts", alone / "fonts")
        if where == "nowhere": shutil.rmtree(alone / "fonts")
        a = App("--light", *(["--own-font"] if where != "Windows" else []), f, settings="mode = split", size=(1000, 500), program=alone / "x.exe"); a.settle(.3); looks[where] = body(a, a.editor), body(a, a.preview), a.picture()[2]
        for side in looks[where][:2]: assert sum(1 for i in range(0, len(side), 4) if side[i + 1] < 100) > 300, (where, "there are letters")
        a.close()
    different = lambda one, other: [x != y for x, y in zip(looks[one], looks[other])]
    assert all(different("nowhere", "folder")) and (looks["folder"] == looks["Windows"] or looks["nowhere"] == looks["Windows"]), "Windows has the font or not"


def run(name):
    started = time.time()
    try:
        with tempfile.TemporaryDirectory(prefix="sme-") as folder: tests[name](Path(folder))
        return name, time.time() - started, None
    except BaseException: return name, time.time() - started, traceback.format_exc()

if __name__ == "__main__":
    chosen = sys.argv[1:] or list(tests)
    left = [n for n in chosen if getattr(tests[n], "only", "") == ("SME_SHOW=1" if hidden.is_hidden() else "no SME_SHOW")]
    chosen = [n for n in chosen if n not in left]
    with ThreadPoolExecutor(5) as pool: results = list(pool.map(run, chosen))
    for name, seconds, error in results:
        print(f"{'FAILED' if error else 'ok    '} {seconds:5.1f} s  {name}")
        if error: print(error)
    for p in App.running:
        if p.poll() is None: p.kill()
    failed = sum(1 for r in results if r[2])
    print(f"{len(results) - failed} passed, {failed} failed" + "".join(f", left out: {n} (it needs {tests[n].only})" for n in left))
    sys.exit(failed != 0)
