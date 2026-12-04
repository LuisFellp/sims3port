#!/usr/bin/env python3
"""Find game state that advances per frame instead of per millisecond (NOTES.md "Meta 144 FPS").

One run, one heap layout: memory dumps A,B at a low frame cap and C,D after switching to a high cap
(T@fpsN), with the same wall-clock gap. For every aligned int32/float32 word the rate of change per
ms is compared: time-based state keeps its rate, frame-based state speeds up by the FPS ratio.
Reported: words whose rate ratio is within 25 % of the FPS ratio (and not ~1), grouped by 64-byte block.
usage: framelock_scan.py OUTDIR [--scene house|cas|town] [--lo 60] [--hi 0] [--gap 10000] [--keep]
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
    ap.add_argument("--gap", type=int, default=10000)
    ap.add_argument("--keep", action="store_true", help="keep the dumps (~2 GB)")
    ap.add_argument("--analyze-only", action="store_true")
    a = ap.parse_args()
    save, taps, sw = SCENES[a.scene]
    t = [sw + 2000, sw + 2000 + a.gap, sw + 5000 + a.gap, sw + 5000 + 2 * a.gap]
    if not a.analyze_only:
        if os.path.exists(a.out):
            shutil.rmtree(a.out)
        shutil.copytree(os.path.join(ROOT, save), os.path.join(a.out, "saves"))
        spec = f"{taps};{sw}@fps{a.lo};{t[0]}@memdump;{t[1]}@memdump;{t[1] + 500}@fps{a.hi};" \
               f"{t[2]}@memdump;{t[3]}@memdump"
        env = dict(os.environ, S3E_MUTE="1", S3E_AUTOTAP_QUIET="1", S3E_RUN_MS=str(t[3] + 3000))
        with open(os.path.join(a.out, "err.txt"), "w") as err:
            subprocess.run([os.path.join(ROOT, "build", "RelWithDebInfo", "sims3port.exe"), "--game", ROOT,
                            "--save", "saves", "--autotap", spec], cwd=a.out, env=env, stderr=err,
                           stdout=subprocess.DEVNULL, timeout=t[3] / 1000 + 120)
    log = open(os.path.join(a.out, "err.txt"), errors="replace").read()
    marks = {int(m[1]): (int(m[2]), int(m[3])) for m in
             re.finditer(r"autotap memdump (\d+) frame (\d+) ticks (\d+)", log)}
    (fa, ta), (fb, tb), (fc, tc), (fd, td) = (marks[x] for x in t)
    fps1, fps2 = (fb - fa) * 1000 / (tb - ta), (fd - fc) * 1000 / (td - tc)
    R = fps2 / fps1
    print(f"fps {fps1:.1f} -> {fps2:.1f} (ratio {R:.2f}); gaps {tb - ta} / {td - tc} ms")
    hits = []
    for path in sorted(glob.glob(os.path.join(a.out, f"mem{t[0]}_*.bin"))):
        base = int(path.rsplit("_", 1)[1][:-4], 16)
        raw = [np.fromfile(os.path.join(a.out, f"mem{x}_{base:08x}.bin"), dtype="<i4") for x in t]
        for kind in ("i", "f"):
            if kind == "i":
                v = [r.astype(np.float64) for r in raw]
            else:
                v = [r.view("<f4").astype(np.float64) for r in raw]
            d1 = (v[1] - v[0]) / (tb - ta)
            d2 = (v[3] - v[2]) / (td - tc)
            with np.errstate(all="ignore"):
                ok = np.isfinite(d1) & np.isfinite(d2) & (d1 != 0) & (np.sign(d1) == np.sign(d2))
                if kind == "f":
                    ok &= (np.abs(v[0]) < 1e7) & (np.abs(v[0]) > 1e-6) | (v[0] == 0)
                    ok &= np.abs(v[3]) < 1e7
                else:
                    ok &= np.abs(raw[3] - raw[0]) < 1 << 24  # skip pointers / hashes
                q = np.where(ok, d2 / d1, 0)
            sel = np.nonzero(ok & (q > R * 0.8) & (q < R * 1.25) & (abs(R - 1) > 0.5))[0]
            for i in sel:
                hits.append((base + 4 * int(i), kind, [float(x[i]) for x in v], float(q[i]),
                             float(d1[i]) * 1000 / fps1))  # last = step per frame at the low cap
    blocks = {}
    for h in hits:
        blocks.setdefault(h[0] & ~63, []).append(h)
    lines = [f"fps {fps1:.1f} -> {fps2:.1f} ratio {R:.2f}; {len(hits)} words in {len(blocks)} 64-byte blocks", ""]
    for blk, hs in sorted(blocks.items()):
        for addr, kind, vals, q, step in hs:
            lines.append(f"0x{addr:08x} {kind} ratio {q:5.2f} step/frame {step:12.5g}  values "
                         + " ".join(f"{x:.6g}" for x in vals))
        lines.append("")
    open(os.path.join(a.out, "framelock.txt"), "w").write("\n".join(lines))
    print("\n".join(lines[:80]))
    if not a.keep:
        for p in glob.glob(os.path.join(a.out, "mem*.bin")):
            os.remove(p)


if __name__ == "__main__":
    sys.exit(main())
