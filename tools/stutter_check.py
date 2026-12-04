#!/usr/bin/env python3
"""Hitches and memory from S3E_PERF_LOG files (NOTES.md "Plano da fase futura", phase B criteria).

  stutter_check.py RUN_DIR [RUN_DIR ...] [--from 30]

For each perf.csv under the given dirs (0.5 s rows): rows whose worst frame is over 33 ms after --from
seconds (default 30: past the loading screens of bench_scenes.py runs), the worst frame, and the
peak working set (ws_mb).
"""
import argparse
import csv
import glob
import os


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dirs", nargs="+")
    ap.add_argument("--from", dest="t0", type=float, default=30.0)
    a = ap.parse_args()
    print("| run | rows | rows > 33 ms | worst ms | at s | peak MB |")
    print("|---|---|---|---|---|---|")
    for d in a.dirs:
        for p in sorted(glob.glob(os.path.join(d, "**", "perf.csv"), recursive=True)):
            rows = list(csv.DictReader(open(p)))
            late = [r for r in rows if float(r["t_s"]) >= a.t0]
            if not late:
                continue
            worst = max(late, key=lambda r: float(r["frame_max_ms"]))
            hitches = sum(1 for r in late if float(r["frame_max_ms"]) > 33.0)
            peak = max(float(r["ws_mb"]) for r in rows)
            print(f"| {os.path.relpath(os.path.dirname(p))} | {len(late)} | {hitches} | "
                  f"{float(worst['frame_max_ms']):.1f} | {float(worst['t_s']):.1f} | {peak:.0f} |")


if __name__ == "__main__":
    main()
