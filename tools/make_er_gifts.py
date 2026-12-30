#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
"""Which event scripts' gifts are for everybody in the session: src/er/coop/gifts.inc.

  python tools/make_er_gifts.py ERDATA     writes src/er/coop/gifts.inc
  python tools/make_er_gifts.py ERDATA --check     says whether the file is what the table and the scripts give

ERDATA: the folder with event/resolved.txt (every script with the parameters of each start put in) and
param/ItemLotParam_map.csv.

A script gives in the game of the player for whom it runs. Most of what scripts give is each player's own: everybody's game
runs the script, or everybody picks up their own. TOLD below are the others: the game that gave tells the others, and each
player gets it once, by their own mark (src/er/coop/gifts.h). This tool finds every script that gives a lot, a thing or a
gesture and fails when
  - one stands in none of the lists here (a new version of the game has it), or a list names one that gives nothing;
  - a lot that is to be told has rows with a mark and rows without: it would come twice in parts;
  - a gesture that is to be told, or that a script gives with a flag, has another flag than GESTURES says;
  - a mark of two rewards that exclude each other is no lot's, or is paid by a lot that PAID_BY does not name, or one lot has
    marks of both sides, or a number of ours is used twice.
Only numbers go into the file.
"""
import collections
import csv
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "src", "er", "coop", "gifts.inc")

# Told: all that the script gives.
TOLD = {
    # The host's game alone runs these (eventlists.cpp, kHostsWorld).
    1420, 4930, 4931, 13003711, 1051563701,
    # After a talk, or after a fight at the side of one of the story's people or against them.
    14000712, 14000731, 21000705, 90005768, 90005774, 90005776,
    # Gestures: one of the story's people shows it, or yields.
    1410, 1411, 1412, 31003704, 31003714, 900005571,
}
# Not told, and why.
# Enemies that die once for the whole world, and what is taken by hand and then gone for everybody: each game sees the world's
# flag for it, by whatever way it comes, and asks for the lot itself (drops.cpp).
DROPS = {
    20010199, 2045472690, 40002690, 2050462690,
    16003706, 18002450, 31002800, 31002811, 31032800, 31152800, 34142250,
    90005300, 90005301, 90005390, 90005792, 90005860, 90005861, 90005880,
    1034432261, 1034472261, 1034482261, 1035482261, 1036542250, 1038432261,
    1039412251, 1039502580, 1041512800, 1046362300, 1047372200, 1048512800,
    1049390800, 1049552400, 1053562260, 1248552800, 2046382800, 2046382810,
    2046412800, 2046412810, 2046452800, 2046452810, 2050472820, 2050472821,
    2051442800, 2051442810,
}
EVERYBODY = {  # a common script, or one that finds the world's flag at each load of its map: every player's game pays
    1100, 1200, 3050, 3051, 3052, 3053, 3054, 4857, 4858, 30102490, 2050402600, 2053462600,
}
OWN = {  # each player picks up their own, or their own marks alone ask for it
    1400, 1401, 1402, 1403, 9820, 11053708, 11103706, 16002691, 16003762, 18000020, 18002690, 20000732, 21002600, 35003724,
    90005555, 90005570, 90005632, 90005750, 1039532600, 1042363703, 1051360734, 2046402550, 2047422550, 2048450708, 2048450710,
}
PRICE = {  # the player gives something for it
    15000713, 10010791, 1037493700, 34112150, 90005110, 40002695, 2045472695, 2050462695,
}
JOURNEY = {701, 6901, 6906}  # what a journey begins with
FOR_VISITORS = {20012146}  # no player of ours: only for whom the game itself takes for a phantom
NO_LOT = {12092800, 90005724}  # the lots they name are not in the game's data
LESSONS = {
    1700, 1703, 1704, 1705, 1706, 1720, 11002697, 11002698, 11052697, 11052698, 11102650, 11102651, 11102652,
    18002640, 18002663, 18002665, 90005100, 90005102, 1035442650, 1041362650, 1041382650, 1042362650, 1042362652,
    1042362656, 1042362660, 1042372651, 1042402650, 1042402655, 1042402657, 1043350652, 1043372650, 1044340650, 1044352650,
    1046380670, 1046380671, 1047422600, 1047422602,
}

# Rewards that exclude each other in one journey (er-port's quests-design.md 3a, B): the marks of the one side, of the other. Who
# has something of one side never gets anything of the other.
# The number before them is ours for good: two flags in players' saves, it and the next, say which side is shut. A row that goes
# takes its number with it, a new one gets the next that was never used. 400960 was Nepheli's thanks against her puppet: the
# puppet's mark, 400149, is also Dolores's, whom everybody finds who has followed Ranni.
SIDES = [
    (400940, (400323,), (400480,)),  # Millicent: against her, with her
    (400942, (400101,), (400400,)),  # with Sellen, with Jerren
    (400944, (400174,), (400175,)),  # Alexander: at his end, killed earlier
    (400946, (400590,), (400594,)),  # Leda's hunt: with Hornsent, against
    (400948, (400592, 400622, 400623), (400595, 400624, 400625)),  # with Leda, with Ansbach
    (400950, (400690,), (400692,)),  # Queelign's iris: of grace, of occultation
    (400952, (400670,), (400671,)),  # Jolan's
    (400954, (400700,), (400704,)),  # the Dragon Communion Priestess: alive, dead
    (400956, (400712,), (400714, 400711)),  # Igon: alive to the end, killed earlier ...
    (400964, (400714,), (400711,)),  # ... in the one place or in the other
    (400958, (400634,), (400636,)),  # Thiollier: as Igon
    (400962, (9504,), (130100,)),    # the Dung Eater: his rune, his puppet
]
USED_UP = {400960, 400961}
# Marks that shutting a side leaves off: the smith's copy of an ash of war asks for the first two (common 65910), the talk about
# the ending for the third.
LEFT_ALONE = {400594, 400712, 9504}
# Every lot that puts such a mark on, by its first row. All of a mark's are one side's, or the pair is wrong: a new one is an error
# here until somebody has looked at it.
PAID_BY = {
    400323: (103220, 113200), 400480: (104800,), 400101: (101010,), 400400: (104000,), 400174: (101740, 111710), 400175: (111699,),
    400590: (105900,), 400594: (105920,), 400592: (105910,), 400622: (106210,), 400623: (106210,), 400595: (105930,),
    400624: (106220,), 400625: (106230,), 400690: (106900,), 400692: (106910,), 400670: (106700,), 400671: (106710,),
    400700: (107010,), 400704: (107030,), 400712: (107110,), 400714: (107120,), 400711: (117100,), 400634: (106320,),
    400636: (106330,), 9504: (4920,), 130100: (),
}
SOLD = {130100}  # a mark of a shop's, no lot's
# A gesture's flag, by which the talks and the scripts ask whether the player has it. From the scripts, and from the talks that
# give it (each sets the flag with the gesture).
GESTURES = {
    1: 60801, 2: 60802, 3: 60803, 4: 60804, 5: 60805, 8: 60808, 9: 60809, 10: 60810, 25: 60816, 30: 60817, 40: 60818, 41: 60819,
    51: 60821, 52: 60822, 53: 60823, 54: 60824, 60: 60826, 71: 60828, 72: 60829, 73: 60830, 90: 60832, 91: 60833, 93: 60835,
    94: 60836, 95: 60837, 97: 60839, 98: 60840, 100: 60841, 101: 60842, 102: 60843, 103: 60845, 104: 60846, 105: 60847,
    106: 60848, 108: 60849, 109: 60850, 111: 60860, 112: 60861, 113: 60862, 114: 60863, 115: 60864, 116: 60865,
}
LINE = re.compile(r"^(\S+) (\d+):(\d+) \d+ \S+ (AwardItem\w*|DirectlyGivePlayerItem|AwardGesture)\(([^)]*)\)")
MARK = re.compile(r"^(\S+) (\d+):(\d+) \d+ \S+ (?:NET)?flag\+ (608\d\d)\b")


def scripts(folder):
    gives, marks = collections.defaultdict(list), collections.defaultdict(set)
    with open(os.path.join(folder, "event", "resolved.txt"), encoding="utf-8") as f:
        for line in f:
            m = LINE.match(line)
            if m:
                first = m.group(5).split(",")[0]
                kind = "gesture" if m.group(4) == "AwardGesture" else "thing" if first and not first.isdigit() else "lot"
                gives[int(m.group(2))].append((m.group(1), int(m.group(3)), kind, int(first) if first.isdigit() else first))
            m = MARK.match(line)
            if m:
                marks[(m.group(1), int(m.group(2)), int(m.group(3)))].add(int(m.group(4)))
    return gives, marks


def copies(folder):
    with open(os.path.join(folder, "event", "resolved.txt"), encoding="utf-8") as f:
        return {int(m) for line in f if " INIT 65910 " in line for m in re.findall(r"X4=(\d+)", line)}


def lots(folder):
    with open(os.path.join(folder, "param", "ItemLotParam_map.csv"), encoding="utf-8") as f:
        return {int(r["ID"]): int(r["getItemFlagId"]) for r in csv.DictReader(f)}


def rows_of(table, lot):
    out = []
    while lot in table:
        out.append(table[lot])
        lot += 1
    return out


def main():
    folder = sys.argv[1]
    gives, marks = scripts(folder)
    table = lots(folder)
    errors = []
    kinds = {"told": TOLD, "drops": DROPS, "everybody": EVERYBODY, "own": OWN, "price": PRICE, "journey": JOURNEY, "visitors": FOR_VISITORS,
             "no lot": NO_LOT, "lessons": LESSONS}
    listed = collections.Counter(e for k in kinds.values() for e in k)
    errors += ["script %d stands in two lists" % e for e, n in listed.items() if n > 1]
    errors += ["script %d gives something and stands in no list: %s" % (e, gives[e][:2]) for e in gives if e not in listed]
    errors += ["script %d gives nothing" % e for e in listed if e not in gives]
    told = collections.Counter()
    for event in sorted(TOLD):
        for name, slot, kind, what in gives.get(event, ()):
            if kind == "thing":
                errors.append("script %d gives a thing directly: there is no road for that" % event)
            if kind == "gesture":
                told["gestures"] += 1
                if what not in GESTURES:
                    errors.append("script %d gives the gesture %d, which is not in the table" % (event, what))
            if kind != "lot" or not what:
                continue
            row = rows_of(table, what)
            if row and any(row) and not all(row):
                errors.append("lot %d of script %d has rows with a mark and rows without" % (what, event))
            told["lots with a mark" if row and all(row) else "lots without a mark" if row else "no such lot"] += 1
    for event, places in gives.items():
        for name, slot, kind, what in places:
            flags = marks.get((name, event, slot), set())
            if kind == "gesture" and len(flags) == 1 and GESTURES.get(what) not in flags and event != 701:
                errors.append("gesture %s: script %d sets %s" % (what, event, sorted(flags)))
    known = set(table.values())
    in_pairs = {m for number, one, other in SIDES for m in one + other}
    errors += ["mark %d is a copy's at the smith's: into LEFT_ALONE" % m for m in sorted((copies(folder) & in_pairs) - LEFT_ALONE)]
    errors += ["mark %d of LEFT_ALONE is in no pair" % m for m in sorted(LEFT_ALONE - in_pairs)]
    numbers = [n for number, one, other in SIDES for n in (number, number + 1)]
    if len(set(numbers) | USED_UP) != len(numbers) + len(USED_UP):
        errors.append("a number of ours stands twice, or is an old one")
    errors += ["our number %d is the game's" % n for n in numbers if n in known or not 400940 <= n < 401000]
    paid = collections.defaultdict(set)
    first = 0
    for lot in sorted(table):
        first = first if lot - 1 in table else lot
        paid[table[lot]].add(first)
    for number, one, other in SIDES:
        errors += ["mark %d of a side is no lot's" % m for m in one + other if m not in known and m not in SOLD]
        errors += ["mark %d is paid by the lots %s: another story's among them?" % (m, sorted(paid[m]))
                   for m in one + other if tuple(sorted(paid[m])) != PAID_BY.get(m)]
        if len(set(one + other)) != len(one + other):
            errors.append("a mark stands on both sides of %d" % number)
        errors += ["lot %d has marks of both sides of %d" % (lot, number) for lot in table
                   if lot - 1 not in table and set(rows_of(table, lot)) & set(one) and set(rows_of(table, lot)) & set(other)]
    if len(set(GESTURES.values())) != len(GESTURES):
        errors.append("two gestures have one flag")
    for e in errors:
        print("ERROR", e)
    if errors:
        return 1

    out = ["// Generated by tools/make_er_gifts.py; do not edit.",
           "// The scripts whose gifts are told to the others."]
    for title, cells in (("constexpr uint32_t kTold[] = {", ["%d" % e for e in sorted(TOLD)]),
                         ("// {gesture, its flag}\nconstexpr Mark kMarks[] = {", ["{%d, %d}" % gf for gf in sorted(GESTURES.items())]),
                         ("// {our number, the marks of the one side, of the other}: rewards that exclude each other.\nconstexpr Sides kSides[] = {",
                          ["{%d, {%s}, {%s}}" % (number, ", ".join(map(str, one)), ", ".join(map(str, other)))
                           for number, one, other in SIDES]),
                         ("// Marks that shutting a side leaves off.\nconstexpr uint32_t kLeftAlone[] = {",
                          ["%d" % m for m in sorted(LEFT_ALONE)])):
        out.append(title)
        last = "   "
        for cell in cells:
            if len(last) + len(cell) + 2 > 125:
                out.append(last)
                last = "   "
            last += " " + cell + ","
        out += [last, "};"]
    text = "\n".join(out) + "\n"
    print("%d scripts give something: %s" % (len(gives), ", ".join("%s %d" % (k, len(v)) for k, v in kinds.items())))
    places = collections.Counter()
    for k, v in kinds.items():
        for e in v:
            places[k] += sum(1 for p in gives[e] if p[3])
    print("places:", ", ".join("%s %d" % kv for kv in places.items()))
    print("told:", ", ".join("%s %d" % kv for kv in told.items()))
    if "--check" in sys.argv:
        with open(OUT, encoding="utf-8") as f:
            same = f.read() == text
        print("gifts.inc is up to date" if same else "gifts.inc is NOT what the table gives")
        return 0 if same else 1
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print(len(TOLD), "scripts,", len(GESTURES), "gestures and", len(SIDES), "pairs")
    return 0


if __name__ == "__main__":
    sys.exit(main())
