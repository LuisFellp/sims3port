"""Screen-fade tint check (NOTES.md "Meta 144 FPS"): screenshots every 50 ms during New Game ->
Create-a-Sim; counts frames with a strong red/cyan cast (fade value not a multiple of 0x010101).
usage: fade_tint_test.py OUTDIR FPS [ENV=VALUE ...]"""
import os, shutil, subprocess, sys
from PIL import Image, ImageStat
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
out, fps = sys.argv[1], sys.argv[2]
env = dict(os.environ, S3E_MUTE="1", S3E_AUTOTAP_QUIET="1", S3E_RUN_MS="36000")
for kv in sys.argv[3:]:
    k, v = kv.split("=", 1); env[k] = v
if os.path.exists(out): shutil.rmtree(out)
shutil.copytree(os.path.join(ROOT, "run/voltest3/saves"), os.path.join(out, "saves"))
times = list(range(26050, 34000, 50))
spec = ";".join(["22000@880,360", "26000@427,300"] + [f"{t}@shot" for t in times])
with open(os.path.join(out, "err.txt"), "w") as err:
    subprocess.run([os.path.join(ROOT, "build/RelWithDebInfo/sims3port.exe"), "--game", ROOT, "--save", "saves",
                    "--fps", fps, "--autotap", spec], cwd=out, env=env, stderr=err, stdout=subprocess.DEVNULL, timeout=120)
bad = []
for t in times:
    p = os.path.join(out, f"tap{t}_after.bmp")
    if not os.path.exists(p): continue
    r, g, b = ImageStat.Stat(Image.open(p).convert("RGB").resize((64, 36))).mean
    # garbage fade = strong single-channel tint (red or cyan), never seen in normal frames
    if r - (g + b) / 2 > 60 or (g + b) / 2 - r > 70: bad.append((t, int(r), int(g), int(b)))
print(f"fps {fps}: {len(times)} shots, tinted: {len(bad)}", bad[:8])
