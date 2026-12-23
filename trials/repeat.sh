#!/bin/bash
# Runs a test many times and shows the log of the runs that failed.
#   repeat.sh <times> <program> [functions...]
times=$1; program=$2; shift 2
exe=$(find build -name "$program.exe" | head -1)
failed=0
for i in $(seq "$times"); do
  if "$exe" "$@" > repeat.log 2>&1; then
    echo "repeat $i of $program: passed"
    if [ "$i" = 1 ]; then grep -E "TRACE|PASS|FAIL" repeat.log; fi
  else
    failed=$((failed + 1))
    echo "repeat $i of $program: FAILED"
    cat repeat.log
  fi
done
echo "REPEATED $program $*: $failed of $times failed"
