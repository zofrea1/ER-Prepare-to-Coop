#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
"""Every place where an event script takes something from a player, and what it sets for it: src/er/coop/takes.inc.

  python tools/make_er_takes.py EVENTS     writes src/er/coop/takes.inc
  python tools/make_er_takes.py EVENTS --check     says whether the file is what the scripts give

EVENTS: the folder with all.txt (all event files as text) and resolved.txt (the same with the parameters of each start put in).

The item is gone from the player for good, in whatever world that was. So what a guest pays into the host's world goes home
with the guest, or it is not taken (homerules.h). This tool fails when a script takes something and neither holds:
  - the script runs for the host alone, or writes nothing that travels (eventlists.cpp, kHostsWorld and kOwnMarks); or
  - every lasting flag that it sets in the same run, the world's or the player's own, can go home, and none of them is set
    without the payment; or
  - it sets none of the world's, and stands below with what the player has for it.
Only numbers go into the file.
"""
import collections
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
COOP = os.path.join(ROOT, "src", "er", "coop")
OUT = os.path.join(COOP, "takes.inc")
WORLD = {1: "stays", 2: "deed", 3: "witnessed", 4: "step", 12: "host"}  # flagtable.h, enum Group: lasting, and the world's
OWN = 6
GOES_HOME = {2, OWN}

# A payment that belongs to somebody's story: at home it means nothing, or harm, where that person stands elsewhere. The guest
# can only pay where the person stands alike in both worlds (ownworld.cpp).
STORY = {1035422150: 3740}  # the ring for Ranni
# Those that change nothing in the world: what the player has for it, and by which mark of their own it comes once.
EXCHANGES = {
    3050: "one thing for another, both the player's",
    3051: "one thing for another, both the player's",
    10010791: "the lot 100330, once by its own flag 400033",
    1037493700: "the lot 100330, once by its own flag 400033",
    15000713: "the lot 103240, once by its own flag 400324",
    1040532700: "a while with the effect 15",
    90005110: "the great rune restored, once by its own flag (191 to 196)",
    40002690: "another weapon", 40002695: "another weapon",
    2045472690: "another weapon", 2045472695: "another weapon",
    2050462690: "another weapon", 2050462695: "another weapon",
}
# Set and cleared again within the scene of the payment: which clothes it shows.
SCENE = set(range(780000, 780010))


def event_list(name):
    src = open(os.path.join(COOP, "eventlists.cpp"), encoding="utf-8").read()
    body = re.sub(r"//[^\n]*", "", re.search(name + r"\[\] = \{(.*?)\};", src, re.S).group(1))
    return {int(x) for x in re.findall(r"\d+", body)}


def groups():
    out = {}
    for first, n, kind in re.findall(r"\{(\d+),(\d+),(\d+)\}", open(os.path.join(COOP, "flagtable.inc"), encoding="utf-8").read()):
        for f in range(int(first), int(first) + int(n)):
            out[f] = int(kind) & 0x7F
    return out


def read(folder):
    """(map, event) -> {line: label}; (map, event:slot) -> {line: text}, without what this start never runs"""
    labels, scripts = collections.defaultdict(dict), collections.defaultdict(dict)
    with open(os.path.join(folder, "all.txt"), encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.match(r"(\S+) (\d+) (\d+)\s+1014\[(\d+)\]", line)
            if m:
                labels[m.group(1), int(m.group(2))][int(m.group(3))] = int(m.group(4))
    with open(os.path.join(folder, "resolved.txt"), encoding="utf-8") as f:
        for line in f:
            p = line.rstrip("\n").split(" ", 4)
            if len(p) == 5 and p[1].split(":")[0].isdigit():
                scripts[p[0], p[1]][int(p[2])] = "" if p[3] == "-" else p[4].split(" ##")[0]
    return labels, scripts


def follow(lines, labels):
    """line -> where it can go on; END: the run is over"""
    end = max(list(lines) + list(labels)) + 1
    go = {}
    for i in range(end):
        t = lines.get(i, "")
        to = {i + 1}
        m = re.match(r"(Skip|Goto|End)(If\w*|Unconditionally)\((?:Label)?(\w+)", t)
        if m:
            kind, how, arg = m.groups()
            if kind == "Skip":
                there = i + 1 + int(arg)
            elif kind == "Goto":
                there = min((j for j, n in labels.items() if j > i and n == int(arg)), default=end)
            else:
                there = end
            to = {there} if how == "Unconditionally" else {i + 1, there}
        go[i] = {min(x, end) for x in to}
    go[end] = set()
    return go, end


def reach(go, start, without=()):
    seen, todo = set(), [start]
    while todo:
        for j in go[todo.pop()]:
            if j not in seen and j not in without:
                seen.add(j)
                todo.append(j)
    return seen


def bought(lines, labels, group):
    """What a script takes, the lasting flags that belong to it, and those that can also be set without it."""
    go, end = follow(lines, labels)
    goods, pays, writes = set(), set(), []
    for i, t in lines.items():
        m = re.match(r"RemoveItemFromPlayer\((\w+),(\d+),", t)
        if m:
            goods.add((m.group(1), int(m.group(2))))
            pays.add(i)
        m = re.match(r"(?:NET)?flag([+-]) (\d+)$", t)
        if m:
            writes.append((i, int(m.group(2))))
        m = re.match(r"(?:NET)?flags([+-]) (\d+)\.\.(\d+)$", t)
        if m:
            writes += [(i, f) for f in range(int(m.group(2)), int(m.group(3)) + 1)]
    for i, t in lines.items():  # the same thing given back: that belongs to it too
        m = re.match(r"DirectlyGivePlayerItem\((\w+),(\d+),", t)
        if m and (m.group(1), int(m.group(2))) in goods:
            pays.add(i)
    flags, free = set(), set()
    for i, f in writes:
        if group.get(f) != OWN and group.get(f) not in WORLD or f in SCENE:
            continue
        if not (any(i in reach(go, p) for p in pays) or pays & reach(go, i)):
            continue
        flags.add(f)
        if (i in reach(go, 0, pays) or i == 0) and end in reach(go, i, pays):
            free.add(f)
    return goods, flags, free


def table(folder):
    group, host, own = groups(), event_list("kHostsWorld"), event_list("kOwnMarks")
    labels, scripts = read(folder)
    if len(scripts) < 10000 or len(labels) < 100:
        sys.exit("the event files are not what they were")
    rows, bad, nothing, seen, places, lists = set(), [], set(), set(), 0, set()
    for (where, slot), lines in sorted(scripts.items()):
        if not any(t.startswith("RemoveItemFromPlayer(") for t in lines.values()):
            continue
        event = int(slot.split(":")[0])
        places += 1
        seen.add(event)
        if event in host or event in own:
            lists.add(event)
            continue
        goods, flags, free = bought(lines, labels.get((where, event), {}), group)
        name = "%s %d takes %s" % (where, event, ", ".join("%s %d" % x for x in sorted(goods)[:3]))
        if not any(group[f] in WORLD for f in flags):
            nothing.add(event)
            if event not in EXCHANGES:
                bad.append(name + " and sets nothing lasting in the world: what does the player have for it?")
        for f in sorted(flags):
            if group[f] not in GOES_HOME:
                bad.append("%s and sets %d, which does not go home (%s)" % (name, f, WORLD[group[f]]))
            if f in free:
                bad.append("%s, but can set %d without that" % (name, f))
            rows.add((f, event))
    bad += ["%d is no exchange any more" % e for e in sorted(set(EXCHANGES) - nothing)]
    bad += ["%d takes nothing any more" % e for e in sorted(set(STORY) - {e for _, e in rows})]
    print("%d places in %d scripts: %d of the host's alone or without a trace, %d exchanges, %d flags are paid for"
          % (places, len(seen), len(lists), len(nothing), len(rows)))
    for b in bad:
        print("ERROR: " + b)
    if bad:
        sys.exit(1)
    return sorted(rows)


def text(rows):
    out = ["// Generated by tools/make_er_takes.py; do not edit.",
           "// kBought: {flag, the script that takes something from the player for it}; kStoryPays: {script, whose story}."]
    for name, items in (("Bought kBought", rows), ("StoryPay kStoryPays", sorted(STORY.items()))):
        out.append("constexpr %s[] = {" % name)
        line = "   "
        for a, b in items:
            item = " {%d, %d}," % (a, b)
            if len(line) + len(item) > 126:
                out.append(line)
                line = "   "
            line += item
        out += [line, "};"]
    return "\n".join(out) + "\n"


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    new = text(table(sys.argv[1]))
    if len(sys.argv) == 3:
        same = open(OUT, encoding="utf-8").read() == new
        print("takes.inc is " + ("up to date" if same else "NOT what the scripts give"))
        return 0 if same else 1
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(new)
    print("wrote", OUT, len(new), "bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
