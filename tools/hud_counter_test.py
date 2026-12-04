#!/usr/bin/env python3
"""HUD money counter animation vs frame cap (NOTES.md "Meta 144 FPS", hud-counter-step patch).

House save (run/long18): the Sim buys food (§690 -> §680, ~44.7 s). With S3E_LOG_HUDSTEP=1 the host
step function logs every step; reported: duration from the first to the last step (ms, SDL ticks of
the log lines are not available, so the dt of every call is summed).
usage: hud_counter_test.py OUTDIR [caps=60,144,0]
"""
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
out = sys.argv[1]
caps = (sys.argv[2] if len(sys.argv) > 2 else "60,144,0").split(",")
for cap in caps:
    d = os.path.join(out, f"fps{cap}")
    if os.path.exists(d):
        shutil.rmtree(d)
    shutil.copytree(os.path.join(ROOT, "run/long18/saves"), os.path.join(d, "saves"))
    env = dict(os.environ, S3E_MUTE="1", S3E_AUTOTAP_QUIET="1", S3E_RUN_MS="50000", S3E_LOG_HUDSTEP="1")
    spec = f"22000@880,360;26000@427,300;40000@280,160;42000@900,242;43000@fps{cap}"
    with open(os.path.join(d, "err.txt"), "w") as err:
        subprocess.run([os.path.join(ROOT, "build", "RelWithDebInfo", "sims3port.exe"), "--game", ROOT, "--save",
                        "saves", "--autotap", spec], cwd=d, env=env, stderr=err, stdout=subprocess.DEVNULL,
                       timeout=170)
    steps = [(int(m[1]), int(m[2]), int(m[3]), int(m[4])) for m in re.finditer(
        r"hud-counter-step site 0x4a0915a0 dt (\d+): (-?\d+) -> (-?\d+) \(target (-?\d+)\)",
        open(os.path.join(d, "err.txt"), errors="replace").read())]
    if not steps:
        print(f"cap {cap}: no counter animation seen")
        continue
    # one animation = consecutive calls until next == target
    ms = sum(s[0] for s in steps if s[1] != s[2] or True)
    first_val, last_val = steps[0][1], steps[-1][2]
    moving = [s for s in steps if s[1] != s[2]]
    print(f"cap {cap}: {first_val} -> {last_val} in {len(steps)} calls, {ms} ms "
          f"({len(moving)} calls moved the value)")
