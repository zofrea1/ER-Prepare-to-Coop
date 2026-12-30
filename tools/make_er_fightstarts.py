# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
"""Elden Ring's boss fights by the script line they begin with, as code: src/er/coop/fightstarts.inc from the event files.

  python tools/make_er_fightstarts.py EVENTS.txt            writes src/er/coop/fightstarts.inc
  python tools/make_er_fightstarts.py EVENTS.txt --check    says whether the file is what the event files give
  python tools/make_er_fightstarts.py EVENTS.txt --list     every bar with its sign, or why it needs none

EVENTS.txt: all event files as text, one line an instruction: map, event, number, instruction.

A script that raises a boss's bar waits for its trigger first, mostly until our own player stands in the room. The way back
from the bar leads through waits for a time, scenes and motions to a wait for something: with that line passed the fight has
begun. A wait on that way that does not ask for our player's place counts only when no other one that does lies before it (the
Mimic Tear takes our shape first), or on a way without one.
The walls of mist: the line of the door's own script (9005800 and its like) that waits for the button, by the flag of the
fight behind it. It leads to the first of that fight's scripts; the later ones are its next forms. "Deep" is a room where that
script waits for more than who has come through the mist: whoever stands between the two is on the way still.
"""
import collections
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'src', 'er', 'coop', 'fightstarts.inc')
ROOMS = os.path.join(ROOT, 'src', 'er', 'coop', 'bossrooms.cpp')

# The developers' own tests, a leftover without a name, and the Evergaols, whose rings have a way of their own (rings.cpp).
SKIP = {14002820, 14002821, 9005845, 90005882, 2049442802, 2050432802}
# The bar of the other one of two who fight already, raised again when the first has died.
AGAIN = {2050472820, 2050472821}
FAR = 100  # metres: a trigger as wide as that is passed again wherever the fight goes on
# Midra's first form has no bar: {event: (his entity then, the name of the bar that comes with the second)}
NO_BAR = {28002810: (28000801, 905051000)}
WALK = 'AnimationID=60060'


def read(path):
    """{(map, event): [(op, text), ..]}"""
    out = collections.OrderedDict()
    for line in open(path, encoding='utf-8', errors='replace'):
        m = re.match(r'(\S+) (\d+) (\d+)  (\S+) (.*)', line)
        if m:
            out.setdefault((m[1], int(m[2])), []).append((m[4], m[5].strip()))
    return out


def used(events):
    """without the scripts that nothing starts: the game begins with 0 and 50 of each map"""
    names = {}
    for where, event in events:
        names.setdefault(event, []).append((where, event))
    todo = [key for key in events if key[1] in (0, 50)]
    seen = set(todo)
    while todo:
        for op, text in events[todo.pop()]:
            for event in re.findall(r'EventID=(\d+)', text) if op.startswith('2000[0') else ():
                for key in names.get(int(event), ()):
                    if key not in seen:
                        seen.add(key)
                        todo.append(key)
    return collections.OrderedDict((key, body) for key, body in events.items() if key in seen)


def ways_on(body, i, labels):
    op, text = body[i]
    label, skips = re.search(r'Label=Label(\d+)\(', text), re.search(r'NumberOfSkippedLines=(\d+)', text)
    if op.startswith('1014['):
        return [i + 1]
    if label:
        to = [x for x in labels.get(int(label[1]), []) if x > i][:1]
        return to if op == '1000[103]' else [i + 1] + to
    if skips:
        to = [i + 1 + int(skips[1])]
        return to if op == '1000[03]' else [i + 1] + to
    if op == '1000[04]':
        return []
    return [i + 1]


def waits(op, text):
    """for something, not for a time"""
    return bool(re.match(r'([03-9]|1\d)\[', op)) and 'ResultConditionGroup=MAIN(' in text


def questions(body, line):
    """the instructions that this wait is made of"""
    target = re.search(r'TargetConditionGroup=(\w+)\(', body[line][1])
    if not target:
        return [body[line]]
    want, out = {target[1]}, []
    for op, text in reversed(body[:line]):
        if op == '0[00]' and '=MAIN(' in text:
            break
        group = re.search(r'ResultConditionGroup=(\w+)\(', text)
        if group and group[1] in want:
            out.append((op, text))
            target = re.search(r'TargetConditionGroup=(\w+)\(', text)
            if target:
                want.add(target[1])
    return out


def asks_place(asked):
    for op, text in asked:
        if op == '3[02]' and 'TargetEntityID=10000,' in text and 'Inside(1)' in text:
            return True
        if op == '3[03]' and re.search(r'=10000,', text) and 'Inside(1)' in text:
            metres = re.search(r'TargetDistance=([\d.]+)', text)
            if metres and float(metres[1]) <= FAR:
                return True
    return False


def radius(asked):
    out = 0
    for op, text in asked:
        metres = re.search(r'=10000,.*TargetDistance=([\d.]+)', text)
        if op == '3[03]' and metres and 'Inside(1)' in text and float(metres[1]) <= FAR:
            out = max(out, float(metres[1]))
    return out


def triggers(body, bar):
    labels = {}
    for i, (op, _) in enumerate(body):
        if op.startswith('1014['):
            labels.setdefault(int(op[5:7]), []).append(i)
    before, reached, todo = collections.defaultdict(list), set(), [0]
    while todo:  # (some lines are led to by nothing: Rykard's second trigger)
        i = todo.pop()
        if i in reached or i >= len(body):
            continue
        reached.add(i)
        for to in ways_on(body, i, labels):
            before[to].append(i)
            todo.append(to)

    def back(line, through):
        """the waits that this line is reached from, and whether the script's beginning is"""
        seen, todo, out, begins = set(), [line], set(), False
        while todo:
            at = todo.pop()
            begins = begins or at == 0
            for i in before[at]:
                if i in seen:
                    continue
                seen.add(i)
                if waits(*body[i]) and not (through and not asks_place(questions(body, i))):
                    out.add(i)
                else:
                    todo.append(i)
        return out, begins

    out = set()
    last, _ = back(bar, False)
    for i in last:
        if asks_place(questions(body, i)):
            out.add(i)
            continue
        places, begins = back(i, True)
        out |= places
        if begins or not places:
            out.add(i)
    return sorted(out)


def bar_of(text):
    return re.search(r'[( ]EntityID=(\w+), SlotNumber=(\d), NameID=(\w+)', text).groups()


def won_flag(body, trigger):
    """the flag by which this script says at its beginning that there is nothing more to do"""
    for at, (op, text) in enumerate(body[:trigger]):
        m = re.search(r'TargetEventFlagID=(\d+)', text)
        if not m or 'EventFlag(0)' not in text:
            continue
        if (op == '1003[02]' and 'ON(1)' in text) or (op == '1003[101]' and 'OFF(0)' in text) or (
                op == '3[00]' and 'ON(1)' in text and any(o.startswith(('1000[02]', '1000[101]')) and 'OR01' in t for o, t in body[at:at + 5])):
            return int(m[1])
    return 0


def regions(asked):
    return {int(m[1]) for op, text in asked if op == '3[02]' for m in [re.search(r'AreaEntityID=(\d+)', text)] if m}


def starts(events):
    """[row], [why a bar has none]"""
    rows, none = collections.OrderedDict(), []
    for (where, event), body in events.items():
        bars = [i for i, (op, text) in enumerate(body) if op == '2003[11]' and 'Enabled(1)' in text]
        if event in NO_BAR:
            labels = [i for i in range(len(body)) if waits(*body[i])]
            rows[(where, event)] = dict(where=where, event=event, lines=labels, won=won_flag(body, labels[0]), bosses=[NO_BAR[event]],
                                        near=0, bar=False)
        if not bars or event in SKIP:
            continue
        if event in AGAIN:
            none.append((where, event, 'the bar of the other one of two who fight already'))
            continue
        lines, bosses, field = set(), [], False
        for bar in bars:
            entity, slot, name = bar_of(body[bar][1])
            at = triggers(body, bar)
            combat = [i for i in at if not asks_place(questions(body, i)) and
                      any(op == '4[09]' and 'Combat(3)' in text for op, text in questions(body, i))]
            field = field or bool(combat)
            lines |= set(at) - set(combat)
            if not entity.startswith('X') and not name.startswith('X') and (int(entity), int(name)) not in bosses:
                bosses.append((int(entity), int(name)))
        if field and not lines:
            none.append((where, event, 'its bar asks for nothing but the boss himself, who fights: it comes again after a reset'))
            continue
        if not bosses:  # a script for several, by its parameters
            made = made_with(events, where, event)
            entity, _, name = bar_of(body[bars[-1]][1])
            bosses = [tuple(args[p] if p.startswith('X') else int(p) for p in (entity, name)) for args in made]
            bosses = sorted(set(bosses))
        rows[(where, event)] = dict(where=where, event=event, lines=sorted(lines), won=won_flag(body, min(lines)), bosses=bosses,
                                    bar=True, near=max([radius(questions(body, i)) for i in lines] or [0]))
    return rows, none


def made_with(events, where, event):
    """the parameters of each time this script is started"""
    out = []
    for (there, _), body in events.items():
        if where != 'common_func' and there != where:
            continue
        for op, text in body:
            if op.startswith('2000[0') and re.search(r'EventID=%d,' % event, text):
                out.append({'X%s_4' % a: int(b) for a, b in re.findall(r'X(\d+)=(\d+)', text)})
    return out


def doors(events):
    """[(event, line, won, region behind the mist, region whose players it lets past without the button): a number below 100 is the
    parameter that stands there], {fight: (region behind the mist, the flag for who is through)}"""
    out, leads = [], {}
    for (where, event), body in events.items():
        for i, (op, text) in enumerate(body):
            if op != '2004[14]' or '(EntityID=10000,' not in text or WALK not in text:
                continue
            at = [k for k in range(i) if waits(*body[k])]
            asked = questions(body, at[-1]) if at else []
            # (the way out again past a dead boss asks for an invader)
            if not any(op == '3[24]' for op, _ in asked) or any(op == '3[06]' for op, _ in asked):
                continue
            won = [m[1] for op, text in asked if op == '3[00]' and 'OFF(0)' in text for m in [re.search(r'FlagID=(\w+)', text)] if m][0]
            region = re.search(r'RelativeEntityID=(\w+)', text)[1]
            number = lambda p: int(p[1:-2]) if p.startswith('X') else int(p)
            button = [re.search(r'ResultConditionGroup=(\w+)\(', text)[1] for op, text in asked if op == '3[24]'][0]
            inside = [re.search(r'AreaEntityID=(\d+)', text)[1] for op, text in asked if op == '3[02]' and button.startswith('OR')
                      and 'ResultConditionGroup=%s(' % button in text and 'Inside(1)' in text and 'EntityID=10000,' in text]
            if len(inside) > 1:
                sys.exit('%s %d: more than one region lets a player past' % (where, event))
            out.append((event, at[-1], number(won), number(region), int(inside[0]) if inside else 0))
            for args in made_with(events, where, event):
                fight = args.get('X0_4', 0) if won == 'X0_4' else int(won)
                if fight and (fight not in leads or event == 9005800):
                    leads[fight] = (args.get('X8_4', 0), args.get('X12_4', 0))
    return sorted(set(out)), leads


def is_deep(body, line, region, through):
    asked = questions(body, line)
    for op, text in asked:
        if op == '3[00]' and 'ON(1)' in text and 'FlagID=%d)' % through in text and 'ResultConditionGroup=AND' in text:
            group = re.search(r'ResultConditionGroup=(\w+)\(', text)[1]
            with_it = [(o, t) for o, t in asked if 'ResultConditionGroup=%s(' % group in t]
            return bool(regions(with_it) and region not in regions(with_it)) or len({t for o, t in with_it if o == '3[00]'}) > 1
    return False


def make(events):
    events = used(events)
    rows, none = starts(events)
    ways, leads = doors(events)
    bad, first = [], {}
    for row in rows.values():
        row['mist'] = row['won'] in leads and first.setdefault(row['won'], row['event']) == row['event']
        region, through = leads.get(row['won'], (0, 0))
        row['deep'] = bool(row['mist'] and through) and any(
            is_deep(events[(row['where'], row['event'])], i, region, through) for i in row['lines'])
        if not row['won']:
            bad.append('%s %d: by which flag is this fight won?' % (row['where'], row['event']))
    bad += ['a wall of mist leads to the fight %d, which no script here begins' % won for won in sorted(set(leads) - set(first))]
    text = ['// Made by tools/make_er_fightstarts.py from the event files of 2.7.2.0. Not by hand.', '']
    kept = {}
    for row in rows.values():
        if not row['lines'] or not row['bosses']:
            bad.append('%s %d: no trigger, or no boss' % (row['where'], row['event']))
            continue
        if len(row['lines']) > 3 or len(row['bosses']) > 3:
            bad.append('%s %d: too many lines or bosses' % (row['where'], row['event']))
        kept.setdefault((row['event'], tuple(row['lines']), row['won'], tuple(row['bosses']), row['near'], row['deep'], row['bar']), row)
    text.append('constexpr Start kStarts[] = {')
    for key in sorted(kept):
        event, lines, won, bosses, near, deep, bar = key
        lines = ', '.join(map(str, lines + (0,) * (3 - len(lines))))
        text.append('    {%d, {%s}, %d, {%s}, %g, %s, %s},' % (
            event, lines, won, ', '.join('{%d, %d}' % b for b in bosses), near, str(deep).lower(), str(bar).lower()))
    text += ['};', 'constexpr Door kDoors[] = {']
    text += ['    {%d, %d, %d, %d, %d},' % d for d in ways]
    text += ['};', '']
    return '\n'.join(text), rows, none, bad


def rooms():
    """{the bar's name: the regions of its room}: bossrooms.cpp"""
    out = {}
    for name, one, two in re.findall(r'^    \{(\d+), \{(\d+), (\d+)\}', open(ROOMS, encoding='utf-8').read(), re.M):
        out.setdefault(int(name), set()).update({int(one), int(two)} - {0})
    return out


def check(path):
    """what is wrong with fightstarts.inc: for check_event_lists.py"""
    events = read(path)
    text, rows, none, bad = make(events)
    if not os.path.exists(OUT) or open(OUT, encoding='utf-8').read() != text:
        bad.append('fightstarts.inc is not what the event files give: make_er_fightstarts.py')
    known = rooms()
    for (where, event), row in rows.items():
        for _, name in row['bosses']:
            if name not in known and not where.startswith(('m60', 'm61')):  # (out there it goes by how near he is)
                bad.append('%s %d: the bar %d has no room in bossrooms.cpp' % (where, event, name))
        asked = regions([q for i in row['lines'] for q in questions(events[(where, event)], i)])
        name = row['bosses'][0][1]
        if known.get(name) and asked - known[name]:
            bad.append('%s %d begins in the region %s, and the room of %d is %s' % (where, event, sorted(asked - known[name]), name, sorted(known[name])))
    # bossbars.h: whoever comes late sets off the first form's script alone, and the table's order is the forms'.
    forms = collections.OrderedDict()
    for (where, event), row in rows.items():
        forms.setdefault(row['won'], []).append((where, event, row))
    change = 0
    for won, these in forms.items():
        these.sort(key=lambda t: t[1])
        names = [{name for _, name in row['bosses']} for _, _, row in these]
        if all(n == names[0] for n in names):
            continue
        change += 1
        for i, (where, event, row) in enumerate(these[1:], 1):
            if any(asks_place(questions(events[(where, event)], line)) for line in row['lines']):
                bad.append('%s %d: a later form of the fight %d waits for a player to come: bossbars.h' % (where, event, won))
            if names[i] & set().union(*names[:i]):
                bad.append('%s %d: a later form of the fight %d has the bar of one before it: bossbars.h' % (where, event, won))
    print('Boss bars: %d fights change theirs from form to form' % change)
    mist = len([1 for row in rows.values() if row['mist']])
    print('Boss fights: %d scripts begin one or its next form, %d behind a wall of mist; %d more bars need no line' % (len(rows), mist, len(none)))
    return bad


def main():
    text, rows, none, bad = make(read(sys.argv[1]))
    if '--list' in sys.argv:
        for row in rows.values():
            print('%-12s %-10d %-7s lines %-12s won %-10d %s%s%s' % (
                row['where'], row['event'], 'deep' if row['deep'] else 'mist' if row['mist'] else '-', ' '.join(map(str, row['lines'])), row['won'],
                ' '.join('%d:%d' % b for b in row['bosses']), '  within %g m' % row['near'] if row['near'] else '',
                '' if row['bar'] else '  no bar'))
        for where, event, why in none:
            print('%-12s %-10d none: %s' % (where, event, why))
    elif '--check' in sys.argv:
        bad = check(sys.argv[1])
    elif not bad:
        open(OUT, 'w', encoding='utf-8', newline='\n').write(text)
    for b in bad:
        print('ERROR: ' + b)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
