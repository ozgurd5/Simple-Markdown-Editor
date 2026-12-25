"""Opens the largest real Markdown files in the real window and goes through each from end to end; they are only read.
Usage: python tests/corpus_ui.py <folder>..."""
import sys
from concurrent.futures import ThreadPoolExecutor
from driver import *

skip = {"node_modules", ".git", "Library", "PackageCache", "venv", ".venv", "site-packages", "build", "dist"}
files, seen = [], set()
for top in sys.argv[1:]:
    for folder, folders, names in os.walk(top):
        folders[:] = [f for f in folders if f not in skip]
        for n in names:
            path = os.path.join(folder, n)
            if n.lower().endswith((".md", ".markdown")) and (size := os.path.getsize(path)) not in seen: seen.add(size); files.append((size, path))
files = [f for _, f in sorted(files, reverse=True)[:80]]
if not files: sys.exit("No Markdown files there: nothing was tried.")

def walk(file):
    before = os.stat(file)
    try:
        a = App(file, settings="mode = split", size=(1200, 800)); a.settle(.8)
        end, size = a.scroll()[1:]
        for y in range(0, end, max(1, end // 25)): a.send(a.preview, 0x115, 3); a.sci(SCI_LINESCROLL, 0, max(1, a.sci(SCI_GETLINECOUNT) // 25))
        a.send(a.preview, 0x100, 0x23); a.settle()
        at, end, size = a.scroll(); assert at + size >= end, (at, size, end)
        assert a.close()[0] == 0
        after = os.stat(file); assert (before.st_mtime_ns, before.st_size) == (after.st_mtime_ns, after.st_size)
    except BaseException as e: return f"{file}: {type(e).__name__} {e}"

with ThreadPoolExecutor(5) as pool: errors = [e for e in pool.map(walk, files) if e]
for p in App.running:
    if p.poll() is None: p.kill()
print(len(files), "files,", len(errors), "failed"); [print(e) for e in errors]
sys.exit(bool(errors))
