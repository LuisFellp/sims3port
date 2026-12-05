#!/bin/sh
# Smoke test: boot -> load the first save card -> house -> "..." -> Save and Quit -> confirm -> new process
# -> load again -> house. Coordinates for a 1280x720 surface (NOTES.md "Smoke test de gameplay").
#   tools/smoke.sh SAVE_DIR [OUT_DIR]      SAVE_DIR holds sim3dat0/sim3set (copied, never modified)
# Extra environment (S3E_OVERRIDE=..., etc.) is passed through. Prints PASS/FAIL and leaves
# OUT_DIR/run1/tap*.bmp, OUT_DIR/run2/tap*.bmp and the logs.
set -u
src=${1:?usage: smoke.sh SAVE_DIR [OUT_DIR]}
out=${2:-run/smoke}
root=$(cd "$(dirname "$0")/.." && pwd)
exe="$root/build/RelWithDebInfo/sims3port.exe"
mkdir -p "$out/saves" "$out/run1" "$out/run2"
cp "$src/sim3dat0" "$src/sim3set" "$out/saves/"
printf 1 > "$out/saves/.agreements_accepted"
before=$(cksum < "$out/saves/sim3dat0")
saves=$(cd "$out/saves" && pwd)

run() {  # $1 run dir, $2 ms, $3 autotap spec
    (cd "$1" && env S3E_AUTOTAP_QUIET=1 S3E_MUTE=1 S3E_RUN_MS="$2" "$exe" --game "$root" --save "$saves" \
        --size 1280x720 --ptbr 1 --autotap "$3" > out.txt 2> err.txt)
}
run "$out/run1" 60000 "22000@880,360;26000@427,300;44000@shot;45000@66,654;48000@638,510;51000@734,474;58000@shot"
after=$(cksum < "$out/saves/sim3dat0")
run "$out/run2" 50000 "22000@880,360;26000@427,300;44000@shot"
ok=1
[ "$before" != "$after" ] || { echo "FAIL: save not rewritten"; ok=0; }
for f in "$out/run1/tap44000_after.bmp" "$out/run1/tap58000_after.bmp" "$out/run2/tap44000_after.bmp"; do
    [ -f "$f" ] || { echo "FAIL: missing $f"; ok=0; }
done
if grep -qi "crash\|fatal\|unhandled" "$out/run1/err.txt" "$out/run2/err.txt"; then echo "FAIL: crash in log"; ok=0; fi
[ $ok = 1 ] && echo "PASS: boot, house, save and quit (save rewritten), reload" || exit 1
