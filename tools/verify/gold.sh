#!/bin/bash
# The zoo's self-snapshots: a side-effect check, not a target (the target is the game's output: verify.py score,
# docs/graphics/scoreboard.md).
#   tools/verify/gold.sh <name>            every scene golden and the model items; the results in work/zoo/audit/<name>
#   tools/verify/gold.sh <name> --accept   the same, then, for a change whose scoreboard delta was accepted, each
#                                          scene's .new.png replaces its golden; the replaced golden is copied
#                                          over its namesake in work/zoo/goldens_prev (one previous per scene)
# Each run is gated on no game process, and the GPU check runs before and after.
cd "$(dirname "$0")/../.." || exit 1
name=${1:?usage: gold.sh <name> [--accept]}
accept=${2:-}
o=work/zoo/audit/$name
mkdir -p "$o"
gpu() { journalctl -k --since "-10min" | grep -ci "page fault\|gpu reset\|ring .* timeout\|VRAM is lost"; }
echo "gpu before $(gpu)" > "$o/summary.txt"
scenes="hyrulefield_child hyrulefield_adult kokiri_day zoo_static dekutree seed_kokiri_day seed_dekutree"
for s in $scenes; do
  if pgrep -x 'Ocarina of Time' >/dev/null; then echo "GAME RUNNING: stopped before $s" >> "$o/summary.txt"; exit 1; fi
  build/zoo/zoo/zoo --scene "$s" --validate --goldens work/zoo/goldens --out "$o/$s" > "$o/$s.log" 2>&1
  echo "$s rc $? $(grep -h 'pixels differ\|validation errors' "$o/$s.log" | tr '\n' ' ')" >> "$o/summary.txt"
done
if pgrep -x 'Ocarina of Time' >/dev/null; then echo "GAME RUNNING: stopped before models" >> "$o/summary.txt"; exit 1; fi
build/zoo/zoo/zoo --validate --goldens work/zoo/goldens --out "$o/MODELS" > "$o/MODELS.log" 2>&1
echo "MODELS rc $? $(tail -1 "$o/MODELS.log")" >> "$o/summary.txt"
echo "gpu after $(gpu)" >> "$o/summary.txt"
if [ "$accept" = "--accept" ]; then
  new=$(ls work/zoo/goldens/scene_*.new.png 2>/dev/null)
  if [ -n "$new" ]; then
    mkdir -p work/zoo/goldens_prev
    for f in $new; do
      g=${f%.new.png}.png
      [ -f "$g" ] && cp -f "$g" work/zoo/goldens_prev/
      mv "$f" "$g"
      echo "accepted $(basename "$g")" >> "$o/summary.txt"
    done
  fi
fi
cat "$o/summary.txt"
