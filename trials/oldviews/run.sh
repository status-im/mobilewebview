#!/usr/bin/env bash
# The new library and the old one in turns on one emulator, so that both meet it fast and slow.
set -u
bad=0
for root in . before before .; do
  echo "== library: $([ "$root" = . ] && echo new || echo old)"
  trials/android/run.sh "$root" || bad=1
done
exit $bad
