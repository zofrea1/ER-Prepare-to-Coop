# SPDX-License-Identifier: GPL-3.0-or-later
"""Prepare to Co-op's translations for Elden Ring, beside those it shares with the other editions.

  python tools/lang_er.py extract        writes lang/er/strings.txt: the texts that only Elden Ring shows
  python tools/lang_er.py check [CODE]   per language: what Elden Ring shows and has no translation, lines no longer used,
                                         format mistakes, and words of the older games where Elden Ring has its own.
                                         A release needs it clean
  python tools/lang_er.py check --brief  the same in one line, for build_er.bat: a new text without its translations stops
                                         nothing, but is told; only a packed file behind lang/er stops the build
  python tools/lang_er.py build          packs lang/er/<code>.txt into src/er/coop_lang_er.cpp
  python tools/lang_er.py list           every text and the file it is in: + shared, * the settings page's own, - Elden Ring's

lang/<code>.txt belongs to Dark Souls 1 and 3 (fps-unlock/tools/lang.py, tools/lang_ds3.py) and is only read here. A text
that Elden Ring shows in the same English words as Dark Souls 1 has its translation from there, unless lang/er/<code>.txt has
the line too: that one wins (coop.cpp registers it first), for where the games' own words differ. The files' form is lang.py's:

  > English text (\\n a line break, \\s a space at the start or end)
  = translation

The game's own words come from its message files (msg/<language>): Site of Grace, Tarnished, rune, summon sign, Spirit Ashes,
Stake of Marika, the items' and the menus' names.
"""
import glob
import io
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'third_party', 'fps-unlock', 'tools'))
sys.dont_write_bytecode = True  # (no __pycache__ in the submodule)
import lang  # noqa: E402

SHARED = os.path.join(ROOT, 'lang')
OWN = os.path.join(SHARED, 'er')
OUT = os.path.join(ROOT, 'src', 'er', 'coop_lang_er.cpp')

# Words that Elden Ring has another one for, or none at all. A text it shows must not have them.
OLD_WORDS = {
    'fr': r"[Hh]umanité|feux? de camp|\bâmes?\b|[Ee]sprits? noirs?|[Mm]orts?-vivants?",
    'de': r'Menschlichkeit|Leuchtfeuer|\bSeelen?\b|Dunkelgeist|Finsterzeichen|Untote',
    'it': r"\bumanità|\bfalò|\banim[ae]\b|spirit[oi] oscur|[Nn]on mort",
    'es': r'\b[Hh]umanidad|\bhogueras?\b|\balmas?\b|[Ee]spíritus? oscur|[Nn]o muert',
    'es-419': r'\b[Hh]umanidad|\bfogatas?\b|\bhogueras?\b|\balmas?\b|[Ee]spíritus? oscur|[Nn]o muert',
    'pt-BR': r'\b[Hh]umanidade|\bfogueiras?\b|\balmas?\b|[Ee]spíritos? (?:sombri|negr|das trevas)|[Mm]ort[oa]s?-viv',
    'pl': r'[Cc]złowieczeństw|\b[Oo]gnisk|\b[Dd]usz[aeęyą]?\b|[Mm]roczn\w+ duch|[Nn]ieumarł',
    'ru': r'[Чч]еловечност|\b[Кк]ост(?:ёр|ер|р)\w*|\b[Дд]уш[аиуе]?\b|[Тт]\wмн\w+ дух|[Нн]ежит',
    'ja': '人間性|篝火|ソウル|闇霊|不死人',
    'ko': '인간성|화톳불|소울|암령|불사자',
    'zh-TW': '人性|篝火|營火|(?<!召喚)(?<!召喚的)靈魂|暗靈|不死人',
    'zh-CN': '人性|篝火|营火|(?<!召唤)(?<!召唤的)灵魂|暗灵|不死人',
}
# (the names of the older games themselves, in the credits of the page)
FREE_OF_WORDS = re.compile(r'Dark Souls')
# (our own item's name in every edition, the Hearth Bell; a hearth and a bonfire are one word in Polish)
OWN_NAMES = {'pl': r'Dzwon\w* ogniska'}
# Stays English where the game's own YOU DIED does.
STAYS = {'YOUR TEAM DIED': ('ja', 'ko', 'zh-TW', 'zh-CN')}

# The start menu's line (settingsmenu.cpp) is made of these two: for the keyboard, F1 takes the Y's place and the second
# text is cut off where it begins. So each translation begins as the English does.
HINT = {'Y: Co-op activity and settings': 'Y', r'\s\s\s(keyboard: F%d)': r'\s\s\s('}


def sources():
    out = []
    for name in ('sources.txt',):
        with io.open(os.path.join(ROOT, 'src', 'er', name), encoding='utf-8') as f:
            for line in f:
                line = line.strip().replace('\\', '/')
                if line and not line.startswith('#') and 'lang_data' not in line and 'coop_lang_er' not in line:
                    if os.path.exists(os.path.join(ROOT, line)):
                        out.append(line)
    with io.open(os.path.join(ROOT, 'fps-unlock-er', 'sources.txt'), encoding='utf-8') as f:
        names = [line.strip().replace('\\', '/') for line in f if line.strip() and not line.startswith('#')]
        out += ['fps-unlock-er/' + n for n in names if 'lang_data' not in n]
    for d in ('fps-unlock-er/src/er', 'fps-unlock-er/src/er/core', 'src/er', 'src/er/coop'):
        out += sorted(h.replace('\\', '/') for h in glob.glob(d + '/*.h', root_dir=ROOT))
    return out


def shown():
    """{the text as a file's line: ['file:line', ...]}, in order of first use."""
    where = {}
    for path in sources():
        for text, line in lang.extract_file(os.path.join(ROOT, path)):
            where.setdefault(lang.esc(text), []).append('%s:%d' % (path, line))
    return where


def pairs(folder, name):
    path = os.path.join(folder, name + '.txt')
    return lang.read_pairs(path)[0] if os.path.exists(path) else {}


def split():
    """(every text shown, those of them in the shared list, those of the settings page's own)"""
    where = shown()
    base, page = pairs(SHARED, 'strings'), pairs(os.path.join(ROOT, 'third_party', 'fps-unlock', 'lang'), 'strings')
    return where, {k for k in where if k in base}, {k for k in where if k in page}


# Windows' own boxes from before the game's start, English in every edition (as the launcher's).
ENGLISH = {'fps-unlock-er/src/er/core/ownership.cpp'}


def unmarked(where):
    """Sentences of the sources (four words or more in a row) that are in no list, because no TR stands around them."""
    out = []
    whole = ' '.join(where)
    for path in sources():
        if not path.startswith(('src/er/', 'fps-unlock-er/src/er/')) or path in ENGLISH:
            continue
        with io.open(os.path.join(ROOT, path), encoding='utf-8') as f:
            for n, line in enumerate(f, 1):
                for m in re.finditer(r'L"((?:[^"\\]|\\.)*)"', re.split(r'(?<!:)//', line)[0]):
                    s = m.group(1).replace('\\"', '"').strip()
                    if re.search(r"(?:\b[A-Za-z']+[,.:]? ){3}[A-Za-z']+", s) and s not in whole:
                        out.append('%s:%d: %s' % (path, n, s))
    return out


def cmd_list():
    where, base, page = split()
    for k in where:
        print('%s %s | %s' % ('+' if k in base else '*' if k in page else '-', where[k][0], k))


def cmd_extract():
    where, base, page = split()
    own = [k for k in where if k not in base and k not in page]
    os.makedirs(OWN, exist_ok=True)
    with io.open(os.path.join(OWN, 'strings.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('# The texts that only Elden Ring shows (tools/lang_er.py extract). Not a translation: the list the translation files\n'
                '# are checked against. Those it shares with the other editions are in ../strings.txt.\n\n')
        for k in own:
            # (no line numbers: they would change this file with every edit of a source)
            files = list(dict.fromkeys(w.rsplit(':', 1)[0] for w in where[k]))
            f.write('# %s\n> %s\n= %s\n\n' % (', '.join(files[:3]), k, k))
    print('%d texts shown by Elden Ring: %d shared, %d of the settings page (fps-unlock), %d its own'
          % (len(where), len(base), len(page - base), len(own)))


def packed():
    """What src/er/coop_lang_er.cpp should be, and the size of each language's part. A line whose English text is no longer
    shown goes in too: the file changes with the translations alone, not with every edit of a source."""
    blobs = []
    for code in lang.CODES:
        mine = pairs(OWN, code)
        text = ''.join('> %s\n= %s\n' % (k, mine[k]) for k in mine if lang.specs(k) == lang.specs(mine[k]))
        blobs.append((code, text.encode('utf-8')))
    out = ('// Made by tools/lang_er.py build from lang/er/<code>.txt: do not edit.\n#include "lang.h"\n\nnamespace {\n\n')
    for i, (code, data) in enumerate(blobs):
        out += 'const unsigned char k%d[] = {' % i
        for at in range(0, len(data), 40):
            out += '\n    ' + ','.join(str(b) for b in data[at:at + 40]) + ','
        out += '0};\n\n'
    out += '}  // namespace\n\nextern const LangBlob kCoopLangEr[];\nconst LangBlob kCoopLangEr[] = {\n'
    for i, (code, data) in enumerate(blobs):
        out += '    {"%s", k%d, %du},\n' % (code, i, len(data))
    out += '    {nullptr, nullptr, 0u},\n};\n'
    return out, [(code, len(data)) for code, data in blobs]


def behind():
    """Whether the packed file is not what lang/er says."""
    if not os.path.exists(OUT):
        return True
    with io.open(OUT, encoding='utf-8') as f:
        return f.read() != packed()[0]


def cmd_brief():
    where, base, page = split()
    english = set()
    for code in lang.CODES:
        mine, shared, pages = pairs(OWN, code), pairs(SHARED, code), pairs(os.path.join(ROOT, 'third_party', 'fps-unlock', 'lang'), code)
        english |= {k for k in where if k not in mine and k not in shared and k not in pages}
    print('translations: %d texts in %d languages, %s' % (len(where), len(lang.CODES), 'none missing' if not english else
          '%d ENGLISH ONLY in one or more of them (tools/lang_er.py check)' % len(english)))
    for s in unmarked(where):
        print('  not marked for the translations (TR): ' + s)
    if behind():
        print('src/er/coop_lang_er.cpp is behind lang/er (run: tools/lang_er.py build)')
        return 1
    return 0


def cmd_check(only=None):
    where, base, page = split()
    own = [k for k in where if k not in base and k not in page]
    bad = 0
    if list(pairs(OWN, 'strings')) != own:
        print('lang/er/strings.txt is behind the sources (run: tools/lang_er.py extract)')
        bad += 1
    if behind():
        print('src/er/coop_lang_er.cpp is behind lang/er (run: tools/lang_er.py build)')
        bad += 1
    for s in unmarked(where):
        print('not marked for the translations (TR): ' + s)
        bad += 1
    for code in ([only] if only else lang.CODES):
        mine, shared, pages = pairs(OWN, code), pairs(SHARED, code), pairs(os.path.join(ROOT, 'third_party', 'fps-unlock', 'lang'), code)
        now = {k: mine.get(k, shared.get(k, pages.get(k))) for k in where}
        missing = [k for k in where if now[k] is None]
        unused = [k for k in mine if k not in where]
        idle = [k for k in mine if k in shared and shared[k] == mine[k]]
        wrong = [k for k in where if now[k] is not None and lang.specs(k) != lang.specs(now[k])]
        old = [k for k in where if now[k] and not FREE_OF_WORDS.search(k)
               and re.search(OLD_WORDS.get(code, '$^'), re.sub(OWN_NAMES.get(code, '$^'), '', now[k].replace('\\n', ' ')))]
        hint = [k for k, start in HINT.items() if k in where and not (now[k] or start).startswith(start)]
        same = [k for k in mine if mine[k] == k and ' ' in k and len(k) > 12 and code not in STAYS.get(k, ())]
        print('%-7s %4d of %d translated: %d by lines of its own (%d of these in other words than the older games\'); %d missing, '
              '%d unused, %d idle, %d with other conversions, %d with a word of the older games'
              % (code, len(where) - len(missing), len(where), len(mine) - len(unused), sum(k in shared for k in mine),
                 len(missing), len(unused), len(idle), len(wrong), len(old)))
        for what, keys in (('missing', missing), ('unused', unused), ('same as the shared line', idle),
                           ('conversions differ', wrong), ('a word of the older games', old), ('must begin as the English', hint),
                           ('left in English', same)):
            for k in keys:
                print('    %s: %s%s' % (what, k[:110], '' if what in ('missing', 'unused', 'left in English')
                                        else '\n        -> ' + str(now.get(k, mine.get(k)))[:220]))
        bad += len(missing) + len(unused) + len(idle) + len(wrong) + len(old) + len(hint) + len(same)
    return 1 if bad else 0


def cmd_build():
    out, sizes = packed()
    with io.open(OUT, 'w', encoding='utf-8', newline='\n') as f:
        f.write(out)
    print('src/er/coop_lang_er.cpp: ' + ', '.join('%s %d KB' % (c, (n + 512) // 1024) for c, n in sizes))


def main():
    a = sys.argv[1:]
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8')
    if a[:1] == ['extract']:
        cmd_extract()
    elif a == ['check', '--brief']:
        sys.exit(cmd_brief())
    elif a[:1] == ['check']:
        sys.exit(cmd_check(a[1] if len(a) > 1 else None))
    elif a[:1] == ['build']:
        cmd_build()
    elif a[:1] == ['list']:
        cmd_list()
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
