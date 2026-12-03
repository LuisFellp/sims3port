#!/usr/bin/env python3
"""Aggregate every stub / placeholder / refusal the game reached, over the stderr logs of many runs.

usage: stub_report.py LOG [LOG...]      (e.g. run/*/err.txt run/*/*/err.txt)
Sections:
  imports  - imports with no HLE implementation ("[W][stub] name(...)" and "--stats" lines "(stub)")
  ext      - s3eExtGetHash requests answered "unavailable" (extension not provided) and the game's
             own "error loading extension: X" asserts
  slots    - extension slots that are placeholders (logged "slot N first call")
  warnings - every other distinct warning/error line, numbers normalised to '#'
"""
import re
import sys
from collections import defaultdict

imports, ext, asserts, slots, warns = (defaultdict(set) for _ in range(5))
num = re.compile(r"0x[0-9a-fA-F]+|\b\d+\b")
skip = re.compile(r"\[E\]\[emu\] (r\d|r1[0-5]|cpsr|stack|---)|\[E\]\[crash\]")
files = sys.argv[1:]
for f in files:
    try:
        lines = open(f, encoding="utf-8", errors="replace").read().splitlines()
    except OSError:
        continue
    for l in lines:
        m = re.match(r"\[W\]\[stub\] (\w[\w.]*)\(", l)
        if m:
            imports[m.group(1)].add(f)
            continue
        m = re.match(r"\[I\]\[stats\]\s+\d+\s+(\S+)\s+\(stub\)", l)
        if m:
            imports[m.group(1)].add(f)
            continue
        m = re.search(r"s3eExtGetHash\((0x[0-9a-f]+), size (-?\d+)\) -> unavailable", l)
        if m:
            ext[f"{m.group(1)} (size {m.group(2)})"].add(f)
            continue
        m = re.search(r"error loading extension: (\S+)", l)
        if m:
            asserts[m.group(1)].add(f)
            continue
        m = re.match(r"\[I\]\[(\w+)\] slot (\d+) first call", l)
        if m:
            slots[f"{m.group(1)} slot {m.group(2)}"].add(f)
            continue
        if (l.startswith("[W]") or l.startswith("[E]")) and not skip.match(l):
            warns[num.sub("#", l)[:160]].add(f)


def dump(title, d):
    print(f"== {title}: {len(d)}")
    for k in sorted(d, key=lambda k: (-len(d[k]), k)):
        print(f"  {len(d[k]):4d} run(s)  {k}")


print(f"{len(files)} log(s)")
dump("imports without HLE (generic stub, returns 0)", imports)
dump("extensions refused (s3eExtGetHash -> unavailable)", ext)
dump("game asserts 'error loading extension'", asserts)
dump("placeholder extension slots reached", slots)
dump("other warnings/errors (distinct)", warns)
