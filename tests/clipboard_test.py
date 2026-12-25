"""Tests of copying, cutting and pasting, and of a clipboard that another program does not let go of. They run where there is another
clipboard, so the one in use stays as it is. Usage: python tests/clipboard_test.py"""
import hidden

hidden.hide(own_clipboard=True)  # before driver.py, which would be content with a desktop
assert hidden.has_own_clipboard()

from driver import *

kernel = ctypes.WinDLL("kernel32", use_last_error=True)
user.OpenClipboard.argtypes = [w.HWND]; user.GetClipboardData.restype = kernel.GlobalLock.restype = ctypes.c_void_p; user.SetClipboardData.argtypes = [w.UINT, ctypes.c_void_p]
kernel.GlobalLock.argtypes = kernel.GlobalUnlock.argtypes = [ctypes.c_void_p]; kernel.GlobalAlloc.restype = ctypes.c_void_p; kernel.GlobalAlloc.argtypes = [w.UINT, ctypes.c_size_t]
user.IsWindowVisible = lambda h: user.GetWindowLongW(h, -16) & 0x10000000  # over there Windows itself says no: nobody can see that station
CTRL, SHIFT, INSERT, DELETE = 0x11, 0x10, 0x2D, 0x2E

def opened(): until(lambda: user.OpenClipboard(None), what="the clipboard")
def copied():
    opened()
    try:
        g = user.GetClipboardData(13)
        if not g: return None
        text = ctypes.wstring_at(kernel.GlobalLock(g)); kernel.GlobalUnlock(g); return text
    finally: user.CloseClipboard()
def put(text):
    opened(); user.EmptyClipboard(); b = ctypes.create_unicode_buffer(text); g = kernel.GlobalAlloc(2, ctypes.sizeof(b))
    ctypes.memmove(kernel.GlobalLock(g), b, ctypes.sizeof(b)); kernel.GlobalUnlock(g); user.SetClipboardData(13, g); user.CloseClipboard()
def field(app, h, text=None):
    b = ctypes.create_unicode_buffer(300)
    if text is None: app.send(h, 0xD, 300, ctypes.addressof(b)); return b.value
    b.value = text; app.send(h, 0xC, 0, ctypes.addressof(b)); app.send(h, 0xB1, 0, -1)

with tempfile.TemporaryDirectory(prefix="sme-") as folder:
    f = Path(folder) / "a.md"; f.write_text(newline="", data="one two\r\n")
    a = App(f, settings="mode = split", size=(700, 500)); a.command(FIND); a.settle(.3); said = lambda: a.tip()
    # What the keys do while the clipboard is free: the same in the text and in the field.
    for key, cut in ((ord("C"), False), (ord("X"), True)):
        put("before"); a.sci(2160, 0, 3); a.press(key, CTRL); assert copied() == "one" and a.text() == (" two\r\n" if cut else "one two\r\n") and not said(), (key, a.text(), said())
        if cut: a.sci(SCI_UNDO); assert a.text() == "one two\r\n", "one step back"
        put("before"); field(a, a.box, "word"); a.press(key, CTRL, to=a.box); assert copied() == "word" and field(a, a.box) == ("" if cut else "word") and not said(), (key, copied(), field(a, a.box), said())
    put("new"); a.sci(2160, 0, 3); a.press(ord("V"), CTRL); assert a.text() == "new two\r\n"; a.sci(SCI_UNDO)
    field(a, a.box, "word"); a.press(ord("V"), CTRL, to=a.box); assert field(a, a.box) == "new"
    a.press(ord("A"), CTRL, to=a.preview); a.press(ord("C"), CTRL, to=a.preview); assert copied().strip() == "one two" and not said(), copied()
    # Every other key that programs use for these belongs to nobody here: nothing is copied, cut, pasted or written, in the text and in the preview.
    put("before"); at = user.GetClipboardSequenceNumber(); a.sci(2160, 0, 3)
    for key, *held in ((ord("C"), CTRL, SHIFT), (ord("X"), CTRL, SHIFT), (ord("V"), CTRL, SHIFT), (INSERT, CTRL), (INSERT, SHIFT), (DELETE, SHIFT), (INSERT, CTRL, SHIFT)):
        for h in (a.editor, a.preview): a.press(key, *held, to=h); assert a.text() == "one two\r\n" and copied() == "before" and user.GetClipboardSequenceNumber() == at, (key, held, a.text())
    # A field of Windows keeps the ones it has everywhere.
    field(a, a.box, "word"); a.press(INSERT, CTRL, to=a.box); assert copied() == "word"; a.press(DELETE, SHIFT, to=a.box); assert field(a, a.box) == ""; a.press(INSERT, SHIFT, to=a.box); assert field(a, a.box) == "word"
    # Nothing is selected: nothing happens, and nothing is said.
    put("before"); at = user.GetClipboardSequenceNumber(); a.sci(2160, 1, 1)
    for key in "CX": a.press(ord(key), CTRL); assert user.GetClipboardSequenceNumber() == at and a.text() == "one two\r\n" and not said()
    # Another program holds it: it is said, and what could not be copied is not cut away.
    for where, h in (("text", a.editor), ("find", a.box), ("preview", a.preview)):
        for key in "CX" if where != "preview" else "C":
            if where == "text": a.sci(2160, 0, 3)
            elif where == "preview": a.press(ord("A"), CTRL, to=h)
            else: field(a, h, "word")
            opened()
            try: a.press(ord(key), CTRL, to=h); now = said()
            finally: user.CloseClipboard()
            assert now == ["The clipboard is busy"] and a.text() == "one two\r\n" and copied() == "before", (where, key, now, a.text())
            if where == "find": assert field(a, h) == "word", key
            a.send(a.window, 0x113, 2); assert not said()  # the time of the message is over
    a.close()
print("ok")
