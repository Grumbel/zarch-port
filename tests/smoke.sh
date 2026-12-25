#!/bin/sh
# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

# Plays Zarch by script. The screenshots are for looking at; the script itself
# checks that the emulation supports all the game does, and that runs repeat.
# Usage: tests/smoke.sh DISK [OUTDIR]
set -eu
exe=$(realpath "${ZARCH:-$(dirname "$0")/../build/zarch}")
disk=$(realpath "$1")
out=${2:-$(mktemp -d)}; mkdir -p "$out"; cd "$out"

cat > demo.txt <<EOF
200 shot demo-title.ppm
1400 shot demo-sea.ppm
4000 shot demo-land.ppm
5000 shot demo-wave.ppm
5001 quit
EOF
cat > fly.txt <<EOF
60 key Space
100 shot fly-start.ppm
150 button left 1
200 mouse 40 30
230 shot fly-thrust.ppm
250 button right 1
270 shot fly-fire.ppm
400 ram fly.ram
401 quit
EOF
# The score is made up, to get into the table.
cat > score.txt <<EOF
60 key Space
150 poke 200a0 c351
200 key Escape
300 shot score-over.ppm
310 key Space
450 key I
+10 key N
+10 key G
+10 key X
+10 key Backspace
+10 key O
+5 shot score-name.ppm
+10 key Return
+50 shot score-table.ppm
+50 key Space
+150 shot score-again.ppm
+1 quit
EOF
# With a gamepad: heading and tilt, pause, the name, and leaving the demo.
cat > pad.txt <<EOF
60 pad start 1
+5 pad start 0
140 pad rt 1
150 stick 1 0
200 ram pad-tilted.ram
+0 shot pad-tilted.ppm
+0 stick 0 0
220 ram pad-level.ram
+0 pad rt 0
+1 pad a 1
+20 shot pad-fire.ppm
+1 pad a 0
+1 pad start 1
+5 pad start 0
+10 ram pad-paused.ram
+30 ram pad-paused2.ram
+1 poke 200a0 c351
+1 pad back 1
+5 pad back 0
400 pad a 1
+5 pad a 0
550 pad up 1
+45 pad up 0
+5 pad right 1
+5 pad right 0
+5 pad down 1
+5 pad down 0
+5 pad right 1
+5 pad right 0
+5 pad left 1
+5 pad left 0
+5 shot pad-name.ppm
+1 pad a 1
+5 pad a 0
+60 shot pad-table.ppm
+0 ram pad-table.ram
+1 quit
EOF
cat > pad-demo.txt <<EOF
1500 shot pad-demo.ppm
+0 pad start 1
+5 pad start 0
+150 shot pad-demo-over.ppm
+1 quit
EOF
# The same flight with OpenGL, which must not change the game.
sed 's/shot \(.*\)\.ppm/view gl-\1.ppm/; s/fly\.ram/gl-fly.ram/' fly.txt > gl-fly.txt
sed 's/shot \(.*\)\.ppm/view gl-\1.ppm/' demo.txt > gl-demo.txt
sed 's/shot \(.*\)\.ppm/view gl-\1.ppm/' score.txt > gl-score.txt
cat > gl-eyes.txt <<EOF
60 key Space
100 eyes gl-eyes-start.ppm 0 -20 0 0 0
140 button left 1
150 mouse 200 0
240 eyes gl-eyes-side.ppm 40 -30 -0.6 -0.2 0.2
241 quit
EOF
gl() { "$exe" --offscreen --verbose --script "$1.txt" "$disk" 2> "$1.log" || echo "no pictures of OpenGL: $(cat "$1.log")"; }
run() { "$exe" --headless --verbose --script "$1.txt" --wav "$2.wav" "$disk" 2> "$2.log"; }
run demo demo & a=$!
run fly fly & b=$!
run score score & c=$!
run pad pad & d=$!
run pad-demo pad-demo & e=$!
wait $a; wait $b; wait $c; wait $d; wait $e
gl gl-fly & a=$!
gl gl-demo & b=$!
gl gl-score & c=$!
gl gl-eyes & d=$!
wait $a; wait $b; wait $c; wait $d
[ ! -e gl-fly.ram ] || cmp fly.ram gl-fly.ram
mv fly.ram fly-first.ram
run fly fly-again
cmp fly.ram fly-first.ram
cmp fly.wav fly-again.wav
cmp pad-paused.ram pad-paused2.ram
# Heading (+&228) and tilt (+&22C), of 65536: right, 90 degrees; then level, but still to the right.
angle() { od -An -tu2 -j $(($2 + 2)) -N 2 "$1" | tr -d ' '; }
near() { d=$(( ($1 - $2 + 98304) % 65536 - 32768 )); [ $d -ge -1100 ] && [ $d -le 1100 ] || { echo "gamepad: $3 is $1, not $2"; exit 1; }; }
near "$(angle pad-tilted.ram 0x200E8)" 0 "heading"
near "$(angle pad-tilted.ram 0x200EC)" 16384 "tilt"
near "$(angle pad-level.ram 0x200E8)" 0 "heading after letting go"
near "$(angle pad-level.ram 0x200EC)" 0 "tilt after letting go"
# Up held from A to G, a second letter, a third one taken back.
name=$(od -An -tx1 -j $((0x8004)) -N 3 pad-table.ram | tr -d ' ')
[ "$name" = 472120 ] || { echo "gamepad: the name is $name"; exit 1; }
for log in demo.log fly.log score.log pad.log pad-demo.log; do
  if [ -s $log ]; then echo "$log:"; cat $log; exit 1; fi
done
echo "ok; screenshots are in $out"
