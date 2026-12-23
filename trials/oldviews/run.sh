#!/usr/bin/env bash
# The libraries in turns on one emulator, so that each of them meets it fast and slow.
set -u
bad=0
for root in . before interface  interface before .  before . interface  interface . before; do
  echo "== library: $root"
  trials/android/run.sh "$root" || bad=1
done
exit $bad
