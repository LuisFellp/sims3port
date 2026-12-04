#!/usr/bin/env python3
"""Screen-transition timing vs frame cap (NOTES.md "Meta 144 FPS", item 4).

For each cap: fresh copy of run/voltest3/saves, Start Game -> New Game card, one screenshot every
STEP ms, then a contact sheet (rows = caps, columns = time) and the time of the first "Create-a-Sim"
frame (detected as the frame whose mean colour is closest to the last frame of the 60 FPS run).
usage: transition_test.py OUTDIR [caps=60,144,0]
"""
import os
import shutil
import subprocess
import sys

from PIL import Image, ImageChops, ImageStat

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "build", "RelWithDebInfo", "sims3port.exe")
T0, T1, STEP = 26000, int(os.environ.get("TT_END", "52000")), int(os.environ.get("TT_STEP", "2000"))

out = sys.argv[1]
caps = (sys.argv[2] if len(sys.argv) > 2 else "60,144,0").split(",")
times = list(range(T0, T1 + 1, STEP))
sheet = Image.new("RGB", (160 * len(times), 90 * len(caps)))
frames = {}
for row, cap in enumerate(caps):
    d = os.path.join(out, f"fps{cap}")
    if os.path.exists(d):
        shutil.rmtree(d)
    shutil.copytree(os.path.join(ROOT, "run/voltest3/saves"), os.path.join(d, "saves"))
    spec = ";".join(["22000@880,360", "26000@427,300"] + [f"{t + 1}@shot" for t in times])
    env = dict(os.environ, S3E_MUTE="1", S3E_AUTOTAP_QUIET="1", S3E_RUN_MS=str(T1 + 2000))
    with open(os.path.join(d, "err.txt"), "w") as err:
        subprocess.run([EXE, "--game", ROOT, "--save", "saves", "--fps", cap, "--autotap", spec], cwd=d, env=env,
                       stderr=err, stdout=subprocess.DEVNULL, timeout=200)
    frames[cap] = []
    for col, t in enumerate(times):
        p = os.path.join(d, f"tap{t + 1}_after.bmp")
        im = Image.open(p).convert("RGB").resize((160, 90)) if os.path.exists(p) else Image.new("RGB", (160, 90))
        frames[cap].append(im)
        sheet.paste(im, (col * 160, row * 90))
sheet.save(os.path.join(out, "sheet.png"))
ref = frames[caps[0]][-1]
for cap in caps:
    first = None
    for t, im in zip(times, frames[cap]):
        diff = sum(ImageStat.Stat(ImageChops.difference(im, ref)).mean) / 3
        if diff < 12:
            first = t
            break
    print(f"cap {cap}: Create-a-Sim at {'%.0f s after New Game' % ((first - 26000) / 1000) if first else 'not reached'}")
print("columns:", ", ".join(f"{(t - 26000) / 1000:.0f}s" for t in times))
