# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
# Makes the Elden Ring edition's zip out of a folder and checks it (package_release_er.bat runs it):
#   python -I tools/package_er.py <folder> <zip>    makes the zip, checks it, and deletes it when something was found
#   python -I tools/package_er.py --check <zip>     checks one that is there and leaves it
# Exit 0: nothing found. Exit 1: every finding on a line of its own.
#
#   * the zip holds the files it should and no other, their folders written with "/" (Windows PowerShell's Compress-Archive
#     writes "\", which Linux takes for a part of the name: the Steam Deck would get no PrepareToCoop folder);
#   * the launcher and the DLL are a release build (no text that only a diagnostics build has) of src/er/er_version.h's
#     version, and the INI has no [Diagnostics] and no test key;
#   * the README names every key of the INI, with the default the INI gives it;
#   * dearxan's third-party list is the one the other editions ship (third_party/dearxan/THIRD-PARTY.txt), from "How the
#     list was made" on: a newer dearxan needs all of them changed;
#   * nothing personal is in any file: this PC's user and computer name, a path of a user's folder or of another drive,
#     a Steam id, an e-mail address (the names come from the PC that builds, so none is written here);
#   * the texts keep the project's rules: no emojis, no "what's new", other mods under the names the project uses.
import os
import re
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = "PrepareToCoop-ER.exe"
DLL = "PrepareToCoop/er_prepare_to_coop.dll"
INI = "PrepareToCoop/ER-Prepare-to-Coop.ini"
LAUNCH = "launch_elden_ring.sh"  # for Linux and the Steam Deck
FILES = [EXE, DLL, INI, LAUNCH, "README.md", "NOTICE.md", "LICENSE.txt", "FPS-Unlock-LICENSE.txt", "dearxan-LICENSE-MIT.txt",
         "dearxan-LICENSE-APACHE.txt", "dearxan-THIRD-PARTY.txt", "SafetyHook-LICENSE.txt", "Zydis-LICENSE.txt",
         "Zycore-LICENSE.txt"]
OURS = [INI, "README.md", "NOTICE.md"]
# Texts that only a diagnostics build has (FPSU_DIAGNOSTICS): its line in the log and its remote control's file. The names of
# the hidden test keys are no mark: the INI's reader knows them in both builds, and a release build leaves their values unread.
TEST_ONLY = ["(diagnostics build)", "fpsu-remote",
             "release build with the test's achievement swallow"]  # build_er.bat releasetest
# Built elsewhere: dearxan's and Rust's own build machines, in the panic messages of the library.
OTHERS_PATHS = [r"C:\Users\runneradmin"]

found = []


def finding(text):
    found.append(text)


def strings(data):
    """Every run of 5 or more printable characters, one byte or two bytes each."""
    for m in re.finditer(rb"[\x20-\x7e]{5,}", data):
        yield m.group().decode("ascii")
    for m in re.finditer(rb"(?:[\x20-\x7e]\x00){5,}", data):
        yield m.group().decode("utf-16-le")


def without_code(data):
    """A program's bytes with its machine code blanked: no text of ours lies there, and among a megabyte of
    instructions a few bytes can look like an e-mail address by chance ('d@85.LX' was a compare and a jump)."""
    if data[:2] != b"MZ":
        return data
    out = bytearray(data)
    pe = int.from_bytes(data[0x3C:0x40], "little")
    first = pe + 24 + int.from_bytes(data[pe + 20:pe + 22], "little")
    for i in range(int.from_bytes(data[pe + 6:pe + 8], "little")):
        head = data[first + 40 * i:first + 40 * i + 40]
        size, start = int.from_bytes(head[16:20], "little"), int.from_bytes(head[20:24], "little")
        if int.from_bytes(head[36:40], "little") & 0x20000000:  # may be executed
            out[start:start + size] = bytes(size)
    return bytes(out)


def mail(name, texts):
    for s in texts:
        for m in re.finditer(r"[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+\.[A-Za-z]{2,}", s):
            finding(f"{name}: an e-mail address: {m.group()!r}")


def personal(name, texts):
    names = {os.environ.get("USERNAME", ""), os.environ.get("COMPUTERNAME", ""),
             os.path.basename(os.path.expanduser("~"))}
    names = [n for n in names if len(n) >= 3]
    for s in texts:
        for n in names:
            if re.search(r"(?<![A-Za-z0-9])" + re.escape(n) + r"(?![A-Za-z0-9])", s, re.I):
                finding(f"{name}: a name of this PC: {s[:120]!r}")
        for m in re.finditer(r"(?<![A-Za-z])[A-Za-z]:[\\/](?:Users[\\/][A-Za-z0-9._-]+|[A-Za-z0-9._ -]+[\\/])", s):
            if not any(m.group().lower().startswith(o.lower()) for o in OTHERS_PATHS):
                finding(f"{name}: a path: {s[:160]!r}")
        if re.search(r"(?<!\d)7656119\d{10}(?!\d)", s):
            finding(f"{name}: a Steam id: {s[:120]!r}")


def make(folder, path):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for base, _, names in sorted(os.walk(folder)):
            for name in sorted(names):
                full = os.path.join(base, name)
                z.write(full, os.path.relpath(full, folder).replace(os.sep, "/"))


def check(path, version):
    if os.path.basename(path) != f"Prepare-to-Coop-v{version}-ER.zip":
        finding(f"the zip's name is not Prepare-to-Coop-v{version}-ER.zip")
    with zipfile.ZipFile(path) as z:
        for i in z.infolist():
            if "\\" in i.orig_filename:
                finding(f"written with a backslash: {i.orig_filename}")
        held = {i.filename: z.read(i) for i in z.infolist()}
    for name in sorted(set(FILES) - set(held)):
        finding(f"missing: {name}")
    for name in sorted(set(held) - set(FILES)):
        finding(f"not one of the package's files: {name}")
    if found:
        return len(held), 0

    if b"\r" in held[LAUNCH]:
        finding(f"{LAUNCH}: Windows' line ends, bash cannot run it")
    for name, data in held.items():
        if name not in (EXE, DLL):
            lines = data.decode("utf-8", "replace").splitlines()
            personal(name, lines)
            if name in OURS:
                mail(name, lines)
            continue
        texts = list(strings(data))
        low = "\n".join(texts).lower()
        for word in TEST_ONLY:
            if word in low:
                finding(f"{name}: {word!r} is in it: this is not a release build")
        if version.encode("utf-16-le") not in data:
            finding(f"{name}: version {version} is not in its resources")
        personal(name, texts)
        mail(name, strings(without_code(data)))

    with open(os.path.join(ROOT, "third_party", "dearxan", "THIRD-PARTY.txt"), encoding="utf-8") as f:
        shared = f.read()
    listed = held["dearxan-THIRD-PARTY.txt"].decode("utf-8").replace("\r\n", "\n")
    mark = "How the list was made"
    if mark not in shared or shared[shared.find(mark):] != listed[listed.find(mark):]:
        finding("dearxan-THIRD-PARTY.txt: its list is not third_party/dearxan/THIRD-PARTY.txt's")
    if "Dark Souls" in listed:
        finding("dearxan-THIRD-PARTY.txt speaks of another edition")

    ini = held[INI].decode("utf-8-sig")
    readme = held["README.md"].decode("utf-8")
    if f"v{version} " not in ini.splitlines()[0]:
        finding(f"the INI's first line does not say v{version}")
    if re.search(r"^\s*\[Diagnostics\]", ini, re.M | re.I):
        finding("the INI has a [Diagnostics] section")
    keys = re.findall(r"^([A-Za-z]\w*)[ \t]*=[ \t]*(.*?)[ \t\r]*(?:[#;].*)?$", ini, re.M)
    rows = [r for r in readme.splitlines() if r.startswith("| `")]
    for key, value in keys:
        if key.startswith("Test"):
            finding(f"the INI has the test key {key}")
        row = next((r for r in rows if f"`{key}`" in r.split("|")[1]), None)
        if not row:
            finding(f"README.md: the INI's {key} is not in a table")
            continue
        names = re.findall(r"`(\w+)`", row.split("|")[1])
        defaults = [d.strip().strip("`") for d in row.split("|")[2].split(",")]
        default = defaults[names.index(key)] if len(defaults) == len(names) else defaults[0]
        if default != (value or "empty"):
            finding(f"README.md: {key}'s default is given as {default!r}, the INI has {value!r}")
    for name in OURS:
        text = held[name].decode("utf-8-sig")
        text = text.replace("Seam" + "less Co-op", "")  # (the other mod's name, where its saves are meant)
        for bad in ("seam" + "less", "what's new", "what’s new", "Luke" + "Yui"):
            if bad.lower() in text.lower():
                finding(f"{name}: {bad!r} is in it")
        for c in sorted(set(text)):
            if ord(c) >= 0x2190 and not 0x3000 <= ord(c) < 0xD7B0:
                finding(f"{name}: the character U+{ord(c):04X} is in it")
    return len(held), len(keys)


def main():
    if len(sys.argv) != 3:
        print("usage: package_er.py <folder> <zip> | --check <zip>")
        return 1
    with open(os.path.join(ROOT, "src", "er", "er_version.h"), encoding="utf-8") as f:
        version = re.search(r'PTC_ER_VERSION "([0-9.]+)"', f.read()).group(1)
    folder, path = sys.argv[1:]
    if folder != "--check":
        make(folder, path)
    files, keys = check(path, version)
    for f in found:
        print("  " + f)
    print(f"package_er: version {version}, {files} files, {keys} INI keys, {len(found)} finding(s)")
    if found and folder != "--check":
        os.remove(path)
        print(f"{path} did not pass and was deleted.")
    return 1 if found else 0


sys.exit(main())
