#!/bin/bash
# Now and then WebKit holds a page that leaves for another site for 5 s. How often?
# stall.sh <program> <how many times to try>
start=$(date '+%Y-%m-%d %H:%M:%S')
sampled=0
for run in $(seq "$2"); do
  SECONDS=0
  "$1" pagesInAHurryAreHeardAsWell > out.txt 2>&1 &
  test=$!
  for step in $(seq 200); do
    kill -0 $test 2>/dev/null || break
    # What do the processes do in the pause?
    if [ "$step" = 15 ] && [ "$run" -gt 1 ] && [ $sampled -lt 2 ]; then
      sampled=$((sampled + 1))
      sudo sample $test 1 -file "app-$sampled.txt" > /dev/null 2>&1 &
      sudo sample "$(pgrep -nf WebKit.Networking)" 1 -file "network-$sampled.txt" > /dev/null 2>&1
    fi
    sleep 0.2
  done
  wait $test
  echo "run $run: $SECONDS s, $(grep -E '^(PASS|FAIL!).*Hurry' out.txt | cut -c1-160)"
done
for file in app-*.txt network-*.txt; do
  [ -f "$file" ] || continue
  echo "== $file"
  sed -n '/^Call graph/,/^Total number/p' "$file" | cut -c1-210 | head -90 | sed 's/^/SAMPLE /'
done
sudo log show --start "$start" --style compact --predicate \
  'process BEGINSWITH "tst_mobile" AND eventMessage CONTAINS "ProvisionalPageProxy::"' > swaps.txt 2>&1
python3 trials/apple/waits.py swaps.txt
