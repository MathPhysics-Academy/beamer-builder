#!/bin/sh
# beambu stopped part way by a TERM signal, as by Ctrl-C at a terminal, exits
# 130, and TeX, which runs in its own process group, is not left running.
#   stop-build.sh <beambu> <deck.tex> <out folder>
beambu=$1
deck=$2
out=$3
name=$(basename "$deck" .tex)
"$beambu" build "$deck" --out "$out" &
pid=$!
# Until TeX is running on the deck.
i=0
while ! pgrep -f "latex.*$name" > /dev/null; do
  i=$((i + 1))
  if [ $i -gt 100 ]; then echo "TeX did not start"; kill -9 $pid; exit 1; fi
  sleep 0.1
done
kill -TERM $pid
wait $pid
status=$?
if [ $status -ne 130 ]; then echo "beambu exited $status, not 130"; exit 1; fi
sleep 0.5
if pgrep -fl "latex.*$name"; then echo "TeX was left running"; pkill -9 -f "latex.*$name"; exit 1; fi
echo "stopped, nothing left running"
