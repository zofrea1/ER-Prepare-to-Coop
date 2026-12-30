# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
"""Elden Ring: the keys the mod reads against the keys of the INI it ships.

    python tools/ini_keys_er.py                 the check (build_er.bat; tests/build_er_items_test.bat); exit code 1 when it fails
    python tools/ini_keys_er.py --readme        README.md too: its settings tables name every key of the INI, with its default
    python tools/ini_keys_er.py --list          every key and where it is read

A key is read where the code compares it: key == "maxplayers" (config.cpp, settings.cpp, framerate.cpp). It is written where
tools/make_ini_er.ps1 has it at the beginning of a line. A row of the settings page writes its key into the INI, so each of
those is read as well. What is read and not written, or written another way, is in LEFT_OUT with the reason; test keys
(Test...) never stand in the INI.
"""
import glob
import io
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MAKER = 'tools/make_ini_er.ps1'

# Read, and not in the shipped INI.
LEFT_OUT = {
    'CoopPassword': "Password's name in the first versions of the Dark Souls edition; still taken",
    'LastPassword': 'written by the settings page, when "Who can join" puts the password by',
    'FreePlayRealm': "a test key (diagnostics builds): a free play of the test's own",
    'FrameFixes': 'hidden, on: a way out should one of the mends for frame rates other than 60 make trouble (framefix.h)',
    'JollyCooperation': 'hidden, on, as in the Dark Souls editions: something to be found out (the gestures are the hint)',
    'SteamAppId': 'a test key (diagnostics builds)',
    'SocketGuard': 'a test key (diagnostics builds)',
    'DumpImage': 'a test key (diagnostics builds)',
}
# In the INI of a diagnostics build alone.
DIAGNOSTICS = {'RemoteControl'}
# Rows of the settings page with no key of their own: the page's name for Password, FriendsOnly and FreePlay together.
PAGE_ONLY = {'WhoCanJoin'}


def text(path):
    with io.open(os.path.join(ROOT, path), encoding='utf-8') as f:
        return f.read()


def code(path):
    """The file without its comments (a key in a comment is not read)."""
    s = re.sub(r'/\*.*?\*/', '', text(path), flags=re.S)
    return re.sub(r'(?m)(^|[^:"])//.*$', r'\1', s)


def files():
    found = [p for pattern in ('src/er/*.cpp', 'src/er/coop/*.cpp', 'fps-unlock-er/src/er/*.cpp') for p in glob.glob(os.path.join(ROOT, pattern))]
    return sorted(os.path.relpath(p, ROOT).replace(os.sep, '/') for p in found)


def keys_read():
    """{lower-case key: file}: only where a key of the INI is compared, inside a call of settings_read_keys."""
    read = {'preparetocoop': 'src/er/config.cpp'}  # (settings_read_switch: the one key with a reading of its own)
    for path in files():
        s = code(path)
        at = 0
        while True:
            at = s.find('settings_read_keys(', at)
            if at < 0:
                break
            depth, i = 0, s.index('(', at)
            while True:
                depth += {'(': 1, ')': -1}.get(s[i], 0)
                i += 1
                if not depth:
                    break
            for key in re.findall(r'\bkey == "(\w+)"', s[at:i]):
                read[key] = path
            at = i
    return read


def keys_of_page():
    """{key: file}: the rows of the settings page that have one, and what the page sets besides."""
    out = {}
    for path in files():
        s = code(path)
        for key in re.findall(r'\{\s*"([A-Z]\w+)",\s*L"', s) + re.findall(r'settingspage_set\("(\w+)"', s):
            out[key] = path
    return out


def keys_written():
    """({key: default} of a release's INI, {key: default} of what a diagnostics build has more)."""
    s = text(MAKER)
    split = s.index("if ($Kind -ne 'release')")
    parts = []
    for part in (s[:split], s[split:]):
        inside = ''.join(re.findall(r'@"\n(.*?)\n"@', part, flags=re.S))
        found = re.findall(r'(?m)^([A-Za-z]\w*) *=[ \t]*(.*)$', inside)
        names = [k for k, _ in found]
        for k in set(names):
            if names.count(k) > 1:
                sys.exit('%s: %s stands there %d times' % (MAKER, k, names.count(k)))
        parts.append(dict(found))
    return parts[0], parts[1]


def compare(read, page, release, diagnostics):
    """The sentences on what is wrong; none: the lists are equal."""
    wrong = []
    say = wrong.append
    written = {**release, **diagnostics}
    lower = {k.lower(): k for k in written}
    left = {k.lower(): k for k in LEFT_OUT}
    for key in sorted(read):
        test = key.startswith('test')
        if test and key in lower:
            say('%s is a test key and stands in the INI' % lower[key])
        elif key in left and key in lower:
            say('%s stands in the INI, and in LEFT_OUT of tools/ini_keys_er.py' % lower[key])
        elif not test and key not in left and key not in lower:
            say('%s reads "%s", and the INI does not have it: write it into %s with its text, or name it in LEFT_OUT of '
                'tools/ini_keys_er.py with the reason' % (read[key], key, MAKER))
    for key in sorted(written):
        if key.lower() not in read:
            say('the INI has %s, and nothing reads it' % key)
    for key in sorted(LEFT_OUT):
        if key.lower() not in read:
            say('LEFT_OUT of tools/ini_keys_er.py names %s, and nothing reads it' % key)
    for key in sorted(page):
        if key not in PAGE_ONLY and key.lower() not in read:
            say('the settings page has %s (%s), and nothing reads it from the INI' % (key, page[key]))
        elif key not in PAGE_ONLY and key not in written and key not in LEFT_OUT:
            say('the settings page writes %s (%s), and the INI has no such key (or spells it another way)' % (key, page[key]))
    for key in sorted(DIAGNOSTICS & set(release)):
        say('%s stands in the INI of a release' % key)
    if set(diagnostics) != DIAGNOSTICS:
        say('the diagnostics part of the INI has %s, not %s' % (sorted(diagnostics), sorted(DIAGNOSTICS)))
    return wrong


def readme(release):
    """README.md's tables: | `Key` | `default` | text |, or several keys with several defaults in one row."""
    wrong, told = [], {}
    for names, values in re.findall(r'(?m)^\| ((?:`\w+`(?:, )?)+) \| ([^|]*) \|', text('README.md')):
        names = re.findall(r'`(\w+)`', names)
        values = [v.strip().strip('`') for v in values.split(',')]
        if len(values) == 1:
            values *= len(names)
        if len(values) != len(names):
            wrong.append('README.md: %d keys and %d defaults in the row of %s' % (len(names), len(values), names[0]))
            continue
        told.update(zip(names, values))
    for key, value in release.items():
        if key not in told:
            wrong.append('README.md does not tell of %s' % key)
        elif told[key] != (value or 'empty'):
            wrong.append('README.md: %s is %s there and %s in the INI' % (key, told[key], value or 'empty'))
    for key in told:
        if key not in release:
            wrong.append('README.md tells of %s, and the INI does not have it' % key)
    return wrong


def main():
    read, page = keys_read(), keys_of_page()
    release, diagnostics = keys_written()
    if '--list' in sys.argv:
        for key in sorted(read):
            name = {k.lower(): k for k in {**release, **diagnostics, **LEFT_OUT}}.get(key, key)
            print('%-22s %-24s %s' % (name, read[key], LEFT_OUT.get(name) or ('INI' if name != key else 'test key')))
        return 0
    if len(read) < 30 or len(release) < 20 or len(page) < 8:
        sys.exit('INI keys: only %d read, %d written, %d on the page were found: the code is written another way than this '
                 'script reads it' % (len(read), len(release), len(page)))
    wrong = compare(read, page, release, diagnostics) + (readme(release) if '--readme' in sys.argv else [])
    for line in wrong:
        print('INI keys: ' + line)
    if not wrong:
        print('INI keys: the %d keys of the INI are read, and what is read stands in it (%d left out on purpose, %d test keys)'
              % (len(release), len(LEFT_OUT), sum(k.startswith('test') for k in read)))
    return 1 if wrong else 0


if __name__ == '__main__':
    sys.exit(main())
