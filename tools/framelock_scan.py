#!/usr/bin/env python3
"""Find game state that advances per frame instead of per millisecond (NOTES.md "Meta 144 FPS").

One run, one heap layout: three memory dumps at a low frame cap (A0,A1,A2) and three after switching to
a high cap with T@fpsN (B0,B1,B2), all GAP ms apart. For every aligned int32/float32 word:
  - it must advance linearly in each phase (same rate in both intervals of the phase, +-15 %), which
    keeps accumulators/counters and drops oscillating state (rotations, animation phases);
  - time-based state keeps its rate per ms across the phases; frame-based state's rate grows with the
    FPS ratio. Reported: words whose rate ratio is within 25 % of the FPS ratio, grouped by 64-byte block,
    plus (for contrast) the number of linear words whose rate stayed ~1x.
usage: framelock_scan.py OUTDIR [--scene house|cas|town] [--lo 60] [--hi 0] [--gap 5000] [--keep]
       [--analyze-only]
"""
import argparse
import glob
import os
import re
import shutil
import subprocess
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from bench_scenes import SCENES  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--scene", default="house")
    ap.add_argument("--lo", type=int, default=60)
    ap.add_argument("--hi", type=int, default=0)
    ap.add_argument("--gap", type=int, default=5000)
    ap.add_argument("--keep", action="store_true", help="keep the dumps (~3 GB)")
    ap.add_argument("--analyze-only", action="store_true")
    a = ap.parse_args()
    save, taps, sw = SCENES[a.scene]
    g = a.gap
    ta = [sw + 2000 + k * g for k in range(3)]
    tb = [ta[2] + 3000 + k * g for k in range(3)]
    if not a.analyze_only:
        if os.path.exists(a.out):
            shutil.rmtree(a.out)
        shutil.copytree(os.path.join(ROOT, save), os.path.join(a.out, "saves"))
        spec = ";".join([taps, f"{sw}@fps{a.lo}"] + [f"{x}@memdump" for x in ta] +
                        [f"{ta[2] + 500}@fps{a.hi}"] + [f"{x}@memdump" for x in tb])
        env = dict(os.environ, S3E_MUTE="1", S3E_AUTOTAP_QUIET="1", S3E_RUN_MS=str(tb[2] + 3000))
        with open(os.path.join(a.out, "err.txt"), "w") as err:
            subprocess.run([os.path.join(ROOT, "build", "RelWithDebInfo", "sims3port.exe"), "--game", ROOT,
                            "--save", "saves", "--autotap", spec], cwd=a.out, env=env, stderr=err,
                           stdout=subprocess.DEVNULL, timeout=tb[2] / 1000 + 120)
    log = open(os.path.join(a.out, "err.txt"), errors="replace").read()
    marks = {int(m[1]): (int(m[2]), int(m[3])) for m in
             re.finditer(r"autotap memdump (\d+) frame (\d+) ticks (\d+)", log)}
    T = ta + tb
    fr = [marks[x][0] for x in T]
    ms = [marks[x][1] for x in T]
    fps1 = (fr[2] - fr[0]) * 1000 / (ms[2] - ms[0])
    fps2 = (fr[5] - fr[3]) * 1000 / (ms[5] - ms[3])
    R = fps2 / fps1
    head = f"fps {fps1:.1f} -> {fps2:.1f} (ratio {R:.2f}); dump times (ms) {[m - ms[0] for m in ms]}"
    print(head)
    hits, n_time = [], 0
    for path in sorted(glob.glob(os.path.join(a.out, f"mem{T[0]}_*.bin"))):
        base = int(path.rsplit("_", 1)[1][:-4], 16)
        raw = [np.fromfile(os.path.join(a.out, f"mem{x}_{base:08x}.bin"), dtype="<i4") for x in T]
        for kind in ("i", "f"):
            with np.errstate(all="ignore"):
                v = [r.astype(np.float64) if kind == "i" else r.view("<f4").astype(np.float64) for r in raw]
                r_ = [(v[k + 1] - v[k]) / (ms[k + 1] - ms[k]) for k in (0, 1, 3, 4)]  # rates per ms
                ok = np.ones(len(v[0]), bool)
                for x in v:
                    ok &= np.isfinite(x) & (np.abs(x) < (1 << 24 if kind == "i" else 1e7))
                for x in r_:
                    ok &= x != 0
                lin1 = np.abs(r_[0] - r_[1]) <= 0.15 * np.abs(r_[0])
                lin2 = np.abs(r_[2] - r_[3]) <= 0.15 * np.abs(r_[2])
                ok &= lin1 & lin2 & (np.sign(r_[0]) == np.sign(r_[2]))
                rate1, rate2 = (r_[0] + r_[1]) / 2, (r_[2] + r_[3]) / 2
                q = np.where(ok, rate2 / np.where(ok, rate1, 1), 0)
            n_time += int(np.count_nonzero(ok & (q > 0.85) & (q < 1.15)))
            sel = np.nonzero(ok & (q > R * 0.75) & (q < R * 1.25))[0]
            for i in sel:
                hits.append((base + 4 * int(i), kind, [float(x[i]) for x in v], float(q[i]),
                             float(rate1[i]) * 1000 / fps1))
    blocks = {}
    for h in hits:
        blocks.setdefault(h[0] & ~63, []).append(h)
    lines = [head, f"frame-based (rate x{R:.2f}): {len(hits)} words in {len(blocks)} 64-byte blocks; "
             f"time-based (rate x1): {n_time} words", ""]
    for blk, hs in sorted(blocks.items()):
        for addr, kind, vals, q, step in hs:
            lines.append(f"0x{addr:08x} {kind} ratio {q:5.2f} step/frame {step:12.5g}  values "
                         + " ".join(f"{x:.6g}" for x in vals))
        lines.append("")
    open(os.path.join(a.out, "framelock.txt"), "w").write("\n".join(lines))
    print("\n".join(lines[:100]))
    if not a.keep:
        for p in glob.glob(os.path.join(a.out, "mem*.bin")):
            os.remove(p)


if __name__ == "__main__":
    sys.exit(main())
