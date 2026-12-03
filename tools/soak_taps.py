#!/usr/bin/env python3
"""Generate an --autotap-file for a long gameplay soak (NOTES.md "Sessão longa").

Loads the first save card, then taps pseudo-randomly (fixed seed) every PERIOD ms: mostly on the
play area (objects -> radial menus -> options), plus the usual popup buttons (OK / X) so dialogs that
pause the clock get dismissed. A screenshot (@shot) every SHOT ms. The "..." game menu corner is
avoided so the run stays in gameplay. Coordinates are 1280x720 surface coordinates.
usage: soak_taps.py OUT [minutes] [seed]
"""
import random
import sys

out = sys.argv[1]
minutes = float(sys.argv[2]) if len(sys.argv) > 2 else 40
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
PERIOD, SHOT = 2500, 60000
end = int(minutes * 60000)
lines = ["22000@880,360", "26000@427,300", "38000@542,474"]  # Start Game, first save card, tutorial "no"
popups = [(734, 474), (734, 552), (542, 474), (366, 246), (746, 57), (1184, 624)]
t = 42000
while t < end:
    r = rng.random()
    if r < 0.6:
        x, y = rng.randint(150, 1180), rng.randint(70, 600)
        if x < 130 and y > 600:
            continue
    elif r < 0.9:
        x, y = rng.choice(popups)
    else:
        x, y = rng.randint(300, 1230), rng.randint(600, 700)  # HUD bar (needs, wishes, mode button)
    lines.append(f"{t}@{x},{y}")
    t += PERIOD
lines += [f"{s}@shot" for s in range(SHOT, end, SHOT)]
lines.sort(key=lambda l: int(l.split("@")[0]))
open(out, "w").write("\n".join(lines) + "\n")
print(f"{len(lines)} entries, {end // 1000} s")
