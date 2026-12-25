"""Takes real Markdown files apart, only reading them: nothing may crash, and every file must come back byte for byte.
Usage: python tests/corpus.py <folder>..."""
import os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

exe = Path(__file__).resolve().parent.parent / "build" / "core_test.exe"
skip = {"node_modules", ".git", "Library", "PackageCache", "venv", ".venv", "site-packages", "build", "dist"}
files = []
for root in sys.argv[1:]:
    for folder, folders, names in os.walk(root):
        folders[:] = [f for f in folders if f not in skip]
        files += [os.path.join(folder, n) for n in names if n.lower().endswith((".md", ".markdown"))]

if not files: sys.exit("No Markdown files there: nothing was tried.")

def run(batch):
    with tempfile.TemporaryDirectory() as t:
        return subprocess.run([exe, os.path.join(t, "x"), *batch], capture_output=True, text=True, encoding="utf8", errors="replace", timeout=60)

bad = 0
with ThreadPoolExecutor(4) as pool:
    for r in pool.map(run, [files[i:i + 100] for i in range(0, len(files), 100)]):
        bad += r.returncode != 0
        for line in r.stdout.splitlines()[:-1] if r.returncode == 0 else r.stdout.splitlines() + [f"exit code {r.returncode}"]:
            print(line[-160:])
print(len(files), "files,", bad, "batches with a failure")
sys.exit(bad != 0)
