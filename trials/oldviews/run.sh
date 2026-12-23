#!/usr/bin/env bash
# The libraries in turns on one emulator, so that each of them meets it fast and slow.
set -u
bad=0
echo "== library: warm-up"
trials/android/run.sh .
for root in . before ahead sooner  sooner ahead before .  before sooner . ahead  ahead . sooner before; do
  echo "== library: $root"
  trials/android/run.sh "$root" || bad=1
done
exit $bad
