# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
"""The fights that begin at a sign, as code: src/er/coop/signplaces.inc, from the game's own files.

  python tools/make_er_signfights.py ER_DATA            writes src/er/coop/signplaces.inc
  python tools/make_er_signfights.py ER_DATA --check    says whether the file is what the data gives
  python tools/make_er_signfights.py ER_DATA --list     every place, for people

ER_DATA holds event/resolved.txt (the map scripts, one instruction a line, with their arguments filled in) and
map/all_events.tsv (the maps' events). A fight of one player's is an event of type PseudoMultiplayer in the map. It is joined
with its sign (common script 90005795, or Varre's own) by the map and the side: no map has two of one side.

What signfight.cpp relies on is held against the scripts, and is an error here when it is not so:
  - in such a fight no script but the known ones asks for the player's own marks (a friend has other ones than the host);
  - none says something in its first frames that another one waits for: a friend's load ends later than the host's. Lifts are
    left out: each game puts them where they are. Only the fight of Leda's people does that (signway.h, kWhoFights).
Only numbers go into the file.
"""
import collections
import csv
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "src", "er", "coop", "signplaces.inc")
SIDES = {0: "Help", 1: "Invader", 2: "Alone", 3: "Recusant"}
SIGN, VARRE = 90005795, 1040532700
ENDS = {90005796, 90005797, 90005798, 90005799, 11002155, 14002165}  # set the player's mark, and end when it is on
# The last words of the two pairs in the Land of Shadow. With the player's mark on they are not waited for, and the end neither.
WORDS = {90005769, 21000712, 21000714, 21010727, 21010729}
ELSE = {
    90005600, 11003710, 21012800,  # a grace is lit: another one's look, a way that opens
    21010706, 21010715,            # where people stand in the player's own world
    14000713,                      # one of them moves on afterwards
}
LIFTS = {90005500, 90005501, 90005502, 90005503, 90005504, 90005505}
OWN = ((6000, 8999), (60000, 89999), (600000, 699999))


def own(flag):
    return any(a <= flag <= b for a, b in OWN)


def scripts(folder):
    out = collections.OrderedDict()
    with open(os.path.join(folder, "event", "resolved.txt"), encoding="utf-8") as f:
        for line in f:
            p = line.rstrip("\n").split(" ", 4)
            if len(p) == 5:
                event, slot = p[1].split(":")
                out.setdefault((p[0], int(event), int(slot)), []).append((p[3], p[4].split(" ##")[0]))
    return out


def rows(folder):
    with open(os.path.join(folder, "map", "all_events.tsv"), encoding="utf-8") as f:
        for r in csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE):
            if r["type"] == "PseudoMultiplayer":
                yield r["map"], {k: int(v) for k, v in (x.split("=") for x in r["extra"].split(" "))}


def arguments(text):
    return {int(k): int(v) for k, v in re.findall(r"X(\d+)=(-?\d+)", text)}


def places(folder, events):
    signs = {}
    for (m, event, _), lines in events.items():
        if event not in (0, 50):
            continue
        for _, text in lines:
            if text.startswith("INITC %d " % SIGN):
                a = arguments(text)
                side = {30000: "help", 30010: "against"}[a[32]]
                assert (m, side) not in signs, "two signs of one side in " + m
                signs[(m, side)] = (a[0], a[8])
    varre = next((m, lines) for (m, event, _), lines in events.items() if event == VARRE)
    mark = next(int(x.group(1)) for _, t in varre[1] for x in [re.match(r"EndIfEventFlag\(End,(\d+)=ON\)", t)] if x)
    signs[(varre[0], "against")] = (mark, story_of(events, mark))
    out = []
    for m, r in rows(folder):
        kind = r["unk14"] & 0xFF
        mark, story = (0, 0) if kind == 2 else signs.pop((m, "help" if kind == 0 else "against"))
        out.append([r["event_flag"], mark, story, 0, ends_somebody(events, mark), way_back(events, mark), SIDES[kind], m,
                    foe_fell(events, mark)] + foes(events, mark))
    assert not signs, "signs without a fight: %s" % signs
    for a in out:
        for b in out:
            if a is not b and a[1] and b[1] and a[7] == b[7]:
                a[3] = b[1]
    return sorted(out)


def story_of(events, mark):
    """Varre's sign asks for things in the bag. What his story asks together with the mark says how far it has come."""
    for (m, _, _), lines in events.items():
        for i, (_, text) in enumerate(lines):
            x = re.match(r"EventFlag\(%d=ON\)>(AND\d+)" % mark, text)
            if m == "common" and x:
                return int(re.match(r"EventFlag\((\d+)=ON\)>%s" % x.group(1), lines[i - 1][1]).group(1))
    raise SystemExit("no story asks for %d" % mark)


DYING = {7601: 3183}  # Varre lies where he fell, whatever his step was (script 3199), and has only his last words left


def ends_somebody(events, mark):
    """Whether one of the story's people is dead in the world of a player who has the mark, however far the story there is: a
    script asks for the mark, and for nothing but that they still live, and takes the step "dead" (the fourth of the first five).
    """
    dead = set()
    for (m, event, _), lines in events.items():
        if not mark or event in (0, 50):
            continue
        t = [x for _, x in lines]
        for i, line in enumerate(t):
            rest = []
            if line == "SkipIfEventFlag(2,%d=OFF)" % mark:
                rest = t[i + 1:i + 3]
            elif line == "EventFlag(%d=ON)>AND01" % mark and i and i + 1 < len(t) and t[i + 1] == "WAIT(AND01)" \
                    and re.match(r"EventFlag\(\d+=OFF\)>AND01", t[i - 1]):
                rest = t[i + 2:i + 4]
            both = re.match(r"NETflags- (\d+)\.\.(\d+)\|NETflag\+ (\d+)$", "|".join(rest))
            if both:
                first, _, step = map(int, both.groups())
                if first % 20 == 0 and step == first + 3:
                    dead.add(step)
    assert len(dead) < 2, "%d ends two" % mark
    return min(dead, default=DYING.get(mark, 0))


def way_back(events, mark):
    """Where the script that sets the mark has the player come back to: the region beside the sign."""
    out = set()
    for (_, event, _), lines in events.items():
        t = [x for _, x in lines]
        if mark and event not in (0, 50) and "flag+ %d" % mark in t:
            out |= {int(x) for line in t for x in re.findall(r"SetPsuedoMultiplayerReturnPosition\((\d+)\)", line)}
    assert len(out) == (1 if mark else 0), "%d leads back to %s" % (mark, out)
    return min(out, default=0)


def foes(events, mark):
    """Whose death gives the mark, characters or a group of them: one or two numbers, and all of them have to be dead."""
    out = set()
    for (_, event, _), lines in events.items():
        t = [x for _, x in lines]
        if mark and event not in (0, 50) and "flag+ %d" % mark in t:
            out |= {int(x) for line in t for x in re.findall(r"^Character(?:Ratio)?DeadAlive\((\d+),Dead,", line)}
    assert (1 <= len(out) <= 2) if mark else not out, "%d comes with the death of %s" % (mark, out)
    return (sorted(out) + [0, 0])[:2]


def foe_fell(events, mark):
    """What a script sets because the one whose death gives the mark has fallen. 0: nothing asks for it."""
    out = set()
    for (m, event, _), lines in events.items():
        t = [x for _, x in lines]
        if not mark or event in (0, 50) or "flag+ %d" % mark not in t:
            continue
        foes = {x for line in t for x in re.findall(r"^CharacterRatioDeadAlive\((\d+),Dead,", line)}
        for (m2, _, _), lines2 in events.items():
            for i, (_, text) in enumerate(lines2):
                x = re.match(r"CharacterHPValue\((\d+),LessOrEqual,0,\w+\)>(AND\d+)", text)
                if m2 != m or not x or x.group(1) not in foes or i + 2 >= len(lines2):
                    continue
                y = re.match(r"(?:NET)?flag\+ (\d+)", lines2[i + 2][1])
                if y and lines2[i + 1][1] == "SkipIfConditionGroupStateUncompiled(1,FAIL,%s)" % x.group(2):
                    out.add(int(y.group(1)))
    assert len(out) < 2, "%d: %s" % (mark, out)
    return min(out, default=0)


def falls(events, maps):
    """What a script sets because the player of its own game has fallen."""
    out = set()
    for (m, _, _), lines in events.items():
        if m not in maps:
            continue
        groups = {x.group(1) for _, t in lines for x in [re.match(r"CharacterHPValue\(10000,LessOrEqual,0,\w+\)>(AND\d+)", t)] if x}
        for i, (_, text) in enumerate(lines):
            x = re.match(r"SkipIfConditionGroupStateUncompiled\(1,FAIL,(AND\d+)\)", text)
            y = re.match(r"(?:NET)?flag\+ (\d+)", lines[i + 1][1]) if x and x.group(1) in groups else None
            if y:
                out.add(int(y.group(1)))
    return sorted(out)


def held(events, maps):
    wrong = []
    asks = collections.defaultdict(set)
    for (m, event, slot), lines in events.items():
        if m not in maps or event in (0, 50):
            continue
        for tag, text in lines:
            if ("W" not in tag and "B" not in tag) or re.match(r"(NET)?flag|INIT", text):
                continue
            for flag in map(int, re.findall(r"(\d{4,})=(?:ON|OFF|CHANGE)", text)):
                asks[(m, flag)].add(event)
                if own(flag) and event not in ENDS | WORDS | ELSE:
                    wrong.append("%s %d asks for the player's own %d" % (m, event, flag))
    for (m, event, slot), lines in events.items():
        if m not in maps or event in (0, 50) or event in ELSE | LIFTS:
            continue
        for tag, text in lines:
            if re.match(r"WAIT|WaitFor", text):
                break
            x = re.match(r"(?:NET)?flag\+ (\d+)", text)
            if not x or ("W" not in tag and "B" not in tag):
                continue
            flag = int(x.group(1))
            waits = asks[(m, flag)] - {event} - LIFTS
            if waits:
                wrong.append("%s %d says %d at once, and %s ask for it" % (m, event, flag, sorted(waits)))
    return wrong


def text(places_, falls_):
    lines = ["// Generated by tools/make_er_signfights.py; do not edit.",
             "// {the fight's flag, the player's mark, the flag of its story, the mark of the quarrel's other side, who is dead with it,",
             "//  the region beside its sign, side, what says there that the foe has fallen, whose deaths give the mark}",
             "constexpr Place kPlaces[] = {"]
    lines += ["    {%d, %d, %d, %d, %d, %d, Side::%s, %d, {%d, %d}},  // %s" % tuple(p[:7] + p[8:11] + [p[7]]) for p in places_]
    lines += ["};", "constexpr uint32_t kSaysWeFell[] = {"]
    lines += ["    " + " ".join("%d," % f for f in falls_[i:i + 8]) for i in range(0, len(falls_), 8)]
    return "\n".join(lines + ["};"]) + "\n"


def main(args):
    folder = args[0]
    events = scripts(folder)
    found = places(folder, events)
    maps = {p[7] for p in found if p[1]}
    wrong = held(events, maps)
    for w in wrong:
        print("ERROR: " + w)
    if wrong:
        return 1
    out = text(found, falls(events, maps))
    if "--list" in args:
        for p in found:
            print(*p)
        return 0
    if "--check" in args:
        with open(OUT, encoding="utf-8") as f:
            same = f.read() == out
        print("signplaces.inc is what the data gives" if same else "ERROR: signplaces.inc is not what the data gives")
        return 0 if same else 1
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(out)
    print("%d places" % len(found))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
