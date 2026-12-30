# SPDX-License-Identifier: GPL-3.0-or-later
"""er_checked_sites.py: every place of the game that the co-op compares or hooks has bytes to compare with.

addr::matches() says no to a site of src/er/addresses.txt whose number of code bytes (third column) is 0: the co-op then
switches itself off at every start, and no offline test sees it (2026-12-23, kWorldLoaded). Run by build_er.bat; exit code 1
names the sites. No game file is needed.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
size = {}
for line in [s for d in ("fps-unlock-er/src/er", "src/er") for s in (ROOT / d / "addresses.txt").read_text(encoding="utf-8").splitlines()]:
    m = re.match(r"(k\w+)\s*\|\s*0x[0-9A-Fa-f]+\s*\|\s*(\d+)", line)
    if m:
        size[m.group(1)] = int(m.group(2))

CALL = re.compile(r"\b(?:matches|detour|mid_hook|redirect|redirect_call|patch)\s*\(\s*(?:addr::)?(k[A-Z]\w+)")
LIST = re.compile(r"\bSite\s*\*\s*(?:const\s*)?\w*\s*(?:\[\w*\])?\s*=\s*\{([^}]*)\}")
bad = []
seen = 0
for path in sorted(p for d in ("fps-unlock-er/src/er", "src/er") for p in (ROOT / d).rglob("*")):
    if path.suffix not in (".cpp", ".h"):
        continue
    text = path.read_text(encoding="utf-8", errors="replace")
    used = [(m.start(), m.group(1)) for m in CALL.finditer(text)]
    used += [(m.start(), k) for m in LIST.finditer(text) for k in re.findall(r"addr::(k[A-Z]\w+)", m.group(1))]
    for at, name in used:
        if name not in size:
            continue
        seen += 1
        if size[name] == 0:
            bad.append(f"{path.relative_to(ROOT).as_posix()}:{text.count(chr(10), 0, at) + 1}: {name} is compared or hooked, "
                       "and addresses.txt has no code bytes for it (third column 0)")
if seen < 100:
    bad.append(f"only {seen} uses found: the patterns of this script do not fit the source any more")
print("\n".join(bad) if bad else f"checked sites: {seen} uses, each with its bytes")
sys.exit(1 if bad else 0)
