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
run() { "$exe" --headless --verbose --script "$1.txt" --wav "$2.wav" "$disk" 2> "$2.log"; }
run demo demo & a=$!
run fly fly & b=$!
run score score & c=$!
wait $a; wait $b; wait $c
mv fly.ram fly-first.ram
run fly fly-again
cmp fly.ram fly-first.ram
cmp fly.wav fly-again.wav
for log in demo.log fly.log score.log; do
  if [ -s $log ]; then echo "$log:"; cat $log; exit 1; fi
done
echo "ok; screenshots are in $out"
