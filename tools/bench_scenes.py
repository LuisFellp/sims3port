#!/usr/bin/env python3
"""Frame-time benchmark of heavy scenes (NOTES.md "Meta 144 FPS").

Each run: one instance, muted, navigates at the default 60 FPS cap with autotap, then switches the cap
at run time (T@fpsN) and measures a 15 s window from S3E_PERF_LOG (0.5 s rows; medians). The frame
is split into: ARM = guest code (dynarmic/Unicorn), FLOAT = soft-float HLE, GL = GL calls, HLE = other
imports (file, memory, thread...), PRESENT = surface blit + overlay, SWAP = SDL_GL_SwapWindow (driver/GPU),
CAP = frame-cap sleep, YIELD = rest of s3eDeviceYield (host pump, timers).

usage: bench_scenes.py OUTDIR [--fps 144,0] [--scenes cas,house,town] [--exe PATH] [--env K=V]
                       [--tapscale 2] [-- extra exe args]
Saves come from run/voltest3/saves (Create-a-Sim) and run/long18/saves (house/town); copied per run.
"""
import argparse
import csv
import os
import re
import shutil
import statistics
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCENES = {
    # name: (save folder, taps before the switch, switch time ms)
    "cas": ("run/voltest3/saves", "22000@880,360;26000@427,300;40000@366,256", 46000),
    "house": ("run/long18/saves", "22000@880,360;26000@427,300", 40000),
    "town": ("run/long18/saves",
             "22000@880,360;26000@427,300;38000@1208,654;42000@1030,420;46000@734,474;56000@364,200", 60000),
}


def summarize(path, t0, t1):
    rows = [r for r in csv.DictReader(open(path)) if t0 <= float(r["t_s"]) <= t1]
    if not rows:
        return None

    def med(f):
        return statistics.median(f(r) for r in rows)

    fr = lambda r: float(r["frame_avg_ms"])
    pct = lambda k: (lambda r: fr(r) * float(r[k]) / 100.0)
    out = {
        "fps": med(lambda r: float(r["fps"])),
        "frame": med(fr),
        "p99": med(lambda r: float(r["frame_p99_ms"])),
        "arm": med(pct("arm_pct")),
        "float": med(pct("float_pct")),
        "gl": med(pct("gl_pct")),
        "hle": med(lambda r: fr(r) * (float(r["file_pct"]) + float(r["hle_pct"])) / 100.0),
        "present": med(lambda r: float(r["present_ms"])),
        "swap": med(lambda r: float(r["swap_ms"])),
        "cap": med(lambda r: float(r["cap_ms"])),
        "exits": med(lambda r: float(r["exits_per_s"]) / max(float(r["fps"]), 1)),
        "draws": med(lambda r: float(r["draws_per_frame"])),
    }
    wait = med(pct("wait_pct"))
    out["yield"] = max(0.0, wait - out["present"] - out["swap"] - out["cap"])
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--fps", default="144,0")
    ap.add_argument("--scenes", default="cas,house,town")
    ap.add_argument("--exe", default=os.path.join(ROOT, "build", "RelWithDebInfo", "sims3port.exe"))
    ap.add_argument("--env", action="append", default=[], help="KEY=VALUE for the runs")
    ap.add_argument("--tapscale", type=float, default=1.0,
                    help="scale tap coordinates (2 for --size 2560x1440: taps are in surface pixels)")
    ap.add_argument("extra", nargs="*")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    cols = ["fps", "frame", "p99", "arm", "float", "gl", "hle", "present", "swap", "cap", "yield", "exits",
            "draws"]
    lines = ["| cena | cap | " + " | ".join(cols) + " |", "|" + "---|" * (len(cols) + 2)]
    for scene in a.scenes.split(","):
        save, taps, sw = SCENES[scene]
        taps = re.sub(r"@(\d+),(\d+)", lambda m: "@%d,%d" % (round(int(m[1]) * a.tapscale),
                                                              round(int(m[2]) * a.tapscale)), taps)
        for fps in a.fps.split(","):
            d = os.path.join(a.out, f"{scene}_fps{fps}")
            if os.path.exists(d):
                shutil.rmtree(d)
            shutil.copytree(os.path.join(ROOT, save), os.path.join(d, "saves"))
            spec = f"{taps};{sw}@fps{fps};{sw + 17000}@shot"
            env = dict(os.environ, S3E_MUTE="1", S3E_AUTOTAP_QUIET="1", S3E_PERF_LOG="perf.csv",
                       S3E_RUN_MS=str(sw + 20000))
            for kv in a.env:
                k, v = kv.split("=", 1)
                env[k] = v
            with open(os.path.join(d, "err.txt"), "w") as err:
                subprocess.run([a.exe, "--game", ROOT, "--save", "saves", "--autotap", spec] + a.extra, cwd=d,
                               env=env, stderr=err, stdout=subprocess.DEVNULL, timeout=sw / 1000 + 120)
            s = summarize(os.path.join(d, "perf.csv"), sw / 1000 + 4, sw / 1000 + 19)
            if not s:
                lines.append(f"| {scene} | {fps} | (no data) |")
                continue
            lines.append(f"| {scene} | {fps} | " + " | ".join(
                f"{s[c]:.0f}" if c in ("fps", "draws") else f"{s[c]:.2f}" for c in cols) + " |")
            print(lines[-1], flush=True)
    text = "\n".join(lines) + "\n"
    open(os.path.join(a.out, "summary.md"), "w").write(text)
    print(text)


if __name__ == "__main__":
    sys.exit(main())
