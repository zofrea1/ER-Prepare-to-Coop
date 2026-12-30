#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
"""What falls once where somebody dies who never comes back: src/er/coop/leavings.inc.

  python tools/make_er_leavings.py ERDATA             writes src/er/coop/leavings.inc
  python tools/make_er_leavings.py ERDATA --check     says whether the file is what the scripts give
  python tools/make_er_leavings.py ERDATA --others    every other character that carries a lot with a mark, for reading

ERDATA: the folder with event/resolved.txt (every script with the parameters of each start put in), map/all_enemies.tsv and
param/ItemLotParam_*.csv, NpcParam.csv.

A character lies dead for good when a script writes a lasting flag at its death and takes it away at every later load: the
story's people (90005702; Patches has two events of his own as a boss) and some enemies (90005300, 90005301). For each of them:
the flag, the event and the map that write it, and the lot that the character carries: of an enemy's lot the row from which on
every row has a mark, which is where the rows end that are rolled by chance. This tool fails when two characters of one map with
one flag carry different lots and STANDS does not say which of them is there.
Only numbers go into the file.
"""
import collections
import csv
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "src", "er", "coop", "leavings.inc")

# Event: which of its parameters name the character and the flag that says it is dead.
KILLS = {90005702: (0, 4), 90005300: (4, 0), 90005301: (4, 0)}
# (Event, character, flag): the same, written out in the event.
BOSSES = [(31003706, 31000800, 3683), (31003716, 31000850, 3683)]
# One person in two places of a map, at two points of their story: the step that is on, or off (below 0), when it is this one
# who dies. From the events that let them stand there: 1039443710, 1039443711, 15000710, 15000711.
STANDS = {1039440710: 3450, 1039440711: -3450, 15000700: 4190, 15000703: -4190}

INIT = re.compile(r"^(\S+) \d+:\d+ \d+ \S+ INITC? (\d+) slot\d+\(([^)]*)\)")


def table(folder, name):
    with open(os.path.join(folder, "param", name + ".csv"), encoding="utf-8-sig") as f:
        return {int(r["ID"]): r for r in csv.DictReader(f)}


class Data:
    def __init__(self, folder):
        self.lots = {t: table(folder, "ItemLotParam_" + t) for t in ("map", "enemy")}
        self.npc = table(folder, "NpcParam")
        self.placed = collections.defaultdict(list)  # (map, entity)
        self.all = []
        with open(os.path.join(folder, "map", "all_enemies.tsv"), encoding="utf-8") as f:
            for r in csv.DictReader(f, delimiter="\t"):
                self.all.append(r)
                if r["entity_id"]:
                    self.placed[(r["map"], int(r["entity_id"]))].append(r)
        self.starts, self.bosses = [], []
        with open(os.path.join(folder, "event", "resolved.txt"), encoding="utf-8") as f:
            for line in f:
                m = INIT.match(line)
                if m and int(m.group(2)) in KILLS:
                    x = dict((int(a), int(b)) for a, b in re.findall(r"X(\d+)=(-?\d+)", m.group(3)))
                    chr_, flag = KILLS[int(m.group(2))]
                    self.starts.append((int(m.group(2)), m.group(1), x[chr_], x[flag]))
                for event, chr_, flag in BOSSES:
                    m = re.match(r"(\S+) %d:\d+ \d+ \S+ NETflag\+ %d\b" % (event, flag), line) if str(event) in line else None
                    if m:
                        self.bosses.append((event, m.group(1), chr_, flag))
        if len(self.bosses) != len(BOSSES):
            sys.exit("the bosses' events are not as BOSSES says: %s" % self.bosses)

    def carried(self, row):
        """The lot of one placed character: (table, row, mark), or None: nothing with a mark that falls for certain."""
        npc = self.npc.get(int(row["npc_param"] or 0))
        if not npc:
            return None
        enemy, world = int(npc["itemLotId_enemy"]), int(npc["itemLotId_map"])
        name, lot = ("enemy", enemy) if enemy >= 0 else ("map", world)
        rows, i = [], lot
        while i in self.lots[name]:
            rows.append(self.lots[name][i])
            i += 1
        while rows and any(int(r["getItemFlagId"]) == 0 for r in rows):
            rows.pop(0)
        if not rows:
            return None
        for r in rows:  # a certain thing: one that has no "nothing" beside it
            if any(int(r["lotItemBasePoint%02d" % k]) and not int(r["lotItemId%02d" % k]) for k in range(1, 9)):
                sys.exit("lot %s has a mark and is rolled by chance" % r["ID"])
        return name, int(rows[0]["ID"]), int(rows[0]["getItemFlagId"])


def number(map_name):
    a, b, c, d = (int(x) for x in map_name[1:].split("_"))
    return a << 24 | b << 16 | c << 8 | d


def main():
    data = Data(sys.argv[1])
    found, of = collections.defaultdict(set), {}
    for event, m, chr_, flag in data.starts + data.bosses:
        for row in data.placed.get((m, chr_), []):
            lot = data.carried(row)
            if lot:
                found[(flag, event, m)].add((lot, STANDS.get(chr_, 0)))
                of[(m, chr_)] = lot
    if "--others" in sys.argv:
        for r in data.all:
            lot = data.carried(r)
            if lot and (r["map"], int(r["entity_id"] or 0)) not in of:
                npc = data.npc[int(r["npc_param"])]
                print(r["map"], r["entity_id"] or "-", r["entity_groups"] or "-", r["npc_param_name"], *lot,
                      "" if npc["disableRespawn"] == "0" else "never comes back")
        return
    out = ["// Generated by tools/make_er_leavings.py; do not edit.",
           "// {the flag that says that somebody is dead, the event and the map that write it, the step of their story that is on, or off",
           "// (below 0), when it is this one, the lot, whose table}. The first row of the lot that always falls."]
    lines = []
    for (flag, event, m), lots in sorted(found.items()):
        if len({lot for lot, _ in lots}) > 1 and any(not s for _, s in lots):
            sys.exit("flag %d, event %d in %s: which of these falls? %s" % (flag, event, m, sorted(lots)))
        if len({lot for lot, _ in lots}) == 1:
            lots = {(next(iter(lots))[0], 0)}
        for (name, lot, _), stands in sorted(lots):
            lines.append("{%d, %d, 0x%08X, %d, %d, Table::%s}," % (flag, event, number(m), stands, lot, "Map" if name == "map" else "Enemy"))
    out.append("constexpr Kill kKills[] = {")
    for i in range(0, len(lines), 2):
        out.append("    " + " ".join(lines[i:i + 2]))
    out.append("};")
    text = "\n".join(out) + "\n"
    if "--check" in sys.argv:
        have = open(OUT, encoding="utf-8").read() if os.path.exists(OUT) else ""
        print("leavings.inc: %s" % ("as the scripts give it" if have == text else "NOT what the scripts give"))
        sys.exit(have != text)
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("leavings.inc: %d kills, %d of them by enemies' lots" % (len(lines), sum("Enemy}" in x for x in lines)))


if __name__ == "__main__":
    main()
