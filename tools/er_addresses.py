# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
"""The Elden Ring build's address table (src/er/addresses.txt): adds lines, checks them, generates the C++ tables, and
finds every address again in a new eldenring.exe after a game update.

  er_addresses.py add NAME RVA "meaning" [--code N] [--ds3 RVA] [--rule RULE]
                       a new line at the end of src/er/addresses.txt; the rule is made and tested by the tool.
                       --code N: a site for a hook or patch, with N expected bytes (made up to whole instructions)
  er_addresses.py check [NAME ..]     every line (or these): its rule finds its RVA in the reference exe, once
  er_addresses.py gen                 checks, then writes src/er/versions/<version>.txt and src/er/addresses.inc
  er_addresses.py fresh               whether those files are as new as addresses.txt (build_er.bat asks; reads no exe)
  er_addresses.py find EXE [EXE-DEC]  the same lines in another exe: what was found, what was not, what moved oddly
  er_addresses.py find EXE [EXE-DEC] --write VERSION     ... and its table, so that the DLL supports that version too
  er_addresses.py sig RVA             a signature for this code address
  er_addresses.py names               the names, RVAs and meanings

A line:   kName | 0xRVA | code | rule | meaning (DS3 0x...)
  code    0: only the address. N: the N bytes there are what a hook or patch expects (N >= 5, whole instructions; the
          tool takes them from the exe, nobody types them).
  rule    how the address is found in another exe:
          sig: 48 8B ?? 05 [+N] [->K[/T]]   the one place in the code that matches; plus N; or, with ->K, the target of
                                            the 32-bit displacement at match+K (T bytes of immediate behind it)
          at: kOther+N [->K[/T]]            from another line's address, in the same way
          vt: .?AVClass@CS@@ [#SLOT]        the class's vtable, or the function in its slot
          single: CS::CSNetMan              the pointer to a FromSoftware singleton, by its class's name

Two exes: the game's own file, and the same with Arxan's encrypted code decrypted (EXE-DEC), which is what the rules are
matched against. Bytes that differ between the two are marked "enc" in the table: before dearxan has run, the DLL cannot
check them. The reference exes: the environment's ER_EXE and ER_EXE_DEC, or _reference/er-exe/eldenring.exe and
_reference/er-dump/eldenring-decrypted.exe beside a folder above this repository.
"""
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TABLE = os.path.join(ROOT, 'src', 'er', 'addresses.txt')
FPS = os.path.join(ROOT, 'fps-unlock-er', 'src', 'er', 'addresses.txt')  # the FPS Unlock's own, read before ours
VERSIONS = os.path.join(ROOT, 'src', 'er', 'versions')
INC = os.path.join(ROOT, 'src', 'er', 'addresses.inc')
BASE = 0x140000000


class Fail(Exception):
    pass


# ---------------------------------------------------------------- the exe
class Exe(object):
    def __init__(self, path):
        with open(path, 'rb') as f:
            raw = f.read()
        self.path = path
        pe = struct.unpack_from('<I', raw, 0x3C)[0]
        count, self.stamp = struct.unpack_from('<HI', raw, pe + 6)
        opt = pe + 24
        self.size = struct.unpack_from('<I', raw, opt + 56)[0]
        head = struct.unpack_from('<I', raw, opt + 60)[0]
        at = opt + struct.unpack_from('<H', raw, pe + 20)[0]
        img = bytearray(self.size)
        img[:head] = raw[:head]
        self.code, self.data = [], []  # (start, end)
        for _ in range(count):
            vsize, rva, rsize, rptr = struct.unpack_from('<IIII', raw, at + 8)
            flags = struct.unpack_from('<I', raw, at + 36)[0]
            n = min(rsize, vsize) if vsize else rsize
            img[rva:rva + n] = raw[rptr:rptr + n]
            (self.code if flags & 0x20000000 else self.data).append((rva, rva + n))
            at += 40
        self.img = bytes(img)
        self._refs = None
        self._objects = None
        self._ends = None

    def i32(self, a):
        return struct.unpack_from('<i', self.img, a)[0]

    def u32(self, a):
        return struct.unpack_from('<I', self.img, a)[0]

    def u64(self, a):
        return struct.unpack_from('<Q', self.img, a)[0]

    def function_end(self, a):
        """The end of the function around `a`, from the exe's own table (.pdata); 0: not in one."""
        import bisect
        if self._ends is None:
            pe = self.u32(0x3C)
            rva, size = struct.unpack_from('<II', self.img, pe + 24 + 112 + 8 * 3)
            rows = sorted(struct.unpack_from('<II', self.img, o) for o in range(rva, rva + size, 12))
            self._ends = ([r[0] for r in rows], [r[1] for r in rows])
        k = bisect.bisect_right(self._ends[0], a) - 1
        return self._ends[1][k] if k >= 0 and self._ends[0][k] and a < self._ends[1][k] else 0

    def in_code(self, a):
        return any(lo <= a < hi for lo, hi in self.code)

    def find_all(self, regex, limit=0, ranges=None):
        out = []
        rx = re.compile(regex, re.S)
        for lo, hi in ranges or self.code:
            at = lo
            while True:
                m = rx.search(self.img, at, hi)
                if not m:
                    break
                out.append(m.start())
                if limit and len(out) >= limit:
                    return out
                at = m.start() + 1
        return out

    def refs(self, target):
        """Places in the code whose 32 bits, as a displacement ending there, reach `target` (raw: not all are code)."""
        import numpy as np
        if self._refs is None:
            ts, ps = [], []
            buf = np.frombuffer(self.img, dtype=np.uint8)
            for lo, hi in self.code:
                x = buf[lo:hi].astype(np.uint32)
                d = (x[:-3] | (x[1:-2] << 8) | (x[2:-1] << 16) | (x[3:] << 24)).astype(np.int32).astype(np.int64)
                pos = np.arange(lo, lo + len(d), dtype=np.int64)
                t = pos + 4 + d
                ok = (t >= 0x1000) & (t < self.size)
                ts.append(t[ok])
                ps.append(pos[ok])
            t, p = np.concatenate(ts), np.concatenate(ps)
            order = np.argsort(t, kind='stable')
            self._refs = (t[order], p[order])
        t, p = self._refs
        lo, hi = np.searchsorted(t, target, 'left'), np.searchsorted(t, target, 'right')
        return [int(x) for x in p[lo:hi]]

    # ------------------------------------------------ classes
    def vtable(self, name):
        want = name.encode('latin1') + b'\0'
        found = []
        for lo, hi in self.data:
            at = self.img.find(want, lo, hi)
            while at >= 0:
                desc = at - 0x10
                # The complete object locators that name this type, offset 0; the vtable follows a pointer to one.
                needle = struct.pack('<I', desc)
                for l2, h2 in self.data:
                    p = self.img.find(needle, l2, h2)
                    while p >= 0:
                        col = p - 12
                        if p % 4 == 0 and self.u32(col) == 1 and self.u32(col + 4) == 0 and self.u32(col + 20) == col:
                            ptr = struct.pack('<Q', BASE + col)
                            for l3, h3 in self.data:
                                v = self.img.find(ptr, l3, h3)
                                while v >= 0:
                                    found.append(v + 8)
                                    v = self.img.find(ptr, v + 1, h3)
                        p = self.img.find(needle, p + 1, h2)
                at = self.img.find(want, at + 1, hi)
        if len(set(found)) != 1:
            raise Fail('%d vtables of %s' % (len(set(found)), name))
        return found[0]

    def singletons(self):
        """{class name: the singleton pointer's RVA}. The null check before each use of an FD4Singleton names its class
        object (mov reg,[pointer] ; test reg,reg ; jne ; lea rcx,[object] ; call), and the object is what the one-line
        virtual `lea rax,[object] ; ret` of its DLRuntimeClassImpl returns, whose RTTI name holds the class."""
        if self._objects is not None:
            return self._objects
        getter = {}
        for a in self.find_all(rb'\x48\x8d\x05....\xc3'):
            getter[a] = a + 7 + self.i32(a + 3)
        names = {}
        rx = re.compile(rb'\.\?AV\?\$DLRuntimeClassImpl@V\?\$FD4Singleton@V(\w+)@(\w+)@@[^\0]*\0')
        for lo, hi in self.data:
            for m in rx.finditer(self.img, lo, hi):
                try:
                    v = self.vtable(m.group(0)[:-1].decode('latin1'))
                except Fail:
                    continue
                for k in range(12):
                    f = self.u64(v + 8 * k) - BASE
                    if f in getter:
                        names[getter[f]] = '%s::%s' % (m.group(2).decode(), m.group(1).decode())
        out = {}
        use = rb'[\x48\x4c]\x8b[\x05\x0d\x15\x1d\x25\x2d\x35\x3d]....[\x48\x4d]\x85.\x75.\x48\x8d\x0d....\xe8'
        for a in self.find_all(use):
            obj = a + 19 + self.i32(a + 15)
            if obj in names:
                got = out.setdefault(names[obj], {})
                at = a + 7 + self.i32(a + 3)
                got[at] = got.get(at, 0) + 1
        # The pointer nearly every use names; a class with two of them has no answer.
        self._objects = {}
        for name, got in out.items():
            best = max(got, key=got.get)
            if got[best] >= 20 * (sum(got.values()) - got[best]):
                self._objects[name] = best
        return self._objects


def reference():
    exe, dec = os.environ.get('ER_EXE'), os.environ.get('ER_EXE_DEC')
    if not exe:
        at = ROOT
        while True:
            up = os.path.dirname(at)
            if up == at:
                raise SystemExit('no reference exe: set ER_EXE and ER_EXE_DEC (see the top of this file)')
            at = up
            if os.path.exists(os.path.join(at, '_reference', 'er-exe', 'eldenring.exe')):
                exe = os.path.join(at, '_reference', 'er-exe', 'eldenring.exe')
                dec = dec or os.path.join(at, '_reference', 'er-dump', 'eldenring-decrypted.exe')
                break
    if not dec or not os.path.exists(dec):
        raise SystemExit('no decrypted reference exe (ER_EXE_DEC)')
    return Exe(exe), Exe(dec)


# ---------------------------------------------------------------- rules
def to_regex(pattern):
    out = b''
    for p in pattern:
        out += b'.' if p is None else re.escape(bytes([p]))
    return out


def parse_pattern(text):
    out = []
    for word in text.split():
        if word in ('?', '??'):
            out.append(None)
        elif re.fullmatch('[0-9A-Fa-f]{2}', word):
            out.append(int(word, 16))
        else:
            raise Fail('not a byte: %s' % word)
    if len([p for p in out if p is not None]) < 5:
        raise Fail('a signature needs five known bytes')
    return out


TAIL = re.compile(r'(?:\s*\+\s*(0x[0-9A-Fa-f]+|\d+))?(?:\s*->\s*(0x[0-9A-Fa-f]+|\d+)(?:/(\d+))?)?\s*$')


def finish(exe, at, tail):
    m = TAIL.match(tail)
    if not m:
        raise Fail('cannot read "%s"' % tail)
    if m.group(1):
        at += int(m.group(1), 0)
    if m.group(2):
        k = at + int(m.group(2), 0)
        at = k + 4 + int(m.group(3) or 0) + exe.i32(k)
    return at


def resolve(exe, rule, known):
    """The RVA the rule gives in `exe`; `known`: {name: rva} of the lines above."""
    kind, _, rest = rule.partition(':')
    kind, rest = kind.strip(), rest.strip()
    if kind == 'sig':
        m = re.match(r'^([0-9A-Fa-f? ]+?)(\s*(?:\+|->).*)?$', rest)
        if not m:
            raise Fail('cannot read the signature')
        hits = exe.find_all(to_regex(parse_pattern(m.group(1))), limit=3)
        if len(hits) != 1:
            raise Fail('the signature matches %s places' % ('no' if not hits else '%d or more' % len(hits)))
        return finish(exe, hits[0], m.group(2) or '')
    if kind == 'at':
        m = re.match(r'^(\w+)(.*)$', rest)
        if not m or m.group(1) not in known:
            raise Fail('no such line above: %s' % rest)
        if known[m.group(1)] is None:
            raise Fail('%s was not found' % m.group(1))
        return finish(exe, known[m.group(1)], m.group(2))
    if kind == 'vt':
        name, _, slot = rest.partition('#')
        v = exe.vtable(name.strip())
        return exe.u64(v + 8 * int(slot, 0)) - BASE if slot.strip() else v
    if kind == 'single':
        got = exe.singletons().get(rest)
        if not got:
            raise Fail('no singleton (or more than one) of the class %s' % rest)
        return got
    raise Fail('unknown rule "%s"' % kind)


# ---------------------------------------------------------------- the table
class Line(object):
    __slots__ = ('name', 'rva', 'code', 'rule', 'text', 'no')


def read_table():
    out, seen = [], {}
    rows = [(no, raw) for table in (FPS, TABLE) for no, raw in enumerate(open(table, encoding='utf-8'), 1)]
    for no, raw in rows:
        s = raw.strip()
        if not s or s.startswith('#'):
            continue
        parts = [p.strip() for p in s.split('|', 4)]
        if len(parts) != 5:
            raise SystemExit('addresses.txt:%d: five fields are needed (name | rva | code | rule | meaning)' % no)
        ln = Line()
        ln.name, ln.no, ln.rule, ln.text = parts[0], no, parts[3], parts[4]
        if not re.fullmatch(r'k[A-Z]\w*', ln.name):
            raise SystemExit('addresses.txt:%d: a name looks like kFoo: %s' % (no, ln.name))
        if ln.name in seen:
            raise SystemExit('addresses.txt:%d: %s is on line %d already' % (no, ln.name, seen[ln.name]))
        seen[ln.name] = no
        try:
            ln.rva, ln.code = int(parts[1], 16), int(parts[2])
        except ValueError:
            raise SystemExit('addresses.txt:%d: the RVA or the byte count is no number' % no)
        out.append(ln)
    return out


def round_up(exe, rva, n):
    """`n` bytes from `rva` on, made up to whole instructions."""
    import capstone
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    done = 0
    for ins in md.disasm(exe.img[rva:rva + n + 16], rva):
        if done >= n:
            break
        done += ins.size
    return done


def whole_instructions(exe, rva, n):
    return round_up(exe, rva, n) == n


def check(lines, dec, only=()):
    bad, known = 0, {}
    for ln in lines:
        known[ln.name] = ln.rva
        if only and ln.name not in only:
            continue
        try:
            got = resolve(dec, ln.rule, known)
            if got != ln.rva:
                raise Fail('the rule gives 0x%X' % got)
            if ln.code and (ln.code < 5 or not dec.in_code(ln.rva)):
                raise Fail('expected bytes: five or more, of code')
            if ln.code and not whole_instructions(dec, ln.rva, ln.code):
                raise Fail('%d bytes are not whole instructions' % ln.code)
        except Fail as e:
            bad += 1
            print('addresses.txt:%d: %s 0x%X: %s' % (ln.no, ln.name, ln.rva, e))
    return bad


def write_version(version, exe, dec, rows):
    os.makedirs(VERSIONS, exist_ok=True)
    path = os.path.join(VERSIONS, version + '.txt')
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('# Written by tools/er_addresses.py from src/er/addresses.txt and eldenring.exe %s: do not edit.\n' % version)
        f.write('exe %s %08X %X\n' % (version, exe.stamp, exe.size))
        for name, rva, n in rows:
            code = dec.img[rva:rva + n]
            enc = ' enc' if n and exe.img[rva:rva + n] != code else ''
            f.write(('%s %X%s %s' % (name, rva, enc, code.hex().upper())).rstrip() + '\n')
    return path


def write_inc(names, only_compare=False):
    tables = []
    for f in sorted(os.listdir(VERSIONS)):
        if not f.endswith('.txt'):
            continue
        rows, head = {}, None
        for s in open(os.path.join(VERSIONS, f), encoding='utf-8'):
            w = s.split()
            if not w or w[0] == '#':
                continue
            if w[0] == 'exe':
                head = w[1:]
                continue
            enc = len(w) > 2 and w[2] == 'enc'
            code = w[3 if enc else 2] if len(w) > (3 if enc else 2) else ''
            rows[w[0]] = (int(w[1], 16), enc, code)
        missing = [n for n in names if n not in rows]
        if missing:
            print('%s: no %s: this version stays out of the DLL (find EXE --write %s)' % (f, ', '.join(missing[:6]), head[0]))
            continue
        tables.append((head, rows))
    out = ['// Generated by tools/er_addresses.py gen from src/er/addresses.txt: do not edit.',
           '// clang-format off',
           '#define ER_ADDRESSES(X) \\']
    out += ['    X(%s) \\' % n for n in names]
    out += ['', '#ifdef ER_ADDRESS_TABLES']
    for i, (head, rows) in enumerate(tables):
        blob = ''.join(rows[n][2] for n in names)
        out.append('static const uint8_t kCode%d[] = {' % i)
        data = bytes.fromhex(blob) or b'\0'
        for k in range(0, len(data), 24):
            out.append('    ' + ','.join('0x%02X' % b for b in data[k:k + 24]) + ',')
        out += ['};', 'static const Entry kEntries%d[] = {' % i]
        for n in names:
            rva, enc, code = rows[n]
            out.append('    {0x%X, %d, %s},  // %s' % (rva, len(code) // 2, 'true' if enc else 'false', n))
        out.append('};')
    out.append('static const Table kTables[] = {')
    for i, (head, rows) in enumerate(tables):
        out.append('    {"%s", 0x%s, 0x%s, kEntries%d, kCode%d},' % (head[0], head[1], head[2], i, i))
    out += ['};', '#endif']
    text = '\n'.join(out) + '\n'
    if only_compare:
        return open(INC, encoding='utf-8').read().replace('\r\n', '\n') == text
    with open(INC, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)
    return len(tables)


# ---------------------------------------------------------------- making a rule
def masked(dec, rva, want):
    """The bytes from `rva` on with what a rebuild changes left out: displacements to other code and data."""
    import capstone
    from capstone import x86
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    md.detail = True
    pat = []
    for ins in md.disasm(dec.img[rva:rva + want + 32], rva):
        b = [x for x in ins.bytes]
        far = False
        for op in ins.operands:
            if op.type == x86.X86_OP_MEM and (op.mem.base == x86.X86_REG_RIP or abs(op.mem.disp) >= 0x10000):
                far = True
            if op.type == x86.X86_OP_IMM and ins.group(x86.X86_GRP_BRANCH_RELATIVE) and ins.imm_size == 4:
                for k in range(ins.imm_offset, ins.imm_offset + 4):
                    b[k] = None
        if far and ins.disp_size == 4:
            for k in range(ins.disp_offset, ins.disp_offset + 4):
                b[k] = None
        pat += b
        if len(pat) >= want:
            break
    return pat


def unique_sig(dec, rva, most=120):
    """The shortest pattern of at least 12 bytes from `rva` on that is found once; None when `most` are not enough, or
    the function ends before it is (what lies behind a function is another one, or Arxan's filling: it changes)."""
    pat = masked(dec, rva, most)[:most]
    end = dec.function_end(rva)
    if end:
        pat = pat[:end - rva]
    elif 0xC3 in pat:  # a small function without a line in .pdata: to its ret
        pat = pat[:pat.index(0xC3) + 1]
    n = 12
    if len(pat) < n:
        return None
    hits = dec.find_all(to_regex(pat[:n]), limit=20000)
    while len(hits) > 1 or len([p for p in pat[:n] if p is not None]) < 8:
        n += 1
        if n > len(pat):
            return None
        want = pat[n - 1]
        if want is not None:
            hits = [h for h in hits if dec.img[h + n - 1] == want]
    if hits != [rva]:
        return None
    n = min(len(pat), n + 2)  # a little more than just enough
    while pat[n - 1] is None:
        n -= 1
    return ' '.join('??' if p is None else '%02X' % p for p in pat[:n])


def instructions_before(dec, rva):
    """The starts of the instructions before `rva` in its function, the nearest first (at most 200 bytes back)."""
    import bisect
    import capstone
    if not dec.function_end(rva):
        return []
    begin = dec._ends[0][bisect.bisect_right(dec._ends[0], rva) - 1]
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    starts = [i.address for i in md.disasm(dec.img[begin:rva], begin)]
    return [a for a in reversed(starts) if rva - a <= 200]


def make_rule(dec, rva):
    if dec.in_code(rva):
        s = unique_sig(dec, rva)
        if s:
            return 'sig: ' + s
        # A place inside a function: from an instruction before it, with the place itself in the pattern.
        for start in instructions_before(dec, rva):
            s = unique_sig(dec, start, rva - start + 40)
            if s:
                missing = rva - start + 8 - len(s.split())
                if missing > 0:
                    pat = masked(dec, start, rva - start + 8)[:rva - start + 8]
                    s = ' '.join('??' if p is None else '%02X' % p for p in pat)
                return 'sig: %s +%d' % (s, rva - start)
    else:
        for name, got in dec.singletons().items():
            if got == rva:
                return 'single: ' + name
    # Through one of the instructions that reach it.
    import capstone
    import capstone.x86
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    md.detail = True
    for trail in (0, 1, 4):
        for p in dec.refs(rva - trail)[:400]:
            for back in (1, 2, 3, 4):
                ins = next(md.disasm(dec.img[p - back:p - back + 16], p - back), None)
                if not ins or ins.size != back + 4 + trail:
                    continue
                # A whole instruction that reaches it: rip-relative, or a call or jump (one byte before the 32 bits
                # only then: 0D xx xx xx xx is the rest of a mov, not an or).
                rip = ins.disp_offset == back and any(
                    o.type == capstone.x86.X86_OP_MEM and o.mem.base == capstone.x86.X86_REG_RIP for o in ins.operands)
                if not rip and not (ins.imm_offset == back and ins.group(capstone.x86.X86_GRP_BRANCH_RELATIVE)):
                    continue
                if rip and back == 2 and 0x40 <= dec.img[p - 3] <= 0x4F:
                    continue  # its REX prefix is one byte further back
                s = unique_sig(dec, p - back, 64)
                if s:
                    return 'sig: %s ->%d%s' % (s, back, '/%d' % trail if trail else '')
    raise Fail('no signature found: give one with --rule')


# ---------------------------------------------------------------- commands
def cmd_add(args):
    code, ds3, rule = 0, '', None
    rest = []
    it = iter(args)
    for a in it:
        if a == '--code':
            code = int(next(it))
        elif a == '--ds3':
            ds3 = next(it)
        elif a == '--rule':
            rule = next(it)
        else:
            rest.append(a)
    if len(rest) != 3:
        raise SystemExit('add NAME RVA "meaning" [--code N] [--ds3 RVA] [--rule RULE]')
    name, rva, text = rest[0], int(rest[1], 16), rest[2].replace('|', '/')
    lines = read_table()
    if any(l.name == name for l in lines):
        raise SystemExit('%s is in the table already' % name)
    same = [l.name for l in lines if l.rva == rva]
    if same:
        print('note: 0x%X is %s already' % (rva, ', '.join(same)))
    _, dec = reference()
    ln = Line()
    ln.name, ln.rva, ln.code, ln.no = name, rva, round_up(dec, rva, max(code, 5)) if code else 0, 0
    try:
        ln.rule = rule or make_rule(dec, rva)
    except Fail as e:
        raise SystemExit('%s: %s' % (name, e))
    ln.text = text + (' (DS3 %s)' % ds3 if ds3 else '')
    if check(lines + [ln], dec, only=(name,)):
        raise SystemExit('not added')
    with open(TABLE, 'a', encoding='utf-8', newline='\n') as f:
        f.write('%s | 0x%X | %d | %s | %s\n' % (ln.name, ln.rva, ln.code, ln.rule, ln.text))
    print('%s | 0x%X | %d | %s' % (ln.name, ln.rva, ln.code, ln.rule))


def cmd_gen():
    lines = read_table()
    exe, dec = reference()
    if check(lines, dec):
        raise SystemExit('nothing written')
    version = file_version(exe.path) or '%08X' % exe.stamp
    write_version(version, exe, dec, [(l.name, l.rva, l.code) for l in lines])
    n = write_inc([l.name for l in lines])
    print('%d addresses, %d version(s): src/er/addresses.inc' % (len(lines), n))


def cmd_fresh():
    """The generated files say what addresses.txt says. Reads no exe: for the build."""
    lines = read_table()
    rows = {}
    for f in os.listdir(VERSIONS):
        for s in open(os.path.join(VERSIONS, f), encoding='utf-8'):
            w = s.split()
            if len(w) > 1 and w[0][0] == 'k':
                rows.setdefault(w[0], set()).add((int(w[1], 16), len(w[-1]) // 2 if len(w) > 2 else 0))
    old = [l.name for l in lines if (l.rva, l.code) not in rows.get(l.name, ())]
    if old or not write_inc([l.name for l in lines], True):
        print('src/er/addresses.txt is newer than the tables made from it%s. Run: python tools/er_addresses.py gen'
              % (' (%s)' % ', '.join(old[:6]) if old else ''))
        return 1
    return 0


def file_version(path):
    data = open(path, 'rb').read()
    at = data.rfind(b'\xbd\x04\xef\xfe')  # VS_FIXEDFILEINFO
    if at < 0:
        return None
    ms, ls = struct.unpack_from('<II', data, at + 8)
    return '%d.%d.%d.%d' % (ms >> 16, ms & 0xFFFF, ls >> 16, ls & 0xFFFF)


def cmd_find(args):
    write = None
    if '--write' in args:
        k = args.index('--write')
        write = args[k + 1]
        del args[k:k + 2]
    exe = Exe(args[0])
    dec = Exe(args[1]) if len(args) > 1 else exe
    if dec is exe:
        print('note: no decrypted exe given: code that Arxan keeps encrypted on disk will not be found')
    print('%s: version %s, stamp %08X, size %X' % (exe.path, file_version(exe.path), exe.stamp, exe.size))
    lines = read_table()
    known, rows, lost = {}, [], 0
    for ln in lines:
        try:
            got = resolve(dec, ln.rule, known)
            known[ln.name] = got
            rows.append((ln.name, got, ln.code))
            note = ''
            if ln.code and not whole_instructions(dec, got, ln.code):
                note = '  THE CODE THERE CHANGED: %d bytes are not whole instructions any more' % ln.code
                lost += 1
            print('%-32s %8X -> %8X  (%+X)%s' % (ln.name, ln.rva, got, got - ln.rva, note))
        except Fail as e:
            known[ln.name] = None
            lost += 1
            print('%-32s %8X -> NOT FOUND: %s' % (ln.name, ln.rva, e))
    print('%d of %d found' % (len(rows), len(lines)))
    if write:
        if lost:
            raise SystemExit('nothing written: every address is needed')
        write_version(write, exe, dec, rows)
        write_inc([l.name for l in lines])
        print('src/er/versions/%s.txt and src/er/addresses.inc written. Compare each patch site by eye before a start.' % write)


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    cmd, args = sys.argv[1], sys.argv[2:]
    if cmd == 'add':
        cmd_add(args)
    elif cmd == 'check':
        lines = read_table()
        bad = check(lines, reference()[1], tuple(args))
        print('%d line(s), %d wrong' % (len(args) or len(lines), bad))
        return 1 if bad else 0
    elif cmd == 'gen':
        cmd_gen()
    elif cmd == 'fresh':
        return cmd_fresh()
    elif cmd == 'find':
        cmd_find(args)
    elif cmd == 'sig':
        print(unique_sig(reference()[1], int(args[0], 16)) or 'no unique signature within 120 bytes')
    elif cmd == 'names':
        for l in read_table():
            print('%-32s %8X  %s' % (l.name, l.rva, l.text))
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main())
