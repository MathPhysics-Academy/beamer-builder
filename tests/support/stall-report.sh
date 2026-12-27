#!/bin/sh
# Runs a test and watches it, to show where an intermittent stall waits. Every
# STALL_REPORT_AFTER seconds (240 by default) it prints the test's processes
# with their state and age and, on macOS, a few seconds of `sample` output.
# ctest runs each test through it when the build is configured with
# -DCMAKE_TEST_LAUNCHER=<this file>; the test's exit status is kept.
#
#   stall-report.sh <test program> <arguments…>
after=${STALL_REPORT_AFTER:-240}
"$@" &
test_pid=$!

# The test and every process under it, one a line.
tree() {
  pids=$1
  queue=$1
  while [ -n "$queue" ]; do
    next=""
    for p in $queue; do
      for c in $(pgrep -P "$p" 2>/dev/null); do
        pids="$pids $c"
        next="$next $c"
      done
    done
    queue=$next
  done
  # shellcheck disable=SC2086
  ps -o pid=,ppid=,etime=,stat=,command= -p "$(echo $pids | tr ' ' ',')" 2>/dev/null
}

watch() {
  waited=0
  while kill -0 "$test_pid" 2>/dev/null; do
    # A second at a time: the test's end waits for this sleep.
    sleep 1
    waited=$((waited + 1))
    if [ $((waited % after)) -eq 0 ]; then
      echo "stall-report: ${waited}s, the test's processes (pid ppid age state command):"
      tree "$test_pid" | sed 's/^/stall-report:   /'
      if command -v sample >/dev/null 2>&1; then
        out=$(mktemp "${TMPDIR:-/tmp}/stall-report.XXXXXX")
        sample "$test_pid" 3 -file "$out" >/dev/null 2>&1
        echo "stall-report: samples of the test's threads:"
        sed -n '/^Call graph:/,/^Total number in stack/p' "$out" | head -150 | sed 's/^/stall-report:   /'
        rm -f "$out"
      fi
    fi
  done
}

watch &
watch_pid=$!
wait "$test_pid"
status=$?
kill "$watch_pid" 2>/dev/null
wait "$watch_pid" 2>/dev/null
exit $status
