#!/usr/bin/env python3
"""Anti-aliasing cost and image comparison (NOTES.md "Anti-aliasing").

For each --aa mode: bench_scenes.py at 2560x1440, uncapped, (a) with vsync (does it hold the monitor
rate?) and (b) without vsync (S3E_VSYNC=0: real cost per frame). Surface-size screenshots
(S3E_SHOT_SURFACE=1) of each scene are cut into a crop sheet: rows = modes, columns = scenes.
usage: aa_compare.py OUTDIR [--modes off,msaa2,msaa4,msaa8,ssaa2,ssaa4] [--scenes house,cas]
       [--vsync-scenes house] [--crop X,Y,W,H]
"""
import argparse
import os
import subprocess
import sys

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SHOT_T = {"cas": 63000, "house": 57000, "town": 77000}  # bench_scenes: switch time + 17 s


def bench(out, scenes, env):
    cmd = [sys.executable, "-I", os.path.join(ROOT, "tools", "bench_scenes.py"), out, "--fps", "0",
           "--scenes", scenes, "--tapscale", "2"]
    for kv in env:
        cmd += ["--env", kv]
    subprocess.run(cmd + ["--", "--size", "2560x1440"], check=True, stdout=subprocess.DEVNULL)
    rows = [l for l in open(os.path.join(out, "summary.md")).read().splitlines() if l.startswith("| ") and
            not l.startswith("| cena")]
    return rows


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--modes", default="off,msaa2,msaa4,msaa8,ssaa2,ssaa4")
    ap.add_argument("--scenes", default="house,cas")
    ap.add_argument("--vsync-scenes", default="house")
    ap.add_argument("--crop", default="1000,560,560,315")
    a = ap.parse_args()
    modes = a.modes.split(",")
    scenes = a.scenes.split(",")
    lines = ["| aa | vsync | cena | fps | frame | p99 | arm | gl | present | swap |", "|" + "---|" * 10]
    for m in modes:
        for vs, sc in (("off", a.scenes), ("on", a.vsync_scenes)):
            if not sc:
                continue
            env = [f"S3E_AA={m}", "S3E_SHOT_SURFACE=1"] + (["S3E_VSYNC=0"] if vs == "off" else [])
            for r in bench(os.path.join(a.out, f"{m}_vsync{vs}"), sc, env):
                c = [x.strip() for x in r.strip("|").split("|")]
                # bench columns: cena cap fps frame p99 arm float gl hle present swap cap yield exits draws
                lines.append(f"| {m} | {vs} | {c[0]} | {c[2]} | {c[3]} | {c[4]} | {c[5]} | {c[7]} | {c[9]} | {c[10]} |")
                print(lines[-1], flush=True)
    x, y, w, h = map(int, a.crop.split(","))
    z = 2  # crops shown at 2x, nearest neighbour: the pixels themselves
    sheet = Image.new("RGB", (w * z * len(scenes), (h * z + 24) * len(modes)), "white")
    d = ImageDraw.Draw(sheet)
    for i, m in enumerate(modes):
        for j, s in enumerate(scenes):
            p = os.path.join(a.out, f"{m}_vsyncoff", f"{s}_fps0", f"tap{SHOT_T[s]}_after.bmp")
            if os.path.exists(p):
                im = Image.open(p).convert("RGB").crop((x, y, x + w, y + h)).resize((w * z, h * z), Image.NEAREST)
                sheet.paste(im, (j * w * z, i * (h * z + 24) + 24))
            d.text((j * w * z + 6, i * (h * z + 24) + 6), f"{m} / {s}", fill="black")
    sheet.save(os.path.join(a.out, "crops.png"))
    text = "\n".join(lines) + "\n"
    open(os.path.join(a.out, "summary.md"), "w").write(text)
    print(text)


if __name__ == "__main__":
    sys.exit(main())
