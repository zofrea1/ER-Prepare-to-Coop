#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
"""The key things that a player has once their marks are on, and by which flag they have gone: src/er/coop/lostkeys.inc.

  python tools/make_er_lostkeys.py PARAMS USES EVENTS PAYS             writes src/er/coop/lostkeys.inc
  python tools/make_er_lostkeys.py PARAMS USES EVENTS PAYS --check     says whether the file is what the game's data give

PARAMS: the folder with the game's params as .csv; USES: which script uses which flag (flag_uses.tsv); EVENTS: the event
scripts with the parameters of each start put in (resolved.txt); PAYS: what the talks take, and the flags that change with it
(talk-pays.tsv).

What such a thing's mark says is the player's own at home. So a thing is lost for certain (lostkeys.h) where its mark is on,
it is in neither the bag nor the box, and either nothing in the game takes it, or what takes it leaves a flag behind and that
is off. GONE and BELLS name those flags. The tool holds them against everything that takes a key thing in the scripts and the
talks, and fails when something does so without one of them. All others are used up without a trace: those are only counted.
Only numbers go into the file.
"""
import collections
import csv
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "src", "er", "coop", "lostkeys.inc")

KEY_LIST = {"1", "10", "11", "15"}  # goodsType: key items, crystal tears, pots, great runes (the bag's list of key things)
GOODS = 1  # lotItemCategory
SHOP_GOODS = "3"  # equipType
TEST_LOTS = range(9990000, 10000000)

# What says isConsume and is a number of the player's all the same: Memory Stones, Talisman Pouches, the pots and bottles (what
# is made in them does not take them out of the bag: 24E570 counts both).
KEPT = {10030, 10040, 9500, 9501, 9510, 2009500}
# Scripts that set a mark together with the thing, or for whom has it. Any other script that sets one makes the mark say less.
HONEST = {700, 701, 6901, 6902, 6903, 6904, 6905, 6911, 90005110, 10010792}
# The bell bearings at the Twin Maiden Husks: the first one, the last, the flag of the first one's wares.
BELLS = [(8910, 8965, 11109710), (2008900, 2008909, 11109790)]
# What is handed over or used, and each flag that says so. (The scrolls: Seluvis, Sellen, Miriel, Corhyn; he takes prayerbooks.)
GONE = {
    8111: (370,), 8121: (1035420150,), 8126: (1036499206, 1036499207), 8128: (16009327, 16009329), 8129: (16009319,),
    8131: (1043319206,), 8136: (400090, 1037429210, 1037429211), 8142: (1034509335,), 8146: (400159,),
    8148: (191,), 8149: (192,), 8150: (193,), 8151: (194,), 8152: (195,), 8153: (196,), 8154: (400033, 3383),
    8159: (400391, 1034509420), 8161: (31159202, 31159206), 8162: (1036489207, 1036489208, 1036489211, 1039519207),
    8164: (35009325, 35009326, 11109551, 11109552, 11109553, 10009714, 11109919), 8168: (16009256,), 8174: (1039399220,),
    8191: (12039161, 12039176), 8194: (10009714, 11109921), 8196: (400324,), 8222: (1039449289,),
    8850: (1034509450, 1044369244, 1037469300), 8851: (1034509451, 1044369245, 1037469301),
    8855: (1034509455, 1037469305, 11109874), 8856: (1037469306, 11109875), 8857: (1037469307, 11109876),
    8858: (1037469308, 11109877), 8859: (1037469309, 11109878), 8862: (1037469312, 11109881), 8864: (1037469314, 11109883),
    8865: (1037469315, 11109884), 8866: (1034509455, 1044369250, 1037469316),
    8975: (1050389207,), 8976: (1050389255,), 8977: (1038519257, 1042559208, 1042559209), 8980: (11109625, 1044399206, 1045399206),
    2008014: (21019310,), 2008015: (4891, 21019371),
    2008019: (2045429330, 2045429331, 2048439219, 2048439222, 2048439223, 2048439233), 2008021: (330, 20010196, 20010197),
    # The scripts that find a full number of them (1460 to 1462) switch every one of their marks on.
    9500: (6902,), 9501: (6903,), 9510: (6904,),
}
# Old saves put right: the marks are changed with the things.
PUT_RIGHT = {6901, 6911}
# A statue that takes a crystal tear for a blessing: it stands nowhere in the game.
NOWHERE = {"t000002006", "t000002012"}


def table(folder, name):
    with open(os.path.join(folder, name + ".csv"), encoding="utf-8") as f:
        return list(csv.DictReader(f))


def gone_of(goods):
    for first, last, flag in BELLS:
        if first <= goods <= last:
            return (flag + goods - first,)
    return GONE.get(goods, ())


def takers(events, pays, keys):
    """goods -> [who takes it, the flags that change with it]; None: a script, whose flags GONE names by hand"""
    out = collections.defaultdict(list)
    with open(events, encoding="utf-8") as f:
        for line in f:
            m = re.search(r"^(\S+) (\d+)\S* .*RemoveItemFromPlayer\(Goods,(\d+),", line)
            if m and int(m.group(3)) in keys and int(m.group(2)) not in PUT_RIGHT:
                out[int(m.group(3))].append((m.group(2), None))
    with open(pays, encoding="utf-8") as f:
        for x in csv.DictReader(f, delimiter="\t"):
            if x["kind"] == "3" and int(x["thing"]) in keys and x["talk"] not in NOWHERE:
                flags = {int(n) for n in (x["flags"] + " " + x["sometimes"]).split() if not n.startswith("-")}
                out[int(x["thing"])].append((x["talk"], flags if int(x["runs"]) else set()))
    return out


def make(params, uses, events, pays):
    goods = {int(x["ID"]): x for x in table(params, "EquipParamGoods") if x["goodsType"] in KEY_LIST and x["Name"]}
    marks = collections.defaultdict(dict)  # goods -> {mark: (lot, 1 the map's or 2 the enemies')}, a shop's: (0, 0)
    for number, name in ((1, "ItemLotParam_map"), (2, "ItemLotParam_enemy")):
        for x in table(params, name):
            for i in range(1, 9):
                thing = int(x["lotItemId0%d" % i])
                if int(x["lotItemCategory0%d" % i]) != GOODS or thing not in goods or int(x["ID"]) in TEST_LOTS:
                    continue
                mark = int(x.get("getItemFlagId0%d" % i) or 0) or int(x["getItemFlagId"])
                if mark > 0:
                    marks[thing].setdefault(mark, (int(x["ID"]), number))
    for x in table(params, "ShopLineupParam"):
        thing, mark, stock = int(x["equipId"]), int(x["eventFlag_forStock"]), int(x["sellQuantity"])
        if x["equipType"] == SHOP_GOODS and thing in goods and mark > 0 and stock > 0:
            # How many are sold stands in as many flags as the number needs: one for each that is on is never too many.
            for i in range(stock.bit_length()):
                marks[thing].setdefault(mark + i, (0, 0))
    with open(uses, encoding="utf-8") as f:
        for line in f:
            p = line.rstrip("\n").split("\t")
            if p[1].startswith("local") and not p[1].startswith("local-") and p[4].isdigit() and int(p[4]) not in HONEST:
                for of in marks.values():
                    of.pop(int(p[0]), None)
    material = {int(x["materialId0%d" % i]) for x in table(params, "EquipMtrlSetParam") for i in range(1, 7)
                if x["materialCate0%d" % i] == "4"}
    taken = takers(events, pays, goods)

    sure, unsure = [], []
    for thing in sorted(marks):
        if not marks[thing]:
            continue
        gone = gone_of(thing)
        silent = [who for who, flags in taken[thing] if not gone or flags is not None and not flags & set(gone)]
        used_up = goods[thing]["isConsume"] == "1" and thing not in KEPT or thing in material
        if gone and silent:
            raise SystemExit("%d: %s take(s) it, and none of its flags changes" % (thing, ", ".join(silent)))
        (unsure if silent or used_up else sure).append(thing)
    for thing in GONE:
        if thing not in sure:
            raise SystemExit("%d stands in GONE, and is not among the certain ones" % thing)

    # A new journey takes the story's things out of the bag, and clears every mark but these.
    kept = [t for t in sure if goods[t]["isRemoveItem_forGameClear"] == "1"
            and any(6000 <= m < 7000 or 60000 <= m < 70000 for m in marks[t])]
    if kept:
        raise SystemExit("a new journey takes %s and leaves the mark on" % kept)

    flags, rows = [], {}
    for thing in sure + unsure:
        gone = gone_of(thing) if thing in sure else ()
        rows[thing] = "{%d, %d, %d, %d, %d}" % (thing, int(goods[thing]["maxNum"]), len(flags), len(marks[thing]), len(gone))
        flags += ["{%d, %d, %d}" % (mark, *marks[thing][mark]) for mark in sorted(marks[thing])]
        flags += ["{%d, 0, 0}" % f for f in gone]
    print("lost key things: %d that are certain, %d that are used up, %d flags" % (len(sure), len(unsure), len(flags)))
    text = ["// Generated by tools/make_er_lostkeys.py; do not edit.",
            "// {flag, the lot that gives the thing with this mark, 1: ItemLotParam_map, 2: _enemy; 0: no lot}"]
    text += wrap("constexpr Flag kFlags[] = {", flags)
    text += ["// {the thing, the most of it that one can have, its first flag, how many are marks, how many say that it is gone}"]
    text += wrap("constexpr Thing kSure[] = {", [rows[t] for t in sure])
    text += ["// Those that are used up."]
    text += wrap("constexpr Thing kUsedUp[] = {", [rows[t] for t in unsure])
    return "\n".join(text) + "\n"


def wrap(head, items):
    lines, line = [head], "   "
    for x in items:
        if len(line) + len(x) + 2 > 125:
            lines.append(line)
            line = "   "
        line += " " + x + ","
    return lines + [line, "};"]


def main():
    if len(sys.argv) not in (5, 6):
        raise SystemExit(__doc__)
    text = make(*sys.argv[1:5])
    if sys.argv[5:] == ["--check"]:
        same = os.path.exists(OUT) and open(OUT, encoding="utf-8").read() == text
        print("lostkeys.inc is %s" % ("up to date" if same else "NOT what the game's data give"))
        sys.exit(0 if same else 1)
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


if __name__ == "__main__":
    main()
