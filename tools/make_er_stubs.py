# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
"""Writes the Elden Ring build's stubs: for a co-op module whose header is in src/er/coop but whose source is not
ported yet, src/er/coop/stubs/<name>.cpp with every namespace-scope function of the header doing nothing (returning
{}; install* functions return true and log once). build_er.bat compiles a stub only while the real file does not
exist (src/er/sources.txt), so porting a module is: add the real file, delete its stub.

usage: make_er_stubs.py [--force] [NAME ...]      (from the repository root)
  no NAME: every module listed in src/er/sources.txt that has a header, no source and no stub yet.
  NAME:    that module's stub, written again only with --force (a stub may have been edited by hand: steam's is).
Run it again for one module after its header changed:  make_er_stubs.py --force summons
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
COOP = os.path.join(ROOT, 'src', 'er', 'coop')
SRC = os.path.join(ROOT, 'src', 'er')

HEAD = '''// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// STUB (Elden Ring): %(header)s's functions, doing nothing, until %(real)s is ported. build_er.bat
// compiles this file only while %(real)s does not exist; the porting agent adds that file and deletes
// this one. Generated from the header (tools/make_er_stubs.py); install functions report success and log once.
#include "../%(header)s"

#include "log.h"

#include <atomic>

namespace {
void stub_note() {
    static std::atomic<int> said{0};
    if (said.exchange(1) == 0) LOG_INFO("[coop] %(name)s: not ported to Elden Ring yet (stub)");
}
}  // namespace
'''


def strip_comments(text):
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith('//', i):
            j = text.find('\n', i)
            i = n if j < 0 else j
        elif text.startswith('/*', i):
            j = text.find('*/', i + 2)
            i = n if j < 0 else j + 2
        elif c == '"' or c == "'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == '\\' else 1
            out.append(text[i:j + 1])
            i = j + 1
        else:
            out.append(c)
            i += 1
    text = ''.join(out)
    # Preprocessor lines (with continuations) are dropped.
    text = re.sub(r'(?m)^[ \t]*#(?:[^\n\\]|\\\n|\\.)*', '', text)
    return text


def split_top(s, sep=','):
    """Splits at SEP outside (), <>, {} and []."""
    parts, depth, cur = [], 0, []
    for ch in s:
        if ch in '(<{[':
            depth += 1
        elif ch in ')>}]':
            depth -= 1
        if ch == sep and depth == 0:
            parts.append(''.join(cur))
            cur = []
        else:
            cur.append(ch)
    parts.append(''.join(cur))
    return parts


def drop_default(param):
    depth = 0
    for i, ch in enumerate(param):
        if ch in '(<{[':
            depth += 1
        elif ch in ')>}]':
            depth -= 1
        elif ch == '=' and depth == 0:
            return param[:i].strip()
    return param.strip()


def function_of(stmt):
    """(return type, name, parameters without defaults) of a function declaration, or None."""
    s = ' '.join(stmt.split())
    if not s or s.startswith(('using ', 'typedef ', 'template', 'friend ', 'static_assert', 'enum ', 'struct ',
                              'class ', 'union ', 'namespace ')):
        return None
    angle = 0
    open_at = -1
    for i, ch in enumerate(s):
        if ch == '<':
            angle += 1
        elif ch == '>':
            angle -= 1
        elif ch == '(' and angle == 0:
            open_at = i
            break
        elif ch == '=' and angle == 0:
            return None  # a variable with an initialiser
    if open_at < 0:
        return None
    depth = 0
    close_at = -1
    for i in range(open_at, len(s)):
        if s[i] == '(':
            depth += 1
        elif s[i] == ')':
            depth -= 1
            if depth == 0:
                close_at = i
                break
    if close_at < 0:
        return None
    before = s[:open_at].rstrip()
    m = re.search(r'([A-Za-z_]\w*)$', before)
    if not m:
        return None  # a function pointer variable: void (*name)(...)
    name = m.group(1)
    ret = before[:m.start()].strip()
    if not ret or ret.endswith('::'):
        return None
    for word in ('inline', 'static', 'extern', 'constexpr'):
        ret = re.sub(r'\b%s\b' % word, '', ret).strip()
    params = s[open_at + 1:close_at].strip()
    plist = [] if params in ('', 'void') else [drop_default(p) for p in split_top(params)]
    return ret, name, ', '.join(plist)


def parse(header_text):
    """[(namespace, [(ret, name, params)])] in the header's order, and the extern variables."""
    text = strip_comments(header_text)
    stack = []      # 'ns:<name>' | 'type' | 'body'
    groups = []     # (namespace, functions)
    stmt = []
    i, n = 0, len(text)

    def scope():
        return '::'.join(s[3:] for s in stack if s.startswith('ns:'))

    def at_namespace_scope():
        return all(s.startswith('ns:') for s in stack)

    while i < n:
        ch = text[i]
        if ch == '{':
            head = ' '.join(''.join(stmt).split())
            m = re.match(r'^(?:inline\s+)?namespace\s*([\w:]*)$', head)
            if m and at_namespace_scope():
                stack.append('ns:' + m.group(1))
            elif re.match(r'^(?:typedef\s+)?(?:struct|class|union|enum)\b', head) and '(' not in head:
                stack.append('type')
            else:
                stack.append('body')
            stmt = []
        elif ch == '}':
            if stack:
                stack.pop()
            stmt = []
        elif ch == ';':
            if at_namespace_scope():
                f = function_of(''.join(stmt))
                if f:
                    ns = scope()
                    if not groups or groups[-1][0] != ns:
                        groups.append((ns, []))
                    groups[-1][1].append(f)
            stmt = []
        else:
            stmt.append(ch)
        i += 1
    return groups


NULL_DOC = re.compile(r'\bnull(?:ptr)?\b', re.I)


def doc_of(header_text, name):
    """The // comment block right above the first declaration of `name` (with its line's own trailing comment)."""
    lines = header_text.split('\n')
    for i, line in enumerate(lines):
        code = line.split('//', 1)[0]
        if re.search(r'\b%s\s*\(' % re.escape(name), code):
            doc = [line.split('//', 1)[1]] if '//' in line else []
            j = i - 1
            while j >= 0 and lines[j].strip().startswith('//'):
                doc.append(lines[j].strip()[2:])
                j -= 1
            return ' '.join(reversed(doc))
    return ''


# A function whose stub must answer something else than nothing: module::name -> the body.
ANSWERS = {
    'players::max_players': '{ return kGamePlayers; }',
}


def body(ret, name, doc=''):
    note = 'stub_note(); ' if name.startswith('install') else ''
    r = ' '.join(ret.split())
    if r == 'void':
        return '{ %s}' % note if note else '{}'
    if name.startswith('install') and r == 'bool':
        return '{ %sreturn true; }' % note
    if r.endswith('&'):
        base = re.sub(r'^const\s+', '', r[:-1].strip())
        return '{ %sstatic %s none{}; return none; }' % (note, base)
    # A text: empty, so a caller that prints it needs no test; null where the header says the function may answer
    # null ("..., or null"): such callers test for it, and an empty text would count as an answer (knell::text,
    # vanillamp::item_note: every item use refused, every dialog text blank, 12-20).
    if r in ('const char*', 'const char *'):
        return '{ %sreturn %s; }' % (note, 'nullptr' if NULL_DOC.search(doc) else '""')
    if r in ('const wchar_t*', 'const wchar_t *'):
        return '{ %sreturn %s; }' % (note, 'nullptr' if NULL_DOC.search(doc) else 'L""')
    return '{ %sreturn {}; }' % note


# What another file declares itself instead of taking it from the module's header.
EXTRA = {
}


def make(name, header, real, out_path):
    raw = open(os.path.join(os.path.dirname(out_path), '..', header), encoding='utf-8').read()
    groups = parse(raw)
    lines = [HEAD % {'header': header, 'real': real, 'name': name}]
    count = 0
    for ns, funcs in groups:
        lines.append('')
        if ns:
            lines.append('namespace %s {' % ns)
            lines.append('')
        seen = set()
        for ret, fname, params in funcs:
            key = (fname, params)
            if key in seen:
                continue
            seen.add(key)
            answer = ANSWERS.get('%s::%s' % (name, fname)) or body(ret, fname, doc_of(raw, fname))
            lines.append('%s %s(%s) %s' % (ret, fname, params, answer))
            count += 1
        if ns:
            lines.append('}  // namespace %s' % ns)
    if name in EXTRA:
        lines.append('')
        lines.append(EXTRA[name])
    with open(out_path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    return count


def listed():
    """(name, real path, header, stub path) of the modules in src/er/sources.txt."""
    out = []
    for line in open(os.path.join(SRC, 'sources.txt'), encoding='utf-8'):
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        rel = line.replace('\\', '/')
        if not rel.startswith('src/er/'):
            continue
        folder, base = os.path.split(os.path.join(ROOT, rel))
        name = os.path.splitext(base)[0]
        out.append((name, os.path.join(ROOT, rel), name + '.h', os.path.join(folder, 'stubs', base), rel))
    return out


def main():
    args = [a for a in sys.argv[1:] if a != '--force']
    force = '--force' in sys.argv[1:]
    for name, real, header, stub, rel in listed():
        if args and name not in args:
            continue
        if os.path.exists(real):
            continue
        if not os.path.exists(os.path.join(os.path.dirname(real), header)):
            print('%s: no header %s (write its stub by hand)' % (name, header))
            continue
        if os.path.exists(stub) and not force:
            continue
        os.makedirs(os.path.dirname(stub), exist_ok=True)
        n = make(name, header, rel, stub)
        print('%s: %d functions -> %s' % (name, n, os.path.relpath(stub, ROOT)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
