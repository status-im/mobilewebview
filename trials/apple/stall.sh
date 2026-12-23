#!/bin/bash
# Now and then a page that leaves for another site stays for some 5 s more on macOS. What does WebKit
# do meanwhile? stall.sh <how many times to try>
found=0
for run in $(seq "$1"); do
  start=$(date '+%Y-%m-%d %H:%M:%S')
  SECONDS=0
  build/tests/tst_mobilewebview_e2e pagesInAHurryAreHeardAsWell > out.txt 2>&1
  spent=$SECONDS
  echo "run $run: $spent s, $(grep -E '^(PASS|FAIL!).*Hurry' out.txt | cut -c1-160)"
  [ "$spent" -ge 5 ] || continue
  found=$((found + 1))
  grep -E '^[0-9]{4}-|asked' out.txt | cut -c1-200 | sed 's/^/TEST /'
  sudo log show --start "$start" --style compact --info --debug --predicate \
    '(process BEGINSWITH "tst_mobile" OR process BEGINSWITH "com.apple.WebKit") AND (subsystem == "com.apple.WebKit" OR subsystem == "com.apple.network" OR subsystem == "com.apple.CFNetwork" OR subsystem == "com.apple.xpc")' \
    > "webkit-$found.txt" 2>&1
  wc -l "webkit-$found.txt"
  python3 trials/apple/quiet.py "webkit-$found.txt"
  [ $found = 3 ] && break
done
echo "stalls: $found of $run"
