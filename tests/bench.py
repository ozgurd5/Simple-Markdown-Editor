"""Compares the program with another build of it, both started in turn, and with itself: a difference that is not clearly larger than
that one says nothing. How long a start takes is another matter on every computer and is not told.
Usage: python tests/bench.py <the other SimpleMarkdownEditor.exe> [Markdown files...]"""
import statistics, sys
from driver import *

ROUNDS = 40
if len(sys.argv) < 2: sys.exit(__doc__)
other = Path(sys.argv[1]).resolve(); assert other.exists(), other

def start(program, file, home):
    began = time.perf_counter()
    out = subprocess.run([program, "--quiet", "--bench", file], capture_output=True, text=True, env={**os.environ, "APPDATA": home}, timeout=60).stdout
    return float(out.split()[0]), (time.perf_counter() - began) * 1000  # the first picture, and until it is closed again

def private(program, file, mode):
    """The memory of its own while it waits, in MB."""
    a = App(file, settings=f"mode = {mode}", size=(1200, 900), program=program); a.settle(1.2)
    c = (ctypes.c_size_t * 10)(); ctypes.windll.kernel32.K32GetProcessMemoryInfo(w.HANDLE(int(a.process._handle)), ctypes.byref(c), ctypes.sizeof(c)); a.close(); return c[9] / 2**20

def verdict(pairs, itself):
    """Told apart when three of four rounds say the same and the usual difference is more than twice that of the program with itself."""
    usual, noise = statistics.median(pairs), abs(statistics.median(itself)); same = max(sum(p > 0 for p in pairs), sum(p < 0 for p in pairs))
    return f"{abs(usual):.1f} ms {'slower' if usual > 0 else 'faster'}" if same >= len(pairs) * .75 and abs(usual) > 2 * noise else "cannot be told apart"

for file in sys.argv[2:] or [root / "tests" / "media" / "sample.md"]:
    print(Path(file).name, f"({os.path.getsize(file) / 1024:.0f} KB), compared with {other}", flush=True)
    for mode in ("preview", "split", "write"):
        with tempfile.TemporaryDirectory() as home:
            os.mkdir(home + "/Simple Markdown Editor"); Path(home + "/Simple Markdown Editor/settings.ini").write_text(f"mode = {mode}\nlast_place = 60 40 1200 900\n")
            rounds = []
            for i in range(-2, ROUNDS):  # two to warm up; and each comes first as often as the others
                order = [("this", exe), ("other", other), ("again", exe)]; order = order[i % 3:] + order[:i % 3]
                got = {name: start(program, file, home) for name, program in order}
                if i >= 0: rounds.append(got)
        said = [verdict([r["this"][n] - r["other"][n] for r in rounds], [r["this"][n] - r["again"][n] for r in rounds]) for n in (0, 1)]
        ours, theirs = private(exe, file, mode), private(other, file, mode); more = ours - theirs
        print(f"  {mode:8} first picture: {said[0]}; opened and closed again: {said[1]}; memory: " + (f"{abs(more):.1f} MB {'more' if more > 0 else 'less'}" if abs(more) > .3 else "the same"), flush=True)
